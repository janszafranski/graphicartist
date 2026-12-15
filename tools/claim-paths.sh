#!/usr/bin/env bash
# just a... GRAPHICartist — say which files this run is going to write.
#
#   tools/claim-paths.sh app/src/CanvasView.cpp app/tests/tst_shell.cpp
#   tools/claim-paths.sh --add docs/UI-SPEC.md
#   tools/claim-paths.sh --list
#   tools/claim-paths.sh --release
#
# This is the other half of the build lock, for the fault flock cannot see.
#
# On 2026-12-05 two agents were editing one checkout. One of them was part way
# through adding two test slots to app/tests/tst_shell.cpp when the other ran
# `git add app/tests/tst_shell.cpp` for an unrelated change. That stages the
# whole file, so the half-written slots would have gone into somebody else's
# commit, under somebody else's task, and *neither* side would have been told.
# It was caught because a diffstat disagreed with itself between two readings of
# the same file — 108 changed lines, then 217. Nothing but luck caught it. The
# same thing happened again seven minutes later with nine files.
#
# Why a lock does not fix this. A build lock works because a build is an
# interval: you take the lock, you build, you release. Editing is not an
# interval — a run holds its files open across its whole life, and the thing
# that goes wrong is not two writers at one instant but one writer staging
# another writer's work. No lock a well-behaved caller can take makes
# `git add <path>` safe while somebody else is editing that path.
#
# What does work is saying so out loud. A claim is a note in the shared .git
# directory: this run owns these paths. Two things then become possible that
# were not before. A second run that claims the same path is told who has it,
# at claim time, before either of them has done any damage. And the pre-commit
# hook can refuse a commit that stages a path belonging to a run still working
# on it — which is exactly the commit that would have corrupted two histories
# at once.
#
# Claiming is voluntary; honouring a claim is not. A run that claims nothing is
# unaffected by this script and gets no protection of its own, but it still
# cannot commit over somebody else's claim. So the guard is worth having from
# the first run that uses it, and does not have to be adopted everywhere at
# once to start working.
#
# The claims live in the shared .git directory, so there is one registry per
# repository and every worktree of it sees the same one. That matters when
# runs do get their own checkout: two worktrees of the same repository share
# nothing in the tree, but a run can still stage a file on a branch another run
# is working on, and the two of them are the same mistake.
set -euo pipefail

# Two of the two things here come from different places, and that is the point.
# `top` — what the paths on the command line are relative to — comes from the
# caller's cwd, because the caller's worktree is what those paths mean.
# `claims_dir` comes from *this script's own* repository, because that is the
# registry its claims belong in and the only one this repository's pre-commit
# hook reads.
#
# Taking both from cwd was the JAN-611 fault. The two app repositories share most
# of their path names — app/src/MainWindow.cpp, docs/UI-SPEC.md, spec/ui-spec.json
# — so a run sitting in the pagedesigner checkout, invoking graphicartist's
# tools/claim-paths.sh by path, filed graphicartist's claims into pagedesigner's
# registry: fifteen pagedesigner paths locked against a run that never touched
# them, and the files it was really editing left with no guard at all. Both
# halves switch themselves off that way, because a run that claims nothing is
# also exempt from the hook's "staged outside your own claim" check. Silently,
# and in the dangerous direction.
#
# Still no `cd` to the script's own directory, unlike the rest of tools/: this
# script is also installed into the shared .git directory by
# tools/install-githooks.sh, so that a checkout on a branch predating it can
# still be told what holds a path, and from there `dirname $0/..` is the main
# worktree rather than the caller's. A git *dir* does not have that problem —
# `rev-parse` run from inside a .git directory still answers for its own
# repository — so one lookup covers both of the script's homes.
self_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd -P)"
script_git_dir="$(git -C "$self_dir" rev-parse --path-format=absolute --git-common-dir 2>/dev/null || true)"
cwd_git_dir="$(git rev-parse --path-format=absolute --git-common-dir 2>/dev/null || true)"

# Refuse rather than guess. Every worktree of one repository shares a common dir,
# so linked worktrees agree here and only a genuinely different repository trips
# this — which is exactly the case where carrying on writes the claim into a
# registry nobody will read it from.
refuse_foreign_repo() {
    printf '%s: refusing — this claim would not land in its own repository.\n\n' "${0##*/}" >&2
    printf '    this script belongs to   %s\n' "${script_git_dir:-<not a git repository>}" >&2
    printf '    you are standing in      %s\n' "${cwd_git_dir:-<not a git repository>}" >&2
    cat >&2 <<'EOF'

A claim protects something only if it lands in the registry that repository's
pre-commit hook reads. Written anywhere else it locks paths nobody is editing
and leaves the ones you are editing unguarded, with no error on either side.

Run the claim script belonging to the repository you are working in, from a
checkout of that repository.
EOF
    exit 2
}

[ -n "$script_git_dir" ] && [ -n "$cwd_git_dir" ] || refuse_foreign_repo
[ "$(realpath -m -- "$script_git_dir")" = "$(realpath -m -- "$cwd_git_dir")" ] || refuse_foreign_repo

top="$(git rev-parse --show-toplevel)"
claims_dir="$script_git_dir/paperclip-claims"

# A claim this old is from a run that is not coming back. Runs here last
# minutes to an hour; a full build is 45-60 of them, so the window is generous
# on purpose. Nothing reaps these files otherwise, and a claim nobody clears
# would lock a path out of the repository forever.
stale_after="${GRAPHICARTIST_CLAIM_TTL_HOURS:-8}"

# Who is claiming. Paperclip gives every run an id; outside Paperclip the user
# name is identity enough, since a person is one worker. Not a pid either way:
# the id has to be the same for this script and for the hook that reads what it
# wrote, and those are different processes.
run_id="${PAPERCLIP_RUN_ID:-local-$(id -un)}"
run_id="${run_id//[^A-Za-z0-9._-]/_}"
claim_file="$claims_dir/$run_id.claim"

# --- helpers ---------------------------------------------------------------

# Paths in a claim are repo-relative, because that is what `git diff --cached`
# reports and the hook compares the two directly. -m so a file that does not
# exist yet can be claimed, which is the common case: you claim before you write.
to_repo_relative() {
    local p="$1" abs
    case "$p" in
        /*) abs="$p" ;;
        *)  abs="$PWD/$p" ;;
    esac
    realpath --relative-to="$top" -m -- "$abs"
}

claim_paths_of() {
    grep -v '^#' -- "$1" 2>/dev/null | grep -v '^[[:space:]]*$' || true
}

claim_meta_of() {
    sed -n "s/^# $2=//p" -- "$1" 2>/dev/null | head -1
}

# Every claim that is not this run's and not stale. `find -mmin` rather than a
# timestamp inside the file: the file's mtime is refreshed by --add, so a run
# that is still working keeps its claim alive, and one that stopped lets it go.
live_claims_of_others() {
    [ -d "$claims_dir" ] || return 0
    find "$claims_dir" -maxdepth 1 -name '*.claim' \
        ! -name "$run_id.claim" \
        -mmin "-$((stale_after * 60))" -print 2>/dev/null | sort
}

# A claim on a directory covers what is under it, so `tools` claims
# `tools/run-app.sh`. Equality alone would make claiming a tree unusable.
#
# The explicit `*) return 1` is not tidiness: a `case` that matches nothing
# succeeds, so without it this answers yes to every pair and the guard refuses
# every commit it is asked about. It did, until it was tested.
covers() {
    local claimed="$1" staged="$2"
    [ "$claimed" = "$staged" ] && return 0
    case "$staged" in
        "$claimed"/*) return 0 ;;
        *) return 1 ;;
    esac
}

describe_claim() {
    local file="$1" run agent issue started
    run="$(basename "$file" .claim)"
    agent="$(claim_meta_of "$file" agent)"
    issue="$(claim_meta_of "$file" issue)"
    started="$(claim_meta_of "$file" started)"
    printf 'run %s' "$run"
    [ -n "$agent" ] && printf ', agent %s' "$agent"
    [ -n "$issue" ] && printf ', issue %s' "$issue"
    [ -n "$started" ] && printf ', since %s' "$started"
    printf '\n'
}

# --- subcommands -----------------------------------------------------------

do_list() {
    local file
    if [ -f "$claim_file" ]; then
        printf 'this run (%s):\n' "$run_id"
        claim_paths_of "$claim_file" | sed 's/^/    /'
    else
        printf 'this run (%s) claims nothing.\n' "$run_id"
    fi
    for file in $(live_claims_of_others); do
        printf '\n%s\n' "$(describe_claim "$file")"
        claim_paths_of "$file" | sed 's/^/    /'
    done
}

do_release() {
    rm -f -- "$claim_file"
    printf 'released.\n'
}

# Refuse the whole claim if any one path is taken. A partial claim is worse than
# none: the caller would believe it owns a set it does not.
do_claim() {
    local mode="$1"; shift
    local -a wanted=()
    local p
    for p in "$@"; do
        wanted+=("$(to_repo_relative "$p")")
    done

    local file claimed conflicts=0
    for file in $(live_claims_of_others); do
        while IFS= read -r claimed; do
            for p in "${wanted[@]}"; do
                if covers "$claimed" "$p" || covers "$p" "$claimed"; then
                    if [ "$conflicts" -eq 0 ]; then
                        printf '%s: these paths belong to another run.\n\n' "${0##*/}" >&2
                    fi
                    printf '    %-44s %s\n' "$p" "$(describe_claim "$file")" >&2
                    conflicts=$((conflicts + 1))
                fi
            done
        done < <(claim_paths_of "$file")
    done

    if [ "$conflicts" -gt 0 ]; then
        cat >&2 <<'EOF'

Nothing was claimed. Two runs editing one file is how a half-written change
ends up inside somebody else's commit, so this is a stop, not a warning.

Work on something else, or take it up with whoever holds the path first. If
their run is finished and the claim is just lying about, see --list and
GRAPHICARTIST_CLAIM_TTL_HOURS.
EOF
        exit 75
    fi

    mkdir -p -- "$claims_dir"
    if [ "$mode" = add ] && [ -f "$claim_file" ]; then
        claim_paths_of "$claim_file" >"$claim_file.tmp"
    else
        : >"$claim_file.tmp"
    fi
    printf '%s\n' "${wanted[@]}" >>"$claim_file.tmp"

    {
        printf '# graphicartist path claim — see tools/claim-paths.sh\n'
        printf '# run=%s\n' "$run_id"
        [ -n "${PAPERCLIP_AGENT_ID:-}" ] && printf '# agent=%s\n' "$PAPERCLIP_AGENT_ID"
        [ -n "${PAPERCLIP_TASK_ID:-}" ] && printf '# issue=%s\n' "$PAPERCLIP_TASK_ID"
        printf '# started=%s\n' "$(date -u +%Y-%m-%dT%H:%M:%SZ)"
        sort -u -- "$claim_file.tmp"
    } >"$claim_file.new"
    rm -f -- "$claim_file.tmp"
    mv -f -- "$claim_file.new" "$claim_file"

    printf 'claimed %d path(s) for %s:\n' "$(claim_paths_of "$claim_file" | wc -l)" "$run_id"
    claim_paths_of "$claim_file" | sed 's/^/    /'
}

case "${1-}" in
    --list)    do_list ;;
    --release) do_release ;;
    --add)     shift; [ "$#" -gt 0 ] || { printf '%s: --add needs at least one path\n' "${0##*/}" >&2; exit 2; }
               do_claim add "$@" ;;
    -h|--help|'')
        sed -n '2,8p' "$0" | sed 's/^# \{0,1\}//' ;;
    -*)        printf '%s: unknown option %s\n' "${0##*/}" "$1" >&2; exit 2 ;;
    *)         do_claim set "$@" ;;
esac
