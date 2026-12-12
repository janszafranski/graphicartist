#include "PageStream.h"

#include "doc/Curve.h"
#include "geom/Geom.h"

#include <QHash>
#include <QPainterPath>
#include <QtMath>

namespace PageStream {
namespace {

using namespace Doc;

/** PostScript and PDF both measure in points; a document pixel is 1/96 inch
 *  (FORMATS §1). The factor lives in the caller's `base`, and this is only for
 *  turning a line width into one. */
qreal averageScale(const QTransform &t)
{
    // The same measure the EPS writer uses for a stroke: the mean of the two
    // axis scales, which is the only single number a non-uniform matrix has to
    // offer and is what a pen width in one dimension can be.
    const Geom::Decomposed d = Geom::decompose(t);
    return (qAbs(d.scaleX) + qAbs(d.scaleY)) / 2.0;
}

// ------------------------------------------------------------- the tokens ---

/** One lexical item. The two spellings share a lexer: PostScript's tokens are
 *  PDF's plus procedure braces, and PDF's are PostScript's plus `<<`/`>>`. A
 *  lexer that accepted only one of them would have to be written twice. */
struct Token
{
    enum Kind {
        End,
        Number,
        Name,      // /DeviceRGB — `text` is "DeviceRGB"
        Text,      // (hello) or <68656c6c6f> — `text` is the bytes
        Keyword,   // m, curveto, f* — an operator, or a name defined in a prolog
        ArrayOpen, // [
        ArrayClose,
        DictOpen, // <<
        DictClose,
        ProcOpen, // { — PostScript only
        ProcClose
    };
    Kind kind = End;
    qreal number = 0;
    QByteArray text;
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

class Lexer
{
public:
    explicit Lexer(const QByteArray &bytes) : m_b(bytes) { }

    int pos() const { return m_i; }
    void seek(int to) { m_i = qBound(0, to, int(m_b.size())); }

    Token next()
    {
        skip();
        Token t;
        if (m_i >= m_b.size())
            return t;
        const char c = m_b.at(m_i);
        if (c == '[' || c == ']' || c == '{' || c == '}') {
            ++m_i;
            t.kind = c == '[' ? Token::ArrayOpen
                    : c == ']' ? Token::ArrayClose
                    : c == '{' ? Token::ProcOpen
                               : Token::ProcClose;
            return t;
        }
        if (c == '<' && m_i + 1 < m_b.size() && m_b.at(m_i + 1) == '<') {
            m_i += 2;
            t.kind = Token::DictOpen;
            return t;
        }
        if (c == '>' && m_i + 1 < m_b.size() && m_b.at(m_i + 1) == '>') {
            m_i += 2;
            t.kind = Token::DictClose;
            return t;
        }
        if (c == '/') {
            ++m_i;
            t.kind = Token::Name;
            t.text = regular();
            return t;
        }
        if (c == '(') {
            t.kind = Token::Text;
            t.text = literalString();
            return t;
        }
        if (c == '<') {
            t.kind = Token::Text;
            t.text = hexString();
            return t;
        }
        if (c == '+' || c == '-' || c == '.' || (c >= '0' && c <= '9')) {
            const QByteArray word = regular();
            bool ok = false;
            const double v = word.toDouble(&ok);
            if (ok) {
                t.kind = Token::Number;
                t.number = v;
                return t;
            }
            // "6.-2" and friends: a number this reader cannot read is a
            // keyword rather than a silent zero, so it is named downstream.
            t.kind = Token::Keyword;
            t.text = word;
            return t;
        }
        // A lone delimiter we have no rule for — ')' or '>' out of place. Step
        // over it rather than looping forever on it.
        if (isDelimiter(c)) {
            ++m_i;
            return next();
        }
        t.kind = Token::Keyword;
        t.text = regular();
        if (t.text.isEmpty()) {
            ++m_i;
            return next();
        }
        return t;
    }

private:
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

    /** A run of regular characters — everything up to whitespace or a
     *  delimiter. Both spellings define a token boundary that way. */
    QByteArray regular()
    {
        const int from = m_i;
        while (m_i < m_b.size() && !isWhite(m_b.at(m_i)) && !isDelimiter(m_b.at(m_i)))
            ++m_i;
        return m_b.mid(from, m_i - from);
    }

    QByteArray literalString()
    {
        ++m_i; // (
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
                case '\n': break; // a line continuation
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
            if (c == '(') {
                ++depth;
            } else if (c == ')') {
                if (--depth == 0)
                    break;
            }
            out += c;
        }
        return out;
    }

    QByteArray hexString()
    {
        ++m_i; // <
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
        if (hi >= 0) // an odd digit count means a trailing zero, per both specs
            out += char(hi << 4);
        return out;
    }

    const QByteArray &m_b;
    int m_i = 0;
};

// -------------------------------------------------------- the two tables ---
//
// Every operator this reader has, in one place, keyed by PDF's spelling —
// which is the shorter of the two and is also the one cairo's EPS prolog
// chooses, so it is the natural internal name. `kPostScript` maps PostScript's
// spelling onto it. An operator in neither table is refused by name.

enum class Op {
    // path construction
    MoveTo,
    LineTo,
    CurveTo,
    CurveToV, // v — the first control point is the current point
    CurveToY, // y — the second control point is the end point
    Close,
    Rect,
    RelMoveTo,
    RelLineTo,
    RelCurveTo,
    NewPath,
    // painting
    Fill,
    FillEvenOdd,
    Stroke,
    CloseStroke,
    FillStroke,
    FillStrokeEvenOdd,
    CloseFillStroke,
    CloseFillStrokeEvenOdd,
    EndPath,
    RectFill,
    RectStroke,
    // clipping
    Clip,
    ClipEvenOdd,
    RectClip,
    // state
    Save,
    Restore,
    Concat,
    Translate,
    Scale,
    Rotate,
    SetMatrix,
    LineWidth,
    LineCap,
    LineJoin,
    MitreLimit,
    Dash,
    Flatness,
    Intent,
    ExtGState,
    // colour
    Grey,
    GreyStroke,
    Rgb,
    RgbStroke,
    Cmyk,
    CmykStroke,
    ColourSpace,
    ColourSpaceStroke,
    Colour,
    ColourStroke,
    // things with no node to become
    XObject,
    InlineImage,
    Shading,
    BeginText,
    EndText,
    TextOp,
    ImageOp,
    // ignored on purpose
    MarkedContent,
    Compatibility,
    ShowPage,
    /** A PostScript operator that only exists because an EPS is a program:
     *  `def`, `dup`, `exch`, `ifelse`, `forall`. Reaching one means the file
     *  is outside the subset §39.4 describes, and it is named. */
    Program
};

const QHash<QByteArray, Op> &pdfOps()
{
    static const QHash<QByteArray, Op> t = {
        {"m", Op::MoveTo},         {"l", Op::LineTo},
        {"c", Op::CurveTo},        {"v", Op::CurveToV},
        {"y", Op::CurveToY},       {"h", Op::Close},
        {"re", Op::Rect},

        {"f", Op::Fill},           {"F", Op::Fill},
        {"f*", Op::FillEvenOdd},   {"S", Op::Stroke},
        {"s", Op::CloseStroke},    {"B", Op::FillStroke},
        {"B*", Op::FillStrokeEvenOdd},
        {"b", Op::CloseFillStroke},
        {"b*", Op::CloseFillStrokeEvenOdd},
        {"n", Op::EndPath},

        {"W", Op::Clip},           {"W*", Op::ClipEvenOdd},

        {"q", Op::Save},           {"Q", Op::Restore},
        {"cm", Op::Concat},        {"w", Op::LineWidth},
        {"J", Op::LineCap},        {"j", Op::LineJoin},
        {"M", Op::MitreLimit},     {"d", Op::Dash},
        {"i", Op::Flatness},       {"ri", Op::Intent},
        {"gs", Op::ExtGState},

        {"g", Op::Grey},           {"G", Op::GreyStroke},
        {"rg", Op::Rgb},           {"RG", Op::RgbStroke},
        {"k", Op::Cmyk},           {"K", Op::CmykStroke},
        {"cs", Op::ColourSpace},   {"CS", Op::ColourSpaceStroke},
        {"sc", Op::Colour},        {"scn", Op::Colour},
        {"SC", Op::ColourStroke},  {"SCN", Op::ColourStroke},

        {"Do", Op::XObject},       {"BI", Op::InlineImage},
        {"sh", Op::Shading},

        {"BT", Op::BeginText},     {"ET", Op::EndText},
        {"Tj", Op::TextOp},        {"TJ", Op::TextOp},
        {"'", Op::TextOp},         {"\"", Op::TextOp},
        {"Tf", Op::TextOp},        {"Td", Op::TextOp},
        {"TD", Op::TextOp},        {"Tm", Op::TextOp},
        {"T*", Op::TextOp},        {"Tc", Op::TextOp},
        {"Tw", Op::TextOp},        {"Tz", Op::TextOp},
        {"TL", Op::TextOp},        {"Ts", Op::TextOp},
        {"Tr", Op::TextOp},        {"d0", Op::TextOp},
        {"d1", Op::TextOp},

        {"BMC", Op::MarkedContent}, {"BDC", Op::MarkedContent},
        {"EMC", Op::MarkedContent}, {"MP", Op::MarkedContent},
        {"DP", Op::MarkedContent},  {"BX", Op::Compatibility},
        {"EX", Op::Compatibility},
    };
    return t;
}

/** PostScript's spelling of the same operators, as PDF's.
 *
 *  The entries that map to nothing in PDF — `translate`, `rotate`, `rectfill`,
 *  `showpage` — get an `Op` of their own above rather than being synthesised,
 *  because PostScript genuinely has operators PDF folds into `cm`. */
const QHash<QByteArray, Op> &postScriptOps()
{
    static const QHash<QByteArray, Op> t = {
        {"moveto", Op::MoveTo},        {"lineto", Op::LineTo},
        {"curveto", Op::CurveTo},      {"closepath", Op::Close},
        {"rmoveto", Op::RelMoveTo},    {"rlineto", Op::RelLineTo},
        {"rcurveto", Op::RelCurveTo},  {"newpath", Op::NewPath},

        {"fill", Op::Fill},            {"eofill", Op::FillEvenOdd},
        {"stroke", Op::Stroke},
        {"rectfill", Op::RectFill},    {"rectstroke", Op::RectStroke},

        {"clip", Op::Clip},            {"eoclip", Op::ClipEvenOdd},
        {"rectclip", Op::RectClip},

        {"gsave", Op::Save},           {"grestore", Op::Restore},
        {"concat", Op::Concat},
        {"translate", Op::Translate},  {"scale", Op::Scale},
        {"rotate", Op::Rotate},        {"setmatrix", Op::SetMatrix},
        {"setlinewidth", Op::LineWidth},
        {"setlinecap", Op::LineCap},   {"setlinejoin", Op::LineJoin},
        {"setmiterlimit", Op::MitreLimit},
        {"setdash", Op::Dash},         {"setflat", Op::Flatness},
        {"setstrokeadjust", Op::Flatness},

        {"setgray", Op::Grey},         {"setrgbcolor", Op::Rgb},
        {"setcmykcolor", Op::Cmyk},
        {"setcolor", Op::Colour},      {"setcolorspace", Op::ColourSpace},

        {"shfill", Op::Shading},
        {"image", Op::ImageOp},        {"imagemask", Op::ImageOp},
        {"colorimage", Op::ImageOp},

        {"show", Op::TextOp},          {"ashow", Op::TextOp},
        {"widthshow", Op::TextOp},     {"awidthshow", Op::TextOp},
        {"kshow", Op::TextOp},         {"xshow", Op::TextOp},
        {"glyphshow", Op::TextOp},     {"findfont", Op::TextOp},
        {"selectfont", Op::TextOp},    {"scalefont", Op::TextOp},
        {"setfont", Op::TextOp},       {"setcachedevice", Op::TextOp},
        {"charpath", Op::TextOp},

        {"showpage", Op::ShowPage},    {"copypage", Op::ShowPage},
        {"pdfmark", Op::MarkedContent},

        // An EPS is a program, and these are the operators that make it one.
        // Reaching any of them means the file is outside the subset, which is
        // said rather than stepped over.
        {"def", Op::Program},          {"bind", Op::Program},
        {"load", Op::Program},         {"exec", Op::Program},
        {"if", Op::Program},           {"ifelse", Op::Program},
        {"for", Op::Program},          {"forall", Op::Program},
        {"repeat", Op::Program},       {"loop", Op::Program},
        {"exch", Op::Program},         {"dup", Op::Program},
        {"pop", Op::Program},          {"roll", Op::Program},
        {"index", Op::Program},        {"copy", Op::Program},
        {"astore", Op::Program},       {"aload", Op::Program},
        {"array", Op::Program},        {"dict", Op::Program},
        {"begin", Op::Program},        {"end", Op::Program},
        {"get", Op::Program},          {"put", Op::Program},
        {"currentpoint", Op::Program}, {"where", Op::Program},
        {"matrix", Op::Program},       {"concatmatrix", Op::Program},
    };
    return t;
}

// ------------------------------------------------------ the graphics state ---

struct GState
{
    QTransform ctm;
    Paint fill = Paint::solid(Qt::black);
    Paint strokePaint = Paint::solid(Qt::black);
    /** In the stream's own units, turned into document pixels at paint time —
     *  which is the only moment the matrix it is measured against is known. */
    qreal lineWidth = 1.0;
    bool hairline = false;
    Qt::PenCapStyle cap = Qt::FlatCap;
    Qt::PenJoinStyle join = Qt::MiterJoin;
    qreal mitre = 4.0;
    QVector<qreal> dashLengths; // stream units, as the file gives them
    /** The clip in document pixels, or an empty path for none. */
    QPainterPath clip;
};

class Machine
{
public:
    Machine(Spelling spelling, const QTransform &base, const Lookup &lookup,
            QStringList *warnings)
        : m_spelling(spelling), m_lookup(lookup), m_warnings(warnings)
    {
        m_gs.ctm = base;
        m_base = base;
    }

    void run(const QByteArray &bytes, int depth = 0);

    Result take()
    {
        Result r;
        r.nodes = std::move(m_nodes);
        r.refused = m_refused;
        return r;
    }

private:
    // --- operands ---------------------------------------------------------

    struct Operand
    {
        enum Kind { Number, Name, Text, Array } kind = Number;
        qreal number = 0;
        QByteArray text;
        QVector<qreal> array;
    };

    void push(const Operand &o)
    {
        // A stream that pushes without ever consuming is a stream we are
        // misreading; the cap keeps that from becoming a memory fault.
        if (m_stack.size() < 512)
            m_stack.push_back(o);
    }

    /** The last @a n numbers, oldest first, or an empty vector when there are
     *  not that many — which makes a malformed operator paint nothing rather
     *  than paint at zero. */
    QVector<qreal> numbers(int n) const
    {
        QVector<qreal> out;
        if (m_stack.size() < n)
            return out;
        for (int i = m_stack.size() - n; i < m_stack.size(); ++i) {
            if (m_stack.at(i).kind != Operand::Number)
                return {};
            out << m_stack.at(i).number;
        }
        return out;
    }

    /** Every trailing number on the stack, oldest first — what `sc`/`scn` and
     *  PostScript's `setcolor` take, whose operand count *is* the colour
     *  space. */
    QVector<qreal> trailingNumbers() const
    {
        QVector<qreal> out;
        for (int i = m_stack.size() - 1; i >= 0; --i) {
            if (m_stack.at(i).kind != Operand::Number)
                break;
            out.prepend(m_stack.at(i).number);
        }
        return out;
    }

    void say(const QString &note)
    {
        if (m_warnings && !m_warnings->contains(note))
            m_warnings->append(note);
    }

    // --- geometry ---------------------------------------------------------

    QPointF map(qreal x, qreal y) const { return m_gs.ctm.map(QPointF(x, y)); }

    void moveTo(QPointF world)
    {
        m_cmds.push_back({'M', {}, {}, world});
        m_path.moveTo(world);
        m_current = world;
        m_subpathStart = world;
        m_hasCurrent = true;
    }

    void lineTo(QPointF world)
    {
        if (!m_hasCurrent) {
            moveTo(world);
            return;
        }
        m_cmds.push_back({'L', {}, {}, world});
        m_path.lineTo(world);
        m_current = world;
    }

    void curveTo(QPointF c1, QPointF c2, QPointF to)
    {
        if (!m_hasCurrent)
            moveTo(c1);
        m_cmds.push_back({'C', c1, c2, to});
        m_path.cubicTo(c1, c2, to);
        m_current = to;
    }

    void closePath()
    {
        if (!m_hasCurrent)
            return;
        m_cmds.push_back({'Z', {}, {}, {}});
        m_path.closeSubpath();
        m_current = m_subpathStart;
    }

    void rect(qreal x, qreal y, qreal w, qreal h)
    {
        moveTo(map(x, y));
        lineTo(map(x + w, y));
        lineTo(map(x + w, y + h));
        lineTo(map(x, y + h));
        closePath();
    }

    void clearPath()
    {
        m_cmds.clear();
        m_path = QPainterPath();
        m_hasCurrent = false;
        m_pendingClip = 0;
    }

    void paint(bool filled, bool stroked, bool evenOdd);
    void applyPendingClip(bool evenOdd);

    // --- operators --------------------------------------------------------

    void apply(Op op, const QByteArray &spelling, int depth);

    Spelling m_spelling;
    Lookup m_lookup;
    QStringList *m_warnings;

    QTransform m_base;
    GState m_gs;
    QVector<GState> m_saved;

    QVector<Operand> m_stack;
    QVector<PathCmd> m_cmds; // document pixels
    QPainterPath m_path;     // the same path, for clipping
    QPointF m_current, m_subpathStart;
    bool m_hasCurrent = false;
    /** 0 none, 1 non-zero, 2 even-odd — `W` and `W*` take effect at the next
     *  painting operator, which is what makes `W n` a clip that draws nothing. */
    int m_pendingClip = 0;

    QVector<Node> m_nodes;
    Refusals m_refused;
};

void Machine::applyPendingClip(bool evenOdd)
{
    if (!m_pendingClip)
        return;
    QPainterPath p = m_path;
    p.setFillRule(evenOdd ? Qt::OddEvenFill : Qt::WindingFill);
    if (!p.isEmpty())
        m_gs.clip = m_gs.clip.isEmpty() ? p : m_gs.clip.intersected(p);
    m_pendingClip = 0;
}

void Machine::paint(bool filled, bool stroked, bool evenOdd)
{
    if (m_pendingClip)
        applyPendingClip(m_pendingClip == 2);

    if (m_cmds.isEmpty() || (!filled && !stroked)) {
        clearPath();
        return;
    }

    Node n;
    n.type = NodeType::Path;
    n.cmds = m_cmds;
    n.evenOdd = evenOdd;
    n.name = QStringLiteral("Path");
    n.fill = filled ? m_gs.fill : Paint::none();
    n.stroke.paint = stroked ? m_gs.strokePaint : Paint::none();
    if (stroked) {
        const qreal scale = averageScale(m_gs.ctm);
        n.stroke.hairline = m_gs.hairline;
        // A width of zero is PDF's and PostScript's "thinnest line the device
        // can draw", which is §10.3's hairline and not a width of zero — a
        // stroke 0 document pixels wide would simply vanish.
        n.stroke.width = m_gs.hairline ? 1.0 : qMax(m_gs.lineWidth * scale, 1e-4);
        n.stroke.cap = m_gs.cap;
        n.stroke.join = m_gs.join;
        n.stroke.mitre = m_gs.mitre;
        // Ours are multiples of the width (FORMATS §13.5); the file's are
        // lengths, so they are divided by the width once, here.
        n.stroke.dash.clear();
        if (n.stroke.width > 0) {
            for (qreal d : m_gs.dashLengths)
                n.stroke.dash << (d * scale) / n.stroke.width;
        }
    }
    // A clip that does not actually cut this shape is **not** carried. Cairo
    // opens almost every page with a `rectclip` of the whole page, and taking
    // that literally would give every object on every imported page a §7.20
    // clip the user cannot see, cannot have wanted, and would have to Release
    // one at a time. The node's own transform is the identity — its geometry is
    // already in document pixels — so the clip needs no change of space.
    if (!m_gs.clip.isEmpty() && !m_gs.clip.contains(m_path.boundingRect()))
        n.clip = Curve::fromPainterPath(m_gs.clip);
    m_nodes.push_back(n);
    clearPath();
}

void Machine::apply(Op op, const QByteArray &spelling, int depth)
{
    switch (op) {
    // --- path construction -------------------------------------------------
    case Op::MoveTo:
        if (const QVector<qreal> a = numbers(2); !a.isEmpty())
            moveTo(map(a[0], a[1]));
        break;
    case Op::LineTo:
        if (const QVector<qreal> a = numbers(2); !a.isEmpty())
            lineTo(map(a[0], a[1]));
        break;
    case Op::CurveTo:
        if (const QVector<qreal> a = numbers(6); !a.isEmpty())
            curveTo(map(a[0], a[1]), map(a[2], a[3]), map(a[4], a[5]));
        break;
    case Op::CurveToV:
        // v: the first control point is the current point, so the curve leaves
        // where it is going rather than where it was told.
        if (const QVector<qreal> a = numbers(4); !a.isEmpty()) {
            const QPointF c2 = map(a[0], a[1]);
            const QPointF to = map(a[2], a[3]);
            curveTo(m_hasCurrent ? m_current : c2, c2, to);
        }
        break;
    case Op::CurveToY:
        if (const QVector<qreal> a = numbers(4); !a.isEmpty()) {
            const QPointF c1 = map(a[0], a[1]);
            const QPointF to = map(a[2], a[3]);
            curveTo(c1, to, to);
        }
        break;
    case Op::Close:
        closePath();
        break;
    case Op::Rect:
        if (const QVector<qreal> a = numbers(4); !a.isEmpty())
            rect(a[0], a[1], a[2], a[3]);
        break;
    case Op::RelMoveTo:
        if (const QVector<qreal> a = numbers(2); !a.isEmpty()) {
            // Relative in **user** space, so the delta is mapped as a vector
            // and added to where the pen is — not mapped as a point.
            const QPointF d = m_gs.ctm.map(QPointF(a[0], a[1])) - m_gs.ctm.map(QPointF(0, 0));
            moveTo((m_hasCurrent ? m_current : QPointF(0, 0)) + d);
        }
        break;
    case Op::RelLineTo:
        if (const QVector<qreal> a = numbers(2); !a.isEmpty()) {
            const QPointF d = m_gs.ctm.map(QPointF(a[0], a[1])) - m_gs.ctm.map(QPointF(0, 0));
            lineTo((m_hasCurrent ? m_current : QPointF(0, 0)) + d);
        }
        break;
    case Op::RelCurveTo:
        if (const QVector<qreal> a = numbers(6); !a.isEmpty()) {
            const QPointF o = m_gs.ctm.map(QPointF(0, 0));
            const QPointF from = m_hasCurrent ? m_current : QPointF(0, 0);
            curveTo(from + m_gs.ctm.map(QPointF(a[0], a[1])) - o,
                    from + m_gs.ctm.map(QPointF(a[2], a[3])) - o,
                    from + m_gs.ctm.map(QPointF(a[4], a[5])) - o);
        }
        break;
    case Op::NewPath:
        clearPath();
        break;

    // --- painting ----------------------------------------------------------
    case Op::Fill: paint(true, false, false); break;
    case Op::FillEvenOdd: paint(true, false, true); break;
    case Op::Stroke: paint(false, true, false); break;
    case Op::CloseStroke:
        closePath();
        paint(false, true, false);
        break;
    case Op::FillStroke: paint(true, true, false); break;
    case Op::FillStrokeEvenOdd: paint(true, true, true); break;
    case Op::CloseFillStroke:
        closePath();
        paint(true, true, false);
        break;
    case Op::CloseFillStrokeEvenOdd:
        closePath();
        paint(true, true, true);
        break;
    case Op::EndPath:
        // `W n` is the whole reason this is not just "clear the path": the
        // clip is taken and nothing is drawn.
        if (m_pendingClip)
            applyPendingClip(m_pendingClip == 2);
        clearPath();
        break;
    case Op::RectFill:
        if (const QVector<qreal> a = numbers(4); !a.isEmpty()) {
            clearPath();
            rect(a[0], a[1], a[2], a[3]);
            paint(true, false, false);
        }
        break;
    case Op::RectStroke:
        if (const QVector<qreal> a = numbers(4); !a.isEmpty()) {
            clearPath();
            rect(a[0], a[1], a[2], a[3]);
            paint(false, true, false);
        }
        break;

    // --- clipping ----------------------------------------------------------
    case Op::Clip:
        m_pendingClip = 1;
        if (m_spelling == Spelling::PostScript) {
            // PostScript's `clip` takes effect at once and leaves the path
            // alone; PDF's `W` waits for the painting operator.
            applyPendingClip(false);
        }
        break;
    case Op::ClipEvenOdd:
        m_pendingClip = 2;
        if (m_spelling == Spelling::PostScript)
            applyPendingClip(true);
        break;
    case Op::RectClip:
        if (const QVector<qreal> a = numbers(4); !a.isEmpty()) {
            const QVector<PathCmd> keep = m_cmds;
            const QPainterPath keepPath = m_path;
            clearPath();
            rect(a[0], a[1], a[2], a[3]);
            m_pendingClip = 1;
            applyPendingClip(false);
            m_cmds = keep;
            m_path = keepPath;
        }
        break;

    // --- state -------------------------------------------------------------
    case Op::Save:
        if (m_saved.size() < 64)
            m_saved.push_back(m_gs);
        break;
    case Op::Restore:
        if (!m_saved.isEmpty())
            m_gs = m_saved.takeLast();
        break;
    case Op::Concat: {
        QVector<qreal> a;
        if (!m_stack.isEmpty() && m_stack.last().kind == Operand::Array
            && m_stack.last().array.size() == 6) {
            a = m_stack.last().array; // PostScript's `[a b c d e f] concat`
        } else {
            a = numbers(6); // PDF's `a b c d e f cm`, and cairo's EPS alias
        }
        if (a.size() == 6) {
            const QTransform m(a[0], a[1], a[2], a[3], a[4], a[5]);
            // The new matrix applies **before** the one already there: a
            // stream's `cm` is relative to the space it is written in.
            m_gs.ctm = Geom::mul(m_gs.ctm, m);
        }
        break;
    }
    case Op::Translate:
        if (const QVector<qreal> a = numbers(2); !a.isEmpty())
            m_gs.ctm = Geom::mul(m_gs.ctm, Geom::translate(a[0], a[1]));
        break;
    case Op::Scale:
        if (const QVector<qreal> a = numbers(2); !a.isEmpty())
            m_gs.ctm = Geom::mul(m_gs.ctm, Geom::scale(a[0], a[1]));
        break;
    case Op::Rotate:
        if (const QVector<qreal> a = numbers(1); !a.isEmpty()) {
            // PostScript rotates counter-clockwise in a y-up space, which is
            // the sense Geom::rotate already uses.
            m_gs.ctm = Geom::mul(m_gs.ctm, Geom::rotate(a[0]));
        }
        break;
    case Op::SetMatrix:
        // `setmatrix` replaces the CTM outright, discarding the base that put
        // the page on our own page. Honoured against the base rather than
        // against nothing, so the page does not fly off.
        if (!m_stack.isEmpty() && m_stack.last().kind == Operand::Array
            && m_stack.last().array.size() == 6) {
            const QVector<qreal> a = m_stack.last().array;
            m_gs.ctm = Geom::mul(m_base, QTransform(a[0], a[1], a[2], a[3], a[4], a[5]));
        }
        break;
    case Op::LineWidth:
        if (const QVector<qreal> a = numbers(1); !a.isEmpty()) {
            m_gs.lineWidth = qAbs(a[0]);
            m_gs.hairline = qFuzzyIsNull(a[0]);
        }
        break;
    case Op::LineCap:
        if (const QVector<qreal> a = numbers(1); !a.isEmpty())
            m_gs.cap = a[0] >= 2 ? Qt::SquareCap : a[0] >= 1 ? Qt::RoundCap : Qt::FlatCap;
        break;
    case Op::LineJoin:
        if (const QVector<qreal> a = numbers(1); !a.isEmpty())
            m_gs.join = a[0] >= 2 ? Qt::BevelJoin : a[0] >= 1 ? Qt::RoundJoin : Qt::MiterJoin;
        break;
    case Op::MitreLimit:
        if (const QVector<qreal> a = numbers(1); !a.isEmpty())
            m_gs.mitre = qMax(1.0, a[0]);
        break;
    case Op::Dash:
        m_gs.dashLengths.clear();
        for (int i = m_stack.size() - 1; i >= 0; --i) {
            if (m_stack.at(i).kind == Operand::Array) {
                for (qreal v : m_stack.at(i).array) {
                    if (v > 0)
                        m_gs.dashLengths << v;
                }
                break;
            }
        }
        break;
    case Op::Flatness:
    case Op::Intent:
        // Rendering hints. They change no geometry and no colour, so there is
        // nothing to carry and nothing to refuse.
        break;
    case Op::ExtGState: {
        QByteArray name;
        for (int i = m_stack.size() - 1; i >= 0; --i) {
            if (m_stack.at(i).kind == Operand::Name) {
                name = m_stack.at(i).text;
                break;
            }
        }
        qreal fa = 1.0, sa = 1.0;
        bool mask = false;
        if (name.isEmpty() || !m_lookup.extGState
            || !m_lookup.extGState(name, &fa, &sa, &mask)) {
            if (!name.isEmpty()) {
                m_refused.unknown = true;
                say(QStringLiteral("skipped a graphics state the file names and does not "
                                   "define: /%1")
                            .arg(QString::fromLatin1(name)));
            }
            break;
        }
        // §D's transparency is a property of the paint (FORMATS §13.2), so a
        // /ca lands on the fill and a /CA on the stroke and there is nothing
        // else to model.
        m_gs.fill.alpha = fa;
        m_gs.strokePaint.alpha = sa;
        if (mask) {
            m_refused.softMask = true;
            say(QStringLiteral("a soft mask was dropped: the page's /SMask has no field on an "
                               "object here, so the shapes under it came in unmasked"));
        }
        break;
    }

    // --- colour ------------------------------------------------------------
    case Op::Grey:
    case Op::GreyStroke:
        if (const QVector<qreal> a = numbers(1); !a.isEmpty()) {
            const QColor c = QColor::fromRgbF(qBound(0.0, a[0], 1.0), qBound(0.0, a[0], 1.0),
                                              qBound(0.0, a[0], 1.0));
            // PostScript has **one** current colour and PDF has two: the lower
            // case/upper case pair is PDF's whole distinction, so a PostScript
            // `setgray` sets both.
            if (op == Op::Grey || m_spelling == Spelling::PostScript)
                m_gs.fill = Paint::solid(c, m_gs.fill.alpha);
            if (op == Op::GreyStroke || m_spelling == Spelling::PostScript)
                m_gs.strokePaint = Paint::solid(c, m_gs.strokePaint.alpha);
        }
        break;
    case Op::Rgb:
    case Op::RgbStroke:
        if (const QVector<qreal> a = numbers(3); !a.isEmpty()) {
            const QColor c = QColor::fromRgbF(qBound(0.0, a[0], 1.0), qBound(0.0, a[1], 1.0),
                                              qBound(0.0, a[2], 1.0));
            if (op == Op::Rgb || m_spelling == Spelling::PostScript)
                m_gs.fill = Paint::solid(c, m_gs.fill.alpha);
            if (op == Op::RgbStroke || m_spelling == Spelling::PostScript)
                m_gs.strokePaint = Paint::solid(c, m_gs.strokePaint.alpha);
        }
        break;
    case Op::Cmyk:
    case Op::CmykStroke:
        if (const QVector<qreal> a = numbers(4); !a.isEmpty()) {
            // Four inks to three channels with no profile, which is the same
            // statement FORMATS §22.6 makes going the other way and for the
            // same reason: there is no ICC profile in this repository to do it
            // with (docs/THIRD-PARTY.md).
            const QColor c = QColor::fromCmykF(qBound(0.0, a[0], 1.0), qBound(0.0, a[1], 1.0),
                                               qBound(0.0, a[2], 1.0), qBound(0.0, a[3], 1.0))
                                     .toRgb();
            if (op == Op::Cmyk || m_spelling == Spelling::PostScript)
                m_gs.fill = Paint::solid(c, m_gs.fill.alpha);
            if (op == Op::CmykStroke || m_spelling == Spelling::PostScript)
                m_gs.strokePaint = Paint::solid(c, m_gs.strokePaint.alpha);
            say(QStringLiteral("a CMYK colour was converted to RGB without a profile: this "
                               "build embeds no ICC profile in either direction"));
        }
        break;
    case Op::ColourSpace:
    case Op::ColourSpaceStroke: {
        QByteArray name;
        for (int i = m_stack.size() - 1; i >= 0; --i) {
            if (m_stack.at(i).kind == Operand::Name) {
                name = m_stack.at(i).text;
                break;
            }
        }
        // Nothing is recorded, and that is the decision rather than an
        // omission: the colour that follows is read by the **operand count**
        // of its own `sc`/`scn`, which is right for the three device spaces
        // and right for an ICCBased space of one, three or four components
        // without having to resolve the dictionary it is declared in. A space
        // this reader could not have read any other way is the one below.
        if (name == "Pattern") {
            m_refused.pattern = true;
            say(QStringLiteral("a pattern colour space was dropped: the shapes painted with "
                               "it came in with their last flat colour"));
        }
        break;
    }
    case Op::Colour:
    case Op::ColourStroke: {
        const QVector<qreal> a = trailingNumbers();
        // A `scn` with a /Pattern name and no numbers is a tiling or shading
        // pattern; it is counted above and leaves the colour alone.
        if (a.isEmpty())
            break;
        QColor c;
        if (a.size() == 1)
            c = QColor::fromRgbF(qBound(0.0, a[0], 1.0), qBound(0.0, a[0], 1.0),
                                 qBound(0.0, a[0], 1.0));
        else if (a.size() == 3)
            c = QColor::fromRgbF(qBound(0.0, a[0], 1.0), qBound(0.0, a[1], 1.0),
                                 qBound(0.0, a[2], 1.0));
        else if (a.size() == 4)
            c = QColor::fromCmykF(qBound(0.0, a[0], 1.0), qBound(0.0, a[1], 1.0),
                                  qBound(0.0, a[2], 1.0), qBound(0.0, a[3], 1.0))
                        .toRgb();
        else
            break;
        if (op == Op::Colour || m_spelling == Spelling::PostScript)
            m_gs.fill = Paint::solid(c, m_gs.fill.alpha);
        if (op == Op::ColourStroke || m_spelling == Spelling::PostScript)
            m_gs.strokePaint = Paint::solid(c, m_gs.strokePaint.alpha);
        break;
    }

    // --- what has no node to become ---------------------------------------
    case Op::XObject: {
        QByteArray name;
        for (int i = m_stack.size() - 1; i >= 0; --i) {
            if (m_stack.at(i).kind == Operand::Name) {
                name = m_stack.at(i).text;
                break;
            }
        }
        QByteArray content;
        QTransform matrix;
        bool isImage = false;
        if (name.isEmpty() || !m_lookup.xObject
            || !m_lookup.xObject(name, &content, &matrix, &isImage)) {
            m_refused.unknown = true;
            say(QStringLiteral("skipped an object the page names and does not define: /%1")
                        .arg(QString::fromLatin1(name)));
            break;
        }
        if (isImage) {
            m_refused.image = true;
            say(QStringLiteral("an image on the page has no vector form: /%1 was left out")
                        .arg(QString::fromLatin1(name)));
            break;
        }
        // A form is a content stream, so it is interpreted in place under its
        // own /Matrix — which is the whole of what a form is, and is why this
        // recurses instead of refusing. The depth cap is for a form that
        // names itself.
        if (depth >= 8) {
            m_refused.unknown = true;
            say(QStringLiteral("stopped at eight levels of nested form objects: /%1 and "
                               "anything under it were left out")
                        .arg(QString::fromLatin1(name)));
            break;
        }
        const GState outer = m_gs;
        const QVector<PathCmd> keepCmds = m_cmds;
        const QPainterPath keepPath = m_path;
        m_gs.ctm = Geom::mul(m_gs.ctm, matrix);
        clearPath();
        run(content, depth + 1);
        m_gs = outer;
        m_cmds = keepCmds;
        m_path = keepPath;
        break;
    }
    case Op::InlineImage:
        // Handled by the lexer loop, which has to skip the binary body; this
        // is only reached when `BI` arrives with no `ID` after it.
        m_refused.image = true;
        say(QStringLiteral("an inline image on the page has no vector form and was left out"));
        break;
    case Op::Shading:
        m_refused.shading = true;
        say(QStringLiteral("a shading painted straight onto the page was left out: `sh` fills "
                           "the clip and not an object, so there is no node to put the "
                           "gradient on"));
        break;
    case Op::EndText:
        break;
    case Op::BeginText:
    case Op::TextOp:
        m_refused.text = true;
        say(QStringLiteral("text on the page came in as nothing: glyphs are indices into the "
                           "file's own embedded font, and this reader does not outline one"));
        break;
    case Op::ImageOp:
        m_refused.image = true;
        say(QStringLiteral("an image on the page has no vector form and was left out"));
        break;

    case Op::MarkedContent:
    case Op::Compatibility:
        // Structure, not marks. A tagged PDF's /Artifact and a `pdfmark` draw
        // nothing, so there is nothing here to lose.
        break;
    case Op::ShowPage:
        // The page ends. An EPS that goes on after it is out of scope, and an
        // EPS with no `showpage` at all is still a page — so this is a marker
        // and not a stop.
        break;
    case Op::Program:
        m_refused.unknown = true;
        say(QStringLiteral("`%1` is PostScript the reader does not run: this file is a "
                           "program and not a page description, so what it computes was "
                           "not drawn (FORMATS §39.4)")
                    .arg(QString::fromLatin1(spelling)));
        break;
    }
}

void Machine::run(const QByteArray &bytes, int depth)
{
    Lexer lex(bytes);
    const QHash<QByteArray, Op> &table =
            m_spelling == Spelling::Pdf ? pdfOps() : postScriptOps();

    // Nesting depth of `{ … }`. A procedure body in the page stream is not
    // executed — it is an argument to something we are refusing anyway — so it
    // is counted over rather than interpreted.
    int procDepth = 0;
    QVector<QVector<qreal>> arrays;

    forever {
        const Token t = lex.next();
        if (t.kind == Token::End)
            break;

        if (procDepth > 0) {
            if (t.kind == Token::ProcOpen)
                ++procDepth;
            else if (t.kind == Token::ProcClose)
                --procDepth;
            continue;
        }

        switch (t.kind) {
        case Token::ProcOpen:
            ++procDepth;
            continue;
        case Token::ProcClose:
            continue;
        case Token::DictOpen:
        case Token::DictClose:
            // An inline image's dictionary and a `BDC` property list. Neither
            // is geometry; the keys inside arrive as names and are harmless on
            // the stack.
            continue;
        case Token::ArrayOpen:
            arrays.push_back({});
            continue;
        case Token::ArrayClose: {
            Operand o;
            o.kind = Operand::Array;
            if (!arrays.isEmpty())
                o.array = arrays.takeLast();
            if (!arrays.isEmpty()) {
                // A nested array — TJ's is the only one that occurs. Flatten
                // it; nothing here reads one.
                arrays.last() += o.array;
                continue;
            }
            push(o);
            continue;
        }
        case Token::Number: {
            if (!arrays.isEmpty()) {
                arrays.last() << t.number;
                continue;
            }
            Operand o;
            o.kind = Operand::Number;
            o.number = t.number;
            push(o);
            continue;
        }
        case Token::Name: {
            if (!arrays.isEmpty())
                continue;
            Operand o;
            o.kind = Operand::Name;
            o.text = t.text;
            push(o);
            continue;
        }
        case Token::Text: {
            if (!arrays.isEmpty())
                continue;
            Operand o;
            o.kind = Operand::Text;
            o.text = t.text;
            push(o);
            continue;
        }
        case Token::Keyword:
            break; // below
        case Token::End:
            break;
        }

        // An inline image: `BI <dict> ID <raw bytes> EI`. The bytes are not
        // tokens, so the lexer is driven past them by hand — a reader that
        // lexed them would find operators in the pixels.
        if (t.text == "ID" && m_spelling == Spelling::Pdf) {
            m_refused.image = true;
            say(QStringLiteral("an inline image on the page has no vector form and was left "
                               "out"));
            int i = lex.pos();
            if (i < bytes.size() && isWhite(bytes.at(i)))
                ++i;
            while (i + 1 < bytes.size()) {
                if (bytes.at(i) == 'E' && bytes.at(i + 1) == 'I'
                    && (i == 0 || isWhite(bytes.at(i - 1)))
                    && (i + 2 >= bytes.size() || isWhite(bytes.at(i + 2))
                        || isDelimiter(bytes.at(i + 2)))) {
                    i += 2;
                    break;
                }
                ++i;
            }
            lex.seek(i);
            m_stack.clear();
            continue;
        }

        // The prolog's aliases first: a file that defines `m` means its own
        // definition, not ours (FORMATS §39.4).
        QByteArray spelling = t.text;
        if (const auto it = m_lookup.definitions.constFind(spelling);
            it != m_lookup.definitions.constEnd()) {
            if (it.value().isEmpty()) {
                // A definition whose body this reader could not recognise,
                // and the page has just used it. Named **here**, where it
                // cost something, rather than where it was defined.
                m_refused.unknown = true;
                say(QStringLiteral("the prolog defines `%1` as PostScript this reader does "
                                   "not run, so what the page drew with it did not come in "
                                   "(FORMATS §39.4)")
                            .arg(QString::fromLatin1(spelling)));
                m_stack.clear();
                continue;
            }
            spelling = it.value();
        }

        const auto op = table.constFind(spelling);
        if (op == table.constEnd()) {
            // Not in this spelling's table. Before refusing it, try the other
            // one: an EPS prolog that aliases PDF's names resolves through
            // `definitions`, but a file that writes `rg` with no definition at
            // all is still unambiguous, and reading it is better than refusing
            // it.
            const QHash<QByteArray, Op> &other =
                    m_spelling == Spelling::Pdf ? postScriptOps() : pdfOps();
            const auto alt = other.constFind(spelling);
            if (alt == other.constEnd()) {
                m_refused.unknown = true;
                say(QStringLiteral("skipped `%1`, which is not an operator this reader has")
                            .arg(QString::fromLatin1(spelling)));
                m_stack.clear();
                continue;
            }
            apply(alt.value(), spelling, depth);
            m_stack.clear();
            continue;
        }
        apply(op.value(), spelling, depth);
        // Operands belong to the operator that took them. Clearing after every
        // one is what keeps a stream we partly misread from carrying a stale
        // number into the next operator.
        m_stack.clear();
    }
}

// ------------------------------------------------------- the EPS prolog ----

/** The procedure bodies this reader recognises, as the normalised token text
 *  of the body against the operator it stands for.
 *
 *  Short, and deliberately so: these are cairo's, which is what writes the EPS
 *  that Inkscape, GTK and most of Linux produce. A body not in here and not a
 *  single known operator is **refused by name** rather than guessed at — see
 *  `readDefinitions`. */
const QHash<QByteArray, QByteArray> &knownBodies()
{
    static const QHash<QByteArray, QByteArray> t = {
        // cairo: `/cm { 6 array astore concat } bind def`
        {"6 array astore concat", "cm"},
        // cairo: `/re { exch dup neg 3 1 roll 5 3 roll moveto 0 rlineto
        //               0 exch rlineto 0 rlineto closepath }`
        {"exch dup neg 3 1 roll 5 3 roll moveto 0 rlineto 0 exch rlineto 0 rlineto closepath",
         "re"},
        // cairo: `/BDC { mark 3 1 roll /BDC pdfmark } bind def`
        {"mark 3 1 roll /BDC pdfmark", "BDC"},
        {"mark /EMC pdfmark", "EMC"},
    };
    return t;
}

} // namespace

QMap<QByteArray, QByteArray> readDefinitions(const QByteArray &prolog)
{
    QMap<QByteArray, QByteArray> out;
    Lexer lex(prolog);
    QByteArray pending; // the /name most recently seen
    forever {
        const Token t = lex.next();
        if (t.kind == Token::End)
            break;
        if (t.kind == Token::Name) {
            pending = t.text;
            continue;
        }
        if (t.kind != Token::ProcOpen)
            continue;

        // Collect the body's tokens, flat, to the matching brace.
        QList<QByteArray> body;
        int depth = 1;
        bool nested = false;
        forever {
            const Token b = lex.next();
            if (b.kind == Token::End)
                break;
            if (b.kind == Token::ProcOpen) {
                ++depth;
                nested = true;
                body << "{";
                continue;
            }
            if (b.kind == Token::ProcClose) {
                if (--depth == 0)
                    break;
                body << "}";
                continue;
            }
            switch (b.kind) {
            case Token::Number: body << QByteArray::number(b.number, 'g', 10); break;
            case Token::Name: body << ('/' + b.text); break;
            case Token::Keyword: body << b.text; break;
            case Token::ArrayOpen: body << "["; break;
            case Token::ArrayClose: body << "]"; break;
            case Token::Text: body << "(…)"; break;
            default: break;
            }
            if (body.size() > 64)
                break;
        }

        if (pending.isEmpty())
            continue;
        const QByteArray name = pending;
        pending.clear();

        // Is it followed by `def` (or `bind def`)? A procedure that is an
        // argument to something else is not a definition.
        const int mark = lex.pos();
        bool isDef = false;
        for (int k = 0; k < 2; ++k) {
            const Token after = lex.next();
            if (after.kind != Token::Keyword)
                break;
            if (after.text == "def" || after.text == "bind") {
                if (after.text == "def") {
                    isDef = true;
                    break;
                }
                continue;
            }
            break;
        }
        if (!isDef) {
            lex.seek(mark);
            continue;
        }

        const QByteArray flat = body.join(' ');
        if (body.isEmpty()) {
            // `/BT { } bind def` — a name that does nothing. Recognised as
            // such: it is not an operator we lack, it is an operator the file
            // says has no effect.
            out.insert(name, "BX");
            continue;
        }
        if (!nested && body.size() == 1
            && (pdfOps().contains(body.first()) || postScriptOps().contains(body.first()))) {
            out.insert(name, body.first());
            continue;
        }
        if (const auto it = knownBodies().constFind(flat); it != knownBodies().constEnd()) {
            out.insert(name, it.value());
            continue;
        }

        // Not recognised — but a body this reader cannot *run* it can still
        // *read*, and what the procedure would have done is written in it. So
        // the name resolves to the operator whose refusal it earns, and the
        // page is told it lost text or an image rather than "a procedure".
        //
        // Three and not more, because these are the three kinds that have no
        // node to become: everything else in a body is either geometry we
        // could not follow or stack arithmetic, and both of those are the
        // unknown below.
        QByteArray stands;
        for (const QByteArray &tok : body) {
            const auto ps = postScriptOps().constFind(tok);
            if (ps == postScriptOps().constEnd())
                continue;
            if (ps.value() == Op::TextOp)
                stands = "show";
            else if (ps.value() == Op::ImageOp)
                stands = "image";
            else if (ps.value() == Op::Shading)
                stands = "shfill";
            if (!stands.isEmpty())
                break;
        }
        // Empty is "refused by name where it is used", which the machine says
        // out loud at that point and not here: a procedure defined above a
        // page that never calls it has cost the page nothing.
        out.insert(name, stands);
    }
    return out;
}

Result run(const QByteArray &bytes, Spelling spelling, const QTransform &base,
           const Lookup &lookup, QStringList *warnings)
{
    Machine m(spelling, base, lookup, warnings);
    m.run(bytes);
    return m.take();
}

} // namespace PageStream
