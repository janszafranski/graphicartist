#pragma once

#include <QPainterPath>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QTransform>
#include <QVector>

class QImage;
class QPainter;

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
//
// A warp goes on **anything**, which took two mechanisms beyond the mapping
// and they are the last two declarations in this file. An object whose
// appearance is one outline needs neither: `warpPath` is the whole of it. A
// *group* has no outline of its own, so `WarpChain` carries its warp down to
// every child, conjugated into that child's own space. A *picture*'s
// appearance is its pixels, so `warpImage` puts them through the same mapping
// the frame went through — FORMATS §§29.10, 29.11, and both are there because
// a frame that warped while the photograph inside it stayed rectangular, or a
// group whose outline moved while its children stayed put, would be worse than
// refusing the warp outright, which is what this build used to do.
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

/** A warp inherited from one or more ancestor groups, pulled into a
 *  descendant's own local space.
 *
 *  A group's warp is what this section used to refuse, and this type is the
 *  whole of why it no longer has to (FORMATS §29.10). A group has no outline
 *  to lay a mapping over, so its warp has to reach every child — and a child
 *  sits in its own coordinate space, with its own transform, and often with a
 *  warp of its own already on it.
 *
 *  The composition is therefore **conjugated**: a point goes *up* into the
 *  space the ancestor's warp is measured in, through that warp, and back down
 *  again. What comes out is still in the child's own space, which is what lets
 *  every existing caller carry on working in the space it already knows — the
 *  pen width, the gradient's bounding box, the clip and the hit test all still
 *  live in the child's local units, and only the outline moves.
 *
 *  Levels are innermost first, each `up` mapping the descendant's local space
 *  into the space that level's warp is measured in. A group inside a warped
 *  group is one more level, not a special case. */
struct WarpChain
{
    struct Level
    {
        /** The descendant's local space to the space `w` is measured in, and
         *  back. A pair rather than one matrix and an `inverted()` call,
         *  because the inverse is wanted for every point of every outline. */
        QTransform up, down;
        Warp w;
    };
    QVector<Level> levels;

    bool isEmpty() const { return levels.isEmpty(); }

    /** This chain with @a w as a new innermost level, every level already here
     *  re-measured through @a up.
     *
     *  Two callers, and they are the same call: a child of a warped group
     *  passes the group's warp and the child's own transform, and anything
     *  wanting a node's *own* warp folded in passes it with the identity. */
    WarpChain with(const Warp &w, const QTransform &up = QTransform()) const;

    /** One point through every level, innermost first. */
    QPointF map(QPointF p) const;

    /** @a src through every level — a polyline, for §29.5's reason, and
     *  subdivided when any level is an envelope. */
    QPainterPath map(const QPainterPath &src) const;

    /** Where @a r goes: the bounding box of its mapped *outline*, not a
     *  transformed rectangle. What the culling test and the effect layer
     *  measure, so being the real image of the box is the point of it. */
    QRectF mapRect(const QRectF &r) const;

    /** The point that `map` would send to @a p: what a canvas drag needs, so
     *  that a handle drawn through the chain can be dragged back through it.
     *
     *  An all-quad chain is one matrix and this is its exact inverse. An
     *  **envelope has no closed-form inverse**, and the answer there is a
     *  short fixed-point iteration rather than a pretence: each pass moves the
     *  guess by however far its image still misses @a p. It converges on any
     *  net that has not folded over itself, and on one that has, the handle
     *  stops keeping up with the pointer instead of jumping somewhere
     *  arbitrary — the same choice §29.7 makes for an unsolvable quad. */
    QPointF unmap(QPointF p) const;
};

/** The single projective transform @a c works out to, when every level of it
 *  is a quad kind: a composition of projective maps and affine conjugations is
 *  projective, so there is one matrix and it is exact.
 *
 *  False when any level is an envelope, which has no closed form. This is what
 *  lets a perspective-warped photograph be drawn in one `drawImage` rather
 *  than mesh-drawn cell by cell (FORMATS §29.11). */
bool warpChainTransform(const WarpChain &c, QTransform *out);

/** @a img drawn into the warped image of @a frame through @a chain, under
 *  whatever transform @a p already has in force.
 *
 *  §29.11, and the other half of why a picture can take a warp at all: a frame
 *  that warped while the photograph inside it stayed rectangular would be
 *  worse than one that did not warp, so the pixels go through the same mapping
 *  the outline does. A projective chain is one textured quad; an envelope is
 *  drawn cell by cell, each cell a quad of its own. */
void warpImage(QPainter *p, const QImage &img, const QRectF &frame, const WarpChain &chain);

/** @a img put through @a chain into an image of its own, @a scale device
 *  pixels to the document unit, with @a at set to where that image goes in the
 *  space @a frame was measured in.
 *
 *  For the two exporters, which cannot say "warp" at all: SVG 1.1 has neither
 *  a projective transform nor a patch, and PostScript's `concat` is affine. So
 *  the honest thing for both to write is the *result* — the pixels the warp
 *  produced, and a stated resolution. FORMATS §29.11 and docs/IO-NOTES.md. */
QImage warpedImage(const QImage &img, const QRectF &frame, const WarpChain &chain, qreal scale,
                   QRectF *at);

} // namespace Doc
