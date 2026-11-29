#pragma once

#include "doc/Doc.h"

#include <QByteArray>
#include <QString>
#include <QStringList>

// SVG in and out: docs/FORMATS.md §5.
//
// One document pixel is one SVG user unit, so the mapping is 1:1 in both
// directions and no scale factor is involved anywhere.
namespace Svg {

/** `width`/`height` in millimetres, `viewBox` in document pixels — the file
 *  then opens at the right physical size in a browser *and* re-imports with no
 *  scale factor. One `<g>` per layer; ids round-trip. */
QByteArray write(const Doc::Document &d);

bool save(const QString &path, const Doc::Document &d, QString *error);

/** Read an SVG into a fresh single-page document. Anything unsupported is
 *  skipped and named in @a warnings rather than guessed at. */
bool read(const QByteArray &bytes, Doc::Document *out, QString *error, QStringList *warnings);

bool load(const QString &path, Doc::Document *out, QString *error, QStringList *warnings);

/** Exposed for the tests: the SVG path grammar, including arcs. */
QVector<Doc::PathCmd> parsePathData(const QString &d, QStringList *warnings);

/** Exposed for the tests: a transform list, applied left to right. */
QTransform parseTransformList(const QString &spec);

} // namespace Svg
