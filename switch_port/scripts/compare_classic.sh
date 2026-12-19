#!/usr/bin/env bash
# Classic mode against the original ROM (libmgba, in Docker): both play the
# same script with the same chance and clock, frame for frame, and the GBA's
# window of the classic picture is compared with the ROM's frame.
#   compare_classic.sh [SCRIPT [FROM STEP TO]]   (soak_ruby, 1650 37 12000)
# SCRIPT: a name in scripts/input. Needs `make compare` and the host build.
# A few frames differ for the hardware's timing: a map row or a sprite the GBA
# was still loading, the rounding of a blend.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
cd "$HERE/../.."
NAME="${1:-soak_ruby}" FROM="${2:-1650}" STEP="${3:-37}" TO="${4:-12000}"
OUT="switch_port/build/compare_classic/$NAME"
FRAMES="$(seq -s' ' "$FROM" "$STEP" "$TO")"
mkdir -p "$OUT/ref" "$OUT/port"
find "$OUT/ref" "$OUT/port" -type f -delete
symbol() { awk -v name="$1" '$2 == name && $3 == "=" { print $1; exit }' pokepinballrs.map; }
# gba_ref's names for the port's keys, and gMain's chance and clock set (its
# loading loops turn for as long as the GBA takes: not the same on both).
sed 's/ZR/R/; s/ZL/L/' "switch_port/scripts/input/$NAME.txt" > "$OUT/ref/script.txt"
for frame in 1600 1700; do
    printf '%d 0x48 4 0x2468ace1 main\n%d 0x4C 4 1590 main\n' "$frame" "$frame"
done > "$OUT/ref/poke.txt"
switch_port/docker/dk.sh "[ -x switch_port/build/gba_ref ] || gcc -O2 -o switch_port/build/gba_ref 3ds_port/tools/gba_ref.c -lmgba; \
  POKE=$OUT/ref/poke.txt MAIN=$(symbol gMain) PINBALL_PTR=$(symbol gCurrentPinballGame) \
  switch_port/build/gba_ref pokepinballrs.gba $OUT/ref/script.txt $OUT/ref $FRAMES >/dev/null 2>&1"
LAST="${FRAMES##* }"
LANG=C PINBALL_DATA_DIR="$OUT/port" PINBALL_HEADLESS=1 PINBALL_SIZE=320x200 PINBALL_EXIT_FRAME=$((LAST + 1)) \
  PINBALL_DEBUG="1600:sync,1700:sync" switch_port/build/host/pinballnx save=0 classic=1 "script=@$NAME" \
  "dump=${FRAMES// /,}" >/dev/null 2>&1
python3 "$HERE/compare_classic.py" "$OUT/ref" "$OUT/port"
