#!/usr/bin/env bash
# The Game Boy tables in the game (src/nx_gameboy.c), without a window: their
# ROM and files that are not it; a new game on each table to its end, the score
# signed and kept, each table's apart; a game saved, left and gone on with; a
# saved game not lost by quitting another table's; the pause's press kept from the
# table, and what a save that cannot be leaves. And the remastered Red: its
# game saved and gone on with, its scores, and nothing of Ruby's, of the classic
# Red's or of its own changed by the others.
#   switch_port/scripts/check_gameboy.sh ROM     (after the host build; under a minute)
# ROM: Pokémon Pinball for Game Boy Color, SHA-1 9402014d...: it is not in git.
# What is seen is not checked: OUT=FOLDER keeps the frames, to be looked at.
set -uo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
GAME="${GAME:-$PORT/build/host/pinballnx}"
ROM="$(realpath "$1")"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
FAILED=0
say() { printf '%-6s %s\n' "$1" "$2"; [ "$1" = ok ] || FAILED=1; }
is() { if eval "$2"; then say ok "$1"; else say WRONG "$1"; fi; }
tap() { printf '%s\n' "$1 $2" "$(($1 + 4)) -"; }

# From the title to the Game Boy page, the table (0, 1) under the cursor. (With a
# saved game of Ruby's, RUBYS, the title's cursor is on going on with it.)
page() { tap 720 START; tap 820 A; [ -z "${RUBYS:-}" ] || tap 960 UP; tap 1000 A; tap 1200 RIGHT; tap 1230 RIGHT; [ "$1" = 0 ] || tap 1260 RIGHT; }
# FOLDER LAST [NAME=VALUE...] -- [ARG...]: the keys come in; the data folder is the last run's.
play() {
    local dir="$WORK/$1" last="$2" env=()
    shift 2
    while [ "$1" != -- ]; do env+=("$1"); shift; done
    shift
    mkdir -p "$dir"
    cat >"$dir/keys.txt"
    (cd "$dir" && env "${env[@]}" LANG=C HOME="$dir" PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$dir" PINBALL_SIZE=1280x720 \
        PINBALL_EXIT_FRAME="$last" timeout 100 "$GAME" "classic=${CLASSIC:-1}" script=keys.txt "$@" >out 2>err) || say WRONG "$dir: the game ended with an error"
    [ -z "${OUT:-}" ] || { mkdir -p "$OUT/$(basename "$dir")" && cp "$dir"/*.bmp "$OUT/$(basename "$dir")/" 2>/dev/null; }
}
# FOLDER FRAME: that frame, one of the log's (each 300), is the title's.
at_title() { grep -q "frame $2 main 1 " "$WORK/$1/err"; }
# The six bytes of points at a place of the battery (each table's best).
points() { od -An -tx1 -j"$2" -N6 "$WORK/$1/gameboy.sav" 2>/dev/null | tr -d ' \n'; }

files() {
    local name
    head -c 500000 "$ROM" >"$WORK/cut.gbc"
    cat "$ROM" "$WORK/cut.gbc" >"$WORK/long.gbc"
    cp "$ROM" "$WORK/changed.gbc" && printf 'x' | dd of="$WORK/changed.gbc" bs=1 seek=600000 conv=notrunc status=none
    cp "$ROM" "$WORK/region.gbc" && printf 'J' | dd of="$WORK/region.gbc" bs=1 seek=322 conv=notrunc status=none
    head -c 1048576 /dev/zero >"$WORK/other.gbc"
    for name in cut long changed region other none; do
        play "f_$name" 5 -- save=0 "gbrom=$WORK/$name.gbc" </dev/null
        is "$name: refused, and nothing kept" "grep -q '\[error\] gameboy: ' '$WORK/f_$name/err' && ! ls '$WORK/f_$name'/gameboy* >/dev/null 2>&1"
    done
}

# TABLE: its last ball lost with a score to sign (poked in), then the game again.
over() {
    local at=$((13 * 5 * $1)) other=$((13 * 5 * (1 - $1))) frame first
    {
        page "$1"; tap 1400 A; printf '1600 ZR\n1660 -\n'
        for ((frame = 2100; frame < 2820; frame += 60)); do tap $frame A; done
    } | play "over$1" 3010 PINBALL_GB_WRITE=300:D46C=55,300:D46D=99,300:D49D=3,300:D49E=3,300:D4A4=0,300:D4A3=1 -- "gbrom=$ROM" dump=1800,2300,2990
    is "table $1: the game ends" "grep -q 'gameboy: phase 6' '$WORK/over$1/err'"
    # (Red's is over sooner, and the last of the A's above then choose in that menu.)
    is "table $1: and leaves to the title's menu" "at_title over$1 $((2700 + 300 * $1))"
    first="$(points "over$1" $at)"
    is "table $1: its best is kept ($first)" "[ '${first:4:4}' = 5599 ]"
    is "table $1: not the other's" "[ '$(points "over$1" $other)' != '$first' ]"
}

# Going on from the pause with A or B: held or let go at once, the table is the
# same, and it is not with the same button pressed later (the flipper, the tilt).
resumed() {
    local key how
    for key in A B; do
        for how in tap held later; do
            {
                page 0; tap 1400 A; printf '1600 ZR\n1660 -\n'; tap 1700 START; printf '1760 %s\n' "$key"
                case $how in tap) echo '1764 -' ;; held) echo '1830 -' ;; later) printf '1764 -\n1800 %s\n1830 -\n' "$key" ;; esac
            } | play "resumed_$key$how" 1830 -- save=0 "gbrom=$ROM" dump=1755,1820
        done
        is "$key on the pause's first line: not the table's" "cmp -s '$WORK/resumed_${key}tap/screen_01820.bmp' '$WORK/resumed_${key}held/screen_01820.bmp'"
        is "   pressed after it: the table's" "! cmp -s '$WORK/resumed_${key}tap/screen_01820.bmp' '$WORK/resumed_${key}later/screen_01820.bmp'"
    done
}

# The game's own menu kept from opening (its key, poked), so that the save cannot
# be: the pause has to be there after it, and the game to go on from it.
unsaved() {
    corner() { tail -c +55 "$WORK/unsaved/screen_0$1.bmp" | head -c 300 | cksum; } # (dark under the pause, whose pokeballs turn)
    { page 0; tap 1400 A; printf '1600 ZR\n1660 -\n'; tap 1700 START; tap 1760 DOWN; tap 1780 DOWN; tap 1800 A; tap 2400 START; } \
        | play unsaved 2500 PINBALL_GB_WRITE=100:D954=40 -- "gbrom=$ROM" dump=1755,2250,2390,2490
    is "a save that cannot be: said, and the pause still there" "grep -q '\[error\] gameboy: the game could not be saved' '$WORK/unsaved/err' \
        && [ '$(corner 1755)' = '$(corner 2250)' ] && [ '$(corner 1755)' = '$(corner 2390)' ]"
    is "   and START goes on" "[ '$(corner 1755)' != '$(corner 2490)' ] && ! grep -q 'gameboy: phase 5' '$WORK/unsaved/err'"
}

# A game saved on Red; one on Blue left without saving; Red's gone on with.
saved() {
    { page 0; tap 1400 A; printf '1600 ZR\n1660 -\n'; tap 1900 START; tap 1960 DOWN; tap 1980 DOWN; tap 2000 A; } \
        | play saved 2300 -- "gbrom=$ROM" dump=1950,2290
    is "saved from the pause" "grep -q 'gameboy: phase 5' '$WORK/saved/err'"
    cp "$WORK/saved/gameboy-games.sav" "$WORK/games"
    { page 1; tap 1400 A; tap 1900 START; tap 1960 UP; tap 2000 A; tap 2080 A; } | play saved 2300 -- dump=1990
    # (Each table has half of the file; the other half is Blue's, which has had a game begun.)
    is "the other table left without saving: the game saved is still there" \
        "cmp -s -n 2446 '$WORK/saved/gameboy-games.sav' '$WORK/games' && ! head -c 2446 '$WORK/games' | tr -d '\377' | cmp -s - /dev/null"
    { page 0; tap 1400 A; tap 1500 A; } | play saved 2000 -- dump=1450,1990
    is "gone on with" "grep -q 'gameboy: phase 2, score' '$WORK/saved/err'"
}

# Saved before the first A, when the ROM takes no other button; and with files that cannot be written.
early() {
    { page 1; tap 1400 A; tap 1900 START; tap 1960 DOWN; tap 1980 DOWN; tap 2000 A; } | play early 2200 -- "gbrom=$ROM" dump=2190
    is "saved before a place is chosen" "grep -q 'gameboy: phase 5' '$WORK/early/err'"
    mkdir -p "$WORK/full/gameboy.sav.tmp" "$WORK/full/gameboy-games.sav.tmp"
    { page 0; tap 1400 A; tap 1900 START; tap 1960 DOWN; tap 1980 DOWN; tap 2000 A; } | play full 2410 -- "gbrom=$ROM" dump=2390
    is "no room: back to the page of its table, which says so" "! at_title full 2400"
    is "no room: said in the log, and the game goes on" "grep -q 'could not be written' '$WORK/full/err' && [ ! -e '$WORK/full/gameboy.sav' ]"
}

# Parts of the remaster's save memory, as sums. Ruby's: its saved game and both tables' scores.
part() { tail -c +$(($2 + 1)) "$WORK/$1/pokepinball.sav" | head -c "$3" | sha256sum; }
rubys() { part "$1" $((0x544)) $((0x1410)); part "$1" $((0xE8)) $((0x180)); }
reds() { part "$1" $((0x2000)) $((0x1411)); part "$1" $((0x3500)) $((0x100)); }
leave() { tap "$1" START; tap $(($1 + 60)) DOWN; tap $(($1 + 80)) DOWN; tap $(($1 + 100)) A; } # saving

# The remastered Red, Ruby and the classic Red in one data folder, each with a saved game.
remaster() {
    local CLASSIC=0 RUBYS='' ruby red classic f
    { tap 720 START; tap 820 A; tap 1000 A; tap 1330 A; tap 1450 A; leave 2300; } | play new 2600 -- "gbrom=$ROM" dump=2590
    ruby="$(rubys new)" red="$(reds new)"
    CLASSIC=1 RUBYS=1
    { page 0; tap 1400 A; printf '1600 ZR\n1660 -\n'; leave 1900; } | play new 2300 -- dump=2290
    classic="$(sha256sum <"$WORK/new/gameboy-games.sav")"
    is "the classic Red saved: the remaster's memory as it was" "[ '$ruby$red' = \"\$(rubys new)\$(reds new)\" ]"
    CLASSIC=0
    { page 0; tap 1330 A; tap 1450 A; printf '2150 ZR\n2200 -\n'; leave 2700; } | play new 3000 -- dump=1420,2690,2990
    is "the remastered Red saved" "[ '$red' != \"\$(reds new)\" ]"
    is "with it, Ruby's as it was" "[ '$ruby' = \"\$(rubys new)\" ]"
    is "with it, the classic Red's as it was" "[ '$classic' = \"\$(sha256sum <'$WORK/new/gameboy-games.sav')\" ]"
    red="$(part new $((0x3500)) $((0x100)))"
    # Gone on with, and its last ball lost with a score that enters.
    { page 0; tap 1330 A; tap 1450 A; for f in 2700 2900 3100 3300 3400 3500 3600 3700; do tap $f A; done; } \
        | play new 4100 PINBALL_DEBUG=2050:hudmax,2060:nosaver,2070:lastball,2080:drain -- dump=1420,1800,3080,3350,3650,4090
    is "the remastered Red gone on with to its end: its scores kept" "[ '$red' != \"\$(part new $((0x3500)) $((0x100)))\" ]"
    is "with it, Ruby's as it was" "[ '$ruby' = \"\$(rubys new)\" ]"
    is "with it, the classic Red's as it was" "[ '$classic' = \"\$(sha256sum <'$WORK/new/gameboy-games.sav')\" ]"
}

files >"$WORK/1" 2>&1 &
early >"$WORK/5" 2>&1 &
over 0 >"$WORK/2" 2>&1 &
over 1 >"$WORK/3" 2>&1 &
saved >"$WORK/4" 2>&1 &
remaster >"$WORK/6" 2>&1 &
resumed >"$WORK/7" 2>&1 &
unsaved >"$WORK/8" 2>&1 &
wait
cat "$WORK"/[1-8]
if grep -q WRONG "$WORK"/[1-8]; then echo "FAILED"; exit 1; fi
echo "The Game Boy tables work."
