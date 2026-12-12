#pragma once

#include "doc/Doc.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

// PDF in: docs/FORMATS.md §39.
//
// **Two routes, and the file says which one each page took.** A page whose
// marks are all paths comes in as editable `Doc::Node`s — that is what parity
// means and what the reader of a one-page logo wants. A page with anything
// else on it (text, an image, a shading) is **placed**: rendered once by Qt's
// own PDF module and inserted as a picture, because a page imported with its
// text silently missing is worse than a page imported as a picture.
//
// The choice is per page and it is reported per page. Nothing here guesses and
// nothing here is quiet about what it could not carry.
//
// This is a reader only. The PDF *writer* is Qt's, through `Print` (§22.7).
namespace Pdf {

/** How one page arrived. */
enum class Route {
    /** The page's paths became nodes. */
    Vector,
    /** The page was rendered and placed as a picture. */
    Placed,
};

struct Options
{
    /** Render a page the vector reader cannot carry and place it instead. Off
     *  means such a page comes in as the paths it *did* have, with the rest
     *  named in the warnings — which is what somebody who wants geometry and
     *  not a photograph of geometry asks for. */
    bool placeWhatCannotBeRead = true;

    /** The resolution a placed page is rendered at. 150 rather than 96: a
     *  placed page is read on screen and zoomed into, and one-to-one pixels
     *  look like a mistake the moment they are. */
    qreal placedDpi = 150.0;

    /** Stop after this many pages. A 200-page PDF is a legitimate thing to
     *  point at this and an import that takes a minute is not. 0 is no limit. */
    int maxPages = 64;
};

struct Outcome
{
    /** One entry per document page, in order. */
    QVector<Route> routes;
    int vectorPages() const;
    int placedPages() const;
    /** A one-line summary for the hint bar: "3 pages — 2 as shapes, 1 placed". */
    QString summary() const;
};

/** Whether @a path's extension says PDF. By extension, as `File ▸ Open` does
 *  for every other format here. */
bool isPdf(const QString &path);

/** Read @a bytes into a fresh document, one document page per PDF page.
 *
 *  @a outcome, when given, says which route each page took. @a warnings names
 *  everything that could not be carried, once each, page by page.
 *
 *  @returns false with @a error set and @a out untouched. A file with no pages
 *  in it is a failure and not an empty document, because an empty window is
 *  the one outcome a reader must not produce silently (JAN-272). */
bool read(const QByteArray &bytes, Doc::Document *out, const Options &o, Outcome *outcome,
          QString *error, QStringList *warnings);

bool load(const QString &path, Doc::Document *out, const Options &o, Outcome *outcome,
          QString *error, QStringList *warnings);

/** Exposed for the tests: inflate a `/FlateDecode` stream.
 *
 *  Through `qUncompress`, which is Qt's own zlib and therefore no new
 *  dependency (docs/THIRD-PARTY.md) — it wants a four-byte big-endian size in
 *  front of the stream, which a PDF does not carry, so the size is supplied
 *  and grown until it fits. Empty for a stream it refuses. */
QByteArray inflate(const QByteArray &zlibStream);

} // namespace Pdf
