# WarBreeds HD on Apple Silicon

The macOS launcher is an arm64 app. It imports your own copy of WarBreeds
and starts it with Wine in a dedicated prefix. The Windows executable and
the patch DLL both remain 32-bit x86. You need Rosetta for the x86-64 Wine
build tested here and a Wine build with WoW64 support.

## Install

Most players want the ready-made download: follow the
[install steps in the README](../README.md#on-an-apple-silicon-mac).

## Build it yourself

Use macOS 13 or later, the Xcode command line tools with Swift, and Homebrew.
On an Apple Silicon Mac, run these commands from the repository root.

```sh
brew install mingw-w64
./script/build_and_run.sh --build
```

Install [Wine Stable for macOS](https://github.com/Gcenx/macOS_Wine_builds/releases)
in Applications, or put `Wine Stable.app` in `dist/Runtime/` next to the launcher.
Wine 11.0 was tested on an M4. The build downloads no game or runtime files.
Keep the Runtime folder beside the launcher if using the local setup.
Then open `dist/WarBreeds HD.app`.

## First launch

On first launch the app automatically finds and
imports the first valid installation. It checks Steam console depots, configured
Steam libraries, folders next to the app, local Games folders and common GOG,
Wine and CrossOver locations. To check the detected path without importing,
use the `--discover` command below. If the search finds nothing, choose **Find game**
to scan again or **Choose folder** to select the Windows folder containing
`WARBREED.EXE` and `DATA/TERRAIN.MHK`.
Select **Play**. The first launch can take a little longer while Wine sets up.
The app is signed locally, not with an Apple developer account, so macOS asks before
opening a downloaded copy. See the [install steps](../README.md#on-an-apple-silicon-mac).

A test run occasionally stalled before the first video on Wine 11.0. If that
happens, check `Game/WarBreedsHD.log` and `Wine.log` in the application support
folder. Quitting the game and starting it again worked during testing.

### Language and updates

The launcher starts in the language saved in `WarBreedsHD.ini`, or English for a
new installation. The three flags switch between German, English and French. The
selection updates the launcher menu immediately and sets the game's text language
for the next run. A language chosen in the game's own Settings is kept.
The launcher preserves other INI settings. Quit the game before changing language.

**Check for updates** looks for a newer published release of
[Deadpoodle/warbreeds-hd](https://github.com/Deadpoodle/warbreeds-hd/releases).
Unreleased work on `main` is never offered. The downloaded app opens the release page:
quit it and replace it with the new download.

An app you built yourself can also build and install the release. The release notes are
linked before you confirm. Keep the app in `dist` in a clean Git checkout of `main` with the build tools
installed. The updater only accepts a fast-forward to the commit the release points to.
The updater runs that release's build scripts in a temporary worktree
on your Mac and verifies the resulting app's ad hoc signature.
Local commits or a failed build leave the previous app in place. Successful updates
keep the previous bundle in `dist/Backups`. Reopen the app to use the update.
The Steam installation, Wine and game saves are outside the update. See
`Update.log` in the application support folder for diagnostics.

### Steam download on a Mac

If Steam does not offer a Mac install, start the Steam desktop client and sign
in with the account that owns WarBreeds. In Terminal, ask the running client
to download its Windows depot.

```sh
steam="$HOME/Library/Application Support/Steam"
"$steam/Steam.AppBundle/Steam/Contents/MacOS/steam_osx" -console +download_depot 2464660 2464661
grep 'Depot download complete' "$steam/logs/console_log.txt" | tail -1
```

Wait for completion before importing. If necessary enter
`download_depot 2464660 2464661` in Steam's Console tab.
Steam prints the location, usually a folder ending in
`steamapps/content/app_2464660/depot_2464661`. Reopen the launcher after
the download. Steam manages authentication and checks ownership.

## Files and settings

The app keeps its data under `~/Library/Application Support/WarBreeds HD/`.

- `Game/` holds the working copy, including `DATA/Saves`, progress,
  `WarBreedsHD.ini` and `WarBreedsHD.log`. Back up this folder to keep your progress.
- `Prefix/` belongs only to WarBreeds HD. `Wine.log` records errors and exceptions from the last run.
  The previous nonempty log is kept as `Wine.previous.log` if it is at most 4 MiB.
- Import refuses to replace an existing Game folder. To change versions, quit the game
  and move the old folder to a safe place before importing again. The launcher refreshes
  its packaged DLL, language files and fonts in the working copy on launch.

New installations start windowed with automatic resolution, English text, and router port mapping disabled. Press Space to skip a movie. Use **Option+Return**
to switch display modes. In-game settings are saved between runs.
The local build includes the original menu layout with black margins on wide screens.
It includes no commercial game files or widescreen artwork.

**Music.** With the Steam release on Wine Stable 11, switching from menu music to
battle music could stop the game right after loading 4 Corners. For a normal
Mac launch the patch now sends each CD playlist to a separate `WBHDMusic.exe`
process. It uses your own `_inmm.dll` and `MUSIC/trackNN.ogg` files. The game
keeps control of when music starts and stops. A failed player can interrupt
the music without taking down the game. In `Game/WarBreedsHD.log`, look for
`mac music:` entries. Status 0 with `playback started 1` means the player
accepted the request and stopped successfully. Headless runs remain silent.

**Graphics.** The tested Wine configuration could not create a Direct3D 11 device.
The launcher defaults to GDI. Its software presenter draws the battlefield, HUD
and cursor at their own scales, using the same rectangles as mouse input. Cutscenes
are rendered off-screen and copied to the window in a single pass so the background
clear cannot flash between frames. GPU filters
and extended menu backgrounds require a working Direct3D 11 setup. On such a setup
you can try `Renderer=d3d11` under `[Render]` and optionally pass an existing folder
of JPG or PNG backgrounds as `WBHD_MENUS` when building. An existing imported INI
takes precedence over the launcher's defaults.

## Development

- `./build.sh` cross-compiles just the DLL using `i686-w64-mingw32-g++`.
- `./script/build_and_run.sh` rebuilds and opens the app. Use `--app-only` to repackage the latest DLL without launching, or `--verify` to check the running launcher.
- `WBHD_WINE` selects an absolute path to the Wine executable. `WBHD_HOME` selects an alternate data folder. Both are optional.

```sh
launcher="dist/WarBreeds HD.app/Contents/MacOS/WarBreedsHD"
"$launcher" --discover
"$launcher" --import "/path/to/WarBreeds"
"$launcher" --check
"$launcher" --check-updates
"$launcher" --play            # English
"$launcher" --play fr         # or de for German
```

### Verification

```sh
mkdir -p build
clang++ -std=c++17 -arch arm64 -O2 tests/macos/software.cpp -o build/software-test
build/software-test
xcrun swiftc -parse-as-library macos/Installation.swift macos/Updater.swift tests/macos/discovery.swift -o build/discovery-tests
build/discovery-tests
./tests/macos/update.sh
./tests/macos/launcher.sh
./tests/terrain_paint/build.sh --no-run
./tests/macos/wine-smoke.sh
./tests/macos/game-smoke.sh "/path/to/WarBreeds"
./tests/macos/game-smoke.sh "/path/to/WarBreeds" --movies
./tests/macos/game-smoke.sh "/path/to/WarBreeds" --audio
```

The launcher test uses a stand-in for Wine and an empty game folder to check the saved
language and the settings passed to the game. GitHub runs everything down to the Wine
probe for each pull request that touches these files (`.github/workflows/macos.yml`).

The Wine probe runs without game data and checks that the local x86 DLL actually
loaded. The game tests use separate copies under `build/`. The default mode runs a German skirmish
with the window and sound disabled, checks zoom and the pause menu, then prints
the location of its logs and screenshots. The movie mode checks the buffered GDI
output of both intro videos. The audio test opens a visible game window. With
the Steam files present, it checks the actual menu to skirmish music transition,
the exit of the playback helpers, and the original music files. Temporary folders can be removed
after Wine exits. Do not commit any imported game files.

To run the native terrain painter checks against the original maps, place your
game copy at `testgame/` and run `./build/terrain_paint/terrain_paint_test . build/terrain_paint`.
Multiplayer and long play sessions require separate testing.
