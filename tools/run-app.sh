#!/usr/bin/env bash
# just a... ILLUSTRATION — build and run.
#
#   tools/run-app.sh                 build if needed, then open the window
#   tools/run-app.sh --theme dark    arguments are passed to the binary
#   tools/run-app.sh --check         build and run the GUI smoke test, no window
#   tools/run-app.sh --shots DIR     drive the app headless and photograph it
#
# On a machine with no display the app cannot open a window at all — Qt aborts.
# --check and --shots render offscreen instead, which is how the build machine
# and the agent run it.
set -euo pipefail

cd "$(dirname "$0")/.."

mode=run
shots=""
case "${1-}" in
    --check) mode=check; shift ;;
    --shots) mode=shots; shots="${2:?--shots needs a directory}"; shift 2 ;;
esac

# The window is generated from the spec, so the spec builds first.
node tools/build-ui-spec.mjs >/dev/null
node tools/build-tokens.mjs >/dev/null
node tools/version.mjs --check >/dev/null

cmake -S app -B app/build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo >/dev/null
cmake --build app/build

case "$mode" in
    check)
        QT_QPA_PLATFORM=offscreen ctest --test-dir app/build --output-on-failure
        ;;
    shots)
        mkdir -p "$shots"
        QT_QPA_PLATFORM=offscreen ILLUSTRATION_SHOT_DIR="$shots" ./app/build/tst_shell
        QT_QPA_PLATFORM=offscreen ./app/build/illustration \
            --theme dark --tool node --screenshot "$shots/08-dark-theme.png"
        echo "wrote $(ls -1 "$shots" | wc -l) frames to $shots"
        ;;
    run)
        if [[ -z "${DISPLAY-}" && -z "${WAYLAND_DISPLAY-}" ]]; then
            echo "No display. Qt cannot open a window here." >&2
            echo "Try: tools/run-app.sh --check   or   tools/run-app.sh --shots out/" >&2
            exit 1
        fi
        exec ./app/build/illustration "$@"
        ;;
esac
