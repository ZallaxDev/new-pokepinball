"""The modelled 3D table of a board, built in Blender from gen_table.py's
scene data (the collision map's outlines, the ramps, the art's colours).

blender -b --python scene.py -- SCENE.json OUT.h PREVIEW_DIR [NAME]

Board space: x right, y down the table, z up (pixels). Blender has y up the
table: a point (x, y, z) of the board is (x, -y, z) here.

- The relief: everything the ball cannot reach, one piece extruded from the
  outline where the ball's radius ends (walls, guides, slingshots, posts:
  WALL_HEIGHT; the cabinet: CABINET_HEIGHT), its edges bevelled.
- The ramps: a plate following their height field, cut along their smooth
  outline, with tube rails along its sides.
- Models: the Pokémon Mart.

Tops carry the art reduced to its main colours as a texture (planar, the
board's own coordinates); sides and models carry colours per vertex.
Written as C arrays (OUT.h) for 3ds_table.c, and rendered from several
angles into PREVIEW_DIR for review.
"""
import json
import math
import os
import sys

import bmesh
import bpy
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.dirname(HERE))
from shape import contours, sample, simplify  # noqa: E402

sys.path.insert(0, HERE)
import numpy as np  # noqa: E402
from hd import redraw  # noqa: E402
import shop_sheet  # noqa: E402

# The textures' scale over the board's pixels (HD redraws of the art).
TEXTURE_SCALE = 2
# Where the shop's sign goes in the playfield texture (spare rows).
SIGN_ROW = 476

args = sys.argv[sys.argv.index('--') + 1:]
scene_path, out_path, preview_dir = args[:3]
name = args[3] if len(args) > 3 else 'ruby'
data = json.load(open(scene_path))
LENGTH = data['length']
WALL_HEIGHT, CABINET_HEIGHT = data['wall_height'], data['cabinet_height']
BEVEL = 2.0
RAMP_PLATE = 2.5
# Modelled ramps: their top height and how long they take to rise (pixels).
RAMP_TOP, RAMP_RISE_LEN = 32.0, 70.0
# The Mart's wall height over the cabinet (door at the ramp's height, the
# sign above it).
MART_WALL = 40


def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)


MATERIALS = []
# The Mart's doorway (board frame): x, y, sill, outward normal, width, height.
DOOR = []


def slots(obj):
    """Material 0: tops (the playfield art texture), 1: sides and models
    (colours), 2: ramp tops (the ramp art texture), 3: live tops (the
    game's own floor as it draws it now: its lights)."""
    obj.data.materials.clear()
    for m in MATERIALS:
        obj.data.materials.append(m)



def pixel_loops(field):
    """Closed outlines of the pixels where field > 0 along their edges,
    exactly (pixel x spans x..x+1), straight runs as single edges."""
    inside = lambda x, y: 0 <= x < 256 and 0 <= y < LENGTH and field[y * 256 + x] > 0
    nexts = {}
    for y in range(LENGTH):
        for x in range(256):
            if not inside(x, y):
                continue
            # Edges with the pixel on their left (clockwise on screen).
            if not inside(x, y - 1):
                nexts.setdefault((x, y), []).append((x + 1, y))
            if not inside(x + 1, y):
                nexts.setdefault((x + 1, y), []).append((x + 1, y + 1))
            if not inside(x, y + 1):
                nexts.setdefault((x + 1, y + 1), []).append((x, y + 1))
            if not inside(x - 1, y):
                nexts.setdefault((x, y + 1), []).append((x, y))
    out = []
    while nexts:
        start = next(iter(nexts))
        loop, here, prev_dir = [start], start, None
        while True:
            options = nexts[here]
            if len(options) > 1 and prev_dir:
                # Where two pixels touch at a corner, keep to the same pixel:
                # turn the way that keeps the inside on the left.
                options.sort(key=lambda p: (prev_dir[0] * (p[1] - here[1]) - prev_dir[1] * (p[0] - here[0])))
            nxt = options.pop(0)
            if not options:
                del nexts[here]
            prev_dir = (nxt[0] - here[0], nxt[1] - here[1])
            here = nxt
            if here == start:
                break
            loop.append(here)
        # Straight runs: drop the points in the middle of one.
        n = len(loop)
        keep = [p for i, p in enumerate(loop)
                if (loop[i - 1][0] - p[0]) * (loop[(i + 1) % n][1] - p[1])
                != (loop[i - 1][1] - p[1]) * (loop[(i + 1) % n][0] - p[0])]
        if len(keep) >= 3:
            out.append(keep)
    return out


def fine_loops(field, k=4, blur=3.0, fine=None):
    """Smooth closed outlines of the pixels where field > 0: the mask at k
    times the resolution, softened by blur (fine cells), cut at half. The
    curves keep within a fraction of a pixel of the drawing's edges, without
    its steps. fine: a mask already at k times the resolution instead."""
    if fine is not None:
        return _fine_mask_loops(fine.astype(np.float32), k, blur)
    mask = (np.array(field, np.float32).reshape(LENGTH, 256) > 0).astype(np.float32)
    ys, xs = np.nonzero(mask)
    if not len(xs):
        return []
    # Only the mask's box (and a margin): contours walks every fine cell.
    x0, y0 = max(0, xs.min() - 2), max(0, ys.min() - 2)
    mask = mask[y0:ys.max() + 3, x0:xs.max() + 3]
    big = np.kron(mask, np.ones((k, k), np.float32))
    big = np.pad(big, 2 * k)
    radius = int(blur * 2) + 1
    kernel = np.exp(-np.arange(-radius, radius + 1) ** 2 / (2 * blur * blur))
    kernel /= kernel.sum()
    for axis in (0, 1):
        big = np.apply_along_axis(lambda r: np.convolve(r, kernel, mode='same'), axis, big)
    h, w = big.shape
    out = []
    for line in contours(big.ravel().tolist(), w, h, 0.5):
        pts = [((x - 2 * k) / k + x0, (y - 2 * k) / k + y0) for x, y in line]
        if len(pts) < 4:
            continue
        if pts[0] != pts[-1]:
            pts.append(pts[0])
        pts = simplify(pts, 0.3)
        if len(pts) >= 4:
            out.append(pts[:-1])
    return out


def _fine_mask_loops(big, k, blur):
    ys, xs = np.nonzero(big)
    if not len(xs):
        return []
    x0, y0 = max(0, xs.min() - 2 * k), max(0, ys.min() - 2 * k)
    big = np.pad(big[y0:ys.max() + 2 * k, x0:xs.max() + 2 * k], 2 * k)
    radius = int(blur * 2) + 1
    kernel = np.exp(-np.arange(-radius, radius + 1) ** 2 / (2 * blur * blur))
    kernel /= kernel.sum()
    for axis in (0, 1):
        big = np.apply_along_axis(lambda r: np.convolve(r, kernel, mode='same'), axis, big)
    h, w = big.shape
    out = []
    for line in contours(big.ravel().tolist(), w, h, 0.5):
        pts = [((x - 2 * k + x0) / k, (y - 2 * k + y0) / k) for x, y in line]
        if len(pts) < 4:
            continue
        if pts[0] != pts[-1]:
            pts.append(pts[0])
        pts = simplify(pts, 0.25)
        if len(pts) >= 4:
            out.append(pts[:-1])
    return out



def filled(field, largest=40):
    """field with its enclosed holes of up to largest pixels filled (the
    highlights painted inside a ramp are part of it)."""
    out = list(field)
    seen = [False] * (256 * LENGTH)
    for start in range(256 * LENGTH):
        if field[start] > 0 or seen[start]:
            continue
        region, queue, edge = [start], [start], False
        seen[start] = True
        while queue:
            i = queue.pop()
            x, y = i % 256, i // 256
            for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                if not (0 <= nx < 256 and 0 <= ny < LENGTH):
                    edge = True
                    continue
                j = ny * 256 + nx
                if field[j] <= 0 and not seen[j]:
                    seen[j] = True
                    region.append(j)
                    queue.append(j)
        if not edge and len(region) <= largest:
            for i in region:
                out[i] = 1.0
    return out



def curve_object(name, outlines, bottom, top, bevel):
    """A filled 2D curve of the outlines (holes by nesting), extruded from
    bottom to top with rounded edges, as a mesh."""
    curve = bpy.data.curves.new(name, 'CURVE')
    curve.dimensions = '2D'
    curve.fill_mode = 'BOTH'
    curve.extrude = (top - bottom) / 2 - bevel
    curve.bevel_depth = bevel
    curve.bevel_resolution = 1
    # The bevel rounds outwards: the outline goes in by as much, so the
    # piece's outer edge is the outline.
    curve.offset = -1.5 * bevel
    curve.resolution_u = 1
    for loop in outlines:
        spline = curve.splines.new('POLY')
        spline.points.add(len(loop) - 1)
        for i, (x, y) in enumerate(loop):
            spline.points[i].co = (x, -y, 0, 1)
        spline.use_cyclic_u = True
    obj = bpy.data.objects.new(name, curve)
    bpy.context.collection.objects.link(obj)
    obj.location.z = (top + bottom) / 2
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.convert(target='MESH')
    obj.select_set(False)
    # Outward faces whatever way the outlines run (tops up).
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
    # Where thin parts fold (the bevel's inset meets itself) the mesh is not
    # closed and recalc can turn whole pieces inside out: the flat top and
    # bottom face the way their height says.
    for f in bm.faces:
        f.normal_update()
        zs = [v.co.z for v in f.verts]
        if abs(f.normal.z) > 0.9 and max(zs) - min(zs) < 1e-3:
            if (zs[0] > 0) != (f.normal.z > 0):
                f.normal_flip()
    bm.to_mesh(obj.data)
    bm.free()
    return obj



# The plastic's colours: the cabinet's inner walls deep indigo, its outer rim its
# pink darkened; the guides one mid blue, their sides deeper; other pieces
# (slingshots) their drawing's colour, their sides darker.
CABINET_WALL = (26, 36, 130)
GUIDE_TOP = (72, 148, 242)
GUIDE_SIDE = (54, 122, 238)
SLINGSHOT = (226, 66, 86)


def is_guide_blue(c):
    return c is not None and c[2] > 120 and c[2] > c[0] + 60 and c[2] >= c[1]


def side_colour(x, y, plain):
    if plain is not None and is_guide_blue(plain):
        return GUIDE_SIDE
    if plain is not None:
        return tuple(int(v * 0.72) for v in plain)
    if x < 1.5 or x > 254.5 or y > data['floor_end'] - 1.5 or y < 1.5:
        return tuple(int(v * 0.72) for v in data['backdrop'])
    return CABINET_WALL


def paint(obj, art, field, texture_tops, top_material=0):
    """Per-corner colours (sides) and planar UVs (tops: the board's art)."""
    slots(obj)
    mesh = obj.data
    colours = mesh.color_attributes.new('Col', 'BYTE_COLOR', 'CORNER')
    uv = mesh.uv_layers.new(name='UV')
    plain = None
    if not texture_tops:
        # A plain piece: one colour, the most common of the drawing's
        # pixels under its own top (not its box's: neighbours share it).
        from mathutils.geometry import intersect_point_tri_2d
        mesh.calc_loop_triangles()
        tris = []
        for tri in mesh.loop_triangles:
            if mesh.polygons[tri.polygon_index].normal.z > 0.95:
                pts = [mesh.vertices[i].co.xy.copy() for i in tri.vertices]
                tris.append((pts, min(p.x for p in pts), max(p.x for p in pts),
                             min(p.y for p in pts), max(p.y for p in pts)))
        counts = {}
        original = data['floor_original']
        for pts, ax, bx, ay, by in tris:
            for y in range(max(0, int(-by)), min(LENGTH, int(-ay) + 1)):
                for x in range(max(0, int(ax)), min(256, int(bx) + 1)):
                    c = original[y * 256 + x]
                    if c and intersect_point_tri_2d(Vector((x + 0.5, -y - 0.5)), *pts):
                        counts[tuple(c)] = counts.get(tuple(c), 0) + 1
        # Its body's colour, not its highlights nor its painted dark faces:
        # the saturated, bright colours when it has some.
        vivid = {c: n for c, n in counts.items() if (max(c) - min(c)) >= 0.5 * max(c) and max(c) >= 150}
        counts = vivid or counts
        plain = max(counts, key=counts.get) if counts else tuple(data['backdrop'])
        # The plastic: the slingshots red, everything else
        # standing in the table the guides' blue (thin posts whose drawing
        # is mostly their outline included).
        top_area = sum(counts.values())
        red = plain[0] > 180 and plain[0] > plain[1] + 80 and plain[0] > plain[2] + 60
        plain = SLINGSHOT if red and top_area > 60 else GUIDE_TOP
    for poly in mesh.polygons:
        # The bevel's slopes are part of the top (its colour or art), the
        # upright faces the sides.
        rising = poly.normal.z > 0.35
        top = rising and texture_tops
        for li in poly.loop_indices:
            v = mesh.vertices[mesh.loops[li].vertex_index].co
            x, y = v.x, -v.y
            uv.data[li].uv = (x / 256, 1 - y / 512)
            if top:
                colours.data[li].color = (1, 1, 1, 1)
            else:
                c = plain if rising and plain is not None else side_colour(x, y, plain)
                colours.data[li].color = (c[0] / 255, c[1] / 255, c[2] / 255, 1)
        poly.material_index = top_material if top else 1



def cut_pockets(obj, top):
    """The kickback pockets (gen_table.py) cut out of a level with their
    exact outline: straight edges, sharp corners, upright sides."""
    for hole in data.get('pockets') or []:
        field = [-1.0] * (256 * LENGTH)
        for x, y in hole:
            field[y * 256 + x] = 1.0
        for loop in pixel_loops(field):
            bm = bmesh.new()
            low = [bm.verts.new((x, -y, -2)) for x, y in loop]
            high = [bm.verts.new((x, -y, top + 2)) for x, y in loop]
            bm.faces.new(low[::-1])
            bm.faces.new(high)
            for i in range(len(loop)):
                j = (i + 1) % len(loop)
                bm.faces.new((low[i], low[j], high[j], high[i]))
            mesh = bpy.data.meshes.new('pocket')
            bmesh.ops.recalc_face_normals(bm, faces=bm.faces[:])
            bm.to_mesh(mesh)
            bm.free()
            cutter = bpy.data.objects.new('pocket', mesh)
            bpy.context.collection.objects.link(cutter)
            cut = obj.modifiers.new('pocket', 'BOOLEAN')
            cut.operation = 'DIFFERENCE'
            cut.object = cutter
            bpy.context.view_layer.objects.active = obj
            bpy.ops.object.modifier_apply(modifier=cut.name)
            bpy.data.objects.remove(cutter)


BUTTON_HEIGHT = 2.5


def button_models():
    """The round lights at the guides' ends (gen_table.py buttons): short
    yellow studs on whatever they stand on, their rims the drawing's brown."""
    out = []
    for x, y, r in data.get('buttons') or []:
        i = int(y) * 256 + int(x)
        base = (CABINET_HEIGHT if data['cabinet'][i] > 0 else WALL_HEIGHT if data['walls'][i] > 0 else 0.0)
        if base == WALL_HEIGHT and name in GUIDE_HEIGHTS:
            base = guide_height(y)
        bm = bmesh.new()
        bmesh.ops.create_cone(bm, cap_ends=True, segments=12, radius1=r, radius2=r * 0.85,
                              depth=BUTTON_HEIGHT)
        bmesh.ops.translate(bm, verts=bm.verts[:], vec=(x, -y, base + BUTTON_HEIGHT / 2))
        mesh = bpy.data.meshes.new('button')
        bm.to_mesh(mesh)
        bm.free()
        obj = bpy.data.objects.new('button', mesh)
        bpy.context.collection.objects.link(obj)
        slots(obj)
        colours = mesh.color_attributes.new('Col', 'BYTE_COLOR', 'CORNER')
        uv = mesh.uv_layers.new(name='UV')
        for poly in mesh.polygons:
            rgb = (255, 214, 0) if poly.normal.z > 0.7 else (181, 99, 8)
            for li in poly.loop_indices:
                colours.data[li].color = tuple(c / 255 for c in rgb) + (1,)
                uv.data[li].uv = (0, 0)
            poly.material_index = 1
        out.append(obj)
    return out


def pocket_floors():
    """The kickback pockets' floors, flat in their colour (the art's
    darker blue in them is the shade the walls cast, which the model has)."""
    bm = bmesh.new()
    for hole, rgb in zip(data.get('pockets') or [], data.get('pocket_colours') or []):
        if not rgb:
            continue
        cells = set(map(tuple, hole))
        for y in sorted({p[1] for p in cells}):
            xs = sorted(x for x, yy in cells if yy == y)
            start = prev = xs[0]
            for x in xs[1:] + [None]:
                if x is not None and x == prev + 1:
                    prev = x
                    continue
                f = bm.faces.new([bm.verts.new(v) for v in ((start, -y, 0.05), (start, -y - 1, 0.05),
                                                            (prev + 1, -y - 1, 0.05), (prev + 1, -y, 0.05))])
                f.material_index = 1
                if x is not None:
                    start = prev = x
    if not bm.faces:
        bm.free()
        return []
    for f in bm.faces:
        f.normal_update()
        if f.normal.z < 0:
            f.normal_flip()
    mesh = bpy.data.meshes.new('pocket_floors')
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new('pocket_floors', mesh)
    bpy.context.collection.objects.link(obj)
    coloured(obj, tuple(next(c for c in data['pocket_colours'] if c)))
    return [obj]



# The guides' heights: the slingshots and the flipper guides low, everything above them
# (the posts, the guides round the top) tall. Board rows from LOW_FROM down
# are the low ones.
GUIDE_HEIGHTS = {'ruby': (8.5, 19.0, 345)}


def guide_height(y):
    low, high, low_from = GUIDE_HEIGHTS[name]
    return low if y >= low_from else high


def relief():
    """The walls' and the cabinet's levels, each split into its separate
    pieces, the art on top of each."""
    parts = []
    for name_, field, top in (('walls', data['walls'], WALL_HEIGHT), ('cabinet', data['cabinet'], CABINET_HEIGHT)):
        if name_ == 'cabinet' and name in SLABS:
            # The board's own cabinet within the slab's outline (its
            # rounded corners).
            box, radii = SLABS[name]
            field = [v if inside_rounded(i % 256 + 0.5, i // 256 + 0.5, box, radii) else -1.0
                     for i, v in enumerate(field)]
        if data.get('ball_clearance'):
            # Never into where the ball rolls.
            field = [min(v, c + BALL_CUT) for v, c in zip(field, data['ball_clearance'])]
        outlines = fine_loops(field, blur=7.0)
        obj = curve_object(name_, outlines, 0, top, BEVEL)
        cut_pockets(obj, top)
        bpy.context.view_layer.objects.active = obj
        obj.select_set(True)
        bpy.ops.object.mode_set(mode='EDIT')
        bpy.ops.mesh.separate(type='LOOSE')
        bpy.ops.object.mode_set(mode='OBJECT')
        pieces = list(bpy.context.selected_objects)
        for piece in pieces:
            piece.select_set(False)
            if not piece.data.vertices:
                bpy.data.objects.remove(piece)
                continue
            if name_ == 'walls' and name in GUIDE_HEIGHTS:
                # The heights by kind of piece: its top (and
                # the bevel's upper ring) moved to it.
                ys_ = [-v.co.y for v in piece.data.vertices]
                h = guide_height(sum(ys_) / len(ys_))
                for v in piece.data.vertices:
                    if v.co.z > WALL_HEIGHT / 2:
                        v.co.z += h - WALL_HEIGHT
            area = sum(p.area for p in piece.data.polygons if p.normal.z > 0.95)
            # The cabinet's top wears its drawing; the pieces standing in the
            # table (guides, slingshots, posts) are plain plastic in their
            # drawing's main colour.
            paint(piece, data['floor_art'], field, name_ == 'cabinet')
            parts.append(piece)
    return parts


def _extended_heights():
    """The ramp cells' heights, carried two cells past each ramp's edge (so
    the plate stays level up to its smooth outline, which may pass beyond
    the cells)."""
    heights = [list(r) for r in data['ramp_heights']]
    rows, cols = len(heights), len(heights[0])
    for _ in range(2):
        grown = [list(r) for r in heights]
        for y in range(rows):
            for x in range(cols):
                if heights[y][x]:
                    continue
                around = [heights[yy][xx] for yy in range(max(0, y - 1), min(rows, y + 2))
                          for xx in range(max(0, x - 1), min(cols, x + 2)) if heights[yy][xx]]
                if around:
                    grown[y][x] = max(around)
        heights = grown
    return heights


EXTENDED = None


def ramp_height(x, y):
    """The ramps' height at a board point, bilinear over the cells' heights
    (the highest cell around, as the renderer's corners)."""
    global EXTENDED
    if EXTENDED is None:
        EXTENDED = _extended_heights()
    heights, cell = EXTENDED, data['ramp_cell']
    rows, cols = len(heights), len(heights[0])

    def corner(cx, cy):
        best = 0
        for dy in (-1, 0):
            for dx in (-1, 0):
                yy, xx = cy + dy, cx + dx
                if 0 <= yy < rows and 0 <= xx < cols:
                    best = max(best, heights[yy][xx])
        return best

    fx, fy = x / cell, y / cell
    cx, cy = int(fx), int(fy)
    tx, ty = fx - cx, fy - cy
    return ((corner(cx, cy) * (1 - tx) + corner(cx + 1, cy) * tx) * (1 - ty)
            + (corner(cx, cy + 1) * (1 - tx) + corner(cx + 1, cy + 1) * tx) * ty)


def catmull(points, step=2.0):
    """A smooth curve through the points (Catmull-Rom), sampled every ~step."""
    pts = [points[0]] + list(points) + [points[-1]]
    out = []
    for i in range(1, len(pts) - 2):
        p0, p1, p2, p3 = pts[i - 1], pts[i], pts[i + 1], pts[i + 2]
        n = max(1, int(math.hypot(p2[0] - p1[0], p2[1] - p1[1]) / step))
        for k in range(n):
            t = k / n
            out.append(tuple(0.5 * ((2 * p1[j]) + (-p0[j] + p2[j]) * t + (2 * p0[j] - 5 * p1[j] + 4 * p2[j] - p3[j]) * t * t
                                    + (-p0[j] + 3 * p1[j] - 3 * p2[j] + p3[j]) * t * t * t) for j in range(len(p1))))
    out.append(points[-1])
    return out


def ramp_strokes():
    """Each modelled ramp's centre line (samples), height and width at
    each sample, and whether it has rails."""
    strokes = []
    for path in data['ramp_paths']:
        line = catmull(path['points'])
        caps = [not path['floor'][0] and path.get('door_end') != 0,
                not path['floor'][1] and path.get('door_end') != -1]
        length = [0.0]
        for a, b in zip(line, line[1:]):
            length.append(length[-1] + math.hypot(b[0] - a[0], b[1] - a[1]))
        total = length[-1]
        heights = []
        for s_ in length:
            h = RAMP_TOP
            if path['floor'][0]:
                h = min(h, RAMP_TOP * smooth(s_ / RAMP_RISE_LEN))
            if path['floor'][1]:
                h = min(h, RAMP_TOP * smooth((total - s_) / RAMP_RISE_LEN))
            heights.append(h)
        # Width per sample: the path's own, or eased between its points'.
        if 'widths' in path:
            knots = [0.0]
            for a_, b_ in zip(path['points'], path['points'][1:]):
                knots.append(knots[-1] + math.hypot(b_[0] - a_[0], b_[1] - a_[1]))
            scale = total / (knots[-1] or 1)
            widths = []
            for s_ in length:
                t = s_ / scale
                k = max(0, min(len(knots) - 2, next((i for i in range(len(knots) - 1) if knots[i + 1] >= t),
                                                    len(knots) - 2)))
                f = (t - knots[k]) / ((knots[k + 1] - knots[k]) or 1)
                widths.append(path['widths'][k] * (1 - f) + path['widths'][k + 1] * f)
        else:
            widths = [path['width']] * len(line)
        # The ends left up high are rounded, as drawn: the stroke goes on a
        # half width, narrowing as a half circle.
        for first, cap in ((True, caps[0]), (False, caps[1])):
            if not cap:
                continue
            i, j = (0, 1) if first else (-1, -2)
            (ex, ey), (px, py) = line[i], line[j]
            d = math.hypot(ex - px, ey - py) or 1
            ux, uy, r = (ex - px) / d, (ey - py) / d, widths[i] / 2
            extra = []
            for k in range(1, 9):
                t = r * k / 8
                extra.append(((ex + ux * t, ey + uy * t), heights[i], 2 * math.sqrt(max(0.0, r * r - t * t))))
            if first:
                extra.reverse()
                line = [e[0] for e in extra] + line
                heights = [e[1] for e in extra] + heights
                widths = [e[2] for e in extra] + widths
            else:
                line = line + [e[0] for e in extra]
                heights = heights + [e[1] for e in extra]
                widths = widths + [e[2] for e in extra]
        strokes.append((line, heights, widths, path.get('rails', True)))
    return strokes


def trim_under_ramps():
    """Where a ramp comes down too low to clear the guides under it, the
    guides end under the ramp (the original draws the ramp over their tips):
    the raised fields are lowered under its plate there."""
    if not data.get('ramp_paths'):
        return
    if data.get('ramp_drawing'):
        # Traced ramps: their drawing, where its top is not clear of a guide.
        heights = stroke_heights()
        for i, c in enumerate(data['ramp_drawing']):
            if c is None or heights[i] >= WALL_HEIGHT + 2:
                continue
            x, y = i % 256, i // 256
            for yy in range(max(0, y - 1), min(LENGTH, y + 2)):
                for xx in range(max(0, x - 1), min(256, x + 2)):
                    for key in ('walls', 'cabinet'):
                        data[key][yy * 256 + xx] = min(data[key][yy * 256 + xx], -1.5)
        return
    for line, heights, widths, _ in ramp_strokes():
        for (x, y), h, w in zip(line, heights, widths):
            if h >= WALL_HEIGHT + RAMP_PLATE + 2:
                continue
            r = w / 2 + 1.5
            for yy in range(int(y - r), int(y + r) + 2):
                for xx in range(int(x - r), int(x + r) + 2):
                    if 0 <= xx < 256 and 0 <= yy < LENGTH and math.hypot(xx - x, yy - y) <= r:
                        for key in ('walls', 'cabinet'):
                            i = yy * 256 + xx
                            data[key][i] = min(data[key][i], -1.5)



def smooth(t):
    t = max(0.0, min(1.0, t))
    return t * t * (3 - 2 * t)


# The ramps' green edges stand this high over their plate, as walls; the
# plate's sides go RAMP_SKIRT down from its top.
RAMP_SKIRT = 9.0
# Plain plastic: an orange floor, green edges and sides
# (its sides nearly the lips' bright green).
RAMP_FLOOR, RAMP_RAIL, RAMP_SIDE = (246, 156, 44), (92, 200, 80), (82, 186, 70)


_STROKE_HEIGHTS = []


def stroke_heights():
    if not _STROKE_HEIGHTS:
        _STROKE_HEIGHTS.append(_stroke_heights())
    return _STROKE_HEIGHTS[0]


def _stroke_heights():
    """The ramps' height per pixel of their drawing: the strokes' profile
    (ramp_strokes) where they reach, the nearest reached pixel's elsewhere."""
    drawing = data['ramp_drawing']
    heights = np.full(256 * LENGTH, -1.0)
    for line, hs, widths, _ in ramp_strokes():
        for (cx, cy), h, w in zip(line, hs, widths):
            r = w / 2 + 3
            for y in range(max(0, int(cy - r)), min(LENGTH, int(cy + r) + 2)):
                for x in range(max(0, int(cx - r)), min(256, int(cx + r) + 2)):
                    if (x + 0.5 - cx) ** 2 + (y + 0.5 - cy) ** 2 <= r * r:
                        heights[y * 256 + x] = max(heights[y * 256 + x], h)
    # Out from there over the drawing and a little past it (its outline's
    # vertices stand on its edge), then smoothed.
    queue = [i for i in range(256 * LENGTH) if heights[i] >= 0]
    for _ in range(40):
        nxt = []
        for i in queue:
            x, y = i % 256, i // 256
            for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                j = ny * 256 + nx
                if 0 <= nx < 256 and 0 <= ny < LENGTH and heights[j] < 0:
                    heights[j] = heights[i]
                    nxt.append(j)
        queue = nxt
    grid = np.maximum(heights, 0.0).reshape(LENGTH, 256)
    padded_ = np.pad(grid, 2, mode='edge')
    smooth_ = sum(padded_[dy:dy + LENGTH, dx:dx + 256] for dy in range(5) for dx in range(5)) / 25
    return smooth_.ravel()



# The ramps' lips: an orange plate between two thin green lips, its sides
# green.
RAMP_LIP_HEIGHT, RAMP_LIP_WIDTH = 3.0, 1.8


# The ramps: where the game's ball rolls on them (gen_table's ramp_channel:
# inside the ramp layer's walls, the ball's radius out from its centre's
# region; on the lower legs the GBA draws the plate a little off it, over
# what reads as its shadow) and the plate and rails as drawn (gen_table's
# ramp_drawing in RAMP_PLATE: the ramp layer's, its ends painted on the
# floor, and DRAWN_EXTRA where it meets the shop; its rails, the drawing's
# rail colours within RAIL_REACH pixels of the plate, their width). A
# foot's tip is painted on the floor (plate colour joined to the plate,
# left of PLATE_LANE_X where the launcher's lane has its own). A rail that
# leaves its plate is a wall on the floor (the floor's collision has it)
# and stays out.
RAMP_PLATE = {(255, 165, 8)}
DRAWN_EXTRA = {(214, 123, 8), (181, 99, 8)}
RAIL_REACH = 6
PLATE_LANE_X = 225
# The channel counts up at the top only within MART_DOOR pixels of the
# Mart's outline (the shop's arm runs into its door).
MART_DOOR = 24
CHANNEL_TOP = 4.0
# The ramp's shadow on the floor: these colours joined to it within
# SHADOW_REACH pixels of the channel.
RAMP_SHADOW = {(214, 123, 8), (181, 99, 8), (115, 82, 74)}
SHADOW_REACH = 3
# The plate's vertices at least every this many pixels (it slopes).
TRACE_GRID = 5.0


def _flood(seed, through, steps=None):
    """seed grown 4-connected through the through pixels (steps at most)."""
    n = 0
    while steps is None or n < steps:
        more = seed | (_grow(seed, 1) & through)
        if (more == seed).all():
            break
        seed, n = more, n + 1
    return seed


def ramp_shape():
    """The ramps' outline as a mask, TRACE_K cells per pixel."""
    k = TRACE_K
    layer = data['ramp_original']
    drawing = data['ramp_drawing']
    plate = np.array([(c is not None and tuple(c) in RAMP_PLATE)
                      or (layer[i] is not None and tuple(layer[i]) in DRAWN_EXTRA)
                      for i, c in enumerate(drawing)]).reshape(LENGTH, 256)
    rail = np.array([c is not None for c in drawing]).reshape(LENGTH, 256) & ~plate
    tip = np.array([c is not None and tuple(c) in RAMP_PLATE for c in data['floor_original']]).reshape(LENGTH, 256)
    tip[:, PLATE_LANE_X:] = False
    shape = _flood(_flood(plate, tip), rail, RAIL_REACH)
    channel = np.array(data['ramp_channel'], np.float32).reshape(LENGTH, 256) > 0
    # Up at the top (within CHANNEL_TOP of it) the drawing is the ramp (the
    # channel runs on past the hooks' ends, where the ball goes out of
    # sight), except into the shop.
    cell = data['ramp_cell']
    heights = np.array(data['ramp_heights'], np.float32)
    top = np.zeros((LENGTH, 256), bool)
    cells = np.repeat(np.repeat(heights >= RAMP_TOP - CHANNEL_TOP, cell, 0), cell, 1)[:LENGTH, :256]
    top[:cells.shape[0], :cells.shape[1]] = cells
    ys, xs = np.mgrid[0:LENGTH, 0:256]
    if data.get('mart'):
        mcx, mcy, mr = data['mart']
        top &= np.hypot(xs + 0.5 - mcx, ys + 0.5 - mcy) > mr + MART_DOOR
    shape |= channel & ~top
    # The shadow between them (drawn off the channel on the lower legs).
    shadow = np.array([c is not None and tuple(c) in RAMP_SHADOW for c in data['floor_original']]).reshape(LENGTH, 256)
    shape = _flood(shape, shadow & _grow(channel, SHADOW_REACH) & (xs < PLATE_LANE_X))
    shape = _shrink(_grow(shape, 1), 1)
    fine = np.repeat(np.repeat(shape, k, 0), k, 1)
    if data.get('mart'):
        ys, xs = np.mgrid[0:LENGTH * k, 0:256 * k]
        fine &= np.hypot((xs + 0.5) / k - mcx, (ys + 0.5) / k - mcy) > mr
    return _clean(fine, 20 * k * k, 30 * k * k)


def ramp_surface():
    """The plate's height per board pixel: the game's ramp cells (the ball's
    floor on them), carried out to the rest of the shape from the nearest,
    smoothed."""
    cell = data['ramp_cell']
    cells = np.array(data['ramp_heights'], np.float32)
    out = np.full((LENGTH, 256), -1.0, np.float32)
    h = np.repeat(np.repeat(cells, cell, 0), cell, 1)[:LENGTH, :256]
    out[:h.shape[0], :h.shape[1]] = np.where(h > 0.5, h, -1.0)
    for _ in range(80):
        unknown = out < 0
        if not unknown.any():
            break
        p = np.pad(out, 1, constant_values=-1.0)
        near = np.maximum.reduce([p[:-2, 1:-1], p[2:, 1:-1], p[1:-1, :-2], p[1:-1, 2:]])
        out = np.where(unknown & (near >= 0), near, out)
    out = np.maximum(out, 0.0)
    p = np.pad(out, 2, mode='edge')
    return sum(p[dy:dy + LENGTH, dx:dx + 256] for dy in range(5) for dx in range(5)) / 25


def traced_ramps():
    """The ramps' outline (ramp_shape) as one piece: the plate at the
    surface's height wearing the drawing, a lip RAMP_LIP_WIDTH wide and
    RAMP_LIP_HEIGHT high along its edge where the drawing has a rail (lower
    where the plate comes down to the floor, none at the shop's door), its
    sides down RAMP_SKIRT."""
    k = TRACE_K
    shape = ramp_shape()
    surface = ramp_surface()
    # Where the drawing has a rail (within a pixel and a half): only there
    # the edge stands up as a lip.
    rail = np.array([c is not None and tuple(c) not in RAMP_PLATE for c in data['ramp_drawing']]).reshape(LENGTH, 256)
    railed = _grow(np.repeat(np.repeat(rail, k, 0), k, 1), 3 * k // 2)

    def height(x, y):
        fx, fy = min(max(x - 0.5, 0), 254.999), min(max(y - 0.5, 0), LENGTH - 1.001)
        x0, y0 = int(fx), int(fy)
        tx, ty = fx - x0, fy - y0
        return ((surface[y0, x0] * (1 - tx) + surface[y0, x0 + 1] * tx) * (1 - ty)
                + (surface[y0 + 1, x0] * (1 - tx) + surface[y0 + 1, x0 + 1] * tx) * ty)

    def lip(x, y, h):
        if not railed[min(max(int(y * k), 0), LENGTH * k - 1), min(max(int(x * k), 0), 256 * k - 1)]:
            return 0.0
        if data.get('mart'):
            mcx, mcy, mr = data['mart']
            if math.hypot(x - mcx, y - mcy) < mr + 4:
                return 0.0
        return RAMP_LIP_HEIGHT * min(1.0, h / 4)

    def inside(x, y):
        xi, yi = int(x * k), int(y * k)
        return 0 <= xi < 256 * k and 0 <= yi < LENGTH * k and shape[yi, xi]

    # The outline filled flat (a 2D curve's fill keeps concave parts and
    # holes as they are).
    curve = bpy.data.curves.new('ramp_outline', 'CURVE')
    curve.dimensions = '2D'
    curve.fill_mode = 'FRONT'
    curve.resolution_u = 1
    for loop in _fine_mask_loops(shape.astype(np.float32), k, 2.0):
        spline = curve.splines.new('POLY')
        spline.points.add(len(loop) - 1)
        for i, (x, y) in enumerate(loop):
            spline.points[i].co = (x, -y, 0, 1)
        spline.use_cyclic_u = True
    flat = bpy.data.objects.new('ramp_outline', curve)
    bpy.context.collection.objects.link(flat)
    bpy.context.view_layer.objects.active = flat
    flat.select_set(True)
    bpy.ops.object.convert(target='MESH')
    flat.select_set(False)
    bm = bmesh.new()
    bm.from_mesh(flat.data)
    bpy.data.objects.remove(flat)
    bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=1e-4)
    kind = bm.faces.layers.int.new('kind')
    # 0 plate, 1 lip top, 2 lip's inner side, 3 outer side.
    top = list(bm.faces)
    rim = bmesh.ops.inset_region(bm, faces=top, thickness=RAMP_LIP_WIDTH, use_even_offset=True,
                               use_boundary=True)['faces']
    for f in rim:
        f[kind] = 1
    wall = bmesh.ops.inset_region(bm, faces=top, thickness=0.05, use_even_offset=True, use_boundary=True)['faces']
    for f in wall:
        f[kind] = 2
    # Vertices every TRACE_GRID pixels across the plate, for its slope.
    xs = [v.co.x for v in bm.verts]
    ys = [-v.co.y for v in bm.verts]
    for axis, lo, hi in ((0, min(xs), max(xs)), (1, min(ys), max(ys))):
        t = math.floor(lo / TRACE_GRID) * TRACE_GRID
        while t <= hi:
            co = (t, 0, 0) if axis == 0 else (0, -t, 0)
            no = (1, 0, 0) if axis == 0 else (0, 1, 0)
            geom = list(bm.verts) + list(bm.edges) + list(bm.faces)
            bmesh.ops.bisect_plane(bm, geom=geom, plane_co=co, plane_no=no)
            t += TRACE_GRID
    lipped = {v for f in bm.faces if f[kind] == 1 for v in f.verts}
    for v in bm.verts:
        x, y = v.co.x, -v.co.y
        h = height(x, y)
        v.co.z = h + (lip(x, y, h) if v in lipped else 0.0)
    # The outer sides: the edge all round, down RAMP_SKIRT.
    border = [e for e in bm.edges if e.is_boundary]
    made = bmesh.ops.extrude_edge_only(bm, edges=border)['geom']
    for g in made:
        if isinstance(g, bmesh.types.BMVert):
            g.co.z = max(0.0, height(g.co.x, -g.co.y) - RAMP_SKIRT)
        elif isinstance(g, bmesh.types.BMFace):
            g[kind] = 3
    # Each face the way it must look: tops up, the lip's inner side towards
    # the plate (away from its higher edge), the outer sides out.
    for f in bm.faces:
        f.normal_update()
        c = f.calc_center_median()
        if f[kind] in (0, 1):
            want = Vector((0, 0, 1))
        elif f[kind] == 2:
            zs = [v.co.z for v in f.verts]
            mid = (max(zs) + min(zs)) / 2
            hi = [v.co for v in f.verts if v.co.z >= mid]
            lo = [v.co for v in f.verts if v.co.z < mid]
            if not hi or not lo:
                continue
            a, b = sum(hi, Vector()) / len(hi), sum(lo, Vector()) / len(lo)
            want = Vector((b.x - a.x, b.y - a.y, 0))
        else:
            n = Vector((f.normal.x, f.normal.y, 0))
            if n.length < 1e-6:
                continue
            n.normalize()
            out = not inside(c.x + n.x, -(c.y + n.y))
            want = n if out else -n
        if f.normal.dot(want) < 0:
            f.normal_flip()
    labels = ['plate', 'lip', 'side', 'side']
    order = [labels[f[kind]] for f in bm.faces]
    mesh = bpy.data.meshes.new('ramps')
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new('ramps', mesh)
    bpy.context.collection.objects.link(obj)
    slots(obj)
    colours = mesh.color_attributes.new('Col', 'BYTE_COLOR', 'CORNER')
    uv = mesh.uv_layers.new(name='UV')
    # The plate and its lip wear the drawing (material 2), the sides their
    # colour.
    for poly, label in zip(mesh.polygons, order):
        rgb = RAMP_FLOOR if label == 'plate' else RAMP_RAIL if label == 'lip' else RAMP_SIDE
        for li in poly.loop_indices:
            co = mesh.vertices[mesh.loops[li].vertex_index].co
            colours.data[li].color = (rgb[0] / 255, rgb[1] / 255, rgb[2] / 255, 1)
            uv.data[li].uv = (co.x / 256, 1 + co.y / 512) if label != 'side' else (0, 0)
        poly.material_index = 1 if label == 'side' else 2
        poly.use_smooth = label == 'plate'
    return [obj]


TRACE_K = 4



def _components(mask):
    """Labels of mask's 4-connected parts (0: background) and their sizes."""
    from collections import deque
    labels = np.zeros(mask.shape, np.int32)
    sizes = [0]
    h, w = mask.shape
    todo = np.argwhere(mask)
    for y0, x0 in todo:
        if labels[y0, x0]:
            continue
        n = len(sizes)
        labels[y0, x0] = n
        queue, size = deque([(y0, x0)]), 0
        while queue:
            y, x = queue.popleft()
            size += 1
            for ny, nx in ((y + 1, x), (y - 1, x), (y, x + 1), (y, x - 1)):
                if 0 <= ny < h and 0 <= nx < w and mask[ny, nx] and not labels[ny, nx]:
                    labels[ny, nx] = n
                    queue.append((ny, nx))
        sizes.append(size)
    return labels, np.array(sizes)


def _clean(mask, smallest, hole):
    """mask less its parts under smallest fine cells, its holes under hole
    filled."""
    labels, sizes = _components(mask)
    mask = (sizes[labels] >= smallest) & mask
    labels, sizes = _components(~mask)
    border = set(np.unique(np.concatenate([labels[0], labels[-1], labels[:, 0], labels[:, -1]])))
    small = (sizes[labels] < hole) & ~np.isin(labels, list(border))
    return mask | small



# How far (pixels) the relief may stand from the ball's footprint before
# the gap is filled, and how far into it before it is cut.
BALL_GAP, BALL_CUT = 2.5, 0.25



def ball_height(x, y):
    """The ball's floor on a ramp at (x, y), as 3ds_table.c's
    CtrTable_RampHeightAt has it: the highest of the 3 x 3 ramp cells."""
    cell = data['ramp_cell']
    rows = data['ramp_heights']
    cx, cy = int(x) // cell, int(y) // cell
    best = 0.0
    for dy in (-1, 0, 1):
        for dx in (-1, 0, 1):
            if 0 <= cy + dy < len(rows) and 0 <= cx + dx < len(rows[0]):
                best = max(best, rows[cy + dy][cx + dx])
    return best



def ramps():
    """The ramps as the GBA draws them (traced_ramps)."""
    return traced_ramps() if data.get('ramp_drawing') else []



def coloured(obj, rgb):
    """Every corner of a model in one colour (no texture)."""
    slots(obj)
    mesh = obj.data
    colours = mesh.color_attributes.new('Col', 'BYTE_COLOR', 'CORNER')
    uv = mesh.uv_layers.new(name='UV')
    for li in range(len(mesh.loops)):
        colours.data[li].color = (rgb[0] / 255, rgb[1] / 255, rgb[2] / 255, 1)
        uv.data[li].uv = (0, 0)
    for poly in mesh.polygons:
        poly.material_index = 1
        poly.use_smooth = True


def wall_panel(cx, cy, radius, bottom, top, degrees, rgb, facing=-90.0):
    """A curved panel on a round wall, `degrees` wide, centred on the
    direction `facing` (degrees, Blender's frame: -90 faces the player)."""
    bm = bmesh.new()
    steps = 12
    verts = []
    for i in range(steps + 1):
        a = math.radians(facing - degrees / 2 + degrees * i / steps)
        x, y = cx + radius * math.cos(a), -cy + radius * math.sin(a)
        verts.append((bm.verts.new((x, y, bottom)), bm.verts.new((x, y, top))))
    for (a0, a1), (b0, b1) in zip(verts, verts[1:]):
        bm.faces.new((a0, b0, b1, a1))
    mesh = bpy.data.meshes.new('panel')
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new('panel', mesh)
    bpy.context.collection.objects.link(obj)
    coloured(obj, rgb)
    return obj


def sign_panel(cx, cy, radius, bottom, top, degrees, facing):
    """A curved panel showing the sign's image (tops material, UVs into the
    texture's spare rows: SIGN_ROW onwards, the sign's own pixels)."""
    w, h = data['sign']['size']
    bm = bmesh.new()
    uv_layer = bm.loops.layers.uv.new('UV')
    steps = 12
    verts = []
    for i in range(steps + 1):
        a = math.radians(facing - degrees / 2 + degrees * i / steps)
        x, y = cx + radius * math.cos(a), -cy + radius * math.sin(a)
        verts.append((bm.verts.new((x, y, bottom)), bm.verts.new((x, y, top)), i / steps))
    for (a0, a1, t0), (b0, b1, t1) in zip(verts, verts[1:]):
        face = bm.faces.new((a0, b0, b1, a1))
        # Bottom corners at the image's last row, top ones at its first.
        for loop, (u, v) in zip(face.loops, ((t0, 0), (t1, 0), (t1, 1), (t0, 1))):
            loop[uv_layer].uv = (u * w / 256, 1 - (SIGN_ROW + (1 - v) * h) / 512)
    mesh = bpy.data.meshes.new('sign')
    bm.to_mesh(mesh)
    bm.free()
    obj = bpy.data.objects.new('sign', mesh)
    bpy.context.collection.objects.link(obj)
    slots(obj)
    colours = mesh.color_attributes.new('Col', 'BYTE_COLOR', 'CORNER')
    for li in range(len(mesh.loops)):
        colours.data[li].color = (1, 1, 1, 1)
    for poly in mesh.polygons:
        poly.material_index = 0
    return obj


def mart(cx, cy, radius, base):
    """The Pokémon Mart: a round light shop under a domed roof, yellow to
    orange with brown ribs, a light ring at its foot, its sign band, two
    windows and the dark doorway the ball rolls into."""
    parts = []
    bpy.ops.mesh.primitive_cylinder_add(vertices=18, radius=radius, depth=MART_WALL, location=(cx, -cy,
                                                                                       base + MART_WALL / 2))
    body = bpy.context.object
    coloured(body, (214, 218, 230))
    parts.append(body)
    bpy.ops.mesh.primitive_cylinder_add(vertices=18, radius=radius + 2.5, depth=5.0,
                                        location=(cx, -cy, base + MART_WALL - 0.6))
    rim = bpy.context.object
    coloured(rim, (236, 240, 248))
    parts.append(rim)
    # Dome: half a sphere, yellow at the top turning orange at its foot.
    dome_r = radius - 0.5
    bpy.ops.mesh.primitive_uv_sphere_add(segments=32, ring_count=12, radius=dome_r,
                                         location=(cx, -cy, base + MART_WALL))
    dome = bpy.context.object
    bm = bmesh.new()
    bm.from_mesh(dome.data)
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z < -0.01], context='VERTS')
    bm.to_mesh(dome.data)
    bm.free()
    dome.scale.z = 0.75
    slots(dome)
    mesh = dome.data
    colours = mesh.color_attributes.new('Col', 'BYTE_COLOR', 'CORNER')
    uv = mesh.uv_layers.new(name='UV')
    for poly in mesh.polygons:
        for li in poly.loop_indices:
            t = max(0.0, min(1.0, mesh.vertices[mesh.loops[li].vertex_index].co.z / dome_r))
            rgb = (250 - 8 * (1 - t), 150 + 70 * t, 30 + 10 * t)
            colours.data[li].color = (rgb[0] / 255, rgb[1] / 255, rgb[2] / 255, 1)
            uv.data[li].uv = (0, 0)
        poly.material_index = 1
        poly.use_smooth = True
    parts.append(dome)
    # Its ribs: eight brown lines from its foot to its top.
    ribs = bpy.data.curves.new('ribs', 'CURVE')
    ribs.dimensions = '3D'
    ribs.bevel_depth = 0.35
    ribs.bevel_resolution = 0
    for k in range(8):
        a = k * math.pi / 4
        spline = ribs.splines.new('POLY')
        steps = 10
        spline.points.add(steps)
        for i in range(steps + 1):
            phi = (math.pi / 2) * i / steps
            r = (dome_r + 0.15) * math.cos(phi)
            z = (dome_r + 0.15) * math.sin(phi) * 0.75
            spline.points[i].co = (cx + r * math.cos(a), -cy + r * math.sin(a), base + MART_WALL + z, 1)
    robj = bpy.data.objects.new('ribs', ribs)
    bpy.context.collection.objects.link(robj)
    bpy.context.view_layer.objects.active = robj
    robj.select_set(True)
    bpy.ops.object.convert(target='MESH')
    robj.select_set(False)
    coloured(robj, (110, 70, 30))
    parts.append(robj)
    # The doorway where the ramp's lane reaches the shop, as wide as the lane
    # and its threshold at the ramp's height there; the sign band above it.
    mask = data['ramp_mask']
    # The lane where it meets the wall (a ring just outside it).
    lane = [(i % 256, i // 256) for i in range(256 * LENGTH)
            if mask[i] > 128 and radius - 1 < math.hypot(i % 256 - cx, i // 256 - cy) < radius + 3]
    if SHOP_LANE:
        # A modelled ramp ends at the door: its end point, its width.
        lx, ly, lane_width = SHOP_LANE
        facing = -math.degrees(math.atan2(ly - cy, lx - cx))
        width = math.degrees(2 * math.asin(min(0.95, (lane_width / 2 + 1) / radius)))
        sill = RAMP_TOP
    elif lane:
        lx = sum(p[0] for p in lane) / len(lane)
        ly = sum(p[1] for p in lane) / len(lane)
        facing = -math.degrees(math.atan2(ly - cy, lx - cx))
        across = [abs((p[0] - cx) * math.sin(math.radians(-facing)) - (p[1] - cy) * math.cos(math.radians(-facing)))
                  for p in lane]
        half = min(11.0, max(6.0, sorted(across)[int(len(across) * 0.8)]))
        width = math.degrees(2 * math.asin(min(0.95, (half + 2) / radius)))
        sill = ramp_height(lx, ly)
    else:
        facing, width, sill = -90.0, 24.0, base + 3
    sill = max(sill, base)
    # Board frame: facing is Blender's angle; the board's y runs the other way.
    a = math.radians(-facing)
    DOOR[:] = [cx + (radius + 0.6) * math.cos(a), cy + (radius + 0.6) * math.sin(a), sill,
               math.cos(a), math.sin(a), 2 * radius * math.sin(math.radians(width) / 2), 13]
    parts.append(wall_panel(cx, cy, radius + 0.25, sill, sill + 13, width, (40, 24, 20), facing))
    # Two windows, either side of the door.
    for side in (-1, 1):
        parts.append(wall_panel(cx, cy, radius + 0.25, base + MART_WALL * 0.45, base + MART_WALL * 0.45 + 6, 22,
                                (70, 80, 100), facing + side * 62))
    if data.get('sign'):
        # The shop's sign: the original's, redrawn in HD (hd_textures puts it
        # in the playfield texture's spare rows), above the doorway.
        sx0, sy0, sx1, sy1 = data['sign']['box']
        aspect = (sy1 - sy0) / (sx1 - sx0)
        top = base + MART_WALL - 1.5
        height = min(top - (sill + 14), 16)
        chord = height / aspect
        arc = math.degrees(2 * math.asin(min(0.95, chord / 2 / radius)))
        # The sign right above the doorway.
        parts.append(sign_panel(cx, cy, radius + 0.35, top - height, top, arc, facing))
    else:
        parts.append(wall_panel(cx, cy, radius + 0.35, sill + 14, sill + 19, 70, (60, 100, 215), facing))
    return parts


def hd_textures():
    """The tops' textures as HD redraws of the full-colour art (the
    playfield with its upper layer; the ramps), 512 x 1024, rows top to
    bottom (the board's 512 rows; past its length the last row repeats)."""
    out = []
    for key, fill in (('floor_full', data['backdrop']), ('ramp_full', None)):
        # Traced ramps wear their drawing as it is, and the floor's art where
        # their outline takes it in (the shadow, a foot's painted tip).
        if HANDMADE and key == 'ramp_full':
            out.append(redraw(build_model.detail_art(name), TEXTURE_SCALE))
            continue
        art = data[key]
        if key == 'ramp_full' and data.get('ramp_drawing'):
            art = [d or f for d, f in zip(data['ramp_drawing'], data['floor_original'])]
        if fill is None:
            counts = {}
            for c in art:
                if c:
                    counts[tuple(c)] = counts.get(tuple(c), 0) + 1
            fill = max(counts, key=counts.get) if counts else data['backdrop']
        rgb = np.array([c or fill for c in art], np.uint8).reshape(LENGTH, 256, 3)
        rgb = np.concatenate([rgb, np.repeat(rgb[-1:], 512 - LENGTH, axis=0)], axis=0)
        if key == 'floor_full' and data.get('sign'):
            # The shop's sign in spare rows past the board's length.
            w, h = data['sign']['size']
            sign = np.array([c or fill for c in data['sign']['pixels']], np.uint8).reshape(h, w, 3)
            rgb[SIGN_ROW:SIGN_ROW + h, 0:w] = sign
        out.append(redraw(rgb, TEXTURE_SCALE))
    return out



def materials():
    """Tops sample the art image, sides their colours."""
    def image(name_, rgb):
        h, w, _ = rgb.shape
        img = bpy.data.images.new(name_, w, h)
        rgba = np.concatenate([rgb[::-1].astype(np.float32) / 255, np.ones((h, w, 1), np.float32)], axis=2)
        img.pixels = rgba.ravel()
        return img

    img = image('art', HD[0])
    top = bpy.data.materials.new('top')
    top.use_nodes = True
    nodes = top.node_tree.nodes
    tex = nodes.new('ShaderNodeTexImage')
    tex.image = img
    tex.interpolation = 'Linear'
    uvmap = nodes.new('ShaderNodeUVMap')
    uvmap.uv_map = 'UV'
    top.node_tree.links.new(uvmap.outputs['UV'], tex.inputs['Vector'])
    bsdf = nodes['Principled BSDF']
    top.node_tree.links.new(tex.outputs['Color'], bsdf.inputs['Base Color'])
    ramp_img = image('ramp_art', HD[1])
    ramp = bpy.data.materials.new('ramp')
    ramp.use_nodes = True
    rtex = ramp.node_tree.nodes.new('ShaderNodeTexImage')
    rtex.image = ramp_img
    rtex.interpolation = 'Linear'
    ruv = ramp.node_tree.nodes.new('ShaderNodeUVMap')
    ruv.uv_map = 'UV'
    ramp.node_tree.links.new(ruv.outputs['UV'], rtex.inputs['Vector'])
    ramp.node_tree.links.new(rtex.outputs['Color'], ramp.node_tree.nodes['Principled BSDF'].inputs['Base Color'])
    side = bpy.data.materials.new('side')
    side.use_nodes = True
    attr = side.node_tree.nodes.new('ShaderNodeVertexColor')
    attr.layer_name = 'Col'
    side.node_tree.links.new(attr.outputs['Color'], side.node_tree.nodes['Principled BSDF'].inputs['Base Color'])
    # (The previews show the live tops with the art.)
    MATERIALS[:] = [top, side, ramp, top]


# The centre screen (board pixels, x0, y0, x1, y1), framed.
SCREENS = {'ruby': (96, 300, 145, 333)}



def floor_visible():
    walls = np.array(data['walls']).reshape(LENGTH, 256)
    cabinet = np.array(data['cabinet']).reshape(LENGTH, 256)
    return (walls <= 0) & (cabinet <= 0)



# The cabinet: one slab wider than the GBA's board (the shop
# stands on its overhang, top right), its corners rounded, its outer side
# down past the floor. Board pixels: x0, y0, x1, y1, then the corners' radii
# (top left, top right, bottom right, bottom left; the top right one under
# the shop).
SLABS = {'ruby': ((-14, -22, 285.5, 477.5), (105, 30, 37, 35))}
SLAB_BOTTOM = -12.0
SLAB_INSET = 4.0


def rounded_rect(box, radii, step=6.0):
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


def inside_rounded(x, y, box, radii, margin=1.0):
    """(x, y) inside the rounded rectangle less margin."""
    x0, y0, x1, y1 = box
    x0, y0, x1, y1 = x0 + margin, y0 + margin, x1 - margin, y1 - margin
    if not (x0 <= x <= x1 and y0 <= y <= y1):
        return False
    rtl, rtr, rbr, rbl = radii
    for cx, cy, r, sx, sy in ((x0 + rtl, y0 + rtl, rtl, -1, -1), (x1 - rtr, y0 + rtr, rtr, 1, -1),
                              (x1 - rbr, y1 - rbr, rbr, 1, 1), (x0 + rbl, y1 - rbl, rbl, -1, 1)):
        if (x - cx) * sx > 0 and (y - cy) * sy > 0 and math.hypot(x - cx, y - cy) > r - margin:
            return False
    return True


def cabinet_slab():
    """The slab round the board: its outline less the board's own
    rectangle (the cabinet there is the relief's), in the cabinet's pink,
    its outer side darker."""
    if name not in SLABS:
        return []
    box, radii = SLABS[name]
    # Over the board's own cabinet a few pixels in (a little higher): no
    # seam where the two meet.
    x0, y0, x1, y1 = box
    ibox = (max(0.0, x0) + SLAB_INSET, max(0.0, y0) + SLAB_INSET, min(256.0, x1) - SLAB_INSET,
            min(float(LENGTH), y1) - SLAB_INSET)
    # (its corners as rounded as the slab's where the board reaches them)
    iradii = tuple(max(2.0, r - SLAB_INSET - max(0.0, d)) for r, d in
                   zip(radii, (max(-x0, -y0), max(x1 - 256, -y0), max(x1 - 256, y1 - LENGTH), max(-x0, y1 - LENGTH))))
    inner = rounded_rect(ibox, iradii)[::-1]
    obj = curve_object('slab', [rounded_rect(box, radii), inner], SLAB_BOTTOM, CABINET_HEIGHT + 0.08, BEVEL)
    pink = tuple(data['backdrop'])
    side = tuple(int(v * 0.72) for v in pink)
    slots(obj)
    mesh = obj.data
    colours = mesh.color_attributes.new('Col', 'BYTE_COLOR', 'CORNER')
    uv = mesh.uv_layers.new(name='UV')
    for poly in mesh.polygons:
        rgb = pink if poly.normal.z > 0.35 else side
        for li in poly.loop_indices:
            colours.data[li].color = (rgb[0] / 255, rgb[1] / 255, rgb[2] / 255, 1)
            uv.data[li].uv = (0, 0)
        poly.material_index = 1
    return [obj]


# The raised floor pieces. The original's indicator arrows (their
# lit and unlit colours: green, brown, red) as low bevelled prisms, the
# round lights and the ball saver's icons as discs, all wearing the game's
# live floor (material 3: they light up as the game draws them); the centre
# screen in a raised frame.
ARROW_COLOURS = {(8, 173, 0), (181, 99, 8), (181, 0, 66)}
ARROW_HEIGHT, DISC_HEIGHT = 1.8, 1.2
# Board pixels: x, y, radius.
DISCS = {'ruby': [(117.9, 109.0, 5.0), (138.4, 109.0, 5.0), (159.9, 109.0, 5.0),
                  (33.4, 348.2, 5.0), (58.0, 347.8, 5.0), (183.0, 348.0, 5.0), (207.0, 348.0, 5.0),
                  (103.3, 343.3, 6.5), (120.0, 343.3, 6.5), (136.7, 343.3, 6.5)]}
FRAME_WIDTH, FRAME_HEIGHT = 2.0, 2.5
FRAME_COLOUR = (52, 56, 72)


def live_painted(obj):
    """Every face of obj wears the live floor (planar, board coordinates)."""
    slots(obj)
    mesh = obj.data
    colours = mesh.color_attributes.new('Col', 'BYTE_COLOR', 'CORNER')
    uv = mesh.uv_layers.new(name='UV')
    for poly in mesh.polygons:
        for li in poly.loop_indices:
            v = obj.matrix_world @ mesh.vertices[mesh.loops[li].vertex_index].co
            uv.data[li].uv = (v.x / 256, 1 + v.y / 512)
            colours.data[li].color = (1, 1, 1, 1)
        poly.material_index = 3
    return obj


def arrow_field():
    """The arrows' pixels (their parts joined, glyphs and outlines in),
    where the floor shows."""
    art = data['floor_original']
    marks = np.array([bool(c) and tuple(c) in ARROW_COLOURS for c in art]).reshape(LENGTH, 256)
    marks &= floor_visible()
    grown = marks.copy()
    p = np.pad(marks, 2)
    for dy in range(5):
        for dx in range(5):
            if (dx - 2) ** 2 + (dy - 2) ** 2 <= 5:
                grown |= p[dy:dy + LENGTH, dx:dx + 256]
    field = np.where(grown & floor_visible(), 1.0, -1.0).ravel().tolist()
    return filled(field)


def raised_floor():
    parts = []
    outlines = [l for l in fine_loops(arrow_field(), blur=4.0) if len(l) >= 6]
    if outlines:
        parts.append(live_painted(curve_object('arrows', outlines, 0.0, ARROW_HEIGHT, ARROW_HEIGHT / 2 - 0.05)))
    for x, y, r in DISCS.get(name, []):
        bpy.ops.mesh.primitive_cylinder_add(vertices=16, radius=r, depth=DISC_HEIGHT,
                                            location=(x, -y, DISC_HEIGHT / 2))
        parts.append(live_painted(bpy.context.object))
    if name in SCREENS:
        x0, y0, x1, y1 = SCREENS[name]
        w = FRAME_WIDTH
        outer = [(x0 - w, y0 - w), (x1 + w, y0 - w), (x1 + w, y1 + w), (x0 - w, y1 + w)]
        inner = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
        frame = curve_object('screen_frame', [outer, inner], 0.0, FRAME_HEIGHT, 0.4)
        coloured(frame, FRAME_COLOUR)
        for poly in frame.data.polygons:
            poly.use_smooth = False
        parts.append(frame)
    return parts


def floor_plane():
    """The floor, for the previews only (the 3DS draws its own)."""
    bpy.ops.mesh.primitive_plane_add(size=1, location=(128, -LENGTH / 2, -0.05))
    floor = bpy.context.object
    floor.scale = (256, LENGTH, 1)
    floor.data.uv_layers.new(name='UV')
    for li, loop in enumerate(floor.data.loops):
        v = floor.data.vertices[loop.vertex_index].co
        floor.data.uv_layers['UV'].data[li].uv = (v.x + 0.5, 1 - (0.5 - v.y) * LENGTH / 512)
    material = MATERIALS[0]
    if data.get('floor_shown'):
        # The floor as the 3DS shows it (the walls' paint around them gone).
        rgb = np.array(data['floor_shown'], np.uint8).reshape(LENGTH, 256, 3)
        rgb = np.concatenate([rgb, np.repeat(rgb[-1:], 512 - LENGTH, axis=0)], axis=0)
        h, w, _ = rgb.shape
        img = bpy.data.images.new('floor_shown', w, h)
        img.pixels = np.concatenate([rgb[::-1].astype(np.float32) / 255, np.ones((h, w, 1), np.float32)],
                                    axis=2).ravel()
        material = bpy.data.materials.new('floor_shown')
        material.use_nodes = True
        tex = material.node_tree.nodes.new('ShaderNodeTexImage')
        tex.image = img
        tex.interpolation = 'Closest'
        uvmap = material.node_tree.nodes.new('ShaderNodeUVMap')
        uvmap.uv_map = 'UV'
        material.node_tree.links.new(uvmap.outputs['UV'], tex.inputs['Vector'])
        material.node_tree.links.new(tex.outputs['Color'], material.node_tree.nodes['Principled BSDF'].inputs['Base Color'])
    floor.data.materials.append(material)


def compare(out_dir):
    """The model seen straight down at the board's own scale (2 pixels per
    board pixel), blended over the original's two layers: the playfield
    (BG3 with BG1) and the ramps (BG2 over a dimmed playfield)."""
    scene = bpy.context.scene
    for obj in list(bpy.data.objects):
        if obj.name.startswith('Plane'):
            bpy.data.objects.remove(obj)
    scene.render.engine = 'BLENDER_EEVEE'
    scene.render.film_transparent = True
    scale = 2
    scene.render.resolution_x, scene.render.resolution_y = 256 * scale, LENGTH * scale
    if not scene.world:
        scene.world = bpy.data.worlds.new('w')
    if not any(o.type == 'LIGHT' for o in scene.objects):
        sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN'))
        sun.data.energy = 3.5
        bpy.context.collection.objects.link(sun)
        sun.rotation_euler = (math.radians(20), math.radians(-15), 0)
    cam = bpy.data.cameras.new('plan')
    cam.type = 'ORTHO'
    cam.ortho_scale = LENGTH
    cam.clip_end = 1000
    obj = bpy.data.objects.new('plan', cam)
    bpy.context.collection.objects.link(obj)
    obj.location = (128, -LENGTH / 2, 300)
    obj.rotation_euler = (0, 0, 0)
    scene.camera = obj
    path = os.path.join(out_dir, f'{name}_plan_model.png')
    scene.render.filepath = path
    scene.render.image_settings.color_mode = 'RGBA'
    bpy.ops.render.render(write_still=True)
    img = bpy.data.images.load(path)
    model = np.array(img.pixels[:], np.float32).reshape(LENGTH * scale, 256 * scale, 4)[::-1]

    def layer(key):
        a = np.array([c or (0, 0, 0) for c in data[key]], np.float32).reshape(LENGTH, 256, 3) / 255
        return np.repeat(np.repeat(a, scale, 0), scale, 1)

    floor = layer('floor_original')
    ramps = layer('ramp_original')
    ramp_alpha = np.repeat(np.repeat(np.array([0 if c is None else 1 for c in data['ramp_original']],
                                              np.float32).reshape(LENGTH, 256), scale, 0), scale, 1)[..., None]
    ramp_layer = ramps * ramp_alpha + floor * 0.35 * (1 - ramp_alpha)
    for label, base in (('playfield', floor), ('ramps', ramp_layer)):
        alpha = model[..., 3:4] * 0.55
        blended = base * (1 - alpha) + model[..., :3] * alpha
        # Original | blend | model, side by side.
        sheet = np.concatenate([base, blended, model[..., :3] * model[..., 3:4] + base * 0.15 * (1 - model[..., 3:4])],
                               axis=1)
        h, w, _ = sheet.shape
        out = bpy.data.images.new(f'cmp_{label}', w, h)
        out.pixels = np.concatenate([sheet[::-1], np.ones((h, w, 1), np.float32)], axis=2).ravel()
        out.filepath_raw = os.path.join(out_dir, f'{name}_compare_{label}.png')
        out.file_format = 'PNG'
        out.save()



def _grow(mask, steps):
    for _ in range(steps):
        p = np.pad(mask, 1)
        mask = mask | p[:-2, 1:-1] | p[2:, 1:-1] | p[1:-1, :-2] | p[1:-1, 2:]
    return mask


def _shrink(mask, steps):
    return ~_grow(~mask, steps)



KIND_COLOURS = {'guides': (0, 0, 1), 'cabinet': (1, 0, 0), 'ramps': (0, 1, 0), 'dome': (1, 1, 0), 'mart': (0, 1, 1),
                'other': (1, 0, 1)}



MISSING_CELLS = []


def lane_projection(objs):
    offsets = {o.get('lane_projection', 0.) for o in objs if o.get('kind') == 'ramps'}
    if len(offsets) > 1:
        raise ValueError('The ramp surfaces must use the same height projection')
    return next(iter(offsets), 0.)


def ramp_ball_check(objs):
    """Where the game puts the ball on a ramp (gen_table.py's ramp cells:
    their x, y and height) against the modelled ramps under it: the share
    of cells with no ramp under them, and the height gap where there is
    one (NAME_ramp_ball.txt)."""
    from mathutils.bvhtree import BVHTree
    depsgraph = bpy.context.evaluated_depsgraph_get()
    trees = []
    for obj in objs:
        if obj.get('kind') == 'ramps':
            trees.append(BVHTree.FromObject(obj, depsgraph))
    cell = data['ramp_cell']
    rows = data['ramp_heights']
    projection = lane_projection(objs)
    missing, gaps, total = 0, [], 0
    for cy, row in enumerate(rows):
        for cx, h in enumerate(row):
            if h <= 2:
                continue
            total += 1
            x, y = (cx + 0.5) * cell, (cy + 0.5) * cell
            # Match DrawBall: highest of the surrounding nine cells.
            surface = h
            if projection:
                surface = max(max(r[max(0, cx-1):cx+2]) for r in rows[max(0, cy-1):cy+2])
                y += surface * projection
            best = None
            for tree in trees:
                hit = tree.ray_cast(Vector((x, -y, 200)), Vector((0, 0, -1)))
                if hit[0] is not None and (best is None or hit[0].z > best):
                    best = hit[0].z
            if best is None:
                missing += 1
                MISSING_CELLS.append((x, y))
            else:
                gaps.append(best - surface)
    gaps = np.array(gaps)
    line = (f'ramp ball: {total} cells, {missing} ({100 * missing / max(1, total):.0f}%) with no modelled ramp under; '
            f'model minus ball floor median {np.median(gaps):+.1f}, 10% {np.percentile(gaps, 10):+.1f}, '
            f'90% {np.percentile(gaps, 90):+.1f}')
    print(line)
    if preview_dir != '-':
        # Where the ball has no ramp under it: red over the original.
        img = np.array([c or (0, 0, 0) for c in data['floor_original']], np.float32).reshape(LENGTH, 256, 3) / 255
        img *= 0.4
        for x, y in MISSING_CELLS:
            img[int(y) - 1:int(y) + 1, int(x) - 1:int(x) + 1] = (1, 0, 0)
        big = np.repeat(np.repeat(img, 3, 0), 3, 1)
        hh, ww, _ = big.shape
        o = bpy.data.images.new('ramp_ball', ww, hh)
        o.pixels = np.concatenate([big[::-1], np.ones((hh, ww, 1), np.float32)], 2).ravel()
        o.filepath_raw = os.path.join(preview_dir, f'{name}_ramp_ball.png')
        o.file_format = 'PNG'
        o.save()
    return line


def previews(objs):
    scene = bpy.context.scene
    # The colours as given (the 3DS shows them without a film curve).
    scene.view_settings.view_transform = 'Standard'
    scene.render.engine = 'BLENDER_EEVEE'
    scene.render.resolution_x, scene.render.resolution_y = 800, 480
    world = bpy.data.worlds.new('w')
    world.color = (0.6, 0.6, 0.65)
    scene.world = world
    sun = bpy.data.lights.new('sun', 'SUN')
    sun.energy = 3.5
    sun_obj = bpy.data.objects.new('sun', sun)
    bpy.context.collection.objects.link(sun_obj)
    sun_obj.rotation_euler = (math.radians(35), math.radians(-20), math.radians(10))
    cam = bpy.data.cameras.new('cam')
    cam.lens = 35
    cam_obj = bpy.data.objects.new('cam', cam)
    bpy.context.collection.objects.link(cam_obj)
    scene.camera = cam_obj
    views = {
        'overview': ((128, LENGTH + 260, 330), (128, 220, 0)),
        'top_left': ((-60, 140, 120), (90, 120, 0)),
        'ramps': ((128, 330, 160), (128, 120, 10)),
        'mart_door': ((170, 190, 90), (228, 90, 25)),
        'centre_left': ((40, 330, 100), (100, 200, 0)),
        'right_lanes': ((110, 390, 90), (185, 245, 0)),
        'left_lanes': ((150, 390, 90), (70, 245, 0)),
        'top_right': ((330, 160, 110), (190, 90, 0)),
        'mart': ((240, 200, 70), (210, 70, 10)),
        'bottom': ((128, 560, 120), (128, 380, 0)),
        'left_side': ((-90, 330, 90), (70, 330, 0)),
        # From the player's end, high; and over the left side.
        'high_front': ((128, 430, 215), (128, 175, 0)),
        'high_left': ((-170, 420, 260), (120, 230, 0)),
        # From the bottom right, and from the left over the long side.
        'iso_right': ((330, 600, 330), (128, 210, 0)),
        'long_side': ((-260, 330, 300), (128, 230, 0)),
        'ramp_left': ((-60, 300, 140), (60, 140, 20)),
    }
    if os.environ.get('CLAY'):
        # Clay: one grey everywhere.
        clay = bpy.data.materials.new('clay')
        clay.use_nodes = True
        clay.node_tree.nodes['Principled BSDF'].inputs['Base Color'].default_value = (0.55, 0.57, 0.62, 1)
        for obj in bpy.data.objects:
            if obj.type == 'MESH':
                for i in range(len(obj.data.materials)):
                    obj.data.materials[i] = clay
    if name in ('dusclops', 'kecleon', 'kyogre', 'groudon', 'rayquaza', 'spheal'):
        views = {
            'overview': ((128, 364, 310), (128, 111, 6)),
            'cabinet': ((-250, 822, 318), (128, 63, -20)),
            ('pond' if name == 'kecleon' else 'detail'): ((230, 219, 108), (130, 77, 12)),
        }
    if os.environ.get('VIEWS'):
        views = {k: v for k, v in views.items() if k in os.environ['VIEWS'].split(',')}
    # Straight down, orthographic: compare with the art.
    cam.type = 'ORTHO'
    cam.ortho_scale = LENGTH * 800 / 480
    cam_obj.location = Vector((128, -LENGTH / 2, 400))
    cam_obj.rotation_euler = (0, 0, 0)
    scene.render.resolution_x, scene.render.resolution_y = 480, 800
    cam.ortho_scale = LENGTH * 1.0
    if name in ('dusclops', 'kecleon', 'kyogre', 'groudon', 'rayquaza', 'spheal'):
        scene.render.resolution_x, scene.render.resolution_y = 840, 620
        cam.ortho_scale = 320
    scene.render.filepath = os.path.join(preview_dir, f'{name}_plan.png')
    bpy.ops.render.render(write_still=True)
    cam.type = 'PERSP'
    scene.render.resolution_x, scene.render.resolution_y = 800, 480
    for view, (eye, target) in views.items():
        if name in ('dusclops', 'kecleon', 'kyogre', 'groudon', 'rayquaza', 'spheal'):
            scene.render.resolution_x = 960
            scene.render.resolution_y = 1050 if view == 'cabinet' else 720
        cam_obj.location = Vector((eye[0], -eye[1], eye[2]))
        direction = Vector((target[0], -target[1], target[2])) - cam_obj.location
        cam_obj.rotation_euler = direction.to_track_quat('-Z', 'Y').to_euler()
        scene.render.filepath = os.path.join(preview_dir, f'{name}_{view}.png')
        bpy.ops.render.render(write_still=True)


def relief_heights(objs):
    """The modelled relief's top per board pixel (guides, the cabinet, the
    slab: what sprites stand on), from above; whole pixels."""
    from mathutils.bvhtree import BVHTree
    depsgraph = bpy.context.evaluated_depsgraph_get()
    verts, polys = [], []
    for obj in objs:
        if obj.get('kind') not in ('guides', 'cabinet'):
            continue
        mesh = obj.evaluated_get(depsgraph).to_mesh()
        base = len(verts)
        verts += [obj.matrix_world @ v.co for v in mesh.vertices]
        polys += [[base + i for i in p.vertices] for p in mesh.polygons]
        obj.evaluated_get(depsgraph).to_mesh_clear()
    tree = BVHTree.FromPolygons(verts, polys)
    out = np.zeros((LENGTH, 256), np.uint8)
    down = Vector((0, 0, -1))
    for y in range(LENGTH):
        for x in range(256):
            hit = tree.ray_cast(Vector((x + 0.5, -y - 0.5, 200)), down)
            if hit[0] is not None and hit[0].z > 0.5:
                out[y, x] = min(255, int(round(hit[0].z)))
    return out


def export(objs):
    """The meshes as C arrays: textured tops (material 0) and coloured
    sides/models (material 1), triangles in board space."""
    tops, sides, ramp_tops, live_tops = [], [], [], []
    leaves = {-1: [], 1: []}
    bg3, crystals, net, canopy = [], [], [], []
    boulders = {}
    shop = []
    tracks = set()
    dropped = {}
    depsgraph = bpy.context.evaluated_depsgraph_get()
    for obj in objs:
        if obj.get('shop_palette') and obj.name == 'shop.sign':
            continue  # the game builds it, to turn it (its shape: build_model.SIGN)
        mesh = obj.evaluated_get(depsgraph).to_mesh()
        mesh.calc_loop_triangles()
        uv = mesh.uv_layers['UV'].data
        col = mesh.color_attributes['Col'].data
        matrix = obj.matrix_world
        normal_matrix = matrix.to_3x3().inverted().transposed()
        for tri in mesh.loop_triangles:
            poly = mesh.polygons[tri.polygon_index]
            verts = []
            for li in tri.loops:
                loop = mesh.loops[li]
                co = matrix @ mesh.vertices[loop.vertex_index].co
                n = (normal_matrix @ (loop.normal if poly.use_smooth else poly.normal)).normalized()
                if (poly.material_index in (0, 2) and obj.get('painted_light')) or obj.get('lamp') or obj.get('shop_palette'):
                    # The HD art has its lighting painted in. Use the same
                    # light response as the flat live playfield.
                    n = Vector((0, 0, 1))
                c = col[li].color
                verts.append((co.x, -co.y, co.z, uv[li].uv[0], uv[li].uv[1], n.x, -n.y, n.z,
                              round(c[0] * 255), round(c[1] * 255), round(c[2] * 255)))
            # Faces looking down are never seen (the table is below them).
            if poly.normal.z < -0.9:
                # (textured tops and ramp surfaces never look down: if one
                # does it was turned over by mistake)
                if (poly.material_index != 1 or obj.get('kind') == 'ramps') and (matrix @ poly.center).z > 2.0:
                    dropped[obj.name] = dropped.get(obj.name, 0) + 1
                continue
            if obj.get('shop_palette'):
                # Its colours go to a sheet of their own (shop_sheet.py).
                corners = [mesh.vertices[mesh.loops[li].vertex_index].co for li in tri.loops]
                spots = shop_sheet.place(obj.name, [(c.x, -c.y, c.z) for c in corners], [v[8:] for v in verts])
                verts = [v[:3] + spot + v[5:8] + (255, 255, 255) for v, spot in zip(verts, spots)]
            # Board space mirrors y: keep the winding.
            verts = [verts[0], verts[2], verts[1]]
            if obj.get('shop_palette') and not obj.get('leaf'):
                shop.append(verts)
            elif obj.get('leaf'):
                tracks.add(tuple(obj['track']))
                leaves[obj['leaf']].append(verts)
            elif 'boulder' in obj:
                boulders.setdefault(obj['boulder'], []).append(verts)
            elif obj.get('canopy'):
                canopy.append(verts)
            elif obj.get('net'):
                net.append(verts)
            elif obj.get('crystals'):
                crystals.append(verts)
            elif obj.get('live_bg3'):
                bg3.append(verts)
            else:
                (tops, sides, ramp_tops, live_tops)[poly.material_index].append(verts)
        obj.evaluated_get(depsgraph).to_mesh_clear()
    prefix = 'k' + name.capitalize()
    lines = [f'/* Generated by 3ds_port/tools/board/blender/scene.py for {name}: the modelled table. */',
             '/* Triangles: x, y, z (board pixels), u, v, normal, colour; tops sample the',
             ' * art texture, sides use their colour. Sorted down the table. */']
    if lane_projection(objs):
        lines.append(f'#define {name.upper()}_MODEL_LANE_PROJECTION {lane_projection(objs):.6f}f')
    parts = [('Tops', tops), ('Sides', sides), ('RampTops', ramp_tops), ('LiveTops', live_tops)]
    for stage, tris in sorted(boulders.items()):
        parts.append((f'Boulder{stage}', tris))
    if canopy:
        parts.append(('Canopy', canopy))
    if net:
        parts.append(('Net', net))
    if crystals:
        parts.append(('Crystals', crystals))
    if bg3:
        parts.append(('Indicator', bg3))
    if name == 'sapphire':
        sapphire.export_lanes(lines)
    if tracks:
        if len(tracks) != 1 or not all(leaves.values()):
            raise ValueError('Both shop doors must share a track')
        parts.extend([('DoorLeft', leaves[-1]), ('DoorRight', leaves[1])])
        track = ', '.join(f'{v:.8f}f' for v in tracks.pop())
        lines.append(f'static const float {prefix}ModelTrack[3] = {{{track}}};')
    if shop:
        parts.append(('Shop', shop))
        drum = next(obj for obj in objs if obj.name == 'shop.body')
        place = (drum.location.x, -drum.location.y, drum.rotation_euler.z)
        lines.append('/* The shop\'s axis and the way it faces, and its sign (build_model.py\'s SIGN). */')
        for label, values in (('ShopPlace', place), ('ShopSign', build_model.SIGN)):
            lines.append(f'static const float {prefix}Model{label}[{len(values)}] = {{'
                         + ', '.join(f'{v:.6f}f' for v in values) + '};')
        shop_sheet.write(out_path.replace('_model.h', '_shop.json'), build_model.SIGN)
    if HANDMADE and name == 'ruby':
        lines.append('#define RUBY_MODEL_MULTIPLIER 1')
        lines.append(f'#define RUBY_MULTIPLIER_YAW {build_model.MULTIPLIER_YAW:.8f}f')
        for axis, offset in zip('XYZ', build_model.MULTIPLIER_OFFSET):
            lines.append(f'#define RUBY_MULTIPLIER_{axis} {offset:.3f}f')
    if any(obj.name == 'machine.backbox' for obj in objs):
        lines.append(f'#define {prefix.upper()[1:]}_MODEL_MACHINE 1')
    for label, tris in parts:
        tris.sort(key=lambda t: min(v[1] for v in t))
        lines.append(f'#define {prefix.upper()[1:]}_MODEL_{label.upper()} {len(tris)}')
        lines.append(f'static const float {prefix}Model{label}[][3][8] = {{')
        for t in tris:
            # Texture coordinates need five decimals: two would move the art
            # by up to a pixel and a half per vertex.
            lines.append('    {' + ', '.join('{' + ', '.join('%.5f' % c if i in (3, 4) else '%.2f' % c
                                                            for i, c in enumerate(v[:8])) + '}' for v in t) + '},')
        lines.append('};')
        lines.append(f'static const unsigned char {prefix}Model{label}Colours[][3][3] = {{')
        for t in tris:
            lines.append('    {' + ', '.join('{%d, %d, %d}' % v[8:] for v in t) + '},')
        lines.append('};')
    # The tops' textures: HD redraws, RGB565, rows top to bottom.
    for label, rgb, ours in (('TopTexture', HD[0], OURS[0]), ('RampTopTexture', HD[1], OURS[1])):
        h, w, _ = rgb.shape
        lines.append(f'#define {prefix.upper()[1:]}_MODEL_{label.upper()}_WIDTH {w}')
        lines.append(f'#define {prefix.upper()[1:]}_MODEL_{label.upper()}_ROWS {h}')
        for condition, pixels in (('#ifndef ROM_IMPORT', rgb), ('#else', ours)):
            packed = ((pixels[..., 0].astype(np.uint32) >> 3) << 11) | ((pixels[..., 1].astype(np.uint32) >> 2) << 5) | \
                (pixels[..., 2].astype(np.uint32) >> 3)
            lines.append(condition)
            lines.append(f'static const unsigned short {prefix}Model{label}[{h} * {w}] = {{')
            for row in packed:
                lines.append('    ' + ','.join(str(int(v)) for v in row) + ',')
            lines.append('};')
        lines.append('#endif')
    # The backglass's logo, premultiplied RGB and alpha a dot (machine.py,
    # led.py): what the device draws over the Pokémon it puts in.
    rgb, alpha = machine.LOGO[0] if BACKGLASS_LOGO else (np.zeros((64, 106, 3), int), np.zeros((64, 106), int))
    lines.append(f'static const unsigned char {prefix}ModelBackglassLogo[64 * 106 * 4] = {{')
    for row in np.concatenate((rgb, alpha[..., None]), axis=2):
        lines.append('    ' + ','.join(str(int(v)) for v in row.reshape(-1)) + ',')
    lines.append('};')
    # The relief's height per pixel: where sprites stand (3ds_table.c).
    heights = relief_heights(objs)
    lines.append('/* The modelled relief\'s top per board pixel (rows top to bottom). */')
    lines.append(f'#define {prefix.upper()[1:]}_MODEL_HEIGHT_ROWS {LENGTH}')
    lines.append(f'static const unsigned char {prefix}ModelHeights[{LENGTH} * 256] = {{')
    for row in heights:
        lines.append('    ' + ','.join(str(int(v)) for v in row) + ',')
    lines.append('};')
    if DOOR:
        lines.append('/* The Mart\'s doorway: centre x, y, sill height, outward normal, width, height. */')
        lines.append(f'#define {prefix.upper()[1:]}_MODEL_DOOR 1')
        lines.append(f'static const float {prefix}ModelDoor[7] = {{' + ', '.join('%.2f' % v for v in DOOR) + '};')
    open(out_path, 'w').write('\n'.join(lines) + '\n')
    print(f'{name}: {len(tops)} top, {len(sides)} side, {len(ramp_tops)} ramp, {len(live_tops)} live, {sum(map(len, leaves.values()))} door triangles')
    # Faces turned over by mistake (the 3DS would not draw them).
    if dropped:
        print('dropped faces looking down: ' + ', '.join(f'{k} {v}' for k, v in sorted(dropped.items())))


reset()
# A table modelled by hand (blender/NAME.blend, made with build_model.py in a
# Blender session): exported as it is instead of the relief generated here.
HANDMADE = os.path.join(HERE, f'{name}.blend')
if name == 'sapphire' or not os.path.exists(HANDMADE) or os.environ.get('HANDMADE') == '0':
    HANDMADE = None
if HANDMADE:
    import build_model  # noqa: E402
    build_model.load(scene_path)
    # Its cabinet's top: the art without what the model has as shapes.
    data['floor_full'] = build_model.cabinet_art(name)
elif name == 'sapphire':
    import sapphire
    sapphire.prepare(scene_path, data)
elif name in ('dusclops', 'kecleon', 'kyogre', 'groudon', 'rayquaza', 'spheal'):
    if name == 'dusclops':
        import dusclops as bonus
    elif name == 'kyogre':
        import kyogre as bonus
    elif name == 'groudon':
        import groudon as bonus
    elif name == 'rayquaza':
        import rayquaza as bonus
    elif name == 'spheal':
        import spheal as bonus
    else:
        import kecleon as bonus
    bonus.prepare(data)
HD = hd_textures()
# What both have that is ours, black where the game's drawing goes: the public
# build has only this and paints the rest from the player's ROM
# (switch_port/src/nx_rom_cabinets.c, a port of what is done here with the
# game's art: change both). A second sheet with no layer of the game on it is
# one plain colour.
OURS = [np.zeros_like(rgb) for rgb in HD]
if not any(data['ramp_full']):
    OURS[1][:] = HD[1]
BACKGLASS_LOGO = False
if name in ('sapphire', 'dusclops', 'kecleon', 'kyogre', 'groudon', 'rayquaza', 'spheal') or (HANDMADE and name == 'ruby'):
    import machine
    printed = dict(sapphire=name == 'sapphire',
                   short=name in ('dusclops', 'kecleon', 'kyogre', 'groudon', 'rayquaza', 'spheal'),
                   palette=bonus.PALETTE if name in ('dusclops', 'kyogre', 'groudon', 'rayquaza', 'spheal') else None)
    machine.print_art(HD[0], **printed)
    machine.print_art(OURS[0], **printed)
    if name in ('dusclops', 'kecleon', 'kyogre', 'groudon', 'rayquaza', 'spheal'):
        # (True: with the game's art, the Pokémon; None: only what is ours.)
        bonus.backglass(HD[1], HD[0], True)
        bonus.backglass(OURS[1], OURS[0], None)
    BACKGLASS_LOGO = True
SHOP_LANE = []
SHOP_TURN = 25.0


def shop_place(cx, cy, radius, fixed=False):
    """The shop where a modelled ramp ends at it: the stroke end nearest
    the shop (one that ends up high) is on its wall, the shop's centre a
    radius behind it along the stroke."""
    best = None
    for path in data.get('ramp_paths') or []:
        pts = path['points']
        for first, floor in ((True, path['floor'][0]), (False, path['floor'][1])):
            end = pts[0] if first else pts[-1]
            d = math.hypot(end[0] - cx, end[1] - cy)
            if not floor and (best is None or d < best[0]):
                best = (d, path, first)
    if best is None or best[0] > radius * 2:
        return cx, cy
    _, path, first = best
    pts = path['points'] if first else path['points'][::-1]
    (ex, ey), (px, py) = pts[0], pts[1]
    # Behind the end, the shop turned SHOP_TURN degrees to the left of the
    # ramp's line (towards the table's middle, as the original stands)...
    a = math.atan2(ey - py, ex - px) - math.radians(SHOP_TURN)
    ncx, ncy = ex + math.cos(a) * radius, ey + math.sin(a) * radius
    if fixed:
        # (a fixed shop stays where it is: the lane reaches it)
        ncx, ncy = cx, cy
    # ...and the lane's last stretch heading straight at its centre: it ends
    # on the wall where the line from the point before meets it.
    d = math.hypot(ncx - px, ncy - py) or 1
    ex, ey = ncx - (ncx - px) / d * radius, ncy - (ncy - py) / d * radius
    pts[0] = (ex, ey)
    path['points'] = pts if first else pts[::-1]
    path['door_end'] = 0 if first else -1
    width = path['width'] if 'width' in path else path['widths'][0 if first else -1]
    SHOP_LANE[:] = [ex, ey, width]
    return ncx, ncy


if data.get('mart'):
    # Placed first: it sets where its ramp ends. Where and how big the GBA
    # has it.
    mcx, mcy, mr = data['mart']
    mcx, mcy = shop_place(mcx, mcy, mr, fixed=True)
def handmade_objects():
    """The 'model' collection of the hand-made table: its meshes, with the
    materials made here, and the shop's doorway it recorded."""
    with bpy.data.libraries.load(HANDMADE) as (src, dst):
        dst.collections = [c for c in src.collections if c == 'model']
    out = []
    objects = list(dst.collections[0].objects)
    if name == 'ruby':
        # The live BG3 floor already shows all indicators. Omit their
        # duplicate raised meshes from rendering, shadows and height data.
        objects = [o for o in objects if o.type != 'MESH' or
                   not all(p.material_index == 3 for p in o.data.polygons)]
        build_model.finish_ruby(objects, HD[0], OURS[0])
    materials()
    if name == 'ruby':
        # Build the returns from their stations to separate both levels, and
        # the machine as the other tables' (machine.py), not as it was saved.
        objects = [o for o in objects if o.get('kind') != 'ramps' and not o.name.startswith(('button.', 'machine.'))]
        build_model.MATERIALS[:] = MATERIALS
        out.extend(build_model.guide_lights(bpy.context.collection))
        out.extend(build_model.ramps(bpy.context.collection, name))
        out.append(build_model.multiplier_sign(bpy.context.collection))
        # (The saved ones go first: the new take their names, which export looks for.)
        for old in [o for o in bpy.data.objects if o.name.startswith('machine.')]:
            bpy.data.objects.remove(old)
        out.extend(machine.build(bpy.context.collection, build_model.Builder))
    for obj in objects:
        if obj.type != 'MESH':
            continue
        bpy.context.collection.objects.link(obj)
        # (replacing the slots resets the faces' materials: kept)
        index = [p.material_index for p in obj.data.polygons]
        slots(obj)
        obj.data.polygons.foreach_set('material_index', index)
        out.append(obj)
    DOOR[:] = list(dst.collections[0].get('door') or [])
    return out


if HANDMADE:
    objs = handmade_objects()
elif name == 'sapphire':
    materials()
    objs = sapphire.build(bpy.context.collection, MATERIALS, catmull)
elif name in ('dusclops', 'kecleon', 'kyogre', 'groudon', 'rayquaza', 'spheal'):
    materials()
    objs = bonus.build(bpy.context.collection, MATERIALS)
else:
    materials()
    trim_under_ramps()
    objs = relief() + ramps() + pocket_floors() + button_models() + cabinet_slab() + raised_floor()
    # What each part is.
    for obj in objs:
        obj['kind'] = ('guides' if obj.name.startswith('walls')
                       else 'cabinet' if obj.name.startswith(('cabinet', 'slab'))
                       else 'ramps' if obj.name.startswith('ramp') else 'other')
    if data.get('mart'):
        shop = mart(mcx, mcy, mr, CABINET_HEIGHT)
        for obj in shop:
            obj['kind'] = 'dome' if obj.name.startswith('Sphere') else 'mart'
        objs += shop
export(objs)
if name == 'sapphire' and (os.environ.get('SAVE_BLEND') or preview_dir != '-'):
    floor_plane()
if os.environ.get('SAVE_BLEND'):
    # The scene as built, for working on it by hand (blender/build_model.py).
    bpy.context.scene['door'] = DOOR
    # Without its images, made here from the game's art: only what is ours
    # (meshes, materials, cameras). The session keeps them for the previews.
    import build_model  # noqa: E402
    build_model.save_without_images(os.environ['SAVE_BLEND'])
if name == 'ruby':
    ramp_ball_check(objs)
if preview_dir != '-':
    if name not in ('sapphire', 'dusclops', 'kecleon', 'kyogre', 'groudon', 'rayquaza', 'spheal'):
        floor_plane()
    previews(objs)
if os.environ.get('COMPARE'):
    compare(os.environ['COMPARE'])
