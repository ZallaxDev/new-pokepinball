#!/usr/bin/env bash
# The controllers, with some that are not there (pad_test.c), in a window
# nobody sees: every press reaches the pause, at any moment of a frame and
# however long the frames are; and the menus and the game's questions take the
# buttons of each maker's controller, whichever was used last; and a table takes
# those the player set, before the camera and the guide.
#   switch_port/scripts/check_pad.sh
# Needs the Linux build (make -C switch_port PLATFORM=host) and SDL's headers.
set -uo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
GAME="${GAME:-$PORT/build/host/pinballnx}"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
FAILED=0
# shellcheck disable=SC2046
gcc -shared -fPIC -O1 -Wall $(pkg-config --cflags sdl2) "$PORT/scripts/pad_test.c" -o "$TMP/pad.so" -ldl || exit 1

# NAME LAST SCRIPT ARG...: a game with its window offscreen; PAD_* given.
game() {
    local dir="$TMP/$1" last="$2"
    mkdir "$dir"
    printf '%s\n' "$3" >"$dir/keys.txt"
    shift 3
    (cd "$dir" && LANG=C SDL_AUDIODRIVER=dummy SDL_VIDEODRIVER=offscreen LD_PRELOAD="$TMP/pad.so" \
        PINBALL_DATA_DIR="$dir" PINBALL_SIZE="${SIZE:-640x360}" PINBALL_EXIT_FRAME="$last" \
        timeout 100 "$GAME" save=0 script=keys.txt "$@" >"$dir/out" 2>"$dir/err") || {
        echo "FAILED: $(basename "$dir"): the game ended with an error"
        tail -n 5 "$dir/err"
        return 1
    }
}

# To a paused board.
PAUSE="$(head -n 14 "$PORT/scripts/input/soak_ruby.txt")
1960 START
1964 -"

# NAME LAST: 40 taps down the pause's lines, each one a line.
presses() {
    local moved
    game "$1" "$2" "$PAUSE" || return 1
    moved="$(grep -c 'pause: line' "$TMP/$1/err")"
    [ "$moved" = 40 ] || { echo "FAILED: $1: $moved presses of 40 seen"; return 1; }
    echo "$1: all the presses seen"
}

# NAME FIELD MENUS PAD ANSWER [ARG...]: from the title to a board with the first
# controller's button MENUS, then PAD's ANSWER to "go to the bonus board?":
# there it is field FIELD (0: it stayed; none: MENUS did not accept).
layout() {
    local name="$1" field="$2" menus="$3" pad="$4" answer="$5" found
    shift 5
    {
        printf '720 0 +start\n724 0 -start\n'
        for frame in 820 970 1120 1270 1420 1570 1720; do printf '%d 0 +%s\n%d 0 -%s\n' $frame "$menus" $((frame + 4)) "$menus"; done
        printf '2100 %d +%s\n2106 %d -%s\n' "$pad" "$answer" "$pad" "$answer"
    } >"$TMP/$name.txt"
    PAD_SCRIPT="$TMP/$name.txt" PINBALL_DEBUG=1800:bosshole,1830:center game "$name" 2420 "" guide_seen=3 "$@" || return 1
    found="$(sed -n 's/.*frame 2400 main 2 .*field //p' "$TMP/$name/err")"
    [ "${found:-none}" = "$field" ] || { echo "FAILED: $name: field ${found:-none}, not $field"; return 1; }
    echo "$name: as it should"
}

# NAME STEP=FRAME|none PRESSES [ARG...]: to a board with the guide, by a script;
# then the controller's PRESSES (FRAME+BUTTON for ten frames; FRAME+BUTTON:N
# for N). The guide's STEP is done from that frame on, or never.
board() {
    local name="$1" step="${2%%=*}" frame="${2#*=}" press button length found
    for press in $3; do
        button="${press#*+}" length=10
        [ "$button" = "${button#*:}" ] || length="${button#*:}" button="${button%:*}"
        printf '%d 0 +%s\n%d 0 -%s\n' "${press%%+*}" "$button" $((${press%%+*} + length)) "$button"
    done | sort -n -s >"$TMP/$name.txt"
    shift 3
    PAD_KINDS=ps5 PAD_SCRIPT="$TMP/$name.txt" game "$name" "${LAST:-3200}" "$(head -n 14 "$PORT/scripts/input/soak_ruby.txt")" guide=1 "$@" || return 1
    found="$(sed -n "s/.*guide (frame \([0-9]*\),.*: $step done.*/\1/p" "$TMP/$name/err")"
    if [ "$frame" = none ] && [ -z "$found" ] || { [ "$frame" != none ] && [ "${found:-0}" -ge "$frame" ]; }; then
        echo "$name: as it should"
    else
        echo "FAILED: $name: $step done at ${found:-no frame}, not $frame"
        return 1
    fi
}

# (The pause, its options, their controls, the right flipper's row: triangle, which skips
# the guide when nothing else is set.)
SET="1930+start:5 1950+dpdown:5 1965+a:5 2000+rightshoulder:5 2030+dpdown:5 2045+dpdown:5 2060+a:5 2090+y:20 2130+b:5 2150+b:5"
# The ball launched and kept with the flippers until the nudges' turn.
PLAY="2000+b:70"
for frame in $(seq 2300 60 2900); do PLAY+=" $frame+dpleft:8 $frame+b:8"; done
SHOULDERS="$PLAY 3050+leftshoulder 3050+rightshoulder"
# The camera's: looked down, tilted, and zoomed with what comes after.
CAMERA="$PLAY 3050+a"
for frame in $(seq 3110 60 3890); do CAMERA+=" $frame+dpleft:8 $frame+b:8"; done
CAMERA+=" 3910+righty:30 3950+dpdown:30"

PAD_KINDS=ps5 PAD_TAPS=2020:dpdown:40:60:117 presses usual 2400 & A=$!
PAD_KINDS=ps5 PAD_TAPS=2020:dpdown:40:5:117 presses shorter-than-a-frame 2400 & B=$!
PAD_KINDS=ps5 PAD_SLOW=1980:45 PAD_TAPS=1990:dpdown:40:90:150 presses 20-frames-a-second 2150 & C=$!
PAD_KINDS=ps5,xbox layout cross-then-xbox-a 3 a 1 a & D=$!
PAD_KINDS=xbox,unknown layout xbox-a-then-unknown-b 0 a 1 b & E=$!
PAD_KINDS=nintendo,ps4 layout nintendo-a-then-circle 0 b 1 b & F=$!
PAD_KINDS=xbox layout swapped-a 3 a 0 a swap_buttons=1 & G=$!
PAD_KINDS=ps4 layout circle-does-not-accept none b 0 b & H=$!
board a-set-button launch=2200 "$SET 2200+y:70" & I=$!
board not-the-one-it-replaced launch=none "$SET 2200+b:70" & J=$!
board shoulders-that-nudge nudge=3050 "$SHOULDERS" & K=$!
board shoulders-with-nothing-to-do nudge=none "$SHOULDERS" shoulders=0 & L=$!
board a-stick-pushed-nudges nudge=3050 "$PLAY 3050+rightx" & M=$!
board not-one-pressed-in nudge=none "$PLAY 3050+rightstick:20 3052+rightx:25" & N=$!
LAST=4150 board a-stick-pressed-in-zooms camera=4000 "$CAMERA 4000+rightstick:30" & O=$!
LAST=4150 board the-other-stick-too camera=4000 "$CAMERA 4000+leftstick:30" & Q=$!
LAST=4150 board not-the-shoulders camera=none "$CAMERA 4000+rightshoulder:30" & R=$!
board y-is-not-the-options launch=2000 "1960+x:5 2000+b:70" & T=$!
board a-short-tab-is launch=none "1960+tab:1 2000+b:70" & U=$!
for job in $A $B $C $D $E $F $G $H $I $J $K $L $M $N $O $Q $R $T $U; do wait "$job" || FAILED=1; done

[ $FAILED = 0 ] && echo "All checks passed."
exit $FAILED
