#!/usr/bin/env bash
# just a... GRAPHICartist — build and run.
#
#   tools/run-app.sh                 build if needed, then open the window
#   tools/run-app.sh --theme dark    arguments are passed to the binary
#   tools/run-app.sh --check         build and run the GUI smoke test
#   tools/run-app.sh --shots DIR     drive the app headless and photograph it
#
# On a machine with no display the app cannot open a window at all — Qt aborts.
# --check and --shots render offscreen instead, which is how the build machine
# and the agent run it. --check then repeats the three *placement* cases on the
# real session when there is one, because offscreen has no compositor to refuse
# a window position and so cannot answer the question those cases ask (JAN-269).
# Those three open a window for a moment; nothing else here does.
#
# Four environment variables, all of them for the build:
#
#   CMAKE_BUILD_PARALLEL_LEVEL=1     how many compilers at once (default 2)
#   GRAPHICARTIST_BUILD_LOCK_WAIT=0  do not queue behind another build; exit 75
#   PAPERCLIP_BUILD_LOCK=<path>      the machine-wide build lock to queue on
#   PAPERCLIP_BUILD_TMPDIR=DIR       where the compiler's intermediates go
#
# And one set for us, by a caller that already holds that lock:
# PAPERCLIP_BUILD_LOCK_HELD=1, which stops us queueing behind ourselves.
#
set -euo pipefail

cd "$(dirname "$0")/.."

mode=run
shots=""
case "${1-}" in
    --check) mode=check; shift ;;
    --shots) mode=shots; shots="${2:?--shots needs a directory}"; shift 2 ;;
esac

# ---------------------------------------------------------------------------
# One build at a time.
#
# On 2026-12-03 two agents ran this script against the same app/build inside
# the same minute and the builds interleaved. What it looks like afterwards is
# not a collision: AUTOMOC's stamp said graphicartist_autogen/include/ was up
# to date while the other ninja had just emptied it, so the next build hit
# "fatal error: moc_DocWidgets.cpp: No such file or directory" — which reads
# like a broken Qt install. It cost three runs to find.
#
# A caller cannot avoid this by looking first. Builds here are routinely
# started detached and outlive the run that started them, so "nobody else is
# building" is not something anyone can see. flock can.
#
# The lock covers the generators as well as cmake: they write spec/ui-spec.json,
# spec/tokens.json and assets/chrome/*.svg, which the build then embeds, so a
# second run rewriting them mid-compile is the same class of fault. It is
# released before the application, the test suite or the screenshot run starts —
# those are long, and they do not write to app/build.
#
# One lock for the machine, not one per checkout and not one per repository.
# Give every run its own worktree (JAN-340) and each one gets its own app/build,
# so two ninjas can no longer write one build directory — but nothing then stops
# four of them compiling at once, and that is the other half of what this lock is
# for. A per-tree `app/build.lock` goes quiet at exactly that moment: four
# worktrees are four inodes, and on JAN-381 all four acquired "the" lock
# immediately and compiled together.
#
# `$(git rev-parse --git-common-dir)/graphicartist-build.lock` did serialize this
# repository's worktrees, but the limit it is rationing is this machine's memory,
# not this build tree: a compile here and a PAGEdesigner compile cost the same
# RAM and have to queue behind each other. So the lock is /var/tmp, outside
# every worktree and every repository, and it is the same path the capacity
# skill's guarded-build.sh takes (JAN-384) — a build started either way queues
# behind a build started the other way.
# ---------------------------------------------------------------------------
lock_file=${PAPERCLIP_BUILD_LOCK:-/var/tmp/paperclip-build.lock}
lock_info="$lock_file.info"
lock_wait=${GRAPHICARTIST_BUILD_LOCK_WAIT-1800}
lock_held=0

# Who to name to the next caller. A Paperclip run id is worth more than a pid
# here, because the pid belongs to a detached process nobody is watching.
lock_identity() {
    local who="pid $$ on $(uname -n)"
    if [[ -n ${PAPERCLIP_RUN_ID-} ]]; then who+=", run ${PAPERCLIP_RUN_ID}"; fi
    if [[ -n ${PAPERCLIP_TASK_ID-} ]]; then who+=", issue ${PAPERCLIP_TASK_ID}"; fi
    printf '%s (started %s)\n' "$who" "$(date -Is)"
}

# The holder writes this file, so read it rather than guess. The file's own
# mtime is how long they have had the lock — no timestamp to parse, and it is
# written by rename so a reader never sees it half-built.
lock_holder() {
    local info age
    info=$(cat "$lock_info" 2>/dev/null) || info=""
    [[ -n $info ]] || { printf 'another process'; return; }
    age=$(( $(date +%s) - $(stat -c %Y "$lock_info" 2>/dev/null || date +%s) ))
    printf '%s — %dm%02ds ago' "$info" $((age / 60)) $((age % 60))
}

# A caller that already holds this lock must not queue behind itself. The lock
# is machine-wide now, so `guarded-build.sh --cmd tools/run-app.sh --check` is
# the obvious thing for an agent to type, and it would hang: the child's own
# `exec 9>` opens a second description of the same file, the parent still holds
# the first, and flock blocks for the full 1800s before exiting 75. The holder
# says so in the environment instead.
take_build_lock() {
    if [[ ${PAPERCLIP_BUILD_LOCK_HELD-} == 1 ]]; then
        echo "build lock $lock_file is already held by our caller; not taking it again." >&2
        return 0
    fi
    exec 9>"$lock_file"
    if ! flock -n 9; then
        echo "build lock $lock_file is held by $(lock_holder)" >&2
        if [[ $lock_wait == 0 ]]; then
            echo "not waiting (GRAPHICARTIST_BUILD_LOCK_WAIT=0)." >&2
            exit 75
        fi
        echo "waiting up to ${lock_wait}s for it to finish..." >&2
        if ! flock -w "$lock_wait" 9; then
            echo "waited ${lock_wait}s and it is still held by $(lock_holder)." >&2
            echo "If that holder is gone the lock would have been released with it," >&2
            echo "so it is still building. Wait, or build elsewhere with -B." >&2
            exit 75
        fi
    fi
    lock_held=1
    lock_identity > "$lock_info.$$" && mv -f "$lock_info.$$" "$lock_info"
}

release_build_lock() {
    (( lock_held )) || return 0
    lock_held=0
    rm -f "$lock_info"
    exec 9>&-
}

# The lock itself is released by the kernel whatever happens to us; this is
# only so the next caller is not told about a holder that has already died.
lock_cleanup() {
    rm -f "$lock_info.$$"
    if (( lock_held )); then rm -f "$lock_info"; fi
}
trap lock_cleanup EXIT

# ---------------------------------------------------------------------------
# A bounded build, and a death that says what killed it.
#
# `cmake --build` with no -j runs one compiler per core — eight cc1plus on Qt
# translation units at -O2 -g here, which peaked at 2.2G and got the whole
# build SIGTERMed by systemd-oomd on a 15G machine with its zram swap already
# 60% full.
#
# Two, not four, and `nproc` does not come into it. This box is memory-bound,
# not CPU-bound: one cc1plus translation unit was measured at 998 MB, and the
# machine budget is ~7.4 GB shared by every agent run, the server and Postgres
# (JAN-376). Cores you cannot feed are not throughput. Anyone who knows better
# can still say so through CMAKE_BUILD_PARALLEL_LEVEL, which is also what cmake
# itself reads.
# ---------------------------------------------------------------------------
jobs=${CMAKE_BUILD_PARALLEL_LEVEL:-2}
export CMAKE_BUILD_PARALLEL_LEVEL="$jobs"

# ---------------------------------------------------------------------------
# Intermediates that outlive the run, for the same reason the lock lives
# outside the tree: the default TMPDIR is run-scoped and the build is not.
#
# In a Paperclip agent run TMPDIR points inside the run's scratch directory,
# which Paperclip deletes when the run ends. A build here is routinely started
# detached and takes longer than that, so gcc writes an assembler intermediate
# into TMPDIR, the run ends, the directory goes, and `as` then fails to read a
# file that is no longer there. What surfaces is
#
#   FAILED: .../MainWindowObjects.cpp.o
#   /tmp/paperclip-run-jan-308-af212218-188-TtRdws/ccduw50m.s: Assembler messages:
#   Error: can't open .../ccduw50m.s for reading: No such file or directory
#
# naming a source file with nothing wrong with it and no line number, because
# the fault is not in the code. Do not go looking for it there (JAN-308/399).
#
# /var/tmp, not /tmp, and not merely for the lifetime: /tmp here is a 7.8 GB
# tmpfs, so intermediates written to it sit in the same RAM the -j cap above
# exists to protect. /var/tmp is on disk with ~186 GB free.
#
# Set unconditionally, including when the capacity skill's guarded-build.sh
# already exported it to us: both default to this same directory, so there is
# nothing to detect and no second value to pick between.
# ---------------------------------------------------------------------------
build_tmp=${PAPERCLIP_BUILD_TMPDIR:-/var/tmp/paperclip-build-tmp}
if ! mkdir -p "$build_tmp"; then
    echo "cannot create build tmpdir $build_tmp" >&2
    echo "Refusing to compile into a TMPDIR that is deleted at run end." >&2
    echo "Point PAPERCLIP_BUILD_TMPDIR somewhere writable and durable." >&2
    exit 1
fi
export TMPDIR="$build_tmp" TMP="$build_tmp" TEMP="$build_tmp"

# Run-end deletion was also what cleaned up after a killed compile. The
# directory is durable now, so prune it here instead. A day is far longer than
# any build on this machine, so this never takes a live build's files.
find "$build_tmp" -maxdepth 1 -type f -mtime +1 -delete 2>/dev/null || true

mem_read() {
    mem_avail=$(awk '/^MemAvailable:/ {print int($2 / 1024)}' /proc/meminfo)
    swap_total=$(awk '/^SwapTotal:/ {print int($2 / 1024)}' /proc/meminfo)
    swap_used=$(( swap_total - $(awk '/^SwapFree:/ {print int($2 / 1024)}' /proc/meminfo) ))
}

mem_summary() {
    mem_read
    printf '%s MiB available' "$mem_avail"
    if (( swap_total > 0 )); then
        printf ', %s of %s MiB swap in use' "$swap_used" "$swap_total"
    fi
}

# Both of these read the journal without privileges, which is the only way to
# tell "somebody killed this" from "I was killed for using memory". Finding
# nothing is the normal case and is not an error, hence the || true: without it
# errexit kills the diagnosis half-written, which is worse than no diagnosis.
oomd_evidence() {
    {   journalctl -t systemd-oomd --since "-15min" --no-pager 2>/dev/null |
            grep -i 'for killing' | tail -3
        journalctl -k --since "-15min" --no-pager 2>/dev/null |
            grep -i 'Out of memory: Killed process' | tail -3
    } || true
}

# True when the journal has something, and it prints what it found.
report_memory_kill() {
    local evidence
    evidence=$(oomd_evidence)
    [[ -n $evidence ]] || return 1
    echo >&2
    echo "The journal recorded a memory kill in the last 15 minutes:" >&2
    printf '%s\n' "$evidence" | sed 's/^/    /' >&2
}

memory_advice() {
    echo >&2
    echo "Memory now: $(mem_summary). This build ran with -j$jobs." >&2
    echo "To take oomd out of the loop, use fewer compilers or a cgroup it will" >&2
    echo "not choose:" >&2
    echo "    CMAKE_BUILD_PARALLEL_LEVEL=1 tools/run-app.sh ..." >&2
    echo "    systemd-run --user --scope -p MemoryHigh=6G -p ManagedOOMPreference=avoid \\" >&2
    echo "        tools/run-app.sh ..." >&2
    echo "(systemd-run needs XDG_RUNTIME_DIR and the session bus — see" >&2
    echo "tools/xdg-session-paths.sh if you are running detached.)" >&2
}

# oomd aims at a cgroup, not at a process, so when it fires the signal arrives
# here as well as at ninja. Without a trap bash dies without running the EXIT
# trap, which leaves the lock's .info file naming a process that no longer
# exists — and leaves the run with no record of what killed it.
on_signal() { # on_signal <name> <number>
    trap - "$1"
    echo >&2
    echo "tools/run-app.sh itself was killed by SIG$1." >&2
    if report_memory_kill; then memory_advice; fi
    exit $(( 128 + $2 ))
}
trap 'on_signal TERM 15' TERM
trap 'on_signal INT 2' INT
trap 'on_signal HUP 1' HUP

# Called with cmake's status after a failed build. An ordinary compile error
# needs nothing from us — the compiler already said it. A signal does, because
# the message ninja leaves behind is actively misleading.
explain_build_death() {
    local status=$1 sig name evidence suspect=0
    if (( status == 130 )); then
        suspect=1
        echo >&2
        echo "The build stopped on a signal (exit 130)." >&2
        echo "ninja prints \"interrupted by user\" and exits 130 for SIGTERM exactly as" >&2
        echo "it does for SIGINT, so that line is not evidence that a human, or the" >&2
        echo "harness, stopped this. On this machine the usual sender is systemd-oomd." >&2
    elif (( status > 128 )); then
        suspect=1
        sig=$(( status - 128 ))
        name=$(kill -l "$sig" 2>/dev/null) || name="signal $sig"
        echo >&2
        echo "The build was killed by SIG$name (exit $status)." >&2
    fi

    if report_memory_kill; then suspect=1; fi

    (( suspect )) || return 0
    memory_advice
    echo "A killed build also tears .ninja_deps; the next run resets it and says so." >&2
}

take_build_lock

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
# Chapter A's keyboard box: a key specified in docs/UI-SPEC.md §3.1 or §5.1 and
# bound by nothing fails here, and so does one bound in app/src/Shortcuts.cpp
# that no table in the spec asks for. It also compares §4's toolbar tips
# against the keys the menu items behind them carry, which is where two claims
# about one key had already drifted apart.
node tools/check-shortcut-parity.mjs >/dev/null
# A widget class with no rule is drawn by the platform style, and a rule for a
# glyph with no image draws nothing at all.
node tools/check-qss-coverage.mjs >/dev/null
# A tick in docs/FEATURE-PARITY.md is half the job: the board's phase card has
# to move too, or the board goes on saying the project is a tenth done while
# the doc counts two thirds — which is exactly what JAN-255 found, twice, in
# front of Jan. This fails when the two disagree and prints the card to edit.
node tools/phase-status.mjs --check >/dev/null
# The default theme takes the chrome's colours from the desktop's QPalette.
# That mapping is in docs/DESIGN-TOKENS.md §3.9 and in app/src/Tokens.cpp, and
# a colour is the one thing a diff does not show: this fails when the two stop
# agreeing, or when a new token is in neither §3.9 nor §3.10.
node tools/check-theme.mjs >/dev/null
# The radius and scroll-bar metrics are spec/shared-metrics.json's, one table
# this build shares with PAGEdesigner and the Python suite (JAN-871). A control
# was 6 in the suite, 3 in PAGEdesigner and 4 here with all three guards green,
# which is why the numbers now live in one file and this reads them from it.
node tools/check-metrics.mjs >/dev/null
# The glass table is PAGEdesigner's, value for value (JAN-1137): Jan chose the
# look there and asked for the same glass here. Against the sibling checkout
# when there is one, which is the half that catches the two drifting apart.
# Beside this checkout as it was reached ($PWD, not `..`: the clone under
# ~/src is a symlink, and `..` would be the directory it points into), or
# PAGEDESIGNER_DIR.
pd_dir="${PAGEDESIGNER_DIR:-${PWD%/*}/pagedesigner}"
if [ -f "$pd_dir/spec/tokens.json" ]; then
    node tools/check-glass.mjs --pd "$pd_dir" >/dev/null
else
    node tools/check-glass.mjs >/dev/null
fi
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
#
# grep -c, not grep -q: -q closes the pipe at its first match, ninja dies of
# SIGPIPE, and under `set -o pipefail` the pipeline then reports 141 — so this
# condition was false every time and the reset had never once run. The tell was
# "premature end of file; recovering" printed by the build immediately after a
# check that claimed to have handled it.
if ninja -C app/build -n 2>&1 | grep -c 'premature end of file' >/dev/null; then
    echo "ninja: dependency log was torn by an interrupted build — resetting it" >&2
    rm -f app/build/.ninja_deps
fi

mem_read
if (( mem_avail < 2048 || (swap_total > 0 && swap_used * 100 / swap_total > 75) )); then
    echo "note: memory is tight — $(mem_summary). Building with -j$jobs." >&2
fi

set +e
cmake --build app/build -j "$jobs"
build_status=$?
set -e
if (( build_status != 0 )); then
    explain_build_death "$build_status"
    exit "$build_status"
fi

release_build_lock

# ---------------------------------------------------------------------------
# What is on the machine, now that this build has moved on from it.
#
# `install.sh --check` has answered this since it was written and nothing has
# ever run it. There is no caller anywhere in the tree — no workflow, no hook,
# no script, no line of documentation that asks for it — so the only way the
# question got asked was a person remembering to type it, and the measurement
# that closes JAN-243 is what that cost: `~/.local/bin/graphicartist` went 19
# hours and 22 commits behind, through the radius vocabulary of JAN-871, while
# every guard in this script stayed green. A button was 6px round in eight of
# the suite's applications and 4px in the ninth on Jan's own desktop, and the
# pill the whole of JAN-204 came from could not be drawn at all.
#
# This is the caller. Here and not in a workflow, because the question is about
# this machine's ~/.local and a runner does not have one; here and not in a
# hook, because a commit is not an install and the moment that matters is this
# one — a fresh binary exists and the installed one has just become old.
#
# A warning and not a failure. Not installing is a legitimate state: most runs
# of this script are a build and a test suite with no intention of touching
# Jan's menu, and a red gate on that would be a red gate nobody could clear
# without installing, which is worse than the drift. What it buys is that the
# drift stops being invisible.
#
# Silent when the install is current, for the reason install-source-guard.sh
# gives: a line of reassurance on every build is a line people stop reading.
#
# Truncated, rather than reproduced whole. On a machine with no install at all
# --check is right about every file it names and that is thirteen of them, and
# thirteen lines after every build is the shape of warning that teaches people
# to scroll past this one. The count is kept so nothing is hidden.
report_install_drift() {
    local findings lines
    # The left-hand side of `&&`, so a non-zero --check does not trip errexit
    # and the success case needs no status variable at all.
    findings="$(./install.sh --check 2>&1)" && return 0
    lines=$(printf '%s\n' "$findings" | grep -c .)

    echo >&2
    echo "!! The installed graphicartist is not this build:" >&2
    printf '%s\n' "$findings" | head -8 | sed 's/^/   /' >&2
    (( lines > 8 )) && echo "   ...and $(( lines - 8 )) more line(s) — ./install.sh --check" >&2
    echo >&2
    echo "   ./install.sh   puts this build in the menu and on the PATH" >&2
    return 0
}
# `|| true` on top of that: --check runs the installed binary and builds a
# reference install of its own, and neither is this script's business to die
# of. A build that compiled is a build that compiled.
report_install_drift || true

# The three cases that are about *where a widget is on a desktop*, which is the
# one question `offscreen` cannot be asked: with no compositor, `move()` and
# `setGeometry()` always appear to work. JAN-269 is what that cost — a
# detach/re-dock box in docs/FEATURE-PARITY.md ticked on a case that could not
# fail, while on Jan's Hyprland the torn-off panel landed wherever the
# compositor put it and its title bar moved nothing at all.
compositor_cases=(
    aPanelFloatsIntoItsOwnWindowAndComesBackWired
    theDrawingToolbarFloatsOffItsEdgeAndGoesBackToIt
    threeFloatsAndTheToolbarSurviveARestartWhereTheyWereLeft
)

case "$mode" in
    check)
        # Both stages run, and the exit code is the worse of the two. The
        # placement stage must not be skipped because some unrelated case is
        # red — a skipped stage is how a parity box gets ticked on no evidence,
        # which is the whole of JAN-269.
        set +e
        QT_QPA_PLATFORM=offscreen ctest --test-dir app/build --output-on-failure
        offscreen_status=$?
        set -e
        # Then the same cases again on the real session, which can refuse a
        # placement. They open windows for a moment;
        # `env -u WAYLAND_DISPLAY -u DISPLAY` in front of this script skips the
        # second run and says so.
        placement_status=0
        if [[ -n "${WAYLAND_DISPLAY-}" ]]; then
            echo "re-running ${#compositor_cases[@]} placement cases under QT_QPA_PLATFORM=wayland" >&2
            QT_QPA_PLATFORM=wayland ./app/build/tst_shell "${compositor_cases[@]}" || placement_status=$?
        elif [[ -n "${DISPLAY-}" ]]; then
            echo "re-running ${#compositor_cases[@]} placement cases under QT_QPA_PLATFORM=xcb" >&2
            QT_QPA_PLATFORM=xcb ./app/build/tst_shell "${compositor_cases[@]}" || placement_status=$?
        else
            echo "note: no display here, so the ${#compositor_cases[@]} placement cases ran" >&2
            echo "      offscreen only — FEATURE-PARITY's detach/float box is not" >&2
            echo "      evidenced by this run. Run --check on a session to tick it." >&2
        fi
        if (( offscreen_status != 0 || placement_status != 0 )); then
            if (( offscreen_status != 0 )); then
                echo "the offscreen suite failed" >&2
            fi
            if (( placement_status != 0 )); then
                echo "the placement cases failed on this session" >&2
            fi
            exit 1
        fi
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
