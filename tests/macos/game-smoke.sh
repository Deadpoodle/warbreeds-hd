#!/bin/bash
# Test the installed application against a disposable copy of the player's game.
set -euo pipefail
if [[ $# != 1 && ( $# != 2 || ( ${2:-} != --movies && ${2:-} != --audio ) ) ]]; then
    echo "usage: $0 /path/to/WarBreeds [--movies|--audio]" >&2
    exit 2
fi
source_dir=$(cd "$1" && pwd)
cd "$(dirname "$0")/../.."
launcher="dist/WarBreeds HD.app/Contents/MacOS/WarBreedsHD"
mkdir -p build
export WBHD_HOME
WBHD_HOME=$(mktemp -d "$PWD/build/WarBreeds test.XXXXXXXX")
trap 'echo "Test files: $WBHD_HOME"' EXIT
"$launcher" --import "$source_dir"
"$launcher" --check
game="$WBHD_HOME/Game"
ini="$game/WarBreedsHD.ini"
# Keep the user's real saves and configuration out of the test run.
cat >"$ini" <<'INI'
[Display]
Resolution=1280x720
DisplayMode=windowed
MenuArt=widescreen
Language=de
[Render]
Renderer=gdi
[Network]
UPnP=0
[Debug]
GdiLog=1
INI
if [[ ${2:-} == --audio ]]; then
    echo "Headless=0" >>"$ini"
    [[ -s "$game/MUSIC/track04.ogg" && -s "$game/WBHDMusic.exe" ]]
else
    echo "Headless=1" >>"$ini"
fi
if [[ ${2:-} == --movies ]]; then echo "Autopilot=5" >>"$ini"
else echo "Autopilot=1" >>"$ini"; fi
cp "$ini" "$WBHD_HOME/before.ini"
if "$launcher" --import "$source_dir" 2>/dev/null; then echo "Duplicate import accepted" >&2; exit 1; fi
cmp "$ini" "$WBHD_HOME/before.ini"
log="$game/WarBreedsHD.log"
if [[ ${2:-} == --movies ]]; then
    # Asking for English must win even if the previous session left Language=de.
    "$launcher" --play en
    grep -aF 'Language=en' "$ini"
    # English is the built-in string table. Only translations invoke lang::Set.
    if grep -aF 'lang: language de' "$log"; then exit 1; fi
else
    "$launcher" --play de
    grep -aF 'lang: language de' "$log"
fi
grep -aF 'menu: Settings and Map Editor added' "$log"
if [[ ${2:-} == --movies ]]; then
    grep -aF 'movie: finished' "$log"
    grep -aF 'gdi: movie buffered frames' "$log"
    # Both the publisher intro and the opening must have presented moving frames.
    [[ $(grep -acE 'gdi: movie buffered frames [1-9][0-9]+, failures 0' "$log") -ge 2 ]]
    grep -aF 'autopilot: done, quitting' "$log"
    echo "PASS: both GDI movies reached the title menu"
    exit 0
fi
for point in start zoomed-out zoomed-in esc-open esc-closed; do
    grep -aE "autopilot: saved auto-[a-z]-$point," "$log"
done
grep -aF 'autopilot: done, quitting' "$log"
cmp "$source_dir/WARBREED.EXE" "$game/WARBREED.EXE"
if [[ ${2:-} == --audio ]]; then
    grep -aF 'skirmish: map MPMAP1' "$log"
    grep -aF 'mac music: play 4 to 5,' "$log"
    grep -aE 'mac music: play [0-9]+ to 12,' "$log"
    [[ $(grep -acF 'mac music: stopped, playback started 1, helper status 0' "$log") -ge 2 ]]
    if grep -aE 'mac music: cannot|playback started 0|helper status [1-9]' "$log" ||
       grep -aE 'EXCEPTION_ACCESS_VIOLATION|Exception frame is not in stack limits|err:sync:' "$WBHD_HOME/Wine.log"; then
        exit 1
    fi
    cmp "$source_dir/_inmm.dll" "$game/_inmm.dll"
    diff -qr "$source_dir/MUSIC" "$game/MUSIC"
    echo "PASS: menu and battlefield CD playback with unchanged music files"
fi
echo "PASS: German skirmish, zoom and pause menu"
