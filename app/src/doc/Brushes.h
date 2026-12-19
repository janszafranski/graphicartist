#pragma once

#include "Doc.h"

#include <QBrush>
#include <QImage>
#include <QPainterPath>
#include <QRectF>
#include <QStringList>
#include <QVector>

#include <functional>

class QPainter;

// The brush engine behind UI-SPEC §7.16's Brush tool, §10.3's Brushes panel
// and the Line panel's Calligraphic, Brush Stroke and Edge Effect line styles
// — docs/FORMATS.md §30.
//
// Every brush here is **ours**. The guide shows a gallery of natural-media and
// spray brushes and names almost none of them (g. 56–59), so there is no list
// to match; what there is is the shape of the feature — a category over a
// gallery, a width and an opacity, a brush that recolours — and a library of
// our own behind it. The *editor* (FORMATS §30.12) is a different matter and is
// why there is now one: a gallery is artwork, but making a brush out of your own
// artwork is **behaviour**, and behaviour the guide describes is behaviour
// `docs/CLEAN-ROOM.md` permits implementing.
//
// One function does the work. `outline()` turns a path plus a brush plus a
// width into the ink the brush lays down, and the canvas, the SVG and EPS
// exporters, the printer, hit-testing, the painted bounds and the gallery
// thumbnail all ask it rather than each knowing how a brush works. That is the
// same arrangement §H's warp has, and for the same reason: a brush stroke that
// looked one way on screen and another in a PDF would not be a brush, it would
// be two.
//
// §7.16's **Photo** category is the one exception the engine carries, and the
// decision worth reading here is *where* it lives (FORMATS §30.10). It is not a
// second ink pipeline. `outline()` is untouched and a photo brush's ink is one
// filled path exactly like every other brush's; what a photo brush adds is one
// compositing step, `tone()` and `paintInk()` below, which keeps the stroke's
// own paint only where the photo has any tone. §7.16 #3's Notes cell is what
// forces that shape — "photo brushes recolour too" means the line colour is
// still the colour, so the bitmap cannot be the picture: it is the ink's tone.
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
 *  the document's rather than the library's. */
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

// ------------------------------------------------------- §7.16's Photo ink ---
//
// Everything below is the exception, and it is the only part of this header
// that knows an image exists. FORMATS §30.10 is the argument; this is the
// mechanism.

/** Whether @a n is drawn with a brush that stamps pixels: `isBrushStroke` and
 *  that brush being a photo brush. */
bool isPhotoStroke(const Doc::Node &n, const Doc::Document *d);

/** @a name's pixels, generated. Null for a name the photo library has not got.
 *
 *  Deterministic, which is the rule `Doc::BrushDef::seed` and
 *  `Textures::pixels` both follow and for the same reason: the same brush is
 *  the same bytes on every repaint, in every export and on every machine. And
 *  **ours** — every one is procedural code, so there is no artwork in the
 *  repository and nothing for docs/THIRD-PARTY.md to list. */
QImage photoTexture(const QString &name);

/** The pixels @a b stamps, wherever they are: out of @a d's asset store when
 *  the brush carries a key (§13.13), from `photoTexture` when its name is a
 *  built-in's. Null for every brush that is a nib and a rhythm — and null is
 *  also what a photo brush whose asset has gone answers, which is the signal
 *  the whole pipeline falls back to a plain ribbon of ink on. */
QImage photoPixels(const Doc::BrushDef &b, const Doc::Document *d);

/** The ink's tone: a photo mapped along a spine, as **white with an alpha
 *  channel** and nothing else.
 *
 *  White-with-alpha rather than the photo's own colours, because the colour is
 *  the stroke's — §7.16 #3's "photo brushes recolour too". It is also exactly
 *  what an SVG `<mask>` wants, since a luminance mask of white × alpha *is*
 *  alpha, so the canvas and the SVG take the same image with no second
 *  encoding (FORMATS §30.10). */
struct Tone
{
    QImage mask;
    /** Where `mask` lands, in the spine's own units. */
    QRectF at;

    bool isNull() const { return mask.isNull() || at.isEmpty(); }
    /** Mask pixels per spine unit — what `at` and `mask.size()` say together,
     *  and what tells a test that the tone really did get denser at 800%. */
    qreal density() const;
};

/** The photo @a pixels mapped along @a spine at @a width, per @a repeat, drawn
 *  at @a pixelsPerUnit mask pixels to the spine's unit.
 *
 *  Cut into chords **along the spine**, which is what makes the photo follow
 *  the arc of the stroke rather than being a texture pasted across its bounding
 *  box, with a chord ending wherever the curve has turned far enough or a copy
 *  of the photo does.
 *
 *  Laid across the brush's whole `reach()` and *not* shaped: no taper, no
 *  pressure profile, no nib. All three of those are in the ink, and the ink is
 *  what this is intersected with — so the ink is the shape and the tone is the
 *  texture, with one place deciding the width instead of two that could
 *  disagree. */
Tone tone(const QPainterPath &spine, const Doc::BrushDef &b, qreal width,
          Doc::BrushRepeat repeat, const QImage &pixels, qreal pixelsPerUnit);

/** @a n's tone in @a n's own local space, or a null one for every stroke that
 *  is not a photo brush's. @a spine is the node's outline, which the caller
 *  usually already has. */
Tone toneFor(const Doc::Node &n, const QPainterPath &spine, const Doc::Document *d,
             qreal pixelsPerUnit);
Tone toneFor(const Doc::Node &n, const Doc::Document *d, qreal pixelsPerUnit);

/** @a ink filled with @a paint, kept only where @a tone has any — the one
 *  compositing step a photo brush costs, in one place so the canvas, the
 *  printer, the PNG export and the gallery cell cannot disagree.
 *
 *  A null @a tone fills @a ink flat, which is both the plain-brush path and the
 *  fallback a photo brush with no pixels takes. Leaves the painter as it found
 *  it.
 *
 *  @a opacity is §30.12's brush opacity: one number over the **whole path**,
 *  not a per-stamp alpha — §30.2 ruled that out and still does. */
void paintInk(QPainter *p, const QPainterPath &ink, const QBrush &paint, const Tone &tone,
              qreal opacity = 1.0);

/** The opacity @a n's brush puts over its ink, or 1 for a stroke that is not a
 *  brush stroke or whose brush does not resolve.
 *
 *  Here rather than read off `resolve()` at each of the three call sites,
 *  because there *are* three — the canvas, the SVG and the EPS — and an
 *  exporter that forgot it would be a stroke that printed denser than it
 *  looked. */
qreal inkOpacity(const Doc::Node &n, const Doc::Document *d);

// -----------------------------------------------------------------------------

/** A left-to-right S-stroke of @a b across a @a w × @a h box, for a gallery
 *  thumbnail and for the Line panel's current-brush swatch. The spec's 44px
 *  cell is small, so the stroke is drawn at a width the rhythm is legible at
 *  rather than at the tool's own. */
QPainterPath preview(const Doc::BrushDef &b, qreal w, qreal h);

/** The same preview, *painted* in @a ink over a @a w × @a h box at @a dpr
 *  device pixels per box pixel.
 *
 *  The gallery cell, the context toolbar's button and the Line panel's swatch
 *  all go through this rather than filling `preview()` themselves, because a
 *  photo brush's preview is not a path: a cell that drew only the outline would
 *  show every photo brush as the same grey ribbon.
 *
 *  @a d is the document the brush may have come out of, and it is what makes a
 *  brush you *made* legible in the gallery: a built-in's pixels are a
 *  generator and need nobody, but §30.12's are an asset, and a cell with no
 *  document to resolve the key against would show every made brush as that
 *  same grey ribbon.
 *
 *  @a source overrides both: the brush's pixels as the caller has them in hand,
 *  for §30.12's editor, whose preview has to be right *before* OK puts the
 *  image into the asset store there would otherwise be nothing to look up. */
void paintPreview(QPainter *p, const Doc::BrushDef &b, qreal w, qreal h, const QColor &ink,
                  qreal dpr = 1.0, const Doc::Document *d = nullptr,
                  const QImage &source = QImage());

/** @a b with a fresh seed and @a name, for the Brushes panel's Add: two
 *  strokes of the same scatter brush that scattered identically would look
 *  like a copy rather than like the same brush used twice. */
Doc::BrushDef variant(const Doc::BrushDef &b, const QString &name);

} // namespace Brushes
