#pragma once

#include "geom/Geom.h"

#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QTransform>

// The document↔screen mapping: docs/FORMATS.md §8.
//
// Two numbers only — a zoom, and the document point shown at the canvas
// top-left. Everything else derives from them, which is what keeps the three
// coordinate spaces from leaking into each other.
struct Viewport
{
    qreal zoom = 1.0;
    QPointF origin; // the document point at the canvas top-left

    /** Document → screen. */
    QTransform matrix() const
    {
        return Geom::mul(Geom::scale(zoom, zoom), Geom::translate(-origin.x(), -origin.y()));
    }

    QPointF docToScreen(QPointF d) const { return (d - origin) * zoom; }
    QRectF docToScreen(const QRectF &d) const
    {
        return QRectF(docToScreen(d.topLeft()), docToScreen(d.bottomRight())).normalized();
    }
    QPointF screenToDoc(QPointF s) const { return origin + s / zoom; }
    QRectF screenToDoc(const QRectF &s) const
    {
        return QRectF(screenToDoc(s.topLeft()), screenToDoc(s.bottomRight())).normalized();
    }

    /** Change the zoom while holding @a screenPt over the same document point.
     *  That invariant is what makes wheel zoom feel right (FORMATS §8). */
    void zoomAt(qreal newZoom, QPointF screenPt);

    /** Fit @a docRect into @a viewSize with @a padding screen pixels around it. */
    void fitRect(const QRectF &docRect, QSizeF viewSize, qreal padding = 24);

    /** Keep the zoom, centre @a docRect in the view. */
    void centreOn(const QRectF &docRect, QSizeF viewSize);

    static constexpr qreal kMinZoom = 0.02;
    static constexpr qreal kMaxZoom = 50.0;
};
