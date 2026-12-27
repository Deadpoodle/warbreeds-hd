#!/bin/bash
# Keep the Finder launcher, local Apple Silicon changes and the public patch in sync.
set -euo pipefail
export PATH="$PATH:/opt/homebrew/bin:/usr/local/bin"
export GIT_TERMINAL_PROMPT=0 GIT_ASKPASS=/usr/bin/false GIT_MERGE_AUTOEDIT=no
readonly upstream=https://github.com/Deadpoodle/warbreeds-hd.git
readonly app="WarBreeds HD.app"
cd -P "$(dirname "$0")/.."
readonly root=$PWD
readonly live="$root/dist/$app"
ref= lock= stage= tree= backup= merged= sha=

die() { echo "$*" >&2; exit 1; }

cleanup() {
    local rc=$?
    trap - EXIT INT TERM HUP
    set +e
    # Until the fast-forward succeeds, the original bundle is authoritative.
    if [[ "$rc" != 0 && -n "$backup" && -d "$backup/$app" && "$(git rev-parse HEAD)" != "$merged" ]]; then
        if [[ -d "$live" ]]; then mv "$live" "$stage/rejected.app"; fi
        if [[ ! -e "$live" ]]; then mv "$backup/$app" "$live"; fi
        if [[ -d "$backup/$app" ]]; then echo "Original launcher: $backup/$app" >&2; fi
    fi
    if [[ -n "$backup" ]]; then rmdir "$backup" 2>/dev/null || true; fi
    if [[ -n "$tree" && -f "$tree/.git" ]]; then
        if git -C "$tree" rev-parse -q --verify MERGE_HEAD >/dev/null; then
            git -C "$tree" merge --abort >&2
        fi
        git worktree remove "$tree" >&2
    fi
    if [[ -n "$stage" && ! -e "$tree/.git" ]]; then rm -rf "$stage"; fi
    if [[ -n "$ref" && -n "$sha" ]]; then git update-ref -d "$ref" "$sha"; fi
    if [[ -n "$lock" ]]; then rmdir "$lock"; fi
    exit "$rc"
}

require_clean() {
    local status state
    [[ "$(git branch --show-current)" == "$branch" ]] || die "Local branch changed. Check again."
    [[ "$(git rev-parse HEAD)" == "$base" ]] || die "Local revision changed. Check again."
    for state in MERGE_HEAD REVERT_HEAD CHERRY_PICK_HEAD rebase-merge rebase-apply; do
        [[ ! -e "$(git rev-parse --git-path "$state")" ]] || die "Finish the current Git operation first."
    done
    status=$(git status --porcelain --untracked-files=all)
    [[ -z "$status" ]] || die "Commit or stash local changes before updating."
}

install_update() {
    local candidate
    require_clean
    if [[ "$branch" == main ]]; then
        git merge-base --is-ancestor "$base" "$sha" ||
            die "Local main has diverged. Cannot fast-forward to the confirmed revision."
    fi
    [[ -d "$live" && ! -L "$live" && ! -L dist && ! -L dist/Backups ]] || die "Expected a local app in dist."
    # Stay on the same volume so that both bundle renames are atomic.
    stage=$(mktemp -d "$root/dist/.wbhd-update.XXXXXXXX")
    tree="$stage/source"
    ditto "$live" "$stage/original.app"
    if [[ "$branch" == main ]]; then
        # A normal checkout builds the exact upstream commit without a local merge.
        git worktree add --quiet --detach "$tree" "$sha" >&2
    else
        git worktree add --quiet --detach "$tree" "$base" >&2
        git -C "$tree" merge --no-ff --quiet -m "Merge upstream WarBreeds HD $sha for Apple Silicon" "$sha" >&2 ||
            die "Cannot merge upstream cleanly. The installed version is unchanged."
    fi
    merged=$(git -C "$tree" rev-parse HEAD)
    git diff --quiet "$base" "$merged" -- dist build testgame testrun ||
        die "The update changes reserved build or game paths."
    if ! (cd "$tree" && ./script/build_and_run.sh --build) >"$stage/build.log" 2>&1; then
        tail -n 16 "$stage/build.log" >&2
        die "Build failed. The installed version is unchanged."
    fi
    candidate="$tree/dist/$app"
    [[ -d "$candidate" && ! -L "$candidate" && ! -L "$tree/dist" &&
       -x "$candidate/Contents/MacOS/WarBreedsHD" && -s "$candidate/Contents/Resources/Patch/wsock32.dll" &&
       -s "$candidate/Contents/Resources/Patch/WBHDMusic.exe" ]] ||
        die "The update did not build a complete launcher."
    codesign --verify --deep --strict "$candidate" >&2 || die "Invalid launcher signature."
    [[ "$(git -C "$tree" rev-parse HEAD)" == "$merged" ]] || die "Build changed the revision."
    git -C "$tree" diff --quiet HEAD -- || die "Build changed tracked files."
    require_clean
    diff -qr "$stage/original.app" "$live" >/dev/null || die "The installed app changed. Check again."
    mkdir -p dist/Backups
    backup=$(mktemp -d "$root/dist/Backups/$base-XXXXXXXX")
    mv "$live" "$backup/$app"
    mv "$candidate" "$live"
    git merge --ff-only --no-overwrite-ignore --quiet "$merged" >&2 ||
        die "Could not advance the project. Restoring the previous launcher."
    printf 'INSTALLED %s\n' "$sha"
}

main() {
    local count lockpath
    if [[ "$#" == 1 && "$1" == check ]]; then :
    elif [[ "$#" == 2 && "$1" == install && "$2" =~ ^[0-9a-f]{40}$ ]]; then :
    else die "Use check or install <full 40-character commit ID>."; fi
    [[ "$(git rev-parse --show-toplevel)" == "$root" ]] || die "Missing local project."
    base=$(git rev-parse --verify HEAD)
    if [[ "$1" == install ]]; then
        branch=$(git branch --show-current)
        [[ "$branch" == main || "$branch" == feature/apple-silicon ]] ||
            die "Switch to main or feature/apple-silicon first."
        require_clean
        lockpath=$(git rev-parse --git-path wbhd-update.lock)
        mkdir "$lockpath" 2>/dev/null || die "An update is already in progress."
        lock=$lockpath
    fi
    # A per-invocation ref avoids overwriting FETCH_HEAD, origin/main or another check.
    ref="refs/wbhd-check/$$-$RANDOM"
    git -c credential.helper= -c http.lowSpeedLimit=1 -c http.lowSpeedTime=30 fetch --quiet \
        --no-write-fetch-head --no-tags --no-recurse-submodules --no-auto-maintenance \
        "$upstream" "refs/heads/main:$ref" >&2 || die "Could not fetch WarBreeds HD main."
    sha=$(git rev-parse --verify "$ref^{commit}")
    git merge-base "$base" "$sha" >/dev/null || die "The local and upstream histories are unrelated."
    count=$(git rev-list --count "$base..$sha")
    if [[ "$1" == check ]]; then
        if [[ "$count" == 0 ]]; then printf 'CURRENT %s\n' "$sha"
        else printf 'AVAILABLE %s %s\n' "$sha" "$count"; fi
        return
    fi
    [[ "$sha" == "$2" ]] || die "Upstream changed. Check again before installing."
    [[ "$count" != 0 ]] || die "Already up to date."
    install_update
}

trap cleanup EXIT
trap 'exit 1' INT TERM HUP
main "$@"
