#!/bin/bash
# Test the built launcher with a stand-in for Wine. No game data or Wine needed.
# Usage: launcher.sh [app]   default: the app in dist
set -euo pipefail
cd "$(dirname "$0")/../.."
app=${1:-"$PWD/dist/WarBreeds HD.app"}
launcher="$app/Contents/MacOS/WarBreedsHD"
tmp=$(mktemp -d "${TMPDIR:-/tmp}/wbhd-launcher.XXXXXXXX")
trap 'rm -rf "$tmp"' EXIT
export WBHD_HOME="$tmp/home" WBHD_WINE="$tmp/wine" SEEN="$tmp/seen"
unset WBHD_MAC_MUSIC WBHD_MAC_RENDER
cat >"$WBHD_WINE" <<'STUB'
#!/bin/bash
{
    echo "run $*"
    echo "music ${WBHD_MAC_MUSIC:-off} render ${WBHD_MAC_RENDER:-off}"
    grep '^Language=' WarBreedsHD.ini
} >"$SEEN"
STUB
chmod +x "$WBHD_WINE"

# The smallest folder the launcher accepts: a 32-bit PE header that is never executed.
mkdir -p "$tmp/source/DATA"
echo x >"$tmp/source/DATA/TERRAIN.MHK"
{
    printf MZ; head -c 58 /dev/zero; printf '\100\0\0\0'
    printf 'PE\0\0\114\001'; head -c 18 /dev/zero; printf '\013\001'
} >"$tmp/source/WARBREED.EXE"

played() { # expected language, music switch, then the --play arguments
    rm -f "$SEEN"
    "$launcher" --play "${@:3}"
    if ! diff <(printf 'run ./WARBREED.EXE\nmusic %s render 1\nLanguage=%s\n' "$2" "$1") "$SEEN"; then
        echo "Unexpected launch: --play ${*:3}" >&2
        exit 1
    fi
}
"$launcher" --import "$tmp/source"
game="$WBHD_HOME/Game"
cmp "$app/Contents/Resources/Patch/wsock32.dll" "$game/wsock32.dll"
played en off
played fr off fr
# The saved language stays until another one is asked for.
played fr off
# Languages picked in the game's own Settings are kept too.
sed 's/^Language=.*/Language=es/' "$game/WarBreedsHD.ini" >"$tmp/ini"
cp "$tmp/ini" "$game/WarBreedsHD.ini"
played es off
cmp "$tmp/ini" "$game/WarBreedsHD.ini"
played de off de
# Only the digital release with its own player uses the music helper.
mkdir "$game/MUSIC"
echo x >"$game/_inmm.dll"
played de 1
echo 'PASS: saved language, language choice, movie and music switches'
