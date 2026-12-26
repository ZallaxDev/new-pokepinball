#!/usr/bin/env bash
# model.sh [ruby|sapphire|dusclops|kecleon|kyogre|groudon|rayquaza|spheal|gbred|gbblue|gbdiglett|gbgengar|gbmewtwo|gbmeowth|gbseel]: the modelled table of a board (3ds_port/tools/board/blender/
# scene.py, the shared Blender generator) into switch_port/build/tables/
# NAME_model.h, which the Switch and Linux builds use when it is there.
# Runs on the host: Blender is not in the build image (needs blender on PATH).
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
NAME="${1:-ruby}"
OUT="$HERE/build/tables"
mkdir -p "$OUT/model_preview"
if [ "$NAME" = gbred ]; then # the Game Boy's Red table: its own shapes, art and script
  python3 "$HERE/scripts/gb_red_art.py" plan "$OUT/gbred_plan.png"
  exec blender -b --python-exit-code 1 --python "$ROOT/3ds_port/tools/board/blender/gb_red.py" -- "$OUT/gbred_plan.png" \
      "$OUT/gbred_model.h" "$OUT/gbred_cut.json"
fi
if [ "$NAME" = gbblue ]; then
  python3 "$HERE/scripts/gb_blue_art.py" "$OUT/gbblue_plan.png"
  exec blender -b --python-exit-code 1 --python "$ROOT/3ds_port/tools/board/blender/gb_blue.py" -- "$OUT/gbblue_plan.png" \
      "$OUT/gbblue_model.h" "$OUT/gbblue_cut.json"
fi
if [[ "$NAME" = gb* ]]; then # its bonus boards
  python3 "$HERE/scripts/gb_bonus_art.py" "${NAME#gb}" "$OUT/${NAME}_plan.png"
  exec blender -b --python-exit-code 1 --python "$ROOT/3ds_port/tools/board/blender/gb_bonus.py" -- "${NAME#gb}" "$OUT/${NAME}_plan.png" \
      "$OUT/${NAME}_model.h" "$OUT/${NAME}_cut.json"
fi
cd "$ROOT/3ds_port/tools/board"
python3 gen_table.py "$OUT/${NAME}_table.h" "$NAME" "$ROOT" "$OUT/${NAME}_scene.json"
blender -b --python-exit-code 1 --python blender/scene.py -- "$OUT/${NAME}_scene.json" "$OUT/${NAME}_model.h" \
    "${PREVIEW:-$OUT/model_preview}" "$NAME" 2>&1 | grep -E "triangles|ramp ball|Error|Traceback"
