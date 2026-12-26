"""Pack one bonus board Pokémon's 3D model with every pose of its sprite.

    boss_models.py NAME GLB JSON READ_MODEL > NAME.bin    its entry of models.pack

The GLB is the unchanged source model (switch_port/assets/boss); reading,
bones, moves and textures are scripts/catch_models.py's. The JSON has:

  skip, cut, paint, round, loose, triangles, texture, tints, tint, limit (most
          triangles): as for the wild encounters
  ref     the pose that sets the size and the place (the first by default)
  tall    its height on the GBA's screen in pixels, as its sprite's
  size    multiplier after that
  anchor  [x, y] the model's origin on the ground, from the sprite's anchor
  shadow  [half width, half depth] of the contact shadow, in pixels
  poses   {name: {"from": another pose, "bends", "moves", "squash", "fold",
          "hide", "arms" as for the wild encounters, "shut": [parts],
          "face": {part: [column, row]}, "draw": [shapes],
          and yaw, tilt, roll, slide, lift, ahead, scale, flat, ease: how the
          frames showing it stand, unless they say otherwise}}
          or {"mirror": another pose, ...}: that one seen in a mirror
  recolour {part: [[a colour, another, how far from the first it reaches]]}:
          that colour and its shades become the other
  bleed   [parts] whose picture is empty round the pieces of the mesh: their colours are
          spread over it, which would show as lines along the seams
  coat    [shapes]: as a pose's "draw", for every pose and on the whole picture
  grids   {part: [columns, rows]} of the expression sheets
  split   [{"part", "z" or "y": [planes], "bones": [a chain along it]}]: cross sections
          for a part without any where it has to bend
  rig     bones for the models without a skeleton (or more of them), which
          "bends" then turns by name: {name: {"at": joint, "to": its end,
          "parent": name, what it moves: "part", "island", "only" (a list of
          its vertices as "limit" leaves them), "box", "capsule", "soft" as for the moves, "mirror": true (also its R twin)}}. A
          rig's bend may also be {"aim" or "turn", "twist", "scale", "shift"};
          with "free": true only its joint follows the parent, not its turns;
          "place": [a point at rest, where it has to be] instead of "shift"
  extra   [{"points": [[x, y, z, u, v]], "faces": [indices], "colour", "draw":
          [shapes], "size": its picture's side}]: parts the source has not (what
          it holds), in rest units; they do not count for the size and the place,
          and their numbers follow the source's
  frames  {"3" or "3-5" or "3,7": pose name or {"pose": name, yaw...}}: the
          frames of the original animation, as the bridge numbers them

A pose is the body's alone; the turns of the whole model are the frame's, so
that the game turns it instead of mixing it through itself.
"""
import json
import math
from pathlib import Path
import re
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

sys.path.insert(0, str(Path(__file__).parent))
import catch_models as C  # noqa: E402

STAND = {"yaw": 0, "tilt": 0, "roll": 0, "slide": 0, "lift": 0, "ahead": 0, "scale": 1, "flat": 1, "ease": 0}
UNIT = 64
NO_POSE = 0xFFFF  # NX_BOSS_NO_POSE


def linear(a, b):
    return [[sum(a[r][k] * b[k][c] for k in range(3)) for c in range(3)] for r in range(3)]


def apply(m, p):
    return [sum(m[r][k] * p[k] for k in range(3)) for r in range(3)]


def between(a, b):
    """The shortest turn from direction a to direction b."""
    a, b = C.normalise(a), C.normalise(b)
    axis = (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
    if sum(c * c for c in axis) < 1e-12:
        axis = (a[1], -a[0], 0) if abs(a[2]) < .9 else (0, a[2], -a[1])
    return about(axis, math.acos(max(-1, min(1, sum(x * y for x, y in zip(a, b))))))


def about(axis, angle):
    m = C.axis_angle(axis, angle)
    return [[m[r + 4 * c] for c in range(3)] for r in range(3)]


class Model(C.Model):
    """A source model with the JSON's own bones ("rig")."""
    rig = {}

    def split(self, part, bones, z=(), y=()):
        """Cut a skinned part's triangles at the planes z (or y); the new vertices follow
        the bones (a chain along it, downwards), each bone in its stretch, mixed round the joints."""
        axis, planes = (1, y) if y else (2, z)
        rest, centre, size = self.rest()
        nodes = self.doc["nodes"]
        number = {C.joint_name(nodes[j].get("name", "")): k for k, j in enumerate(self.doc["skins"][0]["joints"])}
        world = {}
        def visit(i, parent):
            world[i] = C.multiply(parent, C.node_matrix(nodes[i]))
            for child in nodes[i].get("children", []):
                visit(child, world[i])
        for root in self.doc["scenes"][self.doc.get("scene", 0)]["nodes"]:
            visit(root, (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1))
        at = [(world[self.doc["skins"][0]["joints"][number[b]]][12 + axis] - centre[axis]) / size for b in bones]
        points, indices, skins = self.parts[part][:3]
        depth = [p[axis] for p in rest[part]]
        def skin(q):
            # The bone whose stretch it is in; half and half at a joint.
            k = max([0] + [i for i in range(len(at)) if at[i] >= q])
            long = (at[k] - at[k + 1]) if k + 1 < len(at) else .3
            t = (at[k] - q) / long
            other, w = (k - 1, .5 - t) if t < .5 and k else (k + 1, t - .5) if t >= .5 and k + 1 < len(at) else (k, 0)
            return (number[bones[k]], number[bones[other]], 0, 0, 1 - w, w, 0, 0)
        for plane in planes:
            made, out = {}, []
            def cut(a, b):
                key = (min(a, b), max(a, b))
                if key not in made:
                    a, b = key
                    t = (plane - depth[a]) / (depth[b] - depth[a])
                    mix = lambda p, q: tuple(x + (y - x) * t for x, y in zip(p, q))
                    p, q = points[a], points[b]
                    made[key] = len(points)
                    points.append((mix(p[0], q[0]), mix(p[1], q[1]), C.normalise(mix(p[2], q[2]))))
                    skins.append(skin(plane))
                    depth.append(plane)
                return made[key]
            for n in range(0, len(indices) - 2, 3):
                tri = indices[n:n + 3]
                above = [depth[i] > plane + 1e-4 for i in tri]
                below = [depth[i] < plane - 1e-4 for i in tri]
                if not any(above) or not any(below):
                    out += tri
                    continue
                if any(not a and not b for a, b in zip(above, below)):  # through a corner
                    k = next(k for k in range(3) if not above[k] and not below[k])
                    a, b, c = tri[k], tri[(k + 1) % 3], tri[(k + 2) % 3]
                    m = cut(b, c)
                    out += [a, b, m, a, m, c]
                    continue
                k = next(k for k in range(3) if above.count(above[k]) == 1)  # alone on its side
                a, b, c = tri[k], tri[(k + 1) % 3], tri[(k + 2) % 3]
                m, n2 = cut(a, b), cut(a, c)
                out += [a, m, n2, m, b, c, m, c, n2]
            indices[:] = out
        del self._rest
        self._islands = {}

    def add(self, points, faces, colour, draw=(), size=64):
        """A part the source model has not, in rest units."""
        _, centre, height = self.rest()
        index = len(self.parts)
        raw = [(tuple(centre[k] + p[k] * height for k in range(3)), tuple(p[3:5]), (0, 0, 0)) for p in points]
        world = (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1)
        self.parts.append([C.smooth_normals(raw, faces), list(faces), [None] * len(raw), world, None])
        self.swatches[index] = C.draw_on(Image.new("RGB", (size, size), tuple(colour)), draw)
        self.loose.add(index)
        self.face_outwards(index)
        del self._rest

    def make_rig(self, config):
        rig = {}
        for name, bone in config.items():
            bone = {"soft": .06, **bone}
            rig[name] = bone
            if bone.get("mirror"):
                flip = lambda q: [-q[0], *q[1:]]
                twin = {**bone, "at": flip(bone["at"]), "to": flip(bone["to"])}
                if "box" in bone:
                    twin["box"] = [flip(q) for q in bone["box"]]
                if "capsule" in bone:
                    a, b, radius = bone["capsule"]
                    twin["capsule"] = [flip(a), flip(b), radius]
                if "island" in bone:
                    twin["island"] = [self.twin(bone["part"], k) for k in
                                      (bone["island"] if isinstance(bone["island"], list) else [bone["island"]])]
                twin["parent"] = other_side(bone["parent"]) if "parent" in bone else None
                rig[other_side(name)] = twin
        children = {name: [n for n, b in rig.items() if b.get("parent") == name] for name in rig}
        order = []
        def visit(name):
            order.append(name)
            for child in children[name]:
                visit(child)
        for name, bone in rig.items():
            if not bone.get("parent"):
                visit(name)
        # What follows a bone follows its parents; each vertex is then shared
        # between the last bones that take it.
        takes = {}
        for name in reversed(order):
            mine = dict(self.selection(rig[name]))
            for child in children[name]:
                for key, w in takes[child].items():
                    mine[key] = max(mine.get(key, 0), w)
            takes[name] = mine
        self.shares = {}
        for name in order:
            for key, w in takes[name].items():
                own = w - max([0] + [takes[c].get(key, 0) for c in children[name]])
                if own > 1e-4:
                    self.shares.setdefault(key, []).append((name, own))
        self.rig, self.order = rig, order

    def twin(self, part, island):
        """The loose piece on the other side."""
        rest = self.rest()[0][part]
        middle = lambda piece: [sum(rest[i][k] for i in piece) / len(piece) for k in range(3)]
        pieces = [middle(p) for p in self.islands(part)]
        x, y, z = pieces[island]
        return min(range(len(pieces)), key=lambda k: math.dist(pieces[k], (-x, y, z)))

    def skinned(self, spec):
        bends = spec.get("bends", {})
        result = super().skinned({**spec, "bends": {k: v for k, v in bends.items() if k not in self.rig}})
        if not any(k in self.rig for k in bends):
            return result
        _, centre, size = self.rest()
        turns = {}  # bone: what it does to a point of the rest pose
        for name in self.order:
            bone, bend = self.rig[name], bends.get(name)
            up, move = turns.get(bone.get("parent"), ([[1, 0, 0], [0, 1, 0], [0, 0, 1]], [0, 0, 0]))
            at = [a + b for a, b in zip(apply(up, bone["at"]), move)]
            m = up
            if bend is not None:
                bend = bend if isinstance(bend, dict) else {"turn": bend}
                if bend.get("free"):
                    m = up = [[1, 0, 0], [0, 1, 0], [0, 0, 1]]
                if "aim" in bend:
                    way = apply(up, [b - a for a, b in zip(bone["at"], bone["to"])])
                    m = linear(between(way, bend["aim"]), m)
                    if bend.get("twist"):
                        m = linear(about(bend["aim"], math.radians(bend["twist"])), m)
                if "turn" in bend:
                    m = linear(C.euler(bend["turn"]), m)
                if "scale" in bend:
                    k = bend["scale"] if isinstance(bend["scale"], list) else [bend["scale"]] * 3
                    m = [[m[r][c] * k[c] for c in range(3)] for r in range(3)]
                at = [a + b for a, b in zip(at, bend.get("shift", (0, 0, 0)))]
                if "place" in bend:
                    point, goal = bend["place"]
                    at = [a - b for a, b in zip(goal, apply(m, [a - b for a, b in zip(point, bone["at"])]))]
            turns[name] = (m, [a - b for a, b in zip(at, apply(m, bone["at"]))])
        for (part, i), shares in self.shares.items():
            p, _, n = result[part][i]
            q = [(p[k] - centre[k]) / size for k in range(3)]
            total = max(1, sum(w for _, w in shares))
            left = 1 - sum(w for _, w in shares) / total
            to, way = [c * left for c in q], [c * left for c in n]
            for name, w in shares:
                m, move = turns[name]
                a, b = apply(m, q), apply(m, n)
                for k in range(3):
                    to[k] += (a[k] + move[k]) * w / total
                    way[k] += b[k] * w / total
            result[part][i][0] = tuple(centre[k] + to[k] * size for k in range(3))
            result[part][i][2] = C.normalise(way)
        if getattr(self, "tail", None):
            self.tail.pose(result[0], turns["Coil"], spec.get("unroll", 0))
        return result


def other_side(name):
    return {"L": "R", "R": "L"}[name[0]] + name[1:] if re.match(r"[LR][A-Z]", name) else name


def mirrored(model, spec):
    """A pose seen in a mirror."""
    flip = lambda q: [-q[0], *q[1:]]
    out = dict(spec)
    for key in ("yaw", "roll", "slide"):
        if key in spec:
            out[key] = -spec[key]
    if "bends" in spec:
        out["bends"] = {}
        for name, bend in spec["bends"].items():
            if isinstance(bend, dict):
                bend = dict(bend)
                for key in ("aim", "shift"):
                    if key in bend:
                        bend[key] = flip(bend[key])
                if "place" in bend:
                    bend["place"] = [flip(q) for q in bend["place"]]
                if "turn" in bend:
                    bend["turn"] = [bend["turn"][0], -bend["turn"][1], -bend["turn"][2]]
                if "twist" in bend:
                    bend["twist"] = -bend["twist"]
                if "to" in bend:
                    bend["to"] = other_side(bend["to"])
            else:
                bend = [bend[0], -bend[1], -bend[2]]
            out["bends"][other_side(C.joint_name(name))] = bend
    if "moves" in spec:
        out["moves"] = []
        for move in spec["moves"]:
            move = dict(move)
            for key in ("pivot", "shift"):
                if key in move:
                    move[key] = flip(move[key])
            if "turn" in move:
                move["turn"] = [move["turn"][0], -move["turn"][1], -move["turn"][2]]
            if "box" in move:
                move["box"] = [flip(q) for q in move["box"]]
            if "capsule" in move:
                a, b, radius = move["capsule"]
                move["capsule"] = [flip(a), flip(b), radius]
            if "island" in move:
                pieces = move["island"] if isinstance(move["island"], list) else [move["island"]]
                move["island"] = [model.twin(move["part"], k) for k in pieces]
            out["moves"].append(move)
    if "hide" in spec:
        out["hide"] = [[h[0], *(model.twin(h[0], k) for k in h[1:])] if isinstance(h, list) else h for h in spec["hide"]]
    return out


def resolve(config, model):
    """Every pose with what it takes from others, in order, and the frames."""
    given, poses = config["poses"], {}
    def get(name, seen=()):
        if name in seen:
            raise ValueError("pose %s comes from itself" % name)
        if name not in poses:
            spec = dict(given[name])
            if "from" in spec or "mirror" in spec:
                base = get(spec.pop("from", None) or spec["mirror"], (*seen, name))
                if spec.pop("mirror", None):
                    base = mirrored(model, base)
                merged = {**base, **spec}
                for key in ("bends", "face"):
                    if key in base and key in spec:
                        merged[key] = {**base[key], **spec[key]}
                if "add" in spec:
                    merged["moves"] = list(merged.get("moves", ())) + merged.pop("add")
                spec = merged
            poses[name] = spec
        return poses[name]
    for name in given:
        get(name)
    poses = {name: poses[name] for name in given}
    frames = {}
    for key, value in config["frames"].items():
        value = {"pose": value} if isinstance(value, str) else dict(value)
        spec = poses[value["pose"]]
        frame = {"pose": value["pose"], **{k: value.get(k, spec.get(k, v)) for k, v in STAND.items()}}
        for piece in key.split(","):
            first, _, last = piece.partition("-")
            for i in range(int(first), int(last or first) + 1):
                frames[i] = frame
    return poses, frames


def pictures(model, config, poses):
    """Each part's texture strip, its UV mapping, its number of pictures and
    which one every pose shows."""
    images, maps, counts, shown = [], [], [], []
    tints, grids = config.get("tints", {}), config.get("grids", {})
    for index, (points, _, _, _, prim) in enumerate(model.parts):
        swatch = index in model.swatches
        art = model.swatches[index] if swatch else model.image(prim)
        if str(index) in tints:
            art = Image.merge("RGB", [band.point(lambda v, f=f: min(255, int(v * f)))
                                      for band, f in zip(art.split(), tints[str(index)])])
        for source, target, reach in config.get("recolour", {}).get(str(index), ()):
            art = recolour(art, source, target, reach)
        if index in config.get("bleed", ()):
            art = bleed(art, points, model.parts[index][1])
        coat = [d for d in config.get("coat", ()) if d["part"] == index]
        if coat:
            art = C.draw_on(art, coat)
        nu = nv = 1
        us = [p[1][0] for p in points] or [0]
        vs = [p[1][1] for p in points] or [0]
        if str(index) in grids:
            cols, rows = grids[str(index)]
            mid = lambda a: sorted(x % 1 for x in a)[len(a) // 2]
            home = (int(mid(us) * cols), int(mid(vs) * rows))
            cw, ch = art.width // cols, art.height // rows
            base = lambda u, v, h=home, c=cols, r=rows: ((u % 1) * c - h[0], (v % 1) * r - h[1])
        else:
            home = (0, 0)
            base = lambda u, v: (u, v)
            if not swatch:
                u0, v0 = math.floor(min(us) + 1e-4), math.floor(min(vs) + 1e-4)
                nu = max(1, min(3, math.ceil(max(us) - 1e-4) - u0))
                nv = max(1, min(3, math.ceil(max(vs) - 1e-4) - v0))
                limit = config.get("texture", C.MAX_TEXTURE) // (1 if index == 0 else 2) // max(nu, nv)
                if max(art.size) > limit:
                    k = limit / max(art.size)
                    art = art.resize((max(4, round(art.width * k)), max(4, round(art.height * k))), Image.LANCZOS)
                base = lambda u, v, u0=u0, v0=v0, nu=nu, nv=nv: ((u - u0) / nu, (v - v0) / nv)
        strip, which = {}, []
        for spec in poses.values():
            cell = tuple(spec.get("face", {}).get(str(index), home))
            shapes = [d for d in spec.get("draw", ()) if d["part"] == index]
            key = json.dumps([cell, shapes])
            if key not in strip:
                picture = art
                if str(index) in grids:
                    c, r = cell
                    picture = art.crop((c * cw, r * ch, (c + 1) * cw, (r + 1) * ch))
                if shapes:
                    picture = C.draw_on(picture, shapes)
                tiled = Image.new("RGB", (picture.width * nu, picture.height * nv))
                for i in range(nu * nv):
                    tiled.paste(picture, (i % nu * picture.width, i // nu * picture.height))
                strip[key] = (len(strip), tiled)
            which.append(strip[key][0])
        # Side by side, each with its own border: mipmaps must not mix two faces.
        count, (w, h) = len(strip), next(iter(strip.values()))[1].size
        pad = C.PAD if count > 1 else 0
        sheet = Image.new("RGB", (count * (w + 2 * pad), h))
        for i, picture in strip.values():
            sheet.paste(picture.resize((w + 2 * pad, h)), (i * (w + 2 * pad), 0))
            sheet.paste(picture, (i * (w + 2 * pad) + pad, 0))
        images.append(sheet)
        if count > 1:
            maps.append(lambda u, v, base=base, w=w, pad=pad, n=count:
                        ((pad + min(1, max(0, base(u, v)[0])) * w) / (n * (w + 2 * pad)), base(u, v)[1]))
        else:
            maps.append(base)
        counts.append(count)
        shown.append(which)
    return images, maps, counts, shown


def bleed(art, points, triangles):
    """The colours under the triangles spread over what none of them covers."""
    w, h = art.size
    under = Image.new("L", art.size, 0)
    pen = ImageDraw.Draw(under)
    for k in range(0, len(triangles), 3):
        pen.polygon([(points[i][1][0] % 1 * w, points[i][1][1] % 1 * h) for i in triangles[k:k + 3]], fill=255)
    # (Its edge is already mixed with the empty colour.)
    known = np.asarray(under.filter(ImageFilter.MinFilter(5))) > 0
    colour = np.where(known[..., None], np.asarray(art.convert("RGB"), "f4"), 0)
    for _ in range(64):
        near = [(np.roll(known, step, axis), np.roll(colour, step, axis)) for axis in (0, 1) for step in (1, -1)]
        count = sum(k.astype("f4") for k, _ in near)
        new = ~known & (count > 0)
        colour[new] = sum(c for _, c in near)[new] / count[new][:, None]
        known = known | new
        if known.all():
            break
    return Image.fromarray(colour.round().astype("u1"))


def recolour(art, source, target, reach):
    """A colour of a picture for another, its shades with it: what a tint would
    also do to the rest."""
    def change(p):
        light = max(p) / max(1, max(source))  # compare at the same brightness
        near = 1 - math.dist(p, [c * light for c in source]) / (reach * max(light, .3))
        w = min(1, max(0, near * 2))
        return tuple(min(255, round(c + (t * light - c) * w)) for c, t in zip(p, target))
    known = {}
    out = art.convert("RGB")
    out.putdata([known.get(p) or known.setdefault(p, change(p)) for p in out.getdata()])
    return out


def stand(frame, p, middle):
    """A point of a pose as a frame shows it (src/nx_boss.h does the same)."""
    x, y, z = p
    c, s = math.cos(frame["yaw"]), math.sin(frame["yaw"])
    x, z = x * c + z * s, z * c - x * s
    y *= frame["flat"]
    c, s = math.cos(frame["tilt"]), math.sin(frame["tilt"])
    y, z = y * c + z * s, z * c - y * s
    c, s = math.cos(frame["roll"]), math.sin(frame["roll"])
    x, y = x * c - (y - middle) * s, middle + x * s + (y - middle) * c
    k = frame["scale"]
    return x * k, y * k, z * k


def build(name, glb, config):
    C.MAX_TRIANGLES = config.get("limit", 5000)
    model = Model(glb, set(config.get("skip", ())), config.get("cut", ()), config.get("paint"),
                  config.get("round", ()), config.get("triangles"), config.get("loose", ()), config.get("back"))
    for cuts in config.get("split", ()):
        model.split(**cuts)
    for part in config.get("extra", ()):
        model.add(**part)
    model.make_rig(config.get("rig", {}))
    if name == "kecleon":
        from kecleon_tail import Tail
        model.tail = Tail(model)
    poses, frames = resolve(config, model)
    names = list(poses)
    posed = [model.pose({k: v for k, v in spec.items() if k not in STAND}) for spec in poses.values()]
    images, maps, counts, shown = pictures(model, config, poses)
    atlas, rects = C.pack_texture(images)

    ref = names.index(config.get("ref", names[0]))
    drawn = lambda pose: [part[i] for part, source in model.solid(pose) for i in set(source[1])]
    body = [p[0] for p in drawn(posed[ref])]
    low, high = min(p[1] for p in body), max(p[1] for p in body)
    feet = [p for p in body if p[1] < low + .15 * (high - low)]
    cx = (min(p[0] for p in body) + max(p[0] for p in body)) / 2
    cz = (min(p[2] for p in feet) + max(p[2] for p in feet)) / 2
    middle = (high - low) / 2

    # As tall on the table camera's picture as the sprite.
    first = next((f for _, f in sorted(frames.items()) if f["pose"] == names[ref]), {**STAND, "pose": names[ref]})
    c, s = math.cos(C.PITCH), math.sin(C.PITCH)
    picture = []
    for x, y, z in body:
        x, y, z = stand({**first, "scale": 1}, (x - cx, y - low, z - cz), middle)
        picture.append(y * c - z * s)
    scale = config.get("size", 1) * config["tall"] / (max(picture) - min(picture))
    middle *= scale

    rows, shut = [], [set(spec.get("shut", ())) for spec in poses.values()]
    for k, pose in enumerate(posed):
        ground = min(p[0][1] for p in drawn(pose))
        out = []
        for index, part in enumerate(pose):
            x0, y0, w, h = rects[index]
            step = w / counts[index] / atlas.width * shown[index][k]
            flat = None
            if index in shut[k] and part:
                ys = [p[0][1] for p in part]
                flat = (min(ys) + max(ys)) / 2
            for (px, py, pz), uv, normal in part:
                if flat is not None:
                    py = flat + (py - flat) * .12
                u, v = maps[index](*uv)
                out.append(((px - cx) * scale, (py - ground) * scale, (pz - cz) * scale,
                            (x0 + min(max(u, 0), 1) * w) / atlas.width + step,
                            1 - (y0 + min(max(v, 0), 1) * h) / atlas.height, *normal))
        rows.append(out)
    triangles, offset = [], 0
    for points, indices, *_ in model.parts:
        triangles += [offset + i for i in indices]
        offset += len(points)

    # A frame's turns must not sink the feet: what they take below the ground.
    used, sunk = sorted(set(triangles)), {}
    for frame in frames.values():
        key = json.dumps(frame, sort_keys=True)
        if key not in sunk:
            points = rows[names.index(frame["pose"])]
            sunk[key] = -min(stand(frame, points[i][:3], middle)[1] for i in used)
    frames = {i: {**f, "ground": sunk[json.dumps(f, sort_keys=True)]} for i, f in frames.items()}
    return {"model": model, "names": names, "rows": rows, "triangles": triangles, "atlas": atlas, "frames": frames,
            "middle": middle, "scale": scale, "count": offset}


def bake(name, glb, config):
    """The entry: a NxBossModel's numbers (include/nx_boss_models.h), its
    vertices, frames, indices and picture."""
    made = build(name, glb, config)
    vertices = []
    for rows in made["rows"]:
        for x, y, z, u, v, nx, ny, nz in rows:
            p = [max(-32767, min(32767, round(c * UNIT))) for c in (x, y, z)]
            vertices.append(struct.pack("<4h2H4b", *p, 0, *(round(min(1, max(0, c)) * 65535) for c in (u, v)),
                                        *(round(c * 127) for c in (nx, ny, nz)), 0))
    triangles, frames = made["triangles"], made["frames"]
    five = lambda values: [float("%.5g" % v) for v in values]
    stands = []
    for i in range(max(frames) + 1):
        f = frames.get(i)
        stands.append(struct.pack("<2H8f", NO_POSE, 0, *[0] * 8) if f is None else struct.pack(
            "<2H8f", made["names"].index(f["pose"]), f["ease"],
            *five((f["yaw"], f["tilt"], f["roll"], f["slide"], f["lift"] + f["ground"], f["ahead"], f["scale"], f["flat"]))))
    shadow = config.get("shadow", [config["tall"] * .4, config["tall"] * .25])
    return b"".join((
        struct.pack("<6I8f", *made["atlas"].size, made["count"], len(triangles), len(made["rows"]), len(stands),
                    *five((*config["anchor"], made["middle"], *shadow, *config.get("tint", [1, 1, 1])))),
        *vertices, *stands, struct.pack("<%dI" % len(triangles), *triangles), C.rgb565(made["atlas"])))


if __name__ == "__main__":
    sys.stdout.buffer.write(bake(sys.argv[1], Path(sys.argv[2]), json.loads(Path(sys.argv[3]).read_text())))
