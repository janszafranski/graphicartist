#pragma once

#include "doc/Doc.h"

#include <QPainterPath>
#include <QVector>

// Line ends: the twelve arrowheads of UI-SPEC §10.3, and where on a shape they
// go. See docs/FORMATS.md §13.
namespace Arrows {

/** One arrowhead's outline, in the object's own local units.
 *
 *  The tip sits at the origin and the shape runs back along −X, so placing one
 *  is a rotate and a translate and nothing else. Every head is a *filled* path
 *  — Hollow is a triangle with a triangle taken out of it rather than a stroked
 *  outline, so there is one paint path for all thirteen cases.
 *
 *  @a width is the stroke width the head belongs to: an arrowhead scales with
 *  its line, which is what `markerUnits="strokeWidth"` means in SVG too. */
QPainterPath path(Doc::Arrow a, qreal width);

/** Where a head goes: a point and the outward direction at it. */
struct Tip
{
    QPointF at;
    qreal radians = 0; // the outward tangent, i.e. the way the head points
    bool start = false;
};

/** The open ends of @a n, in local space — nothing for a rectangle, an ellipse
 *  or a closed path, one pair per open subpath otherwise. */
QVector<Tip> tips(const Doc::Node &n);

/** Every head @a n carries, placed, as one filled path in local space — empty
 *  when it carries none.
 *
 *  The renderer draws arrowheads this way and so does every exporter. SVG's
 *  `marker-start`/`marker-end` are a shorter way to say it, but they are only
 *  drawn on an element that has a stroke, and a brush stroke has none — its ink
 *  is a fill (FORMATS §30.6). One geometric answer is what keeps a brushed
 *  arrow on the screen, in the SVG, in the EPS and in the PDF. */
QPainterPath outline(const Doc::Node &n);

} // namespace Arrows
