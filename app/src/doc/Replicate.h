#pragma once

#include "Doc.h"

// §7.23's Replicate tool — docs/FORMATS.md §41.
//
// Three things live here and the rest of the feature is in Doc.h: the lattice
// the copies sit on, the paint list the renderer and both vector exporters
// walk, and the two readings of a dragged boundary box that g. 72's Replicate
// and Spacing modes are.
//
// `replicateCopies` and `replicateBox` are declared in Doc.h rather than here,
// because `Node::localBounds` needs them and the scene graph must not have to
// know how a lattice is laid out — exactly the arrangement `blendSteps` has.
namespace Doc {

/** The original and its copies, back to front: the original first, then the
 *  copies in column-major reading order.
 *
 *  Empty for anything that is not a replication. One definition of that order,
 *  because the canvas, the SVG writer and the EPS writer must not be able to
 *  disagree about it — and because a caller that walked `children` alone would
 *  draw the original and none of the copies. */
QVector<Node> replicatePaintList(const Node &group);

/** The cell: the original's own box inside the group, which is what the pitch
 *  is measured from. A null rectangle when @a group is not a replication. */
QRectF replicateCell(const Node &group);

/** The pitch — the step from one copy to the next, before @a angle turns it.
 *  `cell + spacing` in each direction (FORMATS §41.1). */
QSizeF replicatePitch(const Node &group);

/** @a boundary, a box dragged out from the original's top-left corner in the
 *  group's own local space, read as g. 72's Replicate mode: how many columns
 *  and rows of the current pitch fit inside it.
 *
 *  Both come back inside §7.23's 1–200, and never 0: dragging the handle back
 *  onto the original leaves the original, which is the one object a replication
 *  cannot be without. */
void replicateCountsFor(const Node &group, const QRectF &boundary, int *columns, int *rows);

/** The same box read as g. 72's Spacing mode: the gaps that make the current
 *  column and row counts fill it.
 *
 *  Never negative — the guide's own "adjusts the vertical and horizontal
 *  distance between the shapes" has no reading in which the copies overlap,
 *  and §7.23 #4 says ≥0 out loud. */
void replicateSpacingFor(const Node &group, const QRectF &boundary, qreal *hSpacing,
                         qreal *vSpacing);

} // namespace Doc
