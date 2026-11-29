#pragma once

#include <QByteArray>
#include <QMap>
#include <QString>

// A minimal ZIP container, because `.jai` is one (docs/FORMATS.md §4).
//
// Entries are **stored**, not deflated. That keeps this file at a size worth
// reading and adds no dependency; a `.jai` is a valid archive that any unzip
// can open, it is simply not compressed. Compression is a later concern.
//
// Entry timestamps are fixed to the ZIP epoch, 1980-01-01, so saving the same
// document twice produces the same bytes. Note that ZIP cannot represent
// anything before 1980 — a zero mtime is not a valid choice.
namespace Zip {

/** Entries in insertion order; the writer is deterministic. */
QByteArray write(const QVector<QPair<QString, QByteArray>> &entries);

/** Every entry, or an empty map with @a error set. */
QMap<QString, QByteArray> read(const QByteArray &archive, QString *error);

/** The DOS date/time pair this writer stamps on every entry. */
constexpr quint16 kEpochTime = 0x0000;
constexpr quint16 kEpochDate = 0x0021; // 1980-01-01

quint32 crc32(const QByteArray &data);

} // namespace Zip
