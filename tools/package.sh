#!/usr/bin/env bash
# package.sh — the redistributable builds of just a... GRAPHICartist.
#
#   tools/package.sh                 build the .deb and the AppImage, then
#                                    smoke-test both. The whole job.
#   tools/package.sh --deb           the .deb only
#   tools/package.sh --appimage      the AppImage only
#   tools/package.sh --smoke         smoke-test what is already in release/,
#                                    building nothing
#   tools/package.sh --with-tests    also build and run ctest in the container,
#                                    against Debian's Qt rather than this
#                                    machine's. Three times the compile.
#   tools/package.sh --image         rebuild the toolchain image and stop
#   tools/package.sh --out DIR       somewhere other than release/
#
#   CMAKE_BUILD_PARALLEL_LEVEL=2     how many compilers at once, inside the
#                                    container. Unset means every core, which
#                                    is right on a build machine and not on a
#                                    desktop somebody is using.
#
# This is NOT install.sh. install.sh puts the build in app/build/ into
# ~/.local for the person who compiled it, and is the right tool for a build
# you made yourself. This makes two files you can hand to a machine that has
# never seen the source tree:
#
#   release/graphicartist_<version>_amd64.deb
#   release/just-a-graphicartist-<version>-x86_64.AppImage
#
# Both are built in a Debian 13 container (tools/packaging/Dockerfile) and not
# on this machine, which is the only honest way to do it: the .deb has to link
# the Qt that Debian ships so its dependency list names packages that exist in
# an apt archive, and the AppImage's glibc floor is whatever it was built
# against. A package built on Arch would install nowhere.
#
# The checkout is mounted READ-ONLY into the container. "Builds from a clean
# tree" is therefore a property of the mount: app/build/ on this machine is
# never read and never written, and a file that is not committed is not in the
# artifact either.
#
# Linux x86-64 only, and deliberately. Windows and macOS are deferred with the
# cost written down — see CHANGELOG.md and JAN-136. Do not cross-compile a Qt
# GUI application you cannot run.
set -euo pipefail

SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
OUT="$SRC/release"
IMAGE=graphicartist-build:trixie
SMOKE_IMAGE=debian:trixie

log()  { printf '\033[1;35m::\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m!!\033[0m %s\n' "$*" >&2; }
die()  { printf '\033[1;31mxx\033[0m %s\n' "$*" >&2; exit 1; }

WANT_DEB=0
WANT_APPIMAGE=0
WANT_SMOKE=0
WANT_TESTS=0
IMAGE_ONLY=0
EXPLICIT=0
while [ $# -gt 0 ]; do
    case "$1" in
        --deb) WANT_DEB=1; EXPLICIT=1 ;;
        --appimage) WANT_APPIMAGE=1; EXPLICIT=1 ;;
        --smoke) WANT_SMOKE=1; EXPLICIT=1 ;;
        --with-tests) WANT_TESTS=1 ;;
        --image) IMAGE_ONLY=1; EXPLICIT=1 ;;
        --out) shift; OUT="$(mkdir -p "${1:?--out needs a directory}" && cd "$1" && pwd)" ;;
        -h|--help) sed -n '2,19p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *) die "unknown option: $1" ;;
    esac
    shift
done
if [ "$EXPLICIT" = 0 ]; then
    WANT_DEB=1; WANT_APPIMAGE=1; WANT_SMOKE=1
fi

command -v docker >/dev/null || die "docker is not installed, and the container is the build."
docker info >/dev/null 2>&1 || die "the docker daemon is not reachable."

# The version is the one thing a release gets wrong irrecoverably, so it is
# checked before anything is compiled rather than after something is named.
# --check is the rule from docs/VERSIONING.md: fixed width, and never a month
# later than today.
log "version"
node "$SRC/tools/version.mjs" --check || die "fix VERSION before building a release."
VERSION="$(cat "$SRC/VERSION")"

# An artifact nobody can trace back to a commit is not a release, it is a
# file. This does not refuse to build from a dirty tree — a package built to
# try something is a legitimate thing to want — but the provenance written
# beside the artifacts says so, out loud.
GIT_HEAD="$(git -C "$SRC" rev-parse HEAD 2>/dev/null || echo unknown)"
if [ -n "$(git -C "$SRC" status --porcelain 2>/dev/null)" ]; then
    GIT_STATE="dirty"
    warn "the tree has uncommitted changes. They are NOT in the artifacts —"
    warn "  the container mounts the checkout read-only, but it mounts the"
    warn "  working tree and not HEAD, so uncommitted edits ARE built in."
    warn "  Commit before a release you intend to hand to anybody."
else
    GIT_STATE="clean"
fi

mkdir -p "$OUT"

log "toolchain image ($IMAGE)"
# The Dockerfile downloads the three AppImage tools, so this step needs the
# network; every step after it does not, except the .deb smoke test, which
# needs an apt archive to resolve Qt from.
docker build -q -t "$IMAGE" -f "$SRC/tools/packaging/Dockerfile" \
    "$SRC/tools/packaging" >/dev/null
if [ "$IMAGE_ONLY" = 1 ]; then
    log "image built."
    exit 0
fi

TARGETS=()
if [ "$WANT_DEB" = 1 ]; then TARGETS+=(deb); fi
if [ "$WANT_APPIMAGE" = 1 ]; then TARGETS+=(appimage); fi

BUILD_ARGS=("${TARGETS[@]}")
if [ "$WANT_TESTS" = 1 ] && [ "${#TARGETS[@]}" -gt 0 ]; then BUILD_ARGS+=(tests); fi

# A container does not inherit the caller's capacity limit, and on this machine
# that matters: the compile happens in there, so a `-j2` the caller is holding
# itself to stops at the `docker run`. Pass it through when it is set, and cap
# the container's CPU to match so a throttled build is also a slow one rather
# than eight compilers sharing two cores. Unset is unchanged — a build machine
# with nothing else running still gets every core (JAN-376, JAN-520).
DOCKER_CAP=()
if [ -n "${CMAKE_BUILD_PARALLEL_LEVEL-}" ]; then
    DOCKER_CAP=(
        -e "CMAKE_BUILD_PARALLEL_LEVEL=$CMAKE_BUILD_PARALLEL_LEVEL"
        --cpus="$CMAKE_BUILD_PARALLEL_LEVEL"
    )
fi

if [ "${#TARGETS[@]}" -gt 0 ]; then
    log "building: ${TARGETS[*]} — $VERSION, in $IMAGE${CMAKE_BUILD_PARALLEL_LEVEL:+ at -j$CMAKE_BUILD_PARALLEL_LEVEL}"
    rm -f "$OUT"/graphicartist_*.deb "$OUT"/just-a-graphicartist-*.AppImage
    docker run --rm \
        -v "$SRC:/src:ro" \
        -v "$OUT:/out" \
        -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" \
        "${DOCKER_CAP[@]}" \
        "$IMAGE" \
        bash /src/tools/packaging/build.sh "${BUILD_ARGS[@]}"
fi

DEB="$(ls "$OUT"/graphicartist_*.deb 2>/dev/null | head -1 || true)"
APPIMAGE="$(ls "$OUT"/just-a-graphicartist-*.AppImage 2>/dev/null | head -1 || true)"

if [ "$WANT_SMOKE" = 1 ]; then
    # A BARE image, not the build image: the build image has Qt installed and
    # would pass a broken .deb and a Qt-less AppImage for the wrong reason.
    docker image inspect "$SMOKE_IMAGE" >/dev/null 2>&1 || docker pull -q "$SMOKE_IMAGE"

    # --smoke on its own tests whatever is in release/ already; otherwise it
    # tests exactly what this run built.
    SMOKE=()
    if [ "${#TARGETS[@]}" -eq 0 ]; then
        if [ -n "$DEB" ]; then SMOKE+=(deb); fi
        if [ -n "$APPIMAGE" ]; then SMOKE+=(appimage); fi
        [ "${#SMOKE[@]}" -gt 0 ] || die "nothing in $OUT to test."
    else
        SMOKE=("${TARGETS[@]}")
    fi

    for kind in "${SMOKE[@]}"; do
        case "$kind" in
            deb) artifact="$DEB" ;;
            appimage) artifact="$APPIMAGE" ;;
        esac
        [ -n "$artifact" ] || die "$kind: nothing was built to test"

        log "smoke test: $kind — $(basename "$artifact")"
        docker run --rm \
            -v "$SRC/tools/packaging/smoke.sh:/smoke.sh:ro" \
            -v "$OUT:/out:ro" \
            "$SMOKE_IMAGE" \
            bash /smoke.sh "$kind" "/out/$(basename "$artifact")" "$VERSION"
    done

    # And the AppImage on THIS machine, which is the one the person running
    # this script is going to double-click. A container is a Debian with
    # nothing in it; this is the real session, and it is the only check here
    # that can catch an AppImage that works under a test harness and not in
    # front of a human.
    if [ -n "$APPIMAGE" ]; then
        log "smoke test: the AppImage on this machine ($(. /etc/os-release; echo "$PRETTY_NAME"))"
        said="$(QT_QPA_PLATFORM=offscreen "$APPIMAGE" --appimage-extract-and-run --version)" \
            || die "the AppImage does not run here."
        [ "$said" = "just a... GRAPHICartist $VERSION" ] \
            || die "the AppImage says \"$said\" on this machine."
        log "  $said"
    fi
fi

# What the artifacts are and where they came from. Written beside them because
# a .deb and an AppImage in a directory say nothing about which commit, which
# distribution or which glibc, and all three decide whether a bug report means
# anything.
if [ -n "$DEB$APPIMAGE" ]; then
    {
        echo "just a... GRAPHICartist $VERSION"
        echo
        echo "built    $(date -u +%Y-%m-%dT%H:%M:%SZ)"
        echo "commit   $GIT_HEAD ($GIT_STATE)"
        echo "image    $IMAGE — $(docker run --rm "$IMAGE" bash -c '. /etc/os-release; echo "$PRETTY_NAME, glibc $(getconf GNU_LIBC_VERSION | cut -d" " -f2), Qt $(qmake6 -query QT_VERSION)"')"
        echo
        echo "The .deb takes Qt from the distribution; apt refuses the install"
        echo "without it. The AppImage carries Qt and needs that glibc or newer."
        echo
        ( cd "$OUT" && sha256sum graphicartist_*.deb just-a-graphicartist-*.AppImage 2>/dev/null )
    } > "$OUT/build-info.txt"
    ( cd "$OUT" && sha256sum graphicartist_*.deb just-a-graphicartist-*.AppImage \
        2>/dev/null > SHA256SUMS ) || true
    log "artifacts in $OUT"
    ( cd "$OUT" && ls -lh )
fi
