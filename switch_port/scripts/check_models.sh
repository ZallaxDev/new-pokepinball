#!/usr/bin/env bash
# What the models' download (src/nx_models_get.c, a ROM_DATA=import build)
# does when things go well and when they do not, with a server of our own
# (tools/models_server.py): the connection lost, a server without ranges, the
# wrong file, no room, the game left half way, a file copied by hand.
#   switch_port/scripts/check_models.sh
# ROM: the ROM to import (default: the one the repository builds).
# KEEP: a folder to leave the screens in (models_*.bmp), instead of removing them.
# MODELS_PACK: the models.pack models.lock names, downloaded (default: build/models's,
# which `make models` builds from the models' sources, not in the public repository).
set -uo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
ROM="$(realpath "${ROM:-$PORT/../pokepinballrs.gba}")"
MODELS="${MODELS_PACK:-$PORT/build/models/models.pack}"
make -s -C "$PORT" PLATFORM=host ROM_DATA=import -j"$(nproc)" all $([ -n "${MODELS_PACK:-}" ] || echo models) >/dev/null || { echo "the build fails"; exit 1; }
WORK="$(mktemp -d)"
SERVER=8765
trap 'kill $(jobs -p) 2>/dev/null; rm -rf "$WORK"' EXIT
# The game has the size and the sum of models.lock: for the test, of this pack.
SIZE=$(stat -c %s "$MODELS")
grep -qx "size $SIZE" "$PORT/models.lock" && grep -qx "sha256 $(sha256sum "$MODELS" | cut -d' ' -f1)" "$PORT/models.lock" \
    || { echo "models.lock is not of build/models/models.pack (scripts/models_release.py)"; exit 1; }
python3 "$PORT/tools/models_server.py" "$MODELS" $SERVER "$WORK/server" &
for _ in $(seq 50); do (exec 3<>/dev/tcp/127.0.0.1/$SERVER) 2>/dev/null && break; sleep .1; done
FAILED=0
GAME="$PORT/build/host-import"
DATA="$WORK/data"
mkdir "$DATA"
export PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$DATA" LANG=C PINBALL_SIZE=640x360
say() { printf '%-6s %s\n' "$1" "$2"; [ "$1" = ok ] || FAILED=1; }

# HOW SECONDS KEYS [ARGUMENT...]: the first run, for that long at most; KEYS is
# an input script in one line. Once the models are there the game goes on to
# the same frame. The screen at the end of it is kept.
run() {
    local how=$1 frames=$(($2 * 60))
    printf '%b\n' "$3" >"$DATA/input_script.txt"
    shift 3
    : >"$WORK/server"
    (cd "$WORK" && PINBALL_EXIT_FRAME=$frames timeout 120 "$GAME/pinballnx" save=0 language=0 \
        "models_url=http://127.0.0.1:$SERVER/$how/models.pack" "dump=20,60,200,$frames" "$@" >/dev/null 2>"$WORK/err")
}
A='30 A\n33 -'
played() { [ -f "$DATA/screen_00200.bmp" ]; }     # the game was reached
whole() { cmp -s "$DATA/models.pack" "$MODELS" && [ ! -e "$DATA/models.pack.part" ] && [ -f "$DATA/models.ok" ]; }
part() { stat -c %s "$DATA/models.pack.part" 2>/dev/null || echo 0; }
asked() { grep -v left "$WORK/server" | tr '\n' ',' | sed 's/,$//'; }
new() {
    [ -z "${KEEP:-}" ] || [ -z "${NAME:-}" ] || { mkdir -p "$KEEP/$NAME"; cp "$DATA"/models_*.bmp "$KEEP/$NAME/" 2>/dev/null; }
    NAME=$1
    rm -f "$DATA"/models* "$DATA"/screen_*
}
check() { # WHAT CONDITION...
    local what=$1
    shift
    if "$@"; then say ok "$what"; else say WRONG "$what: $(grep -E 'download|models.pack|fatal|error' "$WORK/err" | tail -4 | tr '\n' ';') asked $(asked); $(ls "$DATA" | tr '\n' ' ')"; fi
}
good() { played && whole; }
stays() { ! played && [ ! -e "$DATA/models.pack" ] && [ "$(part)" "$@" ]; }

new waits
run ok 4 '' "rom=$ROM"
check "it waits for the button, without asking for anything" eval '! played && [ -z "$(asked)" ] && [ ! -e "$DATA/models.pack.part" ]'
check "   and the ROM is kept meanwhile" test -f "$DATA/game.pack"
run ok 12 "$A"
check "downloaded, and the game goes on (the ROM not asked for again)" good
run drop 4 ''
check "   the next start neither asks nor waits" eval 'played && [ -z "$(asked)" ]'

new redirect; run redirect 12 "$A"; check "through a redirection" good
new cut; run cut 25 "$A"
check "the connection lost again and again: gone on with by itself ($(asked))" eval 'good && [ $(grep -c cut "$WORK/server") = 6 ]'
new forever; run cutforever 15 "$A"
check "lost and not back: it stops and keeps what has come" stays -ge 8000000
kept=$(part)
run ok 12 "$A"
check "   and goes on from there the next time" eval 'good && [ "$(asked)" = "ok $kept" ]'
new norange; run cutforever 12 "$A"; run norange 12 "$A"
check "a server that cannot go on from a place: from the start" good
new stop; run slow 9 "$A\n120 B\n123 -"
check "stopped with B: kept, and still on the screen" eval 'stays -gt 1000000 && grep -q left "$WORK/server"'
run slow 3 "$A"
check "left half way: kept" stays -gt 1000000
run ok 12 "$A"; check "   and finished later" good
new stall; run stall 9 "$A\n240 B\n243 -"
check "stopped with B while nothing comes: at once" eval 'stays -gt 1000000 && ! grep -q "ended by error" "$WORK/err"'
new again; run norangecut 25 "$A"
check "lost every time and always from the start: it gives up" eval '! played && grep -q "ended by error 1" "$WORK/err"'
new quit; run ok 4 '30 B\n33 -'
check "B at the start leaves the game" eval '! played && [ ! -e "$DATA/models_00060.bmp" ]'

new missing; run missing 5 "$A"; check "404" stays -eq 0
new broken; run broken 5 "$A"; check "503" stays -eq 0
new drop; run drop 15 "$A"; check "no answer" stays -eq 0
new size; run size 5 "$A"; check "a file of another size" stays -eq 0
new wrong; run wrong 12 "$A"; check "the right size but a changed byte: refused and thrown away" stays -eq 0
new garbage; head -c 20000000 /dev/urandom >"$DATA/models.pack.part"
run ok 12 "$A"; check "what was kept was not its beginning: refused" stays -eq 0
run ok 12 "$A"; check "   and then downloaded whole" good
new longer; (cat "$MODELS"; echo) >"$DATA/models.pack.part"
run ok 12 "$A"; check "what was kept is longer than it: from the start" good
new room
(ulimit -f 20000; trap '' XFSZ; run ok 8 "$A"; stays -gt 1000000) && say ok "no room: it stops" || say WRONG "no room: $(ls -l "$DATA")"
grep -q "error 3" "$WORK/err" || say WRONG "no room was not what it said"
run ok 12 "$A"; check "   and goes on once there is" good

new copy; cp "$MODELS" "$DATA/"
run drop 5 ''
check "copied by hand: taken without asking for anything" eval 'good && [ -z "$(asked)" ]'
new badcopy; (head -c 30000000 "$MODELS"; printf x; tail -c +30000002 "$MODELS") >"$DATA/models.pack"
run ok 4 ''
check "copied by hand, damaged: refused" eval '! played && [ ! -e "$DATA/models.ok" ]'
run ok 12 "$A"; check "   and downloaded over it" good
new old; echo "of another version" >"$DATA/models.pack"
run ok 4 ''; check "copied by hand, of another version: refused" eval '! played'

# Good once, damaged later: the sum is not taken at every start, each model's is.
new later; cp "$MODELS" "$DATA/"; run drop 4 ''
printf 'XXXX' | dd of="$DATA/models.pack" bs=1 seek=60000 conv=notrunc status=none
rm -f "$DATA"/screen_*; run drop 4 ''
check "damaged after having been good: said" eval '! played && grep -q "fatal.*models.pack.*damaged" "$WORK/err"'
run ok 14 "$A"; check "   and downloaded again at the next start" good

# One beside the program is as good as one of the data folder, if it is this version's.
mkdir "$WORK/game"
cp "$PORT/build/host-import/pinballnx" "$PORT"/build/host-import/*.pack "$WORK/game/"
GAME="$WORK/game"
new beside; cp "$MODELS" "$GAME/"; run drop 4 ''
check "beside the program: nothing to download" eval 'played && [ ! -e "$DATA/models.pack" ]'
new oldbeside; (cat "$MODELS"; echo) >"$GAME/models.pack"; run drop 4 ''
check "beside the program, of another version: asked for" eval '! played'
run ok 12 "$A"; check "   and the one downloaded is used" good
new badbeside; (head -c 16 "$MODELS"; printf XXXX; tail -c +21 "$MODELS") >"$GAME/models.pack"; run drop 4 ''
check "beside the program, damaged: asked for" eval '! played'
run ok 12 "$A"; check "   and the one downloaded is used" good
new later2; (head -c 60000 "$MODELS"; printf XXXX; tail -c +60005 "$MODELS") >"$GAME/models.pack"; run drop 4 ''
check "beside the program, a model damaged: said" eval '! played && grep -q "fatal.*models.pack.*damaged" "$WORK/err"'
run ok 12 "$A"; check "   and the next start downloads it" good
new end
[ $FAILED = 0 ] && echo "The models' download stands what can go wrong." || { echo "The models' download does NOT stand it all."; exit 1; }
