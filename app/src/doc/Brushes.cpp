#include "Brushes.h"

#include "Pressure.h"

#include <QtMath>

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

/** The table. Twenty-six brushes, five nibs and thirteen numbers each — the
 *  whole library, which is the point of making a brush a row rather than an
 *  asset. `seed` differs per brush so that two scatter brushes of the same
 *  shape do not scatter in step. */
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
        if (profile)
            wide *= qMax(qreal(0), profile(t));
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

        const QPointF at = spine.pointAtPercent(t)
                + QPointF(-std::sin(radians), std::cos(radians)) * off;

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
    const Pressure::Def *p = Pressure::resolve(n.stroke.profile);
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
    return nib + qAbs(b.scatter) + qAbs(b.wave);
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
    // An S rather than a straight line: half of what tells two brushes apart
    // is what they do on a curve — whether the nib turns with it, how the
    // scatter falls on the outside of a bend.
    const qreal pad = qMax(qreal(2), h * 0.22);
    QPainterPath spine;
    spine.moveTo(pad, h - pad);
    spine.cubicTo(w * 0.34, h - pad, w * 0.22, pad, w * 0.52, pad);
    spine.cubicTo(w * 0.84, pad, w * 0.70, h - pad, w - pad, h - pad);
    // A thumbnail that used the tool's own width would show a 1px smear for a
    // hairline and a solid block for a 60pt wash. A fixed fraction of the cell
    // shows the rhythm, which is what the gallery is for.
    return outline(spine, b, qMax(qreal(2.2), h * 0.17));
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
