#pragma once

#include "Doc.h"

#include <QPainterPath>
#include <QRectF>
#include <QString>
#include <QStringList>

// The Smart Shapes flyout (UI-SPEC §5.3), as geometry.
//
// Each shape is drawn once into the unit box and then carried by the node's
// transform, which is the scene graph's rule for everything else too: resizing
// a star edits its transform, not its points.
namespace Shapes {

/** The shape ids this factory knows, in the flyout's own order. */
QStringList known();

bool exists(const QString &shapeId);

/** Whether the shape is an outline rather than an area — a spiral or an arc
 *  gets no fill by default, because a filled spiral is not a spiral. */
bool isOutlineOnly(const QString &shapeId);

/** A node for @a shapeId occupying @a box in document space.
 *  `square`, `rounded-square` and `ellipse` become native rect/ellipse nodes;
 *  everything else becomes a path. An unknown id returns a Rect. */
Doc::Node make(const QString &shapeId, const QRectF &box);

/** QPainterPath -> the `.jai` command list. The SVG subset, so the same
 *  conversion serves the file format and the SVG writer. */
QVector<Doc::PathCmd> fromPainterPath(const QPainterPath &p);

} // namespace Shapes
