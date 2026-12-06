#pragma once

#include "Doc.h"

#include <QImage>
#include <QStringList>
#include <QVector>

// The two *pixel* fill libraries behind UI-SPEC §7.14's Bitmap and Plasma fill
// types and §10.3's Swatch panel — docs/FORMATS.md §§13.13–13.14.
//
// `Patterns` is the sibling of this file and the contrast is the point: a vector
// pattern is geometry, so its library hands out tiles that a paint then carries.
// These two are pixels, and they are pixels in two different ways:
//
//   · A **bitmap** fill references an image in `Document::assets` by key, the
//     way a picture node does. So this library hands out *generators*: the
//     entries have no asset until one is applied, at which point the pixels are
//     encoded and stored and the paint gets the key. That is also why a gallery
//     cell is drawn from a preview image rather than from its own paint — a
//     paint with no asset has nothing to paint with.
//   · A **plasma** fill carries its whole field in the paint (a seed and four
//     numbers), so this library hands out finished `Doc::Paint`s and a cell
//     renders itself with nothing else in hand, exactly as a pattern's does.
//
// Every texture here is **ours and procedural** (docs/CLEAN-ROOM.md). The guide
// shows a gallery of bitmap textures (g. 105) and names no list, so there is a
// shape of a feature to match and no artwork to copy — and nothing in this
// repository to add to docs/THIRD-PARTY.md, because a generator is code.
//
// One noise function serves both halves. `Doc::Plasma::at` is a periodic,
// seed-deterministic field, and the grain, the veining and the speckle of the
// bitmap generators below are all that same field read at different octaves —
// which is why there is one of it and not two, and why every texture here
// tiles without a seam.
namespace Textures {

// ------------------------------------------------------------------ bitmap ---

/** Every built-in bitmap texture, in gallery order, with `asset` empty: the
 *  pixels do not exist until one is applied (`pixels()` makes them). */
const QVector<Doc::Bitmap> &builtIn();

/** The texture the Fill tool's Bitmap type opens on. */
QString defaultName();

/** @a name's pixels, generated. Null for a name the library has not got.
 *
 *  Deterministic — the same entry is the same bytes every time — which is what
 *  lets the asset store's content addressing (§16.2) collapse one texture used
 *  on twenty objects to one asset, in one document or across a reopen. */
QImage pixels(const QString &name);

/** The categories of the Swatch panel's Bitmap gallery, in the order it shows
 *  them. `Document` is not a list of built-ins: it is computed from the
 *  drawing, and it is where a photograph already on the page turns up as
 *  something you can fill a shape with. */
QStringList categories();

/** The textures @a category holds, given @a d for the computed one. Entries in
 *  `Document` carry an `asset` already; the built-ins do not. */
QVector<Doc::Bitmap> forCategory(const Doc::Document &d, const QString &category);

/** The images @a d already carries that a fill could use, in first-seen order:
 *  every bitmap fill in the drawing, then every embedded picture's pixels. Not
 *  the whole asset store — a cutout mask is in there too and is an alpha
 *  channel, not a texture. */
QVector<Doc::Bitmap> inDocument(const Doc::Document &d);

const Doc::Bitmap *byName(const QVector<Doc::Bitmap> &all, const QString &name);

/** @a b's pixels wherever they are: out of @a d when it carries the asset,
 *  from the generator when the name is a built-in's. Null when neither. */
QImage pixelsFor(const Doc::Document &d, const Doc::Bitmap &b);

/** @a b as a fill. The fallback colour is a mid-grey, which reads as "a picture
 *  belongs here" rather than as a colour somebody chose. */
Doc::Paint paintFor(const Doc::Bitmap &b);

// ------------------------------------------------------------------ plasma ---
//
// Handed out as paints and not as fields, because a plasma's colours *are*
// `Paint::stops`: a preset is a field and a ramp, and splitting them would
// leave the gallery holding half of one.

const QVector<Doc::Paint> &builtInPlasmas();
QString defaultPlasmaName();
QStringList plasmaCategories();
QVector<Doc::Paint> plasmasForCategory(const Doc::Document &d, const QString &category);
const Doc::Paint *plasmaByName(const QString &name);

/** The plasmas the drawing actually uses, in first-seen order — the Document
 *  category, computed exactly like the document palette and taken from the
 *  fills themselves, so a preset this build no longer has still appears. */
QVector<Doc::Paint> plasmasInDocument(const Doc::Document &d);

/** @a p scaled for a gallery cell @a side pixels across. */
Doc::Paint plasmaSwatch(const Doc::Paint &p, int side);

} // namespace Textures
