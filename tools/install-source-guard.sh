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
#                holds commits this build does not. `--force` is the escape
#                for a deliberate one-off, and it is recorded as one.
#   the stamp    the commit installed is written beside the payload, as
#                `.installed-from`, so "what is actually on this machine" stops
#                being unanswerable.
#   the report   `--check` reads that stamp back and says how it stands against
#                the current checkout.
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
#   bash install-source-guard.sh --guard  <source dir>
#   bash install-source-guard.sh --record <source dir> <payload dir>
#   bash install-source-guard.sh --describe <source dir>

# Set to anything to skip the guard for one deliberate install. The flag the
# installers spell `--force` sets this, so the shell path and the cmake path —
# which has no flags to pass — have one escape between them rather than two.
: "${INSTALL_SOURCE_GUARD_FORCE:=}"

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
#: One `git status` rather than three commands, because the commit, the branch
#: and whether the tree is clean all come out of `--porcelain=v2 --branch`.
#: Worth the small awkwardness: this runs seven times over for a suite
#: install, and under an agent run's git wrapper a single call is seconds.
install_source_describe() { # install_source_describe <source dir>
    ISG_COMMIT=""; ISG_BRANCH=""; ISG_DIRTY=""

    command -v git >/dev/null 2>&1 || return 1
    local status line
    status="$(git -C "$1" status --porcelain=v2 --branch 2>/dev/null)" || return 1

    while IFS= read -r line; do
        case "$line" in
            '# branch.oid '*)  ISG_COMMIT="${line#\# branch.oid }" ;;
            '# branch.head '*) ISG_BRANCH="${line#\# branch.head }" ;;
            '#'*) ;;
            # Any entry at all: changed, untracked or unmerged. Untracked
            # counts because an installer copies files, not commits — an
            # uncommitted asset lands on the machine just as happily as a
            # committed one, and the stamp would otherwise call that install
            # a commit it is not.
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

#: Refuse to install a tree that `main` has commits beyond. Prints what is
#: missing and what to do about it, then exits 1.
#:
#: Silent and successful when there is nothing to check: no checkout, no
#: `main`, or HEAD already carries it. Silence is deliberate — this runs on
#: every install of every application, and a line of reassurance seven times
#: over is a line people stop reading.
install_source_guard() { # install_source_guard <source dir>
    local src="$1" row name commit behind shown seen=""

    install_source_describe "$src" || return 0

    if [ -n "$INSTALL_SOURCE_GUARD_FORCE" ]; then
        _isg_warn "--force: installing ${ISG_BRANCH:-this tree} without checking it against main."
        return 0
    fi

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
            install_source_guard "$2"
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
            _isg_die "usage: install-source-guard.sh --guard|--record|--describe <source dir> [payload dir]"
            ;;
    esac
fi
