#include "Arrows.h"

#include <QtMath>

using namespace Doc;

namespace Arrows {

namespace {

QPainterPath polygon(const QVector<QPointF> &pts)
{
    QPainterPath p;
    if (pts.isEmpty())
        return p;
    p.moveTo(pts.first());
    for (int i = 1; i < pts.size(); ++i)
        p.lineTo(pts.at(i));
    p.closeSubpath();
    return p;
}

} // namespace

QPainterPath path(Arrow a, qreal width)
{
    // Every head is sized in multiples of the line width. 1.0 keeps a hairline
    // head visible without making it a blob.
    const qreal w = qMax(width, 1.0);
    QPainterPath p;

    switch (a) {
    case Arrow::None:
        break;
    case Arrow::Arrow:
        p = polygon({{0, 0}, {-3.6 * w, -2.2 * w}, {-2.6 * w, 0}, {-3.6 * w, 2.2 * w}});
        break;
    case Arrow::Triangle:
        p = polygon({{0, 0}, {-3.2 * w, -1.8 * w}, {-3.2 * w, 1.8 * w}});
        break;
    case Arrow::Hollow: {
        // Even-odd, so the inner triangle is a hole rather than a second shape.
        p.setFillRule(Qt::OddEvenFill);
        p.addPath(polygon({{0, 0}, {-3.2 * w, -1.8 * w}, {-3.2 * w, 1.8 * w}}));
        p.addPath(polygon({{-0.9 * w, 0}, {-2.6 * w, -1.0 * w}, {-2.6 * w, 1.0 * w}}));
        break;
    }
    case Arrow::Concave:
        p = polygon({{0, 0}, {-4.0 * w, -2.2 * w}, {-2.0 * w, 0}, {-4.0 * w, 2.2 * w}});
        break;
    case Arrow::Diamond:
        p = polygon({{0, 0}, {-1.9 * w, -1.5 * w}, {-3.8 * w, 0}, {-1.9 * w, 1.5 * w}});
        break;
    case Arrow::Square:
        p.addRect(QRectF(-2.6 * w, -1.3 * w, 2.6 * w, 2.6 * w));
        break;
    case Arrow::Circle:
        p.addEllipse(QPointF(-1.4 * w, 0), 1.4 * w, 1.4 * w);
        break;
    case Arrow::Dot:
        p.addEllipse(QPointF(-0.9 * w, 0), 0.9 * w, 0.9 * w);
        break;
    case Arrow::Bar:
        p.addRect(QRectF(-0.35 * w, -1.8 * w, 0.7 * w, 3.6 * w));
        break;
    case Arrow::Fork:
        // A V-band opening forwards: the line appears to split at the end.
        p = polygon({{-3.4 * w, -2.2 * w},
                     {-2.3 * w, -2.2 * w},
                     {0, 0},
                     {-2.3 * w, 2.2 * w},
                     {-3.4 * w, 2.2 * w},
                     {-1.1 * w, 0}});
        break;
    case Arrow::Tail:
        // Two swept bands behind the tip, like a feathered shaft.
        p.addPath(polygon({{-0.6 * w, -0.3 * w},
                           {-2.6 * w, -2.2 * w},
                           {-3.5 * w, -2.2 * w},
                           {-1.5 * w, -0.3 * w}}));
        p.addPath(polygon({{-0.6 * w, 0.3 * w},
                           {-2.6 * w, 2.2 * w},
                           {-3.5 * w, 2.2 * w},
                           {-1.5 * w, 0.3 * w}}));
        break;
    case Arrow::Inverted:
        // A triangle pointing back down the line.
        p = polygon({{-3.2 * w, 0}, {0, -1.8 * w}, {0, 1.8 * w}});
        break;
    }
    return p;
}

QVector<Tip> tips(const Node &n)
{
    QVector<Tip> out;
    // A collapsed handle gives no direction, so each end offers its neighbours
    // in order of preference and the first usable one wins.
    const auto add = [&out](QPointF at, const QVector<QPointF> &towards, bool start) {
        for (QPointF t : towards) {
            const QPointF d = at - t;
            if (qFuzzyIsNull(d.x()) && qFuzzyIsNull(d.y()))
                continue;
            out.push_back(Tip{at, std::atan2(d.y(), d.x()), start});
            return;
        }
    };

    if (n.type == NodeType::Line) {
        add(n.p1, {n.p2}, true);
        add(n.p2, {n.p1}, false);
        return out;
    }
    if (n.type != NodeType::Path)
        return out; // a rectangle and an ellipse have no ends

    // Walk the subpaths. A subpath that closes has no ends; one that does not
    // contributes its first point (pointing back out of the curve) and its last
    // (pointing on out of it). The neighbour used for the direction is the
    // nearest control point, so a curve's head follows its tangent and not the
    // chord to the next anchor.
    int i = 0;
    while (i < n.cmds.size()) {
        if (n.cmds.at(i).k != 'M') {
            ++i;
            continue;
        }
        const int begin = i;
        int end = i + 1;
        bool closed = false;
        while (end < n.cmds.size() && n.cmds.at(end).k != 'M') {
            if (n.cmds.at(end).k == 'Z') {
                closed = true;
                ++end;
                break;
            }
            ++end;
        }
        i = end;
        if (closed || end - begin < 2)
            continue;

        const PathCmd &first = n.cmds.at(begin);
        const PathCmd &after = n.cmds.at(begin + 1);
        add(first.p, after.k == 'C' ? QVector<QPointF>{after.c1, after.c2, after.p}
                                    : QVector<QPointF>{after.p},
            true);

        const PathCmd &last = n.cmds.at(end - 1);
        const PathCmd &before = n.cmds.at(end - 2);
        add(last.p, last.k == 'C' ? QVector<QPointF>{last.c2, last.c1, before.p}
                                  : QVector<QPointF>{before.p},
            false);
    }
    return out;
}

QPainterPath outline(const Node &n)
{
    QPainterPath out;
    if (n.stroke.startArrow == Arrow::None && n.stroke.endArrow == Arrow::None)
        return out;
    if (n.stroke.paint.kind == Paint::None)
        return out;
    const qreal w = n.stroke.hairline ? 1.0 : n.stroke.width;
    if (w <= 0)
        return out;
    out.setFillRule(Qt::WindingFill);
    for (const Tip &t : tips(n)) {
        const Arrow which = t.start ? n.stroke.startArrow : n.stroke.endArrow;
        if (which == Arrow::None)
            continue;
        const QPainterPath head = path(which, w);
        if (head.isEmpty())
            continue;
        // Rotate the head's +X axis onto the outward tangent, then move it to
        // the end point — in that order, which is what Geom::mul says.
        out.addPath(Geom::mul(Geom::translate(t.at.x(), t.at.y()),
                              Geom::rotate(qRadiansToDegrees(t.radians)))
                            .map(head));
    }
    return out;
}

} // namespace Arrows
