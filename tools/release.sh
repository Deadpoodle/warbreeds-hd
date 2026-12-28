#!/bin/bash
# Make a release: the Windows zip is built here, the Mac one by GitHub from the
# same commit (.github/workflows/macos.yml). Nothing is public until both are ready.
#
# Usage: tools/release.sh             build and check both downloads in dist/
#        tools/release.sh --publish   the same, then tag main and publish them
#
# Before: bump src/version.h, write dist/RELEASE-NOTES-<version>.md, commit, push,
# and have the menu art in testgame/Menus (or set ART).
set -euo pipefail
cd "$(dirname "$0")/.."
repo=Deadpoodle/warbreeds-hd
publish=0
case "${1:-}" in
    '') ;;
    --publish) publish=1 ;;
    *) echo "usage: $0 [--publish]" >&2; exit 2 ;;
esac
die() { echo "$*" >&2; exit 1; }

version=$(sed -n 's/^#define WBHD_VERSION "\([^"]*\)".*/\1/p' src/version.h)
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || die "Could not read the version from src/version.h."
tag=v$version
notes=dist/RELEASE-NOTES-$version.md
win=dist/WarBreedsHD-$version.zip
mac=dist/WarBreedsHD-$version-mac.zip
sha=$(git rev-parse HEAD)
branch=$(git branch --show-current)

[[ -z "$(git status --porcelain)" ]] || die "Commit or stash your changes first."
[[ "$(git ls-remote origin "refs/heads/$branch" | cut -f1)" == "$sha" ]] || die "Push $branch first."
[[ -z "$(git ls-remote origin "refs/tags/$tag")" ]] || die "$tag already exists. Bump src/version.h."
if ((publish)); then
    [[ "$branch" == main ]] || die "Releases are made from main."
    [[ -s "$notes" ]] || die "Write $notes first."
fi

echo "== Windows"
sh build.sh
"${PYTHON:-.venv/Scripts/python}" tools/package.py --art "${ART:-testgame/Menus}"

echo "== Mac (built by GitHub from ${sha:0:8})"
# Only a finished, successful build of exactly this commit will do.
find_run() {
    gh run list -R "$repo" --workflow macos.yml --commit "$sha" --limit 20 --json databaseId,status,conclusion,event \
        -q "[.[] | select(.event != \"pull_request\") | select($1)][0].databaseId // empty"
}
run=$(find_run '.conclusion == "success"')
if [[ -z "$run" ]]; then
    run=$(find_run '.status != "completed"')
    if [[ -z "$run" ]]; then
        gh workflow run macos.yml -R "$repo" --ref "$branch"
        for _ in {1..12}; do
            sleep 5
            run=$(find_run '.status != "completed"')
            [[ -z "$run" ]] || break
        done
        [[ -n "$run" ]] || die "The Mac build did not start. See https://github.com/$repo/actions"
    fi
    echo "Waiting for https://github.com/$repo/actions/runs/$run"
    gh run watch "$run" -R "$repo" --exit-status --interval 15 >/dev/null || die "The Mac build failed."
fi
rm -f "$mac"
# The artifact is the zip itself, so take its bytes as they are.
artifact=$(gh api "repos/$repo/actions/runs/$run/artifacts" -q ".artifacts[] | select(.name == \"${mac##*/}\") | .id")
[[ "$artifact" =~ ^[0-9]+$ ]] || die "Run $run has no ${mac##*/}. It may have expired: run the macOS workflow again."
gh api "repos/$repo/actions/artifacts/$artifact/zip" >"$mac"

[[ -s "$win" && -s "$mac" ]] || die "A download is missing."
unzip -tq "$win"
unzip -tq "$mac"
unzip -p "$mac" 'WarBreeds HD.app/Contents/Info.plist' | tr -d '\n\t ' |
    grep -qF "<key>CFBundleShortVersionString</key><string>$version</string>" || die "The Mac app isn't version $version."
ls -l "$win" "$mac"

if ((!publish)); then
    echo "Both downloads are ready. Nothing was published."
    exit 0
fi
git tag "$tag" "$sha"
git push origin "refs/tags/$tag"
gh release create "$tag" "$win" "$mac" -R "$repo" --verify-tag --latest --title "WarBreeds HD $version" --notes-file "$notes"
