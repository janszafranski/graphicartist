#include "Snapping.h"

#include <QtMath>

using namespace Doc;

namespace Snapping {

namespace {

struct Candidates
{
    QVector<qreal> xs;
    QVector<qreal> ys;
};

Candidates collect(const Document &d, const QVector<int> &exclude, const QRectF &near)
{
    Candidates c;
    const Page *page = d.page();
    if (!page)
        return c;
    const Snap &s = d.snap;

    if (s.toPage) {
        c.xs << 0 << page->width << page->width / 2;
        c.ys << 0 << page->height << page->height / 2;
        c.xs << page->margins.left << page->width - page->margins.right;
        c.ys << page->margins.top << page->height - page->margins.bottom;
    }

    if (s.toGuides && d.guidesVisible) {
        for (const Guide &g : page->guides)
            (g.vertical ? c.xs : c.ys) << g.at;
    }

    if (s.toGrid && d.grid.spacing > 0) {
        // Only the grid lines around the point of interest, not the whole page.
        const qreal step = d.grid.spacing / qMax(1, d.grid.divisions);
        for (qreal x = std::floor(near.left() / step) * step; x <= near.right() + step; x += step)
            c.xs << x;
        for (qreal y = std::floor(near.top() / step) * step; y <= near.bottom() + step; y += step)
            c.ys << y;
    }

    if (s.toObjects) {
        for (const Layer &l : page->layers) {
            if (!l.visible)
                continue;
            for (const Node &n : l.children) {
                if (!n.visible || exclude.contains(n.id))
                    continue;
                const QRectF b = n.t.mapRect(n.localBounds());
                if (b.isNull())
                    continue;
                c.xs << b.left() << b.center().x() << b.right();
                c.ys << b.top() << b.center().y() << b.bottom();
            }
        }
    }
    return c;
}

/** The candidate nearest to any of @a values, within @a tol. */
bool best(const QVector<qreal> &candidates, const QVector<qreal> &values, qreal tol, qreal *delta,
          qreal *line)
{
    qreal bestDist = tol;
    bool found = false;
    for (qreal v : values) {
        for (qreal c : candidates) {
            const qreal dist = qAbs(c - v);
            if (dist < bestDist) {
                bestDist = dist;
                *delta = c - v;
                *line = c;
                found = true;
            }
        }
    }
    return found;
}

} // namespace

Result snapPoint(const Document &d, const Viewport &v, QPointF docPt, const QVector<int> &exclude)
{
    Result r;
    r.point = docPt;
    if (!d.snap.enabled)
        return r;

    const qreal tol = d.snap.radius / qMax(1e-6, v.zoom);
    const QRectF near(docPt.x() - tol * 4, docPt.y() - tol * 4, tol * 8, tol * 8);
    const Candidates c = collect(d, exclude, near);

    qreal dx = 0, dy = 0;
    r.snappedX = best(c.xs, {docPt.x()}, tol, &dx, &r.lineX);
    r.snappedY = best(c.ys, {docPt.y()}, tol, &dy, &r.lineY);
    r.point = docPt + QPointF(dx, dy);
    return r;
}

QPointF snapBox(const Document &d, const Viewport &v, const QRectF &movingBox,
                const QVector<int> &exclude, Result *info)
{
    Result r;
    r.point = movingBox.topLeft();
    if (!d.snap.enabled || movingBox.isNull()) {
        if (info)
            *info = r;
        return QPointF();
    }

    const qreal tol = d.snap.radius / qMax(1e-6, v.zoom);
    const QRectF near = movingBox.adjusted(-tol * 4, -tol * 4, tol * 4, tol * 4);
    const Candidates c = collect(d, exclude, near);

    qreal dx = 0, dy = 0;
    r.snappedX = best(c.xs, {movingBox.left(), movingBox.center().x(), movingBox.right()}, tol, &dx,
                      &r.lineX);
    r.snappedY = best(c.ys, {movingBox.top(), movingBox.center().y(), movingBox.bottom()}, tol, &dy,
                      &r.lineY);
    r.point = movingBox.topLeft() + QPointF(dx, dy);
    if (info)
        *info = r;
    return QPointF(dx, dy);
}

} // namespace Snapping
