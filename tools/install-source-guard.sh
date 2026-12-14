# shellcheck shell=bash
# install-source-guard.sh — which commit an install came from, and whether that
# commit carries everything `main` carries.
#
# Why this file exists
# --------------------
# Every installer in this collection copies one checkout's build over whatever
# is already in the session's directories. Nothing used to look at what was
# there, so the last run to install won the whole application rather than just
# its own change. Measured on 5 December (JAN-368): the seven applications were
# installed from `jan351-hairline-scrollbars`, and a run twenty minutes later
# installed four of the same seven from `jan310-shared-theme-watch` — which
# took the scroll-bar change off `collectionofapps`, `digitalartist`, `draw`
# and `movie` with no error anywhere, and no way to see it short of grepping
# the installed `.py` files. Nine worktrees were live across this fleet at the
# time, so that is the normal state here and not a freak.
#
# Both runs were right about their own change and both reported success. The
# thing neither could say is the thing this file adds:
#
#   the guard    an install refuses when the tree it is installing from is not
#                a descendant of the repository's `main` — i.e. when `main`
#                holds commits this build does not — and, when it is shown the
#                payload directory, when that tree does not carry the commit
#                already installed there either. The second question is the one
#                `main` cannot answer: two sibling branches each a single
#                commit ahead of `main` both pass the first, and installing
#                either takes the other's work off the machine (JAN-412).
#                `--force` is the escape for a deliberate one-off, and it is
#                recorded as one.
#   the stamp    the commit installed is written beside the payload, as
#                `.installed-from`, so "what is actually on this machine" stops
#                being unanswerable — and, beneath it, the SHA-256 of every
#                file that install wrote, so "has anything happened to it
#                since" stops being unanswerable too (JAN-472).
#   the report   `--check` reads that stamp back and says how it stands against
#                the current checkout.
#
# The commit alone was not enough, and the way it was not enough is worth
# writing down. Both of the guard's questions below are questions about
# commits, and a file somebody edited in the install directory belongs to no
# commit at all: against every commit test here it looks like a routine
# upgrade, so the guard returned 0 and the edit was copied over in silence.
# Measured on JAN-472: four edits made in the installed launcher on 11 December
# between 14:03 and 14:33 survived only because someone happened to notice them
# before the next install ran — and when the next install did run, at 00:21 on
# 12 December, what saved them was a `.bak-` copy made by hand. The manifest is
# what lets a content question be asked at all.
#
# The landing path the guard points at is the one JAN-351 used to get out of
# this by hand: merge `main` into the branch, move `main` to the merge, install
# from there. That was the right answer and nothing enforced it.
#
# One file, three repositories
# ----------------------------
# just-a-collection-of-apps, graphicartist and pagedesigner each install into
# the same two directories, so each needs this, and the file is deliberately
# repo-agnostic — no application name, no destination, no log style of its own
# borrowed from a caller — so the three copies can stay byte-for-byte equal:
#
#   just-a-collection-of-apps/tools/install-source-guard.sh   (sourced by
#       tools/install-common.sh, so all seven applications get it at once)
#   graphicartist/tools/install-source-guard.sh               (install.sh)
#   pagedesigner/tools/install-source-guard.sh                (install.sh, and
#       app/CMakeLists.txt for the `cmake --install` path)
#
# tools/test-install-guard.sh here is the suite for all three.
#
# A library and a command
# -----------------------
# Sourced, it defines the functions below. Run, it serves the same three jobs
# to a caller that cannot source bash — `cmake --install`, which reaches it
# through `install(CODE)`:
#
#   bash install-source-guard.sh --guard  <source dir> [payload dir...]
#   bash install-source-guard.sh --record <source dir> <payload dir>
#   bash install-source-guard.sh --describe <source dir>
#
# Either way the caller is expected to set INSTALL_SOURCE_SCOPE to the paths it
# copies — see below for why, and what happens when it does not.

# Set to anything to skip the guard for one deliberate install. The flag the
# installers spell `--force` sets this, so the shell path and the cmake path —
# which has no flags to pass — have one escape between them rather than two.
: "${INSTALL_SOURCE_GUARD_FORCE:=}"

# The paths this installer actually copies, one per line, each read from the
# repository root. Empty — the default — means the whole repository.
#
# It exists because the whole repository is the wrong question in a repository
# that holds more than one application. `install_source_describe` below asks
# whether the tree is clean, the answer goes into the stamp as `state:`, and
# `--check` turns a dirty state into "the files are not necessarily that
# commit's". Asked of the whole repository that sentence is false far more often
# than it is true: measured on JAN-488, `draw`, `paint` and `pagecreator` were
# installed from `main` at f4003c5, every installed file in all three was
# byte-identical to f4003c5, and all three stamps said `uncommitted changes` —
# because `apps/collectionofapps/collectionofapps.py` had live work in it, which
# none of the three copies. Seven applications and work in flight somewhere
# nearly always means no application can reach a clean `--check`, and a guard
# that always reports a problem is one the eye learns to skip.
#
# An environment variable rather than a parameter because the two callers are
# not alike: a shell installer sources this file and sets it, and the
# `cmake --install` path reaches the command below through `install(CODE)` and
# has no way to pass arguments — the same reason INSTALL_SOURCE_GUARD_FORCE is
# one. Unset is the behaviour this file shipped with, which is also the right
# answer for a repository that is a single application.
: "${INSTALL_SOURCE_SCOPE:=}"

ISG_STAMP_NAME=".installed-from"

_isg_say()  { printf '\033[1;36m::\033[0m %s\n' "$*"; }
_isg_warn() { printf '\033[1;33m!!\033[0m %s\n' "$*" >&2; }
_isg_die()  { printf '\033[1;31mxx\033[0m %s\n' "$*" >&2; exit 1; }

#: Describe the checkout at $1 into ISG_COMMIT / ISG_BRANCH / ISG_DIRTY.
#: Returns 1, with every variable empty, when there is no checkout to
#: describe — an application directory copied out on its own, a release
#: tarball, or a machine with no git. That is not an error: those are real ways
#: to install this software, and the guard has nothing to say about them.
#:
#: ISG_DIRTY is asked of INSTALL_SOURCE_SCOPE when that is set, and of the whole
#: repository when it is not. The commit and the branch are properties of the
#: checkout and are unaffected either way: `--branch` prints its headers whether
#: or not a pathspec follows.
#:
#: One `git status` rather than three commands, because the commit, the branch
#: and whether the tree is clean all come out of `--porcelain=v2 --branch`.
#: Worth the small awkwardness: this runs seven times over for a suite
#: install, and under an agent run's git wrapper a single call is seconds.
install_source_describe() { # install_source_describe <source dir>
    ISG_COMMIT=""; ISG_BRANCH=""; ISG_DIRTY=""

    command -v git >/dev/null 2>&1 || return 1
    local status line
    local -a scope=()
    while IFS= read -r line; do
        [ -n "$line" ] || continue
        # `:/` is git's "from the top of the working tree" pathspec, so a caller
        # spells the path it copies once and does not also have to know which
        # directory inside the checkout this function was handed.
        scope+=(":/$line")
    done <<EOF
$INSTALL_SOURCE_SCOPE
EOF

    if [ "${#scope[@]}" -gt 0 ]; then
        status="$(git -C "$1" status --porcelain=v2 --branch -- "${scope[@]}" 2>/dev/null)" || return 1
    else
        status="$(git -C "$1" status --porcelain=v2 --branch 2>/dev/null)" || return 1
    fi

    while IFS= read -r line; do
        case "$line" in
            '# branch.oid '*)  ISG_COMMIT="${line#\# branch.oid }" ;;
            '# branch.head '*) ISG_BRANCH="${line#\# branch.head }" ;;
            '#'*) ;;
            # Any entry at all: changed, untracked or unmerged. Untracked
            # counts because an installer copies files, not commits — an
            # uncommitted asset lands on the machine just as happily as a
            # committed one, and the stamp would otherwise call that install
            # a commit it is not. That argument holds inside a scope exactly as
            # it held across the whole tree, which is why the scope narrows
            # which paths are looked at and not which kinds of entry count.
            ?*) ISG_DIRTY=1 ;;
        esac
    done <<EOF
$status
EOF

    # An unborn branch has no commit to install, let alone to compare.
    case "$ISG_COMMIT" in
        ''|'(initial)') ISG_COMMIT=""; ISG_BRANCH=""; ISG_DIRTY=""; return 1 ;;
    esac
    return 0
}

#: Echo `  <sha256>  <relative path>` for every file under a payload, sorted by
#: path and indented by two spaces so that the stamp's `field: value` header
#: stays unambiguous no matter what a payload file is called.
#:
#: Three things are left out, and each of them would otherwise make an
#: untouched install report itself as edited on the very next run:
#:
#:   the stamp   written after the files it describes, so it cannot describe
#:               itself.
#:   bytecode    Python rewrites a .pyc under the install directory the first
#:               time the app imports anything bundled beside it, so those
#:               bytes change with no edit anywhere. --check already skips it
#:               for the same reason: comparing it reported "2 problem(s)"
#:               against an install that was byte-for-byte correct (JAN-246),
#:               and a guard that cries wolf gets switched off.
#:   venv/       the private PySide6 environment an installer builds inside the
#:               payload when the machine has no system PySide6. ~150 MB of
#:               pip's output, generated rather than installed, and hashing it
#:               would cost more than the rest of every payload here together.
#:
#: One `sha256sum` over the whole list rather than one per file: the largest
#: payload in this fleet is 1,502 files, and 1,502 processes to answer one
#: question is how a check ends up too slow to leave switched on.
_isg_payload_manifest() { # _isg_payload_manifest <payload dir>
    ( cd "$1" 2>/dev/null || exit 0
      find . -type f \
          ! -name "$ISG_STAMP_NAME" \
          ! -name '*.pyc' \
          ! -path '*/__pycache__/*' \
          ! -path './venv/*' \
          -print0 2>/dev/null \
        | xargs -0 -r sha256sum 2>/dev/null \
        | sed -E 's|^([0-9a-f]{64})  \./|  \1  |' \
        | LC_ALL=C sort -k2 )
}

#: Echo `<sha256>  <relative path>` for every file the stamp beside a payload
#: recorded, unindented. Nothing at all for a stamp written before this
#: existed — which every install on this machine carried when it was written,
#: and which callers have to tell apart from "recorded, and nothing changed".
install_source_stamp_manifest() { # install_source_stamp_manifest <payload dir>
    local file="$1/$ISG_STAMP_NAME"
    [ -f "$file" ] || return 0
    sed -n 's/^  \([0-9a-f]\{64\}\)  /\1  /p' "$file"
}

#: Echo the relative path of every payload file whose bytes are no longer the
#: bytes that install wrote there. One line per file; nothing when the payload
#: is untouched, when it carries no stamp, or when its stamp predates the
#: manifest.
#:
#: Only files the manifest recorded AND that are still present are compared,
#: which is `--ignore-missing` doing the second half. Deliberately not a
#: complete audit of the directory:
#:
#:   a file that has gone      an uninstall, or a half-finished install. Real,
#:                             but not this question, and reporting it would
#:                             fire on the `rm -rf` half of every reinstall.
#:   a file that is new        the hand-made `.bak-before-<thing>-<stamp>`
#:                             copies this convention already produces — nine
#:                             of them in one payload directory here. Calling
#:                             those a problem would make the guard complain
#:                             about the very habit that has been saving the
#:                             edits it is trying to protect.
#:
#: What is left is exactly the question an installer is about to act on: I am
#: about to overwrite this file; does it still hold what I put there?
#:
#: `|| true` on the subshell, and it is load-bearing rather than tidy.
#: `sha256sum --check` exits 1 when a checksum does not match — which here is
#: the ANSWER, not an error — and every installer in this fleet runs under
#: `set -e`, where letting that status out of the function kills the caller at
#: the assignment. Measured on the first run of this against an edited payload:
#: `install.sh` exited 1 having printed not one character, stdout or stderr.
install_source_edited_files() { # install_source_edited_files <payload dir>
    local manifest
    manifest="$(install_source_stamp_manifest "$1")"
    [ -n "$manifest" ] || return 0
    ( cd "$1" 2>/dev/null || exit 0
      printf '%s\n' "$manifest" \
        | sha256sum --check --quiet --ignore-missing 2>/dev/null \
        | sed -n 's/: FAILED$//p' ) || true
}

#: Echo the worktree's root, or nothing. A second git call, so it is asked for
#: only by the stamp, which is the one thing that wants it: nine worktrees of
#: three repositories were live on this machine when JAN-368 was written, and
#: "which checkout did this come from" is half the answer to "why is the
#: scroll-bar change gone".
_isg_worktree_root() { # _isg_worktree_root <source dir>
    git -C "$1" rev-parse --show-toplevel 2>/dev/null || true
}

#: Echo the references HEAD must carry, as `<name> <commit>` lines: `main` when
#: the repository has one, and `origin/main` when it differs from it.
#:
#: Both, because the two go stale in opposite directions and a fleet does one
#: or the other. Here `main` is moved by local merges and `origin/main` trails
#: it, so the remote ref costs one comparison and says nothing. On a machine
#: that lands by pulling, `main` is the stale one and the remote ref is the
#: whole question. Each is tested against HEAD on its own, which needs no
#: comparison between the two: a HEAD that carries `main` carries anything
#: `main` already contains.
#:
#: One `for-each-ref` rather than two `rev-parse --verify`, and its default
#: sort by full refname puts refs/heads/main ahead of refs/remotes/origin/main,
#: which is the order to report them in.
_isg_reference_commits() { # _isg_reference_commits <source dir>
    git -C "$1" for-each-ref --format='%(refname:short) %(objectname)' \
        refs/heads/main refs/remotes/origin/main 2>/dev/null || true
}

#: Refuse to install over a payload whose own commit this tree does not carry.
#: Prints what would be lost and what to do about it, then exits 1.
#:
#: This is the question `main` cannot answer, and the reason JAN-412 exists.
#: Measured on JAN-366: `~/.local/bin/pagedesigner` was installed at 22:08 from
#: `jan-369-sizing-readout`, which was `main` + one unlanded commit — 1 ahead,
#: 0 behind. `jan-351-hairline-scrollbars` was also `main` + one, also 0
#: behind, so it passed the check above with nothing to say; installing it
#: would have taken JAN-369's sizing readout off the machine, off a card
#: already marked `done`. Two siblings each 1 ahead are both descendants of
#: `main` and neither is a descendant of the other, so branch topology against
#: `main` is structurally blind to the pair. Only the artifact knows: the stamp
#: beside the payload names the commit that is actually installed, and that is
#: the commit this tree has to carry.
#:
#: Silent when there is nothing to compare — no payload, no stamp, or the
#: stamped commit is already an ancestor of this tree (a routine upgrade, which
#: is most installs).
#:
#: Reports rather than refuses, deliberately, in the two cases it cannot
#: evaluate:
#:
#:   no stamp    every install already on this machine predates the stamp, so
#:               refusing here would refuse the first install of the fix that
#:               introduces it. _isg_unstamped_report() compares content
#:               instead, which is a hint and not a proof.
#:   not ours    a commit this repository does not have at all — a payload from
#:               Jan's own clone (JAN-315), or from a branch since rewritten or
#:               deleted. Unprovable either way, and the guard's own scar is
#:               that one that cries wolf gets forced past and then is not a
#:               guard.
_isg_guard_against_installed() { # _isg_guard_against_installed <source dir> <payload dir>
    local src="$1" payload="$2" installed branch state ahead

    [ -d "$payload" ] || return 0
    installed="$(install_source_stamp_field "$payload" commit)"
    if [ -z "$installed" ]; then
        _isg_unstamped_report "$src" "$payload"
        return 0
    fi

    # Content first, and before either of the two `return 0`s below. Both of
    # those are commit tests, and an edit made in the install directory is in
    # no commit — so reinstalling the very commit that is installed, which is
    # the most routine thing anyone does here, took the short circuit on the
    # next line and overwrote the edit without a word. That is JAN-472, and it
    # is the one case in this file that the stamp made WORSE: an unstamped
    # payload at least got the content comparison in _isg_unstamped_report.
    _isg_report_edited_payload "$payload"

    [ "$installed" = "$ISG_COMMIT" ] && return 0
    git -C "$src" merge-base --is-ancestor "$installed" "$ISG_COMMIT" 2>/dev/null && return 0

    branch="$(install_source_stamp_field "$payload" branch)"
    state="$(install_source_stamp_field "$payload" state)"

    if ! git -C "$src" rev-parse --verify --quiet "$installed^{commit}" >/dev/null 2>&1; then
        _isg_warn "What is installed came from $installed (${branch:-unknown branch}), which is not"
        _isg_warn "a commit in this repository, so whether this tree carries it cannot be checked."
        _isg_warn "Installing anyway. If that payload came from another clone, land its work here first."
        return 0
    fi

    ahead="$(git -C "$src" rev-list --count "$ISG_COMMIT..$installed" 2>/dev/null || echo '?')"
    _isg_warn "This tree does not carry what is already installed."
    _isg_warn ""
    _isg_warn "  installing from   ${ISG_BRANCH:-(detached)} at ${ISG_COMMIT:0:7}"
    _isg_warn "  already installed ${branch:-(detached)} at ${installed:0:7}${state:+, $state}"
    _isg_warn "  $ahead commit(s) only the installed build has:"
    _isg_warn ""
    local row shown=0
    while IFS= read -r row; do
        [ -n "$row" ] || continue
        if [ "$shown" -ge 10 ]; then
            _isg_warn "      ...and $((ahead - 10)) more"
            break
        fi
        _isg_warn "      $row"
        shown=$((shown + 1))
    done <<EOF
$(git -C "$src" log --oneline --no-decorate "$ISG_COMMIT..$installed" 2>/dev/null)
EOF
    _isg_warn ""
    _isg_warn "Both branches carry everything main carries, so the main check above had nothing"
    _isg_warn "to say — and installing this would still take those commits off this machine."
    _isg_warn "That is JAN-412, and it is why this stopped."
    _isg_warn ""
    _isg_warn "Land it first — the path JAN-366 took by hand:"
    _isg_warn "  git log --oneline ${ISG_COMMIT:0:7}..${installed:0:7}   # what is only in the installed build"
    _isg_warn "  git merge ${branch:-${installed:0:7}}   # bring it into this branch, move \`main\` to the"
    _isg_warn "                      # merge, and install from there"
    _isg_warn ""
    _isg_warn "Or install this tree deliberately, and have the stamp say so:"
    _isg_warn "  install.sh --force   — or INSTALL_SOURCE_GUARD_FORCE=1 for \`cmake --install\`"
    _isg_die  "refusing to install ${ISG_BRANCH:-this tree} over a build this tree does not carry."
}

#: Say that the install directory holds changes made after it was installed,
#: and name the files. Nothing when it does not, or when the stamp predates the
#: manifest. Never exits.
#:
#: Reports rather than refuses, for now, and that is a decision pending rather
#: than a judgement: whether this becomes a refusal with `--force` as the
#: escape, or a copy to `<name>.bak-before-install-<stamp>` before the
#: overwrite, is JAN-472's open question for Jan. Both need this detection and
#: neither is satisfied by it alone, so the honest interim is to say the thing
#: the installer used to say nothing about — the install still proceeds, and
#: these lines still scroll past.
#:
#: `--check` is the one that can afford to be thorough about this, because it
#: has a reference build of this checkout to diff against and no install to get
#: on with. This is the version for the three seconds before an overwrite.
_isg_report_edited_payload() { # _isg_report_edited_payload <payload dir>
    local payload="$1" edited count rel shown=0
    edited="$(install_source_edited_files "$payload")"
    [ -n "$edited" ] || return 0
    count="$(printf '%s\n' "$edited" | grep -c . || true)"

    _isg_warn "What is installed has been EDITED since it was installed."
    _isg_warn ""
    _isg_warn "  $count file(s) under $payload no longer hold what was put there:"
    while IFS= read -r rel; do
        [ -n "$rel" ] || continue
        if [ "$shown" -ge 10 ]; then
            _isg_warn "      ...and $((count - 10)) more"
            break
        fi
        _isg_warn "      $rel"
        shown=$((shown + 1))
    done <<EOF
$edited
EOF
    _isg_warn ""
    _isg_warn "Those changes are in no commit — they were made in the install directory, not"
    _isg_warn "in a checkout — so this install is about to copy over the only copy of them."
    _isg_warn "Read them before you let it: \`install.sh --check\` diffs each one against what"
    _isg_warn "this checkout would install, and says nothing about the files that are fine."
    _isg_warn ""
}

#: Say what can be said about a payload with no stamp: when it was installed,
#: and whether its files match what this tree would install. Echoes nothing
#: that would read as a refusal, and never exits.
#:
#: Content, not topology, because there is no commit to do topology with. The
#: comparison is deliberately conservative: it indexes this checkout's TRACKED
#: files by basename and only compares a payload file whose basename occurs
#: exactly once in the index, so an ambiguous match (`main.py`, which seven
#: applications here each have) is counted as not comparable rather than
#: guessed at. A Qt payload is built binaries with no counterpart in the source
#: tree at all, so it compares nothing and says so in one line rather than
#: implying the install is unexamined.
_isg_unstamped_report() { # _isg_unstamped_report <source dir> <payload dir>
    local src="$1" payload="$2" installed_at same=0 differ=0 uncomparable=0
    local rel base path hits

    installed_at="$(find "$payload" -type f -newer "$payload" -printf '%TY-%Tm-%Td %TH:%TM\n' 2>/dev/null \
        | sort -r | head -1)"
    [ -n "$installed_at" ] || installed_at="$(date -r "$payload" '+%Y-%m-%d %H:%M' 2>/dev/null)"

    local index
    index="$(git -C "$src" ls-files 2>/dev/null)" || index=""

    while IFS= read -r rel; do
        [ -n "$rel" ] || continue
        [ "$rel" = "$ISG_STAMP_NAME" ] && continue
        base="${rel##*/}"
        hits="$(printf '%s\n' "$index" | grep -c "/${base}\$\\|^${base}\$" 2>/dev/null || true)"
        if [ "${hits:-0}" != 1 ]; then
            uncomparable=$((uncomparable + 1))
            continue
        fi
        path="$(printf '%s\n' "$index" | grep -m1 "/${base}\$\\|^${base}\$")"
        if cmp -s "$payload/$rel" "$src/$path"; then
            same=$((same + 1))
        else
            differ=$((differ + 1))
        fi
    done <<EOF
$(cd "$payload" 2>/dev/null && find . -type f -printf '%P\n' 2>/dev/null | head -400)
EOF

    _isg_warn "What is installed carries no $ISG_STAMP_NAME, so which commit it came from is not"
    _isg_warn "recorded and this install cannot be checked against it. Installing anyway${installed_at:+ — the}"
    [ -n "$installed_at" ] && _isg_warn "payload there was last written $installed_at."
    if [ "$differ" -gt 0 ]; then
        _isg_warn "By content: $differ file(s) there differ from what this tree would install, $same match"
        _isg_warn "($uncomparable not comparable). Some of those differences may be work that only exists"
        _isg_warn "in the installed build — \`install.sh --check\` reports them one by one."
    elif [ "$same" -gt 0 ]; then
        _isg_warn "By content: all $same comparable file(s) match what this tree would install."
    fi
    # What the stamp this install writes will actually buy, said specifically.
    # It used to say "so the next one is checked properly", which for the case
    # above was false and pointing the wrong way: a stamp used to record only
    # the commit, and recording it was what took this content comparison off
    # the next run — so the one install this report appeared on was the last
    # one that would ever check the content (JAN-472). The stamp records the
    # files too now, so the reassurance is true; it is spelled out rather than
    # asserted, because the previous wording was believed.
    _isg_warn "This install records the stamp — the commit AND the SHA-256 of every file it"
    _isg_warn "writes — so an edit made here afterwards is reported next time, not copied over."
}

#: Refuse to install a tree that `main` has commits beyond, or that does not
#: carry the commit already installed. Prints what is missing and what to do
#: about it, then exits 1.
#:
#: Two questions, not one, and they are blind to different things:
#:
#:   against main              a branch that `main` has moved past (JAN-368).
#:   against what is installed two siblings each 1 ahead of `main`, where both
#:                             pass the first question (JAN-412).
#:
#: The payload directories are optional, and every caller that has one should
#: pass it: without one only the first question can be asked, which is the
#: behaviour this file shipped with.
#:
#: Silent and successful when there is nothing to check: no checkout, no
#: `main`, no payload, or HEAD already carries all of it. Silence is deliberate
#: — this runs on every install of every application, and a line of reassurance
#: seven times over is a line people stop reading.
install_source_guard() { # install_source_guard <source dir> [payload dir...]
    local src="$1" row name commit behind shown seen="" payload
    shift

    install_source_describe "$src" || return 0

    if [ -n "$INSTALL_SOURCE_GUARD_FORCE" ]; then
        _isg_warn "--force: installing ${ISG_BRANCH:-this tree} without checking it against main"
        _isg_warn "         or against what is already installed."
        return 0
    fi

    # The installed build first. It is the more specific question and the one
    # that names work that is live on this machine right now; `main` holding
    # commits is a condition, but a payload being overwritten is a loss.
    for payload in "$@"; do
        [ -n "$payload" ] || continue
        _isg_guard_against_installed "$src" "$payload"
    done

    while IFS=' ' read -r name commit; do
        [ -n "$commit" ] || continue
        # `main` and `origin/main` at the same commit are one question, and
        # asking it twice costs a git call for nothing.
        case "$seen" in *"$commit"*) continue ;; esac
        seen="$seen $commit"
        if [ "$commit" = "$ISG_COMMIT" ] || \
           git -C "$src" merge-base --is-ancestor "$commit" "$ISG_COMMIT" 2>/dev/null; then
            continue
        fi

        behind="$(git -C "$src" rev-list --count "$ISG_COMMIT..$commit" 2>/dev/null || echo '?')"
        _isg_warn "This tree does not carry everything $name carries."
        _isg_warn ""
        _isg_warn "  installing from   ${ISG_BRANCH:-(detached)} at ${ISG_COMMIT:0:7}"
        _isg_warn "  $name has $behind commit(s) this build does not:"
        shown=0
        while IFS= read -r row; do
            [ -n "$row" ] || continue
            if [ "$shown" -ge 10 ]; then
                _isg_warn "      ...and $((behind - 10)) more"
                break
            fi
            _isg_warn "      $row"
            shown=$((shown + 1))
        done <<EOF
$(git -C "$src" log --oneline --no-decorate "$ISG_COMMIT..$commit" 2>/dev/null)
EOF
        _isg_warn ""
        _isg_warn "Installing this would take those changes off this machine without saying so:"
        _isg_warn "an installer here copies one checkout over whatever is already installed, so"
        _isg_warn "the last run to install wins the whole application and not just its own change."
        _isg_warn "That is JAN-368, and it is why this stopped."
        _isg_warn ""
        _isg_warn "Land it first — the path JAN-351 took:"
        _isg_warn "  git merge $name     # bring $name into this branch, then move"
        _isg_warn "                      # \`main\` to the merge and install from there"
        _isg_warn ""
        _isg_warn "Or install this tree deliberately, and have the stamp say so:"
        _isg_warn "  install.sh --force   — or INSTALL_SOURCE_GUARD_FORCE=1 for \`cmake --install\`"
        _isg_die  "refusing to install ${ISG_BRANCH:-this tree} over a newer $name."
    done <<EOF
$(_isg_reference_commits "$src")
EOF
}

#: Write <payload dir>/.installed-from: the commit this install came from, in
#: the one place that travels with the files rather than with the checkout that
#: produced them. Four worktrees of one repository all answer `--version` the
#: same way; only the installed tree can say which of them is on the machine.
#:
#: Does nothing when there is no checkout to describe, and nothing when the
#: payload directory does not exist — it is called after the payload is
#: written, so a missing one means the install did not get that far.
install_source_record() { # install_source_record <source dir> <payload dir>
    local payload="$2" root
    install_source_describe "$1" || return 0
    [ -d "$payload" ] || return 0
    root="$(_isg_worktree_root "$1")"

    {
        printf 'commit: %s\n' "$ISG_COMMIT"
        printf 'branch: %s\n' "${ISG_BRANCH:-(detached)}"
        printf 'state: %s\n'  "$([ -n "$ISG_DIRTY" ] && echo 'uncommitted changes' || echo clean)"
        printf 'installed: %s\n' "$(date -u '+%Y-%m-%dT%H:%M:%SZ')"
        printf 'source: %s\n' "$root"
        printf 'guard: %s\n'  "$([ -n "$INSTALL_SOURCE_GUARD_FORCE" ] && echo 'forced past main (--force)' || echo 'carries main')"
        # And what the files were, under a header so that a human reading the
        # stamp knows where the prose stops. The commit above says where the
        # payload came from; these lines are the only record of what it
        # actually consisted of, and the only thing a later run can hold an
        # edited install directory up against (JAN-472).
        printf 'files:\n'
        _isg_payload_manifest "$payload"
    } > "$payload/$ISG_STAMP_NAME"
    chmod 644 "$payload/$ISG_STAMP_NAME"
}

#: Echo one field of a stamp, or nothing. `commit` is the field everything
#: wants; the rest are there so a report can quote them without re-parsing.
install_source_stamp_field() { # install_source_stamp_field <payload dir> <field>
    local file="$1/$ISG_STAMP_NAME"
    [ -f "$file" ] || return 0
    sed -n "s/^$2: //p" "$file" | head -1
}

#: Append to the array named by $3 what is worth saying about the commit this
#: payload was installed from, against the checkout at $1. Nothing when they
#: agree.
#:
#: A payload with no stamp at all is NOT reported here. Every install already
#: on this machine predates the stamp, and a --check that cries wolf gets
#: ignored along with its real findings — the installers' own scar, from the
#: run where comparing generated bytecode reported two problems against an
#: install that was byte-for-byte correct. install_source_check_note() below is
#: for that case: said once, as a note, not counted as a problem.
install_source_check() { # install_source_check <source dir> <payload dir> <array name>
    local src="$1" payload="$2"
    local -n _out="$3"
    local installed branch state ahead behind

    installed="$(install_source_stamp_field "$payload" commit)"
    [ -n "$installed" ] || return 0
    install_source_describe "$src" || return 0

    branch="$(install_source_stamp_field "$payload" branch)"
    state="$(install_source_stamp_field "$payload" state)"

    if [ "$installed" = "$ISG_COMMIT" ]; then
        # Same commit, but installed out of a tree with edits in it. The file
        # comparison beside this one is the authority on what is actually
        # installed; this says why it may disagree with the commit named.
        if [ "$state" != "clean" ]; then
            _out+=("what is installed came from ${installed:0:7} with $state — the files are not necessarily that commit's")
        fi
        return 0
    fi

    # The relation, not just the difference: "behind" is a routine upgrade,
    # "diverged" is JAN-368 — another branch's install sitting on this machine.
    if git -C "$src" merge-base --is-ancestor "$installed" "$ISG_COMMIT" 2>/dev/null; then
        behind="$(git -C "$src" rev-list --count "$installed..$ISG_COMMIT" 2>/dev/null || echo '?')"
        _out+=("what is installed came from ${installed:0:7} ($branch), $behind commit(s) behind this checkout — run install.sh")
    elif git -C "$src" merge-base --is-ancestor "$ISG_COMMIT" "$installed" 2>/dev/null; then
        ahead="$(git -C "$src" rev-list --count "$ISG_COMMIT..$installed" 2>/dev/null || echo '?')"
        _out+=("what is installed came from ${installed:0:7} ($branch), $ahead commit(s) AHEAD of this checkout — installing from here would take that work off this machine")
    else
        # A commit this repository does not have at all, which both of the
        # tests above also fail. Said plainly, because it is not a divergence
        # and counting the commits either way would be printing "?" twice and
        # calling it a measurement. A payload from a branch that has since been
        # rewritten or deleted looks like this, and so does one from a
        # different clone of the same project.
        if ! git -C "$src" rev-parse --verify --quiet "$installed^{commit}" >/dev/null 2>&1; then
            _out+=("what is installed came from $installed ($branch), which is not a commit in this repository")
            return 0
        fi
        ahead="$(git -C "$src" rev-list --count "$ISG_COMMIT..$installed" 2>/dev/null || echo '?')"
        behind="$(git -C "$src" rev-list --count "$installed..$ISG_COMMIT" 2>/dev/null || echo '?')"
        _out+=("what is installed came from ${installed:0:7} ($branch), which has DIVERGED from this checkout: $ahead commit(s) only it has, $behind only this one has")
    fi
}

#: Echo one line about a payload that carries no stamp, or nothing. For a
#: caller to print beside its report rather than count among its problems.
install_source_check_note() { # install_source_check_note <payload dir>
    [ -d "$1" ] || return 0
    [ -f "$1/$ISG_STAMP_NAME" ] && return 0
    printf 'this install predates %s, so which commit it came from is not recorded — the next install.sh records it\n' \
        "$ISG_STAMP_NAME"
}

#: Echo what a --where or a report should show for the installed commit.
install_source_report() { # install_source_report <payload dir>
    local commit branch state
    commit="$(install_source_stamp_field "$1" commit)"
    if [ -z "$commit" ]; then
        printf '  %-14s %s\n' 'installed from' 'not recorded (install.sh records it)'
        return 0
    fi
    branch="$(install_source_stamp_field "$1" branch)"
    state="$(install_source_stamp_field "$1" state)"
    printf '  %-14s %s\n' 'installed from' "${commit:0:12} ($branch)"
    [ "$state" = clean ] || printf '  %-14s   %s\n' '' "with $state"
}

# ---- run as a command ------------------------------------------------------
# For `cmake --install`, which reaches this through `install(CODE)` and cannot
# source bash. Sourced, this block does nothing.
if [ "${BASH_SOURCE[0]}" = "${0}" ]; then
    case "${1:-}" in
        --guard)
            [ -n "${2:-}" ] || _isg_die "--guard needs a source directory"
            # Any further arguments are payload directories, and an empty one
            # is dropped rather than treated as the current directory: the
            # `cmake --install` caller passes its payload path unconditionally
            # and leaves it empty for a DESTDIR build, where the staging
            # directory is not what is installed on this machine and has
            # nothing to say about it.
            shift
            install_source_guard "$@"
            ;;
        --record)
            [ -n "${3:-}" ] || _isg_die "--record needs a source directory and a payload directory"
            install_source_record "$2" "$3"
            ;;
        --describe)
            [ -n "${2:-}" ] || _isg_die "--describe needs a source directory"
            if install_source_describe "$2"; then
                printf 'commit: %s\nbranch: %s\nstate: %s\nsource: %s\n' \
                    "$ISG_COMMIT" "${ISG_BRANCH:-(detached)}" \
                    "$([ -n "$ISG_DIRTY" ] && echo 'uncommitted changes' || echo clean)" \
                    "$(_isg_worktree_root "$2")"
            else
                echo 'not a git checkout'
            fi
            ;;
        *)
            _isg_die "usage: install-source-guard.sh --guard|--record|--describe <source dir> [payload dir...]"
            ;;
    esac
fi
