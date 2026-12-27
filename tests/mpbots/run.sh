#!/bin/sh
# Every tests/mpbots check, with a pass/fail result (exit 1 if anything failed).
# Needs a hidden test copy of the game (GAME, default testrun) for the program
# files; it is only read. Each run gets its own folder under build/mpbots, removed
# at the end (KEEP=1 keeps them). build/wsock32.dll is put back afterwards.
# Usage: tests/mpbots/run.sh        TURNS=15000 JOBS=8 GAME=testrun
#        VOICES=testgame/Voices     also the voice checks (fr/de GLOBSFX.MHK)
set -e
cd "$(dirname "$0")/../.."
ROOT=$PWD GAME=${GAME:-testrun} TURNS=${TURNS:-15000} JOBS=${JOBS:-8} OUT=$PWD/build/mpbots
[ -f "$GAME/WARBREED.EXE" ] || { echo "no game copy at $GAME (set GAME=)"; exit 1; }
rm -rf "$OUT"; mkdir -p "$OUT/tmpl"

[ -f build/wsock32.dll ] && cp build/wsock32.dll "$OUT/previous.dll"
PATH=/c/msys64/mingw32/bin:$PATH EXTRA_FLAGS=-DBOTTEST EXTRA_SRC=tests/mpbots/bottest.cpp sh build.sh > "$OUT/build.log" 2>&1 || { cat "$OUT/build.log"; exit 1; }
mv build/wsock32.dll "$OUT/tmpl/wsock32.dll"
[ -f "$OUT/previous.dll" ] && mv "$OUT/previous.dll" build/wsock32.dll
for f in WARBREED.EXE WARBREED.DLL _inmm.dll dplayx.dll ddraw.dll libogg.dll libvorbis.dll libvorbisfile.dll MOHAWK.W32 MOHAWK32.MMX WARBREED.CFG; do
  cp "$GAME/$f" "$OUT/tmpl/"
done
sed -e 's/^Autopilot=.*/Autopilot=0/' -e 's/^Headless=.*/Headless=1/' "$GAME/WarBreedsHD.ini" > "$OUT/tmpl/WarBreedsHD.ini"
grep -q '^Headless=1' "$OUT/tmpl/WarBreedsHD.ini" || { echo "$GAME/WarBreedsHD.ini has no Headless= line"; exit 1; }

cat > "$OUT/one.sh" <<'ONE'
d=$1; shift
cp -r tmpl "$d"; cd "$d"
env BOTTEST=x "$@" timeout 180 ./WARBREED.EXE > /dev/null 2>&1 || true
ONE

# name, then its settings. <pair>-a and <pair>-b are two machines in one match.
P8="PLAYERS=8 BOTS=6 BREED=60"
cat > "$OUT/list" <<LIST
two-two-a MACHINE=0 TURNS=$TURNS DUMP=$TURNS
two-two-b MACHINE=1 TURNS=$TURNS DUMP=$TURNS
eight-a MACHINE=0 TURNS=$TURNS DUMP=$TURNS $P8 CHOICES=3
eight-b MACHINE=1 TURNS=$TURNS DUMP=$TURNS $P8 CHOICES=3
one-human-a MACHINE=2 TURNS=$TURNS PLAYERS=8 HUMANS=1 BOTS=7 BREED=70 CHOICES=11
one-human-b MACHINE=3 TURNS=$TURNS PLAYERS=8 HUMANS=1 BOTS=7 BREED=70 CHOICES=11
four-humans-a MACHINE=0 TURNS=$TURNS PLAYERS=6 HUMANS=4 BOTS=2 BREED=90 CHOICES=5
four-humans-b MACHINE=3 TURNS=$TURNS PLAYERS=6 HUMANS=4 BOTS=2 BREED=90 CHOICES=5
no-bots-a MACHINE=0 TURNS=5000 HUMANS=4 BOTS=0
no-bots-b MACHINE=1 TURNS=5000 HUMANS=4 BOTS=0
freed-memory-a MACHINE=0 TURNS=5000 $P8 NEWFILL=0 FREEFILL=0
freed-memory-b MACHINE=1 TURNS=5000 $P8 NEWFILL=0 FREEFILL=221
control-stock-a MACHINE=0 TURNS=2000 STOCK=2
control-stock-b MACHINE=1 TURNS=2000 STOCK=2
control-memory-a MACHINE=0 TURNS=4000 BREED=60 NEWFILL=0
control-memory-b MACHINE=1 TURNS=4000 BREED=60 NEWFILL=205
control-corrupt MACHINE=0 TURNS=2000 CORRUPT=1000
older-host MACHINE=0 TURNS=600 HUMANS=3 BOTS=1 OTHERVER=2
older-joiner MACHINE=1 TURNS=600 HUMANS=3 BOTS=1 OTHERVER=2
no-mod-host MACHINE=0 TURNS=600 HUMANS=3 BOTS=1 OTHERVER=0
no-mod-joiner MACHINE=1 TURNS=600 HUMANS=3 BOTS=1 OTHERVER=0
older-no-bots MACHINE=0 TURNS=600 HUMANS=3 BOTS=0 OTHERVER=2
lobby LOBBY=1
LIST
(cd "$OUT" && xargs -P "$JOBS" -L 1 sh one.sh < list)

bad=0
check() { if [ "$1" = 0 ]; then echo "ok    $2"; else echo "FAIL  $2"; bad=1; fi; }
r() { echo "$OUT/$1/bottest-x.txt"; }
done_ok() { [ "$(tail -1 "$(r "$1")" 2>/dev/null)" = DONE ] && ! grep -q CRASH "$(r "$1")"; }
turns() { grep '^t ' "$(r "$1")" || true; }
same() { [ -n "$(turns "$1-a")" ] && [ "$(turns "$1-a")" = "$(turns "$1-b")" ]; }

for p in two-two eight one-human four-humans no-bots freed-memory; do
  if done_ok $p-a && done_ok $p-b; then same $p && s=0 || s=1; else s=1; fi
  check $s "$p: both machines finish and agree ($(turns $p-a | wc -l) checkpoints)"
done
# Every other human's hash is compared, not only one's.
[ "$(grep -o 'in sync with slot [0-9]' "$OUT/four-humans-b/WarBreedsHD.log" | sort -u | wc -l)" = 3 ] && s=0 || s=1
check $s "four-humans: the desync check covers all three others"
for p in two-two eight; do
  cmp -s "$OUT/$p-a/dump.txt" "$OUT/$p-b/dump.txt" && s=0 || s=1
  check $s "$p: the same random draws and final state"
  ! grep -q DESYNC "$OUT/$p-a/WarBreedsHD.log" && grep -q "in sync with slot" "$OUT/$p-a/WarBreedsHD.log" && s=0 || s=1
  check $s "$p: the desync check ran and stayed quiet"
done
# The tests must be able to fail: without the fixes the machines part.
for p in control-stock control-memory; do
  done_ok $p-a && done_ok $p-b && ! same $p && s=0 || s=1
  check $s "$p: the machines part without the fix"
done
grep -q "DESYNC at turn 1000" "$OUT/control-corrupt/WarBreedsHD.log" && [ -s "$OUT/control-corrupt/WarBreedsHD-desync-slot0.txt" ] && s=0 || s=1
check $s "control-corrupt: a wrong hash is reported, with its file"
# A player with another version, or without the mod: noticed by the host and by the
# others (needs the version check that counts every human, SlotHuman in pathing.cpp).
for p in older no-mod; do for m in host joiner; do
  L=$OUT/$p-$m/WarBreedsHD.log
  [ $p = older ] && why="another WarBreeds HD version" || why="a player has no WarBreeds HD"
  done_ok $p-$m && grep -q "mode original (.*$why" "$L" && grep -q "versions differ: the computer players" "$L" &&
    ! grep -q "every player has WarBreeds HD" "$L" && s=0 || s=1
  check $s "$p player, seen by the $m: Original pathfinding and the warning"
done; done
L=$OUT/older-no-bots/WarBreedsHD.log
done_ok older-no-bots && grep -q "mode original" "$L" && ! grep -q "computer players will go out of sync" "$L" && s=0 || s=1
check $s "older player, no computer players: Original pathfinding, no warning about them"
done_ok lobby && grep -q "lobby: 0 failure" "$(r lobby)" && s=0 || s=1
check $s "lobby"; grep FAIL "$(r lobby)" || true

if [ -n "$VOICES" ]; then
  python tests/mpbots/makewavs.py "$OUT/wavs"
  for l in fr de; do for k in other none good one bits8 empty long junk; do
    d=$OUT/voice-$l-$k; cp -r "$OUT/tmpl" "$d"; mkdir -p "$d/Voices/$l"
    cp "$VOICES/$l/GLOBSFX.MHK" "$d/Voices/$l/"
    case $k in other) python tests/mpbots/makewavs.py --other "$d/Voices/$l/GLOBSFX.MHK";; none) ;; *) cp "$OUT/wavs/$k/"*.wav "$d/Voices/$l/";; esac
    cp "$d/Voices/$l/GLOBSFX.MHK" "$d/before.MHK"
    (cd "$d" && VOICE=1 VOICELANG=$l BOTTEST=x timeout 60 ./WARBREED.EXE > /dev/null 2>&1 || true) &
  done; done; wait
  for l in fr de; do
    n=$OUT/voice-$l-none o=$OUT/voice-$l-other
    for k in other none good one bits8 empty long junk; do
      d=$OUT/voice-$l-$k
      [ "$(grep -c 'decoded: 0' "$(r voice-$l-$k)")" = 5 ] && cmp -s "$d/Voices/$l/GLOBSFX.MHK" "$d/before.MHK" && s=0 || s=1
      if [ $k = other ]; then  # recordings the lines can't be made from: nothing added
        [ ! -f "$d/Voices/$l/GLOBSFX-complete.MHK" ] || s=1
      elif [ $k = none ] || [ $k = good ]; then  # the healer's old line moves to the Plasma Cannon, the others stay
        cmp -s "$d/voice-110.raw" "$o/voice-10c.raw" && cmp -s "$d/voice-105.raw" "$o/voice-105.raw" && cmp -s "$d/voice-107.raw" "$o/voice-107.raw" &&
          ! cmp -s "$d/voice-106.raw" "$o/voice-106.raw" && ! cmp -s "$d/voice-10c.raw" "$o/voice-10c.raw" || s=1
        [ $k = none ] || ! cmp -s "$d/voice-106.raw" "$n/voice-106.raw" || s=1
      else  # unusable .wav files: the lines made from the player's file, as without them
        for i in 105 106 107 10c 110; do cmp -s "$d/voice-$i.raw" "$n/voice-$i.raw" || s=1; done
      fi
      check $s "voices $l, $k"
    done
  done
fi
[ -n "$KEEP" ] || rm -rf "$OUT"
[ $bad = 0 ] && echo "all passed" || echo "FAILED"
exit $bad
