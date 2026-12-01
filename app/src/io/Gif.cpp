#include "Gif.h"

#include <QHash>
#include <QSet>

namespace Gif {
namespace {

void u8(QByteArray *out, int v)
{
    out->append(char(v & 0xff));
}

void u16(QByteArray *out, int v)
{
    out->append(char(v & 0xff));
    out->append(char((v >> 8) & 0xff));
}

/** The palette, and a mapper from an RGB triple to an index.
 *
 *  Exact when the frames hold 256 distinct colours or fewer, which is the
 *  normal case for flat-colour vector artwork and means a two-colour drawing
 *  comes out bit-for-bit. Otherwise a 6×7×6 even cut — 252 cells, so the
 *  remaining four entries hold black, white and two greys, the colours a cut
 *  this coarse misses most visibly. */
struct Palette
{
    QVector<QRgb> colours;
    bool exact = false;
    QHash<QRgb, int> byColour; // only when exact

    int indexOf(QRgb c) const
    {
        if (exact)
            return byColour.value(c & 0x00ffffff, 0);
        const int r = qRed(c), g = qGreen(c), b = qBlue(c);
        int best = 0;
        int bestD = INT_MAX;
        // 256 entries is small enough that nearest-colour over the whole table
        // beats getting the cube arithmetic subtly wrong.
        for (int i = 0; i < colours.size(); ++i) {
            const QRgb p = colours.at(i);
            const int dr = r - qRed(p), dg = g - qGreen(p), db = b - qBlue(p);
            const int d = dr * dr + dg * dg + db * db;
            if (d < bestD) {
                bestD = d;
                best = i;
                if (d == 0)
                    break;
            }
        }
        return best;
    }
};

Palette buildPalette(const QVector<Frame> &frames)
{
    Palette p;
    QVector<QRgb> seen;
    QSet<QRgb> unique;
    bool overflow = false;
    for (const Frame &f : frames) {
        const QImage img = f.image.convertToFormat(QImage::Format_RGB32);
        for (int y = 0; y < img.height() && !overflow; ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            for (int x = 0; x < img.width(); ++x) {
                const QRgb c = line[x] & 0x00ffffff;
                if (unique.contains(c))
                    continue;
                if (unique.size() == 256) {
                    overflow = true;
                    break;
                }
                unique.insert(c);
                seen.push_back(c);
            }
        }
        if (overflow)
            break;
    }

    if (!overflow) {
        p.exact = true;
        p.colours = seen;
        for (int i = 0; i < seen.size(); ++i)
            p.byColour.insert(seen.at(i), i);
        return p;
    }

    for (int r = 0; r < 6; ++r) {
        for (int g = 0; g < 7; ++g) {
            for (int b = 0; b < 6; ++b) {
                p.colours.push_back(qRgb(r * 255 / 5, g * 255 / 6, b * 255 / 5));
            }
        }
    }
    p.colours << qRgb(0, 0, 0) << qRgb(255, 255, 255) << qRgb(85, 85, 85) << qRgb(170, 170, 170);
    return p;
}

/** GIF's variable-width LZW, least-significant-bit first, emitted in
 *  sub-blocks of at most 255 bytes. */
class LzwWriter
{
public:
    LzwWriter(QByteArray *out, int minCodeSize)
        : m_out(out), m_min(minCodeSize)
    {
    }

    void write(const QVector<quint8> &indices)
    {
        const int clear = 1 << m_min;
        const int end = clear + 1;
        m_codeSize = m_min + 1;
        m_next = end + 1;
        m_table.clear();

        emitCode(clear);
        if (indices.isEmpty()) {
            emitCode(end);
            flush();
            return;
        }

        int prefix = indices.at(0);
        for (int i = 1; i < indices.size(); ++i) {
            const int k = indices.at(i);
            const quint64 key = (quint64(prefix) << 8) | quint64(k);
            const auto it = m_table.constFind(key);
            if (it != m_table.cend()) {
                prefix = *it;
                continue;
            }
            emitCode(prefix);
            if (m_next < 4096) {
                m_table.insert(key, m_next++);
                // The code size grows *after* the code that filled the table,
                // which is the half of this a decoder is least forgiving about.
                if (m_next - 1 == (1 << m_codeSize) && m_codeSize < 12)
                    ++m_codeSize;
            } else {
                emitCode(clear);
                m_table.clear();
                m_codeSize = m_min + 1;
                m_next = end + 1;
            }
            prefix = k;
        }
        emitCode(prefix);
        emitCode(end);
        flush();
    }

private:
    void emitCode(int code)
    {
        m_bits |= quint32(code) << m_bitCount;
        m_bitCount += m_codeSize;
        while (m_bitCount >= 8) {
            m_block.append(char(m_bits & 0xff));
            m_bits >>= 8;
            m_bitCount -= 8;
            if (m_block.size() == 255)
                flushBlock();
        }
    }

    void flushBlock()
    {
        if (m_block.isEmpty())
            return;
        u8(m_out, m_block.size());
        m_out->append(m_block);
        m_block.clear();
    }

    void flush()
    {
        if (m_bitCount > 0) {
            m_block.append(char(m_bits & 0xff));
            m_bits = 0;
            m_bitCount = 0;
        }
        flushBlock();
        u8(m_out, 0); // block terminator
    }

    QByteArray *m_out;
    int m_min;
    int m_codeSize = 0;
    int m_next = 0;
    QHash<quint64, int> m_table;
    QByteArray m_block;
    quint32 m_bits = 0;
    int m_bitCount = 0;
};

} // namespace

QVector<int> delays(const QVector<Frame> &frames)
{
    // GIF delays are hundredths of a second, so a 25ms frame is not
    // expressible. Rounding each one on its own loses 20% of the length of a
    // 25ms sequence, so the error is carried into the next frame instead
    // (FORMATS §21.7).
    QVector<int> out;
    out.reserve(frames.size());
    int debtMs = 0;
    for (const Frame &f : frames) {
        const int want = qMax(10, f.ms) + debtMs;
        int cs = (want + 5) / 10;
        cs = qBound(1, cs, 65535);
        debtMs = want - cs * 10;
        out.push_back(cs);
    }
    return out;
}

QByteArray encode(const QVector<Frame> &frames, bool loop, QString *error)
{
    const auto fail = [error](const QString &why) {
        if (error)
            *error = why;
        return QByteArray();
    };

    if (frames.isEmpty())
        return fail(QStringLiteral("nothing to encode: no frames"));
    const QSize size = frames.first().image.size();
    if (size.isEmpty())
        return fail(QStringLiteral("the first frame has no pixels"));
    if (size.width() > 65535 || size.height() > 65535)
        return fail(QStringLiteral("a GIF cannot be larger than 65535 pixels on a side"));
    for (const Frame &f : frames) {
        if (f.image.size() != size) {
            return fail(QStringLiteral("every frame has to be the same size; got %1×%2 and %3×%4")
                                .arg(size.width())
                                .arg(size.height())
                                .arg(f.image.width())
                                .arg(f.image.height()));
        }
    }

    const Palette palette = buildPalette(frames);
    // The palette is a power of two, from 2 to 256 entries.
    int bits = 1;
    while ((1 << bits) < palette.colours.size() && bits < 8)
        ++bits;
    const int entries = 1 << bits;

    QByteArray out;
    out.append("GIF89a", 6);
    u16(&out, size.width());
    u16(&out, size.height());
    u8(&out, 0x80 | (bits - 1)); // global colour table, its size
    u8(&out, 0);                 // background colour index
    u8(&out, 0);                 // no pixel aspect ratio
    for (int i = 0; i < entries; ++i) {
        const QRgb c = i < palette.colours.size() ? palette.colours.at(i) : qRgb(0, 0, 0);
        u8(&out, qRed(c));
        u8(&out, qGreen(c));
        u8(&out, qBlue(c));
    }

    if (loop) {
        out.append(char(0x21)); // extension
        out.append(char(0xff)); // application extension
        u8(&out, 11);
        out.append("NETSCAPE2.0", 11);
        u8(&out, 3);
        u8(&out, 1);
        u16(&out, 0); // 0 = forever
        u8(&out, 0);
    }

    const QVector<int> cs = delays(frames);
    const int minCodeSize = qMax(2, bits);
    for (int i = 0; i < frames.size(); ++i) {
        out.append(char(0x21)); // extension
        out.append(char(0xf9)); // graphic control
        u8(&out, 4);
        u8(&out, 0x04); // disposal: leave the frame in place
        u16(&out, cs.at(i));
        u8(&out, 0); // no transparent index
        u8(&out, 0);

        out.append(char(0x2c)); // image descriptor
        u16(&out, 0);
        u16(&out, 0);
        u16(&out, size.width());
        u16(&out, size.height());
        u8(&out, 0); // no local colour table, not interlaced

        const QImage img = frames.at(i).image.convertToFormat(QImage::Format_RGB32);
        QVector<quint8> indices;
        indices.reserve(size.width() * size.height());
        for (int y = 0; y < img.height(); ++y) {
            const QRgb *line = reinterpret_cast<const QRgb *>(img.constScanLine(y));
            for (int x = 0; x < img.width(); ++x)
                indices.push_back(quint8(palette.indexOf(line[x])));
        }

        u8(&out, minCodeSize);
        LzwWriter(&out, minCodeSize).write(indices);
    }

    out.append(char(0x3b)); // trailer
    return out;
}

} // namespace Gif
