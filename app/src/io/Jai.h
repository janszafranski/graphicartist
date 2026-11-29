#pragma once

#include "doc/Doc.h"

#include <QByteArray>
#include <QString>
#include <QVector>

// The native format, `.jai` schema v1: docs/FORMATS.md §4.
//
// A ZIP container holding document.json, meta.json, selection.json and an
// asset index. Nothing in it is time-dependent and every entry carries the ZIP
// epoch, so saving the same document twice produces the same bytes.
namespace Jai {

constexpr int kSchema = 1;

QByteArray write(const Doc::Document &d, const QVector<int> &selection);

/** @returns false with @a error set. A newer schema is refused by name rather
 *  than read partially; an unknown node type is dropped, not fatal. */
bool read(const QByteArray &bytes, Doc::Document *out, QVector<int> *selection, QString *error,
          QStringList *warnings = nullptr);

bool save(const QString &path, const Doc::Document &d, const QVector<int> &selection,
          QString *error);
bool load(const QString &path, Doc::Document *out, QVector<int> *selection, QString *error,
          QStringList *warnings = nullptr);

} // namespace Jai
