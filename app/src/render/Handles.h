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
    /** UI-SPEC §7.2 #8's Smart Sizing is on for this frame, which paint() draws
     *  differently — the guide's "the bounding box changes appearance to
     *  signify it is active". Not set by frameFor(): whether the mode is on is
     *  the canvas's business and not the document's, so the canvas stamps it on
     *  the frame it is about to paint. */
    bool smart = false;
    /** Guide p. 69's primary member: under Smart Sizing, the one object of the
     *  selection whose own handles you drag ("using the selected object's
     *  nodes within your bounding box"), and so the one the proportions are
     *  measured against. When it is set, `box` is *that object's* world box
     *  rather than the union, and paint() outlines the union separately. Set by
     *  the canvas alongside `smart`, for the same reason; 0 otherwise. */
    int primary = 0;

    QPointF localFor(Kind k) const;
};

/** Where on @a box a handle of this kind sits. `Frame::localFor` is this
 *  applied to the frame's own box; Smart Sizing applies it to each object's
 *  own box, which is how "every object keeps its own copy of the pivot corner"
 *  becomes arithmetic rather than a special case. */
QPointF pointOn(const QRectF &box, Kind k);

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
