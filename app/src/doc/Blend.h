#pragma once

#include "Doc.h"

// Interpolating one node towards another — docs/FORMATS.md §27.
//
// Two features want this and they are not the same feature. §I's keyframe
// tween walks an object towards *itself* at the next keyframe, with per
// attribute easing out of the Easing panel. §H's blend (g. 134) walks one
// object towards a *different* one, with the two profile drop-downs of
// UI-SPEC §7.21. What they share is the arithmetic, and mixNode() is it: one
// implementation with two callers rather than two that drift apart.
//
// What they do not share is spelled out in Mix below, because each difference
// is a decision and not an accident.
namespace Doc {

/** The weights one in-between node is built from — one per attribute group,
 *  each already eased by whichever profile governs it.
 *
 *  Separate weights rather than one `u` is the whole point: g. 134's two
 *  profiles divide the attributes between them ("use for rate or transform and
 *  blend, respectively"), so a blend can ease its *position* and keep its
 *  colour ramp linear. A keyframe segment goes further and eases each of
 *  §I's seven attributes on its own envelope. */
struct Mix
{
    qreal position = 0;     // the translate component
    qreal scale = 0;        // scale, and the stroke width with it
    qreal rotation = 0;
    qreal skew = 0;
    qreal colour = 0;       // fill and stroke colour, and the gradient axis
    qreal transparency = 0; // opacity, and every per-stop alpha
    qreal morph = 0;        // geometry: w, h, rx, the line ends, the points

    /** How the two colours are walked between (§7.21 #4). Ignored by §I, which
     *  has always walked RGB and has no control that says otherwise. */
    Blend::Space space = Blend::Rgb;

    /** Whether the line properties come along (§7.21 #5). Off, the result
     *  keeps @a a's stroke exactly. */
    bool stroke = true;

    /** What to do with a group's children.
     *
     *  `ByIndex` pairs them off in list order, which is what a blend between
     *  two unrelated groups needs — their ids have nothing to say to each
     *  other. `Leave` means the caller recurses itself because it has
     *  something to say per child that this cannot know: §I re-reads each
     *  child's own Tween flag and its own easing envelopes on the way down,
     *  and a child with Tween off has to stay put while its siblings move. */
    enum class Children { ByIndex, Leave };
    Children children = Children::Leave;

    /** Resample and interpolate the two *outlines* when they have no shared
     *  control structure — a rectangle towards an ellipse, an ellipse towards
     *  a petal (g. 134).
     *
     *  A keyframe says no, and that is deliberate rather than a limitation:
     *  two differently-shaped objects at two keyframes are two objects, and
     *  quietly morphing one into the other would be an invention. A blend says
     *  yes, because morphing is what the guide says a blend between different
     *  shapes *is*. */
    bool morphOutlines = false;

    /** Every weight the same, which is what a blend with both profiles on
     *  Linear and a keyframe with no easing both come to. */
    static Mix uniform(qreal u);
};

/** @a a interpolated towards @a b by @a m.
 *
 *  Returns @a a unchanged when there is nothing sensible to do — the two nodes
 *  are different types and `morphOutlines` is off, or every weight is 0. The
 *  result always keeps @a a's id, name and effect stack: an in-between is an
 *  appearance of the first object, not a third object with opinions. */
Node mixNode(const Node &a, const Node &b, const Mix &m);

/** Two outlines resampled against each other, ready to interpolate.
 *
 *  Preparing this is the expensive half — pairing the subpaths, resampling
 *  both by arc length and finding the rotation of one that lines up with the
 *  other — and it does not depend on the weight, so a 200-step blend prepares
 *  once and evaluates 200 times. */
struct Outlines
{
    QVector<QPolygonF> from;
    QVector<QPolygonF> to; // same count, same point counts, same winding
    bool ok = false;
};

/** A blend group's two objects with its generated steps in place, back to
 *  front: the first object, the steps in order, then the second.
 *
 *  Empty for anything that is not a blend. One definition of that order,
 *  because the canvas, the SVG writer and the EPS writer must not be able to
 *  disagree about it — and because a caller that walked `children` alone would
 *  draw the two ends of a blend and nothing in between. */
QVector<Node> blendPaintList(const Node &group);

Outlines matchOutlines(const QPainterPath &a, const QPainterPath &b);

/** The in-between outline at @a u, as path commands.
 *
 *  A polyline, and that is the honest answer rather than a shortcut: two
 *  unrelated outlines have no shared control structure, so there is nothing to
 *  interpolate *as* curves. Sampling both by arc length and walking between
 *  the samples is what there is. See FORMATS §27.3 for the cost. */
QVector<PathCmd> outlineAt(const Outlines &o, qreal u);

} // namespace Doc
