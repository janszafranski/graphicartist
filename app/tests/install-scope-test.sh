#!/usr/bin/env bash
# install-scope-test.sh — the stamp's `state:` is asked about the files this
# installer copies, and not about the whole repository.
#
# The thing being tested is a sentence `--check` prints: "what is installed came
# from <commit> with uncommitted changes — the files are not necessarily that
# commit's". Asked of the whole working tree that sentence is false nearly all
# the time, because nearly all the time *something* in a repository is being
# worked on, and none of it need be a file that was copied. Measured on JAN-488
# across the collection: three applications installed from one commit, every
# installed file byte-identical to it, all three stamped `uncommitted changes`
# because a fourth application's launcher had live work in it. Here the same
# thing happens for an edit to `README.md`, to `mockups/` or to a case in
# `app/tests` — none of which any install copies. A guard that reports a problem
# every time is one the eye learns to skip, and this one has real findings.
#
# So: tools/install-source-guard.sh asks `git status` about INSTALL_SOURCE_SCOPE
# when it is set, the two installers set it from app/packaging/installed-paths,
# and the assertions below are that the scope narrows which paths are looked at,
# that it does not narrow which kinds of change count, and that the two
# installers are working from the same list.
#
#   ctest --test-dir app/build -R install-scope
#
# Needs neither a build nor an install: the behavioural cases ask the guard
# about throwaway repositories of their own, and the last one reads the install
# script CMake generated at configure time. Run as:
#
#   bash app/tests/install-scope-test.sh <repository root> <binary dir>
set -euo pipefail

SRC="${1:?usage: install-scope-test.sh <repository root> <binary dir>}"
BUILD="${2:?usage: install-scope-test.sh <repository root> <binary dir>}"

# Both made absolute before anything else, because the fixture below `cd`s into
# a scratch repository of its own and every path from here is read after that.
# `add_test` passes absolute ones; `bash app/tests/install-scope-test.sh .
# app/build` from the repository root is the natural way to type it by hand and
# is also what .github/workflows/hints.yml does, and that spelling silently
# became `./tools/install-source-guard.sh: No such file or directory` and then
# "a clean tree is not clean" — a failure that reads as the guard's and is this
# script's.
SRC="$(cd "$SRC" && pwd)"
BUILD="$(cd "$BUILD" && pwd)"

fail() { printf 'install-scope-test: %s\n' "$*" >&2; exit 1; }
ok()   { printf '  ok  %s\n' "$*"; }

GUARD="$SRC/tools/install-source-guard.sh"
LIST="$SRC/app/packaging/installed-paths"
[ -r "$GUARD" ] || fail "$GUARD is not readable"
[ -r "$LIST" ] || fail "$LIST is not readable"

# How install.sh reads the list. Spelled once here and compared against both
# readers below, so a divergence in either is this test failing rather than two
# installers quietly disagreeing about what they copy.
read_list() { sed -e '/^[[:space:]]*#/d' -e '/^[[:space:]]*$/d' "$1"; }

WORK="$(mktemp -d "${TMPDIR:-/tmp}/graphicartist-install-scope-test.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT

# ------------------------------------------------- the scope, in its own repo
# A throwaway repository rather than a clone of this one: the cases want a path
# that is in the scope and a path that is not, and inventing both is clearer
# than hunting for them in a real tree — and nothing here may touch the
# checkout it is run from.
REPO="$WORK/repo"
mkdir -p "$REPO/copied/deep" "$REPO/not-copied"
cd "$REPO"
git init -q -b main .
printf 'a\n' > copied/one
printf 'a\n' > copied/deep/two
printf 'a\n' > not-copied/three
printf 'a\n' > root-file
git add -A
# Committed with the real git binary rather than whatever `git` resolves to.
#
# On an agent run a GitHub credential shim sits first on PATH. It *deletes*
# GIT_AUTHOR_*/GIT_COMMITTER_*/GIT_CONFIG_* from its child's environment and
# then sets the four ident variables to the empty string, refilling them only
# when the identity broker answers `available`. So when it answers `unavailable`
# there is no way to get an ident through it: not `-c user.name`, which an empty
# env ident outranks, and not GIT_AUTHOR_NAME in this script, which is deleted
# before git sees it. This case therefore failed with `fatal: empty ident name
# (for <>) not allowed` on every agent run, whatever the guard under test did
# (JAN-430, JAN-514).
#
# Going straight to the binary is right here rather than a dodge: the shim is
# there to steer credentials for operations that talk to GitHub, and this
# fixture is hermetic — a scratch repository created four lines up, with no
# remote, no network, and an unroutable `.invalid` author. There is nothing for
# it to steer.
GIT_REAL=$(PATH=/usr/bin:/bin command -v git)
GIT_AUTHOR_NAME=t GIT_AUTHOR_EMAIL=t@example.invalid \
GIT_COMMITTER_NAME=t GIT_COMMITTER_EMAIL=t@example.invalid \
    "$GIT_REAL" commit -qm 'one'

SCOPE='copied
root-file'

# `--describe` is the guard's own report of what it would stamp, which is the
# narrowest way to ask: --record would need a payload directory to write into
# and this is a question about the checkout, not about an install.
state() { INSTALL_SOURCE_SCOPE="${2-}" bash "$GUARD" --describe "$1" | sed -n 's/^state: //p'; }

[ "$(state "$REPO" "$SCOPE")" = clean ] || fail "a clean tree is not clean"
ok "clean tree"

# Outside the scope: the whole point. Each of these made every install off this
# repository stamp `uncommitted changes` before JAN-488.
printf 'b\n' > not-copied/three
[ "$(state "$REPO" "$SCOPE")" = clean ] \
    || fail "a modified file outside the scope counts as dirt"
git checkout -q not-copied/three
printf 'b\n' > not-copied/stray
[ "$(state "$REPO" "$SCOPE")" = clean ] \
    || fail "an untracked file outside the scope counts as dirt"
rm not-copied/stray
rm not-copied/three
[ "$(state "$REPO" "$SCOPE")" = clean ] \
    || fail "a deleted file outside the scope counts as dirt"
git checkout -q not-copied/three
ok "modified, untracked and deleted outside the scope: all clean"

# Inside it, every kind of entry still counts — the scope narrows which paths
# are looked at and not which changes matter. Untracked counts because an
# installer copies files and not commits: an uncommitted asset lands on the
# machine just as happily as a committed one.
for case in modified untracked deleted nested; do
    case "$case" in
        modified)  printf 'b\n' > copied/one ;;
        untracked) printf 'b\n' > copied/stray ;;
        deleted)   rm copied/one ;;
        nested)    printf 'b\n' > copied/deep/two ;;
    esac
    [ "$(state "$REPO" "$SCOPE")" = 'uncommitted changes' ] \
        || fail "a $case file inside the scope does not count as dirt"
    rm -f copied/stray
    git checkout -q copied
done
printf 'b\n' > root-file
[ "$(state "$REPO" "$SCOPE")" = 'uncommitted changes' ] \
    || fail "a modified file named directly in the scope does not count as dirt"
git checkout -q root-file
ok "modified, untracked, deleted and nested inside the scope: all dirt"

# No scope is the whole tree, which is what the guard did before the scope
# existed and is still the right answer for a caller that has not said.
printf 'b\n' > not-copied/three
[ "$(state "$REPO" "")" = 'uncommitted changes' ] \
    || fail "with no scope set, dirt outside the scope is not reported"
ok "no scope: the whole tree, as before"

# The scope is read from the top of the working tree, so the caller spells the
# paths it copies once and does not also have to know which directory inside
# the checkout the guard was handed. `cmake --install` hands it the source root
# and a test could hand it anything.
[ "$(state "$REPO/copied/deep" "$SCOPE")" = clean ] \
    || fail "handed a subdirectory, the scope is read relative to it"
printf 'b\n' > copied/one
[ "$(state "$REPO/not-copied" "$SCOPE")" = 'uncommitted changes' ] \
    || fail "handed a subdirectory outside the scope, the scope is lost"
git checkout -q copied
ok "scope read from the repository root, whichever directory is given"

cd "$SRC"

# ------------------------------------------------------------------- the list
# Every path in it is a path that exists. A scope entry that matches nothing is
# silent — `git status` does not complain about an unmatched pathspec — so a
# renamed directory would quietly stop being watched.
while IFS= read -r path; do
    [ -e "$SRC/$path" ] \
        || fail "app/packaging/installed-paths names $path, which is not in this repository"
done < <(read_list "$LIST")
ok "every path in app/packaging/installed-paths exists"

# And the list is non-empty, because an empty one silently means "the whole
# repository" and would make every assertion above vacuous here.
[ "$(read_list "$LIST" | wc -l)" -gt 0 ] || fail "app/packaging/installed-paths is empty"

# install.sh reads the list rather than carrying a second copy of it. Asserted
# because the reader is three lines of `sed` in an 800-line script and the
# failure mode of deleting them is an install that silently goes back to asking
# about the whole repository — which is not a failure the comparison below
# catches: that one reads the list and the generated CMake, and neither moves
# when install.sh stops reading anything.
#
# Comments stripped before looking, both lines. With them left in, deleting the
# `if` block and leaving the paragraph above it that explains the block was
# enough to keep this green — measured while writing it.
#
# Into a variable first, and `grep -q` against a here-string rather than across
# a pipe. `grep -v ... | grep -q ...` is install.sh's own JAN-900 trap one file
# over: `-q` exits at the first match and closes the pipe, the `grep -v`
# upstream dies of SIGPIPE, and under the `set -o pipefail` at the top of this
# script the pipeline then reports 141 — so a match reads as a failure. It did,
# intermittently, on the second of these two and not the first, because whether
# the writer has finished before the reader exits is a race on a file this size.
INSTALL_CODE="$(grep -v '^[[:space:]]*#' "$SRC/install.sh")"
grep -q 'INSTALL_SOURCE_SCOPE=' <<<"$INSTALL_CODE" \
    || fail "install.sh no longer sets INSTALL_SOURCE_SCOPE"
grep -q 'app/packaging/installed-paths' <<<"$INSTALL_CODE" \
    || fail "install.sh no longer reads app/packaging/installed-paths"
ok "install.sh still reads the list into INSTALL_SOURCE_SCOPE"

# The two installers against each other. `install.sh` reads the list at run
# time; the `cmake --install` path has it baked into the generated install
# script at configure time, which is the artifact compared here rather than the
# CMake that wrote it — the generated file is what actually runs.
#
# `cmake_install.cmake` at the top of the binary directory and not under
# `app/`: this repository configures `app` as the project root, so the install
# rules are the top-level directory's own.
GENERATED="$BUILD/cmake_install.cmake"
[ -r "$GENERATED" ] || fail "$GENERATED is not readable; configure the build first"
sed -n '/^set(ENV{INSTALL_SOURCE_SCOPE} "/,/^")$/p' "$GENERATED" \
    | sed -e '1s/^set(ENV{INSTALL_SOURCE_SCOPE} "//' -e '$d' -e '/^$/d' > "$WORK/cmake-scope"
read_list "$LIST" > "$WORK/shell-scope"
[ -s "$WORK/cmake-scope" ] \
    || fail "the generated $GENERATED sets no INSTALL_SOURCE_SCOPE"
diff -u "$WORK/shell-scope" "$WORK/cmake-scope" \
    || fail "install.sh and the generated cmake_install.cmake disagree about what is installed"
ok "install.sh and cmake --install share one scope"

printf 'install-scope-test: the stamp is scoped to what is installed\n'
