#pragma once

#include "Doc.h"

#include <QPainterPath>
#include <QStringList>
#include <QVector>

#include <functional>

// The brush engine behind UI-SPEC §7.16's Brush tool, §10.3's Brushes panel
// and the Line panel's Calligraphic, Brush Stroke and Edge Effect line styles
// — docs/FORMATS.md §30.
//
// Every brush here is **ours**. The guide shows a gallery of natural-media and
// spray brushes and names almost none of them (g. 56–59), so there is no list
// to match; what there is is the shape of the feature — a category over a
// gallery, a width and an opacity, a brush that recolours — and a library of
// our own behind it.
//
// One function does the work. `outline()` turns a path plus a brush plus a
// width into the ink the brush lays down, and the canvas, the SVG and EPS
// exporters, the printer, hit-testing, the painted bounds and the gallery
// thumbnail all ask it rather than each knowing how a brush works. That is the
// same arrangement §H's warp has, and for the same reason: a brush stroke that
// looked one way on screen and another in a PDF would not be a brush, it would
// be two.
namespace Brushes {

/** Every built-in brush, in gallery order. */
const QVector<Doc::BrushDef> &builtIn();

/** The brush the Brush tool opens on. */
QString defaultName();

/** The eight categories of UI-SPEC §10.3, in the order the drop-down shows
 *  them. Two of the eight are not lists of built-ins: Document is computed
 *  from the drawing and My Brushes comes out of the document. */
QStringList panelCategories();

/** The brushes @a category holds, given @a d for the two categories that are
 *  the document's rather than the library's.
 *
 *  `Photo` answers empty, deliberately and not by omission: a photo brush
 *  stamps a bitmap, every brush here is geometry, and the panel says so rather
 *  than quietly dropping the category the spec lists. */
QVector<Doc::BrushDef> forCategory(const Doc::Document &d, const QString &category);

/** The built-ins plus @a documentBrushes, which land in My Brushes. This is
 *  the library every lookup below should be given. */
QVector<Doc::BrushDef> available(const QVector<Doc::BrushDef> &documentBrushes);

/** Shorthand for `available(d.brushes)`. */
QVector<Doc::BrushDef> available(const Doc::Document &d);

const Doc::BrushDef *byName(const QVector<Doc::BrushDef> &all, const QString &name);

/** What @a name means in @a d — the built-in library first, then the
 *  document's own My Brushes — or nullptr for a name neither has.
 *
 *  Returns a pointer into storage that outlives the call, which is the point:
 *  the renderer resolves a brush per node, and a function that handed back a
 *  28-entry library by value would have copied one per object painted. */
const Doc::BrushDef *resolve(const QString &name, const Doc::Document *d);

/** The names of the brushes the drawing actually uses, in first-seen order —
 *  the Document category, computed exactly like the document palette. */
QStringList used(const Doc::Document &d);

/** The ink @a b lays down along @a spine, stroked @a width wide, as one path
 *  with a winding fill rule.
 *
 *  **One path, not a stack of stamps with their own opacities.** That is the
 *  decision the whole engine rests on: ink that is a single filled outline is
 *  something an EPS, a PDF and an SVG can each say in one object, something
 *  hit-testing can ask `contains()` of, and something a gradient or a
 *  transparency ramp applies across as a whole. Per-stamp alpha would have
 *  bought a wetter look and cost all four. A brush's character is carried by
 *  its rhythm instead — spacing, scatter, dropout and taper — which costs
 *  nothing in any of those places. */
QPainterPath outline(const QPainterPath &spine, const Doc::BrushDef &b, qreal width);

/** The same, with every stamp's width scaled by @a profile — §C's pressure
 *  profile applied to a brush stroke (FORMATS §35.3).
 *
 *  Taken as a function of position along the stroke rather than as a
 *  `Pressure::Def`: the brush's own `taper` is the same kind of thing and
 *  multiplies in beside it, so what the engine needs is the number and not the
 *  library. `outlineFor` below does resolve the name, because resolving a
 *  node's stroke is exactly what it is for — and one place doing it is the
 *  reason the canvas, the SVG, the EPS and the gallery thumbnail cannot
 *  disagree about whether a brush stroke is profiled. */
QPainterPath outline(const QPainterPath &spine, const Doc::BrushDef &b, qreal width,
                     const std::function<qreal(qreal)> &profile);

/** The ink @a n's stroke lays down, in @a n's own local space, or an empty path
 *  when the stroke is not a brush stroke or names a brush @a d has not got.
 *  @a spine is the node's outline, which the caller usually already has.
 *
 *  An unresolved name answering empty is what makes the fallback in
 *  `Doc::Stroke::brush` work: the renderer sees no brush outline and draws the
 *  plain pen beside it. */
QPainterPath outlineFor(const Doc::Node &n, const QPainterPath &spine,
                        const Doc::Document *d);
QPainterPath outlineFor(const Doc::Node &n, const Doc::Document *d);

/** Whether @a n is drawn with a brush that resolves — the question the
 *  renderer and hit-testing ask before building an outline. */
bool isBrushStroke(const Doc::Node &n, const Doc::Document *d);

/** How far past the spine @a b can lay ink, as a multiple of the stroke width.
 *
 *  An upper bound rather than a measurement, and the painted bounds and the
 *  culling test both use it: a scatter brush reaches well outside the half
 *  width a pen does, and bounds that said otherwise would clip the artwork
 *  (and, with culling on, make a stroke vanish at the edge of a repaint). */
qreal reach(const Doc::BrushDef &b);

/** The reach of @a n's brush in @a n's own local units, or 0 when it has
 *  none. */
qreal reachFor(const Doc::Node &n, const Doc::Document *d);

/** A left-to-right S-stroke of @a b across a @a w × @a h box, for a gallery
 *  thumbnail and for the Line panel's current-brush swatch. The spec's 44px
 *  cell is small, so the stroke is drawn at a width the rhythm is legible at
 *  rather than at the tool's own. */
QPainterPath preview(const Doc::BrushDef &b, qreal w, qreal h);

/** @a b with a fresh seed and @a name, for the Brushes panel's Add: two
 *  strokes of the same scatter brush that scattered identically would look
 *  like a copy rather than like the same brush used twice. */
Doc::BrushDef variant(const Doc::BrushDef &b, const QString &name);

} // namespace Brushes
