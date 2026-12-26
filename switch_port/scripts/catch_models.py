"""Pack one wild encounter's 3D model for the catch mode.

    catch_models.py NAME GLB JSON READ_MODEL > ID.bin    its entry of models.pack
    catch_models.py --ids NAME...                        NAME:ID of each, for make

The GLB is the unchanged source model (switch_port/assets/catch). The JSON
holds what differs from the defaults below: the two poses, the eye cells,
the size, the foot and the tint, primitives to skip (by index in scene
order), UV rectangles to cut ([part, u0, v0, u1, v1]) and flat colours for
untextured parts ({"part": [r, g, b]}). Triangles over clear texels are
dropped; "back" keeps a part's whole, over what would show behind it: {"part":
an earlier part, whose picture it shares, or {"colour", "draw": shapes}}. An iris or a lid the source lays on the
eye as a see-through piece is painted on the eye instead: "iris": {its part:
the eye's, or [the eye's, lay_iris()'s next arguments]}. Each species becomes one entry with
its texture, both poses and the one halfway (mid_pose.py) baked in board
pixels (include/nx_catch_models.h).

Scale and placement start from the original catch sprite: the model's height
as seen from the table camera matches the sprite's, and its front edge lands
on the sprite's bottom row. Calibrated on Poochyena, Silcoon and Cascoon.
"""
from io import BytesIO
import json
import math
import os
from pathlib import Path
import re
import struct
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

sys.path.insert(0, str(Path(__file__).parent))
from mid_pose import halfway  # noqa: E402
from ruby_models import decode, simplify  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
PITCH = math.radians(42)  # the default desktop camera
MAX_TRIANGLES = int(os.environ.get("CATCH_MAX_TRIANGLES", "4000"))
SEAMS = None  # simplify()'s reach
MAX_TEXTURE = 512  # longest side of a body texture (the other parts' half)
PAD = 4  # replicated border around each texture region, for mipmaps
X, Y, Z = (1, 0, 0), (0, 1, 0), (0, 0, 1)

# Rigged models: rotations about joints, in mesh axes (Y up, +Z forward),
# by joint_name. Joints a model lacks are skipped. arms lowers arms held
# out level. Rigid poses (every model) are a tilt about X, positive
# turning the face up towards the camera, a roll about Z and a yaw about Y.
DEFAULTS = {
    "idle": {"bends": {"Head": [X, -.22]}, "tilt": .10, "arms": 1.0},
    "hit": {"bends": {"Head": [X, .18], "Jaw": [X, .45], "Waist": [X, -.12]},
            "tilt": .22, "roll": .16, "arms": -.35},
}
# Models without a skeleton flinch as a whole.
RIGID = {"idle": {"tilt": .10}, "hit": {"tilt": .30, "roll": .26, "squash": .10}}


# Catch sprites whose file names are spelt differently.
SPRITE_NAMES = {"taillow": "tailow", "feebas": "febas"}


def species_id(name):
    text = (ROOT / "include/constants/species.h").read_text()
    match = re.search(r"#define SPECIES_%s\s+(\d+)" % re.escape(name.upper()), text)
    if not match:
        raise ValueError(f"no SPECIES_{name.upper()}")
    return int(match.group(1))


def sprite_image(name, frame=0):
    """The original catch sprite: 48x48, palette index 0 clear."""
    name = SPRITE_NAMES.get(name, name)
    found = sorted((ROOT / "graphics/mon_catch_sprites").glob(f"catch_mon_*_{name}_{frame}.png"))
    if not found:
        raise ValueError(f"no catch sprite for {name}")
    return Image.open(found[0])


def sprite_box(name, frame=0):
    """Bounds of the original catch sprite."""
    return sprite_image(name, frame).point(lambda v: 255 if v else 0).getbbox()


def sprite_shade(name):
    """How the sprite's third palette scales its colours, per channel: the
    game puts it on while the ball starts taking the Pokémon in. (Each frame's
    PNG carries one of the three; every frame is drawn with the first.)"""
    art = sprite_image(name, 0)
    counts = [0] * 256
    for v in art.tobytes():
        counts[v] += 1
    sums = []
    for palette in (art.getpalette(), sprite_image(name, 2).getpalette()):
        sums.append([sum(counts[i] * palette[3 * i + c] for i in range(1, 16)) for c in range(3)])
    return [min(1.3, max(.3, h / max(1, r))) for r, h in zip(*sums)]


def multiply(a, b):
    return tuple(sum(a[r + k*4] * b[c*4 + k] for k in range(4)) for c in range(4) for r in range(4))


def node_matrix(node):
    if "matrix" in node:
        return tuple(node["matrix"])
    x, y, z, w = node.get("rotation", (0, 0, 0, 1))
    sx, sy, sz = node.get("scale", (1, 1, 1))
    tx, ty, tz = node.get("translation", (0, 0, 0))
    return ((1-2*(y*y+z*z))*sx, 2*(x*y+w*z)*sx, 2*(x*z-w*y)*sx, 0,
            2*(x*y-w*z)*sy, (1-2*(x*x+z*z))*sy, 2*(y*z+w*x)*sy, 0,
            2*(x*z+w*y)*sz, 2*(y*z-w*x)*sz, (1-2*(x*x+y*y))*sz, 0, tx, ty, tz, 1)


def transform(m, p, w):
    return tuple(sum(c * m[r + 4*k] for k, c in enumerate((*p, w))) for r in range(3))


def axis_angle(axis, angle):
    length = math.sqrt(sum(v*v for v in axis))
    x, y, z = (v / length for v in axis)
    c, s = math.cos(angle), math.sin(angle)
    t = 1 - c
    return (t*x*x + c, t*x*y + s*z, t*x*z - s*y, 0, t*x*y - s*z, t*y*y + c, t*y*z + s*x, 0,
            t*x*z + s*y, t*y*z - s*x, t*z*z + c, 0, 0, 0, 0, 1)


def euler(angles):
    """Row-major 3x3 of turns in degrees about X, then Y, then Z."""
    (a, b, c) = (math.radians(v) for v in angles)
    ca, sa, cb, sb, cc, sc = math.cos(a), math.sin(a), math.cos(b), math.sin(b), math.cos(c), math.sin(c)
    return ((cc*cb, cc*sb*sa - sc*ca, cc*sb*ca + sc*sa),
            (sc*cb, sc*sb*sa + cc*ca, sc*sb*ca - cc*sa),
            (-sb, cb*sa, cb*ca))


def bend_of(value):
    """A joint's turn as (axis, radians): either [[x, y, z], radians] or
    [x, y, z], degrees about the mesh's axes. {"aim": [x, y, z]} (point the
    bone that way, whatever its parents do) stays for posed_joints."""
    if isinstance(value, dict):
        return value
    if isinstance(value[0], (list, tuple)):
        return tuple(value[0]), value[1]
    r = euler(value)
    angle = math.acos(max(-1, min(1, (r[0][0] + r[1][1] + r[2][2] - 1) / 2)))
    axis = (r[2][1] - r[1][2], r[0][2] - r[2][0], r[1][0] - r[0][1])
    length = math.sqrt(sum(a * a for a in axis))
    if angle < 1e-6:
        return X, 0.0
    if length < 1e-6:  # half a turn: the axis is a column of r + 1
        k = max(range(3), key=lambda i: r[i][i])
        axis = [r[i][k] + (i == k) for i in range(3)]
        length = math.sqrt(sum(a * a for a in axis))
    return tuple(a / length for a in axis), angle


def joint_name(name):
    """A bone's name without its export decorations: "038 LArm", "LArm_12"
    and "L_UpperArm" are all LArm."""
    name = re.sub(r"^\d+\s*", "", name)
    name = re.sub(r"_\d+$", "", name).replace("_", "")
    return name.replace("UpperArm", "Arm").replace("Forearm", "ForeArm")


def posed_joints(doc, view, bends, arms=0):
    """Skinning matrices with mesh-space rotations about the named joints.
    Joints keep their ancestors' transforms (some skeletons hang from an
    armature node, or from several roots). arms lowers upper arms held out
    level (a T-pose) by that angle towards the body's sides."""
    skin = doc["skins"][0]
    scene = doc["scenes"][doc.get("scene", 0)]
    bends = dict(bends)
    if arms:
        # Find the level arms in the rest pose and turn each about the
        # forward axis, downwards on its own side.
        rest = {}
        def place(i, parent):
            rest[i] = multiply(parent, node_matrix(doc["nodes"][i]))
            for child in doc["nodes"][i].get("children", []):
                place(child, rest[i])
        for root in scene["nodes"]:
            place(root, (1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1))
        for j in skin["joints"]:
            node = doc["nodes"][j]
            if joint_name(node.get("name", "")) not in ("LArm", "RArm") or not node.get("children"):
                continue
            child = rest[node["children"][0]]
            dx, dy = child[12] - rest[j][12], child[13] - rest[j][13]
            if abs(dy) < .6 * abs(dx):
                bends[node["name"]] = ((0, 0, 1), -arms if dx > 0 else arms)
    world = {}
    def visit(i, parent):
        node = doc["nodes"][i]
        world[i] = multiply(parent, node_matrix(node))
        name = node.get("name", "")
        bend = bends.get(name) or bends.get(joint_name(name))
        turns = [bend] if bend else []
        size = bend.get("scale") if isinstance(bend, dict) else None
        if isinstance(bend, dict) and "aim" not in bend:
            bend = bend_of(bend.get("bend", [0, 0, 0]))
            turns = [bend] if bend else []
        if isinstance(bend, dict):
            # From the joint to its first child away from it (or the one named).
            turns = []
            for child in node.get("children", []):
                end = multiply(world[i], node_matrix(doc["nodes"][child]))
                way = tuple(end[12 + k] - world[i][12 + k] for k in range(3))
                label = doc["nodes"][child].get("name", "")
                if sum(c * c for c in way) > 1e-12 and bend.get("to", label) in (label, joint_name(label)):
                    way, goal = normalise(way), normalise(bend["aim"])
                    dot = sum(a * b for a, b in zip(way, goal))
                    axis = (way[1]*goal[2] - way[2]*goal[1], way[2]*goal[0] - way[0]*goal[2], way[0]*goal[1] - way[1]*goal[0])
                    if sum(a * a for a in axis) < 1e-12:
                        axis = (way[1], -way[0], 0) if abs(way[2]) < .9 else (0, way[2], -way[1])
                    turns = [(normalise(axis), math.acos(max(-1, min(1, dot)))),
                             (goal, math.radians(bend.get("twist", 0)))]
                    break
            else:
                raise ValueError("no child bone to aim %s by" % name)
        for turn in turns:
            # Rotate about the joint's own position.
            m = multiply(axis_angle(*turn), world[i])
            world[i] = m[:12] + world[i][12:]
        if size:
            # Larger or smaller from here on, along the mesh's axes.
            by = size if isinstance(size, list) else [size] * 3
            world[i] = tuple(v * by[k % 4] if k < 12 and k % 4 < 3 else v for k, v in enumerate(world[i]))
        for child in node.get("children", []):
            visit(child, world[i])
    for root in scene["nodes"]:
        visit(root, (1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1))
    if "inverseBindMatrices" in skin:
        accessor = doc["accessors"][skin["inverseBindMatrices"]]
        data = view(accessor["bufferView"])[accessor.get("byteOffset", 0):]
        inverse = list(struct.iter_unpack("<16f", data[:64 * accessor["count"]]))
    else:
        inverse = [(1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1)] * len(skin["joints"])
    return [multiply(world[j], m) for j, m in zip(skin["joints"], inverse)]


def normalise(n):
    length = math.sqrt(sum(c*c for c in n)) or 1
    return tuple(c / length for c in n)


def smooth_normals(points, indices):
    """Normals for a primitive without them, shared across UV seams."""
    key = lambda p: tuple(round(c, 4) for c in p[0])
    sums = {}
    for t in range(0, len(indices) - 2, 3):
        a, b, c = (points[i][0] for i in indices[t:t + 3])
        u = [b[k] - a[k] for k in range(3)]
        v = [c[k] - a[k] for k in range(3)]
        n = (u[1]*v[2] - u[2]*v[1], u[2]*v[0] - u[0]*v[2], u[0]*v[1] - u[1]*v[0])
        for i in indices[t:t + 3]:
            acc = sums.setdefault(key(points[i]), [0, 0, 0])
            for k in range(3):
                acc[k] += n[k]
    return [(p[0], p[1], normalise(sums.get(key(p), (0, 1, 0)))) for p in points]


class Model:
    def __init__(self, path, skip=(), cut=(), paint=None, round=(), limits=None, loose=(), back=None):
        self.loose = set(loose)  # parts that do not count for the size and the place (smoke)
        data = path.read_bytes()
        size = struct.unpack_from("<I", data, 12)[0]
        self.doc = json.loads(data[20:20 + size])
        self.binary = data[28 + size:]
        doc = self.doc
        # Every mesh node with its world matrix, in scene order.
        self.instances = []
        def visit(i, parent):
            node = doc["nodes"][i]
            world = multiply(parent, node_matrix(node))
            if "mesh" in node:
                self.instances.append((node, world))
            for child in node.get("children", []):
                visit(child, world)
        scene = doc["scenes"][doc.get("scene", 0)]
        for root in scene["nodes"]:
            visit(root, (1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1))
        self.parts = []  # (points, indices, skins, world or None, primitive)
        self.swatches = {}  # part: palette image of its vertex colours
        self.whole = {}  # id of a primitive: its picture over its "back"
        count = 0
        for node, world in self.instances:
            mesh = doc["meshes"][node["mesh"]]
            for prim in mesh["primitives"]:
                count += 1
                if prim.get("mode", 4) != 4 or count - 1 in skip:  # lines, points, parts the JSON drops
                    continue
                material = doc["materials"][prim["material"]].get("name", "") if "material" in prim else ""
                if "outline" in (material + (mesh.get("name") or "")).lower():
                    continue  # an inverted hull: the renderer draws its own outline
                rig = "skin" in node and "JOINTS_0" in prim["attributes"]
                points, indices, skins = self.read(prim, rig)
                if "COLOR_0" in prim["attributes"] and not self.textured(prim):
                    points = self.paint(len(self.parts), prim, points)
                elif str(count - 1) in (back or {}):
                    self.whole[id(prim)] = self.backed(prim, back[str(count - 1)])
                elif self.textured(prim):
                    indices = self.cut(prim, points, indices)
                # UV rectangles the JSON drops (wings that should stay folded).
                for part, u0, v0, u1, v1 in cut:
                    if part == count - 1:
                        indices = [i for t in range(0, len(indices) - 2, 3) for i in indices[t:t + 3]
                                   if not (u0 <= sum(points[j][1][0] for j in indices[t:t + 3]) / 3 % 1 <= u1
                                           and v0 <= sum(points[j][1][1] for j in indices[t:t + 3]) / 3 % 1 <= v1)]
                if paint and str(count - 1) in paint:
                    self.swatches[len(self.parts)] = Image.new("RGB", (8, 8), tuple(paint[str(count - 1)]))
                self.parts.append([points, indices, skins, None if rig else world, prim])
        for part in self.parts:
            if all(p[2] == (0, 0, 0) or not any(p[2]) for p in part[0]):
                part[0] = smooth_normals(part[0], part[1])
        # A part that would starve the others (Koffing's smoke) gets its own limit.
        for index, limit in (limits or {}).items():
            part = self.parts[int(index)]
            part[0], part[1], part[2] = simplify(part[0], part[1], part[2], min(1, 3 * limit / len(part[1])), SEAMS)
        solid = [p for k, p in enumerate(self.parts) if k not in self.loose]
        total = sum(len(p[1]) for p in solid) // 3
        if total > MAX_TRIANGLES:
            keep = MAX_TRIANGLES / total
            for part in solid:
                part[0], part[1], part[2] = simplify(part[0], part[1], part[2], keep, SEAMS)
        self.rigged = any(p[3] is None for p in self.parts)
        for index in round:
            self.discs(index)
        for index in range(len(self.parts)):
            self.face_outwards(index)

    def discs(self, index, sides=24):
        """Make a disc of each flat square in a part (eyes whose corners the
        original leaves clear). Only for parts without a skeleton."""
        points, indices = self.parts[index][:2]
        new, faces, seen = [], [], set()
        for t in range(0, len(indices) - 2, 3):
            a, b, c = indices[t:t + 3]
            (a, b, c) = ((points[i][0], points[i][1], points[i][2]) for i in (a, b, c))
            mix = lambda p, q: tuple((x + y) / 2 for x, y in zip(p, q))
            # The right angle is at the corner across from the longest side.
            far = lambda p, q: sum((x - y) ** 2 for x, y in zip(p[0], q[0]))
            corners = max(((a, b, c), (b, c, a), (c, a, b)), key=lambda v: far(v[1], v[2]))
            o, (p, q, r) = mix(corners[1][0], corners[2][0]), corners
            key = tuple(f"{v:.3f}" for v in (*o, *(math.copysign(v * v, v) for v in a[2])))
            if key in seen:
                continue
            seen.add(key)
            uv, first = mix(q[1], r[1]), len(new)
            new.append((o, uv, a[2]))
            for k in range(sides):
                # Half the two sides that meet at the corner are the axes.
                x, y = (f(2 * math.pi * k / sides) / 2 for f in (math.cos, math.sin))
                new.append((tuple(o[i] + (q[0][i] - p[0][i]) * x + (r[0][i] - p[0][i]) * y for i in range(3)),
                            tuple(uv[i] + (q[1][i] - p[1][i]) * x + (r[1][i] - p[1][i]) * y for i in range(2)), a[2]))
                faces += [first, first + 1 + k, first + 1 + (k + 1) % sides]
        self.parts[index][:3] = new, faces, [None] * len(new)

    def face_outwards(self, index):
        """Turn round the closed pieces a model has inside out (mirrored
        limbs): the outline would not show and the light would be behind."""
        points, indices = self.parts[index][:2]
        place = {}
        at = [place.setdefault(tuple(round(c, 5) for c in p[0]), i) for i, p in enumerate(points)]
        triangles = [indices[t:t + 3] for t in range(0, len(indices) - 2, 3)]
        for piece in self.islands(index):
            inside, volume, size, edges = set(piece), 0, 0, {}
            o = [sum(points[i][0][k] for i in piece) / len(piece) for k in range(3)]
            mine = [t for t in triangles if t[0] in inside]
            for t in mine:
                x, y, z = ([points[i][0][k] - o[k] for k in range(3)] for i in t)
                v = (x[0] * (y[1]*z[2] - y[2]*z[1]) + x[1] * (y[2]*z[0] - y[0]*z[2]) + x[2] * (y[0]*z[1] - y[1]*z[0]))
                volume, size = volume + v, size + abs(v)
                for a, b in ((0, 1), (1, 2), (2, 0)):
                    edge = tuple(sorted((at[t[a]], at[t[b]])))
                    edges[edge] = edges.get(edge, 0) + 1
            world = self.parts[index][3]
            if world:  # a mirrored node turns the piece over as well
                a, b, c = world[:3], world[4:7], world[8:11]
                if a[0]*(b[1]*c[2] - b[2]*c[1]) + a[1]*(b[2]*c[0] - b[0]*c[2]) + a[2]*(b[0]*c[1] - b[1]*c[0]) < 0:
                    volume = -volume
            closed = sum(n == 2 for n in edges.values()) > .9 * len(edges)
            if not closed or volume > -.8 * size:
                continue
            for t in range(0, len(indices) - 2, 3):
                if indices[t] in inside:
                    indices[t + 1], indices[t + 2] = indices[t + 2], indices[t + 1]
            for i in piece:
                points[i] = (points[i][0], points[i][1], tuple(-c for c in points[i][2]), *points[i][3:])
            self.turned = getattr(self, "turned", []) + [(index, len(piece))]

    def textured(self, prim):
        material = self.doc["materials"][prim["material"]] if "material" in prim else {}
        return "baseColorTexture" in material.get("pbrMetallicRoughness", {})

    def paint(self, part, prim, points):
        """Vertex colours as a palette: each vertex samples its colour's cell."""
        draco = prim.get("extensions", {}).get("KHR_draco_mesh_compression")
        if draco:
            ids = {k: draco["attributes"].get(k, -1) for k in ("POSITION", "TEXCOORD_0", "NORMAL")}
            ids.update(JOINTS_0=draco["attributes"]["COLOR_0"], WEIGHTS_0=-1)
            colours = [s[:3] for s in decode(self.view(draco["bufferView"]), ids, True)[2]]
        else:
            colours = [c[:3] for c in self.accessor(prim["attributes"]["COLOR_0"])]
        if len(colours) != len(points):
            return points
        # These exports store the colours as authored (sRGB).
        srgb = [tuple(min(255, int(255 * max(0, c) + .5)) >> 3 << 3 for c in rgb) for rgb in colours]
        palette = sorted(set(srgb))[:1024]
        side = math.ceil(math.sqrt(len(palette)))
        cell = 4
        image = Image.new("RGB", (side * cell, side * cell))
        where = {}
        for i, colour in enumerate(palette):
            x, y = i % side, i // side
            image.paste(colour, (x * cell, y * cell, (x + 1) * cell, (y + 1) * cell))
            where[colour] = ((x + .5) / side, (y + .5) / side)
        self.swatches[part] = image
        return [(p[0], where.get(c, (0, 0)), p[2]) for p, c in zip(points, srgb)]

    def backed(self, prim, back):
        """The picture of a see-through part over what shows behind it."""
        art = self.source(prim).convert("RGBA")
        if isinstance(back, int):
            under = self.image(self.parts[back][4]).resize(art.size, Image.LANCZOS)
        else:
            under = draw_on(Image.new("RGB", art.size, tuple(back["colour"])), back.get("draw", ()))
        under.paste(art, (0, 0), art)
        return under

    def cut(self, prim, points, indices):
        """Drop the triangles over clear texels: the renderer draws opaque
        meshes, and wing membranes or hair cards would show as stripes."""
        art = self.source(prim)
        if art.mode not in ("RGBA", "LA", "P"):
            return indices
        alpha = art.convert("RGBA").getchannel("A")
        if alpha.getextrema()[0] > 127:
            return indices
        w, h = alpha.size
        kept = []
        for t in range(0, len(indices) - 2, 3):
            tri = indices[t:t + 3]
            u = sum(points[i][1][0] for i in tri) / 3 % 1
            v = sum(points[i][1][1] for i in tri) / 3 % 1
            if alpha.getpixel((min(w - 1, int(u * w)), min(h - 1, int(v * h)))) >= 128:
                kept.extend(tri)
        return kept if kept else indices

    def source(self, prim):
        material = self.doc["materials"][prim["material"]]
        texture = self.doc["textures"][material["pbrMetallicRoughness"]["baseColorTexture"]["index"]]
        source = texture.get("extensions", {}).get("EXT_texture_webp", {}).get("source", texture.get("source"))
        return Image.open(BytesIO(self.view(self.doc["images"][source]["bufferView"])))

    def view(self, index):
        info = self.doc["bufferViews"][index]
        start = info.get("byteOffset", 0)
        return self.binary[start:start + info["byteLength"]]

    def accessor(self, index):
        a = self.doc["accessors"][index]
        width = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}[a["type"]]
        fmt = {5126: "f", 5123: "H", 5121: "B", 5125: "I"}[a["componentType"]]
        size = struct.calcsize(fmt)
        if "bufferView" not in a:  # all zeros, as glTF defines it
            return [(0,) * width] * a["count"]
        info = self.doc["bufferViews"][a["bufferView"]]
        stride = info.get("byteStride", size * width)
        data = self.view(a["bufferView"])
        start = a.get("byteOffset", 0)
        rows = []
        for i in range(a["count"]):
            row = struct.unpack_from("<%d%s" % (width, fmt), data, start + i * stride)
            if a.get("normalized") and fmt != "f":
                row = tuple(v / (255 if fmt == "B" else 65535) for v in row)
            rows.append(row)
        return rows

    def read(self, prim, rig):
        draco = prim.get("extensions", {}).get("KHR_draco_mesh_compression")
        keys = ["POSITION", "TEXCOORD_0", "NORMAL"] + (["JOINTS_0", "WEIGHTS_0"] if rig else [])
        if draco:
            attrs = {k: draco["attributes"].get(k, -1) for k in keys}
            return decode(self.view(draco["bufferView"]), attrs, rig)
        # Plain accessors (a few models are not Draco compressed).
        a = prim["attributes"]
        pos = self.accessor(a["POSITION"])
        uv = self.accessor(a["TEXCOORD_0"]) if "TEXCOORD_0" in a else [(0, 0)] * len(pos)
        nrm = self.accessor(a["NORMAL"]) if "NORMAL" in a else [(0, 1, 0)] * len(pos)
        skins = [()] * len(pos)
        if rig:
            skins = [j + w for j, w in zip(self.accessor(a["JOINTS_0"]), self.accessor(a["WEIGHTS_0"]))]
        indices = [i for row in self.accessor(prim["indices"]) for i in row] if "indices" in prim \
            else list(range(len(pos)))
        return [(p, t, n) for p, t, n in zip(pos, uv, nrm)], indices, skins

    def image(self, prim):
        """The primitive's base colour texture, or a swatch of its factor."""
        if id(prim) in self.whole:
            return self.whole[id(prim)]
        material = self.doc["materials"][prim["material"]] if "material" in prim else {}
        pbr = material.get("pbrMetallicRoughness", {})
        factor = pbr.get("baseColorFactor", [1, 1, 1, 1])
        if "baseColorTexture" not in pbr:
            colour = tuple(int(255 * min(1, max(0, c)) ** (1 / 2.2)) for c in factor[:3])
            return Image.new("RGB", (8, 8), colour)
        texture = self.doc["textures"][pbr["baseColorTexture"]["index"]]
        source = texture.get("extensions", {}).get("EXT_texture_webp", {}).get("source", texture.get("source"))
        art = Image.open(BytesIO(self.view(self.doc["images"][source]["bufferView"])))
        if art.mode in ("RGBA", "LA", "P"):
            # Flatten transparent decals over the factor's colour.
            art = art.convert("RGBA")
            under = Image.new("RGB", art.size, tuple(int(255 * c) for c in factor[:3]))
            under.paste(art, mask=art.getchannel("A"))
            art = under
        art = art.convert("RGB")
        if factor[:3] != [1, 1, 1]:
            art = Image.merge("RGB", [band.point(lambda v, f=f: int(v * f)) for band, f in zip(art.split(), factor)])
        return art

    def solid(self, posed):
        """Each posed part with its source, without the loose ones."""
        return [pair for k, pair in enumerate(zip(posed, self.parts)) if k not in self.loose]

    def rest(self):
        """The unposed model in rest units: the model's height is 1, x and z
        are centred, y starts at the ground. Returns the points of each part,
        the centre (x, ground, z) and the height."""
        if not hasattr(self, "_rest"):
            placed = self.skinned({})
            drawn = [part[i][0] for part, p in self.solid(placed) for i in set(p[1])]
            lo = [min(p[k] for p in drawn) for k in range(3)]
            hi = [max(p[k] for p in drawn) for k in range(3)]
            centre, size = ((lo[0] + hi[0]) / 2, lo[1], (lo[2] + hi[2]) / 2), hi[1] - lo[1]
            self._rest = ([[tuple((p[0][k] - centre[k]) / size for k in range(3)) for p in part] for part in placed],
                          centre, size)
        return self._rest

    def islands(self, index):
        """The loose pieces of a part (vertices joined by triangles or by
        position), as lists of vertices, the largest first."""
        self._islands = getattr(self, "_islands", {})
        if index not in self._islands:
            points, indices = self.parts[index][:2]
            parent = list(range(len(points)))
            def find(i):
                while parent[i] != i:
                    parent[i] = parent[parent[i]]
                    i = parent[i]
                return i
            seen = {}
            for i, p in enumerate(points):
                parent[find(i)] = find(seen.setdefault(tuple(round(c, 5) for c in p[0]), i))
            for t in range(0, len(indices) - 2, 3):
                a = find(indices[t])
                parent[find(indices[t + 1])] = a
                parent[find(indices[t + 2])] = find(a)
            groups = {}
            for i in set(indices):
                groups.setdefault(find(i), []).append(i)
            self._islands[index] = sorted((sorted(g) for g in groups.values()), key=lambda g: (-len(g), g[0]))
        return self._islands[index]

    def selection(self, move):
        """How much of a move each vertex takes: (part, vertex) -> 0..1."""
        rest, _, _ = self.rest()
        parts = move.get("part", range(len(self.parts)))
        soft = max(1e-6, move.get("soft", 0))
        out = {}
        for part in ([parts] if isinstance(parts, int) else parts):
            chosen = range(len(rest[part]))
            if "island" in move:
                wanted = move["island"] if isinstance(move["island"], list) else [move["island"]]
                chosen = [i for k in wanted for i in self.islands(part)[k]]
            if "only" in move:  # these vertices of the part
                listed = set(move["only"])
                chosen = [i for i in chosen if i in listed]
            for i in chosen:
                p, far = rest[part][i], 0.0
                if "box" in move:
                    a, b = move["box"]
                    far = math.sqrt(sum(max(min(a[k], b[k]) - p[k], p[k] - max(a[k], b[k]), 0) ** 2 for k in range(3)))
                if "capsule" in move:
                    a, b, radius = move["capsule"]
                    d = [b[k] - a[k] for k in range(3)]
                    t = sum((p[k] - a[k]) * d[k] for k in range(3)) / (sum(c * c for c in d) or 1)
                    t = min(1, max(0, t))
                    near = math.sqrt(sum((p[k] - a[k] - t * d[k]) ** 2 for k in range(3)))
                    far = max(far, near - radius)
                w = 1 - max(0, far) / soft
                if w > 0:
                    out[part, i] = w * w * (3 - 2 * w) if w < 1 else 1.0
        return out

    def move(self, result, moves):
        """Turn, scale and shift pieces of the model ("moves"), in order."""
        _, centre, size = self.rest()
        both = []
        for move in moves:
            both.append(move)
            if move.get("mirror"):
                other = dict(move)
                flip = lambda p: [-p[0], *p[1:]]
                if "box" in move:
                    other["box"] = [flip(p) for p in move["box"]]
                if "capsule" in move:
                    a, b, radius = move["capsule"]
                    other["capsule"] = [flip(a), flip(b), radius]
                other["pivot"] = flip(move["pivot"])
                other["shift"] = flip(move.get("shift", (0, 0, 0)))
                x, y, z = move.get("turn", (0, 0, 0))
                other["turn"] = [x, -y, -z]
                both.append(other)
        for move in both:
            pivot = [centre[k] + move["pivot"][k] * size for k in range(3)]
            turn, shift = move.get("turn", (0, 0, 0)), move.get("shift", (0, 0, 0))
            scale = move.get("scale", 1)
            scale = scale if isinstance(scale, (list, tuple)) else [scale] * 3
            cached = {}
            for (part, i), w in self.selection(move).items():
                key = round(w, 2)
                if key not in cached:
                    cached[key] = euler([a * key for a in turn])
                r = cached[key]
                p, n = result[part][i][0], result[part][i][2]
                d = [(p[k] - pivot[k]) * (1 + (scale[k] - 1) * w) for k in range(3)]
                result[part][i][0] = tuple(pivot[k] + sum(r[k][j] * d[j] for j in range(3)) + shift[k] * size * w
                                           for k in range(3))
                result[part][i][2] = tuple(sum(r[k][j] * n[j] for j in range(3)) for k in range(3))

    def pose(self, spec):
        """World positions and normals of every part for one pose."""
        result = self.skinned(spec)
        if spec.get("moves"):
            self.move(result, spec["moves"])
        for hidden in spec.get("hide", ()):
            # A piece shrunk to a point: pupils over shut lids, smoke.
            part, *pieces = hidden if isinstance(hidden, list) else [hidden]
            for piece in pieces or range(len(self.islands(part))):
                island = self.islands(part)[piece]
                middle = [sum(result[part][i][0][k] for i in island) / len(island) for k in range(3)]
                for i in island:
                    result[part][i][0] = tuple(middle)
        return self.placed(result, spec)

    def skinned(self, spec):
        """Every part with its joints bent."""
        matrices = None
        if self.rigged:
            bends = {k: bend_of(v) for k, v in spec.get("bends", {}).items()}
            matrices = posed_joints(self.doc, self.view, bends, spec.get("arms", 0))
        result = []
        for points, indices, skins, world, prim in self.parts:
            out = []
            for i, (xyz, uv, normal) in enumerate(points):
                if world is None:
                    joints = [(matrices[int(j)], w) for j, w in zip(skins[i][:4], skins[i][4:]) if w]
                    total = sum(w for _, w in joints) or 1
                    m = [sum(w*a[k] for a, w in joints) / total for k in range(16)]
                else:
                    m = world
                out.append([transform(m, xyz, 1), uv, normalise(transform(m, normal, 0))])
            result.append(out)
        return result

    def placed(self, result, spec):
        # Rigid motion about the model's own centre, in the same order as the
        # renderer's Bend: yaw, tilt (pivot on the ground), then roll.
        ys = [p[0][1] for part, _ in self.solid(result) for p in part]
        low, high = min(ys), max(ys)
        span = max(abs(p[0][0]) for part in result for p in part)
        size = high - low
        def turn(a, b, pa, pb, angle):
            c, s = math.cos(angle), math.sin(angle)
            return pa + c*(a-pa) - s*(b-pb), pb + s*(a-pa) + c*(b-pb)
        for part in result:
            for p in part:
                (x, y, z), (nx, ny, nz) = p[0], p[2]
                if spec.get("yaw"):
                    z, x = turn(z, x, 0, 0, spec["yaw"])
                    nz, nx = turn(nz, nx, 0, 0, spec["yaw"])
                if spec.get("tilt"):
                    y, z = turn(y, z, low, 0, -spec["tilt"])
                    ny, nz = turn(ny, nz, 0, 0, -spec["tilt"])
                if spec.get("roll"):
                    x, y = turn(x, y, 0, low + size / 2, spec["roll"])
                    nx, ny = turn(nx, ny, 0, 0, spec["roll"])
                if spec.get("squash"):
                    y = low + (y - low) * (1 - spec["squash"])
                if spec.get("fold"):
                    # Fold what reaches past the body (wings, fins) in
                    # towards it, the tips dropping: [reach, amount, droop].
                    reach, amount, droop = (list(spec["fold"]) + [0, 0])[:3]
                    edge = reach * span
                    if abs(x) > edge:
                        out = abs(x) - edge
                        x = math.copysign(edge + out * (1 - amount), x)
                        y -= out * amount * droop
                        z -= out * amount * .3
                p[0], p[2] = (x, y, z), normalise((nx, ny, nz))
        return result


def faces(model, config):
    """The expression sheets in use: part -> (cols, rows, base cell, cells).
    A face part's UVs point at one cell (the base) of a grid of expressions;
    "face" picks the cell shown at rest and the one shown on the hit."""
    out = {}
    for entry in config.get("face", ()):
        points = model.parts[entry["part"]][0]
        cols, rows = entry["grid"]
        us = sorted(p[1][0] % 1 for p in points)
        vs = sorted(p[1][1] % 1 for p in points)
        base = (int(us[len(us) // 2] * cols), int(vs[len(vs) // 2] * rows))
        cells = [tuple(entry["idle"])]
        if tuple(entry["hit"]) != cells[0]:
            cells.append(tuple(entry["hit"]))
        out[entry["part"]] = (cols, rows, base, cells)
    return out


def draw_on(art, shapes):
    """Draw a part's expression on its picture (UV units, v downwards):
    closed lids, brows, a mouth the model's own texture lacks."""
    scale = 4  # drawn larger and reduced, for smooth edges
    big = art.resize((art.width * scale, art.height * scale), Image.BICUBIC)
    pen = ImageDraw.Draw(big)
    for shape in shapes:
        points = [(u * big.width, v * big.height) for u, v in shape["uv"]]
        colour = tuple(shape["colour"])
        width = max(1, round(shape.get("width", .01) * big.width))
        if shape["shape"] == "ellipse":
            (x0, y0), (x1, y1) = points
            pen.ellipse((min(x0, x1), min(y0, y1), max(x0, x1), max(y0, y1)), fill=colour)
        elif shape["shape"] == "polygon":
            pen.polygon(points, fill=colour)
        else:
            pen.line(points, fill=colour, width=width, joint="curve")
            for x, y in points:
                pen.ellipse((x - width / 2, y - width / 2, x + width / 2, y + width / 2), fill=colour)
    return big.resize(art.size, Image.LANCZOS)


def regions(model, config):
    """Each part's texture region: its image, its UV mapping and how many
    pictures the image holds side by side (2: rest and hit)."""
    sheets = faces(model, config)
    images, maps, cells_of = [], [], []
    tints = config.get("tints", {})
    for index, (points, _, _, _, prim) in enumerate(model.parts):
        shapes = [d for d in config.get("draw", ()) if d["part"] == index]
        swatch = index in model.swatches
        art = model.swatches[index] if swatch else model.image(prim)
        if str(index) in tints:
            art = Image.merge("RGB", [band.point(lambda v, f=f: min(255, int(v * f)))
                                      for band, f in zip(art.split(), tints[str(index)])])
        nu = nv = 1
        if index in sheets:
            cols, rows, (c0, r0), cells = sheets[index]
            cw, ch = art.width // cols, art.height // rows
            pictures = [art.crop((c * cw, r * ch, (c + 1) * cw, (r + 1) * ch)) for c, r in cells]
            base = lambda u, v, c0=c0, r0=r0, cols=cols, rows=rows: ((u % 1) * cols - c0, (v % 1) * rows - r0)
        else:
            pictures = [art]
            base = lambda u, v: (u, v)
            if not swatch:
                # Repeat the image over the UV range the part uses (some wrap).
                us = [p[1][0] for p in points] or [0]
                vs = [p[1][1] for p in points] or [0]
                u0, v0 = math.floor(min(us) + 1e-4), math.floor(min(vs) + 1e-4)
                nu = max(1, min(3, math.ceil(max(us) - 1e-4) - u0))
                nv = max(1, min(3, math.ceil(max(vs) - 1e-4) - v0))
                # The body keeps the most detail. A repeated image shares the budget.
                limit = config.get("texture", MAX_TEXTURE) // (1 if index == 0 else 2) // max(nu, nv)
                if max(art.size) > limit:
                    ratio = limit / max(art.size)
                    pictures = [art.resize((max(4, round(art.width * ratio)), max(4, round(art.height * ratio))),
                                           Image.LANCZOS)]
                base = lambda u, v, u0=u0, v0=v0, nu=nu, nv=nv: ((u - u0) / nu, (v - v0) / nv)
        if shapes:
            hit = [d for d in shapes if d.get("pose", "hit") != "idle"]
            idle = [d for d in shapes if d.get("pose", "hit") != "hit"]
            pictures = [draw_on(pictures[0], idle) if idle else pictures[0], draw_on(pictures[-1], hit) if hit else pictures[-1]]
        if nu > 1 or nv > 1:
            for k, art in enumerate(pictures):
                tiled = Image.new("RGB", (art.width * nu, art.height * nv))
                for i in range(nu):
                    for j in range(nv):
                        tiled.paste(art, (i * art.width, j * art.height))
                pictures[k] = tiled
        n = len(pictures)
        # The rest and hit pictures side by side; the hit shifts along them.
        strip = Image.new("RGB", (pictures[0].width * n, pictures[0].height))
        for i, art in enumerate(pictures):
            strip.paste(art, (i * art.width, 0))
        images.append(strip)
        maps.append((lambda u, v, base=base, n=n: (min(1, max(0, base(u, v)[0])) / n, base(u, v)[1])) if n > 1 else base)
        cells_of.append(n)
    return images, maps, cells_of


def lay_iris(model, points, images, maps, over, under, ground=None, reach=95, soft=None, dx=3, iris=None, cell=(0, 0)):
    """Paints an iris that lies over the white of an eye as a see-through
    piece (drawn solid, it would hide the lids with its clear margin and
    stick out of them) on the eye's own picture, and only inside the eye:
    on the colour ground, or what is most under it. Where the piece ends too
    soon, the iris goes on as its nearest triangle says. iris: its picture, if
    not the source's; cell: how far along it is the expression shown."""
    iris = iris or model.source(model.parts[over][4]).convert("RGBA")
    eye = images[under] = images[under].resize((images[under].width * dx, images[under].height * dx), Image.BICUBIC)
    # Told apart where no resizing has brightened the skin beside a lid.
    plain, w, h = eye.filter(ImageFilter.MedianFilter(9)), eye.width, eye.height
    sub = lambda a, b: [x - y for x, y in zip(a, b)]
    dot = lambda a, b: sum(x * y for x, y in zip(a, b))
    def faces(part):
        order = model.parts[part][1]
        return [[points[part][i] for i in order[t:t + 3]] for t in range(0, len(order), 3)]
    covers = []
    for tri in faces(over):
        a, b, c = (v[0] for v in tri)
        u, v = sub(b, a), sub(c, a)
        uu, uv, vv = dot(u, u), dot(u, v), dot(v, v)
        if uu * vv - uv * uv > 0:
            covers.append((a, u, v, uu, uv, vv, uu * vv - uv * uv, [p[1] for p in tri]))
    size, found = max(max(math.sqrt(c[3]), math.sqrt(c[5])) for c in covers), {}
    # How far from its first corner each can reach (s and t of 2.6 at most).
    reaches = [2.6 * (math.sqrt(c[3]) + math.sqrt(c[5])) + .4 * size for c in covers]
    for tri in faces(under):
        spots = [(x * w, y * h) for x, y in (maps[under](*v[1]) for v in tri)]
        (x0, y0), (x1, y1), (x2, y2) = spots
        area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
        if abs(area) < 1e-9:
            continue
        box = [(min(c), max(c)) for c in zip(*(v[0] for v in tri))]
        near = [c for c, far in zip(covers, reaches) if all(lo - far <= p <= hi + far for p, (lo, hi) in zip(c[0], box))]
        if not near:
            continue
        for y in range(max(0, int(min(s[1] for s in spots))), min(h, int(max(s[1] for s in spots)) + 1)):
            for x in range(max(0, int(min(s[0] for s in spots))), min(w, int(max(s[0] for s in spots)) + 1)):
                m = ((x + .5 - x0) * (y2 - y0) - (x2 - x0) * (y + .5 - y0)) / area
                n = ((x1 - x0) * (y + .5 - y0) - (x + .5 - x0) * (y1 - y0)) / area
                if m < 0 or n < 0 or m + n > 1:
                    continue
                spot = [p + (q - p) * m + (r - p) * n for p, q, r in zip(*(v[0] for v in tri))]
                best = None
                for a, u, v, uu, uv, vv, det, uvs in near:
                    d = sub(spot, a)
                    du, dv = dot(d, u), dot(d, v)
                    s, t = (du * vv - dv * uv) / det, (dv * uu - du * uv) / det
                    off = sub(d, [p * s + q * t for p, q in zip(u, v)])
                    out = max(0, -s, -t, s + t - 1)
                    if out < .8 and dot(off, off) < (size * .4) ** 2 and (best is None or out < best[0]):
                        tile = [math.floor(sum(c) / 3) for c in zip(*uvs)]
                        spot_uv = [p + (q - p) * s + (r - p) * t for p, q, r in zip(*uvs)]
                        if all(0 <= c - k < 1 for c, k in zip(spot_uv, tile)):
                            best = out, spot_uv
                if best is None:
                    continue
                # Between its four nearest texels.
                fx, fy = ((c + o) % 1 * s - .5 for c, o, s in zip(best[1], cell, iris.size))
                ix, iy = math.floor(fx), math.floor(fy)
                mix = [0, 0, 0, 0]
                for ox, oy, k in ((0, 0, (1 - fx + ix) * (1 - fy + iy)), (1, 0, (fx - ix) * (1 - fy + iy)),
                                  (0, 1, (1 - fx + ix) * (fy - iy)), (1, 1, (fx - ix) * (fy - iy))):
                    texel = iris.getpixel(((ix + ox) % iris.width, (iy + oy) % iris.height))
                    mix = [p + k * texel[3] * q for p, q in zip(mix, (*texel[:3], 1))]
                if mix[3] > 0:
                    found[x, y] = [c / mix[3] for c in mix[:3]], mix[3] / 255
    if ground is None:
        grounds = {}
        for at, (_, strong) in found.items():
            if strong > .8:
                colour = plain.getpixel(at)
                grounds.setdefault(tuple(c // 40 for c in colour), []).append(colour)
        ground = [sum(c) / len(c) for c in zip(*max(grounds.values(), key=len))]
    for at, (colour, strong) in found.items():
        here = plain.getpixel(at)
        strong *= min(1, max(0, (reach - math.dist(here, ground)) / (soft or reach / 2)))
        eye.putpixel(at, tuple(round(o + (c - o) * strong) for o, c in zip(here, colour)))


def lay_irises(model, config, specs, poses, images, maps, cells):
    """config["iris"]: lay_iris() for the rest and the hit, each on its own
    picture of the eye, and the parts laid no longer drawn."""
    sheets = faces(model, config)
    for over, under in config.get("iris", {}).items():
        over, (under, *look) = int(over), under if isinstance(under, list) else [under]
        hidden = [over in spec.get("hide", ()) for spec in specs]
        n = cells[under]
        if n == 1 and (any(hidden) or over in sheets):
            raise SystemExit("the eye under an iris that changes needs a picture for each pose")
        wide, strip, done = images[under].width // n, images[under], []
        for k in range(n):
            picture = {under: strip.crop((k * wide, 0, (k + 1) * wide, strip.height))}
            if hidden[k]:
                w, h = (3 * s for s in picture[under].size)
                done.append(picture[under].resize((w, h), Image.BICUBIC))
                continue
            art = model.source(model.parts[over][4]).convert("RGBA")
            shapes = [d for d in config.get("draw", ()) if d["part"] == over and d.get("pose", "hit") in ("both", ("idle", "hit")[k])]
            if shapes:
                drawn = draw_on(art.convert("RGB"), shapes)
                drawn.putalpha(art.getchannel("A"))
                art = drawn
            cell = (0, 0)
            if over in sheets:
                cols, rows, base, shown = sheets[over]
                cell = [(a - b) / s for a, b, s in zip(shown[min(k, len(shown) - 1)], base, (cols, rows))]
            at = {under: lambda u, v: (maps[under](u, v)[0] * n, maps[under](u, v)[1])}
            lay_iris(model, poses[k], picture, at, over, under, *look, iris=art, cell=cell)
            done.append(picture[under])
        images[under] = Image.new("RGB", (done[0].width * n, done[0].height))
        for k, picture in enumerate(done):
            images[under].paste(picture, (k * picture.width, 0))
        model.parts[over][1][:] = []


LARGEST = 4096  # an atlas side that every GPU the game runs on takes


def pack_texture(images):
    """Shelf-pack the regions with replicated borders; returns the atlas and
    each region's rectangle. The shelves widen while the atlas would be
    taller than LARGEST."""
    width = max(256, max(im.width for im in images) + 2 * PAD)
    width = (width + 3) // 4 * 4
    while True:
        atlas, rects = shelves(images, width)
        if atlas.height <= LARGEST or width >= LARGEST:
            break
        width = min(LARGEST, width * 2)
    if max(atlas.size) > LARGEST:
        sys.exit("catch_models.py: an atlas of %dx%d" % atlas.size)
    return atlas, rects


def shelves(images, width):
    order = sorted(range(len(images)), key=lambda i: -images[i].height)
    rects = [None] * len(images)
    x = y = shelf = 0
    for i in order:
        w, h = images[i].width + 2 * PAD, images[i].height + 2 * PAD
        if x + w > width:
            x, y, shelf = 0, y + shelf, 0
        rects[i] = (x + PAD, y + PAD, images[i].width, images[i].height)
        x += w
        shelf = max(shelf, h)
    height = (y + shelf + 3) // 4 * 4
    atlas = Image.new("RGB", (width, height))
    for im, (x, y, w, h) in zip(images, rects):
        padded = im.resize((w + 2 * PAD, h + 2 * PAD), Image.NEAREST)
        padded.paste(im, (PAD, PAD))
        # Replicate the edges outwards.
        padded.paste(im.crop((0, 0, w, 1)).resize((w, PAD)), (PAD, 0))
        padded.paste(im.crop((0, h - 1, w, h)).resize((w, PAD)), (PAD, h + PAD))
        side = padded.crop((PAD, 0, PAD + 1, h + 2 * PAD)).resize((PAD, h + 2 * PAD))
        padded.paste(side, (0, 0))
        side = padded.crop((PAD + w - 1, 0, PAD + w, h + 2 * PAD)).resize((PAD, h + 2 * PAD))
        padded.paste(side, (PAD + w, 0))
        atlas.paste(padded, (x - PAD, y - PAD))
    return atlas, rects


def build(name, glb, config):
    """The model as the game gets it: both poses' vertices in board pixels
    (x, y, z, u, v, normal), triangles, texture and placement."""
    model = Model(glb, set(config.get("skip", ())), config.get("cut", ()), config.get("paint"),
                  config.get("round", ()), config.get("triangles"), config.get("loose", ()), config.get("back"))
    config = dict(config)
    poses, places, specs = [], [], []
    for key in ("idle", "hit"):
        # Poses set by hand start from the model as it comes.
        spec = {} if config.get("posed") else dict((DEFAULTS if model.rigged else RIGID)[key])
        spec.update(config.get(key, {}))
        specs.append(spec)
        poses.append(model.pose(spec))
        places.append((spec.get("slide", 0), spec.get("lift", 0)))
    images, maps, cells = regions(model, config)
    lay_irises(model, config, specs, poses, images, maps, cells)
    atlas, rects = pack_texture(images)
    # The hit's expression: one cell along each face part's strip.
    hit_shift = {part: rects[part][2] / n / atlas.width for part, n in enumerate(cells) if n > 1}
    return {"cells": cells, **placed(model, config, poses, places, maps, atlas, rects, hit_shift, sprite_box(name))}


def placed(model, config, poses, places, maps, atlas, rects, hit_shift, box):
    """Both poses on the board, in the sprite's place and at its height."""
    # Eyes modelled as balls close on the hit: flattened to a dark line.
    shut = set(config.get("shut", ()))

    # Ground each pose and centre both on the idle pose's footprint.
    # Measure only what is drawn (cuts leave unused vertices behind).
    idle = [part[i] for part, model_part in model.solid(poses[0]) for i in set(model_part[1])]
    low = min(p[0][1] for p in idle)
    height = max(p[0][1] for p in idle) - low
    feet = [p for p in idle if p[0][1] < low + .15 * height]
    cx = (min(p[0][0] for p in idle) + max(p[0][0] for p in idle)) / 2
    cz = (min(p[0][2] for p in feet) + max(p[0][2] for p in feet)) / 2
    lift = config.get("lift", 0)  # board pixels above the floor (flyers)

    # Match the projected height to the sprite's.
    c, s = math.cos(PITCH), math.sin(PITCH)
    screen = [p[0][1] * c - p[0][2] * s for p in idle]
    # Wings, arms and fins spread wider than the sprite's may shrink it a little.
    xs = [p[0][0] for p in idle]
    tall = (box[3] - box[1]) / (max(screen) - min(screen))
    wide = config.get("spread", 1.25) * (box[2] - box[0]) / (max(xs) - min(xs))
    scale = config.get("size", 1) * max(.55 * tall, min(tall, wide))
    front = max((p[0][2] - cz) - .5 * (p[0][1] - low) for p in idle) * scale
    foot = box[3] - .7 - front + config.get("foot", 0)

    rows, triangles, offset = [[], []], [], 0
    for index, (points, indices, _, _, _) in enumerate(model.parts):
        x0, y0, w, h = rects[index]
        mapping = maps[index]
        for k, pose in enumerate(poses):
            ground = min(part[i][0][1] for part, model_part in model.solid(pose) for i in set(model_part[1]))
            middle = None
            if k == 1 and index in shut and pose[index]:
                ys = [p[0][1] for p in pose[index]]
                middle = (min(ys) + max(ys)) / 2
            for (px, py, pz), uv, normal in pose[index]:
                if middle is not None:
                    py = middle + (py - middle) * .12
                u, v = mapping(*uv)
                u = (x0 + min(max(u, 0), 1) * w) / atlas.width
                v = (y0 + min(max(v, 0), 1) * h) / atlas.height
                if k == 1:
                    u += hit_shift.get(index, 0)
                rows[k].append(((px - cx) * scale + places[k][0], (py - ground) * scale + lift + places[k][1],
                                (pz - cz) * scale,
                                u, 1 - v, *normal))
        triangles.extend(offset + i for i in indices)
        offset += len(points)

    return {"model": model, "rows": rows, "triangles": triangles, "atlas": atlas, "count": offset, "foot": foot,
            "maps": maps, "rects": rects, "box": box, "scale": scale, "tint": config.get("tint", [1, 1, 1])}


def rgb565(atlas):
    """The picture as RGB565, each channel rounded to the nearest level."""
    a = np.asarray(atlas.convert("RGB"), dtype=np.uint32)
    r, g, b = ((a[..., k] * m + 127) // 255 for k, m in ((0, 31), (1, 63), (2, 31)))
    return (r << 11 | g << 5 | b).astype("<u2").tobytes()


def bake(name, glb, config):
    return entry(build(name, glb, config), species_id(name), config.get("dim_tint") or sprite_shade(name))


def entry(made, number, dim_tint):
    """The entry: a NxCatchModel's numbers (include/nx_catch_models.h), its
    vertices, indices and picture."""
    rows, triangles, atlas, offset, foot = (made[k] for k in ("rows", "triangles", "atlas", "count", "foot"))
    tint = made["tint"]
    values = [float("%.5g" % v) for row in rows[0] + rows[1] + halfway(*rows, triangles) for v in row]
    return b"".join((
        struct.pack("<5I7f", number, *atlas.size, offset, len(triangles),
                    *(round(float(v), 3) for v in (foot, *tint, *dim_tint))),
        struct.pack("<%df" % len(values), *values), struct.pack("<%dI" % len(triangles), *triangles), rgb565(atlas)))


if __name__ == "__main__":
    if sys.argv[1] == "--ids":
        print(" ".join("%s:%d" % (name, species_id(name)) for name in sys.argv[2:]))
    else:
        name, glb, config = sys.argv[1], Path(sys.argv[2]), Path(sys.argv[3])
        sys.stdout.buffer.write(bake(name, glb, json.loads(config.read_text()) if config.exists() else {}))
