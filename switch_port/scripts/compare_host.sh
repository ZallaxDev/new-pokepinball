#!/usr/bin/env bash
# Run one input script on the original ROM (libmgba, in Docker) and on the
# Linux test build (headless), dump the same frames from both and build a
# comparison sheet with the per-frame share of differing pixels.
#   compare_host.sh SCRIPT FRAME...   → switch_port/build/compare.png
# Needs pokepinballrs.gba (make compare) and switch_port/build/host/pinballnx.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
REPO="$(cd "$HERE/../.." && pwd)"
SCRIPT="$1"; shift
OUT="switch_port/build/compare"
cd "$REPO"
mkdir -p "$OUT/ref" "$OUT/port"
find "$OUT/ref" "$OUT/port" -type f -delete
switch_port/docker/dk.sh "[ -x switch_port/build/gba_ref ] || gcc -O2 -o switch_port/build/gba_ref 3ds_port/tools/gba_ref.c -lmgba; \
  switch_port/build/gba_ref pokepinballrs.gba $SCRIPT $OUT/ref $* >/dev/null 2>&1"
cp "$SCRIPT" "$OUT/port/input_script.txt"
printf '%s\n' "$@" > "$OUT/port/dump_frames.txt"
last=0
for f in "$@"; do [ "$f" -gt "$last" ] && last=$f; done
PINBALL_DATA_DIR="$OUT/port" PINBALL_HEADLESS=1 PINBALL_EXIT_FRAME=$((last + 1)) \
  switch_port/build/host/pinballnx 2>/dev/null
python3 3ds_port/scripts/compare_sheet.py "$OUT/ref" "$OUT/port" switch_port/build/compare.png
