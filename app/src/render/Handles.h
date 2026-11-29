#pragma once

#include "Viewport.h"
#include "doc/Doc.h"

#include <QPainter>
#include <QPolygonF>
#include <QVector>

// The selection frame and its handles: docs/FORMATS.md §7.
//
// Handles are drawn and hit in **screen** space, which is why a handle is 7px
// at every zoom and a hairline is one pixel. The frame itself is a quad, not a
// rectangle, so it follows rotation and shear.
namespace Handles {

enum class Kind { None, NW, N, NE, E, SE, S, SW, W, Rotate, Pivot };

struct Frame
{
    bool valid = false;
    bool single = false;
    QTransform world; // frame-local → document
    QRectF box;       // the frame's own box in frame-local space
    QVector<int> ids;

    QPointF localFor(Kind k) const;
};

/** One object → its own box through its transform. Several → the axis-aligned
 *  union box, with each member additionally outlined when painted. */
Frame frameFor(const Doc::Document &d, const QVector<int> &ids);

/** Handle centre in screen pixels. */
QPointF screenPos(const Frame &f, const Viewport &v, Kind k);

/** The handle under @a screenPt, or Kind::None. */
Kind hitHandle(const Frame &f, const Viewport &v, QPointF screenPt);

/** The opposite handle — a scale drag pivots about it. */
Kind opposite(Kind k);

/** A Qt cursor shape appropriate to the handle, rotated with the frame. */
Qt::CursorShape cursorFor(const Frame &f, const Viewport &v, Kind k);

void paint(QPainter *p, const Doc::Document &d, const Frame &f, const Viewport &v);

constexpr int kHandle = 7;      // §7: 7px squares whatever the zoom
constexpr int kGrip = 9;        // the rotation grip
constexpr int kGripOffset = 22; // how far beyond the top edge it sits

} // namespace Handles
