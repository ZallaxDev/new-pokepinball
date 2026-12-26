#!/bin/sh
# Pictures of the boards for the field select cards (fe_menu.c), taken from the
# port's own 3D table: the host build is run headless into each board and one
# frame of it kept, once new and once classic, then packed as menu_pack.py
# packs. The Game Boy's are only new (their classic ones are made from their
# ROM, with the import), as Ruby's game shown on their tables: no ROM needed.
#   scripts/menu_boards.sh BINARY OUT.pack   (and room.pack beside it)
# It needs the game itself only (no ROM file); it takes a few seconds.
set -e
bin=$(realpath "$1")
out=$2
here=$(dirname "$0")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$work/png"
for board in red blue ruby sapphire; do
    d="$work/$board"
    unset PINBALL_GB_RED
    [ $board != red ] || export PINBALL_GB_RED=
    [ $board != blue ] || export PINBALL_GB_RED=blue=1
    mkdir -p "$d"
    # The original intro and menus (their timing is known): START, START,
    # (right for Sapphire), A, A for normal speed; the frame after the
    # board has settled.
    if [ $board = sapphire ]; then move='1750 RIGHT
1751 -'; else move=''; fi
    printf '1420 START\n1421 -\n1600 START\n1601 -\n%s\n1800 A\n1801 -\n1900 A\n1901 -\n' "$move" > "$d/input_script.txt"
    echo 2300 > "$d/dump_frames.txt"
    # Ruby's frame is also kept whole as room.pack, beside OUT: the
    # collection draws its rooms with it (nx_room.h).
    if [ $board = ruby ]; then room="$work/room.pack"; else room=''; fi
    (cd "$d" && PINBALL_SIZE=1920x1080 PINBALL_INTRO=original PINBALL_MENU=original PINBALL_DATA_DIR="$d" \
        PINBALL_ROOM="$room" PINBALL_HEADLESS=1 PINBALL_EXIT_FRAME=2301 "$bin" > /dev/null 2>&1)
    python3 -c "
import sys
from PIL import Image
Image.open(sys.argv[1]).convert('RGB').crop((580, 0, 1340, 1080)).save(sys.argv[2])
" "$d/screen_02300.bmp" "$work/png/board_$board.png"
    case $board in red | blue) continue ;; esac
    # The same as a classic game has it, flat and whole: three pixels for each
    # of its own, as bridge/nx_rom_record.c.
    (cd "$d" && PINBALL_INTRO=original PINBALL_MENU=original PINBALL_DATA_DIR="$d" \
        PINBALL_HEADLESS=1 PINBALL_EXIT_FRAME=2301 "$bin" classic=1 > /dev/null 2>&1)
    python3 -c "
import sys
from PIL import Image
Image.open(sys.argv[1]).convert('RGB').crop((0, 0, 256, 448)).resize((768, 1344), 0).save(sys.argv[2])
" "$d/table_02300.bmp" "$work/png/classic_$board.png"
done
echo '# boards' > "$work/png/offsets.txt"
python3 "$here/menu_pack.py" "$out" "$work/png"
cp "$work/room.pack" "$(dirname "$out")/room.pack"
