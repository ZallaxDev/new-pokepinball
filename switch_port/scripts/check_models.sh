#!/usr/bin/env bash
# What the models' download (src/nx_models_get.c, a ROM_DATA=import build)
# does when things go well and when they do not, with a server of our own
# (tools/models_server.py): the connection lost, a server without ranges, the
# wrong file, no room, the game left half way, a file copied by hand. Then the
# Game Boy tables' own pack: its offer in the first run, the options' screen,
# and that who does not have their ROM is told of nothing.
#   switch_port/scripts/check_models.sh
# GB_ROM: Pokémon Pinball for Game Boy Color, which is not in git; without it
# what needs it is not tried, and said so.
# ONLY=gameboy: that part alone.
# ROM: the ROM to import (default: the one the repository builds).
# KEEP: a folder to leave the screens in (models_*.bmp), instead of removing them.
# MODELS_PACK: the models.pack models.lock names, downloaded (default: build/models's,
# which `make models` builds from the models' sources, not in the public repository).
# MODELS_GB_PACK: a models-gb.pack (any: the game tried is built for it).
# SERVER, GB_SERVER: the ports of the two servers, for when another run of this has them.
set -uo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
ROM="$(realpath "${ROM:-$PORT/../pokepinballrs.gba}")"
MODELS="${MODELS_PACK:-$PORT/build/models/models.pack}"
MODELS_GB="$(realpath "${MODELS_GB_PACK:-$PORT/build/models/models-gb.pack}")"
make -s -C "$PORT" PLATFORM=host ROM_DATA=import -j"$(nproc)" all $([ -n "${MODELS_PACK:-}" ] || echo models) >/dev/null || { echo "the build fails"; exit 1; }
WORK="$(mktemp -d)"
SERVER="${SERVER:-8765}" GB_SERVER="${GB_SERVER:-8769}" # (their ports: others, for two of these at once)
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
    (cd "$WORK" && PINBALL_EXIT_FRAME=$frames timeout 120 "$GAME/pinballnx" save=0 language=0 gameboy_asked=1 \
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
main_pack() {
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
rm -f "$WORK/game/models.pack" # (left there by check.sh with CHECK_ROM_DATA=import)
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
}

# ---- the Game Boy tables' pack ----

# A game whose lock names build/models's (models.lock may name none yet, or another).
gameboy_build() {
    ln -s "$MODELS_GB" "$WORK/models-gb.pack"
    { grep -v '^gameboy_' "$PORT/models.lock"; echo "gameboy_url https://example.invalid/models-gb.pack"
      echo "gameboy_size $(stat -c %s "$MODELS_GB")"
      echo "gameboy_sha256 $(sha256sum <"$WORK/models-gb.pack" | cut -d' ' -f1)"; } >"$WORK/models.lock"
    make -s -C "$PORT" PLATFORM=host ROM_DATA=import -j"$(nproc)" MODELS_LOCK="$WORK/models.lock" all >/dev/null || { echo "the build with the other lock fails"; exit 1; }
    mkdir "$WORK/game-gb"
    cp "$PORT/build/host-import/pinballnx" "$PORT"/build/host-import/*.pack "$WORK/game-gb/"
    # And one whose lock names none.
    grep -v '^gameboy_' "$PORT/models.lock" >"$WORK/none.lock"
    make -s -C "$PORT" PLATFORM=host ROM_DATA=import -j"$(nproc)" MODELS_LOCK="$WORK/none.lock" all >/dev/null || { echo "the build without that pack fails"; exit 1; }
    mkdir "$WORK/game-none"
    cp "$PORT/build/host-import/pinballnx" "$PORT"/build/host-import/*.pack "$WORK/game-none/"
    rm -f "$WORK/game-gb/models.pack" "$WORK/game-none/models.pack" # (left there by check.sh with CHECK_ROM_DATA=import)
    make -s -C "$PORT" PLATFORM=host ROM_DATA=import -j"$(nproc)" all >/dev/null || exit 1 # (as it was)
    GAME="$WORK/game-gb"
    python3 "$PORT/tools/models_server.py" "$WORK/models-gb.pack" $GB_SERVER "$WORK/server-gb" &
    for _ in $(seq 50); do (exec 3<>/dev/tcp/127.0.0.1/$GB_SERVER) 2>/dev/null && break; sleep .1; done
}
keys() { while [ $# -gt 0 ]; do printf '%s %s\\n%s -\\n' "$1" "$2" $(($1 + 4)); shift 2; done; }
# HOW, of the game's and of theirs, FRAMES KEYS [ARGUMENT...]
run_gb() {
    local how=$1 theirs=$2 frames=$3
    printf '%b\n' "$4" >"$DATA/input_script.txt"
    shift 4
    : >"$WORK/server"; : >"$WORK/server-gb"
    (cd "$WORK" && env -u XDG_CONFIG_HOME HOME="$WORK/home" PINBALL_EXIT_FRAME=$frames timeout 120 "$GAME/pinballnx" save=0 language=0 \
        "models_url=http://127.0.0.1:$SERVER/$how/models.pack" "models_gb_url=http://127.0.0.1:$GB_SERVER/$theirs/models-gb.pack" \
        "dump=20,60,200,$frames" "$@" >/dev/null 2>"$WORK/err")
}
theirs() { cmp -s "$DATA/models-gb.pack" "$WORK/models-gb.pack" && [ ! -e "$DATA/models-gb.pack.part" ] && [ -f "$DATA/models-gb.ok" ]; }
nothing() { [ -z "$(cat "$WORK/server" "$WORK/server-gb")" ] && ! ls "$DATA"/models-gb* >/dev/null 2>&1; }
shown() { [ -f "$DATA/$1" ]; }
left() { stat -c %s "$DATA/models-gb.pack.part" 2>/dev/null || echo 0; }
newgb() { # NAME [rom] [pack]: a folder of 1.0.0's (its game.pack and models), and what else there is
    local name=$1
    shift
    new "$name"
    rm -f "$DATA"/*.bmp "$DATA"/gameboy*
    cp "$MODELS" "$DATA/"
    echo "$(sha256sum <"$MODELS" | cut -d' ' -f1) $SIZE" >"$DATA/models.ok"
    for what in "$@"; do
        case $what in
        rom) cp "$WORK"/theirs/* "$DATA/" ;;
        nomodels) rm -f "$DATA"/models* ;;
        unseen) rm -f "$DATA/models.ok" ;; # (copied by hand: not looked at yet)
        esac
    done
}
# To the options' Game Boy row, and what follows from 1360 on.
OPTIONS="$(keys 720 START 900 START 1000 DOWN 1020 DOWN 1040 DOWN 1060 A 1200 UP 1220 UP 1240 UP 1280 A)"

game_boy() {
    mkdir -p "$WORK/home/Downloads" "$WORK/theirs"
    gameboy_build
    [ -f "$DATA/game.pack" ] || { cp "$MODELS" "$DATA/"; run ok 4 '' "rom=$ROM"; }

    newgb old
    run_gb drop drop 260 ''
    check "a folder of 1.0.0's, updated: straight to the game, with nothing asked nor downloaded" eval 'played && nothing && whole'
    cp "$DATA/game.pack" "$WORK/theirs.pack" # (its pictures made without theirs)
    run_gb drop drop 1400 "$OPTIONS" dump=1340
    check "   and the options say that the ROM is missing" eval 'shown gameboy_01340.bmp && nothing'

    # (models.pack copied by hand: its screen looks at it and goes on by itself.)
    newgb passed unseen
    run_gb drop ok 400 "$(keys 30 B)" gameboy_asked=0
    check "the first run offers it; passed over: no models of theirs" eval 'shown gbrom_00020.bmp && played && nothing && whole'
    newgb asked unseen
    run_gb drop ok 200 '' gameboy_asked=0
    check "   and waits for an answer" eval 'shown gbrom_00200.bmp && ! played && nothing'
    newgb once unseen
    run_gb drop ok 400 '' gameboy_asked=1
    check "   once: it is not offered again" eval '! shown gbrom_00020.bmp && played && nothing'
    if [ -z "${GB_ROM:-}" ]; then
        echo "NOT TRIED: what needs the Game Boy ROM (GB_ROM=FILE)"
        return
    fi

    newgb theirs
    run_gb drop drop 30 '' "gbrom=$(realpath "$GB_ROM")"
    mv "$DATA"/gameboy* "$WORK/theirs/" || say WRONG "the Game Boy ROM is not taken"

    newgb both rom nomodels
    run_gb ok ok 700 "$(keys 30 A)"
    check "with their ROM: both packs, one after the other, with one button" eval 'good && theirs && [ "$(cat "$WORK/server" "$WORK/server-gb" | tr "\n" ,)" = "ok 0,ok 0," ]'
    newgb hands rom nomodels; cp "$MODELS" "$WORK/models-gb.pack" "$DATA/"
    run_gb drop drop 300 ''
    check "both copied by hand: both taken, with nothing pressed nor asked for" eval 'good && theirs && [ -z "$(cat "$WORK/server" "$WORK/server-gb")" ]'
    newgb olds rom nomodels; echo "of before" >"$DATA/models.pack"; echo "of before" >"$DATA/models-gb.pack"
    run_gb ok ok 700 "$(keys 30 A)"
    check "both of another version: downloaded over them, with one button" eval 'good && theirs'
    newgb again rom nomodels
    run_gb slow ok 900 "$(keys 30 A 150 B)"
    kept="$(stat -c %s "$DATA/models.pack.part" 2>/dev/null || echo 0)"
    run_gb slow ok 900 "$(keys 30 A 90 B 200 A)" models_url=http://127.0.0.1:$SERVER/ok/models.pack
    check "stopped, and gone on with: both, with one button more" eval '[ "$kept" -gt 0 ] && good && theirs'
    newgb second rom nomodels
    run_gb ok missing 300 "$(keys 30 A)"
    check "theirs fails: it waits, with the game's kept" eval '! played && whole && ! theirs'
    rm -f "$DATA"/*.bmp; run_gb drop missing 300 ''
    check "   and does not stop the next start" eval 'played && ! shown models_00060.bmp'
    newgb without rom nomodels
    run_gb ok missing 700 "$(keys 30 A 250 B)"
    check "   nor this one: B goes on without them" eval 'good && ! theirs'
    newgb first rom nomodels
    run_gb missing ok 260 "$(keys 30 A 200 B)"
    check "the game's fails: B leaves the game" eval '! played && [ ! -s "$WORK/server-gb" ] && ! shown models_00260.bmp'

    newgb had rom
    run_gb drop drop 260 ''
    check "who has the ROM and not the models: nothing is asked at the start" eval 'played && [ -z "$(cat "$WORK/server-gb")" ]'
    run_gb drop ok 2000 "$OPTIONS$(keys 1360 A)" dump=1340,1980
    check "   the options download them" eval 'theirs && shown gameboy_01340.bmp && shown gameboy_01980.bmp && whole'
    run_gb drop drop 1400 "$OPTIONS" dump=1340
    check "   and then there is nothing left to get" eval 'theirs && [ -z "$(cat "$WORK/server-gb")" ]'
    newgb cut rom
    run_gb drop cutforever 2400 "$OPTIONS$(keys 1360 A)" dump=2390
    check "cut half way: it says so and keeps what has come" eval '[ "$(left)" -ge 8000000 ] && shown models_02390.bmp'
    kept=$(left)
    run_gb drop ok 2000 "$OPTIONS$(keys 1360 A)" dump=1340,1980
    check "   and goes on from there another day" eval 'theirs && [ "$(cat "$WORK/server-gb")" = "ok $kept" ] && shown gameboy_01980.bmp'
    newgb stopped rom
    run_gb drop slow 1700 "$OPTIONS$(keys 1360 A 1400 B 1500 B)" dump=1480,1600
    check "stopped with B: kept, and B again is back in the options' screen" eval '[ "$(left)" -gt 1000000 ] && shown models_01480.bmp && shown gameboy_01600.bmp'
    newgb changed rom
    run_gb drop size 1800 "$OPTIONS$(keys 1360 A)" dump=1790
    check "a file of another size: refused" eval '! theirs && [ "$(left)" = 0 ] && shown models_01790.bmp'
    newgb handgood rom; cp "$WORK/models-gb.pack" "$DATA/"
    run_gb drop drop 1500 "$OPTIONS" dump=1490
    check "copied by hand: the options' screen takes it, without asking for anything" eval 'theirs && [ -z "$(cat "$WORK/server-gb")" ]'
    newgb handbad rom; echo "of another version" >"$DATA/models-gb.pack"
    run_gb drop drop 1500 "$OPTIONS" dump=1490
    check "copied by hand, not the right one: not taken" eval '[ ! -e "$DATA/models-gb.ok" ] && shown gameboy_01490.bmp'
    run_gb drop ok 2000 "$OPTIONS$(keys 1360 A)" dump=1980
    check "   and downloaded over it" theirs

    # The page of Red and Blue, without the ROM: it, and then the models.
    newgb page; cp "$GB_ROM" "$WORK/home/Downloads/red.gbc"
    PAGE="$(keys 720 START 900 START 1000 A 1200 RIGHT 1230 RIGHT 1300 A 1360 A 1400 A 1440 A)"
    run_gb drop ok 2300 "$PAGE$(keys 1900 A)" dump=1340,1890,2290
    check "added from their page, and the models offered there" eval 'theirs && shown gbrom_01340.bmp && shown models_01890.bmp && shown screen_02290.bmp'
    newgb pageno
    run_gb drop ok 2100 "$PAGE$(keys 1900 B)" dump=2090
    check "   where they can be left for another day" eval '[ -f "$DATA/gameboy.gbc" ] && ! theirs && shown screen_02090.bmp && [ -z "$(cat "$WORK/server-gb")" ]'

    # The remastered Red, which stands on them.
    RED="$(keys 720 START 900 START 1000 A 1200 RIGHT 1230 RIGHT 1300 A)"
    ours() { grep -q 'boss model .*vertices' "$WORK/err"; } # (a Pokémon of the table was read)
    newgb red rom; cp "$WORK/theirs.pack" "$DATA/game.pack"
    run_gb drop ok 2100 "$RED$(keys 1400 B 1500 A 1700 B)" classic=0 dump=1340,1450,1640
    check "the remastered Red without them: they are offered, and B is back in the page" eval \
        'shown models_01340.bmp && shown screen_01450.bmp && shown models_01640.bmp && ! theirs && ! ours && [ -z "$(cat "$WORK/server-gb")" ]'
    run_gb drop ok 3200 "$RED$(keys 1340 A 2300 A 2350 A 2400 A 2450 A)" classic=0 dump=1330,3190
    check "   downloaded there, and played without starting again" eval 'theirs && ours && shown screen_03190.bmp'
    run_gb drop drop 2300 "$RED$(keys 1400 A)" classic=0 dump=1340,2290
    check "   and the next time nothing is asked" eval 'ours && shown screen_01340.bmp && [ -z "$(cat "$WORK/server-gb")" ]'
    check "   the picture of its card made then" eval 'grep -q "table.s picture can be made now" "$WORK/err" && grep -q "pictures recorded" "$WORK/err"'
    run_gb drop drop 2300 "$RED$(keys 1400 A)" classic=0 dump=1340,2290
    check "   and only once" eval 'ours && ! grep -q "pictures recorded" "$WORK/err"'
    newgb redclassic rom
    run_gb drop drop 2000 "$RED" classic=1 dump=1340,1990
    check "the classic one, without them: straight to it" eval '! shown models_01340.bmp && grep -q "gameboy: phase" "$WORK/err"'
    printf 'XXXX' >"$WORK/four"
    newgb reddamaged rom; cp "$WORK/models-gb.pack" "$DATA/"
    dd if="$WORK/four" of="$DATA/models-gb.pack" bs=1 seek=40 conv=notrunc status=none
    echo "$(sha256sum <"$WORK/models-gb.pack" | cut -d' ' -f1) $(stat -Lc %s "$WORK/models-gb.pack")" >"$DATA/models-gb.ok"
    run_gb drop ok 2300 "$RED$(keys 1340 A)" classic=0 dump=1330,2290
    check "damaged after having been good: offered again, and downloaded" eval 'shown models_01330.bmp && theirs && [ ! -e "$DATA/models-gb.pack.part" ]'
    # The version whose lock names none: only the classic one, and no word of them.
    newgb unnamed rom
    GAME="$WORK/game-none" run_gb drop drop 2000 "$RED" classic=0 dump=1340,1990
    check "a version without that pack: the classic one, and nothing offered" eval \
        '! shown models_01340.bmp && grep -q "gameboy: phase" "$WORK/err" && [ -z "$(cat "$WORK/server-gb")" ]'
    new end
}

[ "${ONLY:-}" = gameboy ] || main_pack
game_boy
[ $FAILED = 0 ] && echo "The models' download stands what can go wrong." || { echo "The models' download does NOT stand it all."; exit 1; }
