#include "Measure.h"

#include "Curve.h"
#include "Doubles.h"
#include "TextLayout.h"
#include "geom/Geom.h"
#include "render/Arrows.h"

#include <QFont>
#include <QPainterPathStroker>
#include <QtMath>

#include <algorithm>
#include <limits>

using namespace Doc;

namespace Measure {

namespace {

constexpr int kPorts = 9;

/** How far a connector stands off a connection point before it turns. Enough
 *  that the elbow is visibly outside the shape at any sensible zoom, small
 *  enough that two boxes a centimetre apart still get a sane route. */
constexpr qreal kStub = 14;

/** The clearance `routeAround` keeps between a route and a box it is going
 *  past. A route that grazed an edge would look like it was touching. */
constexpr qreal kClearance = 8;

/** Half the width of a jump (§7.26 #3), in document pixels. */
constexpr qreal kJump = 4.5;

QPointF unitVector(QPointF v)
{
    const qreal len = std::hypot(v.x(), v.y());
    return len > 1e-9 ? v / len : QPointF(1, 0);
}

QPointF perpendicular(QPointF v)
{
    return QPointF(-v.y(), v.x());
}

/** The spine width a derived node's ribbons are built at. Hairline cannot be a
 *  length (see Measure.h) and becomes the thinnest one that still prints. */
qreal ribbonWidth(const Stroke &s)
{
    if (s.hairline)
        return 0.5;
    return qBound(0.1, s.width, 200.0);
}

/** @a head with its fill rule resolved, so that unioning it into one winding
 *  path cannot fill in a Hollow arrowhead's hole. */
QPainterPath flattened(const QPainterPath &head)
{
    return head.fillRule() == Qt::OddEvenFill ? head.simplified() : head;
}

/** One arrowhead, tip at @a at, pointing along @a radians. */
QPainterPath headAt(Arrow a, qreal width, QPointF at, qreal radians)
{
    if (a == Arrow::None)
        return QPainterPath();
    QTransform place;
    place.translate(at.x(), at.y());
    place.rotateRadians(radians);
    return place.map(flattened(Arrows::path(a, width)));
}

/** @a spine turned into the filled ribbon that is actually drawn, honouring the
 *  stroke's dash pattern — which is how §7.26 #8's Dash is expressed, since a
 *  derived node has no pen for Qt to dash.
 *
 *  #8's **Double** is expressed here too, and for exactly the same reason: it is
 *  two parallel ribbons rather than one, built by `Doubles::outline` so that the
 *  connector row and the Line panel cannot disagree about what Double looks
 *  like (FORMATS §30.11). The two are exclusive, which is why this is an
 *  `else` and not a second pass — a double line is not a dash pattern. */
QPainterPath ribbon(const QPainterPath &spine, const Stroke &style)
{
    if (spine.isEmpty())
        return QPainterPath();
    if (Doubles::isDouble(style))
        return Doubles::outline(spine, style, ribbonWidth(style));
    QPainterPathStroker stroker;
    stroker.setWidth(ribbonWidth(style));
    stroker.setCapStyle(Qt::FlatCap);
    stroker.setJoinStyle(Qt::MiterJoin);
    if (!style.dash.isEmpty())
        stroker.setDashPattern(QVector<qreal>(style.dash));
    return stroker.createStroke(spine);
}

QPainterPath polyline(const QVector<QPointF> &pts)
{
    QPainterPath p;
    if (pts.size() < 2)
        return p;
    p.moveTo(pts.first());
    for (int i = 1; i < pts.size(); ++i)
        p.lineTo(pts.at(i));
    return p;
}

QPainterPath segment(QPointF a, QPointF b)
{
    QPainterPath p;
    p.moveTo(a);
    p.lineTo(b);
    return p;
}

/** Points no further apart than a tenth of a pixel are the same point. Used to
 *  drop the degenerate corners a route picks up when two boxes happen to line
 *  up exactly. */
bool same(QPointF a, QPointF b)
{
    return std::hypot(a.x() - b.x(), a.y() - b.y()) < 0.1;
}

QVector<QPointF> tidy(const QVector<QPointF> &pts)
{
    QVector<QPointF> out;
    for (QPointF p : pts) {
        if (!out.isEmpty() && same(out.last(), p))
            continue;
        out.push_back(p);
    }
    // Drop a point that sits on the straight line between its neighbours: it is
    // a corner with no turn in it, and a corner radius applied to one would
    // round a bend that is not there.
    for (int i = 1; i + 1 < out.size();) {
        const QPointF u = unitVector(out.at(i) - out.at(i - 1));
        const QPointF v = unitVector(out.at(i + 1) - out.at(i));
        if (qAbs(u.x() * v.y() - u.y() * v.x()) < 1e-6 && u.x() * v.x() + u.y() * v.y() > 0)
            out.remove(i);
        else
            ++i;
    }
    return out;
}

/** True when the segment @a a–@a b passes through @a box. */
bool segmentHitsRect(QPointF a, QPointF b, const QRectF &box)
{
    if (box.isNull())
        return false;
    if (box.contains(a) || box.contains(b))
        return true;
    // Axis-aligned segments are the only ones a right-angled route makes, and
    // they reduce to an overlap test on each axis.
    if (qFuzzyCompare(a.y() + 1, b.y() + 1)) {
        if (a.y() < box.top() || a.y() > box.bottom())
            return false;
        return qMax(qMin(a.x(), b.x()), box.left()) <= qMin(qMax(a.x(), b.x()), box.right());
    }
    if (qFuzzyCompare(a.x() + 1, b.x() + 1)) {
        if (a.x() < box.left() || a.x() > box.right())
            return false;
        return qMax(qMin(a.y(), b.y()), box.top()) <= qMin(qMax(a.y(), b.y()), box.bottom());
    }
    // A slanted segment — a straight connector. Clip it against the box
    // (Liang–Barsky), which is exact and cheaper than four segment crossings.
    qreal t0 = 0, t1 = 1;
    const qreal dx = b.x() - a.x(), dy = b.y() - a.y();
    const qreal p[4] = {-dx, dx, -dy, dy};
    const qreal q[4] = {a.x() - box.left(), box.right() - a.x(), a.y() - box.top(),
                        box.bottom() - a.y()};
    for (int i = 0; i < 4; ++i) {
        if (qFuzzyIsNull(p[i])) {
            if (q[i] < 0)
                return false;
            continue;
        }
        const qreal r = q[i] / p[i];
        if (p[i] < 0)
            t0 = qMax(t0, r);
        else
            t1 = qMin(t1, r);
        if (t0 > t1)
            return false;
    }
    return true;
}

/** A five-leg route that goes **round** @a box rather than between the two
 *  ends, with its long middle leg at @a over.
 *
 *  The corridor search cannot help with the case this exists for: two ports
 *  facing each other with something in between are usually *collinear*, so the
 *  three-leg route degenerates to the straight line between them and moving the
 *  corridor moves a leg of zero length. Nothing about which x the middle leg
 *  sits at can get a horizontal line past a wall on the same horizontal.
 *
 *  The two turns are placed halfway between each end and the side of the box it
 *  is on, which works whichever way round the two ends happen to be. */
QVector<QPointF> bypass(QPointF p, QPointF q, const QRectF &box, qreal over, bool horizontal)
{
    const auto leaveAt = [&](qreal v, qreal lo, qreal hi) {
        if (v < lo)
            return (v + lo) / 2;
        if (v > hi)
            return (v + hi) / 2;
        return v;
    };
    if (horizontal) {
        const qreal x1 = leaveAt(p.x(), box.left(), box.right());
        const qreal x2 = leaveAt(q.x(), box.left(), box.right());
        return {p, QPointF(x1, p.y()), QPointF(x1, over), QPointF(x2, over), QPointF(x2, q.y()), q};
    }
    const qreal y1 = leaveAt(p.y(), box.top(), box.bottom());
    const qreal y2 = leaveAt(q.y(), box.top(), box.bottom());
    return {p, QPointF(p.x(), y1), QPointF(over, y1), QPointF(over, y2), QPointF(q.x(), y2), q};
}

int hitsAlong(const QVector<QPointF> &pts, const QVector<QRectF> &boxes)
{
    int hits = 0;
    for (int i = 0; i + 1 < pts.size(); ++i) {
        for (const QRectF &b : boxes) {
            if (segmentHitsRect(pts.at(i), pts.at(i + 1), b))
                ++hits;
        }
    }
    return hits;
}

/** The orthogonal path from @a p to @a q that leaves along @a nFrom and arrives
 *  along @a nTo, with @a corridor as the shared coordinate of the middle leg
 *  when there is one.
 *
 *  Two ports facing the same axis get the three-leg route the corridor belongs
 *  to; two facing different axes get the single-corner L, which has no free
 *  parameter at all — so `routeAround` has nothing to vary there, and
 *  `orthogonal` says so by ignoring @a corridor in that case. */
QVector<QPointF> orthogonal(QPointF p, QPointF nFrom, QPointF q, QPointF nTo, qreal corridor)
{
    const bool horizFrom = qFuzzyIsNull(nFrom.y());
    const bool horizTo = qFuzzyIsNull(nTo.y());
    if (horizFrom && horizTo)
        return {p, QPointF(corridor, p.y()), QPointF(corridor, q.y()), q};
    if (!horizFrom && !horizTo)
        return {p, QPointF(p.x(), corridor), QPointF(q.x(), corridor), q};
    if (horizFrom)
        return {p, QPointF(q.x(), p.y()), q};
    return {p, QPointF(p.x(), q.y()), q};
}

/** @a pts with every corner rounded to @a radius. */
QPainterPath rounded(const QVector<QPointF> &pts, qreal radius)
{
    QPainterPath path;
    if (pts.size() < 2)
        return path;
    if (radius <= 0.01 || pts.size() == 2)
        return polyline(pts);
    path.moveTo(pts.first());
    for (int i = 1; i + 1 < pts.size(); ++i) {
        const QPointF v = pts.at(i);
        const QPointF toPrev = pts.at(i - 1) - v;
        const QPointF toNext = pts.at(i + 1) - v;
        // Never eat more than half of either leg: a radius larger than the leg
        // would round past the next corner and cross back over itself.
        const qreal t = qMin(radius, qMin(std::hypot(toPrev.x(), toPrev.y()),
                                          std::hypot(toNext.x(), toNext.y()))
                                     / 2);
        path.lineTo(v + unitVector(toPrev) * t);
        path.quadTo(v, v + unitVector(toNext) * t);
    }
    path.lineTo(pts.last());
    return path;
}

/** Every intersection of @a pts with @a other, as the point and which of @a
 *  pts's segments it fell on. */
struct Crossing
{
    int segment = 0;
    QPointF at;
};

bool intersect(QPointF a, QPointF b, QPointF c, QPointF e, QPointF *out)
{
    const QPointF r = b - a, s = e - c;
    const qreal denom = r.x() * s.y() - r.y() * s.x();
    if (qAbs(denom) < 1e-9)
        return false; // parallel, including two legs lying on top of each other
    const QPointF ac = c - a;
    const qreal t = (ac.x() * s.y() - ac.y() * s.x()) / denom;
    const qreal u = (ac.x() * r.y() - ac.y() * r.x()) / denom;
    if (t < 0.001 || t > 0.999 || u < 0.001 || u > 0.999)
        return false; // an end touching a line is not a crossing
    *out = a + r * t;
    return true;
}

/** @a pts with a jump put in at each crossing in @a cuts.
 *
 *  Done on the polyline rather than on the painted path because that keeps one
 *  answer for "where does this connector go" — the jumps are legs of the route
 *  like any other, so they round, they dash and they export with no special
 *  case anywhere. The Gap style is the one that cannot be a leg, and it comes
 *  back as a second subpath instead. */
QVector<QVector<QPointF>> withJumps(const QVector<QPointF> &pts, const QVector<Crossing> &cuts,
                                    JumpStyle style)
{
    if (cuts.isEmpty() || style == JumpStyle::None)
        return {pts};
    QVector<QVector<QPointF>> subs;
    QVector<QPointF> run{pts.first()};
    for (int i = 0; i + 1 < pts.size(); ++i) {
        const QPointF a = pts.at(i), b = pts.at(i + 1);
        const QPointF dir = unitVector(b - a);
        const QPointF nrm = perpendicular(dir);
        // The crossings on this leg, in the order they are met.
        QVector<QPointF> here;
        for (const Crossing &c : cuts) {
            if (c.segment == i)
                here.push_back(c.at);
        }
        std::sort(here.begin(), here.end(), [&](QPointF x, QPointF y) {
            return QPointF::dotProduct(x - a, dir) < QPointF::dotProduct(y - a, dir);
        });
        for (QPointF x : here) {
            const QPointF before = x - dir * kJump;
            const QPointF after = x + dir * kJump;
            if (QPointF::dotProduct(before - a, dir) <= 0
                || QPointF::dotProduct(b - after, dir) <= 0)
                continue; // no room for a jump this close to a corner
            run.push_back(before);
            switch (style) {
            case JumpStyle::Arc:
                // Four points on a semicircle is close enough at this size and
                // keeps the whole route one polyline.
                run.push_back(before + nrm * kJump * 0.7 + dir * kJump * 0.3);
                run.push_back(x + nrm * kJump);
                run.push_back(after + nrm * kJump * 0.7 - dir * kJump * 0.3);
                break;
            case JumpStyle::Square:
                run.push_back(before + nrm * kJump);
                run.push_back(after + nrm * kJump);
                break;
            case JumpStyle::Gap:
                subs.push_back(run);
                run = QVector<QPointF>{after};
                continue;
            case JumpStyle::None:
                break;
            }
            run.push_back(after);
        }
        run.push_back(b);
    }
    subs.push_back(run);
    return subs;
}

/** The boxes a connector on page @a page should not pass through: every
 *  top-level object on it that is not one of the connector's own two ends.
 *
 *  Top-level rather than every descendant, because a group is one thing on a
 *  flowchart — routing between the members of a group would be routing through
 *  the thing the group draws. */
QVector<QRectF> obstacles(const Document &d, const Page &page, int skipA, int skipB)
{
    QVector<QRectF> boxes;
    for (const Layer &l : page.layers) {
        if (!l.visible)
            continue;
        for (const Node &n : l.children) {
            if (!n.visible || n.id == skipA || n.id == skipB)
                continue;
            if (Doc::isDerived(n.type))
                continue; // a connector is not a wall; crossing one is a jump
            const QRectF box = worldBounds(d, n.id);
            if (!box.isNull())
                boxes.push_back(box.adjusted(-kClearance, -kClearance, kClearance, kClearance));
        }
    }
    return boxes;
}

/** The page a node is on, or nullptr. */
const Page *pageOf(const Document &d, int id)
{
    const NodeRef at = locate(d, id);
    if (!at.isValid())
        return nullptr;
    const QVector<Page> &list = at.master ? d.masters : d.pages;
    return at.page < list.size() ? &list.at(at.page) : nullptr;
}

} // namespace

// --------------------------------------------------------- connection points ---

int portCount()
{
    return kPorts;
}

QVector<QPointF> ports(const Document &d, int id)
{
    const QRectF b = worldBounds(d, id);
    if (b.isNull())
        return {};
    return {QPointF(b.center().x(), b.top()),    // 0 top
            QPointF(b.right(), b.center().y()),  // 1 right
            QPointF(b.center().x(), b.bottom()), // 2 bottom
            QPointF(b.left(), b.center().y()),   // 3 left
            b.topLeft(),                         // 4
            b.topRight(),                        // 5
            b.bottomRight(),                     // 6
            b.bottomLeft(),                      // 7
            b.center()};                         // 8
}

QPointF portNormal(int port)
{
    switch (port) {
    case 0:
        return QPointF(0, -1);
    case 1:
        return QPointF(1, 0);
    case 2:
        return QPointF(0, 1);
    case 3:
        return QPointF(-1, 0);
    case 4:
        return unitVector(QPointF(-1, -1));
    case 5:
        return unitVector(QPointF(1, -1));
    case 6:
        return unitVector(QPointF(1, 1));
    case 7:
        return unitVector(QPointF(-1, 1));
    default:
        return QPointF(0, 0);
    }
}

int resolvePort(const Document &d, const Pin &an, QPointF towards)
{
    const QVector<QPointF> p = ports(d, an.node);
    if (p.isEmpty())
        return -1;
    if (an.port >= 0 && an.port < p.size())
        return an.port;
    int best = 0;
    qreal bestDist = std::numeric_limits<qreal>::max();
    for (int i = 0; i < 4; ++i) { // edge midpoints only — see Measure.h
        const QPointF v = p.at(i) - towards;
        const qreal dist = std::hypot(v.x(), v.y());
        if (dist < bestDist) {
            bestDist = dist;
            best = i;
        }
    }
    return best;
}

QPointF anchorPoint(const Document &d, const Pin &an, QPointF towards)
{
    if (an.node == 0)
        return an.at;
    const Node *n = find(d, an.node);
    if (!n || Doc::isDerived(n->type))
        return an.at; // the target has gone, or is itself derived
    const QVector<QPointF> p = ports(d, an.node);
    const int port = resolvePort(d, an, towards);
    return port >= 0 && port < p.size() ? p.at(port) : an.at;
}

namespace {

/** The hint a port of -1 is chosen against: the other end's object centre, or
 *  its free point.
 *
 *  Its *centre* rather than its resolved point, which is what keeps the choice
 *  stable. Resolving each end against the other end's resolved point is a fixed
 *  point two boxes side by side do not always have — each would keep choosing
 *  the face the other just left — and an oscillation in geometry that is
 *  rebuilt after every edit is a connector that flickers. */
QPointF hintFor(const Document &d, const Pin &an)
{
    if (an.node == 0)
        return an.at;
    const QRectF b = worldBounds(d, an.node);
    return b.isNull() ? an.at : b.center();
}

} // namespace

// ------------------------------------------------------------------ dimensions ---

void span(const Document &d, const Node &n, QPointF *p, QPointF *q)
{
    const QPointF a = anchorPoint(d, n.dim.a, hintFor(d, n.dim.b));
    const QPointF b = anchorPoint(d, n.dim.b, hintFor(d, n.dim.a));
    DimKind kind = n.dim.kind;
    if (kind == DimKind::Auto) {
        // What makes Auto automatic: the axis the span mostly runs along, read
        // every refresh. Rotate the object a dimension measures and the line
        // follows it from horizontal to vertical, which is the behaviour g. 50
        // describes and the reason this is not resolved once at creation.
        kind = qAbs(b.x() - a.x()) >= qAbs(b.y() - a.y()) ? DimKind::Horizontal
                                                          : DimKind::Vertical;
    }
    *p = a;
    switch (kind) {
    case DimKind::Horizontal:
        *q = QPointF(b.x(), a.y());
        break;
    case DimKind::Vertical:
        *q = QPointF(a.x(), b.y());
        break;
    case DimKind::Slanted:
    case DimKind::Angular:
    case DimKind::Auto:
        *q = b;
        break;
    }
}

qreal value(const Document &d, const Node &n)
{
    QPointF p, q;
    span(d, n, &p, &q);
    if (n.dim.kind == DimKind::Angular) {
        // A bearing: the angle the span makes with the page's +X axis, measured
        // the way a protractor on the page reads it (anticlockwise from east),
        // in degrees. No drawing scale applies — an angle is the one measurement
        // a scale drawing does not change.
        const qreal deg = qRadiansToDegrees(std::atan2(-(q.y() - p.y()), q.x() - p.x()));
        return deg < 0 ? deg + 360 : deg;
    }
    const QPointF v = q - p;
    const qreal px = std::hypot(v.x(), v.y());
    const Geom::Unit u = n.dim.useDocUnit ? d.units : n.dim.unit;
    return Geom::toUnit(px, u) * d.drawingScale.factor();
}

QString label(const Document &d, const Node &n)
{
    const qreal v = value(d, n);
    const int precision = qBound(0, n.dim.precision, 4);
    QString out = n.dim.prefix;
    out += QString::number(v, 'f', precision);
    if (n.dim.showUnits) {
        out += n.dim.kind == DimKind::Angular
                ? QStringLiteral("°")
                : Geom::unitSuffix(n.dim.useDocUnit ? d.units : n.dim.unit);
    }
    out += n.dim.suffix;
    return out;
}

// ------------------------------------------------------------------ connectors ---

QVector<QPointF> route(const Document &d, const Node &n)
{
    const Connector &c = n.conn;
    const QPointF a = anchorPoint(d, c.from, hintFor(d, c.to));
    const QPointF b = anchorPoint(d, c.to, hintFor(d, c.from));
    if (c.kind == ConnKind::Straight)
        return {a, b};

    const int portA = c.from.node ? resolvePort(d, c.from, hintFor(d, c.to)) : -1;
    const int portB = c.to.node ? resolvePort(d, c.to, hintFor(d, c.from)) : -1;
    // A free end has no face to leave by, so it takes the one that points back
    // at the other end — which is what makes a connector dropped on blank page
    // still turn the right way.
    const QPointF nA = c.from.node ? portNormal(portA) : unitVector(b - a);
    const QPointF nB = c.to.node ? portNormal(portB) : unitVector(a - b);

    const qreal reach = std::hypot(b.x() - a.x(), b.y() - a.y());
    const qreal stub = qMin(kStub, qMax(2.0, reach / 3));
    const QPointF p = a + nA * stub;
    const QPointF q = b + nB * stub;

    // The corridor the middle leg runs down. Its default is halfway, and
    // `routeAround` is a one-dimensional search for a better value: the only
    // freedom an orthogonal three-leg route has *is* this number, so the
    // candidates are the midpoint plus each obstacle's two cleared faces.
    //
    // What this does not promise (FORMATS §37.5): a route that no single
    // corridor can clear — a target walled in on the side it is approached
    // from — comes back as the midpoint route, crossing the wall. A full
    // planner is the alternative and it is not what a flowchart needs.
    const bool horizontal = qFuzzyIsNull(nA.y()) && qFuzzyIsNull(nB.y());
    const bool vertical = !qFuzzyIsNull(nA.y()) && !qFuzzyIsNull(nB.y());
    const qreal midpoint = horizontal ? (p.x() + q.x()) / 2 : (p.y() + q.y()) / 2;

    QVector<QPointF> best = orthogonal(p, nA, q, nB, midpoint);
    const auto finish = [&](const QVector<QPointF> &middle) {
        QVector<QPointF> all{a};
        all += middle;
        all.push_back(b);
        return tidy(all);
    };
    if (!c.routeAround || !(horizontal || vertical))
        return finish(best);

    const Page *page = pageOf(d, n.id);
    if (!page)
        return finish(best);
    const QVector<QRectF> boxes = obstacles(d, *page, c.from.node, c.to.node);
    int fewest = hitsAlong(finish(best), boxes);
    if (fewest == 0)
        return finish(best); // the plain route is clear, which is the usual case

    // Candidates, cheapest shape first: the corridor moved to each obstacle's
    // cleared faces, then the five-leg bypass over and under each obstacle.
    // A whole pixel outside the already-cleared box, because `segmentHitsRect`
    // counts a graze as a hit — which is the right answer to "does this pass
    // through", and means a candidate placed exactly on a face would score as
    // badly as the route it was meant to replace.
    QVector<QVector<QPointF>> candidates;
    for (const QRectF &box : boxes) {
        const qreal low = (horizontal ? box.left() : box.top()) - 1;
        const qreal high = (horizontal ? box.right() : box.bottom()) + 1;
        candidates.push_back(orthogonal(p, nA, q, nB, low));
        candidates.push_back(orthogonal(p, nA, q, nB, high));
    }
    for (const QRectF &box : boxes) {
        const qreal before = (horizontal ? box.top() : box.left()) - 1;
        const qreal after = (horizontal ? box.bottom() : box.right()) + 1;
        candidates.push_back(bypass(p, q, box, before, horizontal));
        candidates.push_back(bypass(p, q, box, after, horizontal));
    }
    for (const QVector<QPointF> &candidate : candidates) {
        const QVector<QPointF> whole = finish(candidate);
        const int hits = hitsAlong(whole, boxes);
        // Strictly fewer, so the simplest route that ties keeps its place and
        // the search is stable: the same drawing routes the same way twice.
        if (hits < fewest) {
            fewest = hits;
            best = candidate;
            if (fewest == 0)
                break;
        }
    }
    return finish(best);
}

// -------------------------------------------------------------------- outlines ---

QPainterPath textOutline(const QString &text, qreal sizePt)
{
    if (text.isEmpty())
        return QPainterPath();
    const qreal em = qMax(1.0, sizePt) * 96.0 / 72.0; // points to document pixels
    const int os = TextLayout::oversample();
    QFont font(TextLayout::defaultFamily());
    font.setPixelSize(qMax(1, qRound(em * os)));
    font.setHintingPreference(QFont::PreferNoHinting);
    QPainterPath big;
    big.addText(QPointF(0, 0), font, text);
    return QTransform::fromScale(1.0 / os, 1.0 / os).map(big);
}

namespace {

/** The label, placed: centred on @a at, rotated to @a radians but never upside
 *  down, and the box it ended up covering so that a Centre label can break the
 *  line it sits on. */
QPainterPath placedLabel(const QString &text, qreal sizePt, QPointF at, qreal radians,
                         QRectF *covered)
{
    QPainterPath glyphs = textOutline(text, sizePt);
    if (glyphs.isEmpty())
        return glyphs;
    // Keep type the right way up. A dimension line running right-to-left is
    // still read left-to-right, so the label turns through 180° with it.
    if (radians > M_PI_2 || radians < -M_PI_2)
        radians += M_PI;
    const QRectF box = glyphs.boundingRect();
    QTransform place;
    place.translate(at.x(), at.y());
    place.rotateRadians(radians);
    place.translate(-box.center().x(), -box.center().y());
    const QPainterPath out = place.map(glyphs);
    if (covered)
        *covered = out.boundingRect();
    return out;
}

QPainterPath dimensionOutline(const Document &d, const Node &n)
{
    const Dimension &dim = n.dim;
    QPointF p, q;
    span(d, n, &p, &q);
    const qreal width = ribbonWidth(n.stroke);
    const QString text = dim.label.isEmpty() ? label(d, n) : dim.label;

    QPainterPath spine;
    QPainterPath solid;
    solid.setFillRule(Qt::WindingFill);

    if (dim.kind == DimKind::Angular) {
        // An angle is drawn as an arc between two legs rather than as a span
        // with extension lines: there is no distance on the page that an
        // angular dimension is parallel to.
        const qreal r = qMax(12.0, qAbs(dim.lineOffset));
        const qreal from = 0.0;
        const qreal to = std::atan2(-(q.y() - p.y()), q.x() - p.x());
        spine.addPath(segment(p, p + QPointF(r * 1.15, 0)));
        spine.addPath(segment(p, p + QPointF(std::cos(to), -std::sin(to)) * r * 1.15));
        QPainterPath arc;
        arc.arcMoveTo(QRectF(p.x() - r, p.y() - r, 2 * r, 2 * r), qRadiansToDegrees(from));
        arc.arcTo(QRectF(p.x() - r, p.y() - r, 2 * r, 2 * r), qRadiansToDegrees(from),
                  qRadiansToDegrees(to < 0 ? to + 2 * M_PI : to));
        spine.addPath(arc);
        const qreal half = (to < 0 ? to + 2 * M_PI : to) / 2;
        const QPointF at = p + QPointF(std::cos(half), -std::sin(half)) * (r + 10);
        solid.addPath(placedLabel(text, dim.labelSize, at, 0, nullptr));
        return ribbon(spine, n.stroke).united(solid);
    }

    const QPointF along = unitVector(q - p);
    const qreal sign = dim.lineOffset < 0 ? -1.0 : 1.0;
    const QPointF out = perpendicular(along) * sign;
    const qreal reach = qAbs(dim.lineOffset);
    // The gap between the object and its extension line cannot be bigger than
    // the offset the dimension line sits at, or the extension line would run
    // backwards away from the line it is there to meet.
    const qreal gap = qMin(qMax(0.0, dim.extOffset), reach);

    const QPointF d1 = p + out * reach;
    const QPointF d2 = q + out * reach;
    spine.addPath(segment(p + out * gap, p + out * (reach + qMax(0.0, dim.extOvershoot))));
    spine.addPath(segment(q + out * gap, q + out * (reach + qMax(0.0, dim.extOvershoot))));

    // The arrowheads point outwards along the dimension line — which is the
    // convention when the span is wide enough to hold them. They are placed
    // before the line is broken for a Centre label so that breaking it cannot
    // move them.
    solid.addPath(headAt(dim.arrow, width, d1, std::atan2(-along.y(), -along.x())));
    solid.addPath(headAt(dim.arrow, width, d2, std::atan2(along.y(), along.x())));

    const qreal angle = std::atan2(d2.y() - d1.y(), d2.x() - d1.x());
    const QPointF mid = (d1 + d2) / 2;
    const qreal lift = qMax(6.0, dim.labelSize * 96.0 / 72.0 * 0.75);
    QRectF covered;
    QPointF labelAt = mid;
    if (dim.labelPos == DimLabelPos::Above)
        labelAt = mid + out * lift;
    else if (dim.labelPos == DimLabelPos::Below)
        labelAt = mid - out * lift;
    solid.addPath(placedLabel(text, dim.labelSize, labelAt, angle, &covered));

    if (dim.labelPos == DimLabelPos::Centre && !covered.isNull()) {
        // Break the line for the label rather than drawing one through the
        // other. The break is measured along the line, from the label's own
        // extent, so it is exactly as wide as the text turned out to be.
        const qreal half = std::hypot(covered.width(), covered.height()) / 2 + width * 2;
        const qreal len = std::hypot(d2.x() - d1.x(), d2.y() - d1.y());
        if (len > 2 * half + 2) {
            spine.addPath(segment(d1, mid - along * half));
            spine.addPath(segment(mid + along * half, d2));
        }
    } else {
        spine.addPath(segment(d1, d2));
    }
    return ribbon(spine, n.stroke).united(solid);
}

/** Every crossing of @a pts with the other connectors on @a page that were made
 *  before @a n.
 *
 *  Before, by id, so that exactly one of any two crossing connectors jumps.
 *  Both jumping is two bumps at one crossing, which reads as a mistake; and
 *  "the newer one jumps" is the rule a person drawing a diagram would expect,
 *  since the line you just drew is the one that goes over. */
QVector<Crossing> crossings(const Document &d, const Node &n, const Page &page,
                            const QVector<QPointF> &pts)
{
    QVector<Crossing> out;
    for (const Layer &l : page.layers) {
        if (!l.visible)
            continue;
        for (const Node &other : l.children) {
            if (other.type != NodeType::Connector || other.id >= n.id || !other.visible)
                continue;
            const QVector<QPointF> theirs = route(d, other);
            for (int i = 0; i + 1 < pts.size(); ++i) {
                for (int j = 0; j + 1 < theirs.size(); ++j) {
                    QPointF at;
                    if (intersect(pts.at(i), pts.at(i + 1), theirs.at(j), theirs.at(j + 1), &at))
                        out.push_back(Crossing{i, at});
                }
            }
        }
    }
    return out;
}

QPainterPath connectorOutline(const Document &d, const Node &n)
{
    const Connector &c = n.conn;
    const QVector<QPointF> pts = route(d, n);
    if (pts.size() < 2)
        return QPainterPath();
    const qreal width = ribbonWidth(n.stroke);

    QPainterPath spine;
    if (c.kind == ConnKind::Curved) {
        // One cubic from end to end, leaving and arriving along the two ports'
        // own directions. Drawn over the same route the elbow uses, so what the
        // connector joins and which way it leaves do not depend on the drawing.
        const QPointF a = pts.first(), b = pts.last();
        const QPointF nA = unitVector(pts.at(1) - a);
        const QPointF nB = unitVector(pts.at(pts.size() - 2) - b);
        const qreal pull = qMax(20.0, std::hypot(b.x() - a.x(), b.y() - a.y()) * 0.45);
        spine.moveTo(a);
        spine.cubicTo(a + nA * pull, b + nB * pull, b);
    } else {
        const Page *page = pageOf(d, n.id);
        const QVector<Crossing> cuts =
                page ? crossings(d, n, *page, pts) : QVector<Crossing>();
        for (const QVector<QPointF> &sub : withJumps(pts, cuts, c.jump)) {
            if (sub.size() < 2)
                continue;
            spine.addPath(c.kind == ConnKind::RightAngle
                                  ? rounded(sub, qBound(0.0, c.cornerRadius, 20.0))
                                  : polyline(sub));
        }
    }

    QPainterPath solid;
    solid.setFillRule(Qt::WindingFill);
    const QPointF startDir = unitVector(pts.first() - pts.at(1));
    const QPointF endDir = unitVector(pts.last() - pts.at(pts.size() - 2));
    solid.addPath(headAt(c.startCap, width, pts.first(),
                         std::atan2(startDir.y(), startDir.x())));
    solid.addPath(headAt(c.endCap, width, pts.last(), std::atan2(endDir.y(), endDir.x())));

    if (!c.label.isEmpty()) {
        // At the middle of the route by *length*, not the middle corner: an
        // elbow's corner can sit right against one of the two objects.
        const QPainterPath spineForLength = polyline(pts);
        const QPointF at = spineForLength.pointAtPercent(0.5);
        const qreal lift = qMax(6.0, c.labelSize * 96.0 / 72.0 * 0.75);
        solid.addPath(placedLabel(c.label, c.labelSize, at + QPointF(0, -lift), 0, nullptr));
    }
    return ribbon(spine, n.stroke).united(solid);
}

} // namespace

QPainterPath outline(const Document &d, const Node &n)
{
    if (n.type == NodeType::Dimension)
        return dimensionOutline(d, n);
    if (n.type == NodeType::Connector)
        return connectorOutline(d, n);
    return QPainterPath();
}

// ------------------------------------------------------------------- refresh ---

namespace {

/** Put @a pin's fallback point back on the port it currently resolves to.
 *
 *  Without this the point the file carries (FORMATS §37.4) is wherever the pin
 *  happened to be *created* — the origin, for one made by `connectorNode` from
 *  two object pins — so deleting a flowchart box would snap its connectors into
 *  the corner of the page rather than leaving them where they were. Keeping it
 *  live makes "the target has gone" degrade to "the target's last known place",
 *  which is the only degradation that leaves a drawing readable. */
bool rememberWhere(const Document &d, Pin *pin, QPointF towards)
{
    if (pin->node == 0)
        return false; // a free end *is* its point; there is nothing to remember
    const Node *target = find(d, pin->node);
    if (!target || Doc::isDerived(target->type))
        return false; // gone, or not a legal target — leave the fallback alone
    const QPointF at = anchorPoint(d, *pin, towards);
    if (pin->at == at)
        return false;
    pin->at = at;
    return true;
}

bool refreshOne(const Document &d, Node *n)
{
    bool changed = false;
    if (n->type == NodeType::Dimension) {
        changed = rememberWhere(d, &n->dim.a, hintFor(d, n->dim.b)) || changed;
        changed = rememberWhere(d, &n->dim.b, hintFor(d, n->dim.a)) || changed;
    } else {
        changed = rememberWhere(d, &n->conn.from, hintFor(d, n->conn.to)) || changed;
        changed = rememberWhere(d, &n->conn.to, hintFor(d, n->conn.from)) || changed;
    }
    if (n->type == NodeType::Dimension) {
        const QString text = label(d, *n);
        if (n->dim.label != text) {
            n->dim.label = text;
            changed = true;
        }
    }
    // A derived node's own transform is always the identity and its commands
    // are in the space of whatever holds it. Page space is where the anchors
    // resolve, so the outline is mapped back out of the parent's transform —
    // which is what lets a connector be grouped with the boxes it joins and
    // still land on them.
    const QTransform parent = parentTransform(d, n->id);
    const QPainterPath page = outline(d, *n);
    bool ok = false;
    const QTransform intoLocal = parent.inverted(&ok);
    const QVector<PathCmd> cmds =
            Curve::fromPainterPath(ok ? intoLocal.map(page) : page);
    if (n->cmds != cmds) {
        n->cmds = cmds;
        changed = true;
    }
    if (!n->t.isIdentity()) {
        n->t = QTransform();
        changed = true;
    }
    // Derived geometry carries its own width, so the pen must not draw it a
    // second time; the fill is what paints it (Measure.h). Set here rather than
    // trusted, because every command in the application can reach a stroke.
    if (n->fill.kind != Paint::Solid || n->fill.colour != n->stroke.paint.colour) {
        n->fill = Paint::solid(n->stroke.paint.colour);
        changed = true;
    }
    return changed;
}

bool refreshIn(const Document &d, QVector<Node> *nodes)
{
    bool changed = false;
    for (Node &n : *nodes) {
        if (Doc::isDerived(n.type))
            changed = refreshOne(d, &n) || changed;
        if (!n.children.isEmpty())
            changed = refreshIn(d, &n.children) || changed;
    }
    return changed;
}

} // namespace

bool refresh(Document *d)
{
    if (!d)
        return false;
    // The walk reads the document while it writes nodes inside it, which is
    // safe only because a derived node's own geometry is never an input: the
    // anchors resolve through `worldBounds` of *other* objects, and a derived
    // node is explicitly not a legal anchor target (`anchorPoint`). Without
    // that rule this would need a second copy and a fixed-point iteration.
    const Document &read = *d;
    bool changed = false;
    const auto sweep = [&](QVector<Page> &pages) {
        for (Page &p : pages) {
            for (Layer &l : p.layers)
                changed = refreshIn(read, &l.children) || changed;
        }
    };
    sweep(d->pages);
    sweep(d->masters);
    return changed;
}

// ----------------------------------------------------------------- new objects ---

Node dimensionNode(const Document &d, const Dimension &dim, const Stroke &style)
{
    Node n;
    n.type = NodeType::Dimension;
    n.name = QStringLiteral("Dimension");
    n.dim = dim;
    // A new node's pins remember where they resolve straight away, so that one
    // created and then immediately saved carries a usable fallback point rather
    // than waiting for its first edit (see `rememberWhere`).
    rememberWhere(d, &n.dim.a, hintFor(d, n.dim.b));
    rememberWhere(d, &n.dim.b, hintFor(d, n.dim.a));
    n.stroke = style;
    n.stroke.startArrow = Arrow::None; // the heads are in the geometry
    n.stroke.endArrow = Arrow::None;
    n.fill = Paint::solid(style.paint.colour);
    n.evenOdd = false;
    n.dim.label = label(d, n);
    n.cmds = Curve::fromPainterPath(outline(d, n));
    return n;
}

Node connectorNode(const Document &d, const Connector &conn, const Stroke &style)
{
    Node n;
    n.type = NodeType::Connector;
    n.name = QStringLiteral("Connector");
    n.conn = conn;
    rememberWhere(d, &n.conn.from, hintFor(d, n.conn.to));
    rememberWhere(d, &n.conn.to, hintFor(d, n.conn.from));
    n.stroke = style;
    n.stroke.startArrow = Arrow::None;
    n.stroke.endArrow = Arrow::None;
    n.fill = Paint::solid(style.paint.colour);
    n.evenOdd = false;
    n.cmds = Curve::fromPainterPath(outline(d, n));
    return n;
}

} // namespace Measure
