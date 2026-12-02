#pragma once

#include <QStringList>

// The bundled typefaces — assets/fonts/, compiled in and registered with
// QFontDatabase before the first window is built.
//
// A drawing is not portable if its type is not. Text in a `.jai` carries a
// family *name*, so a document set in Bebas Neue on one machine is set in
// whatever the fallback is on a machine that does not have Bebas Neue — the
// line breaks move, the layout reflows, and nothing says why. Shipping the
// faces inside the binary is what makes the font picker mean the same thing
// everywhere the application runs.
//
// 64 files, all OFL-1.1 or Apache-2.0, credited in assets/fonts/README.txt and
// held to that by `node tools/check-fonts.mjs`, which reads the licence out of
// each font's own `name` table rather than trusting our notes about it.
namespace Fonts {

/** Register every face in `:/assets/fonts/` with QFontDatabase.
 *
 *  Call once, from main(), **before** a MainWindow exists: the context
 *  toolbar's family drop-down and the Text panel's are filled from
 *  QFontDatabase::families() when they are built, and a face registered after
 *  that is simply not in the list.
 *
 *  @returns how many files were registered. A face Qt refuses is reported on
 *  stderr and skipped — a font that will not load is a reason to start without
 *  it, never a reason not to start. */
int loadBundled();

/** The families the last loadBundled() added, sorted and de-duplicated: two
 *  files of one family (Poppins Regular and Bold) are one entry. Empty before
 *  loadBundled() has run. For the smoke test, and for About. */
QStringList bundledFamilies();

} // namespace Fonts
