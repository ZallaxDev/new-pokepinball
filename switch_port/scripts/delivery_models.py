"""Bake board actors with the catch models' painted skins."""
import json
from pathlib import Path
import sys

import boss_models


def bake(name):
    source = Path("assets/catch") / name
    skin = json.loads(source.with_suffix(".json").read_text())
    delivery = json.loads((Path("assets/delivery") / (name + ".json")).read_text())
    delivery["grids"] = {str(f["part"]): f["grid"] for f in skin["face"]}
    # The catch paintings are in cell coordinates, after the face crop.
    for pose in delivery["poses"].values():
        if "from" not in pose:
            if pose.pop("catch_idle", False):
                pose["moves"] = skin["idle"]["moves"] + pose.get("moves", [])
            pose["face"] = {str(f["part"]): f["idle"] for f in skin["face"]}
            pose["draw"] = [s for s in skin["draw"] if s["pose"] in ("both", "idle")]
    return boss_models.bake(name, source.with_suffix(".glb"), delivery)


if __name__ == "__main__":
    sys.stdout.buffer.write(bake(sys.argv[1]))
