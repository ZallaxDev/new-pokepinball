#!/usr/bin/env bash
# Escape on a PC, and Android's Back: neither loses a game nor closes the
# program without asking (src/nx_platform.c GoBack, src/fe_quit.c).
#   switch_port/scripts/check_escape.sh [GBROM]    (after the host build; seconds)
# From the title, the menus, a board (as the GBA's too), its pause and what is
# over it; with the Game Boy's ROM, on its tables too. It looks at what the
# keys did (the log's "back:" lines), how the program ended, which screen it
# was on, and that no key that closed a pause reached the table. OUT=FOLDER keeps the last picture of each, to be looked at.
set -uo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
GAME="${GAME:-$PORT/build/host/pinballnx}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
[ $# = 0 ] || ROM="$(realpath "$1")"

tap() { printf '%s\n' "$1 $2" "$(($1 + 4)) -"; }
esc() { printf '%s KEY Escape\n' "$@"; }
back() { printf '%s KEY Back\n' "$@"; }

# case NAME LAST BACKS MAIN [ARG...]: the script comes in. BACKS: what each key
# did, in order. MAIN: the game's screen at LAST (its gMain.mainState), "waits"
# while it is held under the question or by a Game Boy table, or "closed": the
# program ended by itself before.
case_() {
    local dir="$WORK/$1" name="$1" last="$2" backs="$3" main="$4" status got at keys
    shift 4
    mkdir "$dir"
    cat >"$dir/keys.txt"
    printf 'language 0\nversion_played 999999999\n%b' "${SETTINGS:-}" >"$dir/settings.txt"
    (cd "$dir" && LANG=C HOME="$dir" PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$dir" PINBALL_SIZE=640x360 \
        PINBALL_EXIT_FRAME=$((last + 1)) timeout 100 "$GAME" save=0 script=keys.txt "dump=$last" "$@" >out 2>err)
    status=$?
    got="$(sed -n 's/^\[info\] back: //p' "$dir/err" | paste -sd,)"
    at="$(sed -n "s/^\[game\] frame $last main \([0-9]*\) .*/\1/p" "$dir/err")"
    at="${at:-waits}"
    [ -f "$dir/screen_$(printf %05d "$last").bmp" ] || at=closed
    # The keys the table was given from KEYS_FROM on: only those of KEYS.
    keys="$(sed -n 's/.*board keys \(0x[0-9A-F]*\) at frame \([0-9]*\).*/\2 \1/p' "$dir/err" |
        awk -v from="${KEYS_FROM:-999999}" '$1 > from { print $2 }' | paste -sd,)"
    [ "$keys" = "${KEYS:-}" ] || { echo "WRONG  $name: the table was given $keys (not ${KEYS:-none})"; touch "$WORK/failed"; }
    if [ $status = 0 ] && [ "$got" = "$backs" ] && [ "$at" = "$main" ] && ! grep -q '^\[error\]' "$dir/err"; then
        echo "ok     $name"
    else
        echo "WRONG  $name: status $status, $got (not $backs), screen $at (not $main)"
        touch "$WORK/failed" # (a pipe's end is a shell of its own)
    fi
    [ -z "${OUT:-}" ] || { mkdir -p "$OUT" && cp "$dir"/screen_*.bmp "$OUT/$name.bmp" 2>/dev/null; }
}

TITLE=1 PLAY=2 FIELD=10 # (include/main.h)
menu() { tap 720 START; tap 820 A; } # its menu is open at 900
board() { menu; tap 1250 A; tap 1400 A; tap 1550 A; tap 1800 ZR; }

{ esc 760 810 840 870; } | case_ title 1200 "A,asks,B,stays,asks" waits
{ esc 760 810; tap 840 A; } | case_ title-quit 1200 "A,asks,closes" closed
{ tap 720 START; back 810; tap 840 START; tap 870 B; } | case_ title-start-is-no-answer 1200 "asks,stays" $TITLE
{ menu; esc 950 1050; } | case_ menu 1200 "B,asks" waits
{ menu; tap 1000 A; } | case_ field-select 1200 "" $FIELD
{ menu; tap 1000 A; esc 1250 1450; } | case_ field-select-back 1500 "B,B" $TITLE
for i in 1 2 3 4; do
    { menu; for ((j = 0; j < i; j++)); do tap $((920 + j * 20)) DOWN; done; tap 1000 A; esc 1250; } |
        case_ "menu-$i" 1500 "B" $TITLE
done
{ menu; for j in 920 940 960; do tap $j DOWN; done; tap 1000 A; tap 1100 R; tap 1140 DOWN; tap 1160 A; esc 1200 1250; } |
    case_ button-to-set 1500 "START,B" $TITLE
KEYS_FROM=2100
KEYS=0x008 # (the START that pauses, and nothing after it)
{ board; esc 2110; tap 2170 B; } | case_ pause-left-with-b 2400 "START" $PLAY
{ board; esc 2110; tap 2170 A; } | case_ pause-left-with-a 2400 "START" $PLAY
{ board; esc 2110 2170; } | case_ pause 2400 "START,B" $PLAY
{ board; esc 2110; tap 2140 UP; tap 2160 A; esc 2200 2240; } | case_ pause-question 2400 "START,B,B" $PLAY
{ board; esc 2110; tap 2140 DOWN; tap 2160 A; esc 2200 2240; } | case_ pause-options 2400 "START,the options,B" $PLAY
KEYS=
{ board; back 2110 2170; } | case_ android-options 2400 "opens the options,the options" $PLAY
# (Over the travel's question: what closes the pause does not answer it.)
QUESTION=debug=2235:ballhold,2250:travelmode,2350:travelleft,2450:center
KEYS_FROM=2590
KEYS=0x008
{ board; tap 1900 A; esc 2600 2650; } | case_ travel-question 3000 "START,B" $PLAY $QUESTION
{ board; tap 1900 A; esc 2600; tap 2650 A; } | case_ travel-question-a 3000 "START" $PLAY $QUESTION
KEYS="0x008,0x001"
{ board; tap 1900 A; esc 2600; tap 2650 A; tap 2700 A; } | case_ travel-question-answered 3000 "START" $PLAY $QUESTION
KEYS_FROM= KEYS=
SETTINGS='classic 1\n'
{ board; esc 2110 2170; } | case_ classic-pause 2400 "START,B" $PLAY
SETTINGS=
if [ -n "${ROM:-}" ]; then
    { menu; tap 1000 A; tap 1200 RIGHT; tap 1230 RIGHT; tap 1300 A; esc 1700 1760; back 1820 1880; } |
        case_ game-boy 2100 "START,B,opens the options,the options" waits "gbrom=$ROM" classic=1
    # Left from the pause: the title's menu, where Escape is as after Ruby's.
    left() { menu; tap 1000 A; tap 1200 RIGHT; tap 1230 RIGHT; tap 1300 A; tap 1700 START; tap 1730 UP; tap 1750 A; tap 1780 LEFT; tap 1800 A; }
    left | case_ game-boy-left 2100 "" $TITLE "gbrom=$ROM" classic=1
    { left; esc 2000 2060; } | case_ game-boy-left-back 2400 "B,asks" waits "gbrom=$ROM" classic=1
    { menu; tap 1000 A; tap 1200 RIGHT; tap 1230 RIGHT; tap 1300 A; esc 1360; } |
        case_ game-boy-speed 1500 "B" $FIELD "gbrom=$ROM"
    { menu; tap 1000 A; tap 1200 RIGHT; tap 1230 RIGHT; tap 1300 A; tap 1360 A; tap 1900 ZR; esc 2110 2170; } |
        case_ game-boy-red 2400 "START,B" $PLAY "gbrom=$ROM"
    { menu; tap 1000 A; tap 1200 RIGHT; tap 1230 RIGHT; tap 1300 A; esc 1400; } |
        case_ game-boy-rom 1500 "B" $FIELD
fi
[ ! -e "$WORK/failed" ] || exit 1
echo "Escape and Back: all right."
