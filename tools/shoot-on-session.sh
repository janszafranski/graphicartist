#!/usr/bin/env bash
# shoot-on-session.sh — run the window on Jan's live Hyprland and photograph
# it, without putting anything on a screen he is looking at.
#
#   tools/shoot-on-session.sh <out.png> [--config DIR] [--bin PATH]
#                                       [--class NAME] [--env K=V] [--cases]
#                                       [--output NAME] [--keys SEQ] [-- app args]
#
#   --config DIR   GRAPHICARTIST_CONFIG_DIR for the launched application, so a
#                  fixture layout can be restored without touching the real
#                  workspaces.json. Strongly recommended.
#   --bin PATH     which binary to photograph. Default: the INSTALLED one at
#                  ~/.local/bin/graphicartist — the point of this script is
#                  usually to prove what Jan is actually running, not what the
#                  build tree holds.
#   --class NAME   the Wayland app id to wait for. Default: graphicartist.
#                  `--bin ~/.local/bin/draw --class draw` photographs
#                  DRAWmaster instead, which is how a claim about the two
#                  windows *side by side* gets measured (JAN-311).
#   --env K=V      one more variable for the launched application; repeatable.
#   --cases        also run tst_shell's three placement cases here first.
#   --output NAME  borrow an existing output rather than create one. A created
#                  headless is 1920x1080 and cannot be resized from here, so
#                  this is the only way to photograph at Jan's 3440 x 1440.
#                  A borrowed output is left behind, not removed.
#   --keys SEQ     keys to send to the window, with wtype, after it has settled
#                  and before the shutter. Comma-separated; each item is a
#                  wtype key name (`alt+v`, `Down`, `Escape`). This is the only
#                  way to photograph a MENU rather than a menu bar: a dropped
#                  menu is a grab, so the state has to be driven, and the
#                  binary has no flag that opens one. `--keys alt+v` is
#                  View ▸ open, which is how "the item is on the menu" gets
#                  answered off the installed binary instead of off a unit
#                  test that links the same sources (JAN-610).
#   -- ...         everything after `--` is passed to the application, e.g.
#                  `-- --sample` to photograph a window with a drawing in it.
#
# Why this exists
# ---------------
# `QT_QPA_PLATFORM=offscreen` cannot refuse a window position, so it cannot
# answer "where did this end up on a desktop". JAN-269 is what that cost: a
# detach/re-dock box ticked on a case that could not fail, while on Jan's
# Hyprland the torn-off panel landed wherever the compositor put it. The only
# honest venue for a placement claim is a real compositor, and the only one
# available on this machine is his live session — a nested Hyprland cannot
# start (aquamarine: "Could not take control of session: Device or resource
# busy"), and weston/cage/sway are not installed.
#
# Three things about his session that are not guessable
# -----------------------------------------------------
# 1. An agent run inherits NONE of the session environment: no WAYLAND_DISPLAY,
#    no XDG_RUNTIME_DIR, no HYPRLAND_INSTANCE_SIGNATURE. And
#    /run/user/1000/hypr holds a dozen stale instance directories from earlier
#    boots, so the signature has to be found by asking each socket.
#
# 2. His config is `~/.config-ii/hypr/hyprland.lua` — the LUA parser, not the
#    legacy one. Both of these fail, and the first fails *quietly* if nobody
#    reads the exit code:
#
#        hyprctl keyword monitor ...       -> "keyword can't work with
#                                              non-legacy parsers. Use eval."
#        hyprctl dispatch focusmonitor X   -> "')' expected near 'X'"
#
#    The working form is Lua:  hyprctl dispatch "hl.dsp.focus{monitor='X'}"
#    `hl.dsp` holds focus/exec_cmd/group/window/workspace/... ; there is no
#    `focusmonitor`. This is why an earlier JAN-269 run believed it had moved
#    focus to a virtual output and instead opened test windows on the
#    workspace Jan was using for twelve seconds.
#
# 3. So: focus is READ BACK before anything launches, and the script exits 3
#    rather than open a window on his monitor.
set -euo pipefail

OUT=""
CFG=""
SUITE=""
CLASS="graphicartist"
ENVS=()
USE=""
KEYS=""
APPARGS=()
here="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
# $HOME in an agent run is a sandbox, not /home/jan. JAN-78 is the five
# installers that got this wrong; its answer is this helper, so use it.
# shellcheck source=tools/xdg-session-paths.sh
. "$here/tools/xdg-session-paths.sh"
xdg_session_paths_resolve
BIN="$XDGS_BIN_DIR/graphicartist"
while [ $# -gt 0 ]; do
    case "$1" in
        --config) CFG="$2"; shift 2 ;;
        --bin)    BIN="$2"; shift 2 ;;
        --class)  CLASS="$2"; shift 2 ;;
        --env)    ENVS+=("$2"); shift 2 ;;
        --cases)  SUITE="$here/app/build/tst_shell"; shift ;;
        --output) USE="$2"; shift 2 ;;
        --keys)   KEYS="$2"; shift 2 ;;
        --)       shift; APPARGS=("$@"); break ;;
        -h|--help) sed -n '2,28p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *) OUT="$1"; shift ;;
    esac
done
[ -n "$OUT" ] || { echo "usage: shoot-on-session.sh <out.png> [--config DIR] [--bin PATH] [--class NAME] [--env K=V] [--cases] [--output NAME] [--keys SEQ] [-- app args]" >&2; exit 2; }
[ -x "$BIN" ] || { echo "no such binary: $BIN" >&2; exit 2; }
command -v grim >/dev/null || { echo "grim is not installed; no way to capture the output" >&2; exit 2; }
[ -z "$KEYS" ] || command -v wtype >/dev/null || { echo "wtype is not installed; --keys cannot drive the window" >&2; exit 2; }

export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
export WAYLAND_DISPLAY="${WAYLAND_DISPLAY:-wayland-1}"
unset DISPLAY

if [ -z "${HYPRLAND_INSTANCE_SIGNATURE-}" ]; then
    for s in "$XDG_RUNTIME_DIR"/hypr/*/; do
        sig=$(basename "$s")
        if HYPRLAND_INSTANCE_SIGNATURE=$sig hyprctl -j monitors >/dev/null 2>&1; then
            export HYPRLAND_INSTANCE_SIGNATURE=$sig
            break
        fi
    done
fi
[ -n "${HYPRLAND_INSTANCE_SIGNATURE-}" ] || { echo "no live Hyprland socket answered" >&2; exit 4; }
echo "hyprland instance: $HYPRLAND_INSTANCE_SIGNATURE"

j() { hyprctl -j "$@"; }
pick() { python3 -c "import json,sys;print(json.load(sys.stdin)$1)"; }
lua() { hyprctl dispatch "$1"; }

# The whole of "did I leave his desktop as I found it", in one line.
snapshot() {
    printf 'monitors=%s workspaces=%s clients=%s focus=%s/%s' \
        "$(j monitors   | pick '.__len__()')" \
        "$(j workspaces | pick '.__len__()')" \
        "$(j clients    | pick '.__len__()')" \
        "$(j activeworkspace | pick '["monitor"]')" \
        "$(j activeworkspace | pick '["id"]')"
}

home_mon=$(j activeworkspace | pick '["monitor"]')
home_ws=$(j activeworkspace  | pick '["id"]')
echo "before: $(snapshot)"

# A created headless output is 1920x1080 and there is no way to resize it from
# here: `hyprctl keyword monitor` is the only lever and the Lua parser refuses
# it outright (see above). So a resolution-dependent claim — "the drawing opens
# too small on a 3440 x 1440 monitor", JAN-337 — needs an output that is
# already the right size, and --output names one to borrow instead of making a
# new one. A borrowed output is NOT removed on the way out; it was not ours.
MINE=""
if [ -n "$USE" ]; then
    j monitors | python3 -c "import json,sys;sys.exit(0 if any(m['name']=='$USE' for m in json.load(sys.stdin)) else 1)" \
        || { echo "no such output: $USE" >&2; exit 2; }
    HL="$USE"
else
    hyprctl output create headless >/dev/null
    sleep 1
    HL=$(j monitors | python3 -c 'import json,sys;print([m["name"] for m in json.load(sys.stdin) if m["name"].startswith("HEADLESS")][-1])')
    MINE=$HL
fi
echo "virtual output: $HL ($(j monitors | python3 -c "import json,sys;m=[m for m in json.load(sys.stdin) if m['name']=='$HL'][0];print(f\"{m['width']}x{m['height']} scale {m['scale']}\")"))"

cleanup() {
    [ -n "${APP_PID:-}" ] && kill "$APP_PID" 2>/dev/null || true
    sleep 1
    [ -n "$MINE" ] && hyprctl output remove "$MINE" >/dev/null 2>&1 || true
    sleep 1
    lua "hl.dsp.focus{monitor='$home_mon'}" >/dev/null 2>&1 || true
    lua "hl.dsp.focus{workspace=$home_ws}"  >/dev/null 2>&1 || true
    echo "after:  $(snapshot)"
}
trap cleanup EXIT

lua "hl.dsp.focus{monitor='$HL'}" >/dev/null
sleep 1
mon=$(j activeworkspace | pick '["monitor"]')
echo "readback: focus is $mon"
if [ "$mon" != "$HL" ]; then
    echo "REFUSING TO LAUNCH: focus is on $mon, not the virtual output $HL." >&2
    echo "Nothing was opened on Jan's screen." >&2
    exit 3
fi

if [ -n "$SUITE" ]; then
    echo "=== placement cases under QT_QPA_PLATFORM=wayland, on $HL"
    QT_QPA_PLATFORM=wayland "$SUITE" \
        aPanelFloatsIntoItsOwnWindowAndComesBackWired \
        theDrawingToolbarFloatsOffItsEdgeAndGoesBackToIt \
        threeFloatsAndTheToolbarSurviveARestartWhereTheyWereLeft
fi

echo "=== $BIN${CFG:+, GRAPHICARTIST_CONFIG_DIR=$CFG}"
# The session's HOME and XDG roots, and not the run's. An agent run's $HOME is
# a /tmp sandbox, so without these the window being photographed reads a
# different desktop from the one it is standing on — which is the whole of
# JAN-78 and, for a colour-scheme claim, the difference between a measurement
# and a picture of nothing (JAN-311: "Follow desktop" reads
# $XDG_STATE_HOME/caelestia/scheme.json).
#
# XDG_STATE_HOME is named here and not left to fall out of $HOME. `env` adds to
# the environment rather than replacing it, so a run that happens to set
# XDG_STATE_HOME would keep it — and the sandbox has no caelestia in it, so the
# window would come up on the fallback palette while the script reported a
# scheme measurement. It is unset in the run this was written in, which is
# exactly why it has to be pinned rather than trusted.
env HOME="$XDGS_HOME" \
    XDG_CONFIG_HOME="$XDGS_CONFIG_HOME" \
    XDG_DATA_HOME="$XDGS_DATA_HOME" \
    XDG_STATE_HOME="$XDGS_STATE_HOME" \
    ${CFG:+GRAPHICARTIST_CONFIG_DIR="$CFG"} \
    ${ENVS[@]+"${ENVS[@]}"} \
    QT_QPA_PLATFORM=wayland "$BIN" ${APPARGS[@]+"${APPARGS[@]}"} >/dev/null 2>&1 &
APP_PID=$!
count_clients() {
    j clients | CLASS="$CLASS" python3 -c \
        'import json,os,sys;print(sum(1 for c in json.load(sys.stdin) if c["class"]==os.environ["CLASS"]))'
}
# `[ … ] && break` was the whole of this loop, and on a busy machine — where
# the window takes longer than 30s to appear — the loop ended on a failed test,
# which under `set -e` ends the *script*, after the headless output is created
# and before anything is photographed. It exits 1 having printed nothing about
# why, which reads like the capture silently producing no file. So: a flag, and
# a line saying it gave up.
appeared=0
for _ in $(seq 1 120); do
    sleep 0.5
    if [ "$(count_clients)" -ge 1 ]; then appeared=1; break; fi
done
[ "$appeared" = 1 ] || echo "warning: no window of class $CLASS in 60s — photographing anyway" >&2
sleep 4
# The count is the assertion JAN-269 is about: floats live INSIDE the window,
# so four of them still means one toplevel, not five.
echo "toplevels of class $CLASS: $(count_clients)"
# A menu is a grab on the window that owns it, not a toplevel of its own, so
# the count above is still 1 with one dropped open and --keys does not disturb
# that assertion. Focus is already on this window — it is the only client on a
# headless output we just made — but say so rather than assume it, because a
# keystroke that lands somewhere else is indistinguishable from an item that is
# not on the menu, and that is the mistake this option exists to avoid.
if [ -n "$KEYS" ]; then
    focused=$(j activewindow | pick '.get("class","")')
    [ "$focused" = "$CLASS" ] || { echo "REFUSING TO TYPE: focus is on '$focused', not $CLASS." >&2; exit 3; }
    IFS=',' read -r -a keyseq <<< "$KEYS"
    for k in "${keyseq[@]}"; do
        # alt+v -> press alt, key v, release alt. wtype needs -M before and -m
        # after: without the -m the modifier stays down for the next item in the
        # sequence, and `alt+v,Down` then arrows with alt held.
        IFS='+' read -r -a parts <<< "$k"
        key="${parts[-1]}"
        mods=("${parts[@]:0:${#parts[@]}-1}")
        args=()
        for m in ${mods[@]+"${mods[@]}"}; do args+=(-M "$m"); done
        args+=(-k "$key")
        for m in ${mods[@]+"${mods[@]}"}; do args+=(-m "$m"); done
        echo "key: $k"
        wtype "${args[@]}"
        sleep 1
    done
    sleep 1
fi
grim -o "$HL" "$OUT"
echo "wrote $OUT"
