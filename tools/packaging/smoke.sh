#!/usr/bin/env bash
# Runs INSIDE a BARE debian:trixie — not the build image. Called by
# tools/package.sh --smoke.
#
#   smoke.sh deb      /out/graphicartist_2.612-01_amd64.deb      2.612-01
#   smoke.sh appimage /out/just-a-...-2.612-01-x86_64.AppImage   2.612-01
#
# The failure this exists to catch is a package that installs and then cannot
# open a window, so "installed" is not the pass condition. The pass condition
# is that the program reports the version on the tin AND renders its own
# window to a PNG — `--screenshot` builds the real MainWindow, shows it, waits
# one turn of the event loop and grabs it, and QApplication aborts outright
# when it has no platform plugin. An exit code of 0 and a PNG with pixels in
# it is therefore the whole of "it opens".
#
# A bare image and not the build image, because the build image has Qt
# installed and would pass either artifact for the wrong reason.
set -euo pipefail

KIND="${1:?deb|appimage}"
ARTIFACT="${2:?path to the artifact}"
VERSION="${3:?the version on the tin}"

log()  { printf '\033[1;36m>>\033[0m %s\n' "$*"; }
pass() { printf '\033[1;32mok\033[0m %s\n' "$*"; }
fail() { printf '\033[1;31mXX\033[0m %s\n' "$*" >&2; exit 1; }

export DEBIAN_FRONTEND=noninteractive
export QT_QPA_PLATFORM=offscreen
# A bare Debian image has no locale, and Qt says so at length on every run.
# This is the value it falls back to anyway.
export LANG=C.UTF-8
# No display and no session bus in here. Without this Qt prints a page of
# warnings that read like failures and are not.
export QT_LOGGING_RULES='qt.qpa.*=false'
WORK=/work
mkdir -p "$WORK"

# A PNG with pixels in it — the magic number, then IHDR's width and height
# read out of the header, then a size floor no blank 1x1 placeholder reaches.
assert_png() { # assert_png <file> <what>
    local f="$1" what="$2" magic w h bytes
    [ -f "$f" ] || fail "$what: $f was not written"
    magic="$(od -An -tx1 -N8 "$f" | tr -d ' \n')"
    [ "$magic" = "89504e470d0a1a0a" ] || fail "$what: $f is not a PNG ($magic)"
    w=$((0x$(od -An -tx1 -j16 -N4 "$f" | tr -d ' \n')))
    h=$((0x$(od -An -tx1 -j20 -N4 "$f" | tr -d ' \n')))
    bytes="$(stat -c%s "$f")"
    [ "$w" -ge 800 ] && [ "$h" -ge 500 ] \
        || fail "$what: the window rendered ${w}x${h}, which is not a window"
    [ "$bytes" -ge 10000 ] \
        || fail "$what: ${w}x${h} in $bytes bytes is a blank frame, not a drawn one"
    pass "$what: rendered its own window, ${w}x${h}, $bytes bytes of PNG"
}

# --version, --report and --screenshot against whatever command line opens the
# application — `graphicartist` for the .deb, the AppImage for the AppImage.
assert_runs() { # assert_runs <what> <command...>
    local what="$1"; shift
    local said
    said="$("$@" --version)" || fail "$what: --version exited non-zero"
    [ "$said" = "just a... GRAPHICartist $VERSION" ] \
        || fail "$what: says \"$said\", the package says \"$VERSION\""
    pass "$what: --version is \"$said\""

    # Every context toolbar, every Studio panel and both docks built once. It
    # is the cheapest thing in the application that touches most of it, and it
    # fails loudly on a resource that did not make it into the binary.
    "$@" --report >"$WORK/report.txt" 2>"$WORK/report.err" \
        || { cat "$WORK/report.err" >&2; fail "$what: --report exited non-zero"; }
    pass "$what: --report — $(head -1 "$WORK/report.txt")"

    rm -f "$WORK/shot.png"
    "$@" --sample --size 1440x900 --screenshot "$WORK/shot.png" \
        >"$WORK/shot.log" 2>&1 \
        || { cat "$WORK/shot.log" >&2; fail "$what: --screenshot exited non-zero"; }
    assert_png "$WORK/shot.png" "$what"
}

case "$KIND" in
deb)
    log "the version in the file name is the version in the package"
    base="$(basename "$ARTIFACT")"
    [ "$base" = "graphicartist_${VERSION}_amd64.deb" ] \
        || fail "the file is called $base, not graphicartist_${VERSION}_amd64.deb"
    pass "$base"

    # The design requirement, asserted rather than assumed: Qt is NOT vendored
    # in this artifact, so on a machine without the Qt 6 runtime dpkg has to
    # refuse the install outright. A package that unpacked happily here and
    # left a binary that exits with a linker error is the failure mode the
    # issue named, and it is only visible if the refusal is tested.
    log "dpkg refuses it on a machine with no Qt"
    if dpkg -i "$ARTIFACT" >"$WORK/dpkg.log" 2>&1; then
        fail "dpkg -i succeeded with no Qt 6 installed — the dependencies are not being declared"
    fi
    grep -qi 'dependency problems\|depends on' "$WORK/dpkg.log" \
        || { cat "$WORK/dpkg.log" >&2; fail "dpkg failed, but not for a missing dependency"; }
    pass "refused: $(grep -i 'depends on' "$WORK/dpkg.log" | head -1 | sed 's/^ *//')"

    log "apt resolves it"
    apt-get update -qq
    # Completes the half-configured install dpkg left above by fetching what
    # it said was missing. This is `apt --fix-broken install` doing the job a
    # user's `apt install ./graphicartist.deb` would do in one step.
    apt-get -y -qq --fix-broken install >"$WORK/apt.log" 2>&1 \
        || { tail -40 "$WORK/apt.log" >&2; fail "apt could not resolve the dependencies"; }
    dpkg -s graphicartist | grep -q '^Status: install ok installed' \
        || fail "the package is still not fully installed"
    pass "installed, $(dpkg-query -W -f='${Installed-Size}' graphicartist) KB on disk"

    log "the files that make it a desktop application, not just a binary"
    for f in /usr/bin/graphicartist \
             /usr/share/applications/graphicartist.desktop \
             /usr/share/icons/hicolor/256x256/apps/graphicartist.png \
             /usr/share/icons/hicolor/scalable/apps/graphicartist.svg \
             /usr/share/mime/packages/graphicartist.xml \
             /usr/share/graphicartist/banner.png \
             /usr/share/graphicartist/VERSION \
             /usr/share/doc/graphicartist/bundled-fonts.txt \
             /usr/share/doc/graphicartist/copyright \
             /usr/share/doc/graphicartist/CHANGELOG.md; do
        [ -e "$f" ] || fail "$f is not in the package"
    done
    pass "all present"
    # The stem install.sh uses, which is the whole of why the two installs can
    # coexist: a per-user entry with this name shadows the packaged one
    # instead of appearing beside it.
    grep -q '^StartupWMClass=graphicartist$' /usr/share/applications/graphicartist.desktop \
        || fail "the entry's StartupWMClass is not the desktop-file stem"
    [ "$(cat /usr/share/graphicartist/VERSION)" = "$VERSION" ] \
        || fail "/usr/share/graphicartist/VERSION disagrees with the package version"
    pass "desktop-file stem and payload VERSION both agree"

    # The two caches a menu actually reads, rebuilt by the triggers of the two
    # packages this one Depends on. Checked because the files landing on disk
    # and the menu knowing about them are different events.
    log "the desktop and MIME caches know about it"
    grep -q 'graphicartist.desktop' /usr/share/applications/mimeinfo.cache \
        || fail "the desktop cache was not rebuilt — the entry is on disk and not in a menu"
    grep -q 'x-graphicartist-drawing' /usr/share/mime/globs2 \
        || fail "the MIME database does not know .jai"
    pass "mimeinfo.cache and globs2 both updated"

    # All dlopened, so no dependency reading off the ELF could have found any
    # of them, and every one fails quietly rather than at install time.
    log "the run-time plugins came with it"
    for p in imageformats/libqtiff.so \
             imageformats/libqwebp.so \
             imageformats/libqsvg.so \
             iconengines/libqsvgicon.so; do
        [ -e "/usr/lib/x86_64-linux-gnu/qt6/plugins/$p" ] || case "$p" in
            *tiff*|*webp*) fail "$p is missing — TIFF/WebP would fail at export time, not install time" ;;
            *svg*)         fail "$p is missing — the window would open with no icon of its own" ;;
        esac
    done
    pass "the TIFF, WebP and SVG codecs and the SVG icon engine are all installed"

    assert_runs "the .deb" graphicartist

    log "it uninstalls"
    dpkg -r graphicartist >/dev/null 2>&1 || fail "dpkg -r failed"
    [ ! -e /usr/bin/graphicartist ] || fail "the binary survived removal"
    pass "removed cleanly"
    ;;

appimage)
    log "the version in the file name is the version in the AppImage"
    base="$(basename "$ARTIFACT")"
    [ "$base" = "just-a-graphicartist-${VERSION}-x86_64.AppImage" ] \
        || fail "the file is called $base, not just-a-graphicartist-${VERSION}-x86_64.AppImage"
    pass "$base"

    cp "$ARTIFACT" "$WORK/app.AppImage"
    chmod +x "$WORK/app.AppImage"
    # No FUSE in a container, and asking for /dev/fuse would make this test
    # need a privilege the thing it is testing does not. AppImage's own
    # fallback unpacks to a temporary directory and runs from there.
    APP=("$WORK/app.AppImage" --appimage-extract-and-run)

    # First, honestly bare. linuxdeploy deliberately does not bundle the
    # handful of libraries that are part of any graphical system (libX11,
    # libGL, libglib, libfontconfig and friends) because bundling them is how
    # an AppImage breaks on the next distribution. A container has none of
    # them, so this attempt is expected to fail — it is run anyway, and its
    # output recorded, so that the list below is measured and not inherited.
    log "bare debian:trixie, nothing installed"
    if "${APP[@]}" --version >"$WORK/bare.log" 2>&1; then
        pass "runs on a bare image with nothing installed at all"
    else
        log "did not run bare, as expected — $(grep -o 'error while loading shared libraries: [^:]*' "$WORK/bare.log" | head -1)"
        # The set any desktop Linux already has. Named one by one rather than
        # pulled in by installing a desktop environment, so the floor this
        # AppImage actually sits on is written down — and read off `ldd` of
        # the binary and every bundled plugin rather than guessed at.
        #
        # None of these is an omission linuxdeploy should have fixed:
        #
        #   * libgl1, libegl1, libopengl0 — the GL dispatch libraries, which
        #     have to be the ones matching the machine's GPU driver. Bundling
        #     them is how an AppImage breaks on somebody else's hardware.
        #   * libharfbuzz0b, libfontconfig1, libfreetype6 — text shaping and
        #     font enumeration, coupled to each other and to the system's font
        #     configuration. On the AppImage excludelist for that reason.
        #   * libice6, libsm6 — X11 session management, pulled in by Qt's xcb
        #     platform plugin.
        #   * libcom-err2 — a transitive dependency of the Kerberos libraries
        #     Qt's network stack links, and blacklisted from bundling (the
        #     build log says so out loud while deploying the AppDir).
        log "installing the graphical base an AppImage is entitled to assume"
        apt-get update -qq
        apt-get install -y -qq --no-install-recommends \
            libfontconfig1 libfreetype6 libharfbuzz0b libglib2.0-0t64 \
            libgl1 libegl1 libopengl0 \
            libx11-6 libxcb1 libxkbcommon0 libice6 libsm6 \
            libdbus-1-3 libcom-err2 \
            fonts-dejavu-core >"$WORK/base.log" 2>&1 \
            || { tail -20 "$WORK/base.log" >&2; fail "could not install the graphical base"; }
        pass "installed"
    fi

    # Nothing Qt was installed above, so if this works the AppImage is
    # carrying its own Qt — which is the one thing it exists to do.
    [ ! -e /usr/lib/x86_64-linux-gnu/libQt6Core.so.6 ] \
        || fail "a system Qt 6 got installed — this test would pass for the wrong reason"
    pass "no system Qt 6 present"

    assert_runs "the AppImage" "${APP[@]}"

    log "what it carries"
    ( cd "$WORK" && ./app.AppImage --appimage-extract >/dev/null )
    ls "$WORK/squashfs-root/usr/lib" | grep -c '^libQt6' \
        | xargs -I{} echo "   {} bundled Qt libraries"
    for f in usr/share/doc/graphicartist/LGPL-3.0.txt \
             usr/share/doc/graphicartist/THIRD-PARTY.md \
             usr/share/doc/graphicartist/bundled-fonts.txt \
             usr/share/applications/graphicartist.desktop; do
        [ -e "$WORK/squashfs-root/$f" ] || fail "$f is not in the AppImage"
    done
    # The same four dlopened plugins the `.deb` has to declare as a dependency
    # are ones this artifact has to carry itself, for the same reasons and
    # with the same silent failures. linuxdeploy chooses where under usr/ they
    # land, so they are searched for rather than named by path.
    for p in libqtiff.so libqwebp.so libqsvg.so libqsvgicon.so; do
        find "$WORK/squashfs-root/usr" -name "$p" | grep -q . \
            || fail "$p is not bundled — it is dlopened, so nothing else would have caught it"
    done
    pass "the TIFF, WebP and SVG codecs and the SVG icon engine are all bundled"
    # LGPL-3.0 §4 wants the libraries replaceable. They are separate shared
    # objects in an extractable image, which is what makes that true here.
    pass "LGPL-3.0 text, THIRD-PARTY.md, the font notice and the entry are all inside"
    ;;

*) fail "unknown kind: $KIND" ;;
esac

log "$KIND: every check passed"
