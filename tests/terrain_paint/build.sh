#!/bin/sh
# Build and run the smart terrain painter tests (src/editor/terrain_paint.cpp).
#   tests/terrain_paint/build.sh            build, run, render the PNGs
#   tests/terrain_paint/build.sh --no-run   build only
# On Apple Silicon this builds a native arm64 test with Apple Clang.
# Running needs the game data (DATA/TERRAIN.MHK and the shipped maps) in
# testgame/ or testrun/. PNG rendering needs testgame/ and Python with Pillow.
# Output: build/terrain_paint/ (report.txt, *.tpg, *.png).
set -e
cd "$(dirname "$0")/../.."
test_bin=build/terrain_paint/terrain_paint_test
if [ "$(uname -s)" = Darwin ]; then
    set -o pipefail  # propagate test failures through tee
    CXX=${CXX:-clang++}
    flags="-arch arm64"
    PY=${PYTHON:-python3}
else
    PY=${PYTHON:-$(command -v python)}  # before PATH changes: MSYS2's python has no PIL
    BIN=/c/msys64/mingw32/bin
    export PATH="$BIN:$PATH"
    CXX=${CXX:-$BIN/g++.exe}
    flags=-static
    test_bin="$test_bin.exe"
fi
mkdir -p build/terrain_paint
"$CXX" -std=c++17 -O2 -Wall -Wextra $flags -Isrc/editor \
    -o "$test_bin" \
    tests/terrain_paint/test_main.cpp src/editor/terrain_paint.cpp
echo "built $test_bin"
[ "$1" = "--no-run" ] && exit 0
"./$test_bin" . build/terrain_paint | tee build/terrain_paint/report.txt
"$PY" tools/terrain_paint_render.py build/terrain_paint
