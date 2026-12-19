#include "Replicate.h"

#include "geom/Geom.h"

#include <QtMath>

namespace Doc {

namespace {

/** The lattice offset of cell (@a c, @a r): the pitch stepped out that many
 *  times and then turned by the angle.
 *
 *  Turned *after* stepping, so `angle` rotates the lattice as a whole and the
 *  copies on it stay upright — the difference between g. 71's flag of upright
 *  stars and a pinwheel. */
QPointF offsetAt(int c, int r, const QSizeF &pitch, qreal angle)
{
    const QPointF step(c * pitch.width(), r * pitch.height());
    if (qFuzzyIsNull(angle))
        return step;
    return Geom::rotate(angle).map(step);
}

} // namespace

bool Replicate::operator==(const Replicate &o) const
{
    return on == o.on && columns == o.columns && rows == o.rows
            && qFuzzyCompare(hSpacing + 1, o.hSpacing + 1)
            && qFuzzyCompare(vSpacing + 1, o.vSpacing + 1)
            && qFuzzyCompare(angle + 1, o.angle + 1) && group == o.group;
}

QRectF replicateCell(const Node &group)
{
    if (!group.isReplicate())
        return QRectF();
    const Node &one = group.children.at(0);
    return one.t.mapRect(one.localBounds());
}

QSizeF replicatePitch(const Node &group)
{
    const QRectF cell = replicateCell(group);
    if (cell.isNull())
        return QSizeF();
    return QSizeF(cell.width() + qMax(0.0, group.replicate.hSpacing),
                  cell.height() + qMax(0.0, group.replicate.vSpacing));
}

QVector<Node> replicateCopies(const Node &group)
{
    QVector<Node> out;
    if (!group.isReplicate())
        return out;
    const Replicate &rep = group.replicate;
    const int columns = qBound(1, rep.columns, 200);
    const int rows = qBound(1, rep.rows, 200);
    if (columns == 1 && rows == 1)
        return out;

    const QSizeF pitch = replicatePitch(group);
    // A cell with no size and no spacing has no pitch, so every copy would land
    // exactly on the original: 200×200 invisible duplicates that cost a paint
    // and show nothing. Zero-sized artwork is the only way to reach it — a
    // guide line of no length, an empty group — and the honest answer there is
    // the original alone.
    if (pitch.width() <= 0 && pitch.height() <= 0)
        return out;

    const Node &one = group.children.at(0);
    out.reserve(columns * rows - 1);
    for (int r = 0; r < rows; ++r) {
        for (int c = 0; c < columns; ++c) {
            if (c == 0 && r == 0)
                continue; // the original's own cell; it is a real child
            const QPointF at = offsetAt(c, r, pitch, rep.angle);
            Node copy = one;
            copy.id = 0;       // generated: not in the document, not selectable
            copy.locked = true; // and nothing can take hold of one
            copy.name = QStringLiteral("Copy %1,%2").arg(c + 1).arg(r + 1);
            copy.t = Geom::mul(Geom::translate(at.x(), at.y()), one.t);
            out.push_back(copy);
        }
    }
    return out;
}

QRectF replicateBox(const Node &group)
{
    const QRectF cell = replicateCell(group);
    if (cell.isNull())
        return cell;
    const Replicate &rep = group.replicate;
    const int columns = qBound(1, rep.columns, 200);
    const int rows = qBound(1, rep.rows, 200);
    const QSizeF pitch = replicatePitch(group);

    // Every offset is a non-negative combination of the two pitch vectors with
    // weights in [0, columns-1] × [0, rows-1], so it lies in the parallelogram
    // the four corner cells span. Translating a box is affine in the offset, so
    // the union over those four corners contains the union over every cell —
    // exactly, not approximately. Four boxes instead of up to 40 000 nodes.
    QRectF box;
    for (const int c : {0, columns - 1}) {
        for (const int r : {0, rows - 1}) {
            const QPointF at = offsetAt(c, r, pitch, rep.angle);
            const QRectF b = cell.translated(at);
            box = box.isNull() ? b : box.united(b);
        }
    }
    return box;
}

QVector<Node> replicatePaintList(const Node &group)
{
    QVector<Node> out;
    if (!group.isReplicate())
        return out;
    out.push_back(group.children.at(0));
    out += replicateCopies(group);
    return out;
}

namespace {

/** @a boundary measured in the lattice's own frame: its extent along the two
 *  pitch directions, taken from the original's top-left corner.
 *
 *  A drag happens in the group's local space and the lattice may be turned, so
 *  the two have to be brought into one frame before any counting. Turning the
 *  *drag* back by −angle is the cheap half of that and keeps the arithmetic
 *  below in one dimension each. */
QSizeF alongLattice(const Node &group, const QRectF &boundary)
{
    const QRectF cell = replicateCell(group);
    const QPointF from = cell.topLeft();
    const QPointF to = boundary.bottomRight() - from;
    const QPointF in = qFuzzyIsNull(group.replicate.angle)
            ? to
            : Geom::rotate(-group.replicate.angle).map(to);
    return QSizeF(qMax(0.0, in.x()), qMax(0.0, in.y()));
}

} // namespace

void replicateCountsFor(const Node &group, const QRectF &boundary, int *columns, int *rows)
{
    const QSizeF want = alongLattice(group, boundary);
    const QSizeF pitch = replicatePitch(group);
    const QRectF cell = replicateCell(group);
    // The k-th copy's far edge is at (k-1)·pitch + cell, so the boundary holds
    // as many as that edge fits inside. floor, not round: the guide's handle
    // drag is "making the boundary area smaller to reduce the amount of
    // replicated objects", so a copy appears when there is room for the whole
    // of it and not before, and a boundary dragged back onto the original
    // leaves exactly the original.
    const auto fit = [](qreal extent, qreal cellSize, qreal pitch) {
        if (pitch <= 0)
            return 1;
        // Within a hair of a cell's far edge counts as reaching it, so that a
        // boundary of exactly n pitches answers n and not n-1. Without the
        // tolerance that case is decided by whether (extent - cell) / pitch
        // lands a hair above or below an integer, which for a lattice laid out
        // by repeated addition is not something a caller can predict or a
        // reader can check. A hundredth of the pitch is far below anything a
        // hand can aim at, so it settles the exact-multiple case without
        // moving where a copy appears.
        //
        // It does *not* make a pointer drag exact: the boundary arrives as an
        // integer screen pixel mapped back through the zoom, so aiming at a
        // cell edge can still land either side of it. That is a property of the
        // drag, not of this arithmetic.
        const qreal tol = pitch / 100;
        return qBound(1, qFloor((extent - cellSize + tol) / pitch) + 1, 200);
    };
    if (columns)
        *columns = fit(want.width(), cell.width(), pitch.width());
    if (rows)
        *rows = fit(want.height(), cell.height(), pitch.height());
}

void replicateSpacingFor(const Node &group, const QRectF &boundary, qreal *hSpacing,
                         qreal *vSpacing)
{
    const QSizeF want = alongLattice(group, boundary);
    const QRectF cell = replicateCell(group);
    const Replicate &rep = group.replicate;
    // The boundary holds `count` cells and the `count - 1` gaps between them,
    // which inverts the pitch exactly: this is the same equation as
    // replicateCountsFor solved for the other unknown, so dragging the handle
    // in Spacing mode and dragging it in Replicate mode cannot disagree about
    // where the last copy's far edge is.
    const auto gap = [](qreal extent, qreal cellSize, int count) {
        if (count < 2)
            return 0.0;
        return qMax(0.0, (extent - cellSize * count) / (count - 1));
    };
    if (hSpacing)
        *hSpacing = gap(want.width(), cell.width(), qBound(1, rep.columns, 200));
    if (vSpacing)
        *vSpacing = gap(want.height(), cell.height(), qBound(1, rep.rows, 200));
}

} // namespace Doc
