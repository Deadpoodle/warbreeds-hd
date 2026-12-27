#!/bin/sh
# After ./build.sh, run with WBHD_WINE=/absolute/path/to/wine if needed.
set -eu
cd "$(dirname "$0")/../.."
PATH="$PATH:/opt/homebrew/bin"
wine=${WBHD_WINE:-"$PWD/dist/Runtime/Wine Stable.app/Contents/Resources/wine/bin/wine"}
if [ ! -x "$wine" ] && [ -z "${WBHD_WINE:-}" ]; then
    wine=$(command -v wine || command -v wine64 || true)
fi
if [ ! -x "$wine" ]; then
    echo "Set WBHD_WINE to the full path of a Wine executable with WoW64 support." >&2
    exit 1
fi

tmp=$(mktemp -d "${TMPDIR:-/tmp}/wbhd.XXXXXXXX")
export WINEPREFIX="$tmp/prefix"
unset WINEARCH
cleanup() {
    server="$(dirname "$wine")/wineserver"
    if [ -d "$WINEPREFIX" ] && [ -x "$server" ]; then "$server" -w || true; fi
    rm -rf "$tmp"
}
trap cleanup EXIT
trap 'exit 1' INT TERM HUP

mkdir "$tmp/game"
cp build/wsock32.dll "$tmp/game/"
i686-w64-mingw32-gcc -Wall -Wextra -o "$tmp/game/probe.exe" tests/macos/probe.c -lwsock32
cd "$tmp/game"
WINEDLLOVERRIDES='wsock32=n,b;mscoree,mshtml=' "$wine" ./probe.exe

# Wine's built-in wsock32 can also satisfy the imports. Require our DLL's log.
grep -i 'WarBreeds HD .* loaded from .*wsock32\.dll' WarBreedsHD.log
grep -iF 'host is probe.exe, not WARBREED.EXE; acting as a plain wsock32 proxy' WarBreedsHD.log
echo "PASS: the 32-bit WarBreeds HD proxy loaded and Winsock started and stopped."
