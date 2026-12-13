#pragma once

#include "doc/Doc.h"

#include <QByteArray>
#include <QRectF>
#include <QString>
#include <QStringList>

// Encapsulated PostScript out: docs/FORMATS.md §23. And in: §39.
//
// Ours, because Qt dropped its PostScript paint engine in Qt 5 and there is
// nothing left to borrow. Level 3, so the two gradient kinds PostScript has
// shadings for go out as shadings rather than as bands.
//
// One document pixel is 0.75pt (96dpi to 72pt), applied once in a `concat` at
// the top of the file, so every coordinate in the body is in document pixels
// and reads like the document it came from.
//
// **Reading one is a different job from writing one**, and the difference is
// that an EPS is a program. `read` below interprets the declarative subset —
// paths, colours, line attributes, the clip, the matrix — and refuses the rest
// **by name** rather than approximating it. There is no raster fallback for an
// EPS the way there is for a PDF, and §39.5 says why.
namespace Eps {

/** @a area is the part of the document to write, in document pixels; the
 *  bounding box is that rect. @a warnings collects what PostScript cannot
 *  express — the effect stack, the two gradient kinds with no shading type, and
 *  transparency, which PostScript has none of at all. Nothing is approximated
 *  silently. */
QByteArray write(const Doc::Document &d, const QRectF &area, QStringList *warnings = nullptr);

bool save(const QString &path, const Doc::Document &d, const QRectF &area, QString *error,
          QStringList *warnings = nullptr);

/** Whether @a path's extension says Encapsulated PostScript. `.eps`, `.epsf`
 *  and `.epsi` — the three the MIME database gives `image/x-eps`. A bare `.ps`
 *  is deliberately **not** one: a PostScript file is a document of any number
 *  of pages and has no `%%BoundingBox` to put on ours. */
bool isEps(const QString &path);

/** Read an EPS into a fresh single-page document, the page being the file's
 *  own `%%BoundingBox`.
 *
 *  The subset is paths (`moveto`, `lineto`, `curveto`, `closepath` and their
 *  relative forms), `fill`/`eofill`/`stroke`, the rectangle operators, the
 *  clip, `gsave`/`grestore`, the matrix operators, and grey, RGB and CMYK
 *  colour. A prolog's `/name { … } def` aliases are **read** and resolved, so
 *  the file cairo writes — which defines PDF's own spellings and then writes
 *  the page in them — comes in as shapes (FORMATS §39.4).
 *
 *  Text, images, shadings and any procedure whose body this reader cannot
 *  recognise come in as **nothing**, each named once in @a warnings. An EPS
 *  that is all of those is a successful read of an empty page, and `read`
 *  says so rather than failing — except for a file with no `%%BoundingBox`,
 *  which is not an EPS and is refused.
 *
 *  @a warnings is never decoration here: on this format it is the honest half
 *  of the answer. */
bool read(const QByteArray &bytes, Doc::Document *out, QString *error, QStringList *warnings);

bool load(const QString &path, Doc::Document *out, QString *error, QStringList *warnings);

} // namespace Eps
