#include "Blend.h"

#include "geom/Geom.h"

#include <QtMath>

#include <cmath>

namespace Doc {
namespace {

qreal lerp(qreal a, qreal b, qreal u)
{
    return a + (b - a) * u;
}

QPointF lerp(QPointF a, QPointF b, qreal u)
{
    return QPointF(lerp(a.x(), b.x(), u), lerp(a.y(), b.y(), u));
}

/** The short way round. 350° → 10° is +20°, not −340° (FORMATS §21.3). */
qreal lerpAngle(qreal a, qreal b, qreal u)
{
    const qreal delta = std::fmod(b - a + 540.0, 360.0) - 180.0;
    return a + delta * u;
}

/** §7.21 #4's three colour blend types.
 *
 *  RGB walks the cube, which is what every other interpolation here does and
 *  what §I has always done. The two HSL modes walk the hue *circle*, and the
 *  only difference between them is which way: short takes the smaller of the
 *  two arcs, long takes the bigger one. Blue to yellow is 180° apart either
 *  way, so the tie is broken towards increasing hue — stated here because a
 *  tie that resolved by floating-point accident would make the control look
 *  broken on exactly the pair of colours someone would test it with. */
QColor mixColour(const QColor &a, const QColor &b, qreal u, Blend::Space space)
{
    const auto bytes = [u](int x, int y) { return qRound(lerp(x, y, u)); };
    const int alpha = bytes(a.alpha(), b.alpha());
    if (space == Blend::Rgb) {
        return QColor(bytes(a.red(), b.red()), bytes(a.green(), b.green()),
                      bytes(a.blue(), b.blue()), alpha);
    }

    const QColor ha = a.toHsl();
    const QColor hb = b.toHsl();
    // A grey has no hue (Qt reports −1). Walking towards a hue it does not have
    // would send it through a colour neither end contains, so it borrows the
    // other end's hue and only its saturation moves.
    qreal h0 = ha.hslHueF();
    qreal h1 = hb.hslHueF();
    if (h0 < 0 && h1 < 0)
        h0 = h1 = 0;
    else if (h0 < 0)
        h0 = h1;
    else if (h1 < 0)
        h1 = h0;

    qreal delta = h1 - h0;
    // Reduce to (−0.5, 0.5] — the short arc — then take the complement for
    // the long one.
    while (delta > 0.5)
        delta -= 1.0;
    while (delta <= -0.5)
        delta += 1.0;
    if (space == Blend::HslLong && !qFuzzyIsNull(delta))
        delta += delta > 0 ? -1.0 : 1.0;
    else if (space == Blend::HslLong)
        delta = 1.0; // the two hues are equal: the long way round is all of it

    qreal hue = std::fmod(h0 + delta * u + 1.0, 1.0);
    QColor out = QColor::fromHslF(qBound(0.0, hue, 1.0),
                                  qBound(0.0, lerp(ha.hslSaturationF(), hb.hslSaturationF(), u),
                                         1.0),
                                  qBound(0.0, lerp(ha.lightnessF(), hb.lightnessF(), u), 1.0));
    out.setAlpha(alpha);
    return out;
}

/** Two paths can interpolate point-for-point only when they are built from the
 *  same commands in the same order. */
bool sameStructure(const QVector<PathCmd> &a, const QVector<PathCmd> &b)
{
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i) {
        if (a.at(i).k != b.at(i).k)
            return false;
    }
    return true;
}

Paint mixPaint(const Paint &a, const Paint &b, const Mix &m)
{
    Paint out = a;
    if (a.kind != b.kind)
        return out; // a gradient cannot become a solid halfway
    out.colour = mixColour(a.colour, b.colour, m.colour, m.space);
    out.alpha = lerp(a.alpha, b.alpha, m.transparency);
    out.from = lerp(a.from, b.from, m.colour);
    out.to = lerp(a.to, b.to, m.colour);
    if (a.stops.size() == b.stops.size()) {
        for (int i = 0; i < out.stops.size(); ++i) {
            out.stops[i].at = lerp(a.stops.at(i).at, b.stops.at(i).at, m.colour);
            out.stops[i].colour = mixColour(a.stops.at(i).colour, b.stops.at(i).colour, m.colour,
                                            m.space);
            out.stops[i].alpha = lerp(a.stops.at(i).alpha, b.stops.at(i).alpha, m.transparency);
        }
    }
    return out;
}

// ------------------------------------------------------------- outlines ---

/** How many points each subpath is resampled to. One number for both outlines
 *  is the whole trick — it is what turns "two unrelated shapes" into two lists
 *  that can be walked between index by index. */
constexpr int kSamples = 128;

qreal signedArea(const QPolygonF &p)
{
    qreal sum = 0;
    for (int i = 0; i < p.size(); ++i) {
        const QPointF &a = p.at(i);
        const QPointF &b = p.at((i + 1) % p.size());
        sum += a.x() * b.y() - b.x() * a.y();
    }
    return sum / 2;
}

/** @a poly resampled to exactly kSamples points, evenly spaced along its own
 *  perimeter and treated as closed. A polygon with no length at all — a single
 *  point, which is what an unpaired subpath becomes — answers that point
 *  repeated, so it morphs by collapsing rather than by jumping. */
QPolygonF resample(const QPolygonF &poly)
{
    QPolygonF out;
    if (poly.isEmpty())
        return out;

    QVector<qreal> cumulative{0};
    for (int i = 0; i < poly.size(); ++i) {
        const QPointF &a = poly.at(i);
        const QPointF &b = poly.at((i + 1) % poly.size());
        cumulative.push_back(cumulative.last() + QLineF(a, b).length());
    }
    const qreal total = cumulative.last();
    if (total <= 1e-9) {
        for (int i = 0; i < kSamples; ++i)
            out.push_back(poly.first());
        return out;
    }

    int at = 0;
    for (int i = 0; i < kSamples; ++i) {
        const qreal want = total * i / kSamples;
        while (at + 1 < cumulative.size() - 1 && cumulative.at(at + 1) <= want)
            ++at;
        const qreal span = cumulative.at(at + 1) - cumulative.at(at);
        const qreal t = span <= 1e-9 ? 0.0 : (want - cumulative.at(at)) / span;
        out.push_back(lerp(poly.at(at), poly.at((at + 1) % poly.size()), t));
    }
    return out;
}

/** Rotate @a b so that its points line up with @a a's.
 *
 *  Without this the two shapes are matched from wherever each outline happens
 *  to start, and a rectangle whose first point is a corner morphing into an
 *  ellipse whose first point is on the right can twist through a figure-of
 *  eight on the way. Every offset is tried, scored on a stride through the
 *  points rather than all of them — the scores differ by far more than the
 *  sampling error, and the full version costs kSamples² per pair. */
QPolygonF align(const QPolygonF &a, QPolygonF b)
{
    if (a.size() != b.size() || a.isEmpty())
        return b;
    constexpr int kStride = 8;
    int best = 0;
    qreal bestScore = -1;
    for (int offset = 0; offset < b.size(); ++offset) {
        qreal score = 0;
        for (int i = 0; i < a.size(); i += kStride) {
            const QPointF d = a.at(i) - b.at((i + offset) % b.size());
            score += d.x() * d.x() + d.y() * d.y();
        }
        if (bestScore < 0 || score < bestScore) {
            bestScore = score;
            best = offset;
        }
    }
    if (best == 0)
        return b;
    QPolygonF out;
    for (int i = 0; i < b.size(); ++i)
        out.push_back(b.at((i + best) % b.size()));
    return out;
}

/** The exact bounds of a command list that holds only M, L and Z — which is
 *  all outlineAt() emits, so the points *are* the geometry. */
QRectF pointBounds(const QVector<PathCmd> &cmds)
{
    bool any = false;
    qreal x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    for (const PathCmd &c : cmds) {
        if (c.k == 'Z')
            continue;
        if (!any) {
            x0 = x1 = c.p.x();
            y0 = y1 = c.p.y();
            any = true;
            continue;
        }
        x0 = qMin(x0, c.p.x());
        y0 = qMin(y0, c.p.y());
        x1 = qMax(x1, c.p.x());
        y1 = qMax(y1, c.p.y());
    }
    return any ? QRectF(QPointF(x0, y0), QPointF(x1, y1)) : QRectF();
}

/** The uniform scale a transform applies, for carrying a stroke width across a
 *  morph: the outline comes out with both objects' transforms baked in, so a
 *  width that stayed in the source object's local units would visibly thin out
 *  wherever that object was scaled up. */
qreal uniformScale(const QTransform &t)
{
    const Geom::Decomposed d = Geom::decompose(t);
    return std::sqrt(qAbs(d.scaleX * d.scaleY));
}

QVector<QPolygonF> subpathsByArea(const QPainterPath &p)
{
    QVector<QPolygonF> subs;
    for (const QPolygonF &poly : p.toSubpathPolygons()) {
        if (poly.size() >= 2)
            subs.push_back(poly);
    }
    // Biggest first, so the outline pairs with the outline and the counter of
    // an "o" pairs with the counter rather than with somebody's outside edge.
    std::sort(subs.begin(), subs.end(), [](const QPolygonF &x, const QPolygonF &y) {
        return qAbs(signedArea(x)) > qAbs(signedArea(y));
    });
    return subs;
}

} // namespace

Mix Mix::uniform(qreal u)
{
    Mix m;
    m.position = m.scale = m.rotation = m.skew = u;
    m.colour = m.transparency = m.morph = u;
    return m;
}

Outlines matchOutlines(const QPainterPath &a, const QPainterPath &b)
{
    Outlines out;
    const QVector<QPolygonF> sa = subpathsByArea(a);
    const QVector<QPolygonF> sb = subpathsByArea(b);
    if (sa.isEmpty() || sb.isEmpty())
        return out;

    // An outline with fewer subpaths than the other grows the difference as
    // degenerate ones at the centre of what it does have, so a letter's counter
    // appears out of nothing rather than the whole morph refusing.
    const QPointF centreA = a.boundingRect().center();
    const QPointF centreB = b.boundingRect().center();
    const int pairs = qMax(sa.size(), sb.size());
    for (int i = 0; i < pairs; ++i) {
        QPolygonF pa = i < sa.size() ? sa.at(i) : QPolygonF{centreA};
        QPolygonF pb = i < sb.size() ? sb.at(i) : QPolygonF{centreB};
        QPolygonF ra = resample(pa);
        QPolygonF rb = resample(pb);
        // Opposite windings interpolate into a knot. Reversing one costs
        // nothing and is invisible in the result.
        if (signedArea(ra) * signedArea(rb) < 0)
            std::reverse(rb.begin(), rb.end());
        out.from.push_back(ra);
        out.to.push_back(align(ra, rb));
    }
    out.ok = !out.from.isEmpty();
    return out;
}

QVector<PathCmd> outlineAt(const Outlines &o, qreal u)
{
    QVector<PathCmd> cmds;
    if (!o.ok)
        return cmds;
    for (int s = 0; s < o.from.size(); ++s) {
        const QPolygonF &a = o.from.at(s);
        const QPolygonF &b = o.to.at(s);
        for (int i = 0; i < a.size(); ++i) {
            PathCmd c;
            c.k = i == 0 ? 'M' : 'L';
            c.p = lerp(a.at(i), b.at(i), u);
            cmds.push_back(c);
        }
        PathCmd close;
        close.k = 'Z';
        cmds.push_back(close);
    }
    return cmds;
}

Node mixNode(const Node &a, const Node &b, const Mix &m)
{
    Node out = a;
    const bool morphable = a.type == b.type;
    if (!morphable && !m.morphOutlines)
        return out;

    // Transform, through the decomposition — never the raw matrix.
    const Geom::Decomposed da = Geom::decompose(a.t);
    const Geom::Decomposed db = Geom::decompose(b.t);
    Geom::Decomposed mixed;
    mixed.translate = lerp(da.translate, db.translate, m.position);
    mixed.scaleX = lerp(da.scaleX, db.scaleX, m.scale);
    mixed.scaleY = lerp(da.scaleY, db.scaleY, m.scale);
    mixed.rotation = lerpAngle(da.rotation, db.rotation, m.rotation);
    mixed.skewX = lerp(da.skewX, db.skewX, m.skew);
    out.t = Geom::recompose(mixed);

    out.opacity = lerp(a.opacity, b.opacity, m.transparency);
    out.fill = mixPaint(a.fill, b.fill, m);
    if (m.stroke) {
        out.stroke.paint = mixPaint(a.stroke.paint, b.stroke.paint, m);
        out.stroke.width = lerp(a.stroke.width, b.stroke.width, m.scale);
    }

    // Two shapes with no shared control structure. The outlines are resampled
    // against each other and the result is a path, which is the only type that
    // can hold the in-between of a rectangle and an ellipse. Both go in **with
    // their own transforms applied** and the result carries none but a
    // translation, because a morph between a scaled shape and an unscaled one
    // has no single matrix to sit under.
    const auto asMorphedOutline = [&]() -> bool {
        const QPainterPath pa = a.t.map(a.path());
        const QPainterPath pb = b.t.map(b.path());
        const Outlines o = matchOutlines(pa, pb);
        if (!o.ok)
            return false;
        out.type = NodeType::Path;
        out.cmds = outlineAt(o, m.morph);
        out.evenOdd = a.evenOdd;
        out.children.clear();
        out.blend = Blend();
        out.w = out.h = out.rx = 0;
        out.p1 = out.p2 = QPointF();
        out.text = TextBody();
        out.pic = Picture();
        // A clip is in the source object's local space, and that space is
        // gone. Keeping it would clip the morph by a shape that no longer
        // lines up with anything.
        out.clip.clear();
        // Both transforms are baked into the geometry, so the width has to be
        // too. With Blend line off the step keeps the first object's stroke,
        // which means its *apparent* width and so its own scale.
        out.stroke.width *= m.stroke ? lerp(uniformScale(a.t), uniformScale(b.t), m.scale)
                                     : uniformScale(a.t);
        // The morph carries the two shapes' own positions; the *position*
        // weight decides where the result sits between them, which is a
        // different question and a different profile.
        const QPointF want = lerp(pa.boundingRect().center(), pb.boundingRect().center(),
                                  m.position);
        const QPointF have = pointBounds(out.cmds).center();
        out.t = Geom::translate(want.x() - have.x(), want.y() - have.y());
        return true;
    };

    if (!morphable) {
        if (!asMorphedOutline())
            return a;
        return out;
    }

    // Geometry — the Morph weight. A rect growing is as much a morph as a
    // path's points moving.
    out.w = lerp(a.w, b.w, m.morph);
    out.h = lerp(a.h, b.h, m.morph);
    out.rx = lerp(a.rx, b.rx, m.morph);
    out.p1 = lerp(a.p1, b.p1, m.morph);
    out.p2 = lerp(a.p2, b.p2, m.morph);
    if (sameStructure(a.cmds, b.cmds)) {
        for (int i = 0; i < out.cmds.size(); ++i) {
            out.cmds[i].c1 = lerp(a.cmds.at(i).c1, b.cmds.at(i).c1, m.morph);
            out.cmds[i].c2 = lerp(a.cmds.at(i).c2, b.cmds.at(i).c2, m.morph);
            out.cmds[i].p = lerp(a.cmds.at(i).p, b.cmds.at(i).p, m.morph);
        }
    } else if (m.morphOutlines && a.type == NodeType::Path) {
        // Same type, different point counts — two freehand curves, say. The
        // outline morph handles that as readily as two different types, and
        // without it a blend between two paths would silently keep the first
        // one's shape.
        asMorphedOutline();
    }

    if (a.type == NodeType::Group && m.children == Mix::Children::ByIndex) {
        for (int i = 0; i < out.children.size() && i < b.children.size(); ++i)
            out.children[i] = mixNode(out.children.at(i), b.children.at(i), m);
    }
    return out;
}

// ----------------------------------------------------------- the steps ---

QVector<Node> blendSteps(const Node &group)
{
    QVector<Node> out;
    if (!group.isBlend())
        return out;
    const int steps = qBound(1, group.blend.steps, 200);
    const Node &a = group.children.at(0);
    const Node &b = group.children.at(1);

    // g. 135's Fit Blend to Curve. Measured once: percentAtLength on a long
    // freehand curve is not free, and the curve does not change between steps.
    QPainterPath fit;
    if (!group.blend.path.isEmpty()) {
        Node carrier;
        carrier.type = NodeType::Path;
        carrier.cmds = group.blend.path;
        fit = carrier.path();
        if (fit.length() <= 1e-6)
            fit = QPainterPath();
    }

    for (int i = 1; i <= steps; ++i) {
        const qreal u = qreal(i) / (steps + 1);
        Mix m;
        // g. 134's division of labour: the Position Profile is the *rate* —
        // where along the way this step sits — and the Attribute Profile is
        // everything the step looks like once it is there.
        m.position = group.blend.position.at(u);
        const qreal attribute = group.blend.attribute.at(u);
        m.scale = m.rotation = m.skew = m.colour = m.transparency = m.morph = attribute;
        m.space = group.blend.colour;
        m.stroke = group.blend.line;
        m.children = Mix::Children::ByIndex;
        m.morphOutlines = true;

        Node step = mixNode(a, b, m);
        step.id = 0;
        step.name = QStringLiteral("Blend step %1").arg(i);
        step.locked = true; // generated: nothing can take hold of one

        if (!fit.isEmpty()) {
            // The object's *centre* goes on the curve, not its origin: a
            // rectangle's origin is its top-left corner and a blend strung
            // along a curve by its corners hangs below the curve by half its
            // own height.
            const QPointF want = fit.pointAtPercent(
                    qBound(0.0, fit.percentAtLength(fit.length() * m.position), 1.0));
            const QPointF have = step.t.mapRect(step.localBounds()).center();
            step.t = Geom::mul(Geom::translate(want.x() - have.x(), want.y() - have.y()), step.t);
        }
        out.push_back(step);
    }
    return out;
}

QVector<Node> blendPaintList(const Node &group)
{
    QVector<Node> out;
    if (!group.isBlend())
        return out;
    out.push_back(group.children.at(0));
    out += blendSteps(group);
    out.push_back(group.children.at(1));
    return out;
}

} // namespace Doc
