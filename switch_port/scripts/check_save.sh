#!/usr/bin/env bash
# The save (pokepinball.sav, src/nx_file.c and FlushSave) when things go wrong:
# the power cut at each step of writing it, as the PCs and Android do it and as
# the Switch does, a full disk, and what a cut leaves behind at the next start.
#
#   switch_port/scripts/check_save.sh [PROGRAM]
#
# PROGRAM: build/host/pinballnx by default (one with the game's data inside).
# --unit-only: only the native fault-injection tests, no game or ROM required.
# OLD=PROGRAM: another version's, 1.0.0's: the same game has to leave the same
# bytes in both, and each has to go on with the other's saved game.
# Its folders are its own; the full disk is a small one in memory (unshare).
set -uo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
UNIT_ONLY=0
if [ "${1:-}" = --unit-only ]; then
    UNIT_ONLY=1
    shift
else
    GAME="$(realpath "${1:-$PORT/build/host/pinballnx}")" || exit 1
fi
WORK="$(mktemp -d "${TMPDIR:-/tmp}/check-save.XXXXXX")"
trap 'rm -rf "$WORK"' EXIT
FAILED=0
say() { printf '%-6s %s\n' "$1" "$2"; [ "$1" = ok ] || FAILED=1; }
is() { local name=$1; shift; if "$@"; then say ok "$name"; else say WRONG "$name"; fi; }

# ── Each step cut, each step refused ─────────────────────────────────────────
wrap=-Wl
for f in fopen fwrite fflush fsync fclose rename remove; do wrap+=",--wrap=$f"; done
steps() { # FLAG...: save_test.c built so, and run
    mkdir -p "$WORK/steps"
    ${CC:-gcc} -std=gnu11 -O1 -U_FORTIFY_SOURCE -Wall -Wextra "$@" -I"$PORT/include" \
        "$PORT/scripts/save_test.c" "$PORT/src/nx_file.c" "$wrap" -o "$WORK/save_test" || return 2
    "$WORK/save_test" "$WORK/steps" >"$WORK/steps.txt"
    local status=$?
    sed 's/^/       /' "$WORK/steps.txt" | tail -4
    return $status
}
is "cut and refused at each step (Linux, Windows, Android)" steps
is "cut and refused at each step (Switch)" steps -DNX_FILE_AS_SWITCH
steps -DAS_1_0_0 >/dev/null
[ $? = 1 ] && say ok "1.0.0's way fails it" || say WRONG "1.0.0's way passes it: the test sees nothing"

if [ "$UNIT_ONLY" = 1 ]; then
    exit "$FAILED"
fi

# ── The game ─────────────────────────────────────────────────────────────────
# A new game of Ruby, saved and left from the pause at 2500.
saves() { awk '$1 < 2400' "$PORT/scripts/input/soak_ruby.txt"; printf '%s\n' '2400 -' '2410 START' '2416 -' \
    '2460 DOWN' '2466 -' '2480 DOWN' '2486 -' '2500 A' '2506 -'; }
play() { # FOLDER PROGRAM LAST-FRAME [ARGUMENT...]
    local data=$1 game=$2 last=$3
    shift 3
    (cd "$data" && LANG=C PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$data" PINBALL_SIZE=640x360 PINBALL_EXIT_FRAME="$last" \
        timeout 120 "$game" language=0 gameboy_asked=1 "$@" >/dev/null 2>"$WORK/err")
}
new() { mkdir -p "$WORK/$1"; saves >"$WORK/$1/input_script.txt"; }
quiet() { rm -f "$1/input_script.txt"; } # what follows is started and nothing more
sum() { [ -f "$1" ] && sha256sum <"$1" | cut -d' ' -f1; }

new normal; play "$WORK/normal" "$GAME" 1200
FIRST="$WORK/first.sav"; cp "$WORK/normal/pokepinball.sav" "$FIRST"
play "$WORK/normal" "$GAME" 3200
GOOD="$WORK/good.sav"; cp "$WORK/normal/pokepinball.sav" "$GOOD"
size() { stat -c %s "$1" 2>/dev/null; }
is "a game is saved, and no .tmp is left" test "$(size "$GOOD")" = 32768 -a "$(sum "$GOOD")" != "$(sum "$FIRST")" -a ! -e "$WORK/normal/pokepinball.sav.tmp"

whole() { play "$1" "$GAME" 60 && [ "$(sum "$1/pokepinball.sav")" = "$(sum "$GOOD")" ] && [ ! -e "$1/pokepinball.sav.tmp" ]; }
mkdir "$WORK/lone"; cp "$GOOD" "$WORK/lone/pokepinball.sav.tmp"
is "only the .tmp is left: it is the save" whole "$WORK/lone"
mkdir "$WORK/short"; cp "$GOOD" "$WORK/short/pokepinball.sav.tmp"; head -c 9000 "$GOOD" >"$WORK/short/pokepinball.sav"
is "a save cut short beside a whole .tmp" whole "$WORK/short"
mkdir "$WORK/half"; cp "$GOOD" "$WORK/half/pokepinball.sav"; head -c 9000 "$FIRST" >"$WORK/half/pokepinball.sav.tmp"
is "a save beside half a .tmp" whole "$WORK/half"
mkdir "$WORK/off"; cp "$GOOD" "$WORK/off/pokepinball.sav.tmp"
play "$WORK/off" "$GAME" 60 save=0
is "save=0 touches nothing" test -e "$WORK/off/pokepinball.sav.tmp" -a ! -e "$WORK/off/pokepinball.sav"

# ── A full disk ──────────────────────────────────────────────────────────────
# In a disk of 1 MB of its own. $1: what makes room, once the game has said
# that it could not write.
full() {
    export -f play saves; export PORT GAME WORK FIRST ROOM=$1
    unshare -rm bash -c '
        mkdir -p "$WORK/disk"; mount -t tmpfs -o size=1m tmpfs "$WORK/disk" || exit 3
        D="$WORK/disk"; cp "$FIRST" "$D/pokepinball.sav"; saves >"$D/input_script.txt"
        cat /dev/zero >"$D/filler" 2>/dev/null
        rm -f "$WORK/err"; play "$D" "$GAME" 20000 & game=$!
        for i in $(seq 1 600); do
            grep -q "save file could not be written" "$WORK/err" 2>/dev/null && break
            kill -0 $game 2>/dev/null || break
            sleep 0.05
        done
        cmp -s "$FIRST" "$D/pokepinball.sav" && echo kept >"$WORK/full.txt" || echo lost >"$WORK/full.txt"
        [ "$ROOM" = 1 ] && rm "$D/filler"
        wait $game; echo "status $?" >>"$WORK/full.txt"
        cp "$D/pokepinball.sav" "$WORK/full.sav"; ls "$D" >>"$WORK/full.txt"'
}
said() { grep -c "$1" "$WORK/err"; }
if unshare -rm true 2>/dev/null; then
    full 0
    is "a full disk: said once, the last save kept, the game goes on" test "$(said 'save file could not be written')" = 1 \
        -a "$(sum "$WORK/full.sav")" = "$(sum "$FIRST")" -a "$(head -2 "$WORK/full.txt" | tr '\n' ' ')" = "kept status 0 "
    is "and nothing half written is left" bash -c '! grep -q tmp "$1"' _ "$WORK/full.txt"
    full 1
    # (Written while it plays, not when it leaves: that is said before the end.)
    is "room is made: it is written while the game goes on" test "$(said 'the save file is written now')" = 1 \
        -a "$(sum "$WORK/full.sav")" = "$(sum "$GOOD")" \
        -a "$(grep -n 'the save file is written now' "$WORK/err" | cut -d: -f1)" -lt "$(grep -n 'exit after' "$WORK/err" | cut -d: -f1)"
else
    echo "       (no full disk here: unshare is not allowed)"
fi

# ── The other version ────────────────────────────────────────────────────────
# Its saved game gone on with, from the menu: the same picture of the table.
goes_on() { # FOLDER PROGRAM SAVE
    mkdir -p "$WORK/$1"; cp "$3" "$WORK/$1/pokepinball.sav"; rm -f "$WORK/$1"/*.bmp
    printf '%s\n' '720 START' '724 -' '820 A' '824 -' '1000 A' '1004 -' >"$WORK/$1/input_script.txt"
    play "$WORK/$1" "$2" 1601 dump=1600
    sum "$WORK/$1/frame_01600.bmp"
}
if [ -n "${OLD:-}" ]; then
    OLD="$(realpath "$OLD")"
    new old; play "$WORK/old" "$OLD" 1200; play "$WORK/old" "$OLD" 3200
    is "the other version leaves the same bytes" cmp -s "$GOOD" "$WORK/old/pokepinball.sav"
    ours="$(goes_on ours "$GAME" "$WORK/old/pokepinball.sav")"; theirs="$(goes_on theirs "$OLD" "$GOOD")"
    fresh="$(goes_on fresh "$GAME" "$FIRST")"
    is "each goes on with the other's saved game" test -n "$ours" -a "$ours" = "$theirs" -a "$ours" != "$fresh"
else
    echo "       (OLD is not given: the save is not compared with another version's)"
fi
exit $FAILED
