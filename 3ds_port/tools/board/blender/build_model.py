"""Rebuild Ruby's editable table in Blender, retaining the live indicators.

From 3ds_port, after generating build/ruby_scene.json with scripts/model.sh:

    blender -b tools/board/blender/ruby.blend -P tools/board/blender/build_model.py \
        -- build/ruby_scene.json build/ruby_review.blend

The collision footprint gives the cabinet and guides. Ramp stations pair
the painted edges across the lane, with heights sampled from the same
field as the port. scene.py exports the saved model collection.

Board space: x right, y down the table, z up (pixels); Blender has (x, -y, z).
Objects carry what scene.py's export reads: material slots (0 art top, 1
coloured, 2 ramp art, 3 live floor), a UV layer 'UV', corner colours 'Col'
and a 'kind' (guides, cabinet, ramps, other, mart, dome).
"""
import json
import math
import os
import sys

import bmesh
import bpy
import numpy as np
from mathutils import Vector
from mathutils.geometry import delaunay_2d_cdt

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
from gen_table import ruby_return_height  # noqa: E402
from shape import contours, distance, simplify  # noqa: E402

# Shorter near the camera so the front walls project to the height
# of the painted faces in BG1 and leave the outlanes visible.
# The GBA paints the elevated ball lane in board coordinates. A
# 32-pixel rise projects 14 pixels towards the back in the reference.
PROJECT = 14 / 32
CABINET_HEIGHT = 13.0
GUIDE_HIGH, GUIDE_LOW, LOW_FROM = 11.0, 7.5, 345
CHAMFER = 1.6
SLAB = ((-5.0, -22.0, 261.0, 465.0), (12.0, 12.0, 8.0, 8.0))
SLAB_BOTTOM = -12.0
# Colours: the GBA drawing's own (a piece's top its lit colour, its sides
# the colour the drawing gives its faces).
CABINET_WALL = (24, 57, 132)
GUIDE_TOP, GUIDE_SIDE = (33, 181, 239), (0, 99, 189)
SLING_TOP, SLING_SIDE = (239, 66, 99), (165, 16, 74)
SHOP_BASE, SHOP_DOOR = (214, 0, 0), (214, 82, 0)
# The ramps as the GBA draws them: orange is their floor, green their walls
# (top, inner face, outer face); the dark blue beside a green wall is its
# shadow, not a piece.
RAMP_PLATE, RAMP_SIDE = (255, 165, 8), (16, 90, 8)

D = {}


def load(scene_json):
    D.clear()
    D.update(json.load(open(scene_json)))
    D['L'] = D['length']
    D['clear'] = np.array(D['ball_clearance'], np.float32).reshape(D['L'], 256)


# ---------------------------------------------------------------- outlines

def signed_distance(mask):
    """Positive inside the mask, negative outside (pixels; zero on its edge)."""
    h, w = mask.shape
    inside = np.array(distance((~mask).ravel().tolist(), w, h)).reshape(h, w)
    outside = np.array(distance(mask.ravel().tolist(), w, h)).reshape(h, w)
    return np.where(mask, inside - 0.5, 0.5 - outside)


def smooth_closed(points, sigma, step=0.5):
    """A closed outline resampled evenly and smoothed along its length."""
    p = np.array(points, float)
    q = np.vstack([p, p[:1]])
    seg = np.hypot(*np.diff(q, axis=0).T)
    s = np.concatenate([[0], np.cumsum(seg)])
    n = max(8, int(s[-1] / step))
    t = np.arange(n) * s[-1] / n
    r = np.stack([np.interp(t, s, q[:, 0]), np.interp(t, s, q[:, 1])], 1)
    k = int(3 * sigma / step) + 1
    if 2 * k + 1 >= n:
        return r
    kernel = np.exp(-0.5 * (np.arange(-k, k + 1) * step / sigma) ** 2)
    kernel /= kernel.sum()
    wrapped = np.vstack([r[-k:], r, r[:k]])
    return np.stack([np.convolve(wrapped[:, j], kernel, 'valid') for j in (0, 1)], 1)


def reduce_closed(points, epsilon):
    """Douglas-Peucker on a closed outline (cut at its two farthest ends)."""
    p = [tuple(v) for v in points]
    j = max(range(len(p)), key=lambda i: math.hypot(p[i][0] - p[0][0], p[i][1] - p[0][1]))
    a = simplify(p[:j + 1], epsilon)
    b = simplify(p[j:] + p[:1], epsilon)
    return a[:-1] + b[:-1]


def area(points):
    return 0.5 * sum(x0 * y1 - x1 * y0 for (x0, y0), (x1, y1) in zip(points, points[1:] + points[:1]))


def inside(point, loop):
    x, y = point
    hit = False
    for (x0, y0), (x1, y1) in zip(loop, loop[1:] + loop[:1]):
        if (y0 > y) != (y1 > y) and x < x0 + (y - y0) * (x1 - x0) / (y1 - y0):
            hit = not hit
    return hit


def outlines(field, sigma=1.2, epsilon=0.22, pad=3, scale=1.0, smallest=6.0):
    """The closed zero lines of a field (positive: solid), smooth and reduced,
    in board pixels; scale: the field's cells per pixel."""
    h, w = field.shape
    big = np.full((h + 2 * pad, w + 2 * pad), -4.0, np.float32)
    big[pad:-pad, pad:-pad] = field
    out = []
    for line in contours(big.ravel().tolist(), w + 2 * pad, h + 2 * pad, 0.0):
        if len(line) < 8 or line[0] != line[-1]:
            continue
        loop = [((x - pad) / scale, (y - pad) / scale) for x, y in line[:-1]]
        if abs(area(loop)) < smallest:
            continue
        loop = reduce_closed(smooth_closed(loop, sigma), epsilon)
        if len(loop) >= 3:
            out.append(loop)
    return out


def offset_ring(loop, depth, solid):
    """The loop's points moved `depth` to the given side (solid(x, y) says
    how deep a point is in the piece: less depth where the piece is thin)."""
    n = len(loop)
    ccw = area(loop) > 0
    ring = []
    for i in range(n):
        (ax, ay), (bx, by), (cx, cy) = loop[i - 1], loop[i], loop[(i + 1) % n]
        e0 = np.array([bx - ax, by - ay]) / (math.hypot(bx - ax, by - ay) or 1)
        e1 = np.array([cx - bx, cy - by]) / (math.hypot(cx - bx, cy - by) or 1)
        n0, n1 = np.array([-e0[1], e0[0]]), np.array([-e1[1], e1[0]])
        m = n0 + n1
        m /= (np.linalg.norm(m) or 1)
        m *= min(2.0, 1 / max(0.3, float(m @ n0)))
        if not ccw:
            m = -m
        # (a loop with positive area in board space has its inside on +normal)
        q = None
        for sign in (1, -1):
            t = depth
            for _ in range(5):
                x, y = bx + sign * m[0] * t, by + sign * m[1] * t
                if solid(x, y) >= 0.55 * t:
                    q = (x, y)
                    break
                t *= 0.6
            if q:
                break
        ring.append(q or (bx, by))
    return ring


def solid_inside(loop, at):
    """Whether the loop's inside is solid (at: the field's sampler)."""
    votes = 0
    n = len(loop)
    for i in range(0, n, max(1, n // 12)):
        (ax, ay), (bx, by) = loop[i], loop[(i + 1) % n]
        mx, my = (ax + bx) / 2, (ay + by) / 2
        d = math.hypot(bx - ax, by - ay) or 1
        nx, ny = -(by - ay) / d, (bx - ax) / d
        for sign in (1, -1):
            q = (mx + sign * nx * 0.8, my + sign * ny * 0.8)
            if inside(q, loop):
                votes += 1 if at(*q) > 0 else -1
                break
    return votes > 0


def sampler(field, scale=1.0):
    h, w = field.shape

    def at(x, y):
        fx, fy = min(max(x * scale - 0.5, 0), w - 1.001), min(max(y * scale - 0.5, 0), h - 1.001)
        x0, y0 = int(fx), int(fy)
        tx, ty = fx - x0, fy - y0
        return float((field[y0, x0] * (1 - tx) + field[y0, x0 + 1] * tx) * (1 - ty)
                     + (field[y0 + 1, x0] * (1 - tx) + field[y0 + 1, x0 + 1] * tx) * ty)
    return at


# ------------------------------------------------------------------ meshes

def encoded(rgb):
    # BMesh byte attributes take sRGB, Mesh.color (used by the C exporter)
    # returns linear values. The hardware expects the original palette bytes.
    return tuple((12.92 * v if v <= .0031308 else 1.055 * v ** (1 / 2.4) - .055)
                 for v in (c / 255 for c in rgb)) + (1.,)


class Builder:
    """A mesh in the making: board coordinates in, Blender's out."""

    def __init__(self, name):
        self.name = name
        self.bm = bmesh.new()
        self.col = self.bm.loops.layers.color.new('Col')
        self.uv = self.bm.loops.layers.uv.new('UV')

    def vert(self, x, y, z):
        return self.bm.verts.new((x, -y, z))

    def face(self, verts, rgb, material=1, smooth=False, textured=False):
        """Verts wound counter-clockwise seen from outside, in board space
        (which mirrors y: reversed here)."""
        try:
            f = self.bm.faces.new(verts[::-1])
        except ValueError:
            return None
        f.material_index = material
        f.smooth = smooth
        for loop in f.loops:
            loop[self.col] = (1, 1, 1, 1) if textured else encoded(rgb)
            loop[self.uv].uv = (loop.vert.co.x / 256, 1 + loop.vert.co.y / 512) if textured else (0, 0)
        return f

    def strip(self, low, high, rgb, flip=False, **kw):
        """Quads between two closed rings of the same length. The rings run
        counter-clockwise in board space seen from above (y down: clockwise
        on screen is positive area) with the outside on their right."""
        n = len(low)
        for i in range(n):
            j = (i + 1) % n
            quad = [low[i], low[j], high[j], high[i]]
            self.face(quad[::-1] if flip else quad, rgb, **kw)

    def cap(self, rings, z, rgb, heights=None, constraints=(), paint=None, **kw):
        """The flat (or, with heights per ring, sloped) top between an outer
        ring and holes: a constrained triangulation. rings: lists of
        (x, y, vert); constraints: extra edges ((x, y), (x, y)); paint(cx,
        cy) -> face arguments by triangle."""
        coords, edges, verts = [], [], []
        for ring in rings:
            base = len(coords)
            for i, (x, y, v) in enumerate(ring):
                coords.append(Vector((x, y)))
                verts.append(v)
                edges.append((base + i, base + (i + 1) % len(ring)))
        for a, b in constraints:
            base = len(coords)
            coords += [Vector(a), Vector(b)]
            verts += [None, None]
            edges.append((base, base + 1))
        out_coords, _, out_faces, orig, _, _ = delaunay_2d_cdt(coords, edges, [], 0, 1e-4)
        loops = [[(x, y) for x, y, _ in ring] for ring in rings]
        made = {}

        def vertex(i):
            if i not in made:
                src = [verts[k] for k in orig[i] if verts[k] is not None]
                made[i] = src[0] if src else self.vert(out_coords[i].x, out_coords[i].y,
                                                       heights(out_coords[i].x, out_coords[i].y) if heights else z)
            return made[i]

        for tri in out_faces:
            cx = sum(out_coords[i].x for i in tri) / 3
            cy = sum(out_coords[i].y for i in tri) / 3
            if sum(inside((cx, cy), loop) for loop in loops) % 2 == 0:
                continue
            a, b, c = (out_coords[i] for i in tri)
            turn = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)
            tri = list(tri) if turn < 0 else list(tri)[::-1]
            args = dict(kw)
            colour = rgb
            if paint:
                colour, extra = paint(cx, cy)
                args.update(extra)
            self.face([vertex(i) for i in tri], colour, **args)

    def finish(self, kind, collection, sharp_angle=35.0):
        mesh = bpy.data.meshes.new(self.name)
        bmesh.ops.remove_doubles(self.bm, verts=self.bm.verts[:], dist=1e-4)
        self.bm.normal_update()
        # Keep the visible slopes facing up. Export drops downward caps.
        for f in self.bm.faces:
            if f.normal.z < -0.05:
                f.normal_flip()
        self.bm.normal_update()
        self.bm.to_mesh(mesh)
        self.bm.free()
        mesh.set_sharp_from_angle(angle=math.radians(sharp_angle))
        obj = bpy.data.objects.new(self.name, mesh)
        for material in MATERIALS:
            mesh.materials.append(material)
        obj['kind'] = kind
        # The source pixels include the painted glints and shadows.
        obj['painted_light'] = True
        collection.objects.link(obj)
        return obj


MATERIALS = []


# The shadow inside the arch meets pre-lit artwork. Sample matching
# colour on the same atlas to avoid a lighting seam at the join.
SWATCHES = {'sand': (98, (206, 181, 115)), 'deck': (106, RAMP_PLATE),
            'rail': (114, (24, 189, 24)), 'glint': (122, (214, 255, 214))}


def swatch(builder, face, key):
    x, _ = SWATCHES[key]
    face.material_index = 0
    for loop in face.loops:
        loop[builder.uv].uv = (x / 256, 1 - 254 / 512)
        loop[builder.col] = (1, 1, 1, 1)


def prism(b, loop, holes, solid, bottom, top, top_rgb, side_rgb, chamfer=CHAMFER, cap_args=None, hollow=False):
    """A piece standing from bottom to top: upright sides, one chamfer and a
    top. loop and holes in board pixels; hollow: the loops are holes cut in
    a larger top (the cabinet), whose rings are returned for its cap."""
    rings = []
    for outline, is_hole in [(loop, hollow)] + [(h, not hollow) for h in holes]:
        if outline is None:
            continue
        # Outside on the right of the walk: positive area in board space for
        # a piece, negative for a hole.
        if (area(outline) > 0) == is_hole:
            outline = outline[::-1]
        inner = offset_ring(outline, chamfer, solid)
        low = [b.vert(x, y, bottom) for x, y in outline]
        mid = [b.vert(x, y, top - chamfer) for x, y in outline]
        high = [b.vert(x, y, top) for x, y in inner]
        b.strip(low, mid, side_rgb, smooth=True)
        b.strip(mid, high, top_rgb if not cap_args else side_rgb, smooth=True, **(cap_args or {}))
        rings.append([(x, y, v) for (x, y), v in zip(inner, high)])
    return rings


RAMP_GREENS = {(16, 90, 8), (24, 189, 24), (41, 222, 33), (8, 156, 16), (214, 255, 214)}


# Original board rectangle, atlas origin and transpose. The two lower
# returns fit in the empty centre of the U, between the high lanes.
# The separate strips keep the blue guides intact below the ramps.
ISLANDS = {
    'lane': (0, 46, 256, 172, 0, 0, False),
    'lower_left': (41, 336, 94, 408, 54, 46, False),
    'lower_right': (146, 336, 199, 408, 109, 46, False),
    'west': (30, 115, 81, 288, 0, 128, True),
    'east': (153, 109, 213, 267, 0, 182, True),
    'arch': (67, 93, 121, 205, 176, 128, False),
    'fin1': (122, 90, 134, 124, 234, 130, False),
    'fin2': (143, 92, 155, 124, 234, 170, False),
}


def detail_art(name):
    """Separate the static colours of each part from its surroundings.
    Extend the nearest edge under the filter, keeping the live floor,
    moving door, lamps and switches out of the texture."""
    from art import main_layers, main_bg1
    root = os.path.join(HERE, '../../../..')
    bg3, _ = main_layers(root, name)
    bg1 = main_bg1(root, name)
    atlas = np.zeros((256, 256, 3), np.uint8)
    blue = {GUIDE_TOP, GUIDE_SIDE, CABINET_WALL, (255, 255, 255),
            (214, 231, 255), (8, 132, 214)}
    red = {SLING_SIDE, (214, 0, 57), (247, 90, 115), (255, 156, 140)}
    for key, (x0, y0, x1, y1, u, v, transpose) in ISLANDS.items():
        tile = np.zeros((y1-y0, x1-x0, 3), np.uint8)
        valid = np.zeros(tile.shape[:2], bool)
        palette = blue | red if key.startswith('lower') else blue
        if key == 'east':
            palette = blue | RAMP_GREENS
        for y in range(y0, y1):
            for x in range(x0, x1):
                if key == 'lane':
                    c = D['ramp_drawing'][256*y+x]
                    if not c:
                        continue
                else:
                    c = bg1[y][x] or bg3[y][x]
                    if key == 'east' and x < 183 and y > 141:
                        c = D['ramp_original'][y*256+x] or c
                        c = tuple(c) if c else None
                    if c not in palette:
                        continue
                tile[y-y0, x-x0] = c
                valid[y-y0, x-x0] = True
        # Continue dark sidewalls past their painted outlines. White
        # highlights are only a texel wide and must not grow onto them.
        if key == 'lane':
            # Leave the mouth of the shop open under its sliding door.
            tile[:62, 207:245] = RAMP_PLATE
            valid[:62, 207:245] = True
            tile[~valid] = RAMP_SIDE
            valid[:] = True
        # Bleed into the bevels, never across UV island boundaries.
        for _ in range(10):
            mask = valid.copy()
            for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
                dst = (slice(max(dy, 0), tile.shape[0]+min(dy, 0)),
                       slice(max(dx, 0), tile.shape[1]+min(dx, 0)))
                src = (slice(max(-dy, 0), tile.shape[0]-max(dy, 0)),
                       slice(max(-dx, 0), tile.shape[1]-max(dx, 0)))
                paint = mask[src] & ~valid[dst]
                tile[dst][paint] = tile[src][paint]
                valid[dst] |= paint
        tile[~valid] = RAMP_PLATE if key == 'lane' else GUIDE_SIDE
        if transpose:
            tile = tile.transpose(1, 0, 2)
        atlas[v:v+tile.shape[0], u:u+tile.shape[1]] = tile
    return atlas


def detail_uv(b, face, key):
    x0, y0, x1, y1, u, v, transpose = ISLANDS[key]
    face.material_index = 2
    for loop in face.loops:
        x, y, z = loop.vert.co
        a, c = x-x0, -y-PROJECT*z-y0
        if transpose:
            a, c = c, a
        loop[b.uv].uv = ((u+a)/256, 1-(v+c)/256)
        loop[b.col] = (1, 1, 1, 1)


def guides(collection, name='ruby'):
    """Every island of the ball's footprint's complement: a guide, a post or
    a slingshot, its outline where the ball meets it."""
    solid = D['clear']
    at = sampler(solid)
    loops = outlines(solid)
    pieces = [l for l in loops if solid_inside(l, at)]
    hollows = [l for l in loops if l not in pieces]
    # The largest piece is the cabinet (everything round the playfield).
    pieces.sort(key=lambda l: -abs(area(l)))
    pieces = pieces[1:]
    art = D['floor_original']
    out = []
    for n, loop in enumerate(sorted(pieces, key=lambda l: (min(p[1] for p in l), min(p[0] for p in l)))):
        holes = [h for h in hollows if inside(h[0], loop) and abs(area(h)) < abs(area(loop))]
        cy = sum(p[1] for p in loop) / len(loop)
        top = GUIDE_LOW if cy >= LOW_FROM else GUIDE_HIGH
        # Red where its drawing is (the slingshots), else the guides' blue.
        xs, ys = [p[0] for p in loop], [p[1] for p in loop]
        red = blue = 0
        for y in range(int(min(ys)), int(max(ys)) + 1):
            for x in range(int(min(xs)), int(max(xs)) + 1):
                c = art[y * 256 + x] if 0 <= x < 256 and 0 <= y < D['L'] else None
                if c and inside((x + 0.5, y + 0.5), loop):
                    red += c[0] > 180 and c[0] > c[1] + 80 and c[0] > c[2] + 60
                    blue += c[2] > 120 and c[2] > c[0] + 60
        if name == 'sapphire' and cy < LOW_FROM:
            continue  # Sapphire's upper islands carry the shop and lagoon.
        sling = max(xs)-min(xs) < 32 if name == 'sapphire' else red > blue
        b = Builder(('slingshot' if sling else 'guide') + f'.{n:02d}')
        top_rgb, side_rgb = (SLING_TOP, SLING_SIDE) if sling else (GUIDE_TOP, GUIDE_SIDE)
        if name == 'sapphire' and sling:
            top_rgb, side_rgb = (86, 255, 68), (0, 149, 40)
        # Square elbows and bevelled noses at the flippers. BG1
        # extends the narrow vertical fins above the collision island.
        if cy >= LOW_FROM and not sling:
            fin = [(43.5, 343), (44.5, 341), (47.5, 341), (49, 343),
                   (49, 367), (50.5, 371), (54, 374), (92, 398.5),
                   (92, 402), (87, 407.5), (85, 407.5), (44, 381),
                   (43, 378)]
            loop = fin if min(xs) < 120 else [(240-x, y) for x, y in fin]
        if sling:
            triangle = [(66, 344), (67, 342), (69, 342), (87.5, 370),
                        (87, 374), (85, 375), (69, 364), (66, 364)]
            loop = triangle if min(xs) < 120 else [(240-x, y) for x, y in triangle]
        # Raise Ruby's upper rollovers and arch above the collision silhouette.
        if cy < LOW_FROM and min(ys) < 112:
            loop = [(x, y - 5 * max(0., min(1., (133-y)/20))) for x, y in loop]
        # BG1 shows a squared mouth under the blue arch and straight,
        # white-edged dividers at the three rollover lights.
        arch = min(ys) < 112 and 65 < min(xs) < 75
        divider = min(ys) < 112 and 120 < min(xs) < 150
        if arch:
            # Follow the inside edge from the right jamb to the left.
            if area(loop) < 0:
                loop.reverse()
            right = min(range(len(loop)), key=lambda i: math.dist(loop[i], (100, 158)))
            left = min(range(len(loop)), key=lambda i: math.dist(loop[i], (77, 157)))
            assert right < left, "Unexpected Ruby arch contour"
            loop[right:left+1] = [(101, 158), (102, 149), (96, 145),
                                  (96, 141), (80, 141), (80, 145), (74, 149), (75, 157)]
        if divider:
            x, y = (128, 99) if min(xs) < 140 else (149, 102)
            loop = [(x-3.5, y+2), (x-1, y), (x+2, y), (x+3.5, y+2),
                    (x+3.5, 121), (x-3.5, 121)]
            top = 17
        inset = at if cy < LOW_FROM and not (divider or arch) else lambda x, y: 10.
        rings = prism(b, loop, holes, inset, 0.0, top, top_rgb, side_rgb,
                      chamfer=2.25 if cy >= LOW_FROM and not sling else CHAMFER)
        b.cap(rings, top, top_rgb)
        if name == 'sapphire':
            out.append(b.finish('guides', collection))
            continue
        # Only the recessed arch uses the floor shadow. The blue edges
        # and the slingshot highlights are part of the detail texture.
        if arch:
            b.bm.normal_update()
            for face in b.bm.faces:
                c = face.calc_center_median()
                if 73.5 < c.x < 102.5 and 140 <= -c.y <= 154 and face.normal.z < .98:
                    swatch(b, face, 'sand')
        if cy >= LOW_FROM:
            island = 'lower_left' if min(xs) < 120 else 'lower_right'
        elif divider:
            island = 'fin1' if min(xs) < 140 else 'fin2'
        elif arch:
            island = 'arch'
        else:
            island = 'west' if min(xs) < 120 else 'east'
        for face in b.bm.faces:
            if face.material_index == 1:
                detail_uv(b, face, island)
        out.append(b.finish('guides', collection))
    return out


def rounded_rect(box, radii, step=5.0):
    x0, y0, x1, y1 = box
    rtl, rtr, rbr, rbl = radii
    out = []
    for cx, cy, r, a0 in ((x1 - rtr, y0 + rtr, rtr, -90), (x1 - rbr, y1 - rbr, rbr, 0),
                          (x0 + rbl, y1 - rbl, rbl, 90), (x0 + rtl, y0 + rtl, rtl, 180)):
        n = max(2, int(math.pi / 2 * r / step))
        for i in range(n + 1):
            a = math.radians(a0 + 90 * i / n)
            out.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return out


def open_field(name):
    """Positive where the cabinet stands: off the ball's footprint, the
    kickback pockets and the launcher's lane."""
    solid = D['clear'].copy()
    # The normal page closes the launcher. During the initial shot
    # boardtop_launch opens the passage under the shop fork. Carve
    # the union of both footprints, keeping the normal guides.
    from collision import Page, ball_clearance, grid
    root = os.path.join(HERE, '../../../../data/board_data/collision', name)
    pages = [Page(root, key) for key in ('boardtop_launch' if name == 'ruby' else 'boardtop', 'boardbottom')]
    launch = np.array(ball_clearance(grid(pages), (242, 300), D['L'])).reshape(solid.shape)
    if name == 'sapphire':
        solid[:, 230:] = np.minimum(solid[:, 230:], launch[:, 230:])
        # The render sphere is half a pixel wider than the collision radius.
        solid[145:413, 233:251] = -1.
    else:
        solid[:226, 180:] = np.minimum(solid[:226, 180:], launch[:226, 180:])
    pockets = np.zeros(solid.shape, bool)
    for hole in D.get('pockets') or []:
        for x, y in hole:
            pockets[y, x] = True
    solid = np.minimum(solid, -signed_distance(pockets))
    # The two kickbacks occupy square recesses. Their inside corners
    # are sharper than the ball's footprint (BG1 covers the corners).
    for y in range(323, 405):
        edge = np.interp(y, [323, 326, 328, 331, 336, 343, 404], [47, 47, 35, 29, 25, 24, 24])
        for x in range(18, 49):
            for px in (x, 239-x):
                if x < 40 or y < 343:
                    solid[y, px] = edge - x - .5
    # The near edge of a well hides the last few pixels of the
    # insert at playing pitch. Extend the openings beneath the trim.
    lip = round(PROJECT * CABINET_HEIGHT)
    # The long diagonals project only two pixels beyond the red line.
    for left, right, start, end, trim in [(16, 40, 392, 415, lip), (200, 224, 392, 415, lip),
                                           (40, 200, 392, 440, 2), (230, 252, 406, 426, lip)]:
        solid[start:end, left:right] = np.minimum(solid[start:end, left:right],
                                                 solid[start-trim:end-trim, left:right])
    if name == 'sapphire':
        # The launcher pocket widens at the spring on the collision page.
        # Keep the visible channel straight through that step, including
        # the chamfers. Leave the rounded end and the upper merge intact.
        # A six-pixel shoulder separates the two chamfers at the fork.
        columns = np.arange(220, 231) + .5
        solid[158:240, 220:231] = np.maximum(solid[158:240, 220:231], columns - 225)
        x = np.arange(230, 256) + .5
        solid[148:418, 230:] = abs(x - 242) - 11
    # Leave the collision outline closed at its last sampled row.
    rows = np.arange(D['L'], dtype=np.float32)[:, None] - (D['floor_end'] - 1) + .5
    return np.maximum(solid, np.minimum(rows, 4.0))


def cabinet(collection, name='ruby'):
    """The cabinet: one slab with the playfield, the pockets and the
    launcher's lane cut out of it; the board's art on top where it has it."""
    solid = open_field(name)
    at = sampler(solid)
    # Holes: the loops with open ground inside, less those inside a guide
    # (none on Ruby) and the guides' own outlines.
    hollow = [l for l in outlines(solid, sigma=.8) if not solid_inside(l, at)]
    b = Builder('cabinet')
    pink = tuple(D['backdrop'])
    side = tuple(int(v * 0.72) for v in pink)
    rings = prism(b, None, hollow, at, 0.0, CABINET_HEIGHT, pink, CABINET_WALL,
                  cap_args=dict(material=0, textured=True), hollow=False)
    # The slab's rim.
    box, radii = SLAB
    rim = rounded_rect(box, radii)
    if area(rim) < 0:
        rim = rim[::-1]
    inner = offset_ring(rim, 2.0, lambda x, y: 99.0)
    low = [b.vert(x, y, SLAB_BOTTOM) for x, y in rim]
    mid = [b.vert(x, y, CABINET_HEIGHT - 2) for x, y in rim]
    high = [b.vert(x, y, CABINET_HEIGHT) for x, y in inner]
    b.strip(low, mid, side, smooth=True)
    b.strip(mid, high, pink, smooth=True)
    outer = [(x, y, v) for (x, y), v in zip(inner, high)]
    # The art covers the board's rectangle down to the table's end.
    x0, y0, x1, y1 = 0.0, 0.0, 256.0, float(D['floor_end'])
    top_band = tuple(D['floor_original'][0]) if D['floor_original'][0] else pink
    band_end = next((y for y in range(60) if tuple(D['floor_original'][y * 256] or pink) != top_band), 0)

    def paint(cx, cy):
        if x0 < cx < x1 and y0 < cy < y1:
            return pink, dict(material=0, textured=True)
        return (top_band if cy < band_end else pink), dict(material=1)

    far = 400.0
    constraints = [((x0, -far), (x0, far + 500)), ((x1, -far), (x1, far + 500)), ((-far, y1), (far + 300, y1)),
                   ((-far, y0), (far + 300, y0)), ((-far, band_end), (x0, band_end)), ((x1, band_end), (far + 300, band_end))]
    b.cap([outer] + rings, CABINET_HEIGHT, pink, constraints=constraints, paint=paint)
    trim = (0, 90, 189) if name == 'sapphire' else (214, 0, 57)
    # The cabinet is red around the outlanes and drain, navy
    # inside the arch, with a white lip following the actual cutout.
    for f in b.bm.faces:
        p = f.calc_center_median()
        if 0 < p.x < 256 and 0 < -p.y < D['floor_end']:
            # Continue the navy arch over the entire upper chamfer.
            # The projected bitmap would break it into pale and dark facets.
            if name == 'sapphire' and 78 < -p.y <= 299 and p.z < CABINET_HEIGHT - .1 and p.x < 228:
                f.material_index = 1
                for corner in f.loops:
                    corner[b.col] = encoded(CABINET_WALL)
                continue
            # Keep the flat drawing of the wire supports off the two
            # upright faces. The launch wires have their own geometry.
            if name == 'sapphire' and p.x > 228 and 145 < -p.y < 426 and p.z < CABINET_HEIGHT - .1:
                f.material_index = 1
                for corner in f.loops:
                    z = corner.vert.co.z
                    corner[b.col] = encoded((75, 141, 228) if z > 11 else (24, 50, 114))
                continue
            # Sapphire's white keyline belongs on the lip only. Projecting
            # the floor down these vertical faces paints the sand across
            # the returns and breaks the violet lining at the elbows.
            if (name == 'sapphire' and 299 < -p.y < 412 and min(p.x, 240 - p.x) < 48
                    and 15 < p.x < 225 and p.z < CABINET_HEIGHT - .1):
                f.material_index = 1
                for corner in f.loops:
                    z = corner.vert.co.z
                    shade = ((218, 247, 255) if z > CABINET_HEIGHT - .1 else
                             (184, 12, 144) if z > 9 else (108, 0, 94))
                    corner[b.col] = encoded(shade)
                continue
            if p.z > 0 and -p.y > 145 and (p.x > 226 or -p.y > 310 or p.x < 29):
                # The white rule and the red keyline wrap over the bevel.
                # Project the original two colours over both faces.
                f.material_index = 0
                for corner in f.loops:
                    corner[b.col] = (1, 1, 1, 1)
                continue
            if f.material_index == 0 and p.z < CABINET_HEIGHT - .1:
                f.material_index = 1
                if p.x > 246:
                    colour = (187, 225, 255) if name == 'sapphire' else (255, 222, 222)
                elif p.x > 228 and -p.y < 416:
                    colour = pink
                elif 48 < p.x < 185 and -p.y < 105:
                    colour = CABINET_WALL
                elif -p.y > 315 or p.x > 230 or p.x < 28:
                    colour = trim
                else:
                    colour = (255, 245, 241)
            elif f.material_index == 1 and p.z < CABINET_HEIGHT - 2 and (-p.y > 380 or p.x > 230):
                colour = trim
            else:
                continue
            for corner in f.loops:
                corner[b.col] = encoded(colour)
    # Slight contact shade at the feet of the inside walls.
    for face in b.bm.faces:
        if face.material_index == 1:
            for loop in face.loops:
                if loop.vert.co.z == 0:
                    col = loop[b.col]
                    loop[b.col] = tuple(v * .82 for v in col[:3]) + (1.,)
    # Bend the backboard and project the printed header over that
    # bend, leaving its lower border below the Ruby badge.
    # Add a seam at the top of the printed area before clamping UVs.
    start = (PROJECT * 62 + .5) / (1 + PROJECT * .43)
    for cut in (start, 57, 70, 80):
        bmesh.ops.bisect_plane(b.bm, geom=b.bm.verts[:] + b.bm.edges[:] + b.bm.faces[:],
                               plane_co=(0, -cut, 0), plane_no=(0, 1, 0), dist=1e-5)
    for vertex in b.bm.verts:
        x, y, z = vertex.co
        # Pull the lip of the drain towards the camera, keeping its
        # footprint closed at the floor and its top off the printed art.
        if z > 0 and 97 < x < 143 and D['floor_end']-10 < -y <= D['floor_end']:
            vertex.co.y -= PROJECT * z
        if 97 < x < 143 and D['floor_end']-10 < -y <= D['floor_end'] and z == 0:
            vertex.co.y -= 2
        if z > 0 and y > -80:
            vertex.co.z += np.interp(-y, [-22, 57, 70, 80], [58.46, 24.49, 9, 0])
    for face in b.bm.faces:
        if face.material_index == 0:
            for loop in face.loops:
                x, y, z = loop.vert.co
                loop[b.uv].uv = (x/256, 1-max(.5, -y-PROJECT*z)/512)
    return [b.finish('cabinet', collection)]


# The cabinet's own colours in the art (its pinks, reds and white trims):
# anything else painted on it is a wall's face, a ramp's end or the shop,
# which the model has as shapes.
CABINET_COLOURS = {(255, 222, 222), (214, 0, 57), (247, 90, 115), (222, 16, 74), (255, 255, 255), (239, 66, 99), (165, 16, 74), (231, 41, 82)}
# Kept whole (x0, y0, x1, y1): the badge. Cleared whole: the painted shop.
ART_KEEP = {'ruby': (4, 14, 64, 72)}
ART_SHOP = {'ruby': (186, 16, 256, 114)}


def finish_ruby(objs, texture, ours):
    """Separate the enamel, keyline and printed trim on Ruby's saved mesh.
    Projecting the GBA art down vertical faces stretches single texels into
    stripes, especially where the launcher runs beside the playfield.
    What is printed on the texture goes on ours too (scene.py's OURS)."""
    def enamel(mesh, face, colour):
        face.material_index = 1
        corners = mesh.color_attributes['Col'].data
        for i in face.loop_indices:
            corners[i].color = tuple(v / 255 for v in colour) + (1.,)

    # The upper west guide runs under the raised return. Its projected
    # drawing includes the rollover and the green shadow of the ramp.
    west = next(o.data for o in objs if o.name == 'guide.04')
    # Classify the flat cap before changing its slope. The bevel and
    # cap must keep their colours all the way to the point.
    for face in west.polygons:
        if 207 <= -face.center.y < 232:
            enamel(west, face, GUIDE_TOP)
        elif -face.center.y < 207:
            enamel(west, face, GUIDE_TOP if face.normal.z > .95 else
                   GUIDE_SIDE if face.normal.z > .1 else CABINET_WALL)

    # Carry the two blue ends up to the green rails. Only the thin
    # connecting strip below the runway drops to the floor.
    for v in west.vertices:
        x, y = v.co.x, -v.co.y
        if 160 < y < 203 and x > 34:
            v.co.x += 2 * min(1., (y - 160) / 38) ** 2 * min(1., (x - 34) / 14)
        if 184 < y < 203 and x > 40:
            v.co.y += (y - 184) * .045
            v.co.x += (y - 184) * .055
        if 210 < y < 245:
            # The lower blue guide stays on the far side of the
            # diagonal rail, including its bevel at the entrance.
            v.co.y -= max(0., 189.5 + .72 * x - y)
        # Fit a continuous bend between the return and the amber lens.
        # The saved outline takes a pixel step halfway down the rail.
        if 242 < y < 284 and x < 42 + .61 * (y - 242):
            t = y - 242
            v.co.x = 40.35 + .35*t + .0061*t*t + (1.72 if v.co.z > 10 else 0)
        if 174 < y < 242:
            v.co.z *= np.interp(y, [174, 194, 202, 208, 214, 225, 242],
                                [1., .85, .49, .08, .24, .45, 1.])
    west.update()

    east = next(o.data for o in objs if o.name == 'guide.03')
    for v in east.vertices:
        x, y, z = v.co.x, -v.co.y, v.co.z
        # Keep the blue point beneath the returning ramp clear of its lip.
        if 174 < y < 211 and x > 188:
            v.co.z *= 1 - .65 * max(0., 1 - abs(y - 194) / 17)
        if 174 < y < 225 and x + y * .5 < 277:
            # The green upper rail runs over this blue jamb. Recess its
            # bevel so that only one rail reaches the amber lens.
            v.co.z = z * min(1., .48 + max(0., y - 214) * .052)
    east.update()
    for face in east.polygons:
        x, y = face.center.x, -face.center.y
        # Continue the lip around the whole outer bend below Sharpedo.
        if 160 < y:
            outer = x + y * .5 > 279
            enamel(east, face, (24, 189, 24) if outer and face.normal.z > .6 else
                   GUIDE_SIDE if face.normal.z > .1 else CABINET_WALL)

    # The original guide texture has a one-pixel highlight baked into
    # the drawing. Follow the actual bevel instead, including the elbows
    # above the flippers and the narrow rails around the cave.
    for name in ('guide.01', 'guide.04', 'guide.07', 'guide.08'):
        guide = next(o.data for o in objs if o.name == name)
        for face in guide.polygons:
            if guide == west and -face.center.y < 232:
                continue
            n = face.normal
            if n.z > .90:
                colour = GUIDE_TOP
            elif n.z > .1:
                key = -n.x if name == "guide.07" else n.x
                colour = (203, 246, 255) if key + .55 * n.y < -.12 else GUIDE_SIDE
            else:
                colour = CABINET_WALL
            enamel(guide, face, colour)

    # Keep the lit hit cap in the renderer. The fixed wedges have
    # matching enamel faces, a pale outer bevel and a dark rubber base.
    for name in ('slingshot.05', 'slingshot.06'):
        wedge = next(o.data for o in objs if o.name == name)
        for face in wedge.polygons:
            n = face.normal
            if n.z > .95:
                colour = (255, 80, 110)
            elif n.z > .1:
                colour = (255, 194, 193) if n.y > .6 or (abs(n.x) > .67 and abs(n.y) < .02) else SLING_TOP
            else:
                colour = SLING_SIDE
            enamel(wedge, face, colour)

    mesh = next(o.data for o in objs if o.name == 'cabinet')
    # The old header fold crossed the crown, lifting three cap vertices
    # and kinking the trim. End the bend behind the entire printed arc.
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bmesh.ops.bisect_plane(bm, geom=bm.verts[:] + bm.edges[:] + bm.faces[:],
                           plane_co=(0, -74, 0), plane_no=(0, 1, 0), dist=1e-5)
    uv_layer = bm.loops.layers.uv.active
    for vertex in bm.verts:
        x, y, z = vertex.co
        if 73.99 <= -y < 80 and z >= CABINET_HEIGHT:
            weight = np.clip((80 - abs(x - 121)) / 25, 0, 1)
            vertex.co.z -= weight * (z - CABINET_HEIGHT)
            for loop in vertex.link_loops:
                if loop.face.material_index == 0:
                    loop[uv_layer].uv.y = 1 + (y + PROJECT * vertex.co.z) / 512
    bm.normal_update()
    bm.to_mesh(mesh)
    bm.free()
    # The saved cutout follows the pixel steps around the plunger. Align
    # the two inner walls and their bevels before tracing the printed trim.
    moved = set()
    for v in mesh.vertices:
        x, y, z = v.co.x, -v.co.y, v.co.z
        cap = z >= CABINET_HEIGHT - .01
        if 193 < y < 421.7 and 248 < x < 253:
            v.co.x = 250 + (CHAMFER if cap else 0)
        elif 194 < y < 421.5 and 229 < x < 235 and (y > 370 or x > 231):
            v.co.x = 233 - (CHAMFER if cap else 0)
        elif 421.5 < y < 424 and 229 < x < 234:
            # Carry the rounded foot with the straight divider.
            v.co.x += 1.94
        else:
            continue
        moved.add(v.index)
    uv = mesh.uv_layers.active.data
    for loop in mesh.loops:
        if loop.vertex_index in moved:
            uv[loop.index].uv.x = mesh.vertices[loop.vertex_index].co.x / 256
    mesh.update()
    mid = CABINET_HEIGHT - CHAMFER
    scale = texture.shape[1] // 256
    dist = np.full(texture.shape[:2], np.inf)
    for face in mesh.polygons:
        # The back of the cap rises above 13 at the header. Include
        # the small split bevel faces there, but not the outer slab.
        if not any(mid - .01 <= mesh.vertices[i].co.z < CABINET_HEIGHT - .01 for i in face.vertices):
            continue
        x, y, z = face.center
        # The divider has two faces. Only the playfield side carries a
        # white rule. The launch channel has a red inner lip.
        launcher = x > 220 and face.normal.x > 0 and -y > 150
        if z < mid:
            colour = (214, 0, 57) if launcher else CABINET_WALL
            enamel(mesh, face, colour)
            continue
        if launcher:
            enamel(mesh, face, (214, 0, 57))
            continue
        # Keep the launch bevel red through the bend. The white rule
        # follows the cap, not individual bevel faces.
        enamel(mesh, face, (214, 0, 57))
        # Distance to the upper edge in the cap's projected texture.
        edge = [(v.x, -v.y - PROJECT * v.z) for i in face.vertices
                if (v := mesh.vertices[i].co).z >= CABINET_HEIGHT - .01]
        if len(edge) != 2:
            continue
        (ax, ay), (bx, by) = edge
        dx, dy = bx - ax, by - ay
        x0, y0 = np.floor((np.min(edge, axis=0) - 11) * scale).astype(int)
        x1, y1 = np.ceil((np.max(edge, axis=0) + 11) * scale).astype(int)
        x0, x1 = max(0, x0), min(dist.shape[1], x1)
        y0, y1 = max(0, y0), min(dist.shape[0], y1)
        y, x = np.mgrid[y0:y1, x0:x1]
        x, y = (x + .5) / scale - ax, (y + .5) / scale - ay
        t = np.clip((x * dx + y * dy) / max(dx * dx + dy * dy, 1e-8), 0, 1)
        patch = dist[y0:y1, x0:x1]
        np.minimum(patch, np.hypot(x - t * dx, y - t * dy), out=patch)

    # Keep the header, vertical lettering, launcher and spare atlas rows.
    y, x = np.indices(dist.shape) / scale
    mask = (dist < 10) & (y >= 64) & (y < D['floor_end']) & ((y < 310) | (x >= 15))
    # The upper rule continues over the outer arch of the launcher.
    mask &= (x < 235) | (y < 170) | ((x > 242) & (y < 411))
    # Smooth the crown across the mesh cuts at the rising header.
    crown = (abs(x - 121) < 42) & (y >= 64) & (y < 85)
    offset = abs(x[crown] - 121)
    weight = np.clip((42 - offset) / 18, 0, 1)
    arc = 72.8 + .0047 * offset**2 - y[crown]
    dist[crown] = (1 - weight) * dist[crown] + weight * arc
    mask |= (y >= 64) & (y < 85) & (x > 69) & (x < 173)
    mask &= (x >= 62) | (y >= 74)
    white = np.clip((1.15 - abs(dist[mask] - 2.3)) * scale + .5, 0, 1)
    # Taper the white rule where the divider narrows to a single bevel.
    white *= np.where((x[mask] > 210) & (x[mask] < 235) & (y[mask] > 146),
                      np.clip((y[mask] - 224) / 22, 0, 1), 1)
    pink = np.array(D['backdrop'])
    for sheet in (texture, ours):
        sheet[mask] = pink + white[:, None] * (255 - pink)

    # Trace the end of the orange runway across the green apron in
    # the spare centre of the HD atlas, in projected board coordinates.
    yy, xx = (np.mgrid[168*scale:236*scale, 12*scale:66*scale] + .5) / scale
    rows = [182, 192, 200, 208, 216, 221]
    left = np.interp(yy, rows, [14, 24, 31, 39, 48, 55])
    right = np.interp(yy, rows, [37, 39.5, 43, 48, 53, 55])
    coverage = np.clip(np.minimum(xx - left, right - xx) * scale + .5, 0, 1)
    apron = np.array((140, 222, 148))
    for sheet in (texture, ours):
        sheet[168*scale:236*scale, 66*scale:120*scale] = apron + coverage[..., None] * (RAMP_PLATE - apron)
    shade_shop_doorway(next(o.data for o in objs if o.name == 'shop.body'))


def shade_shop_doorway(mesh):
    """Darken the shop's open doorway towards its back and under the header.
    The shop takes no light (shop_palette: its colours are its picture), so
    with the doors open its recess showed as a flat orange box. Its jambs,
    floor and threshold run from the wall (radius 32.5 about the drum's
    axis) to the back (16): their corners' colours make the gradient."""
    corners = mesh.color_attributes['Col'].data
    recess = (SHOP_DOOR, RAMP_PLATE, (124, 41, 12))

    def colour_of(p):
        # The colours are stored as sRGB bytes: one may come back a unit off.
        read = [c * 255 for c in corners[p.loop_indices[0]].color[:3]]
        return next((c for c in recess if max(abs(a - b) for a, b in zip(read, c)) < 1.5), None)
    back = [mesh.vertices[v].co.z for p in mesh.polygons for v in p.vertices if colour_of(p) == (124, 41, 12)]
    sill = min(back)
    for p in mesh.polygons:
        colour = colour_of(p)
        # (the threshold's outer corners are 36.1 from the axis)
        if colour is None or max(mesh.vertices[v].co.xy.length for v in p.vertices) > 37:
            continue
        for li in p.loop_indices:
            co = mesh.vertices[mesh.loops[li].vertex_index].co
            depth = min(1., max(0., (math.hypot(co.x, co.y) - 16) / 14))
            top = min(1., max(0., (co.z - sill - 12) / 14))
            k = (.3 + .7 * depth * depth * (3 - 2 * depth)) * (1 - .35 * top * top * (3 - 2 * top))
            corners[li].color = tuple(c * k / 255 for c in colour) + (1.,)


def cabinet_art(name='ruby'):
    """The art for the cabinet's top (per pixel, as the scene's floor_full):
    the original with what is painted on it that is not its own (wall
    faces, ramp ends, the shop) filled from the nearest of its own pixels."""
    L = D['L']
    art = np.array([c or D['backdrop'] for c in D['floor_original'][:L * 256]], np.uint8).reshape(L, 256, 3)
    own = np.zeros((L, 256), bool)
    for c in CABINET_COLOURS:
        own |= (art == np.array(c, np.uint8)).all(-1)
    x0, y0, x1, y1 = ART_KEEP.get(name, (0, 0, 0, 0))
    own[y0:y1, x0:x1] = True
    x0, y0, x1, y1 = ART_SHOP.get(name, (0, 0, 0, 0))
    shop = np.zeros_like(own)
    shop[y0:y1, x0:x1] = True
    # (in the shop's box only the plain pinks stay: its white is the shop's)
    plain = (art == np.array(D['backdrop'], np.uint8)).all(-1) | (art == np.array((222, 16, 74), np.uint8)).all(-1)
    own &= ~shop | plain
    own[D['floor_end']:] = False
    # What comes off is the cabinet's plain pink; behind the shop its rows
    # carry on from the column beside it (the header's stripes).
    out = art.copy()
    out[~own] = D['backdrop']
    if x0 > 0:
        gone = shop & ~own & np.repeat(own[:, x0 - 1:x0], 256, axis=1)
        beside = np.repeat(art[:, x0 - 1:x0], 256, axis=1)
        out[gone] = beside[gone]
    # The upper arch and the launcher's lip now have their own
    # bevels. Suppress the broken painted fragments behind them.
    out[74:122, :184] = D['backdrop']
    out[85:112, 202:] = D['backdrop']
    out[D['floor_end']:] = D['backdrop']
    # Carry the printed orange lane up to the launcher's outer lip.
    out[124:416, 229:253] = art[124:416, 229:253]
    # Preserve the return walls and the red shadow against the drain.
    trim = art[310:448]
    for colour in (CABINET_WALL, GUIDE_SIDE, (206, 181, 115), (255, 222, 173), (140, 222, 148), (99, 189, 115)):
        keep = (trim == colour).all(axis=2)
        out[310:448][keep] = colour
    # The introduction contains the full plaque, without the door
    # overlapping its bottom edge. Decode 8 by 5 tiles of 4-bit pixels.
    from art import palette, rgb
    root = os.path.join(HERE, '../../../..')
    stage = os.path.join(root, 'graphics/stage/ruby')
    pal = np.array([rgb(v) for v in palette(os.path.join(stage, 'shopsign.gbapal'))], np.uint8)
    tiles = np.fromfile(os.path.join(stage, 'intro_sprite_intro_sprite_shop_roof.4bpp'), np.uint8)
    indices = np.stack((tiles & 15, tiles >> 4), axis=1).reshape(5, 8, 8, 8)
    plaque = pal[indices.transpose(0, 2, 1, 3).reshape(40, 64)]
    # The outside of the original oval includes a few roof and wall
    # pixels. The three-dimensional surround has its own white enamel.
    yy, xx = np.mgrid[:40, :64]
    u = (xx+.5-36)/25
    v = (yy+.5-21-4*u)/14.7
    rim = u*u + v*v
    plaque[(rim > .91) | ((v < -.7) & (rim > .76))] = (255, 255, 255)
    out[290:330, 96:160] = plaque
    # Its other face, for the evolutions: the last picture of the sign's turn
    # to it on the board, drawn in the same place as the plaque.
    tiles = np.fromfile(os.path.join(stage, 'shop.4bpp'), np.uint8)[6 * 40 * 32:7 * 40 * 32]
    indices = np.stack((tiles & 15, tiles >> 4), axis=1).reshape(5, 8, 8, 8)
    plaque = pal[indices.transpose(0, 2, 1, 3).reshape(40, 64)]
    plaque[(rim > .91) | ((v < -.7) & (rim > .76))] = (255, 255, 255)
    out[332:372, 96:160] = plaque
    # Two strips of the original BG1 multiplier digits in the unused
    # centre of the cabinet sheet. Bleed one pixel around each 8x8 tile.
    digits = np.array([rgb(v) for v in palette(os.path.join(stage, 'ruby_board.gbapal'))][48:64])
    for row, place in enumerate(('tens', 'ones')):
        for value in range(10):
            path = os.path.join(stage, 'progress_digits', f'digit{value}_{place}.4bpp')
            tile = np.fromfile(path, np.uint8)
            pixels = digits[np.stack((tile & 15, tile >> 4), axis=1).reshape(8, 8)]
            x, y = 64 + value * 10, 260 + row * 10
            out[y:y+10, x:x+10] = np.pad(pixels, ((1, 1), (1, 1), (0, 0)), mode='edge')
    for x, colour in SWATCHES.values():
        out[251:257, x-3:x+3] = colour
    return out.reshape(-1, 3).tolist()


# -------------------------------------------------------------------- ramps

# Paired edges in board space. At the hairpins these are normal to the
# lane, then horizontal through the fork and down the two inclines.
# Unlike a polygon cap, each strip interpolates height only between
# adjacent stations. The runway inside the shop continues to the trigger.
WEST_INNER_END = 199.5
LEFT = [
    (98, 61, 98, 66), (97.5, 58, 97.5, 69.5), (95, 56, 95, 72),
    (92, 54.5, 92, 74), (87, 54, 88, 75),
    (81, 55, 85, 76), (68, 58, 74, 79), (56, 63, 64, 83),
    (44, 70, 55, 89), (34, 79, 47, 96), (26, 88, 41, 104),
    (19, 100, 36, 114), (14, 113, 32, 126), (11, 126, 30, 138),
    (10, 141, 30, 150), (11, 156, 31, 160), (13, 168, 34, 168),
    (15, 176, 37, 173), (18, 184, 40, 179), (21, 192, 44, 185),
    (25, 200, 48, 190), (29, 207, 52, 194), (33, 212, 55.8, WEST_INNER_END),
    (37, 215.7, 57, 202), (40, 218.2, 58, 205.3)]
RIGHT = [
    (116.5, 67, 116.5, 61), (117.5, 70, 117.5, 58), (120, 72.5, 120, 55),
    (123, 74, 123, 54), (127, 75, 128, 54.5),
    (132, 76, 134, 55), (142, 80, 146, 59), (151, 85, 158, 64),
    (160, 92, 170, 72), (168, 101, 180, 82), (174, 111, 188, 94),
    (179, 122, 194, 106), (182, 133, 199.5, 120), (183, 142, 202, 142)]
SHOP_CONTACT = 7.5 + 1.65

# The shop's sign: its middle (x to the right, y out from the drum's axis, z),
# half its width and height, how far its long axis drops over half the width,
# how far its ends curve back, its lean (y a unit down), its thickness, how
# much its face stands over the bevel, and the bevel's size (1: the face).
# The game turns it (nx_table.c's BuildShopSign: the same shape).
SIGN = (-1., 29.1, 78.5, 26., 15., 2., 8., .29, 5., .9, 1.05)


def shop_approach():
    """The upper collision channel gives the mouth and its outgoing normal."""
    branch, = (path for path in D['ramp_paths'] if not any(path['floor']))
    (x, y), (x1, y1) = branch['points'][:2]
    length = math.hypot(x1-x, y1-y)
    return x, y, (x1-x)/length, (y1-y)/length


def shop_arm():
    x, y, nx, ny = shop_approach()
    # Sections perpendicular to the track, not horizontal slices through
    # a diagonal. The last station is shared by the two fork arms.
    rows = [(221, 62, 240, 62), (217, 84, 240, 84)]
    for distance, half in ((-SHOP_CONTACT, 12.25), (0, 12.25), (12.65, 11.6), (24., 11.25)):
        u, v = x + nx*distance, y + ny*distance
        rows.append((u-ny*half, v+nx*half, u+ny*half, v-nx*half))
    # Match the outer guard to the straight approach below the fork.
    for i in (-2, -1):
        a, b, _, y1 = rows[i]
        rows[i] = (a, b, 222 + (142-y1)*10/24, y1)
    return rows + [(202, 142, 222, 142)]



STEM = [(183, 142, 222, 142), (183.1, 151, 218.25, 151), (182.7, 158, 215.33, 158),
        (182, 166, 212, 166), (181, 174, 208, 174), (179, 182, 204, 182),
        (176, 190, 200, 190), (171.5, 198, 196, 198), (166.5, 206, 192, 206),
        (161, 214, 188, 214), (158, 218, 186, 218), (155.5, 222, 184, 222),
        (160, 225, 180, 225), (160, 228, 178, 228)]


def ramps(collection, name):
    """The two independent lanes and the Y junction. Green rails stop
    at the fork, fade into the playfield and leave the shop door open."""
    SHOP_ARM = shop_arm()
    heights = np.array(D['ramp_heights'])
    cell = D['ramp_cell']
    deck = float(heights.max())

    def level(x, y):
        # CtrTable_RampHeightAt samples the highest of nine cells. At
        # the very edge extend that section's slope out to the guard.
        i, j = int(x / cell), int(y / cell)
        for radius in (1, 2, 4, 6):
            z = heights[j-radius:j+radius+1, i-radius:i+radius+1].max(initial=0)
            if z:
                return float(z)
        return 0.0

    def fascia(b, previous, row, low, high):
        # The pond wall has a blue vertical face and a narrow green lip.
        def seam(r):
            top, base = r[high].co, r[low].co
            return b.vert(top.x, -top.y, max(base.z, top.z - 1.8))

        a, c = seam(previous), seam(row)
        b.face([previous[low], row[low], c, a], CABINET_WALL, smooth=True)
        b.face([a, c, row[high], previous[high]], RAMP_SIDE, smooth=True)

    def outer_lip(b, previous, row, edge=5, fraction=.28):
        # The outer guard has a thin pale inside edge.
        def stripe(r):
            v = r[edge].co.lerp(r[edge+1].co, fraction)
            return b.vert(v.x, -v.y, v.z)

        a, c = stripe(previous), stripe(row)
        swatch(b, b.face([previous[edge], a, c, row[edge]], GUIDE_TOP), 'glint')
        swatch(b, b.face([a, previous[edge+1], row[edge+1], c], GUIDE_TOP), 'rail')

    def stations(sections):
        # Round the bends between control stations. Keep the end caps,
        # the fork and both collision-height transitions at their anchors.
        for i, row in enumerate(sections):
            yield row
            if (sections is LEFT or sections is RIGHT) and 2 <= i < len(sections) - 2 and row[1] < 141:
                yield tuple((9 * (b + c) - a - d) / 16
                            for a, b, c, d in zip(*sections[i-1:i+3]))

    def lane(b, sections):
        previous = None
        for index, (x0, y0, x1, y1) in enumerate(stations(sections)):
            ends = [(x0, y0), (x1, y1)]
            row = []
            for side, (x, y) in enumerate(ends):
                dx, dy = ends[1-side][0] - x, ends[1-side][1] - y
                z = deck
                if sections is LEFT and y >= 150:
                    z = max(.05, ruby_return_height(x, y))
                if sections is STEM:
                    z = level(x + dx * .28, y)
                    if index == len(sections) - 1:
                        z = .15
                if sections is STEM and y >= 166:
                    # The discrete samples jump by several pixels near the
                    # pond. Keep the inside edge on one grade, easing to
                    # horizontal before the MART arrow on the live floor.
                    if not side:
                        z = 27. - (y - 166) * .46
                    if y >= 214:
                        start = level(181, 214) if side else 27. - (214 - 166) * .46
                        t = (228 - y) / 14
                        z = .05 + (start - .05) * t * t
                fade = min(1., max(0., (z - 1) / 10))
                if sections is SHOP_ARM:
                    fade *= min(1., max(0., ((y0+y1)/2 - 100) / 6))
                if ((sections is RIGHT and side) or (sections is SHOP_ARM and not side)) and y == 142:
                    fade = 0.
                width = (2.15 if sections is LEFT else 2.1) * fade
                if sections in (LEFT, RIGHT) and index <= 1:
                    width = (.45 if index == 0 else .30) * math.hypot(dx, dy)
                rise = 4.2 * fade
                if sections is LEFT and y >= 156:
                    # Keep both rails outside the original rolling lane.
                    width = 2.15
                    rise = 4.2
                    if side and y > WEST_INNER_END:
                        width = rise = 0.
                if sections is STEM and not side and y >= 166:
                    # Meet the centre of the round target, then let its
                    # housing close the rail rather than folding it down.
                    taper = 1. if y <= 222 else 0.
                    width = (2.1 + min(2., (y - 166) / 18)) * taper
                    rise = np.interp(y, [166, 182, 198, 214, 222],
                                     [4.2, 6., 8., 10., 11.]) * taper
                if sections is STEM and side and y >= 142:
                    width = np.interp(y, [142, 166, 222, 228], [2.1, 3.2, 3.2, 0.])
                    rise = 4.2 * min(1., (228 - y) / 8)
                w = width / math.hypot(dx, dy)
                # Translate the whole cross section, keeping walls vertical.
                y += z * PROJECT
                nose = sections in (LEFT, RIGHT) and index < 2
                channel = z + rise if nose else z
                row.extend([b.vert(x, y, max(0., z - 3.5)), b.vert(x, y, z + rise),
                            b.vert(x + dx*w, y + dy*w, z + rise),
                            b.vert(x + dx*w, y + dy*w, channel)])
            row = row[:4] + row[4:][::-1]
            if previous:
                if sections is LEFT and y1 == WEST_INNER_END:
                    b.face(row[4:], RAMP_SIDE)
                if sections is STEM and y0 == 222:
                    b.face(row[:4], CABINET_WALL)
                # End the raised nose with a vertical green return. A sloped
                # orange quad here used to climb through the end of the lip.
                if (sections is LEFT or sections is RIGHT) and index == 2:
                    a, btm = previous[3:5]
                    previous[3:5] = [b.vert(v.co.x, -v.co.y, deck) for v in (a, btm)]
                    b.face([a, btm, previous[4], previous[3]], RAMP_SIDE)
                # Seven spans: wall, lip and inside edge either side
                # of a single deck. The painted shadow needs no strip.
                for i in range(7):
                    if sections in (LEFT, RIGHT) and index == 1 and i in (2, 4):
                        continue
                    if sections is LEFT and y1 > WEST_INNER_END and i >= 4:
                        continue
                    quad = [previous[i], previous[i+1], row[i+1], row[i]]
                    if sections is LEFT and y0 >= 156 and i in (1, 5):
                        outer_lip(b, previous, row, i, max(.035, .28 - .007 * (y0 - 156)))
                        continue
                    if sections is STEM and i in (1, 5):
                        if i == 5 or y0 <= 222:
                            outer_lip(b, previous, row, i, .25)
                        continue
                    if sections is STEM and y0 >= 166 and i < 3:
                        if y0 > 222:
                            continue
                        low, high = (0, 1) if i == 0 else (3, 2)
                        fascia(b, previous, row, low, high)
                        continue
                    if (sections is LEFT and y0 >= 156) or (sections is STEM and y0 >= 166):
                        # Paint the seven spans separately where the drawing
                        # merges the return with the blue guide underneath.
                        colours = (RAMP_SIDE, (41, 222, 33), RAMP_SIDE, RAMP_PLATE,
                                   RAMP_SIDE, (41, 222, 33), RAMP_SIDE)
                        f = b.face(quad, colours[i], smooth=i in (0, 2, 4, 6))
                        if f and i == 3:
                            swatch(b, f, 'deck')
                            if sections is LEFT and y0 >= 184:
                                for corner in f.loops:
                                    x, y, z = corner.vert.co
                                    corner[b.uv].uv = ((x + 54) / 256, 1 + (y + PROJECT * z) / 512)
                        continue
                    # The pixel-art rail and glint cross onto adjacent faces
                    # when projected on the bend. Paint the actual spans.
                    if i in (1, 5):
                        outer_lip(b, previous, row, i, .25)
                    elif i == 3:
                        swatch(b, b.face(quad, RAMP_PLATE), 'rail' if index == 1 and
                               (sections is LEFT or sections is RIGHT) else 'deck')
                    else:
                        b.face(quad, RAMP_SIDE, smooth=True)
            elif sections in (LEFT, RIGHT):
                b.face([row[0], row[1], row[-2], row[-1]], RAMP_SIDE)
            previous = row

        if sections is LEFT:
            # Only the outer guard continues beside the lower blue wall.
            # The runway is already flush with the playfield here.
            for x, y, height in [(46, 222.5, 4.), (53, 227.5, 3.), (60, 232, .15)]:
                row = [b.vert(x, y, 0), b.vert(x, y, height),
                       b.vert(x + 1.4, y - 1.6, height), b.vert(x + 1.4, y - 1.6, 0)]
                for i in range(3):
                    f = b.face([previous[i], previous[i+1], row[i+1], row[i]], RAMP_SIDE)
                    if i == 1:
                        swatch(b, f, 'rail')
                previous = row
            b.face(row, RAMP_SIDE)

    out = []
    for label, paths in [('left', [LEFT]), ('fork', [RIGHT, SHOP_ARM, STEM])]:
        b = Builder('ramp.' + label)
        for path in paths:
            lane(b, path)
        obj = b.finish('ramps', collection)
        obj['lane_projection'] = PROJECT
        out.append(obj)
    return out


# -------------------------------------------------------------------- scene

def collection(name):
    c = bpy.data.collections.get(name)
    if c is None:
        c = bpy.data.collections.new(name)
        bpy.context.scene.collection.children.link(c)
    return c


def clear(coll, prefixes):
    for obj in list(coll.objects):
        if obj.name.startswith(prefixes):
            bpy.data.objects.remove(obj)


def place_shop(name):
    """Freestanding shop. The door runs on two concentric tracks inside
    the circular wall. The opening faces the elevated lane, at deck height."""
    model = collection('model')
    for obj in list(model.objects):
        if obj.get('kind') in ('mart', 'dome'):
            bpy.data.objects.remove(obj, do_unlink=True)
    # Build in a shop-local frame. The pivot of the cylindrical track
    # is 30 pixels inside the doorway, along the final ramp segment.
    cx, cy = 0., 0.
    x, y, nx, ny = shop_approach()
    sill = float(np.max(D['ramp_heights']))
    white, pearl, lilac = (255, 255, 255), (214, 222, 255), (173, 189, 255)
    ink, steel, glass = (74, 82, 99), (132, 132, 181), (82, 90, 222)
    # 22.5 degrees at radius 32 gives a 24.5 pixel opening.
    arc = math.pi / 8
    # The GBA endpoint is the centre of the stopped ball. Place the
    # closed panel one ball radius plus the raised medallion behind it.
    x -= nx*SHOP_CONTACT
    y += sill*PROJECT - ny*SHOP_CONTACT
    pivot = (x-30*nx, y-30*ny)
    model['door'] = [x, y, sill, nx, ny, 24., 26.]
    n = 32

    def polar(a, r, z):
        return b.vert(cx + r*math.sin(a), cy + r*math.cos(a), z)

    def ring(r, z):
        # The eaves recede above the entrance. Leave a flat mounting
        # surface behind the plaque without clipping its front face.
        if z < 70:
            return [polar(i*math.tau/n, r, z) for i in range(n)]
        return [b.vert(cx+r*math.sin(i*math.tau/n),
                       cy-2+(r-8)*math.cos(i*math.tau/n), z) for i in range(n)]

    def course(low, high, colour, gap=False):
        for i in range(n):
            if gap and (i < 2 or i >= n-2):
                continue
            j = (i+1) % n
            tint = colour if isinstance(colour, tuple) else colour[i]
            b.face([low[i], high[i], high[j], low[j]], tint, smooth=True)

    def finish(kind='mart'):
        obj = b.finish(kind, model)
        obj.location = (pivot[0], -pivot[1], 0)
        obj.rotation_euler.z = math.atan2(nx, ny)
        obj['shop_palette'] = True
        return obj

    # The red plinth sits just below the track. The wall is open
    # between the jambs, with a cool shaded side on the right.
    b = Builder('shop.body')
    base = ring(29.5, CABINET_HEIGHT-.2)
    foot = ring(32, 24)
    lip = ring(32.5, sill)
    wall = ring(32.5, sill+26)
    upper = ring(32.5, 72)
    course(base, foot, (162, 0, 42))
    course(foot, lip, SHOP_BASE)
    porcelain = [pearl if i < 16 else white for i in range(n)]
    course(lip, wall, porcelain, gap=True)
    course(wall, upper, porcelain)
    # Threshold bridging the full width between the jambs. Seat it
    # just above the ramp so there is no coplanar overlap at the join.
    throat = [(-12.5, 30), (-7, 14), (7, 14), (12.5, 30),
              (12, 34), (-12, 34)]
    b.face([b.vert(x, y, sill+.06) for x, y in throat], RAMP_PLATE)
    # A deep recess, separate from the moving leaves.
    inside = [polar(i*arc/2, 16, sill) for i in range(-2, 3)]
    high = [polar(i*arc/2, 16, sill+26) for i in range(-2, 3)]
    for i in range(4):
        b.face([inside[i], inside[i+1], high[i+1], high[i]], (124, 41, 12))
    for sign in (-1, 1):
        a = sign*arc
        b.face([polar(a, 16, sill+.08), polar(a, 33.2, sill+.08),
                b.vert(cx, 31, sill+.08), b.vert(cx, 14, sill+.08)], SHOP_DOOR)
        # The jamb has a slot behind it for the sliding door.
        for r0, r1, colour in [(16, 28, SHOP_DOOR), (31.7, 33.2, steel)]:
            b.face([polar(a, r0, sill), polar(a, r1, sill),
                    polar(a, r1, sill+26), polar(a, r0, sill+26)], colour)
        b.face([polar(a, 33.2, sill), polar(a+sign*.055, 33, sill),
                polar(a+sign*.055, 33, sill+26), polar(a, 33.2, sill+26)], lilac)
    # Stepped header over the door rail. Its dark underside closes the
    # gap between the sliding panels and the white porcelain shell.
    for i in range(-2, 2):
        a, c = i*arc/2, (i+1)*arc/2
        for z0, z1, radius, colour in [(58, 59, 33.4, ink), (59, 61, 33.6, lilac),
                                       (61, 62, 33.6, white)]:
            b.face([polar(a, radius, z0), polar(c, radius, z0),
                    polar(c, radius, z1), polar(a, radius, z1)], colour)
        b.face([polar(a, 33.4, 58), polar(c, 33.4, 58),
                polar(c, 28, 58), polar(a, 28, 58)], steel)
    finish()

    # Two inset windows with stepped surrounds and a mullion.
    b = Builder('shop.windows')
    for side in (-1, 1):
        centre = side*.93
        def frame(span, height, radius):
            return [polar(centre+u*span, radius, 45+v*height)
                    for u, v in [(-1,-1), (1,-1), (1,1), (-1,1)]]
        a, c, d = frame(.214, 7.6, 33.4), frame(.18, 6.7, 34.4), frame(.15, 5.35, 33.5)
        b.strip(a, c, steel)
        b.strip(c, d, ink)
        b.face(d, glass if side < 0 else steel)
        b.face(frame(.018, 5.5, 33.85), lilac)
        b.face([polar(centre+u, 33.8, z) for u, z in
                [(-.14, 46), (-.14, 49), (-.09, 50), (-.04, 50)]], pearl)
    finish()

    # Two projecting courses, including the dark line under the eaves.
    b = Builder('shop.cornice')
    prev = ring(32.5, 71.9)
    for r, z, tint in [(35, 73, steel), (36.5, 75, lilac), (36.5, 81, pearl),
                       (35.7, 83, white), (34.7, 83.3, ink)]:
        row = ring(r, z)
        course(prev, row, tint)
        prev = row
    finish()

    # Eight pressed roof panels, with raised radial seams and a capped
    # hub. The back is modelled too, with no projected front artwork.
    b = Builder('shop.dome')
    def roof(a, t, lift=0.):
        return b.vert(cx+(34.7+lift)*math.cos(t)*math.sin(a),
                      cy-2+(26.7+lift)*math.cos(t)*math.cos(a),
                      83.3+(28+lift)*math.sin(t))

    gold, sun, ochre, edge = (255, 214, 0), (247, 247, 148), (206, 165, 0), (99, 82, 0)
    angles = [0, .28, .56, .84, 1.10, 1.34, 1.48]
    for k in range(8):
        a = k*math.pi/4+.09
        prev = None
        for t in angles:
            row = [roof(a-.019, t), roof(a, t, .45), roof(a+.023, t),
                   roof(a+.25, t), roof(a+.50, t), roof(a+math.pi/4-.019, t)]
            if prev:
                for i in range(5):
                    shade = math.sin(a+(i-1.5)*.24)
                    tint = ochre if shade > -.04 else sun if shade < -.92 else gold
                    if i < 2:
                        tint = edge if i == 0 else (222, 176, 12)
                    b.face([prev[i], prev[i+1], row[i+1], row[i]], tint, smooth=i >= 2)
            prev = row
    hub = b.vert(cx, cy-2, 112.6)
    for i in range(16):
        a = i*math.tau/16
        b.face([roof(a, 1.45, .35), roof(a+math.tau/16, 1.45, .35), hub], gold if i >= 8 else ochre)
    finish('dome')

    # A convex enamel plaque. Map the intact introductory sign (including
    # the lower stroke hidden by the game door) just onto its front.
    b = Builder('shop.sign')
    def badge(u, v, depth):
        x0, y0, z0, half, tall, drop, bend, lean = SIGN[:8]
        z = z0 - tall*v - drop*u
        return b.vert(cx+x0+half*u, y0 - bend*u*u + lean*(z0-z) + depth, z)

    def oval(scale, offset):
        return [badge(scale*math.cos(i*math.tau/24), scale*math.sin(i*math.tau/24), offset)
                for i in range(24)]
    back, border, outer = oval(1.05, -5), oval(1.05, 0), oval(1, .9)
    b.strip(back, border, ink)
    b.strip(border, outer, pearl)
    for i in range(12):
        band = list(dict.fromkeys([back[-i], back[-i-1], back[i+1], back[i]]))
        b.face(band, steel)
    # Vertical strips follow the wrap around the cylinder.
    def sign_point(i, half):
        u, v = math.cos(i*math.pi/12), half*math.sin(i*math.pi/12)
        return outer[(half*i) % 24], (u, v)
    for i in range(12):
        pair = [sign_point(i, -1), sign_point(i+1, -1), sign_point(i+1, 1), sign_point(i, 1)]
        coords = dict(pair)
        face = b.face(list(coords), white, material=0, textured=True)
        for corner in face.loops:
            u, v = coords[corner.vert]
            corner[b.uv].uv = ((96+36+25*u)/256, 1-(290+21+14.7*v+4*u)/512)
    finish()

    # Each leaf is a closed curved panel with a split, raised Poké Ball.
    # Rotate it behind the wall around the drum axis as the game opens it.
    for side in (-1, 1):
        b = Builder('shop.door.' + ('left' if side < 0 else 'right'))
        def panel(u, z, r):
            return polar(side*arc*u, r, sill+z)
        def band(u0, u1, z0, z1, r, colour):
            b.face([panel(u0, z0, r), panel(u1, z0, r), panel(u1, z1, r), panel(u0, z1, r)], colour)
        for j in range(3):
            u0, u1 = j/3, (j+1)/3
            band(u0, u1, 0, 26, 30, lilac if side > 0 else pearl)
            band(u0, u1, 0, 26, 28.5, steel)
            band(u0, u1, 0, 1.5, 30.15, steel)
            band(u0, u1, 24, 26, 30.15, white)
            for z in (0, 26):
                b.face([panel(u0, z, 28.5), panel(u1, z, 28.5), panel(u1, z, 30), panel(u0, z, 30)], steel)
        for u in (0, 1):
            b.face([panel(u, 0, 28.5), panel(u, 0, 30), panel(u, 26, 30), panel(u, 26, 28.5)], ink)
        band(0, .05, 0, 26, 30.2, steel)
        band(.86, 1, 0, 26, 30.2, glass)
        def medallion(radius, depth):
            return [panel(math.sin(j*math.pi/8)*radius/11.8,
                          12.5+math.cos(j*math.pi/8)*radius, depth) for j in range(9)]
        rings = [medallion(r, depth) for r, depth in [(9, 30.3), (8, 30.9), (3, 31.3), (1.9, 31.6)]]
        hub = panel(0, 12.5, 31.65)
        for j in range(8):
            tint = (228, 16, 32) if j < (6 if side > 0 else 2) else white
            for lo, hi, colour in zip(rings, rings[1:], [ink, tint, ink]):
                b.face([lo[j], lo[j+1], hi[j+1], hi[j]], colour)
            b.face([rings[-1][j], rings[-1][j+1], hub], pearl)
        obj = finish()
        # In Blender, rotating either object's local Z now follows
        # exactly the same track as in the 3DS renderer.
        obj['leaf'] = side
        obj['track'] = [*pivot, arc]
    return list(model['door'])


# Shared with the live digit quads via the exported model header.
MULTIPLIER_OFFSET = (3., 3.5, 5.)
MULTIPLIER_YAW = math.radians(8)


def multiplier_sign(collection):
    """Blue post and bevel around the two live digits above the right switch."""
    b = Builder('bonus.sign')

    def ring(x0, x1, z0, z1, setback, radius):
        return [b.vert(x, 215 + (19 - z) * .5 - setback, z)
                for x, z in rounded_rect((x0, z0, x1, z1), [radius] * 4, step=.7)]

    rear = ring(150, 166, 18, 28, 2.5, 1.8)
    front = ring(150, 166, 18, 28, .5, 1.8)
    inset = ring(150.7, 165.3, 18.7, 27.3, 0, 1.8)
    b.strip(rear, front, CABINET_WALL)
    b.strip(front, inset, GUIDE_TOP)
    b.face(front, CABINET_WALL)
    b.face(rear, CABINET_WALL)
    dx, dy, dz = MULTIPLIER_OFFSET
    for v in b.bm.verts:
        # Turn the panel towards the centre of the board about the post.
        # Blender mirrors board Y, so positive board yaw is clockwise here.
        x, y = v.co.x - 158, -v.co.y - 215
        c, s = math.cos(MULTIPLIER_YAW), math.sin(MULTIPLIER_YAW)
        v.co.x = 158 + dx + c*x - s*y
        v.co.y = -(215 + dy + s*x + c*y)
        v.co.z += dz

    # Set the post into the green lip just above the multiplier target.
    # A short foot follows the diagonal rather than hanging over the lane.
    def post(z, w, d):
        return [b.vert(158 + dx + x, 215 + dy + y, z)
                for x, y in ((-w, -d), (w, -d), (w, d), (-w, d))]

    base = post(12.5, 1.45, .90)
    collar = post(14.2, 1.45, .90)
    shaft = post(14.6, 1., .75)
    top = post(19 + dz, 1., .75)
    b.strip(base, collar, CABINET_WALL)
    b.strip(collar, shaft, GUIDE_TOP)
    b.strip(shaft, top, GUIDE_SIDE)
    return b.finish('other', collection)


def guide_lights(model):
    """Small inset targets with a dark bezel and a raised amber lens."""
    lights = []
    for i, (x, y, _) in enumerate(D['buttons']):
        b = Builder(f'button.{i:02d}')
        diagonal = x < 90
        angle = -math.pi / 4 if diagonal else 0
        tx, ty = math.cos(angle), math.sin(angle)
        nx, ny = -ty, tx
        # The angled guide foreshortens the lens. Centre each mounting
        # behind its face, with the back embedded in the guide.
        width = 4.65 if diagonal else 3.8
        side = 0 if diagonal else 1 if x > 131 else 2
        if side == 1:
            x -= .5
            y += 1.8
        elif side == 2:
            y += 1.25

        def vertex(u, v, depth):
            return b.vert(x + u*tx + (.42*v + depth)*nx,
                          y + PROJECT*6 + u*ty + (.42*v + depth)*ny, 5.5 - v)

        def ring(r, depth, cx=0., cy=0.):
            return [vertex(width*(cx + r*math.cos(j*math.tau/24)),
                           3.95*(cy + r*math.sin(j*math.tau/24)), depth)
                    for j in range(24)]

        base = ring(1., -3.)
        bezel = ring(1., -.72)
        rim = ring(.88, -.34)
        glass = ring(.77, -.31)
        inner = ring(.60, .12)
        shine = ring(.23, .42, -.19, -.19)
        b.strip(base, bezel, CABINET_WALL)
        b.strip(bezel, rim, (38, 67, 133))
        b.strip(rim, glass, (25, 30, 70))
        b.strip(glass, inner, (232, 103, 8))
        b.strip(inner, shine, (255, 188, 18))
        b.face(shine, (255, 251, 191))
        # Untextured geometry. U identifies the switch and V encodes
        # how much light reaches each ring, including the metal lip.
        for points, gain in ((base, 0), (bezel, .04), (rim, .22),
                             (glass, .62), (inner, 1.), (shine, 1.)):
            for point in points:
                for loop in point.link_loops:
                    loop[b.uv].uv = (4 + side, gain)
        obj = b.finish('guides', model)
        obj['lamp'] = True
        lights.append(obj)
    return lights


def pockets(model):
    """Two-tone kickback wells. Their blue insert sits just under the
    rim so the front wall cannot hide it in the perspective view."""
    clear(model, ('pocket_floors',))
    b = Builder('pocket_floors')
    for mirror in (False, True):
        def point(x, y, z):
            return b.vert(240-x if mirror else x, y, z)
        for x0, x1, z, tint in [(24, 30, 9, CABINET_WALL), (30, 40, 9, GUIDE_SIDE)]:
            y0, y1 = 391+(x0-24)*.55, 391+(x1-24)*.55
            a, c = point(x0, y0, z), point(x1, y1, z)
            d, e = point(x0, 405, z), point(x1, 405, z)
            # Both blue inserts have the same left-to-right print.
            if mirror:
                tint = GUIDE_SIDE if x0 == 24 else CABINET_WALL
            b.face([a, c, e, d], tint)
            b.face([d, e, point(x1, 411, z), point(x0, 411, z)], CABINET_WALL)
            b.face([a, c, point(x1, y1, 0), point(x0, y0, 0)], CABINET_WALL)
    b.finish('guides', model)


def indicators(model):
    # An extra frame cuts through the central ball while the map is off.
    clear(model, ('screen_frame',))
    # Keep the original arrow outlines and UVs. The lower bevel
    # strips are hidden at game scale. Retain one bevel and a vertical
    # edge so the live layer still wraps around the raised inserts.
    arrow = model.objects['arrows']
    bm = bmesh.new()
    bm.from_mesh(arrow.data)
    if len({round(v.co.z, 3) for v in bm.verts}) == 6:
        bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=.001)
        bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z < 0], context='VERTS')
        for v in bm.verts:
            if v.co.z < .1:
                v.co.z = -arrow.location.z
        bm.normal_update()
        bm.to_mesh(arrow.data)
    bm.free()


def build(scene_json, name='ruby', parts=('guides', 'cabinet', 'ramps', 'shop')):
    """(Re)builds the named parts into the 'model' collection."""
    load(scene_json)
    MATERIALS[:] = [bpy.data.materials[m] for m in ('top', 'side', 'ramp', 'live')]
    model = collection('model')
    made = {}
    import machine
    indicators(model)
    if 'guides' in parts:
        clear(model, ('guide', 'slingshot', 'lane_post'))
        made['guides'] = guides(model, name)
        clear(model, ('button',))
        guide_lights(model)
    if 'cabinet' in parts:
        clear(model, ('cabinet',))
        made['cabinet'] = cabinet(model)
        pockets(model)
        clear(model, ('machine.',))
        made['machine'] = machine.build(model, Builder)
    if 'shop' in parts:
        place_shop(name)
    if 'ramps' in parts:
        clear(model, ('ramp',))
        made['ramps'] = ramps(model, name)
    # Keep the session's preview images in sync with the C texture, when the
    # session has them (scene.py's build makes them; ruby.blend keeps none:
    # they are the game's art, see save_without_images).
    for key in ('floor_shown', 'live_floor'):
        image = bpy.data.images.get(key)
        if image is None:
            continue
        buf = np.array(image.pixels[:], np.float32).reshape(image.size[1], 256, 4)
        buf[::-1][:D['L'], :, :3] = np.array(D['floor_shown']).reshape(-1, 256, 3) / 255.
        image.pixels.foreach_set(buf.ravel())
    sys.path.insert(0, HERE)
    from hd import redraw
    art = bpy.data.images.get('art')
    if art is not None:
        pixels = np.array(art.pixels[:], dtype=np.float32).reshape(1024, 512, 4)
        rgb = np.array(cabinet_art(name), np.uint8).reshape(D['L'], 256, 3)
        pixels[::-1][:2*D['L'], :, :3] = redraw(rgb) / 255.
        art.pixels.foreach_set(pixels.ravel())
    detail = bpy.data.images.get('ramp_art')
    if detail is not None:
        if tuple(detail.size) != (512, 512):
            detail.scale(512, 512)
        rgba = np.ones((512, 512, 4), np.float32)
        rgba[::-1, :, :3] = redraw(detail_art(name)) / 255.
        detail.pixels.foreach_set(rgba.ravel())
    return {k: {o.name: sum(len(p.vertices) - 2 for p in o.data.polygons) for o in v} for k, v in made.items()}


def shot(path, eye, target, size=(1100, 900), lens=50.0, ortho=None):
    """A render of the scene as it is (board coordinates: eye and target as
    x, y, z), for looking at the work from the MCP session."""
    scene = bpy.context.scene
    cam = bpy.data.objects.get('shot_camera')
    if cam is None:
        cam = bpy.data.objects.new('shot_camera', bpy.data.cameras.new('shot_camera'))
        collection('reference').objects.link(cam)
        sun = bpy.data.objects.new('shot_sun', bpy.data.lights.new('shot_sun', 'SUN'))
        sun.data.energy = 3.0
        sun.rotation_euler = (math.radians(40), math.radians(-18), 0)
        collection('reference').objects.link(sun)
        world = scene.world or bpy.data.worlds.new('world')
        scene.world = world
        world.use_nodes = True
        world.node_tree.nodes['Background'].inputs['Color'].default_value = (0.25, 0.25, 0.27, 1)
        world.node_tree.nodes['Background'].inputs['Strength'].default_value = 1.6
    e, t = Vector((eye[0], -eye[1], eye[2])), Vector((target[0], -target[1], target[2]))
    cam.location = e
    cam.rotation_euler = (t - e).to_track_quat('-Z', 'Y').to_euler()
    cam.data.clip_end = 5000
    cam.data.type = 'ORTHO' if ortho else 'PERSP'
    if ortho:
        cam.data.ortho_scale = ortho
    cam.data.lens = lens
    scene.camera = cam
    scene.render.engine = 'BLENDER_EEVEE'
    scene.render.resolution_x, scene.render.resolution_y = size
    scene.render.resolution_percentage = 100
    scene.render.filepath = path
    scene.view_settings.view_transform = 'Standard'
    bpy.ops.render.render(write_still=True)
    return path


def save_without_images(path):
    """Save the scene to path as a copy without its images, the render
    output's path or the file browsers' folders: the images are made from the
    game's art (the player's ROM) and a build makes them again; the paths are
    this computer's. The session keeps them. Images nothing uses are not
    written, and relative paths are kept as they are written (a copy saved
    elsewhere would make them name the folders above it)."""
    trees = [m.node_tree for m in bpy.data.materials if m.node_tree]
    trees += [w.node_tree for w in bpy.data.worlds if w.node_tree] + list(bpy.data.node_groups)
    nodes = [(n, n.image) for t in trees for n in t.nodes if getattr(n, 'image', None)]
    fake = [(i, i.use_fake_user) for i in bpy.data.images]
    paths = [(sc.render, 'filepath', sc.render.filepath) for sc in bpy.data.scenes]
    for screen in bpy.data.screens:
        for area in screen.areas:
            for space in area.spaces:
                params = getattr(space, 'params', None) if space.type == 'FILE_BROWSER' else None
                if params is not None:
                    paths.append((params, 'directory', params.directory))
    for n, _ in nodes:
        n.image = None
    for i, _ in fake:
        i.use_fake_user = False
    for owner, key, _ in paths:
        # (the whole buffer written over first: what follows its end is saved too)
        setattr(owner, key, b'/' * 4000 if isinstance(getattr(owner, key), bytes) else '/' * 4000)
        setattr(owner, key, b'//' if isinstance(getattr(owner, key), bytes) else '//')
    try:
        bpy.ops.wm.save_as_mainfile(filepath=os.path.abspath(path), copy=True, compress=True,
                                    relative_remap=False)
    finally:
        for n, image in nodes:
            n.image = image
        for i, f in fake:
            i.use_fake_user = f
        for owner, key, value in paths:
            setattr(owner, key, value)


if __name__ == '__main__':
    source, output = sys.argv[sys.argv.index('--') + 1:]
    build(source)
    save_without_images(output)
