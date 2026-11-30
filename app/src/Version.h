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

} // namespace App
