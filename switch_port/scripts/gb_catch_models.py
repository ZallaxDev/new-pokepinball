"""Pack the figure on the table of a Pokémon that only the Game Boy's tables have.

    gb_catch_models.py NAME READ_MODEL > ID.bin    its entry of models.pack
    gb_catch_models.py --ids NAME...               NAME:ID of each, for make
    gb_catch_models.py --measure [NAME...]         writes "box" in their JSON, from PINBALL_GB_ROM

The model is the one of the Pokédex and the cards, with everything mended there
(dex_models.source()); assets/gb_catch/NAME.json says the rest:

  box   the bounds of the catch sprite at rest, as the engine shows it (48 x 48),
        so that the build does not need that game's ROM
  idle  the pose at rest: a card's keys (dex_models.POSE: bends, moves, hide, yaw,
        tilt, roll, draw, face, squash, fold; also arms, path and "add", moves after
        the standing model's) over the standing model's, and slide, lift
        (board pixels, sideways and above the floor)
  hit   the same for the hit, over what "idle" says. Both poses stand on the floor and
        are centred on the feet at rest, so one whose low parts end up further back
        looks raised from above: a "shift" towards the camera brings it down
  size, spread, foot, lift, dim_tint    as catch_models.py's
  and any other key of the Pokédex's, joined to the standing model's as a card's is
  (limit: 4000 here; more where "moves" name vertices by number, since those are the
  whole model's). "grids" is read only here at the top, not inside idle or hit.

The entry is the same as the other wild encounters' (include/nx_catch_models.h),
by the number that species has in the frontend: FE_GB_SPECIES + National - 1.
"""
import json
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HERE / "scripts"))
import boss_models as B  # noqa: E402
import catch_models as C  # noqa: E402
import dex_models as D  # noqa: E402

FOLDER = HERE / "assets/gb_catch"
FIRST = 1000  # include/fe_gb.h's FE_GB_SPECIES
LIMIT = 4000  # triangles, as the other encounters'
TILT = .4  # towards the camera, which looks at the table from above
DIM = [.55, .55, .6]  # of the shaded palette: the Game Boy's sprites have none
# The old game's sprites fill their 48 x 48: half of them are 45 high, and 36 of
# Ruby's figures. So a figure is this much of its sprite, but the small ones as they are.
SCALE, SMALL = .8, 26
OWN = ("box", "idle", "hit", "size", "spread", "foot", "lift", "dim_tint")
HERS = (*D.POSE, "arms", "path", "slide", "lift")


def number(name):
    return FIRST + D.GB_NAMES.index(name)


def load(name):
    path = FOLDER / (name + ".json")
    return json.loads(path.read_text()) if path.exists() else {}


def specs(standing, own):
    """The configuration at rest and hit: the standing model's with each pose over it."""
    base = D.merged({**standing, "limit": LIMIT, "tilt": TILT}, {k: v for k, v in own.items() if k not in OWN})
    idle = D.merged(base, own.get("idle", {}))
    return base, [idle, D.merged(idle, own.get("hit", {}))]


def lay(model, poses, given, images, maps, counts, shown):
    """The irises, on a picture of the eye for each pose."""
    config = given[0]
    for over, under in config.get("iris", {}).items():
        over, (under, *look) = int(over), under if isinstance(under, list) else [under]
        n, strip, first = counts[under], images[under], maps[under]
        wide = strip.width // n
        pad = C.PAD if n > 1 else 0
        # A picture for each pose, and where a point is on it.
        single = [strip.crop((shown[under][k] * wide + pad, 0, (shown[under][k] + 1) * wide - pad, strip.height)) for k in (0, 1)]
        at = (lambda u, v, f=first, n=n, w=wide, p=pad: ((f(u, v)[0] * n * w - p) / (w - 2 * p), f(u, v)[1]))
        done = []
        for k in (0, 1):
            fine = config.get("fine", 3)
            if over in given[k].get("hide", ()):
                done.append(single[k].resize((single[k].width * fine, strip.height * fine), C.Image.BICUBIC))
                continue
            art, cell = None, (0, 0)
            grid, face = config.get("grids", {}).get(str(over)), given[k].get("face", {}).get(str(over))
            if grid and face:
                uv = [sorted(p[1][a] % 1 for p in model.parts[over][0])[len(model.parts[over][0]) // 2] for a in (0, 1)]
                cell = [(face[a] - int(uv[a] * grid[a])) / grid[a] for a in (0, 1)]
            drawn = [d for d in given[k].get("draw", ()) if d["part"] == over]
            if drawn:
                plain = model.source(model.parts[over][4]).convert("RGBA")
                art = C.draw_on(plain.convert("RGB"), drawn)
                art.putalpha(plain.getchannel("A"))
            picture = {under: single[k]}
            C.lay_iris(model, poses[k], picture, {under: at}, over, under, *look, dx=fine, iris=art, cell=cell)
            done.append(picture[under])
        w, h = done[0].size
        images[under] = C.Image.new("RGB", (2 * (w + 2 * C.PAD), h))
        for k, picture in enumerate(done):
            images[under].paste(picture.resize((w + 2 * C.PAD, h)), (k * (w + 2 * C.PAD), 0))
            images[under].paste(picture, (k * (w + 2 * C.PAD) + C.PAD, 0))
        maps[under] = lambda u, v, at=at, w=w: ((C.PAD + min(1, max(0, at(u, v)[0])) * w) / (2 * (w + 2 * C.PAD)), at(u, v)[1])
        counts[under], shown[under] = 2, [0, 1]
        model.parts[over][1][:] = []


def build(name, own=None):
    """As catch_models.build()."""
    own = load(name) if own is None else own
    glb, standing = D.source(name)
    base, given = specs(standing, own)
    model = D.read(glb, base)
    poses = [D.posed(model, config)[1] for config in given]
    looks = {k: {"face": c.get("face", {}), "draw": c.get("draw", ())} for k, c in zip(("idle", "hit"), given)}
    images, maps, counts, shown = B.pictures(model, {"texture": C.MAX_TEXTURE, **base}, looks)
    lay(model, poses, given, images, maps, counts, shown)
    atlas, rects = C.pack_texture(images)
    shift = {part: (shown[part][1] - shown[part][0]) * rects[part][2] / n / atlas.width for part, n in enumerate(counts) if n > 1}
    # (The first picture of a strip is the rest's: B.pictures() makes them in that order.)
    left, top, right, bottom = own["box"]
    k = max(SCALE, min(1, SMALL / (bottom - top)))
    middle, half = (left + right) / 2, (right - left) / 2 * k
    box = [middle - half, bottom - (bottom - top) * k, middle + half, bottom]
    places = [tuple(k * config.get(key, 0) for key in ("slide", "lift")) for config in given]
    look = {key: own[key] for key in ("size", "spread", "foot", "lift") if key in own}
    if "lift" in look:
        look["lift"] *= k
    return {"cells": counts, **C.placed(model, {**look,
                                                "tint": base.get("tint", [1, 1, 1])},
                                        poses, places, maps, atlas, rects, shift, box)}


def bake(name, own=None):
    own = load(name) if own is None else own
    return C.entry(build(name, own), number(name), own.get("dim_tint", DIM))


if __name__ == "__main__":
    if sys.argv[1] == "--ids":
        print(" ".join("%s:%d" % (name, number(name)) for name in sys.argv[2:]))
    elif sys.argv[1] == "--measure":
        from gb_sprites import moving
        for name in sys.argv[2:] or [p.stem for p in sorted(FOLDER.glob("*.json"))]:
            own = {**load(name), "box": list(moving(name)[0].getchannel("A").getbbox())}
            (FOLDER / (name + ".json")).write_text(json.dumps({"box": own.pop("box"), **own}) + "\n")
    else:
        sys.stdout.buffer.write(bake(sys.argv[1]))
