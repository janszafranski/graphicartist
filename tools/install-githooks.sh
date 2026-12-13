#!/usr/bin/env bash
# just a... GRAPHICartist — install the repository's git hooks.
#
#   tools/install-githooks.sh            install, keeping anything unrecognised
#   tools/install-githooks.sh --force    overwrite a hook this did not write
#   tools/install-githooks.sh --status   what is installed, and from what
#
# The hooks are copied into the shared .git directory rather than reached with
# core.hooksPath, and the difference matters here. A relative hooksPath is
# resolved against the top of the working tree, so `tools/githooks` means a
# different file in every checkout and no file at all in a checkout whose
# branch predates these hooks — which is exactly the shared tree the guard is
# for. `$(git rev-parse --git-common-dir)/hooks` is one directory per
# repository, shared by every worktree of it, and does not change when a branch
# does.
#
# The cost of copying is that an updated hook in the tree is not an updated
# hook on disk. Hence --status, and hence the version line this writes into
# each installed copy.
set -euo pipefail

cd "$(dirname "$0")/.."

source_dir="tools/githooks"
common_dir="$(git rev-parse --path-format=absolute --git-common-dir)"
hooks_dir="$common_dir/hooks"
helper_target="$common_dir/paperclip-claim-paths.sh"
marker='# installed by tools/install-githooks.sh from'

force=0
mode=install
case "${1-}" in
    --force)  force=1 ;;
    --status) mode=status ;;
    -h|--help) sed -n '2,6p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    '') ;;
    *) printf '%s: unknown option %s\n' "${0##*/}" "$1" >&2; exit 2 ;;
esac

installed_from() {
    sed -n "s|^$marker ||p" -- "$1" 2>/dev/null | head -1
}

if [ "$mode" = status ]; then
    for source in "$source_dir"/*; do
        [ -f "$source" ] || continue
        name="$(basename "$source")"
        target="$hooks_dir/$name"
        want="$(git hash-object -- "$source")"
        if [ ! -f "$target" ]; then
            printf '%-12s not installed\n' "$name"
        elif [ "$(installed_from "$target")" = "$want" ]; then
            printf '%-12s current\n' "$name"
        elif [ -n "$(installed_from "$target")" ]; then
            printf '%-12s stale — re-run %s\n' "$name" "${0#./}"
        else
            printf '%-12s a hook this did not write is in the way\n' "$name"
        fi
    done
    exit 0
fi

# The hook's advice names tools/claim-paths.sh, which does not exist in a
# checkout whose branch predates it — and the shared tree that needs the guard
# most is usually on some other branch. Keep a copy beside the registry so the
# advice resolves from anywhere in the repository.
mkdir -p -- "$(dirname "$helper_target")"
install -m 755 -- tools/claim-paths.sh "$helper_target"

mkdir -p -- "$hooks_dir"
for source in "$source_dir"/*; do
    [ -f "$source" ] || continue
    name="$(basename "$source")"
    target="$hooks_dir/$name"

    if [ -f "$target" ] && [ -z "$(installed_from "$target")" ] && [ "$force" -eq 0 ]; then
        printf '%s: %s already exists and was not installed by this script; left alone (--force to replace)\n' \
            "${0##*/}" "$target" >&2
        continue
    fi

    {
        head -1 -- "$source"
        printf '%s %s\n' "$marker" "$(git hash-object -- "$source")"
        tail -n +2 -- "$source"
    } >"$target.new"
    chmod +x -- "$target.new"
    mv -f -- "$target.new" "$target"
    printf 'installed %s\n' "$name"
done
