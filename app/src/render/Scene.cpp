#include "Scene.h"

#include <QPainterPathStroker>
#include <QtMath>

using namespace Doc;

namespace Scene {

namespace {

QPen penFor(const Node &n)
{
    if (n.stroke.paint.kind == Paint::None || n.stroke.width <= 0)
        return QPen(Qt::NoPen);
    QPen pen(n.stroke.paint.effective());
    pen.setWidthF(n.stroke.width);
    pen.setCapStyle(n.stroke.cap);
    pen.setJoinStyle(n.stroke.join);
    if (!n.stroke.dash.isEmpty())
        pen.setDashPattern(n.stroke.dash); // already in multiples of the width
    return pen;
}

QBrush brushFor(const Node &n)
{
    if (n.fill.kind == Paint::None)
        return QBrush(Qt::NoBrush);
    return QBrush(n.fill.effective());
}

void paintOne(QPainter *p, const Node &n, const QTransform &base, qreal opacity)
{
    if (!n.visible || n.opacity <= 0)
        return;
    const QTransform world = Geom::mul(base, n.t);
    const qreal alpha = opacity * qBound(0.0, n.opacity, 1.0);

    if (n.type == NodeType::Group) {
        for (const Node &c : n.children)
            paintOne(p, c, world, alpha);
        return;
    }

    p->save();
    p->setOpacity(alpha);
    p->setWorldTransform(world, false);
    p->setPen(penFor(n));
    p->setBrush(brushFor(n));
    if (n.type == NodeType::Line)
        p->drawLine(n.p1, n.p2);
    else
        p->drawPath(n.path());
    p->restore();
}

/** The node's own uniform scale, for turning a screen tolerance into a local
 *  one. The geometric mean handles non-uniform scales without favouring an
 *  axis. */
qreal nodeScale(const QTransform &world)
{
    const Geom::Decomposed d = Geom::decompose(world);
    const qreal s = std::sqrt(qAbs(d.scaleX * d.scaleY));
    return s > 1e-9 ? s : 1e-9;
}

bool hitsGeometry(const Node &n, QPointF local, qreal tol)
{
    const bool filled = n.fill.kind != Paint::None;
    const qreal edge = tol + n.stroke.width / 2;

    switch (n.type) {
    case NodeType::Rect: {
        const QRectF box(0, 0, n.w, n.h);
        if (filled)
            return box.adjusted(-edge, -edge, edge, edge).contains(local);
        // Unfilled: the outline only.
        const QVector<QPointF> c = {box.topLeft(), box.topRight(), box.bottomRight(),
                                    box.bottomLeft()};
        for (int i = 0; i < 4; ++i) {
            if (Geom::distanceToSegment(local, c.at(i), c.at((i + 1) % 4)) <= edge)
                return true;
        }
        return false;
    }
    case NodeType::Ellipse: {
        const qreal rx = n.w / 2, ry = n.h / 2;
        if (rx <= 0 || ry <= 0)
            return false;
        const qreal nx = (local.x() - rx) / rx;
        const qreal ny = (local.y() - ry) / ry;
        const qreal r = std::hypot(nx, ny);
        const qreal minR = qMin(rx, ry);
        if (filled)
            return r <= 1 + edge / minR;
        return qAbs(r - 1) * minR <= edge;
    }
    case NodeType::Line:
        return Geom::distanceToSegment(local, n.p1, n.p2) <= edge;
    case NodeType::Path: {
        const QPainterPath path = n.path();
        if (filled && path.contains(local))
            return true;
        QPainterPathStroker stroker;
        stroker.setWidth(qMax(0.01, 2 * edge));
        return stroker.createStroke(path).contains(local);
    }
    case NodeType::Group:
        break;
    }
    return false;
}

int hitNode(const Node &n, const QTransform &parentWorld, QPointF docPt, qreal tolDoc)
{
    if (!n.visible)
        return 0;
    const QTransform world = Geom::mul(parentWorld, n.t);

    if (n.type == NodeType::Group) {
        // A group hits if any descendant does, and selects as a unit.
        // FORMATS §10: this is O(n) in the group's size on every pointer move,
        // and wants a cached bounds check in front of it when that matters.
        for (int i = n.children.size() - 1; i >= 0; --i) {
            if (hitNode(n.children.at(i), world, docPt, tolDoc))
                return n.id;
        }
        return 0;
    }

    bool invertible = false;
    const QTransform inv = world.inverted(&invertible);
    if (!invertible)
        return 0;
    const qreal tolLocal = tolDoc / nodeScale(world);
    return hitsGeometry(n, inv.map(docPt), tolLocal) ? n.id : 0;
}

} // namespace

void paintArtwork(QPainter *p, const Document &d, const QTransform &base)
{
    const Page *page = d.page();
    if (!page)
        return;
    // Whatever the caller already set up stays in force: the base matrix is
    // composed onto it rather than replacing it.
    const QTransform host = Geom::mul(p->worldTransform(), base);
    for (const Layer &l : page->layers) {
        if (!l.visible)
            continue;
        for (const Node &n : l.children)
            paintOne(p, n, host, 1.0);
    }
}

void paintNode(QPainter *p, const Node &n, const QTransform &base)
{
    paintOne(p, n, Geom::mul(p->worldTransform(), base), 1.0);
}

int hitTest(const Document &d, QPointF docPt, qreal screenTolerance, qreal zoom)
{
    const Page *page = d.page();
    if (!page)
        return 0;
    const qreal tolDoc = screenTolerance / qMax(1e-6, zoom);
    for (int li = page->layers.size() - 1; li >= 0; --li) {
        const Layer &l = page->layers.at(li);
        if (!l.visible || l.locked)
            continue;
        for (int i = l.children.size() - 1; i >= 0; --i) {
            if (const int id = hitNode(l.children.at(i), QTransform(), docPt, tolDoc))
                return id;
        }
    }
    return 0;
}

QVector<int> hitTestRect(const Document &d, const QRectF &docRect)
{
    QVector<int> out;
    const Page *page = d.page();
    if (!page)
        return out;
    const QRectF r = docRect.normalized();
    for (const Layer &l : page->layers) {
        if (!l.visible || l.locked)
            continue;
        for (const Node &n : l.children) {
            if (!n.visible)
                continue;
            // Fully enclosed, not merely touched: a marquee that grabbed
            // everything it brushed past would be unusable in a dense drawing.
            const QRectF b = n.t.mapRect(n.localBounds());
            if (!b.isNull() && r.contains(b))
                out.push_back(n.id);
        }
    }
    return out;
}

} // namespace Scene
