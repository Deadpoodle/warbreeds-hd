#!/bin/bash
# Build the Windows patch and native launcher. No Wine or game files are bundled.
set -euo pipefail
cd "$(dirname "$0")/.."
mode=${1:-run}
case "$mode" in
    run|--verify|--build) ./build.sh ;;
    --app-only) ;;  # Reuse the last cross-build while iterating on Swift.
    *) echo "usage: $0 [--build|--app-only|--verify]" >&2; exit 2 ;;
esac
if [[ ! -s build/wsock32.dll ]]; then
    echo "Missing build/wsock32.dll. Run ./build.sh first." >&2
    exit 1
fi

# Assemble and sign in a fresh directory, keeping the previous app on failure.
mkdir -p build/ModuleCache dist
stage=$(mktemp -d dist/.wbhd.XXXXXXXX)
trap 'rm -rf "$stage"' EXIT
app="WarBreeds HD.app"
contents="$stage/$app/Contents"
patch="$contents/Resources/Patch"
mkdir -p "$contents/MacOS" "$patch/Fonts" "$patch/Lang"
xcrun swiftc -swift-version 5 -parse-as-library -target arm64-apple-macos13.0 \
    -module-cache-path "$PWD/build/ModuleCache" -O macos/*.swift \
    -o "$contents/MacOS/WarBreedsHD"

version=$(awk -F'"' '/^#define WBHD_VERSION / {print $2}' src/version.h)
cp macos/Info.plist "$contents/Info.plist"
plutil -insert CFBundleShortVersionString -string "${version:?Missing WBHD_VERSION}" "$contents/Info.plist"
cp build/wsock32.dll "$patch/"
export PATH="$PATH:/opt/homebrew/bin:/usr/local/bin"
i686-w64-mingw32-g++ -std=c++17 -O2 -Wall -static -s macos/music.cpp -o "$patch/WBHDMusic.exe"
cp release/LICENSE.txt "$contents/Resources/"
cp macos/Backdrop.png "$contents/Resources/"
for font in third_party/fonts/*/*.ttf; do
    family=${font##*/}
    family=${family%%[\[.-]*}  # Orbitron[wght].ttf -> Orbitron
    cp "$font" "$patch/Fonts/"
    cp "$(dirname "$font")/OFL.txt" "$patch/Fonts/OFL-$family.txt"
done
for lang in lang/README.txt lang/WarBreedsHD_*.{fonts,txt}; do
    case "$lang" in *_template*|*/WarBreedsHD_en.txt) continue ;; esac
    cp "$lang" "$patch/Lang/"
done
if [[ -n ${WBHD_MENUS:-} ]]; then
    # Optional art from the user's own local folder.
    shopt -s nullglob nocaseglob
    images=("$WBHD_MENUS"/*.{jpg,png})
    if (( ${#images[@]} == 0 )); then
        echo "No JPG or PNG files in $WBHD_MENUS." >&2
        exit 1
    fi
    mkdir "$patch/Menus"
    cp "${images[@]}" "$patch/Menus/"
fi
codesign --force --sign - "$stage/$app"
codesign --verify --strict "$stage/$app"
rm -rf "dist/$app"
mv "$stage/$app" "dist/$app"
echo "built dist/$app ($version, arm64)"

case "$mode" in
    --build|--app-only) exit 0 ;;
    --verify) previous=$(pgrep -x WarBreedsHD || true) ;;
esac
/usr/bin/open -n "dist/$app"
if [[ "$mode" == --verify ]]; then
    sleep 2
    for pid in $(pgrep -x WarBreedsHD); do
        if ! grep -qx "$pid" <<< "$previous"; then
            echo "Launched WarBreedsHD (PID $pid)"
            exit 0
        fi
    done
    echo "No new WarBreedsHD process found." >&2
    exit 1
fi
