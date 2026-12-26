#!/usr/bin/env python3
"""Packs every Pokémon's 3D model for the Pokédex (src/fe_dex_model.c).

    dex_models.py [--gameboy] OUT READ_MODEL CACHE [NAME...]   (only those named, for a try)

One model per species in the game's order (species.h), for models.pack's dex;
or, with --gameboy, the Game Boy's 151 by National number (GB_NAMES; nothing for
the 48 that are in this game too: theirs is the other pack's one,
src/fe_dex_model.c), for models-gb.pack's dex-gb. Each stands as it comes:
the GLB is the unchanged source model, from assets/dex or from wherever the
boards already have it. What was mended there (primitives to skip, flat
colours, tints) is taken from the JSON beside it; assets/dex/NAME.json holds
what only the Pokédex needs, with these keys of catch_models.py and
boss_models.py: skip, cut, paint, round, loose, back, tints, tint, recolour, coat,
limit, texture, triangles, grids, face, arms, tilt, roll, bends, moves, hide, rig,
draw, bleed, and of its own:

  seams how far on its picture a vertex may go when the triangles are cut down to
        the limit: for a mesh whose picture is in many pieces, where one that
        crosses to another piece shows as a dark patch
  take  more keys to take from that JSON beside the GLB
  yaw   turns a model that does not look ahead (towards +z), in radians
  path  {"along": "y" or "z", "head": the share of its length that stays
        straight, "points": [[x, y, z]]}: a long body modelled straight laid
        along a curve from the tail to the head, keeping its length
  iris  {"over": under or [under, [r, g, b], reach, soft]}: the part over is
        an iris laid on the part under as a see-through piece, painted on
        the eye's own picture (catch_models.lay_iris()) where its colour is
        within reach of the white's (r, g, b; else what is most under it)
  fine  how much each iris enlarges the picture it is laid on (3): less where
        two are laid on the same one

Packed models are kept in CACHE by what they are made from.

Format, little endian: "NXD2", u32 count; per species u32 offset, packed
bytes (0: none), whole bytes, then the same again for the species on their
cards (assets/card, scripts/pose_card.py); then each, deflated: u32 vertices, indices,
width, height; f32 height, reach (from the turning axis), tint[3]; the
vertices (i16 x, y, z in 1/32767 of the larger of height and reach, u16 u, v,
i8 normal[3], pad); u16 indices (and a zero if odd); RGB565 pixels. A card's
has after the tint f32 yaw, pitch, roll, zoom, x, y (pose_card.py), the scale
of its vertices and u32 same: 1, the indices are the standing model's and not
written again; 2, so is the picture.
"""
import hashlib
import json
import math
from multiprocessing import Pool
import os
from pathlib import Path
import re
import struct
import sys
import zlib

HERE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HERE / "scripts"))
import boss_models as B  # noqa: E402
import catch_models as C  # noqa: E402
import ruby_models as R  # noqa: E402

COUNT = 205  # include/fe_menu.h's FE_DEX_COUNT
GB_NAMES = """
bulbasaur ivysaur venusaur charmander charmeleon charizard squirtle wartortle blastoise caterpie metapod butterfree
weedle kakuna beedrill pidgey pidgeotto pidgeot rattata raticate spearow fearow ekans arbok pikachu raichu sandshrew
sandslash nidoran_f nidorina nidoqueen nidoran_m nidorino nidoking clefairy clefable vulpix ninetales jigglypuff
wigglytuff zubat golbat oddish gloom vileplume paras parasect venonat venomoth diglett dugtrio meowth persian psyduck
golduck mankey primeape growlithe arcanine poliwag poliwhirl poliwrath abra kadabra alakazam machop machoke machamp
bellsprout weepinbell victreebel tentacool tentacruel geodude graveler golem ponyta rapidash slowpoke slowbro magnemite
magneton farfetchd doduo dodrio seel dewgong grimer muk shellder cloyster gastly haunter gengar onix drowzee hypno krabby
kingler voltorb electrode exeggcute exeggutor cubone marowak hitmonlee hitmonchan lickitung koffing weezing rhyhorn
rhydon chansey tangela kangaskhan horsea seadra goldeen seaking staryu starmie mr_mime scyther jynx electabuzz magmar
pinsir tauros magikarp gyarados lapras ditto eevee vaporeon jolteon flareon porygon omanyte omastar kabuto kabutops
aerodactyl snorlax articuno zapdos moltres dratini dragonair dragonite mewtwo mew""".split()
MENDS = ("skip", "cut", "paint", "round", "loose", "back", "tints", "tint", "recolour", "coat")
LIMIT = 9000  # triangles; nearly all the sources have fewer
TEXTURE = 1024
ARMS = 1.05  # how far arms held out level come down


def names():
    """The species in the game's order, as the files are named."""
    text = (HERE.parent / "include/constants/species.h").read_text()
    out = {}
    for name, number in re.findall(r"#define SPECIES_(\w+)\s+(\d+)\b", text):
        if int(number) < COUNT:
            out.setdefault(int(number), name.lower())
    own = [out[i] for i in range(COUNT)]
    return own + [None if name in own else name for name in GB_NAMES]


def source(name):
    """Its GLB and its configuration."""
    own = HERE / "assets/dex" / (name + ".json")
    own = json.loads(own.read_text()) if own.exists() else {}
    places = [HERE / "assets" / place for place in ("dex", "egg", "catch", "boss", ".")]
    for place in places:
        glb = place / (own.get("source", name) + ".glb")
        if glb.exists():
            break
    else:
        return None, own
    config = {}
    for place in places[1:4]:
        beside = place / (name + ".json")
        if (place / (name + ".glb")).exists() and beside.exists():
            config = {k: v for k, v in json.loads(beside.read_text()).items() if k in MENDS or k in own.get("take", ())}
            break
    return glb, {**config, **own}


def card(name):
    """The pose of its portrait (assets/card): the file and what it says."""
    own = HERE / "assets/card" / (name + ".json")
    return own, json.loads(own.read_text()) if own.exists() else {}


def merged(config, card):
    """A configuration in a card's pose: its bends and faces over the others,
    its moves after them ("add") or in their place."""
    out = {**config, **{k: v for k, v in card.items() if k not in ("view", "add")}}
    for key in ("bends", "face", "rig", "grids", "tints"):
        if key in config and key in card:
            out[key] = {**config[key], **card[key]}
    if "add" in card:
        out["moves"] = list(out.get("moves", ())) + card["add"]
    return out


def smooth(points, at):
    """A point of the Catmull-Rom curve through the points, at 0 .. len - 1."""
    k = min(int(at), len(points) - 2)
    t = at - k
    get = lambda i: points[i] if 0 <= i < len(points) else [
        2 * a - b for a, b in (zip(points[0], points[1]) if i < 0 else zip(points[-1], points[-2]))]
    a, b, c, d = (get(i) for i in range(k - 1, k + 3))
    return [.5 * (2 * q + (r - p) * t + (2 * p - 5 * q + 4 * r - s) * t * t + (3 * q - p - 3 * r + s) * t ** 3)
            for p, q, r, s in zip(a, b, c, d)]


def along(posed, path):
    """Lay a straight body along a curve ("path")."""
    axis = "xyz".index(path["along"])
    points = [p for part in posed for p in part]
    low, high = (f(p[0][axis] for p in points) for f in (min, max))
    long, head = high - low, path.get("head", .1)
    middle = [0 if k == axis else sorted(p[0][k] for p in points)[len(points) // 2] for k in range(3)]
    # The curve in even steps, as long as the body without its head.
    raw = [smooth(path["points"], i / 400 * (len(path["points"]) - 1)) for i in range(401)]
    gone = [0]
    for a, b in zip(raw, raw[1:]):
        gone.append(gone[-1] + math.dist(a, b))
    scale, steps, line, k = long * (1 - head) / gone[-1], 240, [], 0
    for i in range(steps + 1):
        want = gone[-1] * i / steps
        while k < 399 and gone[k + 1] < want:
            k += 1
        t = (want - gone[k]) / (gone[k + 1] - gone[k])
        line.append([(a + (b - a) * t) * scale for a, b in zip(raw[k], raw[k + 1])])
    ways = [C.normalise([b - a for a, b in zip(line[max(0, i - 1)], line[min(steps, i + 1)])]) for i in range(steps + 1)]
    # The turn at each step, carried from the head back so that it never twists.
    turns = [None] * (steps + 1)
    turns[steps] = B.between([float(k == axis) for k in range(3)], ways[steps])
    for i in range(steps - 1, -1, -1):
        turns[i] = B.linear(B.between(ways[i + 1], ways[i]), turns[i + 1])
    for p in points:
        at = (p[0][axis] - low) / long / (1 - head) * steps
        k = min(int(at), steps - 1)
        t = min(1, at - k)
        side = [p[0][j] - middle[j] if j != axis else 0 for j in range(3)]
        ends = [[a + b for a, b in zip(line[i], B.apply(turns[i], side))] for i in (k, k + 1)]
        beyond = max(0, at - steps) / steps * long * (1 - head)
        p[0] = tuple(a + (b - a) * t + w * beyond for a, b, w in zip(*ends, ways[steps]))
        p[2] = C.normalise(B.apply(turns[k + (t > .5)], p[2]))


POSE = ("bends", "moves", "hide", "yaw", "tilt", "roll", "draw", "face", "squash", "fold")


def read(glb, config):
    """The source model with its mends and its own bones."""
    C.MAX_TRIANGLES, C.SEAMS = config.get("limit", LIMIT), config.get("seams")
    model = B.Model(glb, set(config.get("skip", ())), config.get("cut", ()), config.get("paint"),
                    config.get("round", ()), config.get("triangles"), config.get("loose", ()), config.get("back"))
    for cuts in config.get("split", ()):
        model.split(**cuts)
    for part in config.get("extra", ()):
        model.add(**part)
    model.make_rig(config.get("rig", {}))
    if config.get("tail") == "card":
        from kecleon_tail import Tail
        model.tail = Tail(model, card=True)
    return model


def posed(model, config):
    spec = {k: config[k] for k in POSE if k in config}
    spec["arms"] = config.get("arms", ARMS)
    points = model.pose(spec)
    if "path" in config:
        along(points, config["path"])
    return spec, points


def frame(model, points):
    """Its middle on the ground, its height, how far it reaches from the
    middle, and the larger of both."""
    body = [part[i][0] for part, mine in model.solid(points) for i in set(mine[1])]
    low = [min(p[k] for p in body) for k in range(3)]
    high = [max(p[k] for p in body) for k in range(3)]
    middle = ((low[0] + high[0]) / 2, low[1], (low[2] + high[2]) / 2)
    height = high[1] - low[1]
    reach = max(math.hypot(p[0] - middle[0], p[2] - middle[2]) for p in body)
    return middle, height, reach, max(height, reach)


def build(glb, config, place=None):
    """place: the frame() to put it in instead of its own."""
    model = read(glb, config)
    spec, points = posed(model, config)
    images, maps, _, _ = B.pictures(model, {"texture": TEXTURE, **config}, {"rest": spec})
    for over, under in config.get("iris", {}).items():
        C.lay_iris(model, points, images, maps, int(over), *(under if isinstance(under, list) else [under]), dx=config.get("fine", 3))
        model.parts[int(over)][1][:] = []
    # Parts with the same picture share it.
    known = {}
    which = [known.setdefault((i.size, i.tobytes()), len(known)) for i in images]
    atlas, rects = C.pack_texture([images[which.index(k)] for k in range(len(known))])
    rects = [rects[k] for k in which]
    middle, height, reach, unit = place = place or frame(model, points)
    rows, triangles, offset = [], [], 0
    for index, part in enumerate(points):
        x0, y0, w, h = rects[index]
        used = sorted(set(model.parts[index][1]))
        number = {v: offset + k for k, v in enumerate(used)}
        for v in used:
            p, uv, n = part[v]
            tu, tv = maps[index](*uv)
            rows.append((*((c - o) / unit for c, o in zip(p, middle)),
                         (x0 + min(max(tu, 0), 1) * w) / atlas.width, (y0 + min(max(tv, 0), 1) * h) / atlas.height, *n))
        triangles += [number[v] for v in model.parts[index][1]]
        offset += len(used)
    return rows, triangles, atlas, place


def vertices(rows, scale):
    clip = lambda c: max(-32767, min(32767, round(c / scale * 32767)))
    return b"".join(struct.pack("<3h2H3bx", clip(x), clip(y), clip(z), round(u * 65535), round(v * 65535),
                                round(nx * 127), round(ny * 127), round(nz * 127)) for x, y, z, u, v, nx, ny, nz in rows)


def numbers(triangles):
    return struct.pack("<%dH" % len(triangles), *triangles) + b"\0\0" * (len(triangles) % 2)


def pixels(atlas):
    return C.rgb565(atlas)


def kept(name, what, make):
    """What make() gives, kept in CACHE while what it is made from is the same."""
    if name == "card_kecleon":
        what += Path(__file__).with_name("kecleon_tail.py").read_bytes()
    file = CACHE / ("%s-%s.bin" % (name, hashlib.sha1(what + CODE).hexdigest()[:16]))
    if file.exists():
        return file.read_bytes()
    raw = make()
    for old in CACHE.glob(name + "-*.bin"):
        old.unlink()
    file.write_bytes(raw)
    return raw


def standing(glb, config):
    rows, triangles, atlas, (_, height, reach, unit) = build(glb, config)
    if len(rows) > 65535:
        raise ValueError("%s: too many vertices" % glb)
    return (struct.pack("<4I5f", len(rows), len(triangles), *atlas.size, height / unit, reach / unit,
                        *config.get("tint", (1, 1, 1))) + vertices(rows, 1) + numbers(triangles) + pixels(atlas))


def posing(glb, config, own, stands):
    """The card's: its own vertices and, where they differ from the standing
    model's, its own indices and picture."""
    count, corners, w, h = struct.unpack_from("<4I", stands)
    at = 36 + count * 14
    end = at + (corners + 1 & ~1) * 2
    model = read(glb, config)
    place = frame(model, posed(model, config)[1])
    rows, triangles, atlas, (_, height, reach, unit) = build(glb, merged(config, own), place)
    scale = max(1, *(abs(c) for row in rows for c in row[:3]))
    order, picture = numbers(triangles), pixels(atlas)
    same = (len(triangles) == corners and order == stands[at:end]) + 2 * (atlas.size == (w, h) and picture == stands[end:])
    view = own["view"]
    return (struct.pack("<4I5f", len(rows), len(triangles), *atlas.size, height / unit, reach / unit,
                        *merged(config, own).get("tint", (1, 1, 1)))
            + struct.pack("<7fI", *(view[k] for k in ("yaw", "pitch", "roll", "zoom", "x", "y")), scale, same)
            + vertices(rows, scale) + (b"" if same & 1 else order) + (b"" if same & 2 else picture))


def pack(name):
    """The species' two entries: (packed, whole size), standing and on its card."""
    glb, config = source(name)
    if glb is None:
        return name, (None, 0), (None, 0)
    what = glb.read_bytes() + json.dumps(config, sort_keys=True).encode()
    stands = kept(name, what, lambda: standing(glb, config))
    file, own = card(name)
    poses = None
    if "view" in own:
        poses = kept("card_" + name, what + json.dumps(own, sort_keys=True).encode(), lambda: posing(glb, config, own, stands))
    return name, *((raw and zlib.compress(raw, 9), len(raw or b"")) for raw in (stands, poses))


def start(reader, cache):
    global CACHE
    sys.argv, CACHE = [sys.argv[0], reader], cache  # ruby_models.decode runs the last argument


CODE = b"".join(Path(m.__file__).read_bytes() for m in (B, C, R)) + Path(__file__).read_bytes()
if __name__ == "__main__":
    gameboy = sys.argv[1] == "--gameboy"
    args = sys.argv[2:] if gameboy else sys.argv[1:]
    out, reader, cache = Path(args[0]), args[1], Path(args[2])
    wanted = set(args[3:])
    cache.mkdir(parents=True, exist_ok=True)
    species = names()[COUNT:] if gameboy else names()[:COUNT]
    with Pool(initializer=start, initargs=(reader, cache)) as pool:
        made = {n: both for n, *both in pool.imap_unordered(pack, [n for n in species if n and (not wanted or n in wanted)])}
    missing = [n for n in species if n and made.get(n, ((None, 0),))[0][0] is None]
    if missing and not wanted:
        print(out.name + ": no model for " + " ".join(missing), file=sys.stderr)
    table, blob, at = [], [], 8 + 24 * len(species)
    for data, size in (entry for k in (0, 1) for n in species for entry in [made.get(n, ((None, 0), (None, 0)))[k]]):
        table.append(struct.pack("<3I", at, len(data or b""), size))
        blob.append(data or b"")
        at += len(data or b"")
    out.parent.mkdir(parents=True, exist_ok=True)
    temporary = out.with_suffix(".tmp")
    temporary.write_bytes(b"NXD2" + struct.pack("<I", len(species)) + b"".join(table) + b"".join(blob))
    os.replace(temporary, out)
