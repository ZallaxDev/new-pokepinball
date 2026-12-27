#!/usr/bin/env bash
# Tries the Mac app (macos_port/scripts/build.sh): imports a ROM, plays
# recorded games headless and compares the game's own pictures with the other
# platforms' (switch_port/scripts/check_frames.sha256), then one short run with
# a window, only to be looked at. The pictures are the game's art: OUT is for
# whoever has the ROM, not to be published.
#
#   macos_port/tests/play.sh ROM MODELS_PACK OUT
set -euo pipefail
. "$(cd "$(dirname "$0")/../scripts" && pwd)/env.sh"
[ $# -eq 3 ] || { echo "usage: play.sh ROM MODELS_PACK OUT" >&2; exit 2; }
ROM="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
MODELS="$2"
mkdir -p "$3"
OUT="$(cd "$3" && pwd)"
APP="$MACOS_PORT/build/New Pokepinball.app"
GAME="$APP/Contents/MacOS/pinballnx"
FRAMES=1000,1700,2400

DATA="$OUT/data"
mkdir -p "$DATA"
# (What is made from the ROM does not stay with the pictures.)
trap 'rm -rf "$DATA"' EXIT
cp "$MODELS" "$DATA/models.pack"

FAILED=0

# One run of the program, until it ends by itself (macOS has no timeout). Its
# output, log and pictures go to OUT/name. Its status is left in STATUS.
run() { # name seconds headless argument...
    local name="$1" limit="$2" headless="$3" pid t=0
    shift 3
    mkdir -p "$OUT/$name"
    rm -f "$DATA/log.txt" "$DATA"/*.bmp
    PINBALL_DATA_DIR="$DATA" PINBALL_HEADLESS="$headless" PINBALL_SIZE=1280x720 \
        "$GAME" "$@" >"$OUT/$name/out.txt" 2>"$OUT/$name/err.txt" &
    pid=$!
    while kill -0 "$pid" 2>/dev/null && [ "$t" -lt "$limit" ]; do
        sleep 2
        t=$((t + 2))
    done
    STATUS=0
    if kill -0 "$pid" 2>/dev/null; then
        echo "$name: still running after $limit s"
        kill -9 "$pid" 2>/dev/null || true
    fi
    wait "$pid" || STATUS=$?
    echo "$name: status $STATUS, about $t s"
    mv "$DATA"/*.bmp "$OUT/$name/" 2>/dev/null || true
    cp "$DATA/log.txt" "$OUT/$name/" 2>/dev/null || echo "$name: no log"
}

check() { # name: the run ended well, with no error in the log
    [ "$STATUS" -eq 0 ] || FAILED=1
    if grep -h '^\[error\]' "$OUT/$1/log.txt" 2>/dev/null; then FAILED=1; fi
}

play() { # script
    local n
    run "$1" 900 1 save=0 gameboy_asked=1 "script=@$1" "dump=$FRAMES" exit=2401
    check "$1"
    for n in 01000 01700 02400; do
        if [ "$(grep " $1/frame_$n.bmp" "$ROOT/switch_port/scripts/check_frames.sha256" | cut -d' ' -f1)" = \
             "$(shasum -a 256 "$OUT/$1/frame_$n.bmp" 2>/dev/null | cut -d' ' -f1)" ]; then
            echo "$1: frame $n is the reference's"
        else
            echo "$1: frame $n is NOT the reference's"
            FAILED=1
        fi
    done
}

run import 600 1 save=0 language=0 "rom=$ROM" exit=1
check import
[ -s "$DATA/game.pack" ] || { echo "the ROM was not imported"; FAILED=1; }
play soak_ruby
play play_sapphire
# With a window, as a player runs it: its pictures (screen_*.bmp), and whether
# it ran, are only told; a runner's display is not a Mac's.
run window 180 0 save=0 gameboy_asked=1 language=0 dump=300,600 exit=601
if [ "$STATUS" -eq 0 ] && [ -f "$OUT/window/screen_00600.bmp" ]; then
    echo "window: ran, with pictures (look at them)"
else
    echo "window: did not run to its end (not counted as a failure)"
fi
grep -h '^\[error\]\|OpenGL' "$OUT/window/log.txt" 2>/dev/null | head -5 || true
# What macOS says of a program that crashed.
find ~/Library/Logs/DiagnosticReports -name 'pinballnx*' -newer "$APP/Contents/Info.plist" -exec cp {} "$OUT/" \; 2>/dev/null || true
exit "$FAILED"
