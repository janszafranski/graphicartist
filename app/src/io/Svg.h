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
/** @a warnings collects what could not be expressed — §H's effect stack is
 *  only partly a filter chain, and eight of the thirteen kinds have no SVG
 *  equivalent. They are left out and named rather than approximated. */
QByteArray write(const Doc::Document &d, QStringList *warnings = nullptr);

bool save(const QString &path, const Doc::Document &d, QString *error,
          QStringList *warnings = nullptr);

/** Read an SVG into a fresh single-page document. Anything unsupported is
 *  skipped and named in @a warnings rather than guessed at.
 *
 *  @a baseDir resolves a relative `<image href>`: an SVG and the photographs
 *  it links sit next to each other, so the only interpretation that survives
 *  moving the pair is "relative to the file", and that is a fact only the
 *  caller has. Empty leaves such a reference as it was written. */
bool read(const QByteArray &bytes, Doc::Document *out, QString *error, QStringList *warnings,
          const QString &baseDir = QString());

bool load(const QString &path, Doc::Document *out, QString *error, QStringList *warnings);

/** Exposed for the tests: the SVG path grammar, including arcs. */
QVector<Doc::PathCmd> parsePathData(const QString &d, QStringList *warnings);

/** Exposed for the tests: a transform list, applied left to right. */
QTransform parseTransformList(const QString &spec);

} // namespace Svg
