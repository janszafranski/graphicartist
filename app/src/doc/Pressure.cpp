#include "Pressure.h"

#include <QtMath>

#include <algorithm>
#include <cmath>

using Doc::Node;
using Doc::Paint;

namespace Pressure {
namespace {

/** The library. Seven shapes, each one a different *answer* to what a hand
 *  does to a pen rather than seven settings of the same answer:
 *
 *  - two one-way tapers, which is a stroke you start or finish in the air;
 *  - the symmetrical taper, which is the calligrapher's stroke and the one
 *    anybody reaching for this feature is reaching for;
 *  - Swell and Pinch, which are the same symmetry without the ends vanishing
 *    — a line that stays a line all the way along it;
 *  - Flick, which is asymmetric: pressed quickly, held, released;
 *  - Ripple, which repeats, and is the only one whose shape depends on how
 *    long the stroke is rather than only on where you are along it.
 *
 *  `min` and `max` are left at 0 and 1 on all seven: a preset that already
 *  clipped its own range would give the panel's Min / Max width nothing to do
 *  and would hide the curve's real shape behind two numbers. */
const QVector<Def> &table()
{
    static const QVector<Def> all = {
        {QStringLiteral("Taper In"), {0.0, 1.0}, 0, 1},
        {QStringLiteral("Taper Out"), {1.0, 0.0}, 0, 1},
        {QStringLiteral("Taper Both"), {0.0, 1.0, 0.0}, 0, 1},
        {QStringLiteral("Swell"), {0.35, 1.0, 0.35}, 0, 1},
        {QStringLiteral("Pinch"), {1.0, 0.3, 1.0}, 0, 1},
        {QStringLiteral("Flick"), {0.1, 1.0, 0.85, 0.35}, 0, 1},
        {QStringLiteral("Ripple"), {0.35, 1.0, 0.35, 1.0, 0.35, 1.0, 0.35}, 0, 1},
    };
    return all;
}

/** The most segments one profiled stroke may be built from.
 *
 *  The same kind of cap `Brushes`' `kMaxStamps` is, and for the same reason: a
 *  profiled stroke across a 10,000px page must not cost tens of thousands of
 *  subpaths on every repaint. Flattening already bounds the count for a curve;
 *  this bounds it for a polyline somebody traced with the Pencil. */
constexpr int kMaxSegments = 4000;

/** Half the width at @a t, never quite zero.
 *
 *  A quad of width 0 is not a point, it is an empty subpath, so a stroke
 *  tapering to nothing would stop a visible distance short of where it was
 *  drawn. The floor is in document px rather than a fraction of the width,
 *  because what it is guarding against is a gap you can see. */
qreal halfAt(const Def &p, qreal t, qreal width)
{
    return qMax(qreal(0.01), width * widthAt(p, t) / 2.0);
}

/** The unit normal of a → b, or a null point when the two coincide. */
QPointF normalOf(QPointF a, QPointF b)
{
    const QPointF d = b - a;
    const qreal len = std::hypot(d.x(), d.y());
    if (len < 1e-9)
        return {};
    return QPointF(-d.y() / len, d.x() / len);
}

/** Add @a loop as a closed subpath, **wound the same way as every other piece**
 *  of the ribbon.
 *
 *  This is the whole reason the ink reads as one body. The pieces overlap by
 *  design, and under a winding fill two overlapping loops of *opposite*
 *  orientation cancel: the stroke comes out with a hole down the middle of
 *  every joint, which is exactly what happened the first time this was written.
 *  A quad's orientation falls out of the direction of the segment it came from,
 *  so it cannot be relied on — it is normalised here instead, by signed area.
 *
 *  §30's brush engine never meets this because every stamp comes out of one
 *  builder and so is already consistent. */
void addLoop(QPainterPath *out, const QPolygonF &loop)
{
    if (loop.size() < 3)
        return;
    qreal twiceArea = 0;
    for (int i = 0; i < loop.size(); ++i) {
        const QPointF a = loop.at(i);
        const QPointF b = loop.at((i + 1) % loop.size());
        twiceArea += a.x() * b.y() - b.x() * a.y();
    }
    if (twiceArea >= 0) {
        out->addPolygon(loop);
    } else {
        QPolygonF flipped = loop;
        std::reverse(flipped.begin(), flipped.end());
        out->addPolygon(flipped);
    }
    out->closeSubpath();
}

/** A disc as a polygon rather than through `addEllipse`, so it goes through
 *  `addLoop` and takes the same orientation as the quads. 24 sides, which puts
 *  a vertex exactly on each axis — a round cap is then exactly as wide as the
 *  stroke it caps, and not a flat-sided fraction under it. */
void addDisc(QPainterPath *out, QPointF at, qreal half)
{
    constexpr int kSides = 24;
    QPolygonF disc;
    for (int i = 0; i < kSides; ++i) {
        const qreal a = 2.0 * M_PI * i / kSides;
        disc << at + QPointF(std::cos(a) * half, std::sin(a) * half);
    }
    addLoop(out, disc);
}

} // namespace

const QVector<Def> &builtIn()
{
    return table();
}

QVector<Def> available(const Doc::Document &d)
{
    QVector<Def> out = table();
    for (const Def &mine : d.profiles) {
        int at = -1;
        for (int i = 0; i < out.size(); ++i) {
            if (out.at(i).name == mine.name) {
                at = i;
                break;
            }
        }
        if (at >= 0)
            out[at] = mine;
        else
            out.push_back(mine);
    }
    return out;
}

QStringList names(const Doc::Document *d)
{
    QStringList out = {QStringLiteral("None")};
    for (const Def &p : d ? available(*d) : table())
        out << p.name;
    return out;
}

const Def *resolve(const QString &name, const Doc::Document *d)
{
    if (name.isEmpty())
        return nullptr;
    // The document's own first, so a profile saved over a preset's name is the
    // one the drawing is drawn with — which is what `available()` shows and so
    // is the only answer that can agree with the panel.
    if (d) {
        for (const Def &p : d->profiles) {
            if (p.name == name)
                return &p;
        }
    }
    for (const Def &p : table()) {
        if (p.name == name)
            return &p;
    }
    return nullptr;
}

qreal widthAt(const Def &p, qreal t)
{
    if (p.samples.size() < 2)
        return qBound(qreal(0), p.max, qreal(1));
    const qreal at = qBound(qreal(0), t, qreal(1)) * (p.samples.size() - 1);
    const int i = qMin(int(at), p.samples.size() - 2);
    const qreal f = at - i;
    const qreal s = p.samples.at(i) * (1 - f) + p.samples.at(i + 1) * f;
    return qBound(qreal(0), p.min + (p.max - p.min) * s, qreal(1));
}

bool isProfiled(const Node &n, const Doc::Document *d)
{
    if (n.stroke.paint.kind == Paint::None)
        return false;
    if (!n.stroke.hairline && n.stroke.width <= 0)
        return false;
    // A brush stroke is already ink. The profile still applies — it scales the
    // brush's own stamps (FORMATS §35.3) — but the brush builds the outline,
    // so this answers no and there is one ink per stroke rather than two laid
    // over each other.
    if (!n.stroke.brush.isEmpty())
        return false;
    return resolve(n.stroke.profile, d) != nullptr;
}

QPainterPath outline(const QPainterPath &spine, const Def &p, qreal width, Qt::PenCapStyle cap)
{
    QPainterPath out;
    out.setFillRule(Qt::WindingFill);
    if (width <= 0 || spine.elementCount() == 0)
        return out;

    // Flattened once, here, rather than sampled with pointAtPercent: a quad per
    // segment needs the segment, and asking the path for 4,000 points by
    // percentage costs a length integration each time.
    const QList<QPolygonF> subpaths = spine.toSubpathPolygons();
    qreal total = 0;
    int segments = 0;
    for (const QPolygonF &poly : subpaths) {
        for (int i = 1; i < poly.size(); ++i) {
            total += QLineF(poly.at(i - 1), poly.at(i)).length();
            ++segments;
        }
    }
    if (total < 1e-9 || segments == 0)
        return out;
    // Past the cap, segments are merged by skipping vertices: the stroke reads
    // very slightly straighter, which on a path this long is a sub-pixel claim.
    const int stride = qMax(1, (segments + kMaxSegments - 1) / kMaxSegments);
    // And **below** it they are subdivided, which is the other half of the same
    // problem and the easier one to miss: flattening a *straight* line gives
    // two points, so a stroke drawn with the Straight Line tool arrives as one
    // segment. Built from that alone it would be a single quad running from the
    // profile's first sample to its last, with nothing of the curve in between
    // — a Taper Both line would be a 0.02px sliver rather than a stroke.
    //
    // Enough pieces for the curve to be read, not for the line to be smooth: a
    // couple of dozen per sample interval puts the error well under a pixel at
    // any width this application draws at.
    const int target = qBound(32, (p.samples.size() - 1) * 24, kMaxSegments);
    const qreal longestPiece = total / target;

    qreal walked = 0;
    for (const QPolygonF &poly : subpaths) {
        if (poly.size() < 2) {
            // A subpath that is one point still has a width, and a round cap
            // makes it a dot. Anything else makes it nothing, which is what a
            // zero-length line looks like with a flat cap.
            if (poly.size() == 1 && cap == Qt::RoundCap)
                addDisc(&out, poly.first(), halfAt(p, walked / total, width));
            continue;
        }

        // The vertices this subpath actually uses, after the stride.
        QVector<int> keep;
        for (int i = 0; i < poly.size(); i += stride)
            keep.push_back(i);
        if (keep.last() != poly.size() - 1)
            keep.push_back(poly.size() - 1);

        const qreal startedAt = walked;
        qreal here = startedAt;
        for (int k = 1; k < keep.size(); ++k) {
            const QPointF a = poly.at(keep.at(k - 1));
            const QPointF b = poly.at(keep.at(k));
            const qreal step = QLineF(a, b).length();
            const QPointF nrm = normalOf(a, b);
            if (nrm.isNull()) {
                here += step;
                continue;
            }
            const int pieces = qMax(1, int(std::ceil(step / longestPiece)));
            for (int j = 0; j < pieces; ++j) {
                const QPointF pa = a + (b - a) * (qreal(j) / pieces);
                const QPointF pb = a + (b - a) * (qreal(j + 1) / pieces);
                const qreal ha = halfAt(p, (here + step * j / pieces) / total, width);
                const qreal hb = halfAt(p, (here + step * (j + 1) / pieces) / total, width);
                QPolygonF quad;
                quad << pa + nrm * ha << pb + nrm * hb << pb - nrm * hb << pa - nrm * ha;
                addLoop(&out, quad);
            }
            // A disc at the joint — but only at a **real vertex**, where the
            // direction changes and the two quads leave a notch between them.
            // The sub-pieces above are collinear by construction, so quad j's
            // far edge is quad j+1's near edge exactly and a disc there would
            // buy nothing. It would also cost something: a disc reaches half a
            // width *along* the stroke as well as across it, so one at the
            // joint next to the end would round off a flat cap by up to a
            // half-width — which is how this was first written, and visible.
            if (k < keep.size() - 1)
                addDisc(&out, b, halfAt(p, (here + step) / total, width));
            here += step;
        }

        const qreal endedAt = here;
        const QPointF first = poly.first();
        const QPointF last = poly.at(poly.size() - 1);
        const bool closed = QLineF(first, last).length() < 1e-6;
        if (closed) {
            // A closed spine has a joint where it meets itself, not two ends,
            // so it takes a disc there and no cap at all. The profile still
            // runs once round it, which leaves a width step at the seam — said
            // out loud in FORMATS §35.2 rather than smoothed over, because a
            // profile is a thing with a start and an end and a loop is not.
            addDisc(&out, first, halfAt(p, startedAt / total, width));
        } else if (cap == Qt::RoundCap) {
            addDisc(&out, first, halfAt(p, startedAt / total, width));
            addDisc(&out, last, halfAt(p, endedAt / total, width));
        } else if (cap == Qt::SquareCap) {
            const auto square = [&out](QPointF at, QPointF towards, qreal half) {
                const QPointF nrm = normalOf(at, towards);
                if (nrm.isNull())
                    return;
                // Away from `towards`, which is the neighbour: the normal is
                // the direction rotated a quarter turn, so rotating it back the
                // other way is the direction *reversed* and that is out of the
                // stroke at either end.
                const QPointF along = QPointF(-nrm.y(), nrm.x()) * half;
                QPolygonF box;
                box << at + nrm * half << at + nrm * half + along << at - nrm * half + along
                    << at - nrm * half;
                addLoop(&out, box);
            };
            // `towards` is the neighbour, so `along` points *out* of the stroke
            // at the start and has to be flipped at the end.
            square(first, poly.at(1), halfAt(p, startedAt / total, width));
            square(last, poly.at(poly.size() - 2), halfAt(p, endedAt / total, width));
        }
        walked = here;
    }
    return out;
}

QPainterPath outlineFor(const Node &n, const QPainterPath &spine, const Doc::Document *d)
{
    const Def *p = isProfiled(n, d) ? resolve(n.stroke.profile, d) : nullptr;
    if (!p)
        return {};
    return outline(spine, *p, n.stroke.hairline ? 1.0 : n.stroke.width, n.stroke.cap);
}

QPainterPath preview(const Def &p, qreal w, qreal h)
{
    if (w <= 2 || h <= 2)
        return {};
    // A straight sweep, unlike a brush's S: what tells two profiles apart is
    // the width at each point along the stroke, and a curve would hide half of
    // that behind the bend it puts in the ink.
    const qreal pad = qMax(qreal(1.5), w * 0.08);
    QPainterPath spine;
    spine.moveTo(pad, h / 2);
    spine.lineTo(w - pad, h / 2);
    return outline(spine, p, qMax(qreal(2.0), h * 0.62), Qt::RoundCap);
}

} // namespace Pressure
