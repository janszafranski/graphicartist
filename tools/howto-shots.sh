#!/usr/bin/env bash
# Take How-To's pictures again, from the real window (JAN-1005).
#
#   tools/howto-shots.sh [path/to/graphicartist]
#
# Runs the application offscreen, once in Light and once in Dark, with
# `--howto-shots`, into assets/howto/. Each recipe in src/HowTo.cpp names its
# pictures; the application stages each target (a menu open on its item, a
# tool with its flyout, a Studio panel) and cuts it out. So after a change to
# the window, running this again is the whole of keeping the pictures true —
# and a target the window no longer has stops the run with its name.
#
# Nothing here touches the person's own settings: HOME, the config directory,
# the shared suite theme and the desktop's scheme file all point into a
# throwaway directory, and the window never reaches a screen.
set -euo pipefail

cd "$(dirname "$0")/.."
bin=${1:-app/build/graphicartist}
[[ -x $bin ]] || { echo "no $bin — build it first (tools/run-app.sh --check)" >&2; exit 2; }
bin=$(realpath "$bin")

scratch=$(mktemp -d "${TMPDIR:-/tmp}/howto-shots.XXXXXX")
trap 'rm -rf "$scratch"' EXIT
out=$scratch/out
mkdir -p "$out"

for theme in light dark; do
    HOME=$scratch/home \
    XDG_CONFIG_HOME=$scratch/home/.config \
    GRAPHICARTIST_CONFIG_DIR=$scratch/config-$theme \
    GRAPHICARTIST_RECOVERY_DIR=$scratch/recovery \
    GRAPHICARTIST_PICTURES_DIR=$scratch/pictures \
    GRAPHICARTIST_SUITE_THEME_FILE=$scratch/theme.json \
    JUSTA_SCHEME_FILE=$scratch/no-scheme.json \
    QT_QPA_PLATFORM=offscreen \
    QT_SCALE_FACTOR=1 \
        timeout 300 "$bin" --theme "$theme" --size 1440x900 --howto-shots "$out"
done

mkdir -p assets/howto
rm -f assets/howto/*.png
cp "$out"/*.png assets/howto/
echo "assets/howto/: $(ls assets/howto/*.png | wc -l) pictures"
