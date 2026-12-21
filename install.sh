#!/usr/bin/env bash
# install.sh — just a... GRAPHICartist (Qt/C++) into ~/.local. No root.
#
#   ./install.sh                install or upgrade, as "just a... GRAPHICartist (Qt preview)"
#   ./install.sh --replace-draw install under the plain name and take the menu
#                               entry over from the Python build
#   ./install.sh --restore-draw put the Python build's menu entry back
#   ./install.sh --check        report whether the install matches this checkout,
#                               whether it is where your session will find it,
#                               and whether this checkout is worth matching —
#                               that app/build was compiled from it, with a
#                               note when the tree is behind `main`.
#                               tools/run-app.sh runs this after every build,
#                               which is what JAN-243 was about: the check was
#                               right and nothing ever asked it.
#   ./install.sh --where        print the destinations and where each came from
#   ./install.sh --force        install even when main holds commits this tree
#                               does not — a one-off, and recorded as one
#   ./install.sh --uninstall    remove everything this script installs
#
# Build first — this installs app/build/graphicartist, it does not compile it,
# and since JAN-243 it refuses to install one that is older than the files it
# is built from rather than stamping this commit onto bytes that predate it:
#
#   tools/run-app.sh --check
#
# Three things this script is careful about, all of them scars:
#
# The name. "just a... GRAPHICartist" is already in Jan's menu, pointing at the
# Python build in just-a-collection-of-apps. Two entries with one name is worse
# than no entry at all, so by default this one is labelled "(Qt preview)" and
# the Python one is left exactly as it is. --replace-draw is the other answer:
# the plain name here, and the Python entry hidden rather than deleted, so
# --restore-draw can put it back and `draw` still runs from a terminal.
# *When* to run --replace-draw is not a judgement call either: ask
# `node tools/check-rename-gate.mjs`, which reads the chapter of
# docs/FEATURE-PARITY.md that decides whether the window feels finished. It
# opened on 6 Dec 2026 at 12 of 12 and --replace-draw has been run (JAN-164),
# so the plain name is what is installed now and plain ./install.sh is the way
# back rather than the normal course. NOT --restore-draw for that: it only
# un-hides draw.desktop, which Jan asked to be hidden on its own account
# (JAN-252), and it does not touch the label at all.
#
# The destinations. They are resolved from the SESSION's environment, never
# from this shell's — see tools/xdg-session-paths.sh for why that distinction
# is load-bearing, and JAN-78 for the five installers it had already bitten.
#
# The branch. This script replaces the whole application, not just the change
# the branch you are on made to it, so installing from a tree that `main` has
# moved past takes other people's landed work off the machine and says nothing.
# Six worktrees of this repository were live on 5 December when that happened
# to four of the seven Python applications (JAN-368). So the tree is checked
# against `main` before anything is copied, the commit installed is recorded
# beside the payload as `.installed-from`, and --check reads it back:
# tools/install-source-guard.sh is both, and the reasoning.
set -euo pipefail

SRC="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

log() { printf '\033[1;35m::\033[0m %s\n' "$*"; }
warn() { printf '\033[1;33m!!\033[0m %s\n' "$*" >&2; }
die() { printf '\033[1;31mxx\033[0m %s\n' "$*" >&2; exit 1; }

[ "${EUID:-$(id -u)}" -eq 0 ] && die "Run as your normal user, not root."

CHECK=0
WHERE=0
REPLACE=0
RESTORE=0
UNINSTALL=0
for arg in "$@"; do
    case "$arg" in
        --check) CHECK=1 ;;
        --where) WHERE=1 ;;
        --replace-draw) REPLACE=1 ;;
        --restore-draw) RESTORE=1 ;;
        --uninstall) UNINSTALL=1 ;;
        # One escape, shared with the other two code bases and with the
        # `cmake --install` path that has no flags to pass: the flag sets the
        # environment variable the guard actually reads.
        --force) INSTALL_SOURCE_GUARD_FORCE=1 ;;
        # To the end of the header, found rather than counted. `2,42p` was the
        # whole of it when it was written and had since become a cut in the
        # middle of the sentence about the branch; a line number here goes
        # stale every time someone documents a flag.
        -h|--help) sed -n '/^set -euo pipefail/q; 2,$p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *) echo "unknown option: $arg" >&2; exit 2 ;;
    esac
done

# A reference build (--check) runs this same script into a throwaway tree, so
# it must not touch the real menu, the icon cache or the Python build's entry.
REFERENCE="${GRAPHICARTIST_REFERENCE_BUILD:-}"

# shellcheck source=tools/xdg-session-paths.sh
. "$SRC/tools/xdg-session-paths.sh"
# shellcheck source=tools/install-source-guard.sh
. "$SRC/tools/install-source-guard.sh"
xdg_session_paths_resolve

# What this installer copies, which is what "is the tree clean" has to be asked
# of — the whole repository is the wrong scope, and an edit to `README.md`, to
# `mockups/` or to a case in `app/tests` stamped `uncommitted changes` and had
# `--check` report that the installed files "are not necessarily that commit's"
# about files that provably were (JAN-488). The list is in
# app/packaging/installed-paths, shared with the `cmake --install` path; its own
# header is the reasoning.
#
# Absent from a stripped source tree, in which case the guard asks the whole
# tree, which is what it did before this was here.
if [ -r "$SRC/app/packaging/installed-paths" ]; then
    INSTALL_SOURCE_SCOPE="$(sed -e '/^[[:space:]]*#/d' -e '/^[[:space:]]*$/d' \
        "$SRC/app/packaging/installed-paths")"
fi

# QApplication::setDesktopFileName() in app/src/main.cpp says "graphicartist",
# so that is the stem of the entry whether or not the label changes: a
# compositor matches the running window to the file by that name, and a
# mismatch is a window with the wrong icon and its own taskbar group.
ID=graphicartist
BIN="$XDGS_BIN_DIR"
DATA="$XDGS_DATA_HOME/$ID"
APPS="$XDGS_DATA_HOME/applications"
ICONS="$XDGS_DATA_HOME/icons/hicolor"
MIME="$XDGS_DATA_HOME/mime"
DESKTOP="$APPS/$ID.desktop"
# The Python build's entry, which --replace-draw hides and --restore-draw
# shows. Hidden, not deleted: it is another repository's file.
DRAW_DESKTOP="$APPS/draw.desktop"

SIZES=(32 48 64 128 256)
VERSION="$(cat "$SRC/VERSION")"

# Ask the installed binary where it keeps settings and recovery snapshots,
# under the roots the SESSION resolves rather than this shell's. Offscreen
# because QApplication aborts outright with no display, and an installer is
# very often run from a terminal that has none.
#
# HOME too, and for the same reason as the rest: the suite's shared colour
# scheme (JAN-256) is `~/.local/share/justapps/theme.json` expanded through
# $HOME, which an agent run points into a /tmp sandbox. Without this the
# `suite-theme` line would report a path that is both wrong and temporary,
# which is the JAN-78 symptom in miniature.
app_paths() {
    QT_QPA_PLATFORM=offscreen \
    HOME="$XDGS_HOME" \
    XDG_CONFIG_HOME="$XDGS_CONFIG_HOME" \
    XDG_DATA_HOME="$XDGS_DATA_HOME" \
        "$BIN/$ID" --paths 2>/dev/null
}

# Set BUILD_STALE to the files app/build/graphicartist is older than.
#
# This script copies app/build/graphicartist; it does not compile it. So the
# commit stamped beside the payload is the CHECKOUT's, while the bytes are
# whatever was last compiled into app/build — and until JAN-243 nothing asked
# whether those two were the same thing. On 2026-12-20 they were not: 3bd8163
# landed at 11:05 with the radius vocabulary this build shares with
# PAGEdesigner (JAN-871), app/build had last been compiled at 07:03, and an
# install from that tree would have stamped 3bd8163 onto a binary that cannot
# draw a pill.
#
# --check is blind to that by construction, and this is the half that fixes
# it. Its reference install is built by running this same script, which copies
# this same app/build/graphicartist — so a stale binary is compared against
# itself and matches. The byte comparison can only ever answer "the install is
# what app/build holds"; this answers "app/build is what the checkout holds",
# which is the other half of the sentence a reader takes --check to mean.
#
# Asked of mtimes and of `git ls-files`, which wants justifying, because the
# obvious answer is to ask ninja and the obvious answer does not work here.
# Both ways of asking it were measured on 2026-12-20:
#
#   `ninja -n graphicartist` reports the regeneration steps and NOTHING else,
#       on a build with real work pending and on one with none. CMakeLists.txt
#       globs the icons, fonts and chrome with CONFIGURE_DEPENDS, so CMake
#       emits a VerifyGlobs edge with no inputs — dirty by construction — and
#       in a dry run ninja cannot restat what it did not do, so it stops after
#       "Re-checking globbed directories / Re-running CMake" every time. A
#       filter for those two lines does not rescue it: what is left is empty
#       whether or not the build is current, which is a detector that always
#       says yes.
#   `ninja -t inputs graphicartist` does list the graph, and lists 559 files
#       with 0 headers in them. Declared inputs only; discovered header
#       dependencies live in .ninja_deps and are per-output. An edited .h would
#       pass.
#
# So: every tracked file the build reads, against the mtime of the binary. git
# rewrites the mtime of every file a pull, a merge or a checkout changes, which
# is exactly the event this is for — landed work that the binary predates — and
# an uncommitted edit is caught for the same reason.
#
# Those five paths are everything the binary embeds; `docs/` is deliberately
# not among them, because what the application compiles in is the tracked
# `spec/*.json` the generators write from it, and those are.
#
# What it over-reports, said plainly because the cost of a guard that cries
# wolf is the whole of install-source-guard.sh's argument: a tracked file
# rewritten with identical content is newer without being different, and
# tools/run-app.sh's generators do exactly that to spec/ on every run. It
# compiles immediately afterwards, so the binary ends up the newest thing and
# this stays quiet — but running the generators alone and then installing is a
# refusal this cannot distinguish from a real one. The answer to it is the same
# command as the answer to a real one.
build_stale_inputs() {
    BUILD_STALE=()
    local exe="$SRC/app/build/$ID" file
    [ -f "$exe" ] || return 0
    git -C "$SRC" rev-parse --git-dir >/dev/null 2>&1 || return 0
    while IFS= read -r file; do
        if [ "$SRC/$file" -nt "$exe" ]; then
            BUILD_STALE+=("$file")
        fi
    done < <(git -C "$SRC" ls-files -- app spec assets data VERSION)
    # An `if` and an explicit success, rather than `[ ... ] && BUILD_STALE+=`.
    # A while loop's status is its body's last command, so with the test in
    # tail position the whole function returned 1 whenever the last file
    # compared was NOT stale — which is the ordinary case — and errexit then
    # killed this script from a bare call. `./install.sh` exited 1 having
    # printed not one character. Measured 2026-12-20, before this shipped.
    return 0
}

if [ "$REPLACE" = 1 ]; then
    LABEL="just a... GRAPHICartist"
else
    # Since JAN-164 this is no longer "the Python build is the better one
    # today" — the gate opened on 6 Dec 2026 and --replace-draw has been run,
    # so the plain name is what is installed. This branch is the way *back*:
    # step 4 of the card, for the day the rename turns out to have been early.
    # It is deliberately still the default, because an install that silently
    # took a name already in the menu would be the JAN-156 collision again.
    #
    # The parenthesis is the whole distinction, so it is in the Name rather
    # than only in the Comment, where a menu would never show it.
    LABEL="just a... GRAPHICartist (Qt preview)"
fi

if [ "$WHERE" = 1 ]; then
    echo "just a... GRAPHICartist (Qt) destinations:"
    xdg_session_paths_report
    echo
    printf '  %-14s %s\n' 'command' "$BIN/$ID"
    printf '  %-14s %s\n' 'payload' "$DATA"
    # Which commit the payload came from, read back out of it — the one
    # question about an install that the checkout you are standing in cannot
    # answer, and six of these are live (JAN-368).
    install_source_report "$DATA"
    printf '  %-14s %s\n' 'menu'    "$DESKTOP"
    printf '  %-14s %s\n' 'label'   "$LABEL"
    printf '  %-14s %s\n' 'icons'   "$ICONS/<size>/apps/$ID.png"
    printf '  %-14s %s\n' 'file type' "$MIME/packages/$ID.xml"
    echo
    # This script writes no config at all; the application does, and it
    # resolves the directory itself through QStandardPaths. Printing what it
    # would resolve is the only honest way to say where settings go.
    if [ -x "$BIN/$ID" ]; then
        printf '  %-14s %s\n' 'settings' "$(app_paths | sed -n 's/^config\t//p')"
        printf '  %-14s   %s\n' '' 'from: the installed binary, asked directly'
        printf '  %-14s %s\n' 'recovery' "$(app_paths | sed -n 's/^data\t//p')"
        # Not under either root, and not ours alone: one file for the whole
        # collection, so a scheme set in any "just a..." window moves them all
        # (JAN-256). Worth a line here precisely because it is the one setting
        # that is not where the other two are — and worth saying so when the
        # installed binary predates it, rather than printing an empty field.
        scheme="$(app_paths | sed -n 's/^suite-theme\t//p')"
        if [ -n "$scheme" ]; then
            printf '  %-14s %s\n' 'scheme' "$scheme"
            printf '  %-14s   %s\n' '' 'shared with the seven Python applications'
        else
            printf '  %-14s %s\n' 'scheme' \
                "kept per-application — the installed build predates the shared one"
        fi
    else
        printf '  %-14s %s\n' 'settings' "under $XDGS_CONFIG_HOME (not installed yet)"
    fi
    exit 0
fi

if [ "$RESTORE" = 1 ]; then
    if [ ! -f "$DRAW_DESKTOP" ]; then
        die "$DRAW_DESKTOP does not exist — there is no Python entry to restore."
    fi
    if grep -q '^NoDisplay=true' "$DRAW_DESKTOP"; then
        sed -i '/^NoDisplay=true$/d; /^X-GraphicArtist-Hidden-By=/d' "$DRAW_DESKTOP"
        command -v update-desktop-database >/dev/null && \
            update-desktop-database "$APPS" 2>/dev/null || true
        log "The Python build is back in your menu."
    else
        log "The Python build was already showing — nothing to do."
    fi
    exit 0
fi

if [ "$UNINSTALL" = 1 ]; then
    rm -f "$BIN/$ID" "$DESKTOP"
    rm -rf "$DATA"
    for size in "${SIZES[@]}"; do
        rm -f "$ICONS/${size}x${size}/apps/$ID.png"
    done
    rm -f "$ICONS/scalable/apps/$ID.svg"
    rm -f "$MIME/packages/$ID.xml"
    command -v update-mime-database >/dev/null && \
        update-mime-database "$MIME" 2>/dev/null || true
    command -v update-desktop-database >/dev/null && \
        update-desktop-database "$APPS" 2>/dev/null || true
    command -v gtk-update-icon-cache >/dev/null && \
        gtk-update-icon-cache -q -t -f "$ICONS" 2>/dev/null || true
    log "Removed. Your settings and recovery files were left alone."
    if [ -f "$DRAW_DESKTOP" ] && grep -q '^X-GraphicArtist-Hidden-By=' "$DRAW_DESKTOP"; then
        warn "The Python build's menu entry is still hidden. Put it back with:"
        warn "  ./install.sh --restore-draw"
    fi
    exit 0
fi

# --- --check -----------------------------------------------------------------
# Three questions. The first is "does the install match this checkout",
# answered by building a pristine reference install into a throwaway tree and
# comparing payload by payload, so a file added to this script tomorrow is
# covered the day it is added. The second is the one JAN-78 was actually about:
# does the application resolve the same config root this script resolved? An
# install can be complete, current and running and still be reading settings
# out of a directory nothing ever writes to.
#
# The third is WHICH COMMIT is installed. The first answers whether the files
# differ from this checkout; it cannot say which of six live worktrees they
# came from, and that is the question Jan was left with when a neighbouring
# card's install quietly took the scroll-bar change back off (JAN-368).
if [ "$CHECK" = 1 ]; then
    STALE=()

    # Which of the two labels the entry wears is a choice made at install
    # time, not a property of this checkout, so read it instead of assuming
    # the default. Without this, every --check from the moment JAN-164's
    # rename landed answers "graphicartist.desktop is not the version in this
    # checkout" — for ever, on a correct install — and the only clean answer
    # needs `--check --replace-draw`, a flag the reader has to remember. A
    # standing false problem is worse than none: it is how the real difference
    # this check exists to find gets waved through as the known one.
    if [ "$REPLACE" = 0 ] && [ -f "$DESKTOP" ] &&
       ! grep -q '^Name=.*(Qt preview)$' "$DESKTOP"; then
        REPLACE=1
        LABEL="just a... GRAPHICartist"
    fi

    WORK="$(mktemp -d "${TMPDIR:-/tmp}/graphicartist-check.XXXXXX")"
    trap 'rm -rf "$WORK"' EXIT

    if ! GRAPHICARTIST_REFERENCE_BUILD=1 \
         XDG_SESSION_PATHS_HOME="$WORK" \
         XDG_SESSION_PATHS_XDG_CONFIG_HOME="$WORK/config" \
         XDG_SESSION_PATHS_XDG_DATA_HOME="$WORK/share" \
         XDG_SESSION_PATHS_BIN_DIR="$WORK/bin" \
         bash "$SRC/install.sh" $([ "$REPLACE" = 1 ] && echo --replace-draw) \
         >"$WORK/log" 2>&1; then
        echo "could not build a reference install from $SRC:" >&2
        cat "$WORK/log" >&2
        exit 1
    fi

    # The desktop entry embeds the install path, so rewrite the reference's
    # throwaway paths to the real ones before comparing.
    find "$WORK/share/applications" -type f \
        -exec sed -i "s|$WORK/bin|$BIN|g; s|$WORK/share|$XDGS_DATA_HOME|g; s|$WORK|$XDGS_HOME|g" {} + \
        2>/dev/null || true

    compare_tree() { # compare_tree <reference root> <live root>
        local reference="$1" live="$2" file relative
        [ -d "$reference" ] || return 0
        while IFS= read -r -d '' file; do
            relative="${file#"$reference/"}"
            if [ ! -e "$live/$relative" ]; then
                STALE+=("$live/$relative is missing")
            elif ! cmp -s "$file" "$live/$relative"; then
                STALE+=("$live/$relative is not the version in this checkout")
            fi
        done < <(find "$reference" -type f -print0)
    }

    compare_tree "$WORK/share/$ID"           "$DATA"
    compare_tree "$WORK/share/applications"  "$APPS"
    compare_tree "$WORK/share/icons/hicolor" "$ICONS"
    compare_tree "$WORK/share/mime/packages" "$MIME/packages"
    compare_tree "$WORK/bin"                 "$BIN"

    # --- the destination question --------------------------------------------
    if [ -x "$BIN/$ID" ]; then
        paths="$(app_paths)"
        resolved="$(printf '%s\n' "$paths" | sed -n 's/^config\t//p')"
        resolved_data="$(printf '%s\n' "$paths" | sed -n 's/^data\t//p')"
        if [ -z "$resolved" ]; then
            STALE+=("the installed $ID would not say where it keeps settings (--paths printed nothing)")
        else
            case "$resolved" in
                "$XDGS_CONFIG_HOME"/*) ;;
                *) STALE+=("the installed $ID keeps settings in $resolved, which is not under the config root your session reads ($XDGS_CONFIG_HOME)") ;;
            esac
        fi
        # Recovery snapshots: the same question for the data root. An
        # autosave written somewhere the next run does not look at is a
        # crash recovery that silently never offers anything.
        case "${resolved_data:-}" in
            '') ;;
            "$XDGS_DATA_HOME"/*) ;;
            *) STALE+=("the installed $ID keeps recovery snapshots in $resolved_data, which is not under the data root your session reads ($XDGS_DATA_HOME)") ;;
        esac
        # Settings in a root the session does not read are the JAN-78 symptom
        # exactly: the app starts, looks right, and silently has defaults.
        for orphan in "$XDGS_HOME"/.config*/"just a... "*artist; do
            [ -e "$orphan" ] || continue
            case "$orphan" in
                "$XDGS_CONFIG_HOME"/*) ;;
                *) STALE+=("$orphan holds settings in a root your session does not read (it reads $XDGS_CONFIG_HOME)") ;;
            esac
        done
    fi

    # The name collision, measured rather than remembered: whatever else is
    # true, your menu must not offer two entries reading the same thing.
    if [ -f "$DESKTOP" ] && [ -f "$DRAW_DESKTOP" ]; then
        mine="$(sed -n 's/^Name=//p' "$DESKTOP" | head -1)"
        theirs="$(sed -n 's/^Name=//p' "$DRAW_DESKTOP" | head -1)"
        if [ "$mine" = "$theirs" ] && ! grep -q '^NoDisplay=true' "$DRAW_DESKTOP"; then
            STALE+=("your menu has two entries called \"$mine\" ($DESKTOP and $DRAW_DESKTOP) — run ./install.sh or ./install.sh --replace-draw")
        fi
    fi

    # --- which commit ---------------------------------------------------------
    # A divergence here is the JAN-368 symptom by itself: this payload came
    # from a branch that is not the one in front of you, so a change one of
    # them made is not on the machine. The note is the other case — an install
    # made before any of this existed — and is printed rather than counted,
    # because a --check that cries wolf gets ignored along with its real
    # findings.
    install_source_check "$SRC" "$DATA" STALE

    NOTES=()
    NOTE="$(install_source_check_note "$DATA")"
    [ -n "$NOTE" ] && NOTES+=("$NOTE")

    # --- and the two things "matches this checkout" quietly leaves out -------
    # Both are about the authority of the verdict above rather than about the
    # install, and between them they are why a --check that passed on
    # 2026-12-20 would still have been describing an install 22 commits behind
    # `main` (JAN-243). They are counted differently, and deliberately so.
    #
    # First, as a problem: was the binary it compared even compiled from here.
    # See build_stale_inputs() for why the comparison itself cannot see this. A
    # problem and not a note because it makes every line above meaningless —
    # the install matches a binary that is not this tree — and because one
    # command fixes it from wherever you are standing.
    build_stale_inputs
    if [ "${#BUILD_STALE[@]}" -gt 0 ]; then
        STALE+=("app/build/$ID is older than ${#BUILD_STALE[@]} file(s) it is built from, the first being ${BUILD_STALE[0]} — so everything above compares the install against a binary that is not this checkout; run tools/run-app.sh --check")
    fi

    # Second, as a note: is this checkout a thing worth matching. Everything
    # above compares the install to the tree you are standing in, and six
    # worktrees of this repository are routinely live — so "matches this
    # checkout", run from one that `main` has moved past, is a true sentence
    # about a stale application. That was this tree's own state when this was
    # written: db70530, with origin/main two commits further on.
    #
    # A note and not a problem, which is the opposite of the first one and for
    # the reason this file keeps relearning. Nearly every branch is behind
    # `main` for most of its life, so counting this would put a finding on
    # almost every build — and a check that is red on the normal case is one
    # people stop reading, along with the real findings beside it. It is also
    # not actionable from here: the answer is a rebase, not an install. What a
    # note buys is the whole of what is missing, which is that the reader stops
    # taking "matches this checkout" to mean "matches the application".
    #
    # Asked with the guard's own list of references, `_isg_` prefix and all,
    # rather than a for-each-ref of our own: the two have to agree about what
    # "main" means here — local `main` and `origin/main` go stale in opposite
    # directions and this machine does both.
    while IFS=' ' read -r REF_NAME REF_COMMIT; do
        [ -n "$REF_COMMIT" ] || continue
        case "${SEEN_REFS:-}" in *"$REF_COMMIT"*) continue ;; esac
        SEEN_REFS="${SEEN_REFS:-} $REF_COMMIT"
        if git -C "$SRC" merge-base --is-ancestor "$REF_COMMIT" HEAD 2>/dev/null; then
            continue
        fi
        NOTES+=("this checkout is $(git -C "$SRC" rev-list --count "HEAD..$REF_COMMIT" 2>/dev/null || echo '?') commit(s) behind $REF_NAME, so matching it is not the same as matching the application")
    done <<EOF
$(_isg_reference_commits "$SRC")
EOF

    if [ "${#STALE[@]}" -eq 0 ]; then
        echo "just a... GRAPHICartist $VERSION matches this checkout and is where your session looks:"
        xdg_session_paths_report
        printf '  %-14s %s\n' 'label' "$LABEL"
        [ -n "${resolved:-}" ] && printf '  %-14s %s\n' 'settings' "$resolved"
        install_source_report "$DATA"
        # A pass WITH a note is the case the notes exist for: the comparison
        # is sound and its scope is not what the reader would otherwise take
        # it to be. So they print on the way out of the good branch too, not
        # only beside a failure.
        for NOTE in "${NOTES[@]}"; do
            printf '  %-14s %s\n' 'note' "$NOTE"
        done
        exit 0
    fi

    echo "just a... GRAPHICartist: ${#STALE[@]} problem(s)" >&2
    printf '  %s\n' "${STALE[@]}" >&2
    for NOTE in "${NOTES[@]}"; do
        printf '  (%s)\n' "$NOTE" >&2
    done
    echo >&2
    xdg_session_paths_report >&2
    install_source_report "$DATA" >&2
    exit 1
fi

# --- install -----------------------------------------------------------------
# Before anything is copied: is this tree one that carries `main`? Asked first
# because it is the cheapest check and the most serious failure — an install
# from a stale branch succeeds completely and takes someone else's landed work
# with it.
#
# Not in a reference build. --check runs this same script into a throwaway tree
# from this same checkout, so the guard would reach the same verdict twice, and
# a refusal would surface as "could not build a reference install" instead of
# as the sentence the guard wrote. --check asks the ancestry question itself,
# further up.
# $DATA as well as the checkout. Shown the payload, the guard asks a second
# question: does this tree carry the commit that is already installed there?
# Topology against `main` cannot answer that one — two sibling branches each a
# single commit ahead of `main` both pass it, and installing either removes the
# other's work. That is JAN-412, and it is the shape that took JAN-337's
# centred page off this machine.
if [ -z "$REFERENCE" ]; then
    install_source_guard "$SRC" "$DATA"
fi

EXE="$SRC/app/build/$ID"
[ -x "$EXE" ] || die "$EXE is not built. Run:  tools/run-app.sh --check"

# Built, and built from HERE. The guard above compares commits; this compares
# the binary to the source it is supposed to have come from, which is the one
# thing that stops the stamp this install is about to write from being a claim
# about bytes that predate it (JAN-243). Not in a reference build: --check runs
# this same script over this same app/build, so the answer would be the same
# twice and a refusal would surface as "could not build a reference install"
# instead of as the sentence below — the same reasoning as the guard's.
if [ -z "$REFERENCE" ]; then
    build_stale_inputs
    if [ "${#BUILD_STALE[@]}" -gt 0 ]; then
        warn "app/build/$ID is not compiled from this checkout."
        warn ""
        warn "  it is older than ${#BUILD_STALE[@]} of the files it is built from:"
        # `${BUILD_STALE[@]:0:5}` and NOT `printf ... | head -5`, which is what
        # this was until JAN-900. head closes the pipe at its fifth line, printf
        # dies of SIGPIPE, and under the `set -o pipefail` at the top of this
        # file the pipeline then reports 141 — which errexit takes for a failure
        # and kills this script with everything below this line unprinted. The
        # refusal exited 141 having named five files, and never reached the
        # sentence that says what to do or the `die` that says what it is
        # refusing. Five or fewer never reaches head's fifth line, which is why
        # it waited: the case that fires it is a `git checkout`, which rewrites
        # hundreds of mtimes at once. Measured at 822 stale files in
        # PAGEdesigner's copy of this guard, by a test that reads exactly that
        # case — this file's own copy had never been run against more than five.
        #
        # tools/run-app.sh's `head -8` is the same construct and is deliberately
        # left alone: it is called as `report_install_drift || true`, and a
        # function invoked on the left of `||` runs with errexit suppressed, so
        # the 141 goes nowhere.
        printf '%s\n' "${BUILD_STALE[@]:0:5}" | sed 's/^/      /' >&2
        if [ "${#BUILD_STALE[@]}" -gt 5 ]; then
            warn "      ...and $(( ${#BUILD_STALE[@]} - 5 )) more"
        fi
        warn ""
        warn "Installing it would stamp ${ISG_COMMIT:-this commit} onto a binary built"
        warn "before it, and --check would then compare that binary against itself and"
        warn "pass. That is how the radius vocabulary of JAN-871 sat unnoticed off this"
        warn "machine for 19 hours while every guard in the tree was green (JAN-243)."
        warn ""
        warn "Build it first:"
        warn "  tools/run-app.sh --check"
        die  "refusing to install a binary this checkout did not produce."
    fi
fi

if [ -z "$REFERENCE" ]; then
    echo "just a... GRAPHICartist $VERSION — installing as \"$LABEL\""
    xdg_session_paths_report
    echo
fi

log "Installing the application"
# 97 MB of statically-embedded icons, fonts, guides and spec. Nothing in the
# source tree is read at run time, so this one file is the whole program.
install -Dm755 "$EXE" "$BIN/$ID"

log "Installing the shared files"
# The banner is what just a... CREATORsuite draws this app's launcher row with,
# and it is the one piece of this install another program reads.
install -Dm644 "$SRC/assets/brand/banner.png" "$DATA/banner.png"
install -Dm644 "$SRC/assets/help/user-guide.html" "$DATA/user-guide.html"
install -Dm644 "$SRC/assets/help/quick-start.html" "$DATA/quick-start.html"
# OFL-1.1 §2 wants the notice to travel with the faces, and the faces travel
# inside the binary — so the notice has to be readable without opening it.
install -Dm644 "$SRC/assets/fonts/README.txt" "$DATA/bundled-fonts.txt"
printf '%s\n' "$VERSION" > "$DATA/VERSION"
chmod 644 "$DATA/VERSION"

log "Installing the icon"
for size in "${SIZES[@]}"; do
    install -Dm644 "$SRC/assets/brand/icon-$size.png" \
        "$ICONS/${size}x${size}/apps/$ID.png"
done
install -Dm644 "$SRC/assets/brand/icon.svg" "$ICONS/scalable/apps/$ID.svg"

log "Installing the menu entry"
install -d "$APPS"

# What opens a type on this machine right now, asked BEFORE the entry below
# claims it. With no preference recorded for a type the desktop picks the first
# handler in cache order, so the act of claiming one is enough to take it: on
# the machine this was written for, `graphicartist.desktop` sorted ahead of
# everything in /usr/share and a double-click on an SVG stopped opening in
# Firefox without anyone choosing that. Restored verbatim further down — the
# installer records what was already there rather than deciding what should
# open someone else's file (JAN-263).
#
# Only an answer that *claims* the type counts. `xdg-mime query default` walks
# `<sub-class-of>` when nothing is recorded, and an X3 `.dpp` is declared a
# subclass of application/zip (serif-linux's `drawcreator.xml`), so on this
# machine the question "what opens a DrawPlus drawing" answers
# `firefox.desktop` — an entry whose own MimeType line has never heard of the
# type. Writing that back would not restore a preference, it would invent one,
# and it would take `.dpp` from `drawcreator.desktop`, the only entry that
# does claim it and the one a file manager picks today. So the answer is
# checked against the entry's own MimeType before it is treated as a default.
type_default() {
    command -v xdg-mime >/dev/null || return 0
    local was
    was="$(HOME="$XDGS_HOME" \
           XDG_CONFIG_HOME="$XDGS_CONFIG_HOME" \
           XDG_DATA_HOME="$XDGS_DATA_HOME" \
               xdg-mime query default "$1" 2>/dev/null || true)"
    [ -n "$was" ] || return 0
    # Every directory the entry could be in, in lookup order: the session's
    # own first, then XDG_DATA_DIRS, defaulted the way the basedir spec
    # defaults it. Hardcoding /usr/share would miss a flatpak export.
    local dir claims
    local -a dirs
    IFS=: read -r -a dirs \
        <<<"$XDGS_DATA_HOME:${XDG_DATA_DIRS:-/usr/local/share:/usr/share}"
    for dir in "${dirs[@]}"; do
        [ -f "$dir/applications/$was" ] || continue
        # The entry's own list, bracketed with `;` so that a match is a whole
        # type and not image/svg+xml finding itself inside
        # image/svg+xml-compressed.
        claims="$(sed -n 's/^MimeType=//p' "$dir/applications/$was" \
                  | tr -d ' \r' | tr '\n' ';')"
        claims="$(printf ';%s;' "$claims" | tr -s ';')"
        case "$claims" in
            *";$1;"*) printf '%s\n' "$was" ;;
        esac
        return 0
    done
    # An entry nothing on this machine has a file for. Not a preference worth
    # restoring either — `xdg-mime default` on it would be a dangling one.
    return 0
}
SVG_WAS=""
DPP_WAS=""
PDF_WAS=""
EPS_WAS=""
if [ -z "$REFERENCE" ]; then
    SVG_WAS="$(type_default image/svg+xml)"
    DPP_WAS="$(type_default application/x-serif-drawplus)"
    # Recorded for the same reason as the two above and not as an extra: with
    # nothing recorded the desktop picks by cache order, so **claiming** a type
    # is enough to take it (JAN-263). A PDF is the one where that would be most
    # unwelcome.
    PDF_WAS="$(type_default application/pdf)"
    EPS_WAS="$(type_default image/x-eps)"
fi
# Written here rather than copied from a template, because the label and the
# Exec path are both resolved above and a template holding either would be a
# second place for them to disagree.
#
# %f and MimeType are here now, and the condition the entry was waiting on is
# the one that has been met: app/src/main.cpp reads positionalArguments() in
# GUI mode and hands the path to MainWindow::openFile, so a double-click
# arrives in a window with the drawing in it. Until JAN-263 the argument was
# registered and then read only by --export, and a GUI launch parsed the path
# and dropped it — which is why this comment used to say that both lines go in
# when the application takes a file to open, and not before.
#
# Five types, because they are the five openFile can reach: the native .jai,
# an SVG, — since JAN-272 — application/x-serif-drawplus, and — since JAN-492 —
# a PDF and an EPS (docs/FORMATS.md §39). The `.dpp` is
# there on a condition rather than on a promise: just a... GRAPHICartist does
# not read DrawPlus itself, it converts the drawing with DRAWcreator's
# `drawcreator` and imports the SVG (docs/FORMATS.md §32), so the claim is only
# worth anything on a machine that has that command. It is still claimed when
# the command is absent, because the failure is then a named dialog saying what
# the file is and what reads it, which is the thing JAN-272 was about; the
# check below warns at install time rather than leaving that to be discovered.
#
# Everything except the native type is claimed and deliberately NOT made the
# default below. Claiming a type is what puts just a... GRAPHICartist into
# "Open With" for it; taking the SVG default would send every SVG on the
# machine into a drawing editor instead of the image viewer, and taking the
# `.dpp` default would put the converter's lossy answer in front of the
# application that holds the reader — `just a DRAWcreator` opens the drawing in
# Inkscape with its layers and its text, and is the better place to be sent by
# a double-click.
#
# The PDF and the EPS are the clearest case of all of them. A double-click on a
# PDF means "show me this", and what this application does to one is **convert
# it** — a page of shapes to edit, or a placed picture of a page it could not
# read as shapes (§39.3). That is a thing you ask for from a menu, not a thing
# you should get by opening a file; the document viewer keeps the default and
# this entry appears underneath it.
#
# StartupWMClass has to match what the window reports, which is the desktop
# file name main.cpp sets. Without it the taskbar shows a second, iconless
# group next to the launcher.
cat > "$DESKTOP" <<ENTRY
[Desktop Entry]
Type=Application
Name=$LABEL
GenericName=Vector Graphics Editor
Comment=Draw with vectors — shapes, curves, nodes and gradients — and save an SVG
Exec=$BIN/$ID %f
Icon=$ID
Terminal=false
StartupNotify=true
StartupWMClass=$ID
Categories=Graphics;2DGraphics;VectorGraphics;
MimeType=application/x-graphicartist-drawing;image/svg+xml;application/x-serif-drawplus;application/pdf;image/x-eps;
ENTRY
chmod 644 "$DESKTOP"

log "Registering the .jai file type"
install -Dm644 "$SRC/data/graphicartist-mime.xml" "$MIME/packages/$ID.xml"

if [ "$REPLACE" = 1 ] && [ -z "$REFERENCE" ]; then
    if [ -f "$DRAW_DESKTOP" ]; then
        if ! grep -q '^NoDisplay=true' "$DRAW_DESKTOP"; then
            # Hidden, not removed. draw.desktop belongs to another repository
            # and `draw` still runs; this only takes it out of the menu, and
            # the stamp says who did it so --restore-draw can undo exactly it.
            printf 'NoDisplay=true\nX-GraphicArtist-Hidden-By=%s\n' "$ID" >> "$DRAW_DESKTOP"
            log "Hid the Python build's menu entry (./install.sh --restore-draw puts it back)"
        fi
    else
        warn "No $DRAW_DESKTOP to hide — the Python build is not installed here."
    fi
fi

if [ -z "$REFERENCE" ]; then
    command -v update-mime-database >/dev/null && \
        update-mime-database "$MIME" 2>/dev/null || true
    command -v update-desktop-database >/dev/null && \
        update-desktop-database "$APPS" 2>/dev/null || true
    command -v gtk-update-icon-cache >/dev/null && \
        gtk-update-icon-cache -q -t -f "$ICONS" 2>/dev/null || true
    # The native type only, for the reason given beside MimeType above: an SVG
    # keeps whatever opens SVGs today and gains just a... GRAPHICartist
    # under "Open With".
    #
    # Under the SESSION's XDG roots, the same way app_paths() asks the binary.
    # xdg-mime reads XDG_CONFIG_HOME out of the environment it is handed, so
    # run from a shell whose roots are not the session's it writes the
    # preference into a mimeapps.list the desktop never reads — JAN-78's fault
    # in a different file, and silent, because the install still reports
    # success. Jan's session sets XDG_CONFIG_HOME to ~/.config-ii, which is
    # exactly the case that goes wrong.
    if command -v xdg-mime >/dev/null; then
        HOME="$XDGS_HOME" \
        XDG_CONFIG_HOME="$XDGS_CONFIG_HOME" \
        XDG_DATA_HOME="$XDGS_DATA_HOME" \
            xdg-mime default "$ID.desktop" application/x-graphicartist-drawing \
            2>/dev/null || true

        # And put each borrowed type's default back where it was, explicitly,
        # so that it is a recorded preference from here on and not cache
        # order. Nothing is written when the answer before the install was
        # already this entry — that is a reinstall, and the preference is
        # whatever it was left as — or when there was no answer at all, which
        # for the `.dpp` means DRAWcreator is not installed: there is nothing
        # to restore, and `xdg-mime default ""` is not a command.
        restore_default() {
            local was="$1" type="$2" label="$3"
            if [ -z "$was" ] || [ "$was" = "$ID.desktop" ]; then
                return 0
            fi
            HOME="$XDGS_HOME" \
            XDG_CONFIG_HOME="$XDGS_CONFIG_HOME" \
            XDG_DATA_HOME="$XDGS_DATA_HOME" \
                xdg-mime default "$was" "$type" 2>/dev/null || true
            log "$label still open in ${was%.desktop}; just a... GRAPHICartist is under \"Open With\""
        }
        restore_default "$SVG_WAS" image/svg+xml "SVGs"
        restore_default "$DPP_WAS" application/x-serif-drawplus "DrawPlus drawings"
        restore_default "$PDF_WAS" application/pdf "PDFs"
        restore_default "$EPS_WAS" image/x-eps "EPS files"
    fi

    # The `.dpp` claim above is only worth anything with the converter present,
    # so say so at install time rather than leaving it to a double-click.
    if [ -z "$(command -v drawcreator || true)" ] && [ ! -x "$XDGS_HOME/.local/bin/drawcreator" ]; then
        warn "No \`drawcreator\` on this machine, so a .dpp will open to a dialog saying so."
        warn "  just a... GRAPHICartist converts DrawPlus drawings with it (docs/FORMATS.md §32);"
        warn "  install serif-linux, or export the drawing to SVG from DrawPlus itself."
    fi

    # The two entries are only a problem when they read the same, so say so
    # only when they do — and say what to run, not just that it is wrong.
    if [ "$REPLACE" = 0 ] && [ -f "$DRAW_DESKTOP" ] && \
       [ "$(sed -n 's/^Name=//p' "$DRAW_DESKTOP" | head -1)" = "$LABEL" ]; then
        warn "Your menu now has two entries called \"$LABEL\"."
        warn "  ./install.sh --replace-draw   gives this one the plain name and hides the other"
    fi

    # Last, and only on a run that got here: the commit these files came from,
    # written into the payload so that "what is actually on this machine" is a
    # question with an answer. A run that died above stamps nothing, which is
    # the point of it being here rather than beside the guard.
    install_source_record "$SRC" "$DATA"

    echo
    log "Done. Open \"$LABEL\" from your app menu, or run: $ID"
    case ":$PATH:" in
        *":$BIN:"*) ;;
        *) warn "$BIN is not on your PATH, so the menu entry works but the command will not." ;;
    esac
    echo "to confirm it landed where your session looks:"
    echo "  ./install.sh --check"
fi
