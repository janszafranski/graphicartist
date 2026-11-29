#pragma once

#include "Viewport.h"
#include "doc/Doc.h"

#include <QPointF>
#include <QVector>

// Snapping, and the dynamic guides that show what it caught.
//
// Candidates are collected as x and y lines in document space — grid lines,
// ruler guides, page edges and margins, and other objects' box edges and
// centres. The nearest candidate within the radius wins, independently per
// axis, so a drag can snap horizontally to a guide and vertically to the grid.
namespace Snapping
{

struct Result
{
    QPointF point;         // the snapped point
    bool snappedX = false;
    bool snappedY = false;
    qreal lineX = 0;       // the candidate that caught it, for the dynamic guide
    qreal lineY = 0;
};

/** Snap one document point. @a exclude is left out of the object candidates,
 *  so an object never snaps to itself. */
Result snapPoint(const Doc::Document &d, const Viewport &v, QPointF docPt,
                 const QVector<int> &exclude = {});

/** Snap a moving box by its edges and centre, returning the delta to apply. */
QPointF snapBox(const Doc::Document &d, const Viewport &v, const QRectF &movingBox,
                const QVector<int> &exclude, Result *info = nullptr);

} // namespace Snapping
