#pragma once

#include "doc/Doc.h"

#include <QBrush>
#include <QImage>
#include <QPainter>
#include <QPointF>
#include <QTransform>

// §10.3's Blend Mode, as pixels: FORMATS §13.17.
//
// Qt has a `QPainter::CompositionMode` for eleven of the sixteen and none at
// all for Hue, Saturation, Colour and Luminosity. Rather than composite two
// thirds of the drop-down one way and the rest another — two code paths, two
// sets of rounding, and a seam between them that only shows up on the four
// modes nobody would think to screenshot — every mode goes through the same
// arithmetic here, including Normal.
//
// The formulas are the ones the PDF and CSS compositing specifications share,
// which is what the Serif applications implement and what every other renderer
// this drawing might be opened in will agree with.
namespace Composite {

/** Blend one **premultiplied** ARGB pixel over another and return the
 *  premultiplied result.
 *
 *  Separated out from `blit` and given its own name because this is the part
 *  worth testing with numbers: sixteen formulas is sixteen chances to
 *  transpose a term, and a wrong one is a subtle wash of colour rather than
 *  anything that looks like a bug. */
QRgb blendPixel(QRgb backdrop, QRgb source, Doc::BlendMode mode);

/** Whether @a p draws somewhere whose pixels can be read back — which is what
 *  every mode but Normal needs, since a blend is a function of what is already
 *  underneath. False for a widget painted directly, true for a `QImage`.
 *
 *  `Scene::paintPage` is what makes it true when it matters: a page with a
 *  blend mode on it is composed off-screen and blitted, so by the time this is
 *  asked the answer is yes. A lone node drawn for a swatch preview has nothing
 *  underneath it by definition, and that is the one case where answering no
 *  and compositing source-over is not a degradation — it is the right result. */
bool readable(QPainter *p);

/** Draw @a layer at @a at — in the painter's coordinates with its world
 *  transform already cleared, which is how `Scene::paintEffects` blits — with
 *  @a opacity applied to the layer and @a mode deciding how it meets what is
 *  underneath.
 *
 *  Normal, and anything on a surface that cannot be read back, goes through
 *  `QPainter::drawImage` unchanged. That is deliberate and is what keeps the
 *  promise that a document using no blend mode renders byte-identical to one
 *  from a build without the feature — the pixels do not take a detour through
 *  this file to arrive at the same place. */
void blit(QPainter *p, const QPointF &at, const QImage &layer, qreal opacity,
          Doc::BlendMode mode);

/** §7.15's bitmap transparency, as pixels: multiply @a layer's alpha by @a
 *  field, painted over the whole layer through @a into (FORMATS §13.18).
 *
 *  @a field is a brush rather than an image because it has to be *the same*
 *  brush a bitmap fill of the same texture would use — `Paint::brush`'s, with
 *  its pitch, its scale, its rotation and its anchoring at the object's local
 *  origin. A mask and a fill made from one texture then line up on one grid by
 *  construction instead of by two implementations agreeing.
 *
 *  The field is read as **luminance × its own alpha**, which for a
 *  premultiplied pixel is simply its grey level: white is opaque, black is
 *  clear, and a cutout's transparent border masks everything out rather than
 *  showing through as black. */
void mask(QImage &layer, const QBrush &field, const QTransform &into);

} // namespace Composite
