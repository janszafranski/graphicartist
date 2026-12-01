#pragma once

#include "doc/Doc.h"

#include <QByteArray>
#include <QRectF>
#include <QString>
#include <QStringList>

// Encapsulated PostScript out: docs/FORMATS.md §23.
//
// Ours, because Qt dropped its PostScript paint engine in Qt 5 and there is
// nothing left to borrow. Level 3, so the two gradient kinds PostScript has
// shadings for go out as shadings rather than as bands.
//
// One document pixel is 0.75pt (96dpi to 72pt), applied once in a `concat` at
// the top of the file, so every coordinate in the body is in document pixels
// and reads like the document it came from.
namespace Eps {

/** @a area is the part of the document to write, in document pixels; the
 *  bounding box is that rect. @a warnings collects what PostScript cannot
 *  express — the effect stack, the two gradient kinds with no shading type, and
 *  transparency, which PostScript has none of at all. Nothing is approximated
 *  silently. */
QByteArray write(const Doc::Document &d, const QRectF &area, QStringList *warnings = nullptr);

bool save(const QString &path, const Doc::Document &d, const QRectF &area, QString *error,
          QStringList *warnings = nullptr);

} // namespace Eps
