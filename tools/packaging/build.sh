#!/usr/bin/env bash
# Runs INSIDE the container tools/packaging/Dockerfile builds. Called by
# tools/package.sh; there is nothing to run by hand here.
#
#   build.sh [deb] [appimage]
#
# /src  the checkout, mounted read-only — so "builds from a clean tree" is
#       enforced by the mount rather than promised in a comment, and the
#       app/build/ directory on the host is never touched
# /build  the build tree, inside the container and thrown away with it
# /out    where the finished artifacts are written back out
set -euo pipefail

WANT_DEB=0
WANT_APPIMAGE=0
WANT_TESTS=0
for arg in "$@"; do
    case "$arg" in
        deb) WANT_DEB=1 ;;
        appimage) WANT_APPIMAGE=1 ;;
        tests) WANT_TESTS=1 ;;
        *) echo "build.sh: unknown target: $arg" >&2; exit 2 ;;
    esac
done

log() { printf '\033[1;36m>>\033[0m %s\n' "$*"; }

VERSION="$(cat /src/VERSION)"
log "just a... GRAPHICartist $VERSION — $(. /etc/os-release; echo "$PRETTY_NAME"), glibc $(getconf GNU_LIBC_VERSION | awk '{print $2}')"

log "configure"
cmake -S /src/app -B /build -G Ninja -DCMAKE_BUILD_TYPE=Release

# The application target and not everything. `tst_shell` and `tst_engine`
# compile the whole of APP_SOURCES each, so building all three is three times
# the work for two binaries that are never packaged. `tests` asks for them,
# and tools/package.sh --with-tests is how you ask.
#
# `nproc` is the default and not the rule. It is right on a build machine that
# has nothing else to do, and wrong on Jan's desktop, where the limit is the
# 16 GB this shares with his session and one cc1plus translation unit was
# measured at 998 MB (JAN-376, JAN-521). A caller who has to stay inside that
# says so with CMAKE_BUILD_PARALLEL_LEVEL, which tools/package.sh passes in;
# `--parallel` on the command line would otherwise override the variable cmake
# reads, so neither the capacity skill's -j2 nor its --cpus=2 could reach here.
# nproc also still reports every host core under `--cpus`, which throttles CPU
# and not the number of compilers resident at once (JAN-520).
log "compile"
JOBS="${CMAKE_BUILD_PARALLEL_LEVEL:-$(nproc)}"
log "compiling at -j$JOBS"
if [ "$WANT_TESTS" = 1 ]; then
    cmake --build /build --parallel "$JOBS"
else
    cmake --build /build --parallel "$JOBS" --target graphicartist
fi

# The version on the tin, checked before anything is wrapped around it: the
# binary reads its version from a compile-time define, so a stale build tree
# is the one way the package name and the program could disagree. --version is
# answered before QApplication exists, so this needs no display.
BUILT="$(/build/graphicartist --version)"
log "built: $BUILT"
[ "$BUILT" = "just a... GRAPHICartist $VERSION" ] || {
    echo "build.sh: the binary says \"$BUILT\", VERSION says \"$VERSION\"" >&2
    exit 1
}

# The entry both artifacts carry. Validated here rather than after packaging,
# because appimagetool refuses an invalid one and dpkg does not — and an entry
# dpkg accepts and a desktop ignores is the silent half of that pair.
log "validate the desktop entry"
desktop-file-validate /build/graphicartist.desktop

# Worth having even though tools/run-app.sh already runs these on the dev
# machine: this container's Qt is Debian's 6.8, and the machine the tree is
# checked out on is on 6.12. A release is the one build where "it passes
# against the Qt we ship against" is a different question from "it passes".
if [ "$WANT_TESTS" = 1 ]; then
    log "the test suites, against this container's Qt"
    ctest --test-dir /build --output-on-failure
fi

if [ "$WANT_DEB" = 1 ]; then
    log ".deb"
    # cpack reads the CPACK_* settings generated into /build by the configure
    # above. CPACK_DEBIAN_PACKAGE_SHLIBDEPS is on, so this step is where
    # dpkg-shlibdeps reads the Qt dependency list off the ELF.
    ( cd /build && cpack -G DEB )
    cp -v /build/graphicartist_*.deb /out/
fi

if [ "$WANT_APPIMAGE" = 1 ]; then
    log "AppImage"
    rm -rf /build/AppDir
    # The same install tree the .deb is made of, under AppDir/usr — one set of
    # install() rules, two artifacts.
    cmake --install /build --prefix /build/AppDir/usr --strip

    # Qt is vendored into this one, so LGPL-3.0's "ship the licence text
    # alongside the binary" is ours to satisfy here rather than the
    # distribution's (docs/THIRD-PARTY.md). Debian keeps the exact text at a
    # known path, so this is a copy and not a download.
    cp /usr/share/common-licenses/LGPL-3 \
       /build/AppDir/usr/share/doc/graphicartist/LGPL-3.0.txt

    # The three AppImage tools are themselves AppImages, and a container has
    # no FUSE for one to mount itself with. This makes each unpack to a
    # temporary directory and run from there, so nothing here needs /dev/fuse
    # or a privileged container.
    export APPIMAGE_EXTRACT_AND_RUN=1
    export ARCH=x86_64
    APPIMAGE="just-a-graphicartist-$VERSION-x86_64.AppImage"

    # linuxdeploy-plugin-qt bundles the xcb and wayland platform plugins and
    # nothing else. `offscreen` is added because it is not a debugging
    # convenience here: --export and --screenshot are documented ways to drive
    # this application without a display (app/src/main.cpp), including from
    # another program, and they need a platform plugin to exist. `minimal` is
    # Qt's own fallback and costs nothing.
    export EXTRA_PLATFORM_PLUGINS="libqoffscreen.so;libqminimal.so"

    # Two steps rather than linuxdeploy's own --output appimage, because they
    # fail differently and the distinction is worth not having to guess at:
    # this one is "the AppDir is wrong or a library is missing", and the next
    # one is "the image could not be wrapped".
    log "  populate the AppDir"
    linuxdeploy \
        --appdir /build/AppDir \
        --desktop-file /build/AppDir/usr/share/applications/graphicartist.desktop \
        --icon-file /build/AppDir/usr/share/icons/hicolor/256x256/apps/graphicartist.png \
        --executable /build/AppDir/usr/bin/graphicartist \
        --plugin qt

    log "  wrap it"
    ( cd /build && appimagetool AppDir "$APPIMAGE" )
    cp -v "/build/$APPIMAGE" /out/
fi

# The container runs as root and /out is a bind mount of a directory on
# somebody's machine, so without this the artifacts land there owned by root
# and the next build cannot overwrite them.
if [ -n "${HOST_UID:-}" ] && [ -n "${HOST_GID:-}" ]; then
    chown "$HOST_UID:$HOST_GID" /out/* 2>/dev/null || true
fi

log "done"
ls -lh /out/
