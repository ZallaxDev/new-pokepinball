"""Pack the supplied Ruby board models. Needs libdraco and Pillow.

    ruby_models.py --models OUT_DIR GLB... READ_MODEL   their entries of models.pack
    ruby_models.py --header LOTAD GULPIN NUZLEAF SPINNER > ruby_models.h
                                                        the effects' sheet, built in

An entry is the header of include/nx_table_models.h's NxSetModel, its
vertices, weights and indices; `sheet` is the picture they share. NAME.lite is
the one the Switch takes, where there is one.
"""
from io import BytesIO
import heapq
import json
import math
import os
from pathlib import Path
import struct
import subprocess
import sys

from PIL import Image, ImageDraw, ImageFilter

# The densest models come twice: whole, for a PC and Android (a phone shows
# them large enough to tell), and with this share of their triangles for the
# Switch, where it does not show at 720p nor at 1080p. Only those where it does
# not: Chinchou (three on the table) and Sharpedo, two thirds of all the
# triangles. Spoink's and Makuhita's faces did not survive it.
KEEP = .3
LIGHTER = ("Pond", "Sharpedo")
KINDS = ("Pond", "Lotad", "Gulpin", "Sharpedo", "Chikorita", "Makuhita", "Nuzleaf", "Pikachu", "Pichu", "Spoink",
         "Cyndaquil", "Zigzagoon", "Torchic", "Treecko", "Wailmer", "Poochyena", "Silcoon", "Cascoon")
# Where the renderer finds each one's parts (its names in src/nx_table.c).
MARKS = {"Pond": ("BODY", "STEMS"), "Nuzleaf": ("EYES", "IRIS"), "Pikachu": ("MOUTH", "EYES"),
         "Cyndaquil": ("FLAME_START", "BODY_INDICES"), "Torchic": ("EYES", "BEAK", "BODY_INDICES", "CLOSED_START"),
         "Treecko": ("EYES",), "Wailmer": ("EYES",), "Silcoon": ("EYES",)}
# The models' entries have nothing of the game's sprites in them: the paddle's
# badge is left blank on the sheet. It comes in the header, with Lotad's spray,
# Gulpin's gas and Nuzleaf's sweat drops, or, in the public build (ROM_IMPORT=1),
# not there either: they are made from the player's ROM (src/nx_rom_texts.c, a
# port of what is done below: change both).
ROM_IMPORT = os.environ.get("ROM_IMPORT", "0") == "1"
# Expression sheets reduced to the cells an encounter uses, open eyes first:
# the sheet's columns and rows, then each cell's column and row.
EYE_CELLS = {"Silcoon": (4, 2, [(0, 1), (3, 1)]), "Cascoon": (4, 2, [(0, 1)])}


def decode(data, attrs, rig):
    keys = ["POSITION", "TEXCOORD_0", "NORMAL"]
    if rig:
        keys += ["JOINTS_0", "WEIGHTS_0"]
    result = subprocess.check_output([sys.argv[-1], *(str(attrs[k]) for k in keys)], input=data)
    rows = iter(result.splitlines())
    vertices = [tuple(map(float, next(rows).split())) for _ in range(int(next(rows)))]
    # Retain triangle order and expand only the vertices used by faces.
    used, indices = {}, []
    for row in rows:
        for i in map(int, row.split()):
            indices.append(used.setdefault(i, len(used)))
    points = [vertices[i] for i in used]
    return [(v[:3], v[3:5], v[5:8]) for v in points], indices, [v[8:] for v in points]


def simplify(points, indices, skins, keep, reach=None):
    """The mesh with about `keep` of its triangles (KEEP: the
    Switch and Android, where an actor is some 60 pixels tall and its
    triangles were smaller than a pixel).

    Edges are collapsed onto one of their ends, cheapest first by the
    quadric error; the vertices left keep their own texture coordinates,
    normals and skin, and their order. Texture seams and open borders are
    only collapsed along themselves. reach: not if that takes a vertex further
    than this on its picture, for a mesh whose picture is in many pieces.
    """
    faces = [list(indices[i:i + 3]) for i in range(0, len(indices), 3)]
    target = max(240, int(len(faces) * keep))
    if keep >= 1 or len(faces) <= target:
        return points, indices, skins
    place, pid = {}, []
    for xyz, _, _ in points:
        pid.append(place.setdefault(tuple(round(c, 5) for c in xyz), len(place)))
    at = [None] * len(place)
    for v, p in enumerate(pid):
        at[p] = points[v][0]
    count = len(at)
    around = [set() for _ in range(count)]  # the faces at each position
    alive = [False] * len(faces)
    for f, face in enumerate(faces):
        if len({pid[v] for v in face}) == 3:
            alive[f] = True
            for v in face:
                around[pid[v]].add(f)
    left = sum(alive)

    def normal(a, b, c):
        ux, uy, uz = b[0] - a[0], b[1] - a[1], b[2] - a[2]
        vx, vy, vz = c[0] - a[0], c[1] - a[1], c[2] - a[2]
        return uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx

    def plane(n, point, weight):
        length = math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2])
        if length < 1e-12:
            return None
        a, b, c = n[0] / length, n[1] / length, n[2] / length
        d = -(a * point[0] + b * point[1] + c * point[2])
        return [weight * t for t in (a * a, a * b, a * c, a * d, b * b, b * c, b * d, c * c, c * d, d * d)]

    quadric = [[0.] * 10 for _ in range(count)]

    def add(p, q):
        if q is not None:
            row = quadric[p]
            for i in range(10):
                row[i] += q[i]

    edges = {}
    for f, face in enumerate(faces):
        if not alive[f]:
            continue
        a, b, c = (pid[v] for v in face)
        n = normal(at[a], at[b], at[c])
        area = math.sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]) / 2
        q = plane(n, at[a], area)
        for p in (a, b, c):
            add(p, q)
        for p, r in ((a, b), (b, c), (c, a)):
            edges.setdefault((min(p, r), max(p, r)), {})[frozenset((a, b, c))] = f
    # A wall along each open border keeps its outline. (Some models carry
    # every face twice, front and back: the same triangle counts once.)
    border = set()
    for (p, r), sides in edges.items():
        if len(sides) == 1:
            a, b, c = (pid[v] for v in faces[next(iter(sides.values()))])
            n = normal(at[a], at[b], at[c])
            edge = (at[r][0] - at[p][0], at[r][1] - at[p][1], at[r][2] - at[p][2])
            wall = (edge[1] * n[2] - edge[2] * n[1], edge[2] * n[0] - edge[0] * n[2], edge[0] * n[1] - edge[1] * n[0])
            q = plane(wall, at[p], 10 * sum(e * e for e in edge))
            add(p, q)
            add(r, q)
            border.update((p, r))

    def users(p):
        return {v for f in around[p] for v in faces[f] if pid[v] == p}

    def split(p):
        return len({(round(points[v][1][0], 4), round(points[v][1][1], 4)) for v in users(p)}) > 1

    seam = [split(p) or p in border for p in range(count)]

    def near(p):
        return {pid[v] for f in around[p] for v in faces[f]} - {p}

    def cost(p, r):
        q, (x, y, z) = [a + b for a, b in zip(quadric[p], quadric[r])], at[r]
        return (q[0] * x * x + 2 * q[1] * x * y + 2 * q[2] * x * z + 2 * q[3] * x + q[4] * y * y
                + 2 * q[5] * y * z + 2 * q[6] * y + q[7] * z * z + 2 * q[8] * z + q[9])

    stamp = [0] * count
    heap = []

    def offer(p):
        for r in near(p):
            for a, b in ((p, r), (r, p)):
                if not seam[a] or seam[b]:
                    heapq.heappush(heap, (cost(a, b), a, b, stamp[a], stamp[b]))

    for p in range(count):
        if around[p]:
            for r in near(p):
                if p < r:
                    for a, b in ((p, r), (r, p)):
                        if not seam[a] or seam[b]:
                            heap.append((cost(a, b), a, b, 0, 0))
    heapq.heapify(heap)
    while left > target and heap:
        _, p, r, sp, sr = heapq.heappop(heap)
        if stamp[p] != sp or stamp[r] != sr or not around[p] or not around[r]:
            continue
        shared = [f for f in around[p] if any(pid[v] == r for v in faces[f])]
        # Only where the surface stays a surface, and no face turns over.
        sides = len({frozenset(pid[v] for v in faces[f]) for f in shared})
        if len(near(p) & near(r)) > sides or (seam[p] and sides != (1 if p in border else 2)):
            continue
        moved, sound = {}, True
        for f in around[p]:
            face = faces[f]
            if f in shared:
                goal = next(v for v in face if pid[v] == r)
                moved.setdefault(next(v for v in face if pid[v] == p), goal)
                continue
            corners = [at[pid[v]] for v in face]
            after = [at[r] if pid[v] == p else at[pid[v]] for v in face]
            n0, n1 = normal(*corners), normal(*after)
            dot = n0[0] * n1[0] + n0[1] * n1[1] + n0[2] * n1[2]
            if dot <= .2 * math.sqrt(sum(c * c for c in n0) * sum(c * c for c in n1)) or dot <= 0:
                sound = False
                break
        if not sound:
            continue
        ends = users(r)
        if reach and any(math.dist(points[v][1], points[moved[v]][1]) > reach if v in moved else
                         min(math.dist(points[v][1], points[e][1]) for e in ends) > reach for v in users(p)):
            continue
        for v in users(p):
            if v not in moved:
                # On the far side of a seam: the end with the nearest texture coordinates.
                u = points[v][1]
                moved[v] = min(ends, key=lambda e: (points[e][1][0] - u[0]) ** 2 + (points[e][1][1] - u[1]) ** 2)
        for f in list(around[p]):
            face = faces[f]
            if f in shared:
                alive[f] = False
                left -= 1
                for v in face:
                    around[pid[v]].discard(f)
            else:
                faces[f] = [moved.get(v, v) if pid[v] == p else v for v in face]
                around[r].add(f)
        around[p] = set()
        add(r, quadric[p])
        seam[r] = seam[r] or seam[p]
        stamp[r] += 1
        stamp[p] += 1
        offer(r)
    kept, out = {}, []
    for f, face in enumerate(faces):
        if alive[f]:
            out.extend(face)
    for v in sorted(set(out)):
        kept[v] = len(kept)
    order = sorted(kept)
    return [points[v] for v in order], [kept[v] for v in out], [skins[v] for v in order]


def pose_weights(doc, skin):
    joints = doc["skins"][0]["joints"]
    weights = [0.] * 4
    for joint, weight in zip(skin[:4], skin[4:]):
        bone = doc["nodes"][joints[int(joint)]]["name"].split("_")[0]
        if bone.startswith(("Head", "LEar", "REar")):
            weights[0] += weight
        elif bone.endswith(("Arm", "Hand", "Shoulder")):
            weights[1] += weight
        elif bone.startswith("Tail"):
            weights[2] += weight
        elif bone.endswith(("Foot", "Toe", "Leg", "Thigh")):
            weights[3] += weight
    return weights


def arches(points, indices):
    """Keep the original textured bulbs and replace their stems with swept arches."""
    vertices, faces, remap = [], [], {}
    # Work in the frontal plane of the posed model, in GLB units.
    c, s = math.cos(math.radians(26)), math.sin(math.radians(26))

    def local(x, up, depth):
        return x, s * up - c * depth, c * up + s * depth

    for i, ((x, y, z), uv, (nx, ny, nz)) in enumerate(points):
        if y < -5 and z < 6.6:
            side = math.copysign(1, x)
            remap[i] = len(vertices)
            # Align the tapered neck with the descending end of the arch.
            pos = local(x - side * 2.05, 8.6 + (z - 4) * .81, 4 - (y + 7.7))
            vertices.append((pos, uv, local(nx, nz / .81, -ny)))
    for i in range(0, len(indices), 3):
        triangle = indices[i:i + 3]
        if all(v in remap for v in triangle):
            faces.extend(remap[v] for v in triangle)

    stems = len(vertices)
    rings, sides = 24, 10
    for side in (-1, 1):
        for j in range(rings + 1):
            t = j / rings
            # Cubic Bezier. The horizontal span near the crest gives the
            # arch a rounded top and a vertical tangent at the bulb's neck.
            u = 1 - t
            x = 3 * u * u * t * 1.65 + (3 * u * t * t + t**3) * 5.2
            up = u**3 * 5 + 3 * u * u * t * 12.4 + 3 * u * t * t * 13 + t**3 * 10.3
            dx = 3 * (u * u * 1.65 + 2 * u * t * 3.55)
            du = 3 * (u * u * 7.4 + 2 * u * t * .6 - t * t * 2.7)
            length = math.hypot(dx, du)
            base = len(vertices)
            for k in range(sides):
                a = math.tau * k / sides
                nx, nu = -du * math.cos(a) / length, dx * math.cos(a) / length
                nd = math.sin(a)
                pos = local(side * (x + .39 * nx), up + .39 * nu, 4 + .39 * nd)
                vertices.append((pos, (.07, .09), local(side * nx, nu, nd)))
                if j:
                    v, w = base + k, base + (k + 1) % sides
                    faces.extend((v - sides, w - sides, v, v, w - sides, w))
    return vertices, faces, stems


def discharge(phase):
    """Two hand-timed lightning paths, in pixels relative to the model's feet."""
    scale = 8
    mask = Image.new("L", (40 * scale, 40 * scale))
    draw = ImageDraw.Draw(mask)

    def bolt(path, width=5):
        draw.line([((x + 20) * scale, (32 - y) * scale) for x, y in path], 255, width)

    if phase == 0:
        bolt([(-10, 15), (-14, 20), (-11, 20), (-8, 25), (-6, 23), (-2, 26),
              (1, 24), (5, 25), (4, 23), (10, 24), (9, 21), (13, 19), (10, 15)])
        bolt([(-8, 25), (-10, 27), (-9, 28), (-13, 30)], 2)
        bolt([(5, 25), (8, 28), (11, 27)], 2)
    else:
        bolt([(-10, 15), (-12, 21), (-8, 20), (-9, 24), (-4, 23), (-1, 27),
              (2, 25), (3, 26), (7, 22), (11, 23), (10, 15)])
        bolt([(-4, 23), (-5, 28), (-3, 27), (-2, 30)], 2)
        bolt([(11, 23), (15, 23), (14, 25), (17, 26)], 2)
    for side in (-1, 1):
        def arc(points, width=4):
            bolt([(side * x, y) for x, y in points], width)
        shift = 2 if side == (-1, 1)[phase] else 0
        arc([(10, 15), (13 + shift, 13), (11, 12), (16, 8 + shift), (14, 8),
             (15, 4), (11, 5), (9, 1 + shift), (7, 2), (3, -1), (0, 0)])
        arc([(15, 4), (17, 3 + shift), (16, 1), (18, 0)], 2)
    # Premultiplied white core with a warm, softly additive corona.
    glow = mask.filter(ImageFilter.GaussianBlur(8))
    rim = mask.filter(ImageFilter.GaussianBlur(3))
    channels = [layer.resize((160, 160), Image.LANCZOS).tobytes() for layer in (mask, rim, glow)]
    for core, edge, halo in zip(*channels):
        r = min(255, core + 2 * edge + 2 * halo)
        g = min(255, core + 1.8 * edge + halo)
        b = min(255, core + .25 * edge)
        a = min(255, core + 1.2 * edge + .3 * halo)
        yield int(r) | int(g) << 8 | int(b) << 16 | int(a) << 24


def pikachu_pose(doc, view, time, lift):
    """Sample the supplied Impactrueno clip in mesh space, including facial decals."""
    def rows(index):
        a = doc["accessors"][index]
        width = {"SCALAR": 1, "VEC3": 3, "VEC4": 4, "MAT4": 16}[a["type"]]
        if "bufferView" not in a:
            return [(0.,) * width] * a["count"]
        data = view(a["bufferView"])
        start = a.get("byteOffset", 0)
        return list(struct.iter_unpack("<%df" % width, data[start:start + 4 * width * a["count"]]))

    def multiply(a, b):
        return tuple(sum(a[r + k*4] * b[c*4 + k] for k in range(4)) for c in range(4) for r in range(4))

    clip = next(anim for anim in doc["animations"] if anim["name"] == "Impactrueno")
    transforms = [dict(node) for node in doc["nodes"]]
    for channel in clip["channels"]:
        target = channel["target"]
        sampler = clip["samplers"][channel["sampler"]]
        times = rows(sampler["input"])
        values = rows(sampler["output"])
        i = max(0, sum(t <= time for t, in times) - 1)
        value = values[i]
        if i + 1 < len(times) and sampler["interpolation"] == "LINEAR":
            t = (time - times[i][0]) / (times[i+1][0] - times[i][0])
            end = values[i+1]
            if target["path"] == "rotation" and sum(a*b for a, b in zip(value, end)) < 0:
                end = [-v for v in end]
            value = [a + (b-a)*t for a, b in zip(value, end)]
        transforms[target["node"]][target["path"]] = value

    def visit(i, parent):
        node = transforms[i]
        q = node["rotation"]
        length = math.sqrt(sum(v*v for v in q))
        x, y, z, w = (v / length for v in q)
        local = (1-2*(y*y+z*z), 2*(x*y+w*z), 2*(x*z-w*y), 0,
                 2*(x*y-w*z), 1-2*(x*x+z*z), 2*(y*z+w*x), 0,
                 2*(x*z+w*y), 2*(y*z-w*x), 1-2*(x*x+y*y), 0,
                 *node["translation"], 1)
        scale = (*node["scale"], 1)
        world[i] = multiply(parent, [v*scale[k//4] for k, v in enumerate(local)])
        # Aim the head at the pitched camera about the actual neck joint.
        # The ears inherit the rotation and the feet stay on the ground.
        if node["name"].startswith("Head_"):
            c, s = math.cos(lift), math.sin(lift)
            tilt = (1, 0, 0, 0, 0, c, -s, 0, 0, s, c, 0, 0, 0, 0, 1)
            world[i] = multiply(tilt, world[i])[:12] + world[i][12:]
        for child in node.get("children", []):
            visit(child, world[i])

    skin = doc["skins"][0]
    world = {}
    visit(skin["joints"][0], (1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1))
    return [multiply(world[j], inv) for j, inv in zip(skin["joints"], rows(skin["inverseBindMatrices"]))]


def pikachu_vertices(doc, view, vertices, skins):
    poses = []
    # Two idle poses, release and wind-up. Remove the jump so the game
    # controls the height, and turn the model towards the table camera.
    for time, pitch, lift in ((3.8, .30, .39), (0., .34, .40), (1.3, .06, .16), (.25, .46, .49)):
        matrices = pikachu_pose(doc, view, time, lift)
        c, s = math.cos(pitch), math.sin(pitch)
        result = []
        for vertex, skin in zip(vertices, skins):
            joints = [(matrices[int(i)], w) for i, w in zip(skin[:4], skin[4:]) if w]
            total = sum(w for _, w in joints)
            m = [sum(w*a[i] for a, w in joints) / total for i in range(15)]

            def transform(x, y, z, point):
                u, v, h = (x*m[i] + y*m[i+4] + z*m[i+8] + point*m[i+12] for i in range(3))
                return u, s*v - c*h, c*v + s*h

            result.append((*transform(*vertex[:3], 1), *vertex[3:5], *transform(*vertex[5:], 0)))
        ground = min(row[1] for row in result)
        poses.append([(x, y - ground, *rest) for x, y, *rest in result])
    return poses


def treecko_stance(points, indices):
    """Move each foot as a unit, including toes that cross the centre line."""
    # The unrigged mesh has separate soles and UV seams. Group by triangle
    # connectivity below the knees and keep the tail out of the selection.
    links = {i: set() for i, ((x, y, z), _, _) in enumerate(points) if y < .9 and z > -.35}
    for start in range(0, len(indices), 3):
        triangle = indices[start:start + 3]
        for i in triangle:
            if i in links:
                links[i].update(j for j in triangle if j in links)
    while links:
        pending = [next(iter(links))]
        part = set(pending)
        while pending:
            neighbours = links.pop(pending.pop()) - part
            pending.extend(neighbours)
            part.update(neighbours)
        shift = math.copysign(.24, sum(points[i][0][0] for i in part))
        for i in part:
            (x, y, z), uv, normal = points[i]
            weight = min(1., (1.05 - y) / .64)
            points[i] = ((x + shift * weight, y, z), uv, normal)


def posed_joints(doc, view, bends):
    """Skin matrices for the rest pose with extra rotations about named joints.

    `bends` maps a joint name without its numeric suffix to a mesh-space axis
    and angle. Each rotation turns the joint about its own origin, and its
    children follow.
    """
    def multiply(a, b):
        return tuple(sum(a[r + k*4] * b[c*4 + k] for k in range(4)) for c in range(4) for r in range(4))

    def rotation(axis, angle):
        length = math.sqrt(sum(v*v for v in axis))
        x, y, z = (v / length for v in axis)
        c, s = math.cos(angle), math.sin(angle)
        t = 1 - c
        return (t*x*x + c, t*x*y + s*z, t*x*z - s*y, 0,
                t*x*y - s*z, t*y*y + c, t*y*z + s*x, 0,
                t*x*z + s*y, t*y*z - s*x, t*z*z + c, 0, 0, 0, 0, 1)

    def visit(i, parent):
        node = doc["nodes"][i]
        x, y, z, w = node.get("rotation", (0, 0, 0, 1))
        local = (1-2*(y*y+z*z), 2*(x*y+w*z), 2*(x*z-w*y), 0,
                 2*(x*y-w*z), 1-2*(x*x+z*z), 2*(y*z+w*x), 0,
                 2*(x*z+w*y), 2*(y*z-w*x), 1-2*(x*x+y*y), 0,
                 *node.get("translation", (0, 0, 0)), 1)
        scale = (*node.get("scale", (1, 1, 1)), 1)
        world[i] = multiply(parent, [v*scale[k//4] for k, v in enumerate(local)])
        bend = bends.get(node["name"].rsplit("_", 1)[0])
        if bend:
            world[i] = multiply(rotation(*bend), world[i])[:12] + world[i][12:]
        for child in node.get("children", []):
            visit(child, world[i])

    skin = doc["skins"][0]
    accessor = doc["accessors"][skin["inverseBindMatrices"]]
    data = view(accessor["bufferView"])[accessor.get("byteOffset", 0):]
    inverse = list(struct.iter_unpack("<16f", data[:64 * accessor["count"]]))
    world = {}
    visit(skin["joints"][0], (1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1))
    return [multiply(world[j], m) for j, m in zip(skin["joints"], inverse)]


def poochyena_vertices(doc, view, vertices, skins, eyes, closed):
    """Bake the idle and hit poses of the wild encounter from the GLB's rig.

    The idle pose lifts the face towards the table camera. The hit pose
    opens the jaw, folds the ears outwards, raises the tail and shuts the
    eyes. Both turn the tail towards the right, as on the sprite.
    """
    root = doc["nodes"][doc["skins"][0]["joints"][0]]["scale"][0]
    yaw = -.30
    cy, sy = math.cos(yaw), math.sin(yaw)
    poses = (
        ({"Head": ((1, 0, 0), -.30), "Neck": ((1, 0, 0), -.05), "Tail1": ((1, 0, 0), .15)}, 0),
        ({"Head": ((1, 0, 0), -.45), "Jaw": ((1, 0, 0), .90),
          "LEar": ((-.9, 0, -.7), 1), "REar": ((-.9, 0, .7), 1),
          "Tail1": ((1, 0, 0), .30), "Tail2": ((1, 0, 0), .12)}, closed),
    )
    rows = []
    for bends, shift in poses:
        matrices = posed_joints(doc, view, bends)
        result = []
        for i, (vertex, skin) in enumerate(zip(vertices, skins)):
            joints = [(matrices[int(j)], w) for j, w in zip(skin[:4], skin[4:]) if w]
            total = sum(w for _, w in joints)
            m = [sum(w*a[k] for a, w in joints) / total for k in range(16)]
            x, y, z = (sum(c * m[r + 4*k] for k, c in enumerate((*vertex[:3], 1))) / root for r in range(3))
            nx, ny, nz = (sum(c * m[r + 4*k] for k, c in enumerate(vertex[5:])) for r in range(3))
            length = math.sqrt(nx*nx + ny*ny + nz*nz) or 1
            u, v = vertex[3], vertex[4] - (shift if i >= eyes else 0)
            result.append((x*cy + z*sy, y, z*cy - x*sy, u, v,
                           (nx*cy + nz*sy) / length, ny / length, (nz*cy - nx*sy) / length))
        ground = min(row[1] for row in result)
        rows.append([(x, y - ground, *rest) for x, y, *rest in result])
    return rows


def poochyena_eyes(art):
    """The two expressions the encounter uses, joined across the wrap seam.

    The eye UVs run from 3/4 to 5/4 across the 4x4 expression sheet. The
    open eyes are on its last row and the closed lids on its second.
    """
    q = art.width // 4
    tile = Image.new("RGB", (2 * q, 2 * q))
    for row, top in ((3, 0), (1, q)):
        tile.paste(art.crop((3 * q, row * q, 4 * q, (row + 1) * q)), (0, top))
        tile.paste(art.crop((0, row * q, q, (row + 1) * q)), (q, top))
    return tile


def pack(path, name, atlas, slots, keep=1):
    """The entry of one model; its pictures go to their slots of the atlas."""
    data = path.read_bytes()
    size = struct.unpack_from("<I", data, 12)[0]
    doc = json.loads(data[20:20 + size])
    binary = data[28 + size:]

    def view(index):
        info = doc["bufferViews"][index]
        start = info.get("byteOffset", 0)
        return binary[start:start + info["byteLength"]]

    offset, triangles, weights, whole, marks = 0, [], [], [], {}
    baked = name in ("Pikachu", "Poochyena")
    bind_skins = []
    # Chikorita's other meshes are the extended vines, unused on this board.
    meshes = doc["meshes"][:1] if name == "Chikorita" else doc["meshes"]
    parts = [prim for mesh in meshes for prim in mesh["primitives"]]
    if len(parts) != len(slots):
        raise ValueError(f"{name}: expected {len(slots)} material groups")
    for part, prim in enumerate(parts):
        material = doc["materials"][prim["material"]]["pbrMetallicRoughness"]
        texture = doc["textures"][material["baseColorTexture"]["index"]]
        image = doc["images"][texture["extensions"]["EXT_texture_webp"]["source"]]
        art = Image.open(BytesIO(view(image["bufferView"])))
        # The iris decal sits over the whites. Flatten its transparent margin
        # before converting the atlas to opaque RGB565.
        if name in ("Chikorita", "Nuzleaf") and part == 3:
            white = Image.new("RGB", art.size, (255, 254, 245))
            white.paste(art, mask=art.getchannel("A"))
            art = white
        # Keep the nose and smile legible after the mouth shrinks to six pixels.
        if name == "Pikachu" and part == 0:
            mask = art.getchannel("R").point(lambda r: 255 if r < 100 else 0)
            mask = mask.filter(ImageFilter.MaxFilter(5))
            art.paste((50, 24, 21), mask=mask)
        # Gulpin's eyelids are a single thin stroke on a separate face sheet.
        # Thicken the dark line before mipmapping it down to a few pixels.
        if name == "Gulpin" and part == 1:
            art = art.convert("RGB")
            mask = art.getchannel("G").point(lambda g: 255 if g < 110 else 0)
            art.paste((27, 38, 42), mask=mask.filter(ImageFilter.MaxFilter(5)))
        if name == "Poochyena" and part == 1:
            art = poochyena_eyes(art)
        if name in EYE_CELLS and part == 1:
            # Keep the used cells at their own resolution, side by side.
            columns, rows, cells = EYE_CELLS[name]
            cw, ch = art.width // columns, art.height // rows
            tile = Image.new("RGB", (cw * len(cells), ch))
            for i, (col, row) in enumerate(cells):
                tile.paste(art.crop((col * cw, row * ch, (col + 1) * cw, (row + 1) * ch)), (i * cw, 0))
            art = tile
        x, y, w, h = slots[part]
        if name == "Wailmer" and part == 1:
            # Keep the tiny eyes legible when the face is mipmapped.
            pupils = art.getchannel("B").point(lambda b: 255 if b < 70 else 0)
            art.paste((18, 30, 48), mask=pupils.filter(ImageFilter.MaxFilter(5)))
        tile = art.resize((w, h), Image.LANCZOS)
        atlas.paste(tile, (x, y))
        if name == "Wailmer" and part == 0:
            # The face straddles the wrap seam. Pad both edges for mip filtering.
            atlas.paste(tile.crop((w - 8, 0, w, h)), (x - 8, y))
            atlas.paste(tile.crop((0, 0, 8, h)), (x + w, y))
        draco = prim["extensions"]["KHR_draco_mesh_compression"]
        rig = name in ("Pikachu", "Wailmer", "Poochyena") or (name == "Pichu" and part == 1) or (name == "Torchic" and part == 0)
        points, indices, skins = decode(view(draco["bufferView"]), draco["attributes"], rig)
        if keep < 1:
            points, indices, skins = simplify(points, indices, skins, keep)
        if baked:
            bind_skins.extend(skins)
        elif name == "Pichu":
            # Other primitives are the eyes, mouth and cheeks.
            weights.extend(pose_weights(doc, skin) if rig else [1, 0, 0, 0] for skin in skins)
        elif name == "Wailmer":
            # The eye patches follow the same head joint as the upper lip.
            bones = [doc["nodes"][j]["name"] for j in doc["skins"][0]["joints"]]
            groups = {"Head": 0, "Jaw": 1, "LArm": 2, "RArm": 2, "LHand": 3, "RHand": 3}
            for row in skins:
                influence = [0.] * 4
                for joint, weight in zip(row[:4], row[4:]):
                    group = groups.get(bones[int(joint)])
                    if group is not None:
                        influence[group] += weight
                weights.append(influence)
        elif name == "Torchic" and part == 0:
            # Rotate the comb with the skull, leaving the collar and feet in place.
            bones = [doc["nodes"][j]["name"] for j in doc["skins"][0]["joints"]]
            head = {i for i, bone in enumerate(bones) if bone in ("Head", "Jaw") or "Hair" in bone}
            influence = [sum(w for j, w in zip(row[:4], row[4:]) if int(j) in head) for row in skins]
            # Widen the stance at the hips without stretching individual toes.
            stride = [(.012 if bone.startswith("L") else -.012)
                      if "Toe" in bone or bone.endswith(("Foot", "Leg", "Thigh")) else 0
                      for bone in bones]
            for i, ((px, py, pz), uv, normal) in enumerate(points):
                row = skins[i]
                shift = sum(w * stride[int(j)] for j, w in zip(row[:4], row[4:]))
                points[i] = ((px + shift, py, pz), uv, normal)
        if name == "Treecko" and part == 0:
            treecko_stance(points, indices)
        if name == "Pond" and part == 1:
            points, indices, stems = arches(points, indices)
            marks["STEMS"] = offset + stems
        for xyz, (u, v), normal in points:
            if name in ("Chikorita", "Nuzleaf", "Pichu", "Cyndaquil", "Zigzagoon", "Torchic", "Wailmer"):
                # Convert Z-up, -Y forward into the side actors' Y-up, +Z forward.
                xyz = xyz[0], xyz[2], -xyz[1]
                normal = normal[0], normal[2], -normal[1]
            if name == "Treecko" and part == 1:
                # The last eye row extends slightly past the texture edge.
                v = min(v, 1 - .5 / h)
            if name == "Poochyena" and part == 1:
                # Map the eyes into the open half of the joined tile.
                u, v = (u - .75) % 1 * 2, (v % 1 - .75) * 2
            elif name in EYE_CELLS and part == 1:
                columns, rows, cells = EYE_CELLS[name]
                u, v = ((u % 1) * columns - cells[0][0]) / len(cells), (v % 1) * rows - cells[0][1]
            # Lotad uses repeating UVs, including negative V coordinates.
            elif name != "Wailmer" or part != 0:
                u %= 1
            values = (*xyz, (x + u * w) / atlas.width, 1 - (y + (v % 1) * h) / atlas.height, *normal)
            whole.append(values)
        triangles.extend(offset + index for index in indices)
        offset += len(points)
        if name == "Wailmer" and part == 0:
            marks["EYES"] = offset
        if name == "Poochyena" and part == 0:
            eyes = offset
        if name == "Silcoon" and part == 0:
            marks["EYES"] = offset
        if name == "Treecko" and part == 0:
            marks["EYES"] = offset
        if name == "Torchic":
            if part == 0:
                marks["EYES"] = offset
            elif part == 1:
                marks["BEAK"] = offset
                marks["BODY_INDICES"] = len(triangles)
            elif part == 2:
                marks["CLOSED_START"] = len(triangles)
        if name == "Cyndaquil" and part == 1:
            marks["FLAME_START"] = offset
            marks["BODY_INDICES"] = len(triangles)
        if name == "Pikachu" and part == 0:
            marks["MOUTH"] = offset
        if name == "Pikachu" and part == 3:
            marks["EYES"] = offset
        if name == "Nuzleaf" and part in (1, 2):
            marks["EYES" if part == 1 else "IRIS"] = offset
        if name == "Pond" and part == 0:
            marks["BODY"] = offset
    poses = [whole]
    if name == "Pikachu":
        poses = pikachu_vertices(doc, view, whole, bind_skins)
    if name == "Poochyena":
        # The closed lids are in the lower half of the eye tile.
        poses = poochyena_vertices(doc, view, whole, bind_skins, eyes, slots[1][3] / 2 / atlas.height)
    if name == "Torchic":
        weights = [[w] for w in influence]
    places = [marks[mark] for mark in MARKS.get(name, ())]
    width = len(weights[0]) if weights else 0
    return b"".join((
        struct.pack("<10I", offset, len(poses), len(triangles), width, len(weights), *places, *[0] * (5 - len(places))),
        floats((v for pose in poses for row in pose for v in row), 6), floats((v for row in weights for v in row), 5),
        struct.pack("<%dI" % len(triangles), *triangles)))


def floats(values, digits):
    values = [float("%.*f" % (digits, v)) for v in values]
    return struct.pack("<%df" % len(values), *values)


def models(out, sources):
    atlas = Image.new("RGB", (1024, 1024))
    sources = {Path(source).stem: Path(source) for source in sources}

    def pack_to(name, slots, source=None):
        for keep in (1, KEEP) if name in LIGHTER else (1,):
            entry = pack(sources[source or name.lower()], name, atlas, slots, keep)
            (out / (name.lower() + (".lite" if keep < 1 else "") + ".bin")).write_bytes(entry)

    pack_to("Pond", [(0, 0, 256, 256), (0, 256, 256, 256)], "chinchou")
    pack_to("Lotad", [(256, 0, 256, 256), (256, 256, 128, 256), (384, 256, 64, 256)])
    pack_to("Gulpin", [(0, 512, 128, 128), (0, 640, 128, 64)])
    pack_to("Sharpedo", [(128, 512, 384, 192)])
    pack_to("Chikorita", [
        (512, 128, 128, 128), (512, 0, 256, 128), (640, 128, 128, 128), (512, 256, 64, 64)])
    pack_to("Makuhita", [
        (512, 384, 256, 256), (512, 640, 256, 64), (512, 704, 256, 64)])
    pack_to("Nuzleaf", [
        (0, 768, 256, 128), (256, 768, 128, 128), (384, 768, 128, 128), (512, 768, 64, 64)])
    pack_to("Pikachu", [
        (768, 256, 64, 128), (832, 256, 64, 128), (832, 256, 64, 128),
        (768, 0, 256, 256), (896, 256, 64, 128)])
    pack_to("Pichu", [
        (768, 640, 64, 128), (768, 384, 256, 256), (832, 640, 128, 128), (960, 640, 64, 128)])
    pack_to("Spoink", [(768, 768, 128, 128), (896, 768, 128, 64)])
    pack_to("Cyndaquil", [
        (576, 768, 192, 128), (128, 704, 64, 64), (576, 256, 192, 128)])
    pack_to("Zigzagoon", [(448, 704, 64, 64), (0, 704, 128, 64)])
    # The two alternative beaks use the body material.
    body = (0, 896, 128, 128)
    pack_to("Torchic", [body, (128, 896, 128, 128), body, body])
    pack_to("Treecko", [(256, 896, 128, 128), (384, 896, 64, 128)])
    pack_to("Wailmer", [(456, 896, 256, 128), (720, 896, 128, 128)])
    pack_to("Poochyena", [(864, 896, 160, 128), (896, 832, 128, 64)])
    pack_to("Silcoon", [(448, 256, 64, 64), (448, 320, 64, 32)])
    pack_to("Cascoon", [(448, 384, 64, 64), (448, 352, 32, 32)])
    # Planar markings on the two hemispheres of the ramp prize.
    art = Image.new("RGB", (192, 64), "#edf7ff")
    pen = ImageDraw.Draw(art)
    pen.polygon([(32, 8), (51, 35), (41, 35), (41, 54), (23, 54),
                 (23, 35), (13, 35)], fill="#ef2319")
    pen.rectangle((64, 15, 127, 49), fill="#171937")
    for x, glyph in [(73, "010110010010111"), (89, "101101101101111"), (105, "111101111100100")]:
        for i, bit in enumerate(glyph):
            if bit == "1":
                u, v = x + i % 3 * 5, 20 + i // 3 * 5
                pen.rectangle((u, v, u+4, v+4), fill="#ffda38")
    pen.rectangle((128, 0, 191, 30), fill="#ef2319")
    pen.rectangle((128, 29, 191, 35), fill="#15152a")
    pen.ellipse((149, 21, 171, 43), fill="white", outline="#15152a", width=5)
    atlas.paste(art, (192, 704))
    # Each channel rounded to the nearest level (catch_models.rgb565).
    pixels = [((r * 31 + 127) // 255) << 11 | ((g * 63 + 127) // 255) << 5 | ((b * 31 + 127) // 255)
              for r, g, b in struct.iter_unpack("BBB", atlas.tobytes())]
    (out / "sheet.bin").write_bytes(struct.pack("<%dH" % len(pixels), *pixels))


def header(lotad, gulpin, nuzleaf, spinner):
    if not ROM_IMPORT:
        # Only the face artwork on the first paddle. The axle, edge and
        # reverse are geometry and turn with the charge counter.
        badge = Image.open(spinner).convert("RGB").crop((7, 7, 19, 22)).resize((64, 64), Image.NEAREST)
        pixels = [(r >> 3) << 11 | (g >> 2) << 5 | (b >> 3) for r, g, b in struct.iter_unpack("BBB", badge.tobytes())]
        print("static const uint16_t kRubyMonBadge[] = {")
        for start in range(0, len(pixels), 24):
            print(",".join(map(str, pixels[start:start + 24])) + ",")
        print("};")
    print("static const uint32_t kRubyMonFx[] = {")
    for phase in range(2):
        pixels = list(discharge(phase))
        for start in range(0, len(pixels), 16):
            print(",".join(map(str, pixels[start:start + 16])) + ",")
    if ROM_IMPORT:
        for _ in range(160 + 60 + 40):
            print("0," * 160)
        print("};")
        return
    # Preserve the original Lotad spray and ripple, without the leaf.
    sprite = Image.open(lotad)
    colours = {1: 0xffffd594, 4: 0xffd56241, 9: 0xffff8b62}
    for y in range(160):
        row = []
        for x in range(160):
            col = 15 - abs(x // 5 - 15)
            index = sprite.getpixel((col, 8 * 32 + y // 5)) if col >= 0 else 0
            row.append(colours.get(index, 0) if y // 5 < 8 or y // 5 >= 16 else 0)
        print(",".join(map(str, row)) + ",")
    # Four gas puffs in a 160x60 strip. Only indices 11 and 12 are gas.
    sprite = Image.open(gulpin)
    palette = sprite.getpalette()
    for y in range(60):
        row = []
        for x in range(160):
            frame = 2 + x // 40
            index = sprite.getpixel((16 + (x % 40) * 16 // 40, frame * 24 + y * 24 // 60))
            r, g, b = palette[3 * index:3 * index + 3]
            row.append((0xff000000 | b << 16 | g << 8 | r) if index in (11, 12) else 0)
        print(",".join(map(str, row)) + ",")
    # Four 16x16 crops of Nuzleaf's sweat drops. Exclude the white nose highlight.
    sprite = Image.open(nuzleaf)
    for y in range(40):
        row = []
        for x in range(160):
            frame = (8, 12, 13, 17)[x // 40]
            col = (x % 40) * 16 // 40 + (12 if frame == 17 else 0)
            index = sprite.getpixel((col, frame * 40 + y * 16 // 40))
            row.append(0xfff0f0f8 if index == 14 and (frame == 17 or col < 9) else 0)
        print(",".join(map(str, row)) + ",")
    print("};")


if __name__ == "__main__":
    if sys.argv[1] == "--models":
        models(Path(sys.argv[2]), sys.argv[3:-1])
    elif sys.argv[1] == "--header":
        header(*sys.argv[2:6])
    else:
        sys.exit(__doc__)
