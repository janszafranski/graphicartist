#!/usr/bin/env bash
# Does tools/claim-paths.sh write its claims into its *own* repository?
#
#   tools/tests/claim-paths.test.sh                  # test the copy in tools/
#   tools/tests/claim-paths.test.sh <path-to-script> # or any other copy
#
# JAN-611: it did not. `claims_dir` was resolved with a bare `git rev-parse`,
# which answers for the shell's cwd, so a run standing in the pagedesigner
# checkout and invoking graphicartist's tools/claim-paths.sh by path wrote
# graphicartist's claims into pagedesigner's registry. The two repositories share
# most of their path names, so fifteen pagedesigner paths were locked against a
# run that had never touched them, while the files that run was really editing
# got no guard at all. Nothing in either repository would have caught it; the
# misfiling was noticed only because line 198 prints the repository's name into
# the claim file and a human read one.
#
# Everything below runs against two throwaway repositories in a temp directory.
# It never touches a real registry, so it is safe to run while work is in flight.
set -euo pipefail

script="${1:-$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd -P)/claim-paths.sh}"
[ -x "$script" ] || { printf 'not executable: %s\n' "$script" >&2; exit 2; }

# Pick a git that can commit. Paperclip's git wrapper forces the four ident
# variables to '' when no GitHub identity is available (JAN-612), and an empty
# ident in the environment outranks both `git -c user.name=` and repo config, so
# `git commit` is exit 128 for every caller. The wrapper is there to inject
# GitHub credentials; two throwaway local repositories need none, so step around
# it when it is in the way rather than skipping the worktree case.
probe="$(mktemp -d)"
pick_git() {
    local candidate
    for candidate in "$(command -v git)" /usr/bin/git; do
        [ -x "$candidate" ] || continue
        rm -rf -- "${probe:?}/r"; mkdir -p -- "$probe/r"
        if "$candidate" -C "$probe/r" init -q 2>/dev/null \
            && GIT_AUTHOR_NAME=t GIT_AUTHOR_EMAIL=t@t GIT_COMMITTER_NAME=t GIT_COMMITTER_EMAIL=t@t \
               "$candidate" -C "$probe/r" commit -q --allow-empty -m probe 2>/dev/null; then
            printf '%s\n' "$candidate"; return 0
        fi
    done
    return 1
}
GIT="$(pick_git)" || { printf 'no git on this machine can make a commit\n' >&2; exit 2; }
rm -rf -- "$probe"

export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_SYSTEM=/dev/null
export GIT_AUTHOR_NAME=claim-paths-test GIT_AUTHOR_EMAIL=claim-paths-test@localhost
export GIT_COMMITTER_NAME=claim-paths-test GIT_COMMITTER_EMAIL=claim-paths-test@localhost

tmp="$(mktemp -d)"
trap 'rm -rf -- "$tmp"' EXIT

# `ours` carries the script; `theirs` is the sibling repository a run is standing
# in when it reaches for the wrong one. Same path names in both, as in real life.
for repo in ours theirs; do
    mkdir -p -- "$tmp/$repo/app/src" "$tmp/$repo/tools"
    "$GIT" -C "$tmp/$repo" init -q
    : >"$tmp/$repo/app/src/MainWindow.cpp"
    "$GIT" -C "$tmp/$repo" add -A
    "$GIT" -C "$tmp/$repo" commit -q -m "first"
done
install -m 755 -- "$script" "$tmp/ours/tools/claim-paths.sh"
# The second home: tools/install-githooks.sh puts a copy in the shared .git dir.
install -m 755 -- "$script" "$tmp/ours/.git/paperclip-claim-paths.sh"

ours_registry="$tmp/ours/.git/paperclip-claims"
theirs_registry="$tmp/theirs/.git/paperclip-claims"

pass=0 fail=0
ok()   { printf '  ok    %s\n' "$1"; pass=$((pass + 1)); }
bad()  { printf '  FAIL  %s\n' "$1"; printf '        %s\n' "$2"; fail=$((fail + 1)); }

# A registry directory that does not exist holds no claims — not an error. `find`
# disagrees and exits 1, which under `set -euo pipefail` ends the run with no
# output at all, so swallow it rather than reading it as a verdict.
claims_in() { { find "$1" -maxdepth 1 -name '*.claim' 2>/dev/null || true; } | wc -l | tr -d ' '; }
reset()     { rm -rf -- "$ours_registry" "$theirs_registry"; }

# $1 name, $2 cwd, $3 script to invoke, $4 expected exit, $5 expected registry
# ('ours', 'theirs' or 'none'), rest: arguments
check() {
    local name="$1" cwd="$2" invoke="$3" want_exit="$4" want_reg="$5"; shift 5
    local out status
    reset
    set +e
    out="$(cd "$cwd" && PAPERCLIP_RUN_ID=claim-paths-test "$invoke" "$@" 2>&1)"
    status=$?
    set -e

    if [ "$status" -ne "$want_exit" ]; then
        bad "$name" "exit $status, wanted $want_exit — $(printf '%s' "$out" | head -2 | tr '\n' ' ')"
        return
    fi
    local n_ours n_theirs
    n_ours="$(claims_in "$ours_registry")"
    n_theirs="$(claims_in "$theirs_registry")"
    case "$want_reg" in
        ours)   [ "$n_ours" = 1 ] && [ "$n_theirs" = 0 ] || { bad "$name" "claims: ours=$n_ours theirs=$n_theirs, wanted ours=1 theirs=0"; return; } ;;
        theirs) [ "$n_theirs" = 1 ] && [ "$n_ours" = 0 ] || { bad "$name" "claims: ours=$n_ours theirs=$n_theirs, wanted theirs=1 ours=0"; return; } ;;
        none)   [ "$n_ours" = 0 ] && [ "$n_theirs" = 0 ] || { bad "$name" "wrote a claim it should not have: ours=$n_ours theirs=$n_theirs"; return; } ;;
    esac
    ok "$name"
}

printf 'claim-paths.sh — registry placement\n  %s\n\n' "$script"

# The normal case still works, which is the thing a guard most often breaks.
check 'from its own checkout, claims land in its own registry' \
    "$tmp/ours" "$tmp/ours/tools/claim-paths.sh" 0 ours \
    app/src/MainWindow.cpp

# The fault. Before the fix this exited 0 and wrote into theirs.
check 'from the sibling checkout, refuses rather than misfiling' \
    "$tmp/theirs" "$tmp/ours/tools/claim-paths.sh" 2 none \
    app/src/MainWindow.cpp

# Same question for the copy beside the registry, which is what the pre-commit
# hook actually runs, and whose `dirname` is the .git directory itself.
check 'the installed .git copy works from its own checkout' \
    "$tmp/ours" "$tmp/ours/.git/paperclip-claim-paths.sh" 0 ours \
    app/src/MainWindow.cpp

check 'the installed .git copy refuses from the sibling checkout' \
    "$tmp/theirs" "$tmp/ours/.git/paperclip-claim-paths.sh" 2 none \
    app/src/MainWindow.cpp

# Not a repository at all: there is no registry to write to and no worktree to
# make the paths relative to. Before the fix this died on a raw `git` fatal.
check 'outside any repository, refuses with its own message' \
    "$tmp" "$tmp/ours/tools/claim-paths.sh" 2 none \
    app/src/MainWindow.cpp

# One registry per repository, every worktree of it sharing that one, is the
# header's promise. `--git-common-dir` is what keeps it; assert it still holds,
# because resolving from the script's location is the step that could break it.
"$GIT" -C "$tmp/ours" worktree add -q --detach "$tmp/ours-wt" HEAD
check 'a linked worktree shares the one registry' \
    "$tmp/ours-wt" "$tmp/ours/tools/claim-paths.sh" 0 ours \
    app/src/MainWindow.cpp

# And --release, --list and the conflict path must all read that same registry,
# or a claim could be written where its owner cannot find or clear it.
reset
( cd "$tmp/ours" && PAPERCLIP_RUN_ID=holder "$tmp/ours/tools/claim-paths.sh" app/src/MainWindow.cpp >/dev/null )
if [ "$(claims_in "$ours_registry")" = 1 ]; then
    set +e
    conflict_out="$(cd "$tmp/ours-wt" && PAPERCLIP_RUN_ID=other "$tmp/ours/tools/claim-paths.sh" app/src/MainWindow.cpp 2>&1)"
    conflict_status=$?
    set -e
    if [ "$conflict_status" = 75 ] && printf '%s' "$conflict_out" | grep -q 'run holder'; then
        ok 'a second run in another worktree is told who holds the path'
    else
        bad 'a second run in another worktree is told who holds the path' \
            "exit $conflict_status — $(printf '%s' "$conflict_out" | head -3 | tr '\n' ' ')"
    fi
else
    bad 'a second run in another worktree is told who holds the path' 'setup claim did not land'
fi

printf '\n%d passed, %d failed\n' "$pass" "$fail"
[ "$fail" -eq 0 ]
