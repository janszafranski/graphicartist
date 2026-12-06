#pragma once

#include "doc/Doc.h"

#include <QImage>
#include <QPoint>
#include <QRectF>

// §7.13's Flood tool — docs/FORMATS.md §13.15.
//
// The guide is unusually direct about the mechanism (g. 39): "areas are flooded
// by pixels and the shapes you create then become editable like any other
// object". So this is four stages and only the first is new:
//
//   1. **look** at the page the way the eye does — the same scene walk the
//      screen and the PNG export use, at one sample per Feature Size document
//      pixels, on the page's own paper. A flood is bounded by *visual*
//      boundaries, so it has to be done on the render and not on the geometry:
//      two curves that merely cross have no intersection point in the model,
//      and that is exactly the case the tool exists for.
//   2. **fill** outwards from the click while the pixels stay within Tolerance
//      of the one under it, 4-connected.
//   3. **grow or shrink** the result by Inflate/Deflate, on a distance
//      transform of the sample grid.
//   4. **trace** its boundary into editable curves — `Trace::traceRegion`,
//      which is AutoTrace's own steps 2 to 4 (FORMATS §17) and the reason a
//      flood arrives with nodes a human would have drawn.
//
// Feature Size is a **sampling rate**, not a smoothing dial, which is what
// makes the guide's "a smaller value ensures an accurately shaped flood" true
// in both of its senses at once: the grid decides how finely the boundary is
// measured *and* the smallest gap that can still stop the flood getting out.
namespace Flood {

/** UI-SPEC §7.13's settings, in the spec's own order. Fill, Opacity and the
 *  line style are not here: they are the current Fill swatch and the Line
 *  panel, which the caller already holds (g. 40). */
struct Options
{
    qreal tolerance = 20;        // #1, 0–100
    qreal featureSize = 4;       // #2, 1–40 document pixels per sample
    qreal inflate = 0;           // #3, −20…+20 document pixels
    bool allLayers = true;       // #4
    bool applyLineStyle = false; // #7
    bool selectOnCreate = true;  // #8
};

/** The page as the flood sees it: a sample grid over a document rectangle.
 *
 *  `step` is not always `Options::featureSize` — a 1px feature size over an A0
 *  page would be a 92-megapixel render, so the grid is capped and the step
 *  grows instead. One place decides that, and `step` is what everything
 *  downstream measures in. */
struct Canvas
{
    QImage pixels;
    QRectF rect;
    qreal step = 1;

    bool isNull() const { return pixels.isNull(); }
    /** Grid coordinates to document coordinates, and a document point to the
     *  sample it lands in.
     *
     *  `toDoc` maps the **lattice** — the corners between samples, which is
     *  where a traced boundary's points are (FORMATS §17) — so sample 0's left
     *  edge is the rectangle's left edge and the two are exact inverses only at
     *  a corner. */
    QPointF toDoc(QPointF sample) const;
    QPoint toSample(QPointF doc) const;
};

/** Stage 1. @a d's active page, its master underneath, on white paper — and
 *  only the active layer when `Options::allLayers` is false. */
Canvas look(const Doc::Document &d, const Options &opt);

/** Stages 2 and 3: the region around @a docPoint, as an 8-bit mask over @a c's
 *  grid where 255 is flooded. Null when the point is off the page, and empty
 *  when Deflate has eaten the whole of it. */
QImage region(const Canvas &c, QPointF docPoint, const Options &opt);

/** Stage 4. A closed path node in **document** coordinates — identity
 *  transform, so a flood's nodes read where they are and the Node tool edits
 *  them where they look. `evenOdd`, because a flooded ring has a hole in it.
 *
 *  @a stroke is the Line panel's current style and is used only when
 *  `Options::applyLineStyle` is set (#7); otherwise the shape has no outline,
 *  which is what makes a flood sit under the ink that bounded it rather than
 *  adding a second edge beside it. */
Doc::Node shape(const Canvas &c, const QImage &mask, const Doc::Paint &fill,
                const Doc::Stroke &stroke, const Options &opt);

/** All four stages — what one click does. An empty `cmds` means the click found
 *  nothing to flood, which the caller reports rather than putting an invisible
 *  object on the page. */
Doc::Node at(const Doc::Document &d, QPointF docPoint, const Doc::Paint &fill,
             const Doc::Stroke &stroke, const Options &opt);

// §7.13 #9's Clean Curves is deliberately not here. It is the Node tool's own
// Clean Curves — `CanvasView::nodeClean`, over `Curve::simplify` — pointed at
// the flood the click just selected: one command on two rows rather than a
// second simplifier with its own idea of which node matters.

} // namespace Flood
