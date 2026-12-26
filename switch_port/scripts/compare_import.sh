#!/usr/bin/env bash
# The build that reads the player's ROM (ROM_DATA=import) against the one that
# carries the game's data: both play the same scripts and every frame kept
# (the GBA's picture and the screen) and all the sound have to be the same,
# bit for bit. Mesa draws them in software (llvmpipe): a GPU gives a few pixels
# one to three levels away even between two runs of the same build.
#   make -C switch_port PLATFORM=host -j16
#   make -C switch_port PLATFORM=host ROM_DATA=import -j16
#   switch_port/scripts/compare_import.sh [NAME...]     (all of them without names)
# ROM: the ROM to import (default: the one the repository builds).
# KEEP: a folder to leave the frames in, instead of removing them.
# MODELS_PACK: the models.pack models.lock names, downloaded (default: build/models's,
# which `make models` builds from the models' sources, not in the public repository).
set -uo pipefail
export LIBGL_ALWAYS_SOFTWARE=1 __GLX_VENDOR_LIBRARY_NAME=mesa
[ ! -f /usr/share/glvnd/egl_vendor.d/50_mesa.json ] || export __EGL_VENDOR_LIBRARY_FILENAMES=/usr/share/glvnd/egl_vendor.d/50_mesa.json
PORT="$(cd "$(dirname "$0")/.." && pwd)"
ROM="$(realpath "${ROM:-$PORT/../pokepinballrs.gba}")"
WORK="${KEEP:-$(mktemp -d)}"
[ -n "${KEEP:-}" ] || trap 'rm -rf "$WORK"' EXIT
mkdir -p "$WORK"
ONLY=" $* "
MODELS="${MODELS_PACK:-$PORT/build/models/models.pack}"
make -s -C "$PORT" PLATFORM=host -j"$(nproc)" >/dev/null || { echo "the embed build fails"; exit 1; }
# The game takes only the models.pack models.lock names. When the models have
# changed since they were published, the import build is made for this one
# (MODELS_LOCK), and says so: that build is not one to give.
LOCK=
if ! { grep -qx "size $(stat -c %s "$MODELS")" "$PORT/models.lock" &&
    grep -qx "sha256 $(sha256sum "$MODELS" | cut -d' ' -f1)" "$PORT/models.lock"; }; then
    mkdir -p "$PORT/build/compare_import"
    { grep '^url ' "$PORT/models.lock"; echo "size $(stat -c %s "$MODELS")"; echo "sha256 $(sha256sum "$MODELS" | cut -d' ' -f1)"; } \
        >"$PORT/build/compare_import/models.lock.new"
    cmp -s "$PORT/build/compare_import/models.lock.new" "$PORT/build/compare_import/models.lock" &&
        rm "$PORT/build/compare_import/models.lock.new" ||
        mv "$PORT/build/compare_import/models.lock.new" "$PORT/build/compare_import/models.lock"
    LOCK="MODELS_LOCK=build/compare_import/models.lock"
    echo "models.lock is not of $MODELS: the import build made for this one (make it again without $LOCK)"
fi
make -s -C "$PORT" PLATFORM=host ROM_DATA=import $LOCK -j"$(nproc)" >/dev/null || { echo "the import build fails"; exit 1; }

# The build with the data, its pictures of the boards drawn by llvmpipe too.
mkdir -p "$WORK/embed"
cp "$PORT/build/host/pinballnx" "$PORT"/build/host/*.pack "$WORK/embed/"
mkdir -p "$WORK/build"
cp "$PORT/build/host-import/pinballnx" "$PORT"/build/host-import/*.pack "$WORK/build/"
(sh "$PORT/scripts/menu_boards.sh" "$PORT/build/host/pinballnx" "$WORK/boards.pack" && mv "$WORK/boards.pack" "$WORK/embed/") &
# The ROM once; every run then reads the same game.pack.
PACK="$WORK/import"
rm -rf "$PACK" && mkdir -p "$PACK"
cp "$MODELS" "$WORK/build/" # (as if downloaded)
PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$PACK" PINBALL_EXIT_FRAME=1 "$WORK/build/pinballnx" save=0 language=0 "rom=$ROM" \
    >/dev/null 2>"$PACK/err"
wait
[ -f "$PACK/game.pack" ] || { echo "the import failed:"; grep -F '[error]' "$PACK/err"; exit 1; }
[ -z "$(find "$WORK/embed/boards.pack" -not -newer "$PORT/build/host/boards.pack")" ] || { echo "no pictures of the boards"; exit 1; }

# A save with every Pokémon caught, for the Pokédex (src/save.c).
python3 -I - "$WORK/dex.sav" <<'PY'
import struct, sys
data = bytearray(628)
data[0:205] = bytes([4]) * 205                      # SPECIES_DEX_CAUGHT
data[612:622] = b'POKEPINAGB'
total = sum(struct.unpack('<314H', data))
total = (total & 0xFFFF) + (total >> 16)
struct.pack_into('<H', data, 622, ~((total >> 16) + total) & 0xFFFF)
save = bytearray(b'\xFF' * 0x8000)
save[4:632] = save[0x2A4:0x2A4 + 628] = data
open(sys.argv[1], 'wb').write(save)
PY

every() { seq -s, "$1" "$3" "$2"; }   # FIRST LAST STEP
FAILED=0
COMPARED=0

# NAME LAST FRAMES SIZE [ARGUMENT or VARIABLE=VALUE in capitals...]; its input
# script on stdin, if it has no script= of its own.
compare() {
    local name=$1 last=$2 frames=$3 size=$4 build dir program own
    shift 4
    local vars=() args=()
    for a in "$@"; do case $a in [A-Z]*) vars+=("$a") ;; *) args+=("$a") ;; esac; done
    [ "$ONLY" = "  " ] || [[ "$ONLY" == *" $name "* ]] || { cat >/dev/null; return; }
    COMPARED=$((COMPARED + 1))
    cat >"$WORK/$name.txt"
    for build in host host-import; do
        dir="$WORK/$name/$build"
        rm -rf "$dir" && mkdir -p "$dir"
        cp "$WORK/$name.txt" "$dir/input_script.txt"
        cp "$WORK/dex.sav" "$dir/pokepinball.sav"
        program="$WORK/embed/pinballnx" own=()
        if [ $build = host-import ]; then
            program="$WORK/build/pinballnx"
            # (first: the game that follows the import in the same run.)
            if [ $name = first ]; then own=("rom=$ROM"); else ln "$PACK/game.pack" "$dir/game.pack"; fi
        fi
        (cd "$dir" && env "${vars[@]}" LANG=C PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$dir" PINBALL_SIZE="$size" \
            PINBALL_EXIT_FRAME=$((last + 1)) timeout 1500 "$program" gameboy_asked=1 wav=1 "dump=$frames" "${args[@]}" "${own[@]}" \
            >/dev/null 2>"$dir/err"; echo $? >"$dir/status") &
    done
    wait
    if python3 -I - "$WORK/$name" "$frames" "$name" <<'PY'; then :; else FAILED=1; fi
import os, sys
folder, frames, name = sys.argv[1:]
def read(build, file):
    path = f'{folder}/{build}/{file}'
    return open(path, 'rb').read() if os.path.exists(path) else None
bad, screens = [], 0
for build in 'host', 'host-import':
    if read(build, 'status').strip() != b'0':
        bad.append(f'{build} ended with status {read(build, "status").decode().strip()}')
    if b'llvmpipe' not in read(build, 'err'):
        bad.append(f'{build} was not drawn by llvmpipe')
    bad += [f'{build}: {line}' for line in read(build, 'err').decode().splitlines() if line.startswith('[error]')]
files = {f for b in ('host', 'host-import') for f in os.listdir(f'{folder}/{b}') if f.endswith('.bmp')}
# (The first run's own screens are only in the one that has a first run.)
files = {f for f in files if not f.startswith(('rom_', 'pictures_'))}
for file in sorted(files) + ['audio.wav', 'pokepinball.sav']:
    a, b = read('host', file), read('host-import', file)
    if a is None or a != b:
        bad.append(f'{file} differs')
    screens += file.startswith('screen') and a is not None and len(set(a[54:])) >= 16
wanted = len(frames.split(','))
if sum(f.startswith('screen') for f in files) != wanted:
    bad.append(f'{wanted} screens wanted')
wav = read('host', 'audio.wav') or b''
silent = not any(wav[44:])
if silent:
    bad.append('no sound')
if screens < wanted / 2:
    bad.append(f'only {screens} screens have something in them')
print(f'{"DIFFERENT" if bad else "same":9} {name}: {wanted} screens ({screens} not plain), '
      f'{(len(wav) - 44) / 4 / 42060:.0f} s of sound{" (SILENT)" if silent else ""}')
for line in bad[:8]:
    print('    ' + line)
sys.exit(bool(bad))
PY
    [ -n "${KEEP:-}" ] || rm -rf "${WORK:?}/$name"
}

TABLE=$(every 600 3600 100)
compare ruby 3600 "$TABLE" 640x360 script=@soak_ruby antialias=0 </dev/null
compare sapphire 3600 "$TABLE" 640x360 script=@play_sapphire antialias=0 </dev/null
compare ruby-portrait 3600 "$TABLE" 360x640 script=@soak_ruby antialias=0 </dev/null
compare sapphire-portrait 3600 "$TABLE" 360x640 script=@play_sapphire antialias=0 </dev/null
# (Another camera than the one the import takes its pictures with.)
compare first 2800 "$(every 0 2800 50)" 640x360 script=@play_sapphire antialias=0 pitch=30 zoom=130 </dev/null
# The original sprites in place of the 3D models; the GBA's own view of it all.
compare ruby-sprites 2800 "$(every 1800 2800 100)" 640x360 script=@soak_ruby antialias=0 pokemon_3d=0 </dev/null
compare sapphire-sprites 2800 "$(every 1800 2800 100)" 640x360 script=@play_sapphire antialias=0 pokemon_3d=0 </dev/null
# Littleroot, packed from the repository's own data: its opening flight and play.
compare littleroot 3100 "$(every 1500 3100 50)" 640x360 script=@soak_ruby antialias=0 background=13 </dev/null
compare littleroot-portrait 3100 "$(every 1500 3100 50)" 360x640 script=@play_sapphire antialias=0 background=13 </dev/null
for board in kecleon dusclops kyogre groudon rayquaza spheal; do
    compare $board 2800 "$(every 1700 2800 50)" 640x360 script=@soak_ruby antialias=0 PINBALL_DEBUG=1700:$board </dev/null
done
# The intro left alone to the title and round again: ours and the original.
compare intro 3600 "$(every 0 3600 20)" 640x360 script=none </dev/null
compare intro-portrait 2400 "$(every 0 2400 40)" 360x640 script=none </dev/null
compare intro-original 3600 "$(every 0 3600 20)" 640x360 script=none PINBALL_INTRO=original PINBALL_MENU=original </dev/null

# The title, options, high scores and the field select with its boards' cards,
# new and then classic.
MENUS='1420 START
1426 -
1600 START
1606 -
1700 DOWN
1706 -
1730 DOWN
1736 -
1780 A
1786 -
1900 DOWN
1906 -
1960 RIGHT
1966 -
2100 B
2106 -
2250 DOWN
2256 -
2270 DOWN
2276 -
2290 DOWN
2296 -
2340 A
2346 -
2460 RIGHT
2466 -
2600 B
2606 -
2800 A
2806 -
2900 DOWN
2906 -
2950 RIGHT
2956 -
3100 LEFT
3106 -
3250 A
3256 -'
compare menus 3500 "$(every 1400 3500 25)" 640x360 script=input_script.txt <<<"$MENUS"
compare menus-portrait 3500 "$(every 1400 3500 50)" 360x640 script=input_script.txt <<<"$MENUS"
compare menus-original 3500 "$(every 1400 3500 25)" 640x360 script=input_script.txt PINBALL_INTRO=original \
    PINBALL_MENU=original <<<"$MENUS"

# The Pokédex: every page of it, some entries opened.
DEX='1420 START
1426 -
1600 START
1606 -
1700 DOWN
1706 -
1760 A
1766 -'
for i in $(seq 0 44); do
    f=$((2000 + i * 80))
    DEX+=$'\n'"$f A"$'\n'"$((f + 4)) -"$'\n'"$((f + 40)) B"$'\n'"$((f + 44)) -"
    DEX+=$'\n'"$((f + 56)) RIGHT"$'\n'"$((f + 60)) -"
done
compare pokedex 5600 "$(every 1800 5600 20)" 640x360 script=input_script.txt <<<"$DEX"
compare pokedex-original 5600 "$(every 1800 5600 40)" 640x360 script=input_script.txt PINBALL_INTRO=original \
    PINBALL_MENU=original <<<"$DEX"

[ $COMPARED -gt 0 ] || { echo "none has that name: $*"; exit 1; }
[ $FAILED = 0 ] && echo "The two builds are the same." || echo "The two builds are NOT the same."
exit $FAILED
