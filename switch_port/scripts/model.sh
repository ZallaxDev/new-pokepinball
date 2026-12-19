#!/usr/bin/env bash
# model.sh [ruby|sapphire|dusclops|kecleon|kyogre|groudon|rayquaza|spheal]: the modelled table of a board (3ds_port/tools/board/blender/
# scene.py, the shared Blender generator) into switch_port/build/tables/
# NAME_model.h, which the Switch and Linux builds use when it is there.
# Runs on the host: Blender is not in the build image (needs blender on PATH).
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
NAME="${1:-ruby}"
OUT="$HERE/build/tables"
mkdir -p "$OUT/model_preview"
cd "$ROOT/3ds_port/tools/board"
python3 gen_table.py "$OUT/${NAME}_table.h" "$NAME" "$ROOT" "$OUT/${NAME}_scene.json"
blender -b --python-exit-code 1 --python blender/scene.py -- "$OUT/${NAME}_scene.json" "$OUT/${NAME}_model.h" \
    "${PREVIEW:-$OUT/model_preview}" "$NAME" 2>&1 | grep -E "triangles|ramp ball|Error|Traceback"
