#include "Pdf.h"

#include "PageStream.h"
#include "doc/Raster.h"
#include "geom/Geom.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QPdfDocument>
#include <QSet>
#include <QtEndian>

#include <algorithm>

namespace Pdf {
namespace {

using namespace Doc;

/** PDF measures in points; a document pixel is 1/96 inch (FORMATS §1). */
constexpr qreal kPxPerPt = 96.0 / 72.0;

// =========================================================== the objects ===
//
// A PDF's objects are found by **scanning the whole file** for `N G obj` and
// not by reading the cross-reference table. That is deliberate, and it is the
// shorter and the stronger of the two:
//
//   · there is nothing here that needs random access. Every object is read
//     once, on the way to the page tree, so an index into the file buys us
//     nothing we do not already have;
//   · an xref table is three formats — the classic table, the 1.5 xref
//     stream, and a `/Prev` chain of either over an incrementally updated
//     file — and a reader that got any of them wrong would fail on a file
//     that opens everywhere else;
//   · a scan reads a file whose xref is **wrong**, which is the single most
//     common defect in PDFs in the wild and is what every other reader's
//     repair path does.
//
// What a scan cannot see is which of two definitions of the same object
// number an incremental update meant. Later wins, which is what an update is.

struct Value
{
    enum Kind { Null, Bool, Number, Text, Name, Array, Dict, Stream, Ref };
    Kind kind = Null;
    bool boolean = false;
    double number = 0;
    QByteArray bytes; // Text: the string; Name: without the slash
    QVector<Value> array;
    QMap<QByteArray, Value> dict; // Dict and Stream
    int ref = 0;                  // Ref: the object number

    /** Stream only: where the data starts and how long it is, in the file.
     *  Held as an offset rather than a copy so a 40MB PDF is not duplicated
     *  object by object on the way in. */
    int dataAt = 0;
    int dataLength = -1; // -1 when /Length was indirect and is not resolved yet

    bool isNumber() const { return kind == Number; }
    double toNumber() const { return kind == Number ? number : 0; }
};

bool isWhite(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\0';
}

bool isDelimiter(char c)
{
    return c == '(' || c == ')' || c == '<' || c == '>' || c == '[' || c == ']' || c == '{'
            || c == '}' || c == '/' || c == '%';
}

int hexDigit(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/** One object's syntax. Shared by the file scan and by an object stream, which
 *  holds the same objects with the `N G obj` wrapper taken off. */
class Parser
{
public:
    Parser(const QByteArray &b, int at) : m_b(b), m_i(at) { }

    int pos() const { return m_i; }
    void seek(int to) { m_i = qBound(0, to, int(m_b.size())); }

    Value object(int depth = 0)
    {
        skip();
        Value v;
        if (m_i >= m_b.size() || depth > 32)
            return v;
        const char c = m_b.at(m_i);

        if (c == '<' && m_i + 1 < m_b.size() && m_b.at(m_i + 1) == '<') {
            m_i += 2;
            v.kind = Value::Dict;
            forever {
                skip();
                if (m_i >= m_b.size())
                    break;
                if (m_b.at(m_i) == '>' && m_i + 1 < m_b.size() && m_b.at(m_i + 1) == '>') {
                    m_i += 2;
                    break;
                }
                if (m_b.at(m_i) != '/') {
                    // A key that is not a name: the dictionary is malformed.
                    // Step over one token rather than spinning here.
                    object(depth + 1);
                    continue;
                }
                ++m_i;
                const QByteArray key = regular();
                v.dict.insert(key, object(depth + 1));
            }
            // `<< … >> stream` is a stream, and the data runs to the `/Length`
            // the dictionary states or to the first `endstream` after it.
            const int mark = m_i;
            skip();
            if (keyword("stream")) {
                // One EOL after the keyword, which may be CRLF or LF but not
                // CR alone — the spec is explicit, and so is every file.
                if (m_i < m_b.size() && m_b.at(m_i) == '\r')
                    ++m_i;
                if (m_i < m_b.size() && m_b.at(m_i) == '\n')
                    ++m_i;
                v.kind = Value::Stream;
                v.dataAt = m_i;
                const Value len = v.dict.value("Length");
                v.dataLength = len.isNumber() ? int(len.number) : -1;
                if (v.dataLength >= 0 && !endsAt(v.dataAt + v.dataLength))
                    v.dataLength = -1; // the stated length does not fit the file
                if (v.dataLength < 0)
                    v.dataLength = searchEndstream(v.dataAt);
                m_i = qMin<int>(m_b.size(), v.dataAt + qMax(0, v.dataLength));
                skip();
                keyword("endstream");
            } else {
                m_i = mark;
            }
            return v;
        }
        if (c == '[') {
            ++m_i;
            v.kind = Value::Array;
            forever {
                skip();
                if (m_i >= m_b.size())
                    break;
                if (m_b.at(m_i) == ']') {
                    ++m_i;
                    break;
                }
                const int before = m_i;
                v.array.push_back(object(depth + 1));
                if (m_i == before) { // nothing consumed — malformed
                    ++m_i;
                }
            }
            return v;
        }
        if (c == '/') {
            ++m_i;
            v.kind = Value::Name;
            v.bytes = regular();
            return v;
        }
        if (c == '(') {
            v.kind = Value::Text;
            v.bytes = literalString();
            return v;
        }
        if (c == '<') {
            v.kind = Value::Text;
            v.bytes = hexString();
            return v;
        }
        if (c == '+' || c == '-' || c == '.' || (c >= '0' && c <= '9')) {
            const QByteArray word = regular();
            bool ok = false;
            const double n = word.toDouble(&ok);
            if (!ok) {
                v.kind = Value::Null;
                return v;
            }
            // `12 0 R` is a reference and `12` is a number; both start with an
            // integer, so this looks ahead for the generation and the `R` and
            // rewinds when it is not there. A number is far the commoner of
            // the two, so the rewind is the fast path and not the slow one.
            const int afterFirst = m_i;
            skip();
            const QByteArray second = regular();
            bool genOk = false;
            second.toInt(&genOk);
            if (genOk && !word.contains('.')) {
                skip();
                if (keyword("R")) {
                    v.kind = Value::Ref;
                    v.ref = word.toInt();
                    return v;
                }
            }
            m_i = afterFirst;
            v.kind = Value::Number;
            v.number = n;
            return v;
        }
        const QByteArray word = regular();
        if (word == "true" || word == "false") {
            v.kind = Value::Bool;
            v.boolean = word == "true";
            return v;
        }
        if (word.isEmpty())
            ++m_i; // an unexpected delimiter; do not spin on it
        return v;    // null, and anything we do not know is null
    }

    void skip()
    {
        while (m_i < m_b.size()) {
            const char c = m_b.at(m_i);
            if (isWhite(c)) {
                ++m_i;
            } else if (c == '%') {
                while (m_i < m_b.size() && m_b.at(m_i) != '\n' && m_b.at(m_i) != '\r')
                    ++m_i;
            } else {
                return;
            }
        }
    }

    bool keyword(const char *word)
    {
        const int n = int(qstrlen(word));
        if (m_i + n > m_b.size() || qstrncmp(m_b.constData() + m_i, word, n) != 0)
            return false;
        const int after = m_i + n;
        if (after < m_b.size() && !isWhite(m_b.at(after)) && !isDelimiter(m_b.at(after)))
            return false;
        m_i = after;
        return true;
    }

    QByteArray regular()
    {
        const int from = m_i;
        while (m_i < m_b.size() && !isWhite(m_b.at(m_i)) && !isDelimiter(m_b.at(m_i)))
            ++m_i;
        return m_b.mid(from, m_i - from);
    }

private:
    /** Whether `endstream` follows @a at, allowing the whitespace the spec
     *  permits before it. This is what makes a stated `/Length` trusted or
     *  not. */
    bool endsAt(int at) const
    {
        if (at < 0 || at > m_b.size())
            return false;
        int i = at;
        int slack = 4;
        while (i < m_b.size() && isWhite(m_b.at(i)) && slack-- > 0)
            ++i;
        return m_b.mid(i, 9) == "endstream";
    }

    int searchEndstream(int from) const
    {
        const int at = m_b.indexOf("endstream", from);
        if (at < 0)
            return int(m_b.size()) - from;
        int end = at;
        // The EOL before `endstream` belongs to the keyword, not to the data.
        if (end > from && m_b.at(end - 1) == '\n')
            --end;
        if (end > from && m_b.at(end - 1) == '\r')
            --end;
        return end - from;
    }

    QByteArray literalString()
    {
        ++m_i;
        QByteArray out;
        int depth = 1;
        while (m_i < m_b.size()) {
            const char c = m_b.at(m_i++);
            if (c == '\\') {
                if (m_i >= m_b.size())
                    break;
                const char e = m_b.at(m_i++);
                switch (e) {
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                case 't': out += '\t'; break;
                case 'b': out += '\b'; break;
                case 'f': out += '\f'; break;
                case '\n': break;
                case '\r':
                    if (m_i < m_b.size() && m_b.at(m_i) == '\n')
                        ++m_i;
                    break;
                default:
                    if (e >= '0' && e <= '7') {
                        int v = e - '0';
                        for (int k = 0; k < 2 && m_i < m_b.size(); ++k) {
                            const char d = m_b.at(m_i);
                            if (d < '0' || d > '7')
                                break;
                            v = v * 8 + (d - '0');
                            ++m_i;
                        }
                        out += char(v & 0xff);
                    } else {
                        out += e;
                    }
                }
                continue;
            }
            if (c == '(')
                ++depth;
            else if (c == ')' && --depth == 0)
                break;
            out += c;
        }
        return out;
    }

    QByteArray hexString()
    {
        ++m_i;
        QByteArray out;
        int hi = -1;
        while (m_i < m_b.size()) {
            const char c = m_b.at(m_i++);
            if (c == '>')
                break;
            const int d = hexDigit(c);
            if (d < 0)
                continue;
            if (hi < 0) {
                hi = d;
            } else {
                out += char((hi << 4) | d);
                hi = -1;
            }
        }
        if (hi >= 0)
            out += char(hi << 4);
        return out;
    }

    const QByteArray &m_b;
    int m_i = 0;
};

// ------------------------------------------------------------- the filters ---

QByteArray asciiHexDecode(const QByteArray &in)
{
    QByteArray out;
    int hi = -1;
    for (char c : in) {
        if (c == '>')
            break;
        const int d = hexDigit(c);
        if (d < 0)
            continue;
        if (hi < 0) {
            hi = d;
        } else {
            out += char((hi << 4) | d);
            hi = -1;
        }
    }
    if (hi >= 0)
        out += char(hi << 4);
    return out;
}

QByteArray ascii85Decode(const QByteArray &in)
{
    QByteArray out;
    quint32 tuple = 0;
    int count = 0;
    for (int i = 0; i < in.size(); ++i) {
        const char c = in.at(i);
        if (isWhite(c))
            continue;
        if (c == '~')
            break;
        if (c == 'z' && count == 0) {
            out += QByteArray(4, '\0');
            continue;
        }
        if (c < '!' || c > 'u')
            continue;
        tuple = tuple * 85 + quint32(c - '!');
        if (++count == 5) {
            for (int k = 3; k >= 0; --k)
                out += char((tuple >> (k * 8)) & 0xff);
            tuple = 0;
            count = 0;
        }
    }
    if (count > 1) {
        // A partial group is padded with 'u' and the padding bytes dropped —
        // the same rule the EPS writer's encoder follows going out (§23.6).
        for (int k = count; k < 5; ++k)
            tuple = tuple * 85 + 84;
        for (int k = 3; k >= 4 - (count - 1); --k)
            out += char((tuple >> (k * 8)) & 0xff);
    }
    return out;
}

QByteArray runLengthDecode(const QByteArray &in)
{
    QByteArray out;
    int i = 0;
    while (i < in.size()) {
        const int n = quint8(in.at(i++));
        if (n == 128)
            break;
        if (n < 128) {
            out += in.mid(i, n + 1);
            i += n + 1;
        } else if (i < in.size()) {
            out += QByteArray(257 - n, in.at(i++));
        }
    }
    return out;
}

/** PNG predictors, `/Predictor` 10–15. Needed because an object stream is
 *  allowed to carry one, and an object stream is where a 1.5-or-later file
 *  keeps its page tree — so without this a perfectly ordinary PDF would have
 *  no pages rather than a named shortfall. */
QByteArray unpredict(const QByteArray &in, int predictor, int colours, int bpc, int columns)
{
    if (predictor < 2)
        return in;
    const int bpp = qMax(1, (colours * bpc + 7) / 8);
    const int rowLength = qMax(1, (columns * colours * bpc + 7) / 8);
    if (predictor == 2) {
        // TIFF predictor 2, horizontal differencing. Only the 8-bit case
        // occurs in a PDF; a narrower one is refused by the caller.
        if (bpc != 8)
            return QByteArray();
        QByteArray out = in;
        for (int r = 0; r + rowLength <= out.size(); r += rowLength) {
            for (int i = bpp; i < rowLength; ++i)
                out[r + i] = char(quint8(out.at(r + i)) + quint8(out.at(r + i - bpp)));
        }
        return out;
    }
    QByteArray out;
    QByteArray prev(rowLength, '\0');
    int i = 0;
    while (i + 1 <= in.size()) {
        const int tag = quint8(in.at(i++));
        QByteArray row = in.mid(i, rowLength);
        // A short last row is a truncated stream; the rows already decoded are
        // kept and the remainder is not invented.
        if (row.size() < rowLength)
            break;
        i += rowLength;
        for (int k = 0; k < rowLength; ++k) {
            const int raw = quint8(row.at(k));
            const int left = k >= bpp ? quint8(row.at(k - bpp)) : 0;
            const int up = quint8(prev.at(k));
            const int upLeft = k >= bpp ? quint8(prev.at(k - bpp)) : 0;
            int value = raw;
            switch (tag) {
            case 0: break;
            case 1: value = raw + left; break;
            case 2: value = raw + up; break;
            case 3: value = raw + (left + up) / 2; break;
            case 4: {
                const int p = left + up - upLeft;
                const int da = qAbs(p - left), db = qAbs(p - up), dc = qAbs(p - upLeft);
                value = raw + (da <= db && da <= dc ? left : db <= dc ? up : upLeft);
                break;
            }
            default: return QByteArray(); // a tag no PNG filter has
            }
            row[k] = char(value & 0xff);
        }
        out += row;
        prev = row;
    }
    return out;
}

} // namespace

QByteArray inflate(const QByteArray &zlibStream)
{
    // RFC 1950's two-byte header, checked **before** anything is attempted:
    // the low nibble of the first byte is the compression method, which is
    // always 8, and the two bytes together are a multiple of 31. Qt's
    // `qUncompress` prints "Input data is corrupted" on stderr for a stream
    // that is not one, so a reader that handed it every stream in a file
    // would fill a terminal with warnings about streams it was right to
    // refuse.
    if (zlibStream.size() < 2)
        return QByteArray();
    const quint8 cmf = quint8(zlibStream.at(0));
    const quint8 flg = quint8(zlibStream.at(1));
    if ((cmf & 0x0f) != 8 || ((quint32(cmf) << 8) | flg) % 31 != 0)
        return QByteArray();

    // `qUncompress` is Qt's own zlib, so this costs no dependency
    // (docs/THIRD-PARTY.md) — but it reads the uncompressed size out of four
    // bytes in front of the stream, and a PDF carries no such header. The size
    // is therefore supplied and **grown** until the result stops being empty:
    // a compressed stream is the one thing whose output size cannot be known
    // before decompressing it, and guessing low is cheap while guessing high
    // allocates a buffer nobody needs.
    //
    // Qt's own implementation doubles on `Z_BUF_ERROR` too, so this loop is
    // belt and braces over an implementation detail rather than the
    // documented four-byte header — and five attempts, not fifty, because a
    // stream whose header is valid and which will not inflate at four
    // thousand times its compressed size is damaged and not under-guessed.
    qsizetype guess = qMax<qsizetype>(4096, zlibStream.size() * 4);
    for (int attempt = 0; attempt < 5; ++attempt) {
        QByteArray framed(4, '\0');
        qToBigEndian<quint32>(quint32(qMin<qsizetype>(guess, 0xffffffffu)),
                              reinterpret_cast<uchar *>(framed.data()));
        framed += zlibStream;
        const QByteArray out = qUncompress(framed);
        if (!out.isEmpty())
            return out;
        guess *= 10;
    }
    return QByteArray();
}

namespace {

/** Every object in the file, by object number, plus the decoding of a stream.
 *
 *  One instance per import; it holds a reference to the bytes and hands out
 *  decoded streams, so nothing in here outlives the `read()` that made it. */
class File
{
public:
    File(const QByteArray &bytes, QStringList *warnings) : m_b(bytes), m_warnings(warnings) { }

    void scan();

    /** @a v with a reference followed, as far as it goes. */
    const Value &resolve(const Value &v) const
    {
        static const Value null;
        const Value *at = &v;
        for (int hops = 0; hops < 16 && at->kind == Value::Ref; ++hops) {
            const auto it = m_objects.constFind(at->ref);
            if (it == m_objects.constEnd())
                return null;
            at = &it.value();
        }
        return at->kind == Value::Ref ? null : *at;
    }

    const Value &entry(const Value &dict, const char *key) const
    {
        static const Value null;
        if (dict.kind != Value::Dict && dict.kind != Value::Stream)
            return null;
        const auto it = dict.dict.constFind(key);
        return it == dict.dict.constEnd() ? null : resolve(it.value());
    }

    /** A stream's bytes with its `/Filter` chain applied. Empty with a named
     *  warning for a filter this reader has not got. */
    QByteArray decoded(const Value &stream) const;

    /** Every `/Type /Page`, in the order the page tree gives them, with
     *  `/Resources`, `/MediaBox` and `/Rotate` inherited as the spec requires. */
    QVector<Value> pages() const;

private:
    void readObjectStreams();
    void say(const QString &note) const
    {
        if (m_warnings && !m_warnings->contains(note))
            m_warnings->append(note);
    }
    void collect(const Value &node, QVector<Value> *out, QSet<int> *seen, int depth) const;

    const QByteArray &m_b;
    QStringList *m_warnings;
    QMap<int, Value> m_objects;
};

void File::scan()
{
    // Every `N G obj` in the file, found by walking to each "obj" and backing
    // up over the two integers in front of it. Later definitions of the same
    // number win, which is what an incremental update means.
    int at = 0;
    forever {
        at = m_b.indexOf("obj", at);
        if (at < 0)
            break;
        const int keywordAt = at;
        at += 3;
        // "obj" has to be a token of its own: `endobj` ends with the same three
        // letters and is three times as common.
        if (keywordAt > 0 && !isWhite(m_b.at(keywordAt - 1)))
            continue;
        if (keywordAt + 3 < m_b.size() && !isWhite(m_b.at(keywordAt + 3))
            && !isDelimiter(m_b.at(keywordAt + 3)))
            continue;

        int i = keywordAt - 1;
        const auto backOverWhite = [&] {
            while (i >= 0 && isWhite(m_b.at(i)))
                --i;
        };
        const auto backOverDigits = [&] {
            const int from = i;
            while (i >= 0 && m_b.at(i) >= '0' && m_b.at(i) <= '9')
                --i;
            return from != i;
        };
        backOverWhite();
        if (!backOverDigits())
            continue;
        backOverWhite();
        const int numberEnd = i;
        if (!backOverDigits())
            continue;
        const int numberStart = i + 1;
        if (numberStart > numberEnd)
            continue;
        bool ok = false;
        const int number = m_b.mid(numberStart, numberEnd - numberStart + 1).toInt(&ok);
        if (!ok)
            continue;

        Parser p(m_b, at);
        const Value v = p.object();
        m_objects.insert(number, v);
        // Past the object's own body, so a stream's data is never scanned for
        // "obj" — a compressed stream containing those three bytes is not
        // unusual, and reading one as a definition is how a scan goes wrong.
        at = qMax(at, p.pos());
    }

    // `/Length` is allowed to be an indirect reference, and often is — the
    // writer does not know the compressed size until it has compressed. Those
    // streams were cut at the first `endstream` above; now that every object
    // is in hand, the stated length is preferred where it exists and fits.
    for (auto it = m_objects.begin(); it != m_objects.end(); ++it) {
        Value &v = it.value();
        if (v.kind != Value::Stream)
            continue;
        const Value len = entry(v, "Length");
        if (!len.isNumber())
            continue;
        const int stated = int(len.number);
        if (stated >= 0 && v.dataAt + stated <= m_b.size())
            v.dataLength = stated;
    }

    readObjectStreams();
}

void File::readObjectStreams()
{
    // A 1.5-or-later file keeps its catalogue, page tree and page dictionaries
    // inside `/Type /ObjStm`: one stream holding N objects, headed by N pairs
    // of (object number, offset). Without this a file written by anything
    // modern has no pages at all.
    const QList<int> numbers = m_objects.keys();
    for (int number : numbers) {
        const Value stream = m_objects.value(number);
        if (stream.kind != Value::Stream || entry(stream, "Type").bytes != "ObjStm")
            continue;
        const QByteArray body = decoded(stream);
        const Value n = entry(stream, "N");
        const Value first = entry(stream, "First");
        if (body.isEmpty() || !n.isNumber() || !first.isNumber())
            continue;

        Parser head(body, 0);
        QVector<QPair<int, int>> index;
        for (int k = 0; k < int(n.number); ++k) {
            head.skip();
            bool okNum = false, okAt = false;
            const int num = head.regular().toInt(&okNum);
            head.skip();
            const int off = head.regular().toInt(&okAt);
            if (!okNum || !okAt)
                break;
            index.push_back({num, off});
        }
        for (const auto &pair : index) {
            const int at = int(first.number) + pair.second;
            if (at < 0 || at >= body.size())
                continue;
            Parser p(body, at);
            const Value v = p.object();
            // A top-level definition of the same number wins: it is either the
            // real one or a later incremental update of it, and either way it
            // is not the one buried in a stream.
            if (!m_objects.contains(pair.first))
                m_objects.insert(pair.first, v);
        }
    }
}

QByteArray File::decoded(const Value &stream) const
{
    if (stream.kind != Value::Stream || stream.dataLength <= 0)
        return QByteArray();
    QByteArray data = m_b.mid(stream.dataAt, stream.dataLength);

    QVector<Value> filters;
    const Value f = entry(stream, "Filter");
    if (f.kind == Value::Name)
        filters << f;
    else if (f.kind == Value::Array)
        for (const Value &one : f.array)
            filters << resolve(one);

    QVector<Value> parms;
    const Value dp = entry(stream, "DecodeParms");
    if (dp.kind == Value::Dict)
        parms << dp;
    else if (dp.kind == Value::Array)
        for (const Value &one : dp.array)
            parms << resolve(one);

    for (int k = 0; k < filters.size(); ++k) {
        const QByteArray name = filters.at(k).bytes;
        if (name == "FlateDecode" || name == "Fl") {
            data = inflate(data);
        } else if (name == "ASCIIHexDecode" || name == "AHx") {
            data = asciiHexDecode(data);
        } else if (name == "ASCII85Decode" || name == "A85") {
            data = ascii85Decode(data);
        } else if (name == "RunLengthDecode" || name == "RL") {
            data = runLengthDecode(data);
        } else {
            // LZW, DCT, JPX, JBIG2, CCITT. Three of the five only ever carry
            // pixels, which have no vector form here anyway; naming the filter
            // is more use than naming the object.
            say(QStringLiteral("a stream compressed with /%1 was not read: this reader has "
                               "FlateDecode, ASCIIHex, ASCII85 and RunLength and no others")
                        .arg(QString::fromLatin1(name)));
            return QByteArray();
        }
        if (data.isEmpty())
            return QByteArray();

        const Value parm = k < parms.size() ? parms.at(k) : Value();
        const Value predictor = entry(parm, "Predictor");
        if (!predictor.isNumber() || int(predictor.number) < 2)
            continue;
        const Value colours = entry(parm, "Colors");
        const Value bpc = entry(parm, "BitsPerComponent");
        const Value columns = entry(parm, "Columns");
        data = unpredict(data, int(predictor.number),
                         colours.isNumber() ? int(colours.number) : 1,
                         bpc.isNumber() ? int(bpc.number) : 8,
                         columns.isNumber() ? int(columns.number) : 1);
        if (data.isEmpty()) {
            say(QStringLiteral("a stream using /Predictor %1 was not read")
                        .arg(int(predictor.number)));
            return QByteArray();
        }
    }
    return data;
}

void File::collect(const Value &node, QVector<Value> *out, QSet<int> *seen, int depth) const
{
    if (node.kind != Value::Dict && node.kind != Value::Stream)
        return;
    if (depth > 32)
        return;
    const Value kids = entry(node, "Kids");
    if (entry(node, "Type").bytes == "Page" || kids.kind != Value::Array) {
        out->push_back(node);
        return;
    }
    for (const Value &kidRef : kids.array) {
        // A page tree that points at itself is a file we will not loop on.
        if (kidRef.kind == Value::Ref) {
            if (seen->contains(kidRef.ref))
                continue;
            seen->insert(kidRef.ref);
        }
        Value kid = resolve(kidRef);
        if (kid.kind != Value::Dict && kid.kind != Value::Stream)
            continue;
        // The four inheritable keys, pushed down here so a page dictionary is
        // complete on its own and the walk below needs no parent chain.
        for (const char *key : {"Resources", "MediaBox", "CropBox", "Rotate"}) {
            if (!kid.dict.contains(key) && node.dict.contains(key))
                kid.dict.insert(key, node.dict.value(key));
        }
        collect(kid, out, seen, depth + 1);
    }
}

QVector<Value> File::pages() const
{
    QVector<Value> out;
    QSet<int> seen;
    for (auto it = m_objects.cbegin(); it != m_objects.cend(); ++it) {
        if (entry(it.value(), "Type").bytes != "Catalog")
            continue;
        const Value root = entry(it.value(), "Pages");
        collect(root, &out, &seen, 0);
        if (!out.isEmpty())
            return out;
    }

    // No catalogue, or one whose page tree led nowhere. Every `/Type /Page` in
    // object-number order is the fallback, and it is the right one: object
    // numbers ascend with the pages in every writer's output, and a file with
    // a broken catalogue is exactly the file somebody is trying to rescue.
    for (auto it = m_objects.cbegin(); it != m_objects.cend(); ++it) {
        if (entry(it.value(), "Type").bytes == "Page")
            out.push_back(it.value());
    }
    return out;
}

/** The page's box in points, as (x0, y0, width, height). */
QRectF boxOf(const File &f, const Value &page)
{
    const Value box = f.entry(page, "MediaBox");
    if (box.kind == Value::Array && box.array.size() == 4) {
        qreal v[4] = {0, 0, 0, 0};
        bool ok = true;
        for (int i = 0; i < 4; ++i) {
            const Value n = f.resolve(box.array.at(i));
            if (!n.isNumber()) {
                ok = false;
                break;
            }
            v[i] = n.number;
        }
        if (ok) {
            const QRectF r = QRectF(QPointF(qMin(v[0], v[2]), qMin(v[1], v[3])),
                                    QPointF(qMax(v[0], v[2]), qMax(v[1], v[3])));
            if (r.width() > 1 && r.height() > 1)
                return r;
        }
    }
    // A4, which is what Document::blank() is and what a file with no box
    // almost certainly meant.
    return QRectF(0, 0, 595.276, 841.89);
}

/** Every content stream of @a page, concatenated. `/Contents` is one stream or
 *  an array of them, and the split is arbitrary — a single operator is allowed
 *  to straddle two — so they are joined before a token is read. */
QByteArray contentOf(const File &f, const Value &page)
{
    const Value contents = f.entry(page, "Contents");
    if (contents.kind == Value::Stream)
        return f.decoded(contents);
    if (contents.kind != Value::Array)
        return QByteArray();
    QByteArray out;
    for (const Value &one : contents.array) {
        const Value stream = f.resolve(one);
        if (stream.kind != Value::Stream)
            continue;
        if (!out.isEmpty())
            out += '\n';
        out += f.decoded(stream);
    }
    return out;
}

/** The lookups `PageStream` needs, bound to one page's `/Resources`. */
PageStream::Lookup lookupFor(const File &f, const Value &page)
{
    PageStream::Lookup l;
    const Value resources = f.entry(page, "Resources");

    l.extGState = [&f, resources](const QByteArray &name, qreal *fill, qreal *stroke,
                                  bool *softMask) {
        const Value all = f.entry(resources, "ExtGState");
        const Value one = f.entry(all, name.constData());
        if (one.kind != Value::Dict)
            return false;
        const Value ca = f.entry(one, "ca");
        const Value upperCa = f.entry(one, "CA");
        if (ca.isNumber())
            *fill = qBound(0.0, ca.number, 1.0);
        if (upperCa.isNumber())
            *stroke = qBound(0.0, upperCa.number, 1.0);
        const Value mask = f.entry(one, "SMask");
        *softMask = mask.kind == Value::Dict || mask.kind == Value::Stream;
        return true;
    };

    l.xObject = [&f, resources](const QByteArray &name, QByteArray *content, QTransform *matrix,
                                bool *isImage) {
        const Value all = f.entry(resources, "XObject");
        const Value one = f.entry(all, name.constData());
        if (one.kind != Value::Stream)
            return false;
        if (f.entry(one, "Subtype").bytes == "Image") {
            *isImage = true;
            return true;
        }
        *isImage = false;
        *content = f.decoded(one);
        const Value m = f.entry(one, "Matrix");
        if (m.kind == Value::Array && m.array.size() == 6) {
            qreal v[6] = {1, 0, 0, 1, 0, 0};
            for (int i = 0; i < 6; ++i) {
                const Value n = f.resolve(m.array.at(i));
                if (n.isNumber())
                    v[i] = n.number;
            }
            *matrix = QTransform(v[0], v[1], v[2], v[3], v[4], v[5]);
        }
        return true;
    };
    return l;
}

/** The page's own space onto document pixels: points to pixels, the y-axis
 *  turned over, and the box's own origin brought to the top left.
 *
 *  `/Rotate` is folded in here as well, because a page that says it is turned
 *  is turned for everything on it and doing it per object would turn each one
 *  about its own centre. */
QTransform baseFor(const QRectF &box, int rotate)
{
    const QTransform flip(kPxPerPt, 0, 0, -kPxPerPt, -box.left() * kPxPerPt,
                          box.bottom() * kPxPerPt);
    const int turns = ((rotate / 90) % 4 + 4) % 4;
    if (turns == 0)
        return flip;
    const qreal w = box.width() * kPxPerPt;
    const qreal h = box.height() * kPxPerPt;
    // A clockwise turn on the page, then the result moved back into the first
    // quadrant — the same two steps §22.3's auto-rotation takes.
    QTransform turn;
    switch (turns) {
    case 1: turn = QTransform(0, 1, -1, 0, h, 0); break;
    case 2: turn = QTransform(-1, 0, 0, -1, w, h); break;
    default: turn = QTransform(0, -1, 1, 0, 0, w); break;
    }
    return Geom::mul(turn, flip);
}

/** @a page rendered by Qt's PDF module and placed as one picture node.
 *
 *  Qt's module and not ours: it is the whole reason the placed route is three
 *  lines rather than a font engine, and it is the one piece of this importer
 *  that reads the file twice (once as bytes, once as a page). */
bool placePage(QPdfDocument *rendered, int index, Document *d, Page *page, qreal dpi)
{
    if (!rendered || index < 0 || index >= rendered->pageCount())
        return false;
    const QSizeF pts = rendered->pagePointSize(index);
    if (pts.isEmpty())
        return false;
    const QSize pixels(qMax(1, qRound(pts.width() / 72.0 * dpi)),
                       qMax(1, qRound(pts.height() / 72.0 * dpi)));
    const QImage img = rendered->render(index, pixels);
    if (img.isNull())
        return false;

    Node n;
    n.id = d->takeId();
    n.type = NodeType::Picture;
    n.name = QCoreApplication::translate("Pdf", "Page %1").arg(index + 1);
    // Embedded and not linked: there is no file on disk holding these pixels —
    // they were rendered a moment ago — so a link would point at nothing and
    // the page would be blank the next time the document opened.
    n.pic.linked = false;
    n.pic.asset = Raster::storeImage(d, img);
    n.pic.pixelSize = img.size();
    n.pic.dpi = dpi;
    if (n.pic.asset.isEmpty())
        return false;
    // The frame is the page, not the pixel count: a placed page covers the
    // page it came from whatever it was rendered at, which is what makes the
    // dpi a quality knob and not a size.
    n.w = pts.width() * kPxPerPt;
    n.h = pts.height() * kPxPerPt;
    page->layers[0].children.push_back(n);
    return true;
}

/** `1–3, 5, 7` — a page list as runs, because a 64-page document that lost the
 *  same thing on every page should read as one fact and not as sixty-four. */
QString pageRanges(const QVector<int> &pages)
{
    QStringList parts;
    for (int i = 0; i < pages.size();) {
        int j = i;
        while (j + 1 < pages.size() && pages.at(j + 1) == pages.at(j) + 1)
            ++j;
        if (j == i)
            parts << QString::number(pages.at(i));
        else if (j == i + 1)
            parts << QString::number(pages.at(i)) << QString::number(pages.at(j));
        else
            parts << QStringLiteral("%1–%2").arg(pages.at(i)).arg(pages.at(j));
        i = j + 1;
    }
    return parts.join(QStringLiteral(", "));
}

/** Per-page notes, kept by what they **say** rather than by which page said
 *  it, so the pages that agree are named together. First-seen order, not
 *  alphabetical: the first thing a page lost is the first thing to read. */
class Notes
{
public:
    void add(int page, const QString &text)
    {
        for (auto &entry : m_entries) {
            if (entry.first != text)
                continue;
            if (!entry.second.contains(page))
                entry.second.push_back(page);
            return;
        }
        m_entries.push_back({text, {page}});
    }

    /** Into @a out, one line per distinct note. @a single drops the page
     *  prefix entirely — on a one-page document "page 1:" is noise. */
    void drainInto(QStringList *out, bool single) const
    {
        if (!out)
            return;
        for (const auto &entry : m_entries) {
            const QString line = single ? entry.first
                    : entry.second.size() == 1
                    ? QCoreApplication::translate("Pdf", "page %1: %2")
                              .arg(pageRanges(entry.second), entry.first)
                    : QCoreApplication::translate("Pdf", "pages %1: %2")
                              .arg(pageRanges(entry.second), entry.first);
            if (!out->contains(line))
                out->append(line);
        }
    }

private:
    QVector<QPair<QString, QVector<int>>> m_entries;
};

QString kindsOf(const PageStream::Refusals &r)
{
    QStringList kinds;
    if (r.text)
        kinds << QStringLiteral("text");
    if (r.image)
        kinds << QStringLiteral("images");
    if (r.shading)
        kinds << QStringLiteral("shadings");
    if (r.pattern)
        kinds << QStringLiteral("patterns");
    if (r.softMask)
        kinds << QStringLiteral("a soft mask");
    if (r.unknown)
        kinds << QStringLiteral("operators this reader has not got");
    return kinds.join(QStringLiteral(", "));
}

} // namespace

int Outcome::vectorPages() const
{
    return int(std::count(routes.cbegin(), routes.cend(), Route::Vector));
}

int Outcome::placedPages() const
{
    return int(std::count(routes.cbegin(), routes.cend(), Route::Placed));
}

QString Outcome::summary() const
{
    const int vector = vectorPages();
    const int placed = placedPages();
    if (routes.isEmpty())
        return QString();
    if (routes.size() == 1) {
        return placed ? QCoreApplication::translate("Pdf", "1 page, placed as a picture")
                      : QCoreApplication::translate("Pdf", "1 page, as shapes");
    }
    if (!placed)
        return QCoreApplication::translate("Pdf", "%1 pages, all as shapes").arg(routes.size());
    if (!vector)
        return QCoreApplication::translate("Pdf", "%1 pages, all placed as pictures")
                .arg(routes.size());
    return QCoreApplication::translate("Pdf", "%1 pages — %2 as shapes, %3 placed as pictures")
            .arg(routes.size())
            .arg(vector)
            .arg(placed);
}

bool isPdf(const QString &path)
{
    return QFileInfo(path).suffix().compare(QStringLiteral("pdf"), Qt::CaseInsensitive) == 0;
}

bool read(const QByteArray &bytes, Document *out, const Options &o, Outcome *outcome,
          QString *error, QStringList *warnings)
{
    const auto fail = [error](const QString &why) {
        if (error)
            *error = why;
        return false;
    };
    if (!bytes.startsWith("%PDF-")) {
        // Checked, because a file that is not a PDF at all should say so
        // rather than come back as a document with no pages.
        return fail(QCoreApplication::translate(
                "Pdf", "This file does not begin with %PDF-, so it is not a PDF."));
    }

    File file(bytes, warnings);
    file.scan();
    const QVector<Value> pageObjects = file.pages();
    if (pageObjects.isEmpty()) {
        return fail(QCoreApplication::translate(
                "Pdf", "No pages were found in this PDF. Its object structure could not be "
                       "read — if another reader opens it, saving a copy from there and "
                       "importing that is the way through."));
    }

    const int count = o.maxPages > 0 ? qMin(o.maxPages, int(pageObjects.size()))
                                     : int(pageObjects.size());
    const auto say = [warnings](const QString &note) {
        if (warnings && !warnings->contains(note))
            warnings->append(note);
    };
    if (count < pageObjects.size()) {
        say(QCoreApplication::translate("Pdf",
                                        "only the first %1 of %2 pages were imported")
                    .arg(count)
                    .arg(pageObjects.size()));
    }

    // The renderer is built once and only when a page actually needs placing —
    // it parses the file a second time, which is not worth doing for a
    // document that comes in entirely as shapes.
    QBuffer buffer;
    buffer.setData(bytes);
    QPdfDocument rendered;
    bool rendererTried = false;
    const auto renderer = [&]() -> QPdfDocument * {
        if (!rendererTried) {
            rendererTried = true;
            buffer.open(QIODevice::ReadOnly);
            // `load(QIODevice*)` returns nothing, so the status is the answer.
            // A buffer is not sequential, so Qt reads it through before this
            // returns and there is no load to wait for.
            rendered.load(&buffer);
        }
        return rendered.status() == QPdfDocument::Status::Ready ? &rendered : nullptr;
    };

    Document d = Document::blank();
    const Page blankPage = d.pages.first();
    d.pages.clear();
    Outcome result;
    Notes notes;

    for (int index = 0; index < count; ++index) {
        const Value &pageObject = pageObjects.at(index);
        const QRectF box = boxOf(file, pageObject);
        const Value rotate = file.entry(pageObject, "Rotate");
        const int turns = rotate.isNumber() ? int(rotate.number) : 0;
        const bool quarterTurned = (((turns / 90) % 4 + 4) % 4) % 2 == 1;

        Page page = blankPage;
        page.id = d.takeId();
        page.name = QCoreApplication::translate("Pdf", "Page %1").arg(index + 1);
        page.width = (quarterTurned ? box.height() : box.width()) * kPxPerPt;
        page.height = (quarterTurned ? box.width() : box.height()) * kPxPerPt;
        page.layers[0].id = d.takeId();
        page.layers[0].children.clear();

        QStringList pageWarnings;
        const PageStream::Lookup lookup = lookupFor(file, pageObject);
        const PageStream::Result marks =
                PageStream::run(contentOf(file, pageObject), PageStream::Spelling::Pdf,
                                baseFor(box, turns), lookup, &pageWarnings);

        // The decision, and the only place it is made: a page that lost
        // something is placed instead, because a logo imported without its
        // wordmark is a worse answer than a picture of the logo.
        const bool place = o.placeWhatCannotBeRead && marks.refused.any();
        bool placed = false;
        if (place)
            placed = placePage(renderer(), index, &d, &page, o.placedDpi);

        if (placed) {
            notes.add(index + 1,
                      QCoreApplication::translate("Pdf",
                                                  "placed as a picture at %1 dpi rather than "
                                                  "imported as shapes — %2 on it")
                              .arg(o.placedDpi)
                              .arg(kindsOf(marks.refused)));
            result.routes.push_back(Route::Placed);
        } else {
            for (const Node &n : marks.nodes) {
                Node copy = n;
                copy.id = d.takeId();
                page.layers[0].children.push_back(copy);
            }
            if (place) {
                // The placed route was wanted and was not available — Qt's PDF
                // module refused the file. Said out loud, because the page in
                // the window is then short of what the notes below name.
                notes.add(index + 1,
                          QCoreApplication::translate(
                                  "Pdf", "could not be rendered either, so only the %1 "
                                         "shape(s) already read came in")
                                  .arg(marks.nodes.size()));
            }
            for (const QString &w : pageWarnings)
                notes.add(index + 1, w);
            result.routes.push_back(Route::Vector);
        }
        d.pages.push_back(page);
    }

    notes.drainInto(warnings, count == 1);

    d.title = QString();
    reseedNextId(&d);
    *out = d;
    if (outcome)
        *outcome = result;
    if (error)
        error->clear();
    return true;
}

bool load(const QString &path, Document *out, const Options &o, Outcome *outcome, QString *error,
          QStringList *warnings)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (error)
            *error = f.errorString();
        return false;
    }
    if (!read(f.readAll(), out, o, outcome, error, warnings))
        return false;
    out->title = QFileInfo(path).completeBaseName();
    return true;
}

} // namespace Pdf
