#pragma once

#include "Doc.h"

#include <QImage>
#include <QSizeF>
#include <QString>
#include <QVector>

// Raster pictures and the photo-filter pipeline — docs/FORMATS.md §16.
//
// Two rules hold the whole of section G together:
//
//   · **nothing writes to the source.** A crop, a cutout and a filter stack are
//     all stored as instructions over the original bytes, which is what makes
//     them reversible after a save-and-reopen rather than only inside one
//     session's undo stack. The Cutout and Photo Filters studios therefore have
//     a Reset that genuinely resets.
//   · **the result is cached, the instructions are stored.** processed() is
//     called once per paint per picture, so it keys a small LRU on
//     Picture::digest() — which is why a parameter drag in the studio re-runs
//     the stack and a pan does not.
namespace Raster {

// ----------------------------------------------------------- declarations ---

/** One parameter of a filter. The studio's control stack is generated from
 *  these, so adding a filter adds its controls with no UI code. */
struct Param
{
    QString id;
    QString label;
    qreal min = 0;
    qreal max = 100;
    qreal def = 0;
    qreal step = 1;
};

/** A filter's declaration: its name, which tab of the studio it appears on,
 *  and its parameters. */
struct Decl
{
    QString id;
    QString label;
    QString group; // "Adjustments" | "Effects"
    QVector<Param> params;
};

/** Every filter, in the order the studio lists them. */
const QVector<Decl> &filters();
const Decl *filter(const QString &id);

/** The declared default for one parameter, or 0 when either is unknown. This
 *  is what Doc::Filter::param() falls back to, so a filter stored with only
 *  the parameters the user moved still reads complete. */
qreal defaultParam(const QString &filterId, const QString &paramId);

/** A filter with its declared defaults and no mask. */
Doc::Filter make(const QString &filterId);

// ------------------------------------------------------------- the pixels ---

/** The source pixels, undecorated: a linked picture read from disk, an
 *  embedded one decoded from @a d's asset store. A null image means the source
 *  could not be read, which is a state the renderer draws rather than hides. */
QImage source(const Doc::Document *d, const Doc::Picture &pic);

/** The source with the clone dabs, the cutout mask, the crop and the enabled
 *  filters applied — what goes on the page, in that order. @a frame is the
 *  node's w × h, needed only to turn the feather from document pixels into
 *  source pixels. */
QImage processed(const Doc::Document *d, const Doc::Picture &pic,
                 const QSizeF &frame = QSizeF());

/** One filter over @a img in place, mask included. */
void apply(QImage *img, const Doc::Filter &f);

/** §13's clone brush: @a dabs over @a img in place, in @a img's own pixels.
 *
 *  Every dab samples a snapshot of @a img taken before the first one lands —
 *  the reason is on `Doc::CloneDab`. A dab whose source disc falls outside the
 *  image is skipped pixel by pixel rather than clamped, because clamping would
 *  smear the edge row across the dab and look like a bug.
 *
 *  The dab has a soft edge: hard to about half the radius, then a smooth ramp
 *  to nothing. A hard-edged clone leaves a visible disc outline, which is the
 *  one thing a retouch tool must not do. */
void applyClone(QImage *img, const QVector<Doc::CloneDab> &dabs);

/** g. 121's other two retouch tools: @a dabs over @a img in place, in @a img's
 *  own pixels, with the same soft-edged disc `applyClone` uses.
 *
 *  **Red-eye only touches pixels that are actually red** — red has to dominate
 *  both other channels by a margin before it is pulled down to their average —
 *  and that test is the whole usability of the tool: a brush that desaturated
 *  everything under it would take the eyelashes and the skin with the pupil, so
 *  the radius is allowed to be sloppy, which is how a one-click retouch tool
 *  has to behave.
 *
 *  **Spot-repair fills the disc from the ring just outside it.** That is the
 *  honest description of removing a blemish — it replaces local detail with the
 *  skin or surface around it — and it is why there is no source to pick: the
 *  "from" of a spot repair is its own neighbourhood.
 *
 *  Unlike `applyClone` these read the **running** image rather than a snapshot
 *  taken first, and FORMATS §16.5 says why that is a decision rather than an
 *  inconsistency: a spot repair's source is the ring outside the disc it is
 *  about to fill, so overlapping dabs chain the way a drag across a blemish
 *  expects. */
void applyRetouch(QImage *img, const QVector<Doc::RetouchDab> &dabs);

/** How many pixels of @a img a red-eye @a dab would actually change.
 *
 *  Exposed because "it only touches what is red" is the claim this tool stands
 *  on, and because the studio's footer says when a dab found no red rather than
 *  leaving it to be discovered. 0 for a dab of the other kind. */
int redEyePixels(const QImage &img, const Doc::RetouchDab &dab);

/** A Gaussian-ish blur by three box passes. Separable and in place; @a radius
 *  is in pixels and 0 is a no-op. Exposed because the Cutout studio feathers
 *  its mask with it. */
void blur(QImage *img, qreal radius);

// ------------------------------------------------------------- the assets ---

/** Put @a bytes in @a d's asset store and answer its key. Content-addressed,
 *  so storing the same bytes twice stores them once. */
QString store(Doc::Document *d, const QByteArray &bytes, const QString &extension);

/** Encode @a img as PNG and store it. */
QString storeImage(Doc::Document *d, const QImage &img);

/** Read @a path into a picture, @a linked or embedded, sized at its natural
 *  size in document pixels. False with @a error set when the file is not an
 *  image this build can decode. */
bool load(Doc::Document *d, const QString &path, bool linked, Doc::Picture *out,
          QSizeF *naturalSize, QString *error);

/** Natural size in document pixels: the pixel size at the image's own dpi,
 *  which is what "insert at 100%" has to mean for a photograph. */
QSizeF naturalSize(const Doc::Picture &pic);

// ------------------------------------------------------------- the cutout ---

/** One dab of a Cutout brush, in source-image pixel coordinates. */
struct Dab
{
    QPointF at;
    qreal radius = 12;
    bool keep = true;
};

/** The Cutout studio's mask: an 8-bit alpha image the size of the source,
 *  grown out from the keep and discard dabs by colour similarity.
 *
 *  @a tolerance is the studio's Grow Tolerance, 0–100: 0 paints only what the
 *  brush covered, 100 floods the whole connected region of similar colour.
 *  @a feather softens the result's edge by that many pixels.
 *
 *  Pixels neither run reached stay **opaque**, so a cutout with one discard
 *  stroke removes a background and leaves everything else — which is the way
 *  round that makes a single stroke useful. */
QImage cutoutMask(const QImage &source, const QVector<Dab> &dabs, qreal tolerance,
                  qreal feather);

// -------------------------------------------------------------- the cache ---

void clearCache();
int cacheCount();

} // namespace Raster
