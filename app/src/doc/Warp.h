#pragma once

#include <QPainterPath>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QTransform>
#include <QVector>

// §H's last box — perspective, envelope/mesh warp and Instant 3D-style
// on-canvas manipulation. docs/FORMATS.md §29.
//
// The guide names none of the three, so unlike §§A–J there is no parity to
// measure against and every decision here is ours. The one that shapes
// everything else: **a warp is a point-mapping laid over an object's own
// outline, and it is never baked.** The geometry in the file is the geometry
// you drew; the warp is a field beside it, applied on the way to the screen —
// the same decision as §H's effect stack, §H's blend steps and §H's stencil
// openings, for the same reason. Switching a warp off restores exactly the
// artwork that was underneath it, and reshaping a warped object with the Node
// tool reshapes what goes *into* the warp.
//
// There is one mapping, not three. Perspective is a quad; Instant 3D is a quad
// the rotation angles compute; a mesh is a bicubic patch. So Rotate is not a
// second mechanism bolted on beside Perspective — it is Perspective with its
// four corners derived, which is what keeps "switch to free perspective" a
// one-field edit rather than a conversion.
namespace Doc {

struct Warp
{
    enum Kind {
        /** No warp. The outline is exactly what the geometry says. */
        None,
        /** Four corners, dragged freely: the projective map that takes the
         *  box to them. Straight lines stay straight. */
        Perspective,
        /** A 4×4 net of control points over a bicubic Bézier patch, so an edge
         *  can *bend* — the envelope half of the box. */
        Mesh,
        /** Instant 3D: two rotations and an eye distance, projected to four
         *  corners. A drag on the canvas turns the object in space. */
        Rotate,
    };
    Kind kind = None;

    /** The box the control points are measured against: the object's own
     *  bounds **with no warp on it**, taken when the warp was put there.
     *
     *  Stored rather than recomputed, for two reasons that are each a defect
     *  avoided. Recomputing it would mean asking for the object's bounds,
     *  which are the *warped* bounds, which are computed from the warp — a
     *  recursion. And a box that tracked the live geometry would silently
     *  redefine the warp every time the Node tool moved a point: the artwork
     *  would stay still while the warp slid off it. */
    QRectF box;

    /** Perspective: four corners in the parent's space, from the box's
     *  top-left clockwise. Mesh: sixteen control points row-major from the
     *  top-left, rows running left to right. Empty for Rotate, which derives
     *  its four, and for None. */
    QVector<QPointF> pts;

    /** Rotate: degrees about the box's own centre — x tips the top away from
     *  you, y swings the left edge away, z spins in the plane. */
    qreal rx = 0, ry = 0, rz = 0;

    /** Rotate: how far the eye is from the object, in box widths. Small is a
     *  wide-angle lens and a violent convergence; large approaches an
     *  isometric projection. Never 0 — the eye cannot be in the object. */
    qreal distance = 3.0;

    /** Which envelope preset a mesh came from, or empty for a hand-dragged
     *  one. A label, like Node::style and Stencil::name: nothing looks it up,
     *  and the points are the truth. */
    QString preset;

    bool operator==(const Warp &o) const;
    bool operator!=(const Warp &o) const { return !(*this == o); }
};

QString warpKindName(Warp::Kind k);
bool warpKindFromName(const QString &name, Warp::Kind *out);

/** Whether this warp changes anything. False for None, for a box with no area
 *  — a zero-width object has no inside to map — and for a Perspective or Mesh
 *  whose point list is the wrong length, which is what an edited file can
 *  carry. A warp that cannot be evaluated maps nothing rather than guessing. */
bool warpActive(const Warp &w);

/** The four corners the warp works out to, clockwise from the box's top-left.
 *
 *  One definition, because the canvas handles, the renderer, the exporters and
 *  the tests must not be able to disagree about where the corners of a warped
 *  object are. Empty when the warp is not a quad kind or is inactive. */
QVector<QPointF> warpQuad(const Warp &w);

/** The identity net: the box's own 4×4 lattice. A bicubic Bernstein patch
 *  reproduces an affine map exactly when its control net is evenly spaced, so
 *  this really is the identity and not an approximation of it — which is what
 *  lets Envelope start as "the object, with handles on it". */
QVector<QPointF> meshLattice(const QRectF &box);

/** The envelope presets, in the order the menu offers them. Ours: the guide
 *  has no list to follow. */
QStringList meshPresets();

/** @a name's net over @a box, or the lattice for a name nobody knows. */
QVector<QPointF> meshPreset(const QString &name, const QRectF &box);

/** One point through the warp. Outside the box is extrapolated rather than
 *  clamped: a stroke straddles the outline and an arrowhead reaches past the
 *  end, and clamping would pile them up on the boundary. */
QPointF warpPoint(const Warp &w, QPointF p);

/** @a src through the warp.
 *
 *  **A warped outline is a polyline**, and that is the honest shape rather
 *  than a shortcut — the same answer, for the same reason, as a morphed blend
 *  step (FORMATS §27.3). A projective map takes a cubic Bézier to a *rational*
 *  cubic and a patch takes it somewhere with no closed form at all, so there
 *  is no curve to map the control points to; mapping them anyway is what makes
 *  a cheap perspective warp bulge away from its own corners. The cost is in
 *  FORMATS §29.5. */
QPainterPath warpPath(const QPainterPath &src, const Warp &w);

} // namespace Doc
