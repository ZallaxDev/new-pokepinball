#!/usr/bin/env bash
# The Windows build (windows.mk) tried under Wine: by default Proton's, from
# Steam (WINE=/path/to/wine for another). Its ZIP is built in Docker and
# unpacked, and what is tried is what the ZIP has:
#  1. With import (the default), the ROM imported as on a first run.
#  2. The recorded games of check.sh, both tables in both orientations and the
#     six bonus boards: the game's own picture (frame_*.bmp) has to be the one
#     check_frames.sha256 has, the screens not blank, the log without errors.
#  3. With import, the models' download (nx_http_win.c) from a server of our
#     own (tools/models_server.py): whole, through a redirection, lost and gone
#     on with, the wrong file refused, stopped with B while nothing comes.
#   switch_port/scripts/check_windows.sh [import|embed] [NAME...]   (NAME: ruby, download...)
# Needs the host build first (its models and boards.pack). Works in
# build/check_windows (some 1.5 GB: /tmp may be too small), and keeps there
# Wine's prefix and the last run's frames and logs. Wine has its own WinHTTP and
# OpenGL: a Windows PC is still the last word.
# MODELS_PACK: the models.pack models.lock names, downloaded (default: build/models's,
# which `make models` builds from the models' sources, not in the public repository).
set -uo pipefail
REPO="$(cd "$(dirname "$0")/../.." && pwd)"
PORT="$REPO/switch_port"
FLAVOUR=import
case "${1:-}" in import | embed) FLAVOUR=$1; shift ;; esac
ONLY=" $* "
EXPECTED="$PORT/scripts/check_frames.sha256"
ROM="$(realpath "${ROM:-$REPO/pokepinballrs.gba}")"
MODELS="${MODELS_PACK:-$PORT/build/models/models.pack}"
FRAMES=1000,1700,2400,2900,4200,5000,6000,7000
LAST=7000

if [ -z "${WINE:-}" ]; then
    for w in "$HOME"/.steam/steam/steamapps/common/Proton*/files/bin/wine \
        "$HOME"/.local/share/Steam/steamapps/common/Proton*/files/bin/wine "$(command -v wine)"; do
        [ -x "$w" ] && WINE="$w" && break
    done
fi
[ -x "${WINE:-}" ] || { echo "no Wine: install Proton from Steam, or give WINE=/path/to/wine"; exit 1; }
WORK="$PORT/build/check_windows"
mkdir -p "$WORK"
SERVER=8766
export WINEPREFIX="$WORK/prefix" WINEDEBUG=-all LANG=C
trap 'kill $(jobs -p) 2>/dev/null; "${WINE%/*}/wineserver" -k 2>/dev/null' EXIT
win() { echo "Z:$1"; } # a path of this machine, as the game under Wine sees it
FAILED=()
fail() { FAILED+=("$1"); echo "FAILED: $1"; }
wanted() { [ "$ONLY" = "  " ] || [[ "$ONLY" == *" $1 "* ]]; }

echo "== Windows build ($FLAVOUR), in Docker"
ZIP="$PORT/build/win$([ $FLAVOUR = import ] && echo -import)/new-pokepinball-windows$([ $FLAVOUR = embed ] && echo -private).zip"
"$PORT/docker/dk.sh" "make -C switch_port PLATFORM=win ROM_DATA=$FLAVOUR -j$(nproc) zip" >"$WORK/build.log" 2>&1 \
    || { grep -nE 'error|Error' "$WORK/build.log" | cut -c1-300 | tail -n 20; echo "FAILED: the Windows build"; exit 1; }
rm -rf "$WORK/zip" && python3 -I -m zipfile -e "$ZIP" "$WORK/zip"
GAME="$(echo "$WORK"/zip/*/new-pokepinball.exe)"
echo "$(basename "$ZIP"): $(du -h "$ZIP" | cut -f1), $(ls "$(dirname "$GAME")" | tr '\n' ' ')"
"$WINE" wineboot -i >/dev/null 2>&1
echo "Wine: $("$WINE" --version)"

if [ $FLAVOUR = import ]; then
    echo "== First run: the ROM"
    # (The models beside the program, for the games: the download is tried apart.)
    cp "$MODELS" "$(dirname "$GAME")/"
    PACK="$WORK/import"
    rm -rf "$PACK" && mkdir -p "$PACK"
    (cd "$PACK" && PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$(win "$PACK")" PINBALL_EXIT_FRAME=1 \
        timeout 300 "$WINE" "$GAME" save=0 language=0 gameboy_asked=1 "rom=$(win "$ROM")" >"$PACK/out" 2>"$PACK/err")
    grep -h '^\[error\]' "$PACK/log.txt"
    [ -f "$PACK/game.pack" ] && grep -q "game.pack is ready" "$PACK/log.txt" || { fail "the import"; tail -n 15 "$PACK/log.txt"; }
fi

# NAME SCRIPT SIZE [PINBALL_DEBUG], as in check.sh.
play() {
    wanted "$1" || return
    local recorded="${4:+${4#*:}}"
    recorded="${recorded:-$2}"
    local dir="$WORK/$1" status
    rm -rf "$dir" && mkdir -p "$dir"
    [ $FLAVOUR = embed ] || ln "$PACK/game.pack" "$dir/game.pack" 2>/dev/null || cp "$PACK/game.pack" "$dir/"
    (cd "$dir" && PINBALL_DEBUG="${4:-}" PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$(win "$dir")" PINBALL_SIZE="$3" \
        PINBALL_EXIT_FRAME=$((LAST + 1)) timeout 300 "$WINE" "$GAME" save=0 language=0 gameboy_asked=1 "script=@$2" "dump=$FRAMES" \
        >"$dir/out" 2>"$dir/err")
    status=$?
    if [ $status -ne 0 ]; then
        fail "$1: the game ended with status $status"
        tail -n 15 "$dir/log.txt"
        return
    fi
    if grep -h '^\[error\]' "$dir/log.txt"; then fail "$1: errors in the log"; fi
    python3 -I - "$dir" "$FRAMES" <<'PY' || fail "$1: a screen is missing or blank"
import os, sys
folder, bad = sys.argv[1], 0
for n in sys.argv[2].split(','):
    path = f'{folder}/screen_{int(n):05d}.bmp'
    if not os.path.exists(path):
        print(f'{path}: missing'); bad = 1
    elif len(set(open(path, 'rb').read()[54:])) < 16:
        print(f'{path}: blank'); bad = 1
sys.exit(bad)
PY
    if (cd "$dir" && grep " $recorded/" "$EXPECTED" | sed "s# $recorded/# #" | sha256sum --check --strict --quiet 2>&1); then
        echo "ok     $1"
    else
        fail "$1: the game's own picture is not the recorded one"
    fi
}

echo "== Recorded games"
play ruby soak_ruby 640x360
play sapphire play_sapphire 640x360
play ruby-portrait soak_ruby 360x640
play sapphire-portrait play_sapphire 360x640
for board in kecleon dusclops kyogre groudon rayquaza spheal; do
    play $board soak_ruby 640x360 1700:$board
done

if [ $FLAVOUR = import ] && wanted download; then
    echo "== The models' download (WinHTTP)"
    rm -f "$(dirname "$GAME")/models.pack"
    python3 "$PORT/tools/models_server.py" "$MODELS" $SERVER "$WORK/server" &
    for _ in $(seq 50); do (exec 3<>/dev/tcp/127.0.0.1/$SERVER) 2>/dev/null && break; sleep .1; done
    DATA="$WORK/download"
    A='30 A\n33 -'
    # HOW SECONDS KEYS: a first run with the ROM already imported, for that long.
    get() {
        local frames=$(($2 * 60))
        printf '%b\n' "$3" >"$DATA/input_script.txt"
        : >"$WORK/server"
        (cd "$DATA" && PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$(win "$DATA")" PINBALL_SIZE=640x360 PINBALL_EXIT_FRAME=$frames \
            timeout 120 "$WINE" "$GAME" save=0 language=0 gameboy_asked=1 "models_url=http://127.0.0.1:$SERVER/$1/models.pack" \
            "dump=200" >/dev/null 2>"$DATA/err")
    }
    new() { rm -rf "$DATA" && mkdir -p "$DATA" && cp "$PACK/game.pack" "$DATA/"; }
    played() { [ -f "$DATA/screen_00200.bmp" ]; }
    whole() { cmp -s "$DATA/models.pack" "$MODELS" && [ ! -e "$DATA/models.pack.part" ]; }
    part() { stat -c %s "$DATA/models.pack.part" 2>/dev/null || echo 0; }
    check() { # WHAT CONDITION...
        local what=$1
        shift
        if "$@"; then echo "ok     $what"; else fail "$what: $(grep -E 'download|models' "$DATA/log.txt" | tail -3 | tr '\n' ';') asked $(tr '\n' ',' <"$WORK/server")"; fi
    }
    new; get ok 12 "$A"; check "downloaded whole, and the game goes on" eval 'played && whole'
    new; get redirect 12 "$A"; check "through a redirection" eval 'played && whole'
    new; get cut 25 "$A"; check "lost again and again, gone on with from where it was" eval 'played && whole && grep -q "cut [1-9]" "$WORK/server"'
    new; get wrong 12 "$A"; check "a changed byte: refused" eval '! played && [ ! -e "$DATA/models.pack" ]'
    new; SECONDS=0; get stall 9 "$A\n240 B\n243 -"
    took=$SECONDS
    check "stopped with B while nothing comes: kept, at once ($took s)" eval '! played && [ "$(part)" -gt 1000000 ] && [ $took -lt 25 ]'
    get ok 12 "$A"; check "   and finished the next time, from there" eval 'played && whole && grep -q "ok [1-9]" "$WORK/server"'
fi

echo
if [ ${#FAILED[@]} -gt 0 ]; then
    printf 'Failed: %s\n' "${FAILED[@]}"
    exit 1
fi
echo "The Windows build passes under $(basename "$(dirname "$(dirname "$(dirname "$WINE")")")")."
