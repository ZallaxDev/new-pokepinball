#!/usr/bin/env bash
# Looks for the game in what a ROM_DATA=import build gives: nothing of the ROM
# may be in it.
#   switch_port/scripts/audit_rom.sh FILE...    (executable, NRO, pack, APK, AppImage)
# without files: the Linux build's, and the NRO, the APK, the Windows ZIP's
# program and the AppImage if they are there.
# ROM: the ROM (default: the one the repository builds).
# MODELS_PACK: the models.pack models.lock names, downloaded (default: the one
# `make models` leaves in build/models, which needs the models' sources).
# MODELS_GB_PACK: the same for models-gb.pack, looked into too if it is there.
#
# It imports the ROM with the Linux build (build/host-import, which has to be
# there) and then searches for every piece of 24 bytes or more that is not
# plain (zeros, even steps) of:
#   - the ROM, as it is, unpacked (LZ77), and as the colours the port's
#     textures have (tools/rom_check/audit.c);
#   - what the import made from it: floors, cabinets, sprites, texts, pictures.
# The sheets that the import paints on are checked too (audit_ours.py). Exit
# status 1 if there is anything. On the normal build it has to find the game.
set -euo pipefail
PORT="$(cd "$(dirname "$0")/.." && pwd)"
ROM="${ROM:-$PORT/../pokepinballrs.gba}"
WORK="$(mktemp -d)"
trap 'rm -rf "$WORK"' EXIT
${CC:-cc} -O2 -o "$WORK/audit" "$PORT/tools/rom_check/audit.c"

if [ $# = 0 ]; then
    set -- "$PORT/build/host-import/pinballnx" "$PORT"/build/host-import/*.pack
    for f in "$PORT/new-pokepinball-import.nro" "$PORT"/../android_port/build/new-pokepinball-import-*.apk \
        "$PORT/build/win-import/stripped/pinballnx.exe" "$PORT/build/win-import/SDL2.dll" \
        "$PORT/build/linux-import/new-pokepinball-linux-x86_64.AppImage"; do
        [ ! -f "$f" ] || set -- "$@" "$f"
    done
    for f in "$PORT/build/host-import/intro.pack" "$PORT/build/host-import/boards.pack" "$PORT/build/host-import/room.pack"; do
        [ ! -e "$f" ] || { echo "$f has the game's pictures"; exit 1; }
    done
fi
# What is made from the ROM, and whether it is in the build already.
HOST="$PORT/build/host-import/pinballnx"
MODELS="${MODELS_PACK:-$PORT/build/models/models.pack}"
mkdir "$WORK/data" "$WORK/game"
cp "$HOST" "$PORT"/build/host-import/*.pack "$WORK/game/"
cp "$MODELS" "$WORK/game/models.pack" # (check.sh may have left one beside the program)
python3 "$PORT/scripts/models_pack.py" --unpack "$MODELS" "$WORK/models.pack"
PINBALL_HEADLESS=1 PINBALL_DATA_DIR="$WORK/data" PINBALL_EXIT_FRAME=1 "$WORK/game/pinballnx" save=0 language=0 "rom=$(realpath "$ROM")" \
    >/dev/null 2>"$WORK/err" || { cat "$WORK/err"; exit 1; }
STATUS=0
python3 "$PORT/scripts/audit_ours.py" "$HOST" "$WORK/models.pack/table_sheet" "$WORK/data/game.pack" "$WORK/made" || STATUS=1
made=()
for f in "$WORK"/made/*; do case $f in */ours_*) made+=(-o "$f") ;; *) made+=(-s "$f") ;; esac; done

# (The models' file is downloaded, not in the build: it is looked into whole.)
files=("$MODELS" "$WORK"/models.pack/*)
MODELS_GB="${MODELS_GB_PACK:-$PORT/build/models/models-gb.pack}"
if [ -f "$MODELS_GB" ]; then
    python3 "$PORT/scripts/models_pack.py" --unpack "$MODELS_GB" "$WORK/models-gb.pack"
    files+=("$MODELS_GB" "$WORK"/models-gb.pack/*)
elif grep -q "^gameboy_url" "$PORT/models.lock"; then
    echo "$MODELS_GB is not there, and models.lock names it (make models)"
    exit 1
fi
for f in "$@"; do
    case $f in
        *.apk)
            dir="$WORK/$(basename "$f")"
            mkdir "$dir" && unzip -q "$f" -d "$dir"
            for pack in intro.pack boards.pack room.pack dex.pack models.pack models-gb.pack; do
                [ ! -e "$dir/assets/$pack" ] || { echo "$f has $pack"; exit 1; }
            done
            while IFS= read -r inside; do files+=("$inside"); done < <(find "$dir" -type f -size +23c) ;;
        *.AppImage)
            # Its files are compressed: unpacked by its own runtime.
            dir="$WORK/$(basename "$f")"
            mkdir "$dir" && (path="$(realpath "$f")" && cd "$dir" && "$path" --appimage-extract >/dev/null)
            for pack in intro.pack boards.pack room.pack dex.pack models.pack models-gb.pack game.pack; do
                [ ! -e "$dir/squashfs-root/usr/bin/$pack" ] || { echo "$f has $pack"; exit 1; }
            done
            while IFS= read -r inside; do files+=("$inside"); done < <(find "$dir" -type f -size +23c) ;;
        *) files+=("$f") ;;
    esac
done
"$WORK/audit" "$ROM" "${made[@]}" "${files[@]}" | sed "s|$WORK/||g" || STATUS=1
exit $STATUS
