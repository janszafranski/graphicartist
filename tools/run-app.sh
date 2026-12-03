#!/usr/bin/env bash
# just a... GRAPHICartist — build and run.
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
# The stylesheet's chevrons carry a token colour baked in, so they are rebuilt
# with the tokens rather than left to drift behind a theme change.
node tools/build-chrome-glyphs.mjs >/dev/null
node tools/version.mjs --check >/dev/null
# The product name is one constant and one spelling; the 2026-12-02 rename had
# to find it in a dozen literals, and this is so the next one does not.
node tools/check-app-name.mjs >/dev/null
# The name is half the brand and the banner is the other half, but the banner
# is a copy of artwork kept in another repository, so it drifts without anyone
# editing a line here. The pinned digest catches an edit to our file; it cannot
# catch upstream moving, which is what actually happened on the 2nd and twice on
# the 3rd — so this also compares our copy against the installed suite's, and
# says "upstream not checked" on stderr when there is nothing to compare with.
# A release build can ask the website instead: --upstream.
node tools/check-brand.mjs >/dev/null
# §K: a new Editor mutator has to be in the undo census before it compiles,
# and every modal the window opens has to go through a replaceable seam —
# offscreen, an unrouted one wedges the whole suite instead of failing a case.
node tools/check-undo-coverage.mjs >/dev/null
node tools/check-dialog-seams.mjs >/dev/null
# A widget class with no rule is drawn by the platform style, and a rule for a
# glyph with no image draws nothing at all.
node tools/check-qss-coverage.mjs >/dev/null
# The default theme takes the chrome's colours from the desktop's QPalette.
# That mapping is in docs/DESIGN-TOKENS.md §3.9 and in app/src/Tokens.cpp, and
# a colour is the one thing a diff does not show: this fails when the two stop
# agreeing, or when a new token is in neither §3.9 nor §3.10.
node tools/check-theme.mjs >/dev/null
# Help ▸ User Guide and Quick Start Guide open these, so they are rebuilt from
# docs/guide/ with everything else rather than left to whoever edited the
# Markdown to remember that the application reads the HTML.
node tools/build-guide.mjs >/dev/null
# assets/fonts/ is the one directory where dropping in a file ships somebody
# else's work inside our binary. Each face's licence is read out of its own
# name table, and this fails on one we may not redistribute.
node tools/check-fonts.mjs >/dev/null

cmake -S app -B app/build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo >/dev/null

# Ninja writes its dependency log at the end of a build, so a build that was
# killed part-way through leaves the log truncated. Ninja then recovers by
# discarding everything after the tear — which is most of it — so nothing looks
# up to date and all 132 steps run again. That rebuild gets killed in the same
# place, and the loop closes: every build from then on is a full one. Dropping
# the log costs one full rebuild instead of all of them.
if ninja -C app/build -n 2>&1 | grep -q 'premature end of file'; then
    echo "ninja: dependency log was torn by an interrupted build — resetting it" >&2
    rm -f app/build/.ninja_deps
fi

cmake --build app/build

case "$mode" in
    check)
        QT_QPA_PLATFORM=offscreen ctest --test-dir app/build --output-on-failure
        ;;
    shots)
        mkdir -p "$shots"
        QT_QPA_PLATFORM=offscreen GRAPHICARTIST_SHOT_DIR="$shots" ./app/build/tst_shell
        QT_QPA_PLATFORM=offscreen ./app/build/graphicartist \
            --theme dark --tool node --screenshot "$shots/08-dark-theme.png"
        echo "wrote $(ls -1 "$shots" | wc -l) frames to $shots"
        ;;
    run)
        if [[ -z "${DISPLAY-}" && -z "${WAYLAND_DISPLAY-}" ]]; then
            echo "No display. Qt cannot open a window here." >&2
            echo "Try: tools/run-app.sh --check   or   tools/run-app.sh --shots out/" >&2
            exit 1
        fi
        exec ./app/build/graphicartist "$@"
        ;;
esac
