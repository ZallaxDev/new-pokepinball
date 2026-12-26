#!/usr/bin/env bash
# What the import (ROM_DATA=import) does when things go wrong: a ROM that is
# not the one, cut short or changed, an import killed half way, a damaged
# game.pack, no room. Each has to say so on the ROM's screen (fe_rom.c), where
# it waits for the player, and leave no game.pack, and the next try with the
# good ROM has to work. And that screen's own ways: the list of folders, back,
# stopping half way, trying again.
#   make -C switch_port PLATFORM=host ROM_DATA=import -j16
#   switch_port/scripts/check_import.sh
# MODELS_PACK: the models.pack models.lock names, downloaded (default: build/models's,
# which `make models` builds from the models' sources, not in the public repository).
set -uo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
ROM="$(realpath "${ROM:-$PORT/../pokepinballrs.gba}")"
GAME="$PORT/build/host-import/pinballnx"
WORK="$(mktemp -d)"
make -s -C "$PORT" PLATFORM=host ROM_DATA=import -j"$(nproc)" all $([ -n "${MODELS_PACK:-}" ] || echo models) >/dev/null || { echo "the build fails"; exit 1; }
trap 'rm -rf "$WORK"' EXIT
# The models beside the program, as if downloaded (check_models.sh is for that).
# The game takes only the models.pack models.lock names: with another one it
# stops at the models' screen and none of what follows is tried.
MODELS="${MODELS_PACK:-$PORT/build/models/models.pack}"
if [ "$(stat -c %s "$MODELS" 2>/dev/null)" != "$(awk '$1 == "size" {print $2}' "$PORT/models.lock")" ] \
    || [ "$(sha256sum <"$MODELS" | cut -d' ' -f1)" != "$(awk '$1 == "sha256" {print $2}' "$PORT/models.lock")" ]; then
    echo "$MODELS is not the models.pack models.lock names: give that one (MODELS_PACK=FILE, its url in"
    echo "models.lock), or, if the models changed, prepare a new one (models_release.py) first"
    exit 1
fi
mkdir "$WORK/build"
cp "$GAME" "$PORT"/build/host-import/*.pack "$WORK/build/"
cp "$MODELS" "$WORK/build/models.pack"
GAME="$WORK/build/pinballnx"
DATA="$WORK/data"
FAILED=0
export PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$DATA" PINBALL_EXIT_FRAME=30 PINBALL_SIZE=640x360 LANG=C
# (The list of folders starts in this one's downloads.)
export HOME="$WORK/home"; unset XDG_CONFIG_HOME
mkdir -p "$HOME/Downloads/Games"

play() { (cd "$WORK" && "$GAME" save=0 language=0 gameboy_asked=1 "$@" >/dev/null 2>"$WORK/err"); }
say() { printf '%-9s %s\n' "$1" "$2"; [ "$1" = ok ] || FAILED=1; }
# CODE NAME EXPECTED-MESSAGE [ARGUMENT...]: that message, the screen for it (the
# last frame is the ROM's screen still, and CODE is nx_rom.h's) and no pack.
refuses() {
    local code=$1 name=$2 wanted=$3 status said
    shift 3
    [ -w "$DATA" ] && rm -f "$DATA"/*.bmp
    play dump=29 "$@"
    status=$?
    said="$(grep -F '[error] rom: ' "$WORK/err" | tail -1)"
    if [ $status = 0 ] && [ -n "$said" ] && [[ "$said" == *"$wanted"* ]] && [ ! -e "$DATA/game.pack" ] \
        && grep -qF "problem $code is shown" "$WORK/err" && { [ ! -w "$DATA" ] || [ -n "${NO_FRAMES:-}" ] || [ -s "$DATA/rom_00029.bmp" ]; }
    then say ok "$name: ${said#*rom: }"
    else say WRONG "$name (status $status, $(ls "$DATA" | tr '\n' ' ')): $said"; fi
}
# NAME [ARGUMENT...]: the ROM is asked for, with nothing wrong.
asks() {
    local name=$1 status
    shift
    rm -f "$DATA"/*.bmp
    play dump=29 "$@"
    status=$?
    if [ $status = 0 ] && [ -s "$DATA/rom_00029.bmp" ] && ! grep -F '[error]' "$WORK/err" | grep -qv "game.pack's" && [ ! -e "$DATA/game.pack.tmp" ]
    then say ok "$name"; else say WRONG "$name (status $status, $(ls "$DATA" | tr '\n' ' ')): $(tail -2 "$WORK/err")"; fi
}
# NAME SCRIPT: the good ROM, through the screen with those keys.
keys() { printf "$2" >"$DATA/input_script.txt"; works "$1" "${@:3}"; rm -f "$DATA/input_script.txt"; }
works() {
    if play "${@:2}" && [ -f "$DATA/game.pack" ] && [ ! -e "$DATA/game.pack.tmp" ] && ! grep -F '[error]' "$WORK/err" | grep -qv "game.pack's"
    then say ok "$1"; else say WRONG "$1: $(tail -2 "$WORK/err")"; fi
}
new() { rm -rf "$DATA"; mkdir -p "$DATA"; }
# OFFSET BYTES(printf) FILE
poke() { printf "$2" | dd of="$3" bs=1 seek="$1" conv=notrunc status=none; }
# NAME FILE: the middle of that entry of a game.pack (nx_rom.c's Header), from its header.
middle() {
    python3 - "$1" "$2" <<'PY'
import struct, sys
d = open(sys.argv[2], "rb").read(32 + 32 * 48)
count = struct.unpack_from("<I", d, 16)[0]
for i in range(count):
    name, at, size = struct.unpack_from("<24sQQ", d, 32 + 48 * i)
    if name.rstrip(b"\0").decode() == sys.argv[1]:
        print(at + size // 2)
        break
else:
    print(-1)
PY
}

new
asks "no ROM"; [ -e "$DATA/game.pack" ] && say WRONG "a pack from nothing"
refuses 8 "a ROM that is not there" "could not be opened" "rom=$WORK/nothing.gba"
head -c 8388608 /dev/urandom >"$WORK/other.gba"
refuses 2 "another file" "is not Pokemon" "rom=$WORK/other.gba"
cp "$ROM" "$WORK/japan.gba"; poke $((0xAF)) J "$WORK/japan.gba"
refuses 3 "another region's" "BPPJ" "rom=$WORK/japan.gba"
: >"$WORK/empty.gba"
refuses 2 "an empty file" "is not Pokemon" "rom=$WORK/empty.gba"
head -c 5000000 "$ROM" >"$WORK/cut.gba"
refuses 4 "a ROM cut short" "cut short" "rom=$WORK/cut.gba"
head -c 8388607 "$ROM" >"$WORK/cut.gba"
refuses 4 "a ROM short of a byte" "cut short" "rom=$WORK/cut.gba"
(cat "$ROM"; echo) >"$WORK/long.gba"
refuses 5 "a longer ROM" "longer" "rom=$WORK/long.gba"
cp "$ROM" "$WORK/changed.gba"; poke 4000000 'Z!' "$WORK/changed.gba"
refuses 6 "a changed ROM" "SHA-1" "rom=$WORK/changed.gba"
refuses 9 "a folder" "could not be read" "rom=$WORK"
chmod a-w "$DATA"
refuses 11 "a data folder that cannot be written" "could not be written" "rom=$ROM"
chmod u+w "$DATA"
(ulimit -f 20000; trap '' XFSZ; NO_FRAMES=1; refuses 10 "no room for game.pack" "could not be saved" "rom=$ROM"; exit $FAILED) || FAILED=1
python3 -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1], "w").write(sys.argv[2], "a.gba")' "$WORK/rom.zip" "$WORK/cut.gba"
refuses 7 "a compressed one" "compressed" "rom=$WORK/rom.zip"
works "and then the good ROM" "rom=$ROM"

# The screen. In the list, Games/ is the first row; in Games/, the ROM the second.
cp "$WORK/cut.gba" "$HOME/Downloads/Games/a cut one.gba"; cp "$ROM" "$HOME/Downloads/Games/Pinball (USA).GBA"
touch "$HOME/Downloads/Games/notes.txt" "$HOME/Downloads/Games/.hidden.gba"
open='4 A\n6 -\n8 A\n10 -\n'
new; keys "chosen in the list" "${open}12 DOWN\n14 -\n16 A\n18 -\n"
# (The bad one is read on a thread meanwhile, and frames go by at 15 ms each: 3 s for it.)
new; printf "${open}12 A\n14 -\n220 A\n222 -\n224 DOWN\n226 -\n227 A\n228 -\n" >"$DATA/input_script.txt"; PINBALL_EXIT_FRAME=230 play
grep -q "cut short" "$WORK/err" && [ -f "$DATA/game.pack" ] && say ok "a bad one, and then another" || say WRONG "a bad one, and then another: $(tail -2 "$WORK/err")"
new; printf '4 B\n6 -\n' >"$DATA/input_script.txt"; play dump=2
[ -s "$DATA/rom_00002.bmp" ] && [ -s "$DATA/language_00002.bmp" ] && say ok "back is the language's list" || say WRONG "back: $(ls "$DATA" | tr '\n' ' ')"
new; printf '2 B\n4 -\n6 A\n8 -\n' >"$DATA/input_script.txt"; asks "stopped half way" "rom=$ROM"
[ -e "$DATA/game.pack" ] && say WRONG "stopped, and there is a game.pack"
new; keys "asked whether to stop: no" "2 B\n4 -\n6 B\n8 -\n" "rom=$ROM"
new; printf '2 B\n4 -\n' >"$DATA/input_script.txt"; works "never answered: it goes on" "rom=$ROM"

# The Game Boy tables' ROM, asked for once the game's is chosen (GB_ROM: that
# ROM, not in git). The same keys go through both lists: each has one file.
mkdir "$WORK/both"; cp "$ROM" "$WORK/both/ruby.gba"
offer() { rm -f "$DATA"/*.bmp; printf '4 A\n6 -\n8 A\n10 -\n12 A\n14 -\n16 A\n18 -\n%b' "$1" >"$DATA/input_script.txt"
    HOME="$WORK/twohome" PINBALL_EXIT_FRAME=${2:-400} play dump=2,150,${2:-400} gameboy_asked=0; rm -f "$DATA/input_script.txt"; }
mkdir -p "$WORK/twohome/Downloads"; mv "$WORK/both/ruby.gba" "$WORK/twohome/Downloads/"
in_game() { [ -f "$DATA/screen_00002.bmp" ]; }
new; head -c 700000 /dev/urandom >"$WORK/twohome/Downloads/other.gbc"
offer ''; [ -s "$DATA/gbrom_00150.bmp" ] && grep -q "gameboy: the ROM's problem" "$WORK/err" && [ ! -e "$DATA/gameboy.gbc" ] && ! in_game && [ -f "$DATA/game.pack" ] \
    && say ok "the Game Boy's, a wrong file: said, with the game's kept" || say WRONG "the Game Boy's, a wrong file: $(ls "$DATA" | tr '\n' ' ')$(tail -2 "$WORK/err")"
new; offer '200 B\n204 -\n230 B\n234 -\n'; [ ! -e "$DATA/gameboy.gbc" ] && in_game \
    && say ok "   and then passed over: the game goes on" || say WRONG "   and then passed over: $(ls "$DATA" | tr '\n' ' ')"
if [ -n "${GB_ROM:-}" ]; then
    new; cp "$GB_ROM" "$WORK/twohome/Downloads/other.gbc"; offer ''
    cmp -s "$GB_ROM" "$DATA/gameboy.gbc" && in_game && say ok "both ROMs in the first run" || say WRONG "both ROMs: $(ls "$DATA" | tr '\n' ' ')$(tail -2 "$WORK/err")"
else
    echo "NOT TRIED: the right Game Boy ROM (GB_ROM=FILE)"
fi
new; works "a ROM given by an argument: nothing more is asked" "rom=$ROM" gameboy_asked=0
[ -e "$DATA/gbrom_00029.bmp" ] && say WRONG "the Game Boy's was asked for"
# Once answered it is written down, and not asked again.
new; echo "language 0" >"$DATA/settings.txt"; printf '4 A\n6 -\n8 A\n10 -\n12 A\n14 -\n16 A\n18 -\n200 B\n204 -\n230 B\n234 -\n' >"$DATA/input_script.txt"
head -c 700000 /dev/urandom >"$WORK/twohome/Downloads/other.gbc"
(cd "$WORK" && HOME="$WORK/twohome" PINBALL_EXIT_FRAME=400 "$GAME" >/dev/null 2>"$WORK/err")
grep -q "^gameboy_asked 1" "$DATA/settings.txt" && say ok "the answer is kept in the settings" || say WRONG "the answer is not kept: $(cat "$DATA/settings.txt" | tr '\n' ' ' | head -c 300)"

# Killed at any moment: no game.pack, or a whole one.
killed=0
exec 3>&2 2>/dev/null # (the shell says that each was killed)
# (From the start, "+": from when game.pack.tmp is there. How long the import takes, and
# when it begins, depend on the machine: here, 0.4 s.)
for ms in 0.05 0.1 0.2 0.3 0.6 1.0 1.6 2.5 +0 +0.05 +0.1 +0.15 +0.2 +0.25 +0.3 +0.4; do
    new
    env -C "$WORK" "$GAME" save=0 language=0 "rom=$ROM" >/dev/null 2>&1 &
    if [ "${ms#+}" != "$ms" ]; then
        until [ -e "$DATA/game.pack.tmp" ] || [ -e "$DATA/game.pack" ] || ! kill -0 $! 2>/dev/null; do sleep 0.005; done
    fi
    sleep "${ms#+}"; kill -KILL $! 2>/dev/null; wait $!
    [ -e "$DATA/game.pack" ] && { play || say WRONG "killed at $ms s: the pack left is not good"; continue; }
    [ -e "$DATA/game.pack.tmp" ] && killed=$((killed + 1))
    # (In a subshell: what it finds wrong counts below, once that is ruled out.)
    (asks "killed at $ms s, started again without the ROM") >"$WORK/out"
    # Killed once it was whole and before it got its name, it is used (nx_rom.c's
    # LoadPack, after checking all of it): the game itself is there, with nothing asked.
    if ! grep -q '^ok' "$WORK/out" && [ -s "$DATA/frame_00029.bmp" ] && [ ! -e "$DATA/rom_00029.bmp" ]; then
        (works "killed at $ms s, whole but for its name") >"$WORK/out"
    fi
    grep -q '^ok' "$WORK/out" || { cat "$WORK/out"; FAILED=1; }
done
exec 2>&3
[ $killed -ge 3 ] && say ok "killed half way $killed times: no game.pack left" || say WRONG "only killed half way $killed times"
works "and then the good ROM" "rom=$ROM"

# One that is there but does not open is not taken for none.
chmod 000 "$DATA/game.pack"; play dump=29
[ -s "$DATA/rom_00029.bmp" ] && grep -q "game.pack could not be opened" "$WORK/err" && ! grep -q "importing" "$WORK/err" \
    && say ok "a game.pack that does not open" || say WRONG "a game.pack that does not open: $(tail -2 "$WORK/err")"
chmod 644 "$DATA/game.pack"; works "   and then it does"

# A damaged game.pack is not played from.
cp "$DATA/game.pack" "$WORK/good.pack"
size=$(stat -c %s "$WORK/good.pack")
damaged() { # NAME
    asks "$1: the ROM is asked for"
    grep -q "damaged" "$WORK/err" || say WRONG "$1: not seen"
    works "   and imported again" "rom=$ROM"
}
head -c $((size / 2)) "$WORK/good.pack" >"$DATA/game.pack"; damaged "half a game.pack"
: >"$DATA/game.pack"; damaged "an empty game.pack"
poke 40 '\377\376' "$DATA/game.pack"; damaged "its header changed"
poke 3000000 '\377\376\375' "$DATA/game.pack"; damaged "its data changed"
# What is made from the ROM can be made again from the pack's own copy of it.
at=$(middle tables "$DATA/game.pack")
[ "$at" -gt 0 ] || { say WRONG "no tables in game.pack"; at=8000000; }
poke "$at" '\377\376\375' "$DATA/game.pack"
play; [ $? = 1 ] && grep -q "fatal: .*damaged" "$WORK/err" && say ok "a table in it changed: $(grep -F fatal "$WORK/err" | sed 's/.*fatal: //')" \
    || say WRONG "a table in it changed"
works "   and mended without the ROM"
grep -q "art is made again" "$WORK/err" || say WRONG "the changed table was not seen"
# The pictures, last in the pack: the boards' and the intro's.
for picture in boards.pack intro.pack; do
    at=$(middle "$picture" "$DATA/game.pack")
    [ "$at" -gt 0 ] || { say WRONG "no $picture in game.pack"; continue; }
    poke "$at" '\377\376\375' "$DATA/game.pack"
    works "$picture in it changed: mended at once"
    grep -q "made again" "$WORK/err" || say WRONG "the changed $picture was not seen"
    cmp -s "$DATA/game.pack" "$WORK/good.pack" || [ "$(stat -c %s "$DATA/game.pack")" = "$size" ] || say WRONG "another size"
    play; grep -q "made again" "$WORK/err" && say WRONG "made again every time"
done
# Left half way through the pictures: they are made at the next start.
new
{ timeout -s KILL 1.2 env -C "$WORK" "$GAME" save=0 language=0 "rom=$ROM"; } >/dev/null 2>&1
if [ -e "$DATA/game.pack" ]; then
    works "killed in the pictures: the rest without the ROM"
    grep -qE "no pictures yet|made again" "$WORK/err" || say ok "   (it was killed later than that)"
    [ "$(stat -c %s "$DATA/game.pack")" = "$size" ] || say WRONG "another size after the pictures"
fi
[ -e "$DATA/game.pack" ] || works "and then the good ROM" "rom=$ROM"
# The name is the last thing it gets: a whole one without it is used.
mv "$DATA/game.pack" "$DATA/game.pack.tmp"
works "a whole pack that had not got its name"
cmp -s "$DATA/game.pack" "$WORK/good.pack" || [ "$(stat -c %s "$DATA/game.pack")" = "$size" ] || say WRONG "another size the second time"
[ $FAILED = 0 ] && echo "The import stands what can go wrong." || { echo "The import does NOT stand it all."; exit 1; }
