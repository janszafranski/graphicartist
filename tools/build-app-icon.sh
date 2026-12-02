#!/usr/bin/env bash
# just a... GRAPHICartist — render the application icon.
#
#   tools/build-app-icon.sh            rewrite assets/brand/icon-<size>.png
#   tools/build-app-icon.sh --check    fail if any of them is out of date
#
# assets/brand/icon.svg is the source. The PNGs are committed next to it rather
# than rendered at install time, because install.sh has to work on a machine
# with no renderer on it — the same reason apps/draw ships icon-32..256.png.
# They are therefore a build product in the tree, and --check is what stops
# them drifting behind an edit to the SVG.
#
# hicolor wants PNGs at these five sizes; the SVG goes to hicolor/scalable as
# well, so a scaled panel gets a sharp one.
set -euo pipefail

cd "$(dirname "$0")/.."

SIZES=(32 48 64 128 256)
SRC=assets/brand/icon.svg

CHECK=0
case "${1-}" in
    --check) CHECK=1 ;;
    '') ;;
    *) echo "unknown option: $1" >&2; exit 2 ;;
esac

# rsvg-convert renders what the SVG says. Inkscape and ImageMagick are both
# common enough to be worth falling back to, and both get this drawing right —
# it is four circles, a rect and one quadratic.
render() { # render <size> <out>
    if command -v rsvg-convert >/dev/null 2>&1; then
        rsvg-convert -w "$1" -h "$1" -o "$2" "$SRC"
    elif command -v inkscape >/dev/null 2>&1; then
        inkscape "$SRC" -w "$1" -h "$1" -o "$2" >/dev/null 2>&1
    elif command -v magick >/dev/null 2>&1; then
        magick -background none -density 384 "$SRC" -resize "${1}x${1}" "$2"
    else
        echo "build-app-icon: no SVG renderer (rsvg-convert, inkscape or magick)" >&2
        exit 1
    fi
}

if [ "$CHECK" = 1 ]; then
    work="$(mktemp -d "${TMPDIR:-/tmp}/graphicartist-icon.XXXXXX")"
    trap 'rm -rf "$work"' EXIT
    stale=()
    for size in "${SIZES[@]}"; do
        out="assets/brand/icon-$size.png"
        [ -f "$out" ] || { stale+=("$out is missing"); continue; }
        render "$size" "$work/$size.png"
        cmp -s "$work/$size.png" "$out" || stale+=("$out is not what $SRC renders to")
    done
    if [ "${#stale[@]}" -ne 0 ]; then
        echo "build-app-icon: ${#stale[@]} problem(s)" >&2
        printf '  %s\n' "${stale[@]}" >&2
        echo >&2
        echo "  Run: tools/build-app-icon.sh" >&2
        exit 1
    fi
    echo "build-app-icon: OK — ${#SIZES[@]} PNGs match $SRC"
    exit 0
fi

for size in "${SIZES[@]}"; do
    render "$size" "assets/brand/icon-$size.png"
    echo "  assets/brand/icon-$size.png"
done
