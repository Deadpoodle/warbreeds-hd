#!/bin/bash
# Offline fixture: even a broken insteadOf rule cannot reach a network transport.
set -euo pipefail
cd "$(dirname "$0")/../.."
repo=$PWD
tmp=$(mktemp -d "${TMPDIR:-/tmp}/wbhd-update-test.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
export HOME="$tmp" GIT_CONFIG_GLOBAL="$tmp/gitconfig" GIT_CONFIG_NOSYSTEM=1 GIT_ALLOW_PROTOCOL=file
export PATH="$tmp/bin:$PATH" TEST_ROOT="$tmp/project with spaces"
unset GIT_DIR GIT_INDEX_FILE GIT_WORK_TREE
mkdir "$tmp/bin"
cat >"$tmp/bin/codesign" <<'STUB'
#!/bin/bash
[[ "$1" == --verify && "$2" == --deep && "$3" == --strict && -d "$4" && "${TEST_MODE:-}" != signature ]]
STUB
# Stands in for GitHub's redirect to the latest release.
cat >"$tmp/bin/curl" <<'STUB'
#!/bin/bash
[[ "${!#}" == https://github.com/Deadpoodle/warbreeds-hd/releases/latest && -s "$RELEASE" ]] || exit 22
printf 'https://github.com/Deadpoodle/warbreeds-hd/releases%s' "$(cat "$RELEASE")"
STUB
chmod +x "$tmp/bin/codesign" "$tmp/bin/curl"
export RELEASE="$tmp/release"
git config --global user.name Fixture
git config --global user.email fixture@example.invalid
git config --global "url.file://$tmp/upstream.insteadOf" https://github.com/Deadpoodle/warbreeds-hd.git
git init -q -b main "$tmp/upstream"
cd "$tmp/upstream"
printf 'dist/\nbuild/\n' >.gitignore
echo original >source
touch apple-support
mkdir script
cp "$repo/script/update_macos.sh" script/
cat >script/build_and_run.sh <<'STUB'
#!/bin/bash
set -eu
[[ "$1" == --build && "$PWD" != "$TEST_ROOT" && -f apple-support ]]
echo "output from isolated build"
case "${TEST_MODE:-}" in
    build) exit 3 ;;
    changed) echo user >"$TEST_ROOT/concurrent-edit" ;;
    changed_app) echo user >"$TEST_ROOT/dist/WarBreeds HD.app/edited" ;;
    changed_branch) git -C "$TEST_ROOT" switch -q other ;;
    incomplete) exit 0 ;;
    blocked) touch "$TEST_ROOT/.git/index.lock" ;;
esac
out="dist/WarBreeds HD.app/Contents"
mkdir -p "$out/MacOS" "$out/Resources/Patch"
cp source "$out/MacOS/WarBreedsHD"
chmod +x "$out/MacOS/WarBreedsHD"
echo patch >"$out/Resources/Patch/wsock32.dll"
echo player >"$out/Resources/Patch/WBHDMusic.exe"
STUB
chmod +x script/build_and_run.sh
touch apple-support
git add .
git commit -qm base
# Commit a change upstream, and publish a commit as the latest release.
change() {
    echo "$1" >"$tmp/upstream/source"
    git -C "$tmp/upstream" commit -qam "$1"
    git -C "$tmp/upstream" rev-parse HEAD
}
publish() { git -C "$tmp/upstream" tag "${@:2}" "$1"; echo "/tag/$1" >"$RELEASE"; }
publish v0.9
start=$(git rev-parse HEAD)
git clone -q . "$TEST_ROOT"
cd "$TEST_ROOT"
app="dist/WarBreeds HD.app"
mkdir -p "$app" dist/Runtime
echo old >"$app/original"
echo runtime >dist/Runtime/keep
update() { ./script/update_macos.sh "$@"; }
clean() {
    [[ -z "$(git for-each-ref refs/wbhd-check/)" && ! -e .git/wbhd-update.lock ]]
    [[ "$(git worktree list --porcelain | grep -c '^worktree ')" == 1 ]]
    [[ "$(cat dist/Runtime/keep)" == runtime ]]
}
reject() { # expected message, then the arguments
    local previous
    previous=$(git rev-parse HEAD)
    if update "${@:2}" >"$tmp/out" 2>"$tmp/error"; then echo "Unexpected success: ${*:2}" >&2; exit 1; fi
    grep -q "$1" "$tmp/error" || { echo "Expected '$1' but got:" >&2; cat "$tmp/error" >&2; exit 1; }
    [[ "$previous" == "$(git rev-parse HEAD)" && ! -s "$tmp/out" ]]
    clean
    if [[ "$previous" == "$start" ]]; then [[ "$(cat "$app/original")" == old ]]; fi
}
[[ "$(update check)" == "CURRENT v0.9 $start" ]]
reject 'Already up to date' install "$start"
reject 'full 40-character' install abc

# Work on main that isn't released yet is never offered or installed.
unreleased=$(change unreleased)
[[ "$(update check)" == "CURRENT v0.9 $start" ]]
reject 'different release' install "$unreleased"

# The lookup has to name a published version.
for answer in '' /tag/nightly /tag/v1 "/tag/v1.0;id" /tag/v0.9/extra; do
    echo "$answer" >"$RELEASE"
    reject 'Could not read the latest' check
done
: >"$RELEASE"
reject 'Could not look up' check
echo /tag/v9.9 >"$RELEASE"
reject 'Could not fetch WarBreeds HD v9.9' check

first=$(change first)
publish v0.10.0
[[ "$(update check)" == "AVAILABLE v0.10.0 $first" ]]
new=$(change second)
publish v0.10.1 -a -m "An annotated tag"
later=$(change "not released")
[[ "$(update check)" == "AVAILABLE v0.10.1 $new" ]]
clean
reject 'different release' install "$first"
reject 'different release' install "$later"
git switch -qc other
reject 'Switch to main first' install "$new"
git switch -q main
touch unsaved
reject 'Commit or stash' install "$new"
rm unsaved
while read -r mode message; do
    TEST_MODE=$mode reject "$message" install "$new"
    case "$mode" in
        changed) [[ "$(cat concurrent-edit)" == user ]]; rm concurrent-edit ;;
        changed_app) [[ "$(cat "$app/edited")" == user ]]; rm "$app/edited" ;;
        changed_branch) [[ "$(git branch --show-current)" == other ]]; git switch -q main ;;
        blocked) rm .git/index.lock ;;
    esac
done <<'MODES'
build Build failed
incomplete did not build a complete launcher
signature Invalid launcher signature
changed Commit or stash
changed_app installed app changed
changed_branch Switch to main first
blocked Restoring the previous launcher
MODES
[[ "$(update install "$new")" == "INSTALLED v0.10.1 $new" ]]
clean
[[ "$(git rev-parse HEAD)" == "$new" && "$(git branch --show-current)" == main ]]
[[ "$(cat "$app/Contents/MacOS/WarBreedsHD")" == second ]]
[[ "$(cat dist/Backups/"$start"-*/"WarBreeds HD.app/original")" == old ]]
[[ -z "$(git status --porcelain)" && "$(update check)" == "CURRENT v0.10.1 $new" ]]

# A player whose checkout is ahead of the latest release isn't offered an older one.
git pull -q --ff-only
[[ "$(git rev-parse HEAD)" == "$later" && "$(update check)" == "CURRENT v0.10.1 $new" ]]

# Even non-conflicting local commits must never be merged by the updater.
touch local-only
git add local-only
git commit -qm local
last=$(change last)
publish v0.11.0
reject 'Cannot fast-forward to v0.11.0' install "$last"
[[ -f local-only && "$(cat "$app/Contents/MacOS/WarBreedsHD")" == second ]]
echo 'PASS: offline release update, unreleased work ignored, bad lookups, stale release, branch, dirty tree, build, signature, race, rollback, backup and divergence'
