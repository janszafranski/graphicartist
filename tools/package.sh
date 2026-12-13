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
#   CMAKE_BUILD_PARALLEL_LEVEL=N     how many compilers at once inside the
#                                    container. Default 2 — the machine this
#                                    runs on is memory-bound, not CPU-bound.
#                                    A build machine with nothing else on it
#                                    can raise it, and is right to.
#   GRAPHICARTIST_BUILD_CPUSET=LIST  which of this machine's cores the build
#                                    container may run on. Default 0,1, or
#                                    0-(N-1) when CMAKE_BUILD_PARALLEL_LEVEL=N,
#                                    so the count and the placement agree. Set
#                                    it empty to not confine the build at all:
#                                    right on a build machine, wrong on a
#                                    desktop somebody else is using.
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

# ---------------------------------------------------------------------------
# One build at a time on this machine — the compile inside the container very
# much included.
#
# The compile happens in `docker run` below, and that is exactly why this is
# here rather than left to the caller. The machine-wide build lock is a path on
# the *host*; a container has its own filesystem, so a build inside one never
# opens that path and queues behind nobody. That is JAN-521, where a container
# compiling at `--parallel 8` took the build box to load 30 with the lock file
# untouched — and this script was the remaining way in, because it issues its
# own `docker run` instead of going through the capacity skill's
# `guarded-build.sh --docker`, so the wrapper never saw it at all (JAN-545).
#
# Taking the lock here rather than documenting "always wrap tools/package.sh"
# is the whole point: a convention that has to be remembered is precisely what
# failed on JAN-521, and a release cut is a thing somebody does by hand on a
# machine already busy with something else.
#
# Same path as tools/run-app.sh and as guarded-build.sh, so a release cut, an
# ordinary build and a build in another repository all queue behind each other.
# The limit being rationed is this machine's memory, not any one build tree.
#
# Only the build `docker run` is locked. The smoke tests and the os-release
# probe further down also start containers, and neither compiles anything, so
# neither takes it.
# ---------------------------------------------------------------------------
lock_file=${PAPERCLIP_BUILD_LOCK:-/var/tmp/paperclip-build.lock}
lock_info="$lock_file.info"
lock_wait=${GRAPHICARTIST_BUILD_LOCK_WAIT-1800}
lock_held=0

# Who to name to the next caller. A Paperclip run id is worth more than a pid,
# because a pid belongs to a process nobody is watching.
lock_identity() {
    local who="pid $$ on $(uname -n), tools/package.sh"
    if [ -n "${PAPERCLIP_RUN_ID-}" ]; then who="$who, run $PAPERCLIP_RUN_ID"; fi
    if [ -n "${PAPERCLIP_TASK_ID-}" ]; then who="$who, issue $PAPERCLIP_TASK_ID"; fi
    printf '%s (started %s)\n' "$who" "$(date -Is)"
}

# The holder writes this file, so read it rather than guess. Its mtime is how
# long they have had the lock, and it is written by rename so a reader never
# sees it half-built.
lock_holder() {
    local info age
    info=$(cat "$lock_info" 2>/dev/null) || info=""
    [ -n "$info" ] || { printf 'another process'; return; }
    age=$(( $(date +%s) - $(stat -c %Y "$lock_info" 2>/dev/null || date +%s) ))
    printf '%s — %dm%02ds ago' "$info" $((age / 60)) $((age % 60))
}

# A caller who already holds this lock must not queue behind itself.
# `guarded-build.sh --cmd tools/package.sh` is the obvious thing for an agent
# to type, and without this it would hang: our `exec 9>` opens a second
# description of a file the parent still holds, so flock blocks for the full
# wait and then gives up. The holder says so in the environment instead — the
# same handshake tools/run-app.sh honours.
take_build_lock() {
    if [ "${PAPERCLIP_BUILD_LOCK_HELD-}" = 1 ]; then
        warn "build lock $lock_file is already held by our caller; not taking it again."
        return 0
    fi
    exec 9>"$lock_file"
    if ! flock -n 9; then
        warn "build lock $lock_file is held by $(lock_holder)"
        if [ "$lock_wait" = 0 ]; then
            warn "not waiting (GRAPHICARTIST_BUILD_LOCK_WAIT=0)."
            exit 75
        fi
        warn "waiting up to ${lock_wait}s for it to finish..."
        if ! flock -w "$lock_wait" 9; then
            warn "waited ${lock_wait}s and it is still held by $(lock_holder)."
            warn "  If that holder were gone the lock would have gone with it, so it"
            warn "  is still building. Wait, or cut the release when it is done."
            exit 75
        fi
    fi
    lock_held=1
    lock_identity > "$lock_info.$$" && mv -f "$lock_info.$$" "$lock_info"
    log "build lock held — $lock_file"
}

release_build_lock() {
    [ "$lock_held" = 1 ] || return 0
    lock_held=0
    rm -f "$lock_info"
    exec 9>&-
}

# The kernel releases the lock whatever happens to us. This is only so the next
# caller is not told about a holder that has already died.
lock_cleanup() {
    rm -f "$lock_info.$$"
    if [ "$lock_held" = 1 ]; then rm -f "$lock_info"; fi
}
trap lock_cleanup EXIT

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
        -h|--help) sed -n '2,27p' "${BASH_SOURCE[0]}"; exit 0 ;;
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

# A container inherits none of this shell's environment, so a parallelism
# choice has to be handed across the boundary by name. build.sh defaults to 2
# on its own, so the ordinary case needs nothing here; this is how a caller who
# has picked a different number gets it honoured inside — `guarded-build.sh
# --cmd` exports 2, and a dedicated build machine might want rather more.
BUILD_ENV=()
if [ -n "${CMAKE_BUILD_PARALLEL_LEVEL-}" ]; then
    BUILD_ENV=( -e "CMAKE_BUILD_PARALLEL_LEVEL=$CMAKE_BUILD_PARALLEL_LEVEL" )
fi

# ---------------------------------------------------------------------------
# ...and where those compilers run, which is a different question from how many.
# The number above is said by build.sh and honoured; nothing so far decides
# which cores it is said on, so two compilers in the container are free to be
# scheduled across all eight and to compete with whatever else is on the
# machine rather than staying out of its way. The capacity skill's prescription
# for a container build is `--cpuset-cpus=0,1`, which `guarded-build.sh
# --docker` injects — but this script issues its own `docker run`, so the
# wrapper never composes the arguments and it has to say it itself (JAN-558).
#
# Belt and braces rather than a hole: with build.sh saying 2, a missing cpuset
# costs core affinity, not an eight-compiler build.
#
# A cpuset and NOT `--cpus`. Both cap CPU and only one of them is visible from
# inside, so only one of them can cap how many compilers a script in there
# starts. Measured 2026-12-13 on this 8-core box (JAN-545):
#
#   docker run --rm --cpus=2          debian:trixie nproc   8
#   docker run --rm --cpuset-cpus=0,1 debian:trixie nproc   2
#
# `--cpus` is a CFS quota: eight compilers still start, they just share two
# cores' worth of time at unchanged RSS, and the binding limit on this machine
# is memory. Throttling CPU does not reduce RSS. That is what the closed
# PR #14 got wrong (JAN-552).
#
# Unconditional, because the default IS the cap — PR #14's other mistake was
# gating it behind `[ -n "$CMAKE_BUILD_PARALLEL_LEVEL" ]`, which nothing in the
# repo sets before calling this script, so the flag was dead in the only case
# that mattered. Derived from CMAKE_BUILD_PARALLEL_LEVEL where that is set so
# the count and the placement cannot disagree, and clamped to the cores this
# machine actually has, because docker refuses a cpuset naming one it does not.
# ---------------------------------------------------------------------------
cpuset_default=0,1
case "${CMAKE_BUILD_PARALLEL_LEVEL-}" in
    ''|0|*[!0-9]*) ;;
    *)
        jobs_cores=$CMAKE_BUILD_PARALLEL_LEVEL
        host_cores=$(nproc)
        if [ "$jobs_cores" -gt "$host_cores" ]; then jobs_cores=$host_cores; fi
        if [ "$jobs_cores" = 1 ]; then cpuset_default=0; else cpuset_default="0-$((jobs_cores - 1))"; fi
        ;;
esac
BUILD_CPUSET=${GRAPHICARTIST_BUILD_CPUSET-$cpuset_default}
CPU_ARGS=()
if [ -n "$BUILD_CPUSET" ]; then
    CPU_ARGS=( --cpuset-cpus="$BUILD_CPUSET" )
else
    warn "GRAPHICARTIST_BUILD_CPUSET is empty: the build container is not confined to any cores."
fi

if [ "${#TARGETS[@]}" -gt 0 ]; then
    take_build_lock
    log "building: ${TARGETS[*]} — $VERSION, in $IMAGE${CMAKE_BUILD_PARALLEL_LEVEL:+ at -j$CMAKE_BUILD_PARALLEL_LEVEL}${BUILD_CPUSET:+ on cpus $BUILD_CPUSET}"
    rm -f "$OUT"/graphicartist_*.deb "$OUT"/just-a-graphicartist-*.AppImage
    # 9<&- because the lock belongs to the open file description and children
    # inherit it, so a child outliving us would hold the machine-wide lock with
    # nothing left to kill (JAN-482). The descriptor stops here.
    docker run --rm \
        -v "$SRC:/src:ro" \
        -v "$OUT:/out" \
        -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" \
        "${CPU_ARGS[@]}" \
        "${BUILD_ENV[@]}" \
        "$IMAGE" \
        bash /src/tools/packaging/build.sh "${BUILD_ARGS[@]}" 9<&-
    release_build_lock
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
