#include "Viewport.h"

void Viewport::zoomAt(qreal newZoom, QPointF screenPt)
{
    const qreal z = qBound(kMinZoom, newZoom, kMaxZoom);
    const QPointF anchor = screenToDoc(screenPt);
    zoom = z;
    // Solve screenToDoc(screenPt) == anchor for the new origin.
    origin = anchor - screenPt / z;
}

void Viewport::fitRect(const QRectF &docRect, QSizeF viewSize, qreal padding)
{
    if (docRect.isEmpty() || viewSize.isEmpty())
        return;
    const qreal w = qMax(1.0, viewSize.width() - 2 * padding);
    const qreal h = qMax(1.0, viewSize.height() - 2 * padding);
    zoom = qBound(kMinZoom, qMin(w / docRect.width(), h / docRect.height()), kMaxZoom);
    centreOn(docRect, viewSize);
}

void Viewport::centreOn(const QRectF &docRect, QSizeF viewSize)
{
    origin = docRect.center()
            - QPointF(viewSize.width() / (2 * zoom), viewSize.height() / (2 * zoom));
}
