#pragma once

// The application version, as decade.year+month-increment — see
// docs/VERSIONING.md. app/CMakeLists.txt reads it out of the VERSION file at
// the repo root and defines it here, so nothing in the source tree holds a
// second copy that could disagree with the file.
//
// The #error matters: without it, a target built without the define would
// report an empty version instead of failing, and an empty version in a saved
// document is worse than no build.

#ifndef APP_VERSION
#    error "APP_VERSION is not defined — build through app/CMakeLists.txt"
#endif

namespace App {

constexpr const char *kVersion = APP_VERSION;

// The product name, here for the same reason the version is: it was in a dozen
// string literals — the title bar, About, the file filter, the splash, the
// creator stamp in an EPS, a PDF and a PNG, meta.json in a saved document —
// and the 2026-12-02 rename had to find every one of them. Now it is one line,
// and tools/check-app-name.mjs fails the build on a second copy.
//
// Two spellings, and the difference is not cosmetic. kName carries U+2026,
// because a title bar is typography. kNameAscii is for the places that are
// ASCII by contract or by consequence:
//
//   - an EPS `%%Creator:` line — PostScript DSC comments are ASCII, and a
//     three-byte ellipsis in a header is a file some interpreters will refuse;
//   - QApplication's application and organization name, which QStandardPaths
//     turns into a *directory*, and an ellipsis in a path is a trap.
//
// Both are UTF-8 `char *` rather than QString so this header stays Qt-free.
//
// kNameAscii is also the name of a *directory*, so every edit to this line
// moves one: preferences.json, recents.json and the recovery snapshots all
// live under it. That happened once for real — an S spelled into the name for
// part of 2026-12-02, in a correction Jan has since called a typo — so the
// directory moves with the name and Migrate::legacyDirectories()
// (src/Migrate.h) carries the stranded one across on the first run instead of
// this line keeping a path it no longer matches.
constexpr const char *kName = "just a… GRAPHICartist";
constexpr const char *kNameAscii = "just a... GRAPHICartist";

} // namespace App
