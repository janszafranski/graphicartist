#include "Brushes.h"

#include "Pressure.h"

#include <QHash>
#include <QPainter>
#include <QtMath>

#include <algorithm>
#include <cmath>
#include <functional>

using Doc::BrushDef;
using Doc::Document;
using Doc::Node;
using Doc::Paint;

namespace Brushes {
namespace {

/** The most stamps one stroke may be built from (FORMATS §30.3).
 *
 *  A cap and not a budget: past it the pitch grows and the rhythm stretches,
 *  which is a brush that reads slightly coarser on a very long stroke. The
 *  alternative was a stroke across a 10,000px page costing 80,000 subpaths on
 *  every repaint, and a drawing of twenty of them being unusable. */
constexpr int kMaxStamps = 1200;

/** No brush is a comb of more than this many bristles, so the worst case above
 *  is bounded by the two numbers together rather than by one of them. */
constexpr int kMaxBristles = 5;

/** A deterministic stream in [0, 1), keyed by the brush's own seed, the stamp
 *  index and which jitter is asking.
 *
 *  Hashed rather than sequential on purpose: a stamp's scatter has to be the
 *  same whether the stroke is being painted whole, clipped to a repaint
 *  rectangle, or exported — none of which visit the stamps in the same order
 *  as each other, and only one of which visits all of them. SplitMix64's
 *  finaliser, which is public-domain arithmetic and not a library. */
qreal rnd(int seed, int index, int channel)
{
    quint64 x = quint64(quint32(seed)) * 0x9E3779B97F4A7C15ull
            + quint64(quint32(index)) * 0xBF58476D1CE4E5B9ull
            + quint64(quint32(channel)) * 0x94D049BB133111EBull;
    x ^= x >> 30;
    x *= 0xBF58476D1CE4E5B9ull;
    x ^= x >> 27;
    x *= 0x94D049BB133111EBull;
    x ^= x >> 31;
    return qreal(x >> 11) / qreal(Q_UINT64_C(1) << 53);
}

/** The same stream mapped to [-1, 1), for the jitters that go either way. */
qreal sym(int seed, int index, int channel)
{
    return rnd(seed, index, channel) * 2.0 - 1.0;
}

/** How much of the full width the stroke carries at @a t, 0–1 along it.
 *
 *  Never quite zero. A stamp of width 0 is not a point, it is an empty
 *  subpath, and a tapered stroke whose ends were empty would end a visible
 *  distance short of where it was drawn. */
qreal taperAt(qreal t, qreal taper)
{
    if (taper <= 0)
        return 1.0;
    const qreal ramp = qBound(0.01, taper, 0.5);
    const qreal e = qMin(t, 1.0 - t) / ramp;
    if (e >= 1.0)
        return 1.0;
    const qreal s = e * e * (3.0 - 2.0 * e); // smoothstep: a nib, not a wedge
    return 0.04 + 0.96 * s;
}

/** One strip of a nib, @a len along the stroke and @a wide across it, centred
 *  on the origin with x along the stroke. */
QPainterPath strip(BrushDef::Nib nib, qreal len, qreal wide, qreal centre)
{
    const qreal hl = len / 2;
    const qreal hw = wide / 2;
    QPainterPath p;
    switch (nib) {
    case BrushDef::Nib::Round:
        p.addEllipse(QRectF(-hl, centre - hw, len, wide));
        break;
    case BrushDef::Nib::Square:
        p.addRect(QRectF(-hl, centre - hw, len, wide));
        break;
    case BrushDef::Nib::Diamond:
        p.moveTo(-hl, centre);
        p.lineTo(0, centre - hw);
        p.lineTo(hl, centre);
        p.lineTo(0, centre + hw);
        p.closeSubpath();
        break;
    case BrushDef::Nib::Chisel: {
        // A rectangle sheared along the stroke: consecutive stamps overlap on
        // the slant instead of squarely, which is what gives the rope and
        // ribbon brushes their twist.
        const qreal slant = hw * 0.8;
        p.moveTo(-hl - slant, centre - hw);
        p.lineTo(hl - slant, centre - hw);
        p.lineTo(hl + slant, centre + hw);
        p.lineTo(-hl + slant, centre + hw);
        p.closeSubpath();
        break;
    }
    case BrushDef::Nib::Star: {
        const int points = 5;
        for (int i = 0; i < points * 2; ++i) {
            const qreal a = M_PI * i / points - M_PI_2;
            const qreal r = (i % 2 == 0) ? 1.0 : 0.42;
            const QPointF at(std::cos(a) * hl * r, centre + std::sin(a) * hw * r);
            if (i == 0)
                p.moveTo(at);
            else
                p.lineTo(at);
        }
        p.closeSubpath();
        break;
    }
    }
    return p;
}

/** One whole stamp: the nib, or the comb of strips a bristle brush stamps.
 *
 *  Each bristle rolls its own dropout, which is the whole of the dry-brush
 *  look — a stroke that keeps some of its bristles and loses others along the
 *  way, rather than one that fades uniformly. */
QPainterPath stamp(const BrushDef &b, qreal len, qreal wide, int index)
{
    const int combs = qBound(1, b.bristles, kMaxBristles);
    if (combs == 1)
        return strip(b.nib, len, wide, 0);

    QPainterPath p;
    const qreal pitch = wide / combs;
    for (int k = 0; k < combs; ++k) {
        // A bristle drops out more readily than a whole stamp does; a comb
        // that lost every hair at once would just be a dotted line.
        if (b.dropout > 0 && rnd(b.seed, index, 16 + k) < qMin(0.9, b.dropout * 1.6))
            continue;
        const qreal centre = (k + 0.5) * pitch - wide / 2;
        p.addPath(strip(b.nib, len, pitch * 0.82, centre));
    }
    return p;
}

// --------------------------------------------- §7.16's Photo textures (§30.10) ---
//
// Six, and every one of them is **ours**: a lambda over `Doc::Plasma::at` — the
// same noise function the bitmap fills read (§13.13) — and the two shape
// helpers below it. There is no artwork in this repository and nothing for
// docs/THIRD-PARTY.md to list, which is the same way the clean-room rule landed
// in our favour for the texture gallery: the guide shows a gallery of photo
// brushes (g. 56–59) and names almost none of them, so there is a shape of a
// feature to match and no bitmap to copy (docs/CLEAN-ROOM.md).
//
// Every generator obeys two rules, and both are load-bearing rather than
// tidy:
//
//   · **Periodic in u**, so §7.16 #8's `Repeat` lays copy after copy along a
//     stroke with no seam at the join. The `du -= round(du)` in both helpers is
//     the whole of it — a dot near one end of the tile is the same dot near the
//     other.
//   · **Soft at v = 0 and v = 1**, so the ribbon of ink underneath never shows
//     a straight cut edge where the photo stops. A photo brush whose texture
//     reached its own border at full tone would read as a taped-down strip.

/** The tile every photo brush is generated at. Four to one, so one copy spans
 *  four stroke widths along the spine — long enough for `Repeat` to be a
 *  rhythm rather than a stutter, small enough that six of them cached cost
 *  under 400KB. */
const QSize kPhotoSize(256, 64);

/** A field to read grain and wisp out of — `Textures::field`'s twin, and
 *  deliberately the same noise function rather than a second one. */
Doc::Plasma field(quint32 seed, int octaves, qreal roughness, bool ridged = false)
{
    Doc::Plasma f;
    f.seed = seed;
    f.octaves = octaves;
    f.roughness = roughness;
    f.ridged = ridged;
    return f;
}

/** A smooth falloff across the ribbon: 1 down the middle, 0 at both edges, over
 *  @a edge of the half width. */
qreal across(qreal v, qreal edge)
{
    const qreal e = qBound(0.02, edge, 1.0);
    const qreal s = qBound(0.0, (1.0 - qAbs(v * 2.0 - 1.0)) / e, 1.0);
    return s * s * (3.0 - 2.0 * s); // smoothstep, as `taperAt` uses
}

/** @a count soft dots hashed across the tile from @a seed, the largest of them
 *  @a radius stroke widths across, fading over the outer @a soft of each.
 *
 *  Measured in stroke widths and not in u, which is why @a ar is here: the tile
 *  is four to one, so a dot that is round in the pixels is four times as wide
 *  in u as it is in v. */
qreal dots(qreal u, qreal v, qreal ar, int seed, int count, qreal radius, qreal soft)
{
    qreal most = 0;
    for (int i = 0; i < count; ++i) {
        qreal du = u - rnd(seed, i, 0);
        du -= std::round(du); // the nearest copy, which is what seams the tile
        const qreal dv = v - rnd(seed, i, 1);
        const qreal r = radius * (0.35 + 0.65 * rnd(seed, i, 2));
        const qreal d = std::hypot(du * ar, dv) / qMax(1e-4, r);
        most = qMax(most, qBound(0.0, (1.0 - d) / qMax(1e-3, soft), 1.0));
    }
    return most;
}

/** The same again, but each mark is a pointed ellipse turned to its own angle —
 *  the one shape the eye reads as a leaf at forty pixels across. */
qreal leaves(qreal u, qreal v, qreal ar, int seed, int count, qreal size)
{
    qreal most = 0;
    for (int i = 0; i < count; ++i) {
        qreal du = u - rnd(seed, i, 0);
        du -= std::round(du);
        const qreal dv = v - rnd(seed, i, 1);
        const qreal a = rnd(seed, i, 2) * 2.0 * M_PI;
        const qreal r = qMax(1e-4, size * (0.55 + 0.45 * rnd(seed, i, 3)));
        const qreal x = (du * ar * std::cos(a) - dv * std::sin(a)) / r;
        const qreal y = (du * ar * std::sin(a) + dv * std::cos(a)) / (r * 0.38);
        most = qMax(most, qBound(0.0, (1.0 - std::hypot(x, y)) / 0.32, 1.0));
    }
    return most;
}

/** How much ink the photo @a name lays down at @a u along the tile and @a v
 *  across it, 0–1, or no generator at all for a name the library has not got.
 *
 *  One table, so `photoTexture` and the gallery ask the same question of the
 *  same six functions. */
const QHash<QString, std::function<qreal(qreal, qreal)>> &generators()
{
    static const qreal ar = qreal(kPhotoSize.width()) / qreal(kPhotoSize.height());
    static const QHash<QString, std::function<qreal(qreal, qreal)>> all = {
            // Thrown ink: separate droplets, nothing between them. The grain
            // multiplied in is what stops thirty-four identical discs reading
            // as a pattern.
            {QStringLiteral("Spatter"),
             [](qreal u, qreal v) {
                 const Doc::Plasma grain = field(31, 3, 0.55);
                 return dots(u, v, ar, 1301, 34, 0.17, 0.45)
                         * (0.55 + 0.45 * grain.at(u, v)) * across(v, 0.12);
             }},
            // A loaded wash: full across the middle, grainy, dry at the edges.
            // The brush a photograph of paint would actually look like.
            {QStringLiteral("Grain Wash"),
             [](qreal u, qreal v) {
                 const Doc::Plasma grain = field(47, 4, 0.62);
                 return across(v, 0.58) * (0.30 + 0.70 * grain.at(u, v));
             }},
            // Out-of-focus highlights, which is the one thing on this list that
            // is only a photograph: two sizes of soft disc, overlapping.
            {QStringLiteral("Bokeh"),
             [](qreal u, qreal v) {
                 const qreal big = dots(u, v, ar, 2203, 7, 0.46, 0.92);
                 const qreal small = dots(u, v, ar, 2207, 13, 0.20, 0.70);
                 return qBound(0.0, (0.60 * big + 0.55 * small) * across(v, 0.14), 1.0);
             }},
            {QStringLiteral("Foliage"),
             [](qreal u, qreal v) {
                 const Doc::Plasma grain = field(59, 3, 0.5);
                 return leaves(u, v, ar, 3301, 22, 0.40) * (0.62 + 0.38 * grain.at(u, v))
                         * across(v, 0.10);
             }},
            // Ridged noise is veining in a fill and a wisp in a stroke — one
            // flag on the same field, which is why there is one field.
            {QStringLiteral("Smoke"),
             [](qreal u, qreal v) {
                 const Doc::Plasma wisp = field(71, 5, 0.66, true);
                 return across(v, 0.92) * qBound(0.0, 1.25 * wisp.at(u, v) - 0.18, 1.0);
             }},
            // The one brush on the list that is meant for Stretch: a band with
            // torn edges, so one copy over a whole stroke reads as a strip of
            // tape laid down rather than as a rule.
            {QStringLiteral("Frayed Tape"),
             [](qreal u, qreal v) {
                 const Doc::Plasma tear = field(89, 3, 0.48);
                 const qreal top = 0.06 + 0.16 * tear.at(u, 0.22);
                 const qreal bottom = 1.0 - (0.06 + 0.16 * tear.at(u, 0.78));
                 const qreal edge = 0.035;
                 const qreal in = qMin(qBound(0.0, (v - top) / edge, 1.0),
                                       qBound(0.0, (bottom - v) / edge, 1.0));
                 return in * (0.84 + 0.16 * tear.at(u, v));
             }},
    };
    return all;
}

/** A tile of pure tone: **white, with the ink as its alpha** and nothing else.
 *
 *  Non-premultiplied, because a transparent pixel here is "no ink" and not "no
 *  colour", and premultiplying would throw the white away before anything saw
 *  it. @a px is handed the pixel's centre, so the first and last column of the
 *  tile are not the same lattice column twice — which for a texture that has to
 *  be periodic in u is the difference between a seam and none. */
QImage renderTone(QSize size, const std::function<qreal(qreal, qreal)> &px)
{
    QImage img(size, QImage::Format_ARGB32);
    for (int y = 0; y < size.height(); ++y) {
        auto *line = reinterpret_cast<QRgb *>(img.scanLine(y));
        const qreal v = (y + 0.5) / size.height();
        for (int x = 0; x < size.width(); ++x) {
            const qreal a = qBound(0.0, px((x + 0.5) / size.width(), v), 1.0);
            line[x] = qRgba(255, 255, 255, qRound(a * 255));
        }
    }
    return img;
}

/** The most mask pixels one stroke's tone may be built from.
 *
 *  A cap for exactly §30.3's reason, about the other axis: without one, a photo
 *  brush stroke across a 10,000px page at 800% zoom would ask for a
 *  600-megapixel mask on every repaint. Past it the tone is built coarser and
 *  scaled up, which is a photo brush that reads a little softer on a very long
 *  stroke — the same trade `kMaxStamps` makes about the rhythm. */
constexpr qreal kMaxTonePixels = 4.0 * 1024 * 1024;

/** A spine flattened **once**, with the running arc length at every point.
 *
 *  `QPainterPath::pointAtPercent` and `angleAtPercent` each flatten the whole
 *  path to answer one question, so asking them per slice is quadratic in the
 *  path's size — which is a thing you only find by measuring. Forty photo brush
 *  strokes cost 249ms a frame at 100% and 1.5s at 400% through those two, with
 *  the path walk and not the compositing holding the time; cutting the slice
 *  count in half made it *worse*, because the probes that decided where to cut
 *  were themselves path walks. This is the fix, and it is also where the chords
 *  come from, so one flattening answers both questions.
 *
 *  `outline()` still goes through Qt's own percent lookups, and deliberately:
 *  it is sampling a rhythm the file format pins down, where this is sampling a
 *  curve. The two agreeing to a fraction of a pixel is enough, because the tone
 *  is only ever intersected with the ink. */
struct Walk
{
    QVector<QPointF> pts;
    QVector<qreal> at; // the arc length at pts[i]; at.first() is 0

    qreal length() const { return at.isEmpty() ? 0 : at.last(); }
    bool usable() const { return pts.size() >= 2 && length() > 0; }

    /** The index of the segment @a s falls in. */
    int segment(qreal s) const
    {
        const auto after = std::upper_bound(at.cbegin(), at.cend(), s);
        return qBound(0, int(after - at.cbegin()) - 1, int(pts.size()) - 2);
    }

    QPointF point(qreal s) const
    {
        const int i = segment(s);
        const qreal span = at.at(i + 1) - at.at(i);
        const qreal k = span > 1e-12 ? (s - at.at(i)) / span : 0.0;
        return pts.at(i) + (pts.at(i + 1) - pts.at(i)) * qBound(0.0, k, 1.0);
    }

    /** The heading at @a s in degrees, ready for `QTransform::rotate` — no sign
     *  flip, because this never goes through Qt's own y-up angle convention the
     *  way `outline()` has to. */
    qreal heading(qreal s) const
    {
        const int i = segment(s);
        const QPointF d = pts.at(i + 1) - pts.at(i);
        return qRadiansToDegrees(std::atan2(d.y(), d.x()));
    }
};

Walk walk(const QPainterPath &spine)
{
    Walk w;
    // In order and concatenated, which is how Qt's own percent lookups treat a
    // path with more than one subpath — so a tone and an ink built from the
    // same spine put the same part of the photo in the same place.
    for (const QPolygonF &poly : spine.toSubpathPolygons()) {
        for (const QPointF &p : poly) {
            if (!w.pts.isEmpty() && (p - w.pts.last()).manhattanLength() < 1e-9)
                continue;
            w.at << (w.pts.isEmpty() ? 0.0
                                     : w.at.last() + std::hypot(p.x() - w.pts.last().x(),
                                                                p.y() - w.pts.last().y()));
            w.pts << p;
        }
    }
    return w;
}

/** Where the photo is cut into chords along @a w: an arc position per chord
 *  edge, starting at 0 and ending at the spine's length.
 *
 *  **Not** `outline()`'s stamp pitch, and the difference is the whole of why a
 *  photo brush is affordable. A stamp has to be laid every `spacing` because
 *  the rhythm *is* the brush; a chord of the photo only has to be short enough
 *  that its straight edge still follows the curve. So a straight stroke is one
 *  chord however long it is, and a tight spiral is as many as the cap allows.
 *
 *  Three degrees a chord: at a 100px radius that is a 2.6px chord sagging a
 *  fiftieth of a pixel, which is invisible at any zoom the mask cap allows. */
QVector<qreal> chords(const Walk &w)
{
    QVector<qreal> out;
    out << 0.0;
    qreal turn = 0;
    for (int i = 1; i + 1 < w.pts.size() && out.size() < kMaxStamps; ++i) {
        const QPointF a = w.pts.at(i) - w.pts.at(i - 1);
        const QPointF b = w.pts.at(i + 1) - w.pts.at(i);
        const qreal delta = qAbs(qRadiansToDegrees(
                std::atan2(a.x() * b.y() - a.y() * b.x(), a.x() * b.x() + a.y() * b.y())));
        turn += delta;
        if (turn >= 3.0) {
            out << w.at.at(i);
            turn = 0;
        }
    }
    out << w.length();
    return out;
}

/** Any image as a tone: white, carrying **how much ink is here** as its alpha.
 *
 *  Worth stating plainly, because it is what a *photograph* used as a brush
 *  does — a photo brush lays the photograph's **light** down in the line
 *  colour, so the dark half of a picture is where the stroke has no ink. That
 *  is the only reading §7.16 #3 leaves available: with the line colour
 *  supplying the colour, the one thing left for the pixels to carry is how much
 *  ink there is. The six built-in generators already answer in this form, so
 *  they are not put through it.
 *
 *  **Two kinds of image arrive here and they mean different things by a pixel,
 *  so the rule is per *image* rather than per pixel.** A photograph is opaque
 *  edge to edge and its tone is its light, as above. §30.12's artwork is a PNG
 *  the person exported from a drawing, where the shape they drew *is* the alpha
 *  channel and the colour is whatever they happened to draw it in — so there
 *  the coverage is the tone and luminance must not gate it a second time. It
 *  took a test to find this: the tutorial's own first step is "draw a shape,
 *  give it a border and a decorative edge, export as PNG", and a snake drawn in
 *  **black** went through the luminance rule as `qGray = 0` and came out a
 *  brush that laid no ink at all — the feature's primary path, silently empty.
 *
 *  An opaque image takes exactly the path it always took, because `alpha` is
 *  255 throughout and the two rules agree there. That is what makes this safe
 *  for every photo brush merged before §30.12. */
QImage asTone(const QImage &src)
{
    if (src.isNull())
        return src;
    const QImage in = src.convertToFormat(QImage::Format_ARGB32);
    // Which of the two meanings this image has. `hasAlphaChannel()` is not the
    // question — an ARGB32 photograph has the channel and fills it with 255 —
    // so the question is whether any pixel actually carries transparency.
    bool artwork = false;
    for (int y = 0; y < in.height() && !artwork; ++y) {
        const auto *from = reinterpret_cast<const QRgb *>(in.constScanLine(y));
        for (int x = 0; x < in.width(); ++x) {
            if (qAlpha(from[x]) < 255) {
                artwork = true;
                break;
            }
        }
    }
    QImage out(in.size(), QImage::Format_ARGB32);
    for (int y = 0; y < in.height(); ++y) {
        const auto *from = reinterpret_cast<const QRgb *>(in.constScanLine(y));
        auto *to = reinterpret_cast<QRgb *>(out.scanLine(y));
        for (int x = 0; x < in.width(); ++x) {
            to[x] = qRgba(255, 255, 255,
                          artwork ? qAlpha(from[x]) : qGray(from[x]) * qAlpha(from[x]) / 255);
        }
    }
    return out;
}

/** The spine every brush preview is drawn along, across a @a w × @a h box.
 *
 *  An S rather than a straight line: half of what tells two brushes apart is
 *  what they do on a curve — whether the nib turns with it, how the scatter
 *  falls on the outside of a bend, whether a photo follows the arc. */
QPainterPath previewSpine(qreal w, qreal h)
{
    const qreal pad = qMax(qreal(2), h * 0.22);
    QPainterPath spine;
    spine.moveTo(pad, h - pad);
    spine.cubicTo(w * 0.34, h - pad, w * 0.22, pad, w * 0.52, pad);
    spine.cubicTo(w * 0.84, pad, w * 0.70, h - pad, w - pad, h - pad);
    return spine;
}

/** A preview that used the tool's own width would show a 1px smear for a
 *  hairline and a solid block for a 60pt wash. A fixed fraction of the cell
 *  shows the rhythm, which is what the gallery is for. */
qreal previewWidth(qreal h)
{
    return qMax(qreal(2.2), h * 0.17);
}

/** The table. Thirty-two brushes, five nibs and thirteen numbers each — the
 *  whole library, which is the point of making a brush a row rather than an
 *  asset. `seed` differs per brush so that two scatter brushes of the same
 *  shape do not scatter in step. The six in `Photo` carry one field more, and
 *  it is still not an asset: a generator's name (§30.10). */
const QVector<BrushDef> &table()
{
    static const QVector<BrushDef> all = [] {
        QVector<BrushDef> v;
        const auto add = [&v](BrushDef b) {
            b.seed = v.size() * 7919 + 101;
            v.push_back(b);
        };
        const QString natural = QStringLiteral("Natural Media");
        const QString paint = QStringLiteral("Paint");
        const QString spray = QStringLiteral("Spray");
        const QString effects = QStringLiteral("Effects");
        const QString edge = QStringLiteral("Edge");

        // --- Natural Media: the dry, grainy end, where the paper shows ---
        add({QStringLiteral("Pencil"), natural, BrushDef::Nib::Round,
             /*aspect*/ 1.0, /*angle*/ 0, /*follow*/ true, /*spacing*/ 0.09,
             /*scatter*/ 0.07, /*sizeJitter*/ 0.22, /*angleJitter*/ 0,
             /*dropout*/ 0.18, /*taper*/ 0.10});
        add({QStringLiteral("Charcoal"), natural, BrushDef::Nib::Square, 0.9, 20, false, 0.16,
             0.22, 0.38, 25, 0.26, 0.06});
        add({QStringLiteral("Chalk"), natural, BrushDef::Nib::Square, 1.1, 0, true, 0.22, 0.28,
             0.30, 40, 0.34, 0.04});
        add({QStringLiteral("Crayon"), natural, BrushDef::Nib::Round, 1.0, 0, true, 0.14, 0.14,
             0.26, 0, 0.22, 0.05, 0, 4, 3});
        add({QStringLiteral("Ink Pen"), natural, BrushDef::Nib::Round, 1.0, 0, true, 0.06, 0, 0.04,
             0, 0, 0.22});
        add({QStringLiteral("Dry Brush"), natural, BrushDef::Nib::Square, 0.8, 0, true, 0.11, 0.05,
             0.16, 0, 0.30, 0.08, 0, 4, 5});
        // A flat nib at a fixed angle *is* calligraphy — §D's "calligraphic"
        // line, and the Line panel's Calligraphic style selects this one.
        add({QStringLiteral("Calligraphy Flat"), natural, BrushDef::Nib::Square, 0.22, 35, false,
             0.05});
        add({QStringLiteral("Calligraphy Chisel"), natural, BrushDef::Nib::Chisel, 0.26, -45, false,
             0.05});

        // --- Paint: wet, loaded, the bristles showing ---
        add({QStringLiteral("Round Bristle"), paint, BrushDef::Nib::Round, 1.0, 0, true, 0.08, 0.04,
             0.10, 0, 0.06, 0.12, 0, 4, 4});
        add({QStringLiteral("Flat Bristle"), paint, BrushDef::Nib::Square, 0.45, 0, true, 0.07, 0.03,
             0.08, 0, 0.08, 0.05, 0, 4, 5});
        add({QStringLiteral("Oil Daub"), paint, BrushDef::Nib::Square, 1.2, 0, true, 0.34, 0.16,
             0.30, 30, 0.08, 0.05});
        add({QStringLiteral("Gouache"), paint, BrushDef::Nib::Round, 1.15, 0, true, 0.13, 0.10, 0.18,
             0, 0.04, 0.14});
        add({QStringLiteral("Wash"), paint, BrushDef::Nib::Round, 1.6, 0, true, 0.30, 0.34, 0.42, 0,
             0.10, 0.30});

        // --- Spray: marks that are meant to be separate ---
        add({QStringLiteral("Dots"), spray, BrushDef::Nib::Round, 0.34, 0, true, 0.62, 0.42, 0.34, 0,
             0.12, 0});
        add({QStringLiteral("Confetti"), spray, BrushDef::Nib::Square, 0.40, 0, false, 0.55, 0.58,
             0.40, 180, 0.10, 0});
        add({QStringLiteral("Stars"), spray, BrushDef::Nib::Star, 0.75, 0, false, 0.95, 0.55, 0.36,
             180, 0.14, 0});
        add({QStringLiteral("Leaves"), spray, BrushDef::Nib::Diamond, 1.5, 0, true, 0.85, 0.50, 0.34,
             55, 0.12, 0});
        add({QStringLiteral("Specks"), spray, BrushDef::Nib::Diamond, 0.22, 0, false, 0.26, 0.70,
             0.55, 180, 0.30, 0});

        // --- Effects: a rhythm doing the work, not a texture ---
        add({QStringLiteral("Ribbon"), effects, BrushDef::Nib::Chisel, 0.30, 0, true, 0.10, 0, 0, 0,
             0, 0.05, 0.30, 9});
        add({QStringLiteral("Rope"), effects, BrushDef::Nib::Chisel, 0.55, 0, true, 0.26, 0, 0.06, 0,
             0, 0});
        add({QStringLiteral("Zigzag"), effects, BrushDef::Nib::Diamond, 0.5, 0, true, 0.22, 0, 0, 0,
             0, 0, 0.45, 2});
        add({QStringLiteral("Thorn"), effects, BrushDef::Nib::Diamond, 1.9, 0, true, 0.45, 0.30, 0.45,
             70, 0.08, 0.10});

        // --- Edge: for the Line panel's Edge Effect, where the line is a
        //     deckle rather than a rule ---
        add({QStringLiteral("Rough Edge"), edge, BrushDef::Nib::Square, 0.8, 0, false, 0.26, 0.20,
             0.50, 180, 0.06, 0});
        add({QStringLiteral("Torn Edge"), edge, BrushDef::Nib::Diamond, 1.1, 0, true, 0.30, 0.26,
             0.60, 40, 0.10, 0});
        add({QStringLiteral("Deckle"), edge, BrushDef::Nib::Round, 1.0, 0, true, 0.78, 0.12, 0.26, 0,
             0, 0});
        add({QStringLiteral("Scallop"), edge, BrushDef::Nib::Round, 1.0, 0, true, 0.92, 0, 0, 0, 0,
             0, 0.18, 2});

        // --- Photo: the six whose ink carries pixels (§30.10) ---
        //
        // Appended, although §7.16 #1's drop-down lists Photo before Edge, and
        // the reason is `add` itself: it derives each brush's seed from its
        // position, so inserting a category in the middle would re-roll the
        // scatter of every brush after it — and the seed is what the artwork
        // looks like (§30.3). Four Edge strokes in somebody's drawing changing
        // shape is a worse outcome than a gallery whose categories are
        // populated in a different order from the drop-down that selects them,
        // which nothing can see: `forCategory` filters by name.
        //
        // A square ribbon and nothing else, because a photo brush's edge *is*
        // the photo: a nib rhythm on top of it would be two characters fighting
        // over one stroke. The one knob kept is the taper, since a stroke that
        // narrows at its ends has to narrow the photo with it.
        //
        // The pitch is a third of a width rather than the eighth the natural
        // media use, and that is not a detail. These stamps are not a rhythm
        // anybody can see — they are how a *ribbon* gets said in this engine's
        // vocabulary — so laying one every eighth of a width spends 130
        // subpaths saying "a ribbon", on every repaint and in every SVG and
        // EPS. Fifty says the same thing. The ceiling is the curve: stamps much
        // longer than this start to show as facets on a tight bend.
        const auto addPhoto = [&add](const QString &name, qreal taper) {
            BrushDef b;
            b.name = name;
            b.category = QStringLiteral("Photo");
            b.nib = BrushDef::Nib::Square;
            b.aspect = 0.40; // a shade over `spacing`, so the stamps abut
            b.spacing = 0.34;
            b.taper = taper;
            b.photo.name = name;
            b.photo.category = b.category;
            b.photo.pixelSize = kPhotoSize;
            add(b);
        };
        addPhoto(QStringLiteral("Spatter"), 0.05);
        addPhoto(QStringLiteral("Grain Wash"), 0.14);
        addPhoto(QStringLiteral("Bokeh"), 0.08);
        addPhoto(QStringLiteral("Foliage"), 0.06);
        addPhoto(QStringLiteral("Smoke"), 0.22);
        addPhoto(QStringLiteral("Frayed Tape"), 0);
        return v;
    }();
    return all;
}

} // namespace

const QVector<BrushDef> &builtIn()
{
    return table();
}

QString defaultName()
{
    // §7.16's default category is Natural Media and its default brush is the
    // first in it, which is the first in the library.
    return table().first().name;
}

QStringList panelCategories()
{
    return {QStringLiteral("Document"),     QStringLiteral("Natural Media"),
            QStringLiteral("Paint"),        QStringLiteral("Spray"),
            QStringLiteral("Effects"),      QStringLiteral("Photo"),
            QStringLiteral("Edge"),         QStringLiteral("My Brushes")};
}

QVector<BrushDef> available(const QVector<BrushDef> &documentBrushes)
{
    QVector<BrushDef> all = table();
    for (const BrushDef &b : documentBrushes) {
        BrushDef mine = b;
        mine.category = QStringLiteral("My Brushes");
        all.push_back(mine);
    }
    return all;
}

QVector<BrushDef> available(const Document &d)
{
    return available(d.brushes);
}

const BrushDef *byName(const QVector<BrushDef> &all, const QString &name)
{
    for (const BrushDef &b : all) {
        if (b.name == name)
            return &b;
    }
    return nullptr;
}

QStringList used(const Document &d)
{
    QStringList out;
    std::function<void(const Node &)> walk = [&](const Node &n) {
        if (n.type == Doc::NodeType::Group) {
            for (const Node &c : n.children)
                walk(c);
            return;
        }
        if (!n.stroke.brush.isEmpty() && !out.contains(n.stroke.brush))
            out << n.stroke.brush;
    };
    if (const Doc::Page *page = d.page()) {
        for (const Doc::Layer &l : page->layers) {
            for (const Node &n : l.children)
                walk(n);
        }
    }
    return out;
}

QVector<BrushDef> forCategory(const Document &d, const QString &category)
{
    const QVector<BrushDef> all = available(d);
    if (category == QLatin1String("Document")) {
        QVector<BrushDef> out;
        for (const QString &name : used(d)) {
            if (const BrushDef *b = byName(all, name))
                out.push_back(*b);
        }
        return out;
    }
    QVector<BrushDef> out;
    for (const BrushDef &b : all) {
        if (b.category == category)
            out.push_back(b);
    }
    return out;
}

QPainterPath outline(const QPainterPath &spine, const BrushDef &b, qreal width,
                     const std::function<qreal(qreal)> &profile)
{
    QPainterPath out;
    out.setFillRule(Qt::WindingFill);
    if (width <= 0 || spine.elementCount() == 0)
        return out;

    const qreal len = spine.length();
    const qreal pitch = qMax(0.01, b.spacing) * width;
    int count = 1;
    if (len > 0)
        count = qBound(2, int(std::ceil(len / pitch)) + 1, kMaxStamps);

    for (int i = 0; i < count; ++i) {
        const qreal t = count == 1 ? 0.0 : qreal(i) / qreal(count - 1);
        if (b.dropout > 0 && b.bristles <= 1 && rnd(b.seed, i, 1) < b.dropout)
            continue;

        qreal wide = width * taperAt(t, b.taper);
        // §C's pressure profile, multiplied in beside the brush's own taper
        // because the two say the same kind of thing about the same stroke: a
        // Taper Both profile on an already-tapered brush is narrower at the
        // ends than either, which is what asking for both means.
        //
        // §30.12's minimum pressure sensitivity is the **floor** under it, and
        // it goes here rather than in the profile itself for the same reason
        // the taper does: it is a property of the brush and the same on every
        // stroke drawn with it, where a profile is the stroke's. At 0.2 the
        // lightest part of a profiled stroke lays a fifth of the width instead
        // of nothing at all.
        if (profile)
            wide *= qMax(qBound(qreal(0), b.minPressure, qreal(1)), profile(t));
        if (b.sizeJitter > 0)
            wide *= 1.0 + b.sizeJitter * sym(b.seed, i, 2);
        if (wide <= 1e-4)
            continue;

        // Qt measures a path's angle counter-clockwise from the x-axis, in a
        // space whose y points down — so the tangent a transform wants is the
        // negative of the one the path reports.
        const qreal tangent = -spine.angleAtPercent(t);
        const qreal radians = qDegreesToRadians(tangent);

        qreal off = 0;
        if (b.scatter > 0)
            off += b.scatter * width * sym(b.seed, i, 3);
        if (b.wave > 0)
            off += b.wave * width * std::sin(2.0 * M_PI * i / qMax(0.5, b.wavePitch));

        qreal angle = b.angle + (b.follow ? tangent : 0.0);
        if (b.angleJitter > 0)
            angle += b.angleJitter * sym(b.seed, i, 4);

        // §30.12's horizontal jitter: the same displacement as `scatter`, taken
        // along the stroke instead of across it. Channel 5, so adding it leaves
        // every other jitter's stream — and therefore every brush drawn before
        // it — bit-identical (§30.3).
        qreal along = 0;
        if (b.jitterAlong > 0)
            along = b.jitterAlong * width * sym(b.seed, i, 5);

        const QPointF at = spine.pointAtPercent(t)
                + QPointF(-std::sin(radians), std::cos(radians)) * off
                + QPointF(std::cos(radians), std::sin(radians)) * along;

        QTransform m;
        m.translate(at.x(), at.y());
        m.rotate(angle);
        const QPainterPath one = stamp(b, qMax(wide * b.aspect, 1e-4), wide, i);
        if (one.elementCount() > 0)
            out.addPath(m.map(one));
    }
    return out;
}

const BrushDef *resolve(const QString &name, const Document *d)
{
    if (name.isEmpty())
        return nullptr;
    // Built-ins first, so a document cannot shadow one by reusing its name —
    // two objects in the same drawing saying "Charcoal" and meaning different
    // things is a worse outcome than a My Brush that has to be renamed.
    if (const BrushDef *b = byName(table(), name))
        return b;
    return d ? byName(d->brushes, name) : nullptr;
}

bool isBrushStroke(const Node &n, const Document *d)
{
    if (n.stroke.brush.isEmpty() || n.stroke.paint.kind == Paint::None)
        return false;
    if (!n.stroke.hairline && n.stroke.width <= 0)
        return false;
    return resolve(n.stroke.brush, d) != nullptr;
}

QPainterPath outline(const QPainterPath &spine, const BrushDef &b, qreal width)
{
    return outline(spine, b, width, nullptr);
}

QPainterPath outlineFor(const Node &n, const QPainterPath &spine, const Document *d)
{
    const BrushDef *b = isBrushStroke(n, d) ? resolve(n.stroke.brush, d) : nullptr;
    if (!b)
        return {};
    const Pressure::Def *p = Pressure::resolve(n.stroke.profile, d);
    const qreal width = n.stroke.hairline ? 1.0 : n.stroke.width;
    if (!p)
        return outline(spine, *b, width);
    return outline(spine, *b, width, [p](qreal t) { return Pressure::widthAt(*p, t); });
}

qreal reach(const BrushDef &b)
{
    // How far the nib's own outline can get from the point it is stamped on,
    // as a multiple of the width. A stamp is rotated — by the tangent, by the
    // brush's angle, by the angle jitter — so this has to be the furthest
    // point of the nib in *any* direction, which for a nib with corners is a
    // corner and not the middle of a side. Half the longest side would be
    // right only for a nib that is a circle or a diamond.
    const qreal hl = qMax(qreal(0), b.aspect) / 2.0; // half the nib along the stroke
    const qreal hw = 0.5;                            // and half of it across
    qreal nib = 0;
    switch (b.nib) {
    case BrushDef::Nib::Round:
    case BrushDef::Nib::Diamond:
        // An ellipse's semi-major axis and a diamond's vertex are both on an
        // axis, so neither reaches past the longer of the two half-extents.
        nib = qMax(hl, hw);
        break;
    case BrushDef::Nib::Chisel:
        // Sheared along the stroke by the 0.8 half-width in `strip()`, so the
        // corner it carries is that much further out.
        nib = std::hypot(hl + 0.4, hw);
        break;
    case BrushDef::Nib::Square:
    case BrushDef::Nib::Star:
        nib = std::hypot(hl, hw);
        break;
    }
    // The size jitter scales the whole stamp, so it scales the corner too.
    nib *= 1.0 + qMax(qreal(0), b.sizeJitter);
    // `jitterAlong` is in for the reason `scatter` is, and it matters at the
    // *ends*: a stamp slid forward off the last point of the spine is ink
    // outside the spine's own bounding box, and bounds that said otherwise
    // would clip it — or, with culling on, drop it at the edge of a repaint.
    return nib + qAbs(b.scatter) + qAbs(b.wave) + qAbs(b.jitterAlong);
}

qreal reachFor(const Node &n, const Document *d)
{
    const BrushDef *b = isBrushStroke(n, d) ? resolve(n.stroke.brush, d) : nullptr;
    if (!b)
        return 0;
    return reach(*b) * (n.stroke.hairline ? 1.0 : n.stroke.width);
}

QPainterPath outlineFor(const Node &n, const Document *d)
{
    if (!isBrushStroke(n, d))
        return {};
    return outlineFor(n, n.path(), d);
}

QPainterPath preview(const BrushDef &b, qreal w, qreal h)
{
    if (w <= 2 || h <= 2)
        return {};
    return outline(previewSpine(w, h), b, previewWidth(h));
}

void paintPreview(QPainter *p, const BrushDef &b, qreal w, qreal h, const QColor &ink, qreal dpr,
                  const Document *d, const QImage &source)
{
    if (!p || w <= 2 || h <= 2)
        return;
    const QPainterPath spine = previewSpine(w, h);
    const qreal width = previewWidth(h);
    const QImage pixels = source.isNull() ? photoPixels(b, d) : asTone(source);
    // The **brush's** own mapping and not the stroke's: a preview has no stroke
    // to read §7.16 #8 off, and `BrushDef::repeat` is the answer the brush
    // carries for exactly that reason (§30.12). Every built-in leaves it at
    // Stretch, so every cell in the library draws what it drew before.
    // `tone()` answers null for the twenty-six that have no photo, which is
    // what makes this one call right for every brush in the library.
    paintInk(p, outline(spine, b, width), ink,
             tone(spine, b, width, b.repeat, pixels, qMax(qreal(1), dpr)), b.opacity);
}

// ----------------------------------------------------- §7.16's Photo ink ---

bool isPhotoStroke(const Node &n, const Document *d)
{
    const BrushDef *b = isBrushStroke(n, d) ? resolve(n.stroke.brush, d) : nullptr;
    return b && b->isPhoto();
}

QImage photoTexture(const QString &name)
{
    const auto gen = generators().constFind(name);
    if (gen == generators().cend())
        return QImage();
    // Cached, unlike `Textures::pixels`, and the difference is how often each
    // is asked: a bitmap fill's generator runs once, when the fill is applied
    // and its pixels go into the asset store, where a photo brush's runs on
    // every repaint of every stroke drawn with it. Six tiles is under 400KB and
    // they are immutable — the whole point of being deterministic.
    static QHash<QString, QImage> made;
    const auto it = made.constFind(name);
    if (it != made.cend())
        return *it;
    return *made.insert(name, renderTone(kPhotoSize, *gen));
}

QImage photoPixels(const BrushDef &b, const Document *d)
{
    if (!b.isPhoto())
        return QImage();
    // The asset first, so a brush made from a photograph on the page beats a
    // built-in that happens to share its name — the opposite of `resolve`'s
    // order, and for a different question: that one is about which *brush* a
    // name means, this one about where one brush's pixels are.
    if (const QImage img = b.photo.image(d); !img.isNull())
        return asTone(img);
    return photoTexture(b.photo.name);
}

qreal Tone::density() const
{
    if (mask.isNull() || at.width() <= 0)
        return 0;
    return qreal(mask.width()) / at.width();
}

Tone tone(const QPainterPath &spine, const BrushDef &b, qreal width, Doc::BrushRepeat repeat,
          const QImage &pixels, qreal pixelsPerUnit)
{
    Tone out;
    if (pixels.isNull() || width <= 0 || spine.elementCount() == 0)
        return out;
    const Walk path = walk(spine);
    if (!path.usable())
        return out;
    const qreal len = path.length();

    // How tall a slice of the photo is drawn: **half the stroke's width**, so
    // the photo's height is the stroke's width exactly, which is what mapping
    // it along the spine is defined to mean. Not §30.4's `reach`, which is a
    // little more than that for a square nib — a band wider than the ink would
    // be a band the ink *cuts*, and a spatter brush whose droplets came out
    // with one flat side is what that looks like.
    //
    // The scatter and the wave are in, and the size jitter multiplies, because
    // those three put ink further out and a stamp the tone did not reach would
    // simply be masked away. All six built-ins have none of them, so for every
    // brush in the library this is exactly half the width.
    //
    // What is deliberately *not* here is the taper, the pressure profile and
    // the nib. All three are in the ink, and the ink is what this is
    // intersected with — the ink is the shape, the tone is the texture, and
    // neither has to recompute the other's half.
    const qreal half = width * (0.5 + qAbs(b.scatter) + qAbs(b.wave))
            * (1.0 + qMax(qreal(0), b.sizeJitter));
    // The *rectangle* is still the ink's whole reach, even though the band
    // inside it is narrower: the mask has to cover every pixel the ink path can
    // hold, or the composite would clip the stroke at the mask's edge.
    const qreal pad = qMax(reach(b) * width, half) + 1;
    QRectF at = spine.boundingRect().adjusted(-pad, -pad, pad, pad);
    if (at.isEmpty())
        return out;

    qreal density = qMax(qreal(0.05), pixelsPerUnit);
    density = qMin(density, std::sqrt(kMaxTonePixels / (at.width() * at.height())));
    const QSize size(qMax(1, int(std::ceil(at.width() * density))),
                     qMax(1, int(std::ceil(at.height() * density))));
    // Grown to whole mask pixels, so the mask is *exactly* `density` pixels to
    // the unit rather than a rounded-up fraction of one. What that buys is at
    // the other end: the composite draws the mask back into `at`, and at 100%
    // that is now a one-to-one blit with nothing resampled.
    at.setWidth(size.width() / density);
    at.setHeight(size.height() / density);
    QImage mask(size, QImage::Format_ARGB32_Premultiplied);
    if (mask.isNull())
        return out;
    mask.fill(Qt::transparent);

    const qreal sw = pixels.width();
    const qreal sh = qMax(qreal(1), qreal(pixels.height()));

    // §30.12's margin trim: the source is **cropped** before any of it is
    // mapped, so a brush exported with transparent space either side is the
    // artwork and not the space. A crop here rather than a resized copy in the
    // asset store, because that is what makes the trim re-editable — the pixels
    // stay exactly as they were exported.
    const qreal cut0 = qBound(qreal(0), b.trimLeft, qreal(0.45)) * sw;
    const qreal cut1 = sw - qBound(qreal(0), b.trimRight, qreal(0.45)) * sw;
    const qreal trimmed = qMax(qreal(1), cut1 - cut0);

    // How long a span of `px` source columns wants to be along the stroke: its
    // aspect taken through the width, since `half` above has already fixed the
    // image's height to the width. So a photo brush is as right at 2pt as at
    // 60pt, for the same reason every other number in a brush is a multiple of
    // the width (§30.1).
    const auto natural = [&](qreal px) { return qMax(width * px / sh, qreal(1e-3)); };

    // §30.12's three parts. The head and the tail are laid down **once**, at
    // their own natural length, and only the body between them repeats — which
    // is the whole difference between one long snake and a row of snakes. A
    // brush with the dividers at the ends has no head and no tail, and every
    // built-in is that brush, so this reduces to the body over the whole
    // stroke and the mapping is the one §30.10 described.
    const qreal headWide = qBound(qreal(0), b.headSplit, qreal(1)) * trimmed;
    const qreal tailWide = (1.0 - qBound(qreal(0), b.tailSplit, qreal(1))) * trimmed;
    qreal headLen = headWide > 0 ? natural(headWide) : 0;
    qreal tailLen = tailWide > 0 ? natural(tailWide) : 0;
    // A stroke too short to hold both ends keeps them in proportion rather than
    // letting the body go negative: nine tenths of it is the two ends, and
    // there is still a body to repeat.
    if (headLen + tailLen > len * 0.9) {
        const qreal squeeze = len * 0.9 / (headLen + tailLen);
        headLen *= squeeze;
        tailLen *= squeeze;
    }
    const qreal bodyWide = qMax(qreal(1), trimmed - headWide - tailWide);
    const qreal bodyFrom = headLen;
    const qreal bodyTo = qMax(bodyFrom, len - tailLen);
    const qreal bodyOne = natural(bodyWide);
    qreal span = bodyTo - bodyFrom;
    switch (repeat) {
    case Doc::BrushRepeat::Stretch:
        // One copy over the body, however long the body is.
        break;
    case Doc::BrushRepeat::Repeat:
        span = bodyOne;
        break;
    case Doc::BrushRepeat::RepeatToFit:
        // A whole number of copies, so no join lands mid-photo at the end of
        // the body — which is the whole difference from `Repeat`.
        span = (bodyTo - bodyFrom) / qreal(qMax(1, qRound((bodyTo - bodyFrom) / bodyOne)));
        break;
    }
    span = qMax(span, qreal(1e-3));

    // The mapping, as a list of runs: one stretch of the stroke and the source
    // columns it shows. Built up front rather than solved inside the slicing
    // loop, because "where is the next join" has three different answers now —
    // the end of the head, the next body copy, the start of the tail — and one
    // list is easier to be right about than three cases in a condition.
    struct Run
    {
        qreal from;
        qreal to;
        qreal x0;
        qreal x1;
    };
    QVector<Run> runs;
    if (headLen > 0)
        runs.push_back({0, headLen, cut0, cut0 + headWide});
    for (qreal start = bodyFrom; start < bodyTo - 1e-6 && runs.size() < kMaxStamps;
         start += span) {
        const qreal stop = qMin(bodyTo, start + span);
        // A last copy cut short shows only as much of the body as it had room
        // for, which is what `Repeat` means and what `RepeatToFit` exists to
        // avoid.
        runs.push_back({start, stop, cut0 + headWide,
                        cut0 + headWide + bodyWide * qBound(qreal(0), (stop - start) / span,
                                                            qreal(1))});
    }
    if (tailLen > 0 && bodyTo < len - 1e-6)
        runs.push_back({bodyTo, len, cut1 - tailWide, cut1});

    QPainter p(&mask);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.setRenderHint(QPainter::Antialiasing, true);
    // Local units to mask pixels. Exactly `density` in both axes, which is what
    // growing `at` above was for.
    QTransform base;
    base.scale(density, density);
    base.translate(-at.x(), -at.y());

    const QVector<qreal> cuts = chords(path);
    // Half a mask pixel of overlap each side. Neighbouring slices sit at
    // slightly different angles, and butted exactly they leave a hairline of
    // paper showing between them on anything but a straight stroke.
    const qreal grow = 0.5 / density;

    // One slice at a time within each run, stopping wherever the curve has
    // turned far enough to need a new chord. A run boundary is a join, and a
    // slice never straddles one — which is what makes `Repeat` exact rather
    // than smeared, and what keeps a three-part brush's head out of its body.
    // The chord cursor is outside the loop because the runs are in order, so it
    // only ever moves forward.
    int next = 1;
    for (const Run &r : runs) {
        const qreal runLen = qMax(r.to - r.from, qreal(1e-9));
        qreal from = r.from;
        for (int guard = 0; from < r.to - 1e-6 && guard < kMaxStamps * 2; ++guard) {
            while (next < cuts.size() && cuts.at(next) <= from + 1e-6)
                ++next;
            const qreal nextChord = next < cuts.size() ? cuts.at(next) : len;
            const qreal to = qMin(r.to, nextChord);
            if (to <= from + 1e-6)
                break;

            const qreal mid = (from + to) / 2;
            const qreal u0 = qBound(qreal(0), (from - r.from) / runLen, qreal(1));
            const qreal u1 = qBound(u0, (to - r.from) / runLen, qreal(1));

            QTransform slice = base;
            const QPointF centre = path.point(mid);
            slice.translate(centre.x(), centre.y());
            slice.rotate(path.heading(mid));
            p.setWorldTransform(slice);

            const qreal along = to - from;
            const qreal wide = r.x1 - r.x0;
            p.drawImage(QRectF(-along / 2 - grow, -half, along + 2 * grow, half * 2), pixels,
                        QRectF(r.x0 + u0 * wide, 0, qMax(qreal(1e-3), (u1 - u0) * wide), sh));
            from = to;
        }
    }
    p.end();

    out.mask = mask;
    out.at = at;
    return out;
}

Tone toneFor(const Node &n, const QPainterPath &spine, const Document *d, qreal pixelsPerUnit)
{
    if (!isPhotoStroke(n, d))
        return {};
    const BrushDef *b = resolve(n.stroke.brush, d);
    const QImage pixels = photoPixels(*b, d);
    if (pixels.isNull())
        return {};
    // No pressure profile here, and that is not an omission: §C's profile
    // narrows the *ink*, which `outlineFor` already applies, and the tone is
    // only ever intersected with the ink. A profiled photo brush stroke is
    // therefore the photo seen through a narrowing ribbon, with one place
    // deciding the width instead of two that could disagree (FORMATS §35.3).
    return tone(spine, *b, n.stroke.hairline ? 1.0 : n.stroke.width, n.stroke.brushRepeat,
                pixels, pixelsPerUnit);
}

Tone toneFor(const Node &n, const Document *d, qreal pixelsPerUnit)
{
    if (!isPhotoStroke(n, d))
        return {};
    return toneFor(n, n.path(), d, pixelsPerUnit);
}

qreal inkOpacity(const Node &n, const Document *d)
{
    const BrushDef *b = isBrushStroke(n, d) ? resolve(n.stroke.brush, d) : nullptr;
    return b ? qBound(qreal(0), b->opacity, qreal(1)) : 1.0;
}

void paintInk(QPainter *p, const QPainterPath &ink, const QBrush &paint, const Tone &t,
              qreal opacity)
{
    if (!p || ink.isEmpty())
        return;
    p->save();
    p->setPen(Qt::NoPen);
    // §30.12's brush opacity, as the painter's and not the paint's: it has to
    // multiply whatever the stroke's own paint already says, and a gradient's
    // per-stop alpha is not something a single QColor could be edited into.
    // Over the whole path, so §30.2's one object survives it.
    const qreal alpha = qBound(qreal(0), opacity, qreal(1));
    if (alpha < 1.0)
        p->setOpacity(p->opacity() * alpha);
    // One path filled with one paint — the plain-brush path, and also the
    // fallback a photo brush takes when its pixels will not resolve. The same
    // degradation §13.13 gives a bitmap fill whose asset has gone, and for the
    // same reason: a stroke that vanished would be worse than one that is flat.
    if (t.isNull()) {
        p->setBrush(paint);
        p->drawPath(ink);
        p->restore();
        return;
    }

    QImage layer(t.mask.size(), QImage::Format_ARGB32_Premultiplied);
    if (layer.isNull()) {
        p->setBrush(paint);
        p->drawPath(ink);
        p->restore();
        return;
    }
    layer.fill(Qt::transparent);
    QTransform m;
    m.scale(qreal(t.mask.width()) / t.at.width(), qreal(t.mask.height()) / t.at.height());
    m.translate(-t.at.x(), -t.at.y());
    {
        // Offscreen, because `DestinationIn` against the page would erase
        // whatever is already underneath the stroke. Note what goes on first:
        // the stroke's **own paint over the whole one path**, so a gradient
        // still ramps across the whole stroke and a transparency ramp still
        // applies to it as a body — the four things §30.2 bought, all four kept
        // (FORMATS §30.10).
        QPainter lp(&layer);
        lp.setRenderHint(QPainter::Antialiasing, true);
        lp.setWorldTransform(m);
        lp.setPen(Qt::NoPen);
        lp.setBrush(paint);
        lp.drawPath(ink);
        lp.setWorldTransform(QTransform());
        lp.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        lp.drawImage(0, 0, t.mask);
    }
    p->setRenderHint(QPainter::SmoothPixmapTransform, true);
    p->drawImage(t.at, layer);
    p->restore();
}

BrushDef variant(const BrushDef &b, const QString &name)
{
    BrushDef out = b;
    out.name = name;
    out.category = QStringLiteral("My Brushes");
    out.seed = b.seed * 31 + name.size() * 7 + 13;
    return out;
}

} // namespace Brushes
