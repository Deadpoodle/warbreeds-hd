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
chmod +x "$tmp/bin/codesign"
git config --global user.name Fixture
git config --global user.email fixture@example.invalid
git config --global "url.file://$tmp/upstream.insteadOf" https://github.com/Deadpoodle/warbreeds-hd.git
git init -q -b main "$tmp/upstream"
cd "$tmp/upstream"
printf 'dist/\nbuild/\n' >.gitignore
echo original >source
git add .
git commit -qm base
old=$(git rev-parse HEAD)
git clone -q . "$TEST_ROOT"
cd "$TEST_ROOT"
git switch -qc feature/apple-silicon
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
    changed_branch) git -C "$TEST_ROOT" switch -q feature/apple-silicon ;;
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
git commit -qm apple
start=$(git rev-parse HEAD)
app="dist/WarBreeds HD.app"
mkdir -p "$app" dist/Runtime
echo old >"$app/original"
echo runtime >dist/Runtime/keep
update() { ./script/update_macos.sh "$@"; }
reject() {
    local previous
    previous=$(git rev-parse HEAD)
    if update "$@" >"$tmp/out" 2>"$tmp/error"; then echo "Unexpected success: $*" >&2; exit 1; fi
    [[ "$previous" == "$(git rev-parse HEAD)" && ! -s "$tmp/out" ]]
    [[ -z "$(git for-each-ref refs/wbhd-check/)" && ! -e .git/wbhd-update.lock ]]
    [[ "$(git worktree list --porcelain | grep -c '^worktree ')" == 1 ]]
    [[ "$(cat dist/Runtime/keep)" == runtime ]]
    if [[ "$previous" == "$start" ]]; then [[ "$(cat "$app/original")" == old ]]; fi
}
[[ "$(update check)" == "CURRENT $old" ]]
reject install "$old"
reject install abc
echo newer >"$tmp/upstream/source"
git -C "$tmp/upstream" commit -qam changed
first=$(git -C "$tmp/upstream" rev-parse HEAD)
[[ "$(update check)" == "AVAILABLE $first 1" ]]
echo second >"$tmp/upstream/second"
git -C "$tmp/upstream" add second
git -C "$tmp/upstream" commit -qm second
new=$(git -C "$tmp/upstream" rev-parse HEAD)
[[ "$(update check)" == "AVAILABLE $new 2" ]]
reject install "$first"
reject install "$old"
git switch -qc other
reject install "$new"
git switch -q feature/apple-silicon
touch unsaved
reject install "$new"
rm unsaved
for mode in build incomplete signature changed changed_app blocked; do
    TEST_MODE=$mode reject install "$new"
    case "$mode" in
        changed) [[ "$(cat concurrent-edit)" == user ]]; rm concurrent-edit ;;
        changed_app) [[ "$(cat "$app/edited")" == user ]]; rm "$app/edited" ;;
        blocked) rm .git/index.lock ;;
    esac
done
[[ "$(update install "$new")" == "INSTALLED $new" ]]
[[ "$(cat "$app/Contents/MacOS/WarBreedsHD")" == newer ]]
[[ "$(cat dist/Backups/"$start"-*/"WarBreeds HD.app/original")" == old ]]
[[ -f apple-support && "$(cat dist/Runtime/keep)" == runtime && -z "$(git status --porcelain)" ]]
[[ "$(update check)" == "CURRENT $new" ]]
echo local >source
git commit -qam local
echo upstream >"$tmp/upstream/source"
git -C "$tmp/upstream" commit -qam conflict
reject install "$(git -C "$tmp/upstream" rev-parse HEAD)"
[[ "$(cat source)" == local && "$(cat "$app/Contents/MacOS/WarBreedsHD")" == newer ]]

# A fresh upstream checkout already includes Mac support on main.
cp -R script apple-support "$tmp/upstream/"
git -C "$tmp/upstream" add script apple-support
git -C "$tmp/upstream" commit -qm "Mac support"
TEST_ROOT="$tmp/main clone"
git clone -q "$tmp/upstream" "$TEST_ROOT"
cd "$TEST_ROOT"
start=$(git rev-parse HEAD)
git branch feature/apple-silicon
mkdir -p "$app" dist/Runtime
echo old >"$app/original"
echo runtime >dist/Runtime/keep
echo next >"$tmp/upstream/source"
git -C "$tmp/upstream" commit -qam next
next=$(git -C "$tmp/upstream" rev-parse HEAD)
[[ "$(update check)" == "AVAILABLE $next 1" ]]
# Both branches are allowed and point at the same commit, but a switch must abort.
TEST_MODE=changed_branch reject install "$next"
[[ "$(git branch --show-current)" == feature/apple-silicon ]]
git switch -q main
[[ "$(update install "$next")" == "INSTALLED $next" ]]
[[ "$(git rev-parse HEAD)" == "$next" && "$(git branch --show-current)" == main ]]
[[ "$(cat "$app/Contents/MacOS/WarBreedsHD")" == next && "$(update check)" == "CURRENT $next" ]]
# Even non-conflicting local commits must never be merged into main by the updater.
touch local-only
git add local-only
git commit -qm local
echo later >"$tmp/upstream/source"
git -C "$tmp/upstream" commit -qam later
reject install "$(git -C "$tmp/upstream" rev-parse HEAD)"
grep -q 'Cannot fast-forward' "$tmp/error"
[[ -f local-only && "$(cat "$app/Contents/MacOS/WarBreedsHD")" == next ]]
echo 'PASS: offline update, main fast-forward, divergence, stale SHA, branch switch, dirty tree, build, signature, race, rollback, backup and conflict'
