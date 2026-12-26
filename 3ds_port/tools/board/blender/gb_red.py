"""The Game Boy's Red table, modelled in Blender from its hand-drawn outlines
(../gb_red_shapes.py): the machine's body is the other tables' (machine.py),
the rest is here.

blender -b --python gb_red.py -- PLAN.png OUT.h [CUT.json]

PLAN.png is the table painted from above (switch_port/scripts/gb_red_art.py):
what looks up takes its texture from it, by its place. OUT.h is laid out as the
other tables' models (scene.py), so that nx_table.c loads it with the same
code, with the parts that move or come and go apart: kGbRedModelNAME.
CUT.json: the walls cut just above the playfield, a list of segments a part,
for scripts/gb_red_walls.py --model.

Board units: x right, y down the table, z up; Blender has (x, -y, z).
"""
import json
import math
import os
import random
import sys

import bpy
import numpy as np
from mathutils import Vector

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import build_model as bm  # noqa: E402
import gb_red_shapes as shapes  # noqa: E402
import machine  # noqa: E402

DECK = 12.0           # the cabinet's top
LIP = 12.4            # the bright edge round the playfield: too low for an ink that would come and go
GUIDE, LOW_GUIDE = 11.0, 7.5
POST = 14.5
LOW_FROM = 330.0      # guides nearer the player are lower, as Ruby's
PLAN_ROWS = 512.0     # (GBRED_PLAN_ROWS)
PREFIX = 'GbRed'      # of what is written; gb_bonus.py and gb_blue.py have their own

LIME, LIME_LIGHT = (188, 232, 40), (232, 252, 128)
WINE, WINE_DEEP = (150, 10, 42), (84, 8, 44)
RED, RED_LIGHT, RED_DARK = (222, 22, 42), (255, 84, 80), (156, 8, 36)
BLUE, BLUE_LIGHT = (52, 170, 246), (150, 226, 255)
BLUE_SIDE, BLUE_DEEP = (10, 92, 222), (14, 44, 138)
ORANGE, ORANGE_LIGHT = (255, 124, 24), (255, 204, 92)
NAVY, STEEL, CHROME, WHITE = (30, 34, 78), (110, 124, 160), (190, 206, 232), (250, 252, 255)
CREAM = (255, 246, 226)
GOLD = (255, 196, 44)

ROUND = lambda x, y: 99.0  # noqa: E731  (a piece thick enough for its bevel)
model = None


def board(points):
    return [shapes.board(*p) for p in points]


def loop_of(nodes, step=1.2):
    """An outline in board units, walked with its inside on the left."""
    loop = bm.reduce_closed(board(shapes.curve(nodes, step)), .06)
    return loop if bm.area(loop) > 0 else loop[::-1]


def set_back(loop, hole=False):
    """An outline moved away from the ball (shapes.SET_BACK)."""
    solid = thickness(loop)
    if hole:
        moved = parallel(loop, shapes.SET_BACK * shapes.SCALE, lambda x, y: -solid(x, y), True)
    else:
        moved = tips(loop, bm.offset_ring(loop, shapes.SET_BACK * shapes.SCALE, solid))
    moved = bm.reduce_closed(moved, .06)
    return moved if bm.area(moved) > 0 else moved[::-1]


def parallel(loop, depth, solid, hole):
    """bm.offset_ring for a piece with room for it: the loop's points, each
    `depth` into the solid. Near a sharp corner those of its two sides would
    pass each other, and all of them go to where the sides meet."""
    p, n = np.array(loop, float), len(loop)
    way = np.roll(p, -1, 0) - p
    way /= np.maximum(np.linalg.norm(way, axis=1), 1e-9)[:, None]
    side = np.stack([-way[:, 1], way[:, 0]], 1) * (1 if (bm.area(loop) > 0) != hole else -1)
    m = side + np.roll(side, 1, 0)
    m /= np.maximum(np.linalg.norm(m, axis=1), 1e-9)[:, None]
    q = p + m * depth * np.minimum(2.0, 1 / np.maximum(.3, (m * side).sum(1)))[:, None]
    good = np.array([solid(x, y) > depth * .97 - .01 for x, y in q])
    out = q.copy()
    for i in range(n):
        if good[i] or not good[i - 1]:
            continue
        run = [i]
        while not good[(run[-1] + 1) % n] and len(run) < n:
            run.append((run[-1] + 1) % n)
        chain = [(run[0] + k) % n for k in range(-3, len(run) + 3)]
        met = None
        for a in range(len(chain) - 1):
            for c in range(len(chain) - 2, a + 1, -1):
                o, r = q[chain[a]], q[chain[a + 1]] - q[chain[a]]
                u, s = q[chain[c]], q[chain[c + 1]] - q[chain[c]]
                cross = r[0] * s[1] - r[1] * s[0]
                if met is not None or abs(cross) < 1e-9:
                    continue
                t = ((u - o)[0] * s[1] - (u - o)[1] * s[0]) / cross
                v = ((u - o)[0] * r[1] - (u - o)[1] * r[0]) / cross
                if 0 <= t <= 1 and 0 <= v <= 1 and solid(*(o + r * t)) > depth * .9:
                    met = (a + 1, c, o + r * t)
        if met:
            for k in chain[met[0]:met[1] + 1]:
                out[k] = met[2]
        else:
            for at, k in enumerate(run):
                out[k] = q[chain[2] if at < len(run) / 2 else chain[-3]]
    return [tuple(v) for v in out]


def tips(loop, moved):
    """The ends of a thin piece, which has no depth to go back into: they go
    back along it."""
    p, q = np.array(loop, float), np.array(moved, float)
    if len(p) != len(q):
        return moved
    n, side = len(p), 1 if bm.area(loop) > 0 else -1
    step = np.linalg.norm(np.roll(p, -1, 0) - p, axis=1)
    want = shapes.SET_BACK * shapes.SCALE
    for i in range(n):
        ends = []
        for way in (1, -1):
            j, gone = i, 0
            while gone < 3.2:
                gone += step[j if way > 0 else j - 1]
                j = (j + way) % n
            ends.append(p[j])
        a, b = ends[0] - p[i], ends[1] - p[i]
        if a @ b / (np.linalg.norm(a) * np.linalg.norm(b)) < .1 or (a[0] * b[1] - a[1] * b[0]) * side < 0:
            continue
        axis = a / np.linalg.norm(a) + b / np.linalg.norm(b)
        axis /= np.linalg.norm(axis)
        short = want - (q[i] - p[i]) @ axis
        if short > 0:
            q[i] += axis * short
    return [tuple(v) for v in q]


def back_line(nodes, step, way):
    """The same for an open line, to the side `way` (1 or -1) of its course."""
    line = np.array(board(shapes.curve(nodes, step, False)))
    course = np.gradient(line, axis=0)
    course /= np.linalg.norm(course, axis=1)[:, None]
    side = np.stack([course[:, 1], -course[:, 0]], 1) * way
    return line + side * shapes.SET_BACK * shapes.SCALE, side


def thickness(loop):
    """How deep a point is inside a piece, for the bevels of thin ones."""
    p = np.array(loop)
    a, d = p, np.roll(p, -1, 0) - p
    size = (d * d).sum(1)

    def at(x, y):
        t = np.clip(((x - a[:, 0]) * d[:, 0] + (y - a[:, 1]) * d[:, 1]) / np.maximum(size, 1e-9), 0, 1)
        dist = np.hypot(a[:, 0] + t * d[:, 0] - x, a[:, 1] + t * d[:, 1] - y).min()
        return dist if bm.inside((x, y), loop) else -dist
    return at


def plan_uv(b, f):
    """A face painted by the plan."""
    f.material_index = 2
    for corner in f.loops:
        corner[b.uv].uv = (corner.vert.co.x / 256, 1 + corner.vert.co.y / PLAN_ROWS)
        corner[b.col] = (1, 1, 1, 1)


def rings(b, loop, steps, solid=ROUND, hole=False, meet=False):
    """A wall in steps: (how far in from the outline, height, colour of the
    band up to there). Returns its last ring for a cap."""
    if (bm.area(loop) > 0) == hole:
        loop = loop[::-1]
    last = None
    for depth, z, colour in steps:
        flat = loop if not depth else parallel(loop, depth, solid, hole) if hole or meet else bm.offset_ring(loop, depth, solid)
        ring = [b.vert(x, y, z) for x, y in flat]
        if last:
            b.strip(last, ring, colour, smooth=True)
        last = ring
    return [(x, y, v) for (x, y), v in zip(flat, last)]


def capped(b, ring, colour, painted=False):
    """The top on a wall's last ring, at its height (also the points the
    triangulation adds where a bevel crosses itself at a sharp corner)."""
    before = set(b.bm.faces)
    b.cap([ring], ring[0][2].co.z, colour)
    if painted:
        for f in set(b.bm.faces) - before:
            plan_uv(b, f)


def disc(b, x, y, profile, n=28, cap=True):
    """A turned piece: (radius, height, colour of the band up to there)."""
    last = None
    for r, z, colour in profile:
        ring = [b.vert(x + r * math.cos(j * math.tau / n), y + r * math.sin(j * math.tau / n), z) for j in range(n)]
        if last:
            b.strip(last, ring, colour, smooth=True)
        last = ring
    if cap:
        b.face(last, profile[-1][2])


def screw(b, x, y, z):
    disc(b, x, y, [(3.1, z - .4, NAVY), (3.0, z + .5, STEEL), (2.2, z + 1.3, CHROME), (1.1, z + 1.6, WHITE)], 14)
    # Its slot.
    c, s = math.cos(.7), math.sin(.7)
    b.face([b.vert(x + u * c - v * s, y + u * s + v * c, z + 1.72) for u, v in ((-2, -.42), (2, -.42), (2, .42), (-2, .42))], NAVY)


# ── The cabinet ──────────────────────────────────────────────────────────

SLAB = (-4.6, -20.0, 260.6, 458.0)


def cabinet():
    b = bm.Builder('cabinet')
    loop = set_back(loop_of(shapes.FIELD_DRAWN), True)
    solid = thickness(loop)
    outside = lambda x, y: -solid(x, y)  # noqa: E731
    inner = rings(b, loop, [(0, 0, WINE_DEEP), (0, 4.5, WINE_DEEP), (0, 10.6, WINE), (.5, 12.2, LIME), (1.5, LIP, LIME_LIGHT),
                            (3.3, LIP, LIME), (3.7, DECK + .1, NAVY), (4.1, DECK + .1, NAVY)], outside, hole=True)
    x0, y0, x1, y1 = SLAB
    rim = [(x0, y0), (x1, y0), (x1, y1), (x0, y1)]
    outer = [(x, y, b.vert(x, y, DECK)) for x, y in rim]
    before = set(b.bm.faces)
    # Cut across the rise of the back, for it to bend.
    lines = [((-60, y), (320, y)) for y in (-8, 4, 14, 22, 29, 35)]
    b.cap([outer, inner], DECK, RED, constraints=lines)
    for f in set(b.bm.faces) - before:
        c = f.calc_center_median()
        if 0 < c.x < 256:
            plan_uv(b, f)
    # The back rises under the header, behind the arch.
    for v in b.bm.verts:
        y = -v.co.y
        if v.co.z > DECK - .5 and y < 35:
            v.co.z += np.interp(y, [-20, -8, 4, 14, 22, 29, 35], [44, 31, 19.5, 11, 5.4, 1.6, 0])
    for x, y in shapes.SCREWS:
        x, y = shapes.board(x, y)
        screw(b, x, y, DECK + np.interp(y, [-20, -8, 4, 14, 22, 29, 35], [44, 31, 19.5, 11, 5.4, 1.6, 0]))
    return b.finish('cabinet', model)


def floor():
    """The playfield, with the hole where Ditto waits and what is under it."""
    b = bm.Builder('floor')
    x, y = shapes.board(*shapes.HOLE)
    r = shapes.HOLE_RADIUS * shapes.SCALE
    n = 32
    ring = [(x + r * math.cos(j * math.tau / n), y + r * math.sin(j * math.tau / n)) for j in range(n)]
    edge = [(0, 26), (256, 26), (256, 474), (0, 474)]
    before = set(b.bm.faces)
    b.cap([[(u, v, b.vert(u, v, 0)) for u, v in edge], [(u, v, b.vert(u, v, 0)) for u, v in ring]], 0, CREAM)
    for f in set(b.bm.faces) - before:
        plan_uv(b, f)
    down = ring[::-1] if bm.area(ring) > 0 else ring
    last = None
    for k, z, colour in ((1, 0, NAVY), (1, -5, (60, 16, 62)), (.96, -12, (26, 12, 40)), (.9, -13, (12, 8, 24))):
        now = [b.vert(x + (u - x) * k, y + (v - y) * k, z) for u, v in down]
        if last:
            b.strip(last, now, colour)
        last = now
    b.face(last, (10, 7, 20))
    out = [b.finish('cabinet', model)]
    # Its rim, on the floor.
    b = bm.Builder('hole')
    disc(b, x, y, [(r + 1.6, 0, RED), (r + 1.3, 1.3, RED_LIGHT), (r + .5, 1.7, GOLD), (r - .1, .9, GOLD), (r - .1, 0, RED_DARK)], n, False)
    return out + [b.finish('cabinet', model)]


# ── The guides ───────────────────────────────────────────────────────────

GUIDES = (BLUE_DEEP, BLUE_SIDE, BLUE_LIGHT, BLUE)
NARROW = False  # the slings' bevel, for their top to be the plan's (gb_blue.py)


def guide(name, nodes, height, colours=None, panel=None, sharp=False):
    """A guide: an upright wall, a wide soft bevel and its painted top.
    panel: the top's middle sunk that far inside a rim. sharp: its outline is
    already set back, and its bevels meet at its corners."""
    deep, side, light, _ = colours or GUIDES
    b = bm.Builder('guide.' + name)
    loop = loop_of(nodes) if sharp else set_back(loop_of(nodes))
    solid = thickness(loop)
    steps = [(0, 0, deep), (0, height * .36, deep), (0, height - 2.0, side), (.55, height - .75, light), (1.6, height, light)]
    if sharp and NARROW:
        steps = steps[:2] + [(0, height - .7, side), (.5, height, light)]
    if panel:
        steps += [(panel, height, light), (panel + .7, height - 1.2, side)]
    ring = rings(b, loop, steps, solid, meet=sharp)
    capped(b, ring, BLUE, True)
    return b, loop


def crescent():
    b, _ = guide('crescent', shapes.CRESCENT, 10.0, (WINE_DEEP, RED, LIME_LIGHT, LIME))
    # Its horns come down to the floor instead of ending in a cut.
    ends = [shapes.board(*n[:2]) for n in shapes.CRESCENT if len(n) == 3]
    for v in b.bm.verts:
        t = min(1, min(math.dist((v.co.x, -v.co.y), e) for e in ends) / 17)
        v.co.z *= .12 + .88 * math.sin(t * math.pi / 2)
    return b.finish('guides', model)


def post(name, nodes):
    """The two posts that hold the roof: taller than it, with a lamp's cap."""
    b = bm.Builder('guide.' + name)
    loop = set_back(loop_of(nodes))
    solid = thickness(loop)
    deep, side, light, top = GUIDES
    ring = rings(b, loop, [(0, 0, deep), (0, 6, deep), (0, POST - 2, side), (.7, POST - .6, light),
                           (1.7, POST, WHITE), (2.3, POST, light), (2.7, POST - .6, top)], solid)
    capped(b, ring, light)
    return b.finish('guides', model)


def bolt(b, x, y, r, z, height, top, side, turn=0.0):
    points = [(.42, -1), (-.62, .12), (-.10, .12), (-.44, 1), (.66, -.24), (.10, -.24)]
    loop = [(x + r * (u * math.cos(turn) - v * math.sin(turn)), y + r * (u * math.sin(turn) + v * math.cos(turn))) for u, v in points]
    loop = loop if bm.area(loop) > 0 else loop[::-1]
    ring = rings(b, loop, [(0, z, side), (0, z + height - .5, side), (.35, z + height, top)])
    capped(b, ring, top)


DIAL_BOLT = (BLUE, BLUE_SIDE)


def charge_dial(b):
    """Pikachu's charge: a dial on a guide, sixteen lamps round a bolt."""
    x, y = shapes.board(*shapes.DIAL)
    r = shapes.DIAL_RADIUS * shapes.SCALE
    z = GUIDE
    disc(b, x, y, [(r + 1.0, z - .8, NAVY), (r + .8, z + 1.2, NAVY), (r, z + 2.4, CHROME), (r - 1.0, z + 2.6, WHITE), (r - 1.6, z + 1.7, STEEL)],
         36, False)
    disc(b, x, y, [(r - 1.6, z + 1.7, NAVY), (r - 4.2, z + 1.7, NAVY), (r - 4.7, z + 2.3, CHROME), (r - 5.4, z + 2.3, WHITE), (.5, z + 2.3, WHITE)], 36)
    bolt(b, x + .2, y, r - 4.6, z + 2.2, 1.6, *DIAL_BOLT, .10)


def digit_plate(b, i):
    """The dark window of a digit, at a guide's end."""
    x, y, degrees = shapes.DIGITS[i]
    x, y = shapes.board(x, y)
    loop = turned(shapes.curve([(-3.1, -4.1, 1.2), (3.1, -4.1, 1.2), (3.1, 4.1, 1.2), (-3.1, 4.1, 1.2)], .6), x, y, degrees)
    ring = rings(b, loop, [(0, GUIDE - .4, NAVY), (0, GUIDE + .5, STEEL), (.35, GUIDE + .8, CHROME), (.7, GUIDE + .5, NAVY)])
    capped(b, ring, (18, 22, 58))


def islands():
    out = []
    b, _ = guide('left_island', shapes.LEFT_ISLAND, GUIDE, panel=None)
    # Staryu's stand, at its foot.
    x, y = shapes.board(*shapes.STARYU)
    disc(b, x, y, [(12.6, GUIDE - 2, NAVY), (12.6, GUIDE + .6, NAVY), (12.0, GUIDE + 1.4, GOLD), (10.7, GUIDE + 1.6, ORANGE_LIGHT),
                   (10.2, GUIDE + 1.0, NAVY), (0.6, GUIDE + 1.0, (44, 96, 214))], 32)
    out.append(b.finish('guides', model))
    b, _ = guide('right_island', shapes.RIGHT_ISLAND, GUIDE)
    charge_dial(b)
    digit_plate(b, 1)
    out.append(b.finish('guides', model))
    b, _ = guide('left_guide', shapes.LEFT_GUIDE, GUIDE)
    digit_plate(b, 0)
    out.append(b.finish('guides', model))
    return out + rails()


def rails():
    """The lower half's guides."""
    out = []
    for name, nodes in (('left_rail', shapes.LEFT_RAIL_DRAWN), ('right_rail', shapes.RIGHT_RAIL_DRAWN),
                        ('left_sling', shapes.LEFT_SLING_DRAWN), ('right_sling', shapes.RIGHT_SLING_DRAWN)):
        low = min(shapes.board(*n[:2])[1] for n in nodes) > LOW_FROM - 10
        b, _ = guide(name, nodes, LOW_GUIDE if low else GUIDE, sharp=name.endswith('sling'))
        out.append(b.finish('guides', model))
    # Where the old table's post is, between the flippers: a stud flat on the
    # floor, for the ball to go over (nx_gb_walls.c).
    b = bm.Builder('guide.drain_post')
    x, y = shapes.board(80, 277.2)
    disc(b, x, y, [(3.0, 0, NAVY), (2.8, .5, STEEL), (2.1, .8, CHROME), (1.9, .6, RED_DARK), (1.5, .9, RED), (.7, 1.1, RED_LIGHT)], 24)
    out.append(b.finish('guides', model))
    return out


# ── The lights ───────────────────────────────────────────────────────────

LENS = {'dot': 4.0, 'bar': (2.5, 4.3), 'arrow': 6.4, 'ball': 5.2, 'saver': (22.5, 5.2), 'again': (22.5, 5.2)}
WORDS = {'saver': 'SAVER', 'again': 'AGAIN'}
SHAPED = {}  # kinds with an outline of their own (gb_blue.py)


def lens_loop(kind, grow=0.0):
    """A lens's outline about its middle, its top up the board."""
    if kind in WORDS:
        w, h = (v + grow for v in LENS[kind])
        return shapes.curve([(-w, -h, 2.4), (w, -h, 2.4), (w, h, 2.4), (-w, h, 2.4)], .8)
    if kind in SHAPED:
        return SHAPED[kind](grow)
    if kind in ('dot', 'ball'):
        r = LENS[kind] + grow
        return [(r * math.cos(j * math.tau / 24), r * math.sin(j * math.tau / 24)) for j in range(24)]
    if kind == 'bar':
        w, h = (v + grow for v in LENS['bar'])
        return shapes.curve([(-w, -h, .9), (w, -h, .9), (w, h, .9), (-w, h, .9)], .5)
    r = LENS['arrow'] + grow * 1.5
    return shapes.curve([(0, -r * 1.1, .7), (r * .74, r * .74, .7), (-r * .74, r * .74, .7)], .5)


def turned(loop, x, y, degrees):
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    out = [(x + u * c - v * s, y + u * s + v * c) for u, v in loop]
    return out if bm.area(out) > 0 else out[::-1]


def bezels():
    """Each lamp's rim; its lens is the renderer's, which lights it."""
    b = bm.Builder('bezels')
    for _, kind, x, y, degrees in shapes.LAMPS:
        if (x, y) == shapes.UNDER_FLAP or kind == 'field':  # (the field's turns: a part of its own)
            continue
        x, y = shapes.board(x, y)
        ring = rings(b, turned(lens_loop(kind, 1.5), x, y, degrees),
                     [(0, 0, NAVY), (.25, .7, NAVY), (.8, .9, CHROME), (1.1, .85, CHROME), (1.5, .35, NAVY)])
        capped(b, ring, (60, 66, 110))
    return b.finish('other', model)


def lenses():
    """One lens a kind, about the origin: a low dome, brightest inside."""
    out = []
    for text in WORDS.values():
        b = bm.Builder('Lens' + text.capitalize())
        letters(b, text, 6.4, 6.6, .24, .2, .9, (255, 255, 255), (150, 150, 150))
        out.append(b.finish('free', model))
    for digit in '0123456789':
        b = bm.Builder('Digit' + digit)
        letters(b, digit, 4.0, 5.8, 0, 0, .5, (255, 255, 255), (150, 150, 150))
        out.append(b.finish('free', model))
    for c in 'CAVE':
        b = bm.Builder('Letter' + c)
        letters(b, c, 3.6, 4.4, 0, 1.2, .25, (255, 255, 255), (150, 150, 150))
        out.append(b.finish('free', model))
    # The Poké Ball: its top, and the rest.
    r = LENS['ball']
    for name, sign in (('LensBallTop', -1), ('LensBallBase', 1)):
        b = bm.Builder(name)
        def half(q, y0, z):
            a0 = math.asin(min(1, y0 / q))
            return [(q * math.cos(a0 + (math.pi - 2 * a0) * j / 14), sign * q * math.sin(a0 + (math.pi - 2 * a0) * j / 14), z) for j in range(15)]
        last = None
        for q, z, shade in ((r, .4, 150), (r - .5, 1.1, 190), (r - 1.8, 1.5, 235), (r - 3.2, 1.6, 255)):
            ring = [b.vert(*p) for p in half(q, .8, z)]
            if last:
                for j in range(14):
                    face = [last[j], last[j + 1], ring[j + 1], ring[j]]
                    b.face(face if sign > 0 else face[::-1], (shade,) * 3)
            last = ring
        b.face(last if sign > 0 else last[::-1], (255, 255, 255))
        out.append(b.finish('free', model))
    b = bm.Builder('LensBallKnob')
    disc(b, 0, 0, [(1.9, .6, (90, 90, 90)), (1.7, 1.8, (200, 200, 200)), (1.0, 2.0, (255, 255, 255))], 16)
    out.append(b.finish('free', model))
    return out + [lens(kind) for kind in ('dot', 'bar', 'arrow')]


def lens(kind):
    """One of those that are only an outline."""
    b = bm.Builder('Lens' + kind.capitalize())
    loop = turned(lens_loop(kind), 0, 0, 0)
    ring = rings(b, loop, [(0, .4, (120, 120, 120)), (.35, .8, (176, 176, 176)), (1.0, 1.15, (226, 226, 226)), (1.5, 1.25, (255, 255, 255))],
                 thickness(loop))
    capped(b, ring, (255, 255, 255))
    return b.finish('free', model)


# ── The bumpers' beds ────────────────────────────────────────────────────

def bumper_beds():
    """A pop bumper's skirt and collar under each Voltorb, as wide as what the
    ball meets."""
    b = bm.Builder('bumpers')
    r = (shapes.VOLTORB_RADIUS - shapes.SET_BACK) * shapes.SCALE
    for p in shapes.VOLTORB:
        x, y = shapes.board(*p)
        disc(b, x, y, [(r + 3.4, 0, NAVY), (r + 3.0, .8, STEEL), (r + .8, 1.5, CHROME), (r - .6, 1.7, NAVY), (r - .6, 2.4, NAVY),
                       (r, 3.0, RED_DARK), (r, 4.6, RED), (r - .8, 5.4, RED_LIGHT), (r - 2.6, 5.6, NAVY), (r - 4, 5.2, NAVY)], 36)
    return b.finish('other', model)


# ── The parts that move ──────────────────────────────────────────────────

GLASS, GLASS_LIGHT, GLASS_SIDE = (30, 122, 232), (120, 208, 255), (14, 78, 200)


def shutters():
    """The roof over the Voltorb: three curved panels in frames, which go down
    into the floor."""
    out = []
    for i, nodes in enumerate(shapes.SHUTTERS):
        b = bm.Builder(f'Shutter{i}')
        # (Its ends reach the posts, which stand back too.)
        middle = sum(n[0] for n in nodes) / len(nodes)
        reach = {-1: .8 if i == 0 else 1.4, 1: .8 if i == 2 else 1.4}
        loop = set_back(loop_of([(n[0] + (1 if n[0] > middle else -1) * reach[1 if n[0] > middle else -1] * shapes.SET_BACK, *n[1:])
                                 if len(n) == 3 else n for n in nodes]))
        solid = thickness(loop)
        h = 9.6
        ring = rings(b, loop, [(0, -.5, BLUE_DEEP), (0, 4.0, BLUE_DEEP), (0, h - 1.5, GLASS_SIDE), (.5, h - .5, WHITE), (1.3, h, GLASS_LIGHT),
                               (2.2, h, WHITE), (2.8, h - 1.7, GLASS_SIDE)], solid)
        capped(b, ring, GLASS)
        # Ribs across the panel, towards the bumpers.
        xs = [x for x, _ in loop]
        ys = [y for _, y in loop]
        cx, cy = (min(xs) + max(xs)) / 2, (min(ys) + max(ys)) / 2
        for ax in np.arange(cx - 24, cx + 24, 4.0):
            # Slanting, each a low ridge.
            line = [(ax + (y - cy) * .45, y) for y in np.arange(min(ys), max(ys), .3)]
            across = [p for p in line if solid(*p) > 2.9]
            if len(across) > 8:
                a, c = across[0], across[-1]
                foot = [b.vert(p[0] + u, p[1], h - 1.7) for p in (a, c) for u in (-.9, .9)]
                top = [b.vert(p[0], p[1], h - .7) for p in (a, c)]
                b.face([foot[0], top[0], top[1], foot[2]], GLASS_LIGHT)
                b.face([top[0], foot[1], foot[3], top[1]], (62, 160, 244))
        out.append(b.finish('moving', model))
    return out


def flap():
    b = bm.Builder('Flap')
    loop = set_back(loop_of(shapes.FLAP))
    solid = thickness(loop)
    h = 9.4
    ring = rings(b, loop, [(0, -.5, WINE_DEEP), (0, 3.6, WINE_DEEP), (0, h - 1.6, (214, 60, 14)), (.6, h - .5, ORANGE_LIGHT), (1.5, h, ORANGE_LIGHT),
                           (2.2, h - .5, (214, 60, 14))], solid)
    capped(b, ring, ORANGE)
    # Three arrows down its length, the way it turns the ball.
    for t in (.36, .52, .68):
        line = board(shapes.curve(shapes.FLAP[:8], 1.0, False))
        other = board(shapes.curve(shapes.FLAP[8:], 1.0, False))[::-1]
        p, q = np.array(line[int(t * len(line))]), np.array(other[int(t * len(other)) if t < .99 else -1])
        q = np.array(min(other, key=lambda o: math.dist(o, p)))
        mid, way = (p + q) / 2, q - p
        way /= np.linalg.norm(way)
        along = np.array([-way[1], way[0]])
        if along[1] < 0:
            along = -along
        for dx in (0,):
            tip = mid + along * 4
            shape = [tip, mid - along * 2.4 + way * 3.6, mid - along * .4, mid - along * 2.4 - way * 3.6]
            b.face([b.vert(*v, h - .2) for v in shape], CREAM)
    return b.finish('moving', model)


GATE_TOP = (255, 150, 130)


def lane_gate():
    """What shuts the launch lane once the ball is in play: a low red wall
    along its end."""
    b = bm.Builder('LaneGate')
    line, side = back_line(shapes.LANE_GATE, 1.5, 1)  # towards the arch
    loop = [tuple(p) for p in line] + [tuple(p) for p in (line + side * 4.4)[::-1]]
    loop = loop if bm.area(loop) > 0 else loop[::-1]
    h = 9.0
    ring = rings(b, loop, [(0, -.5, WINE_DEEP), (0, 3.4, WINE_DEEP), (0, h - 1.2, RED), (.5, h - .3, RED_LIGHT), (1.2, h, RED_LIGHT)], thickness(loop))
    capped(b, ring, GATE_TOP)
    return b.finish('moving', model)


GOO = [(122, 44, 142), (156, 66, 176), (188, 92, 204), (212, 118, 224), (228, 142, 236)]


def goo():
    """What Ditto spreads over, in its two sizes: a mound that fills the way it
    shuts, up to the ROM's line, and flows over the cabinet's edge behind."""
    out = []
    for name, line, back in (
            ('GooMiddle', shapes.DITTO_MIDDLE,
             [(11, 76), (7.6, 73), (5.6, 64), (4.8, 54), (5.4, 45), (3.4, 36), (3.6, 27), (5.4, 21), (8.4, 20.6), (11.6, 25.4), (14.6, 26.6),
              (17.6, 24.6), (20.4, 27.4), (23.6, 25.8), (26.6, 26)]),
            ('GooLarge', shapes.DITTO_LARGE,
             [(11, 95), (7.4, 92), (5.0, 82), (4.4, 68), (5.4, 54), (3.6, 42), (3.4, 32), (5.6, 27), (8.8, 27.4), (12.4, 31.4), (16, 30.8),
              (19.4, 33.6), (23.4, 32.8), (26.6, 34.6), (31.6, 38.6), (36, 38), (41, 36)])):
        front, _ = back_line(line, 1.2, -1)
        loop = [tuple(p) for p in front] + board(shapes.curve(back, 1.2, False))
        loop = loop if bm.area(loop) > 0 else loop[::-1]
        loop = bm.reduce_closed(bm.smooth_closed(loop, 1.4), .12)
        b = bm.Builder(name)
        ring = rings(b, loop, [(0, -.5, GOO[0]), (0, 3, GOO[0]), (0, 8.5, GOO[1]), (.5, 12.4, GOO[2]), (1.6, 14.6, GOO[3]), (3.2, 16.0, GOO[4]),
                               (5.2, 16.6, GOO[4])], thickness(loop))
        capped(b, ring, GOO[4])
        out.append(b.finish('moving', model, 80))
    return out


# ── The lower half, blocked out ──────────────────────────────────────────

def billboard():
    """The picture's frame, flat on the field. It goes down into it while there
    is no picture."""
    b = bm.Builder('Frame')
    x0, y0, x1, y1 = shapes.SCREEN
    loop = [(x0 - 2.5, y0 - 2.5), (x1 + 2.5, y0 - 2.5), (x1 + 2.5, y1 + 2.5), (x0 - 2.5, y1 + 2.5)]
    ring = rings(b, loop, [(0, 0, NAVY), (0, 1.8, NAVY), (.6, 2.4, STEEL), (2.0, 2.4, CHROME), (2.4, 1.2, NAVY), (2.5, .05, NAVY)])
    return b.finish('other', model)


def along_lane(b, profile, z, n=24, cap=True):
    """A turned piece lying in the launch lane: (radius, how far up the lane,
    colour of the band up to there)."""
    last = None
    for r, up, colour in profile:
        ring = [b.vert(r * math.cos(j * math.tau / n), -up, z + r * math.sin(j * math.tau / n)) for j in range(n)]
        if last:
            b.strip(last, ring, colour, smooth=True)
        last = ring
    if cap:
        b.face(last, profile[-1][2])


PLUNGER_Z, SPRING = 7.4, 34.0


def launcher():
    """The plunger that throws the ball, its spring and the sleeve they go
    into, at the lane's foot. The plunger's face is at y = 0; the spring hangs
    SPRING long from there."""
    head = bm.Builder('Plunger')
    along_lane(head, [(2.2, -SPRING - 5, STEEL), (2.2, -4.6, STEEL), (6.0, -4.6, RED_DARK), (6.9, -3.8, RED), (6.9, -1.4, RED_LIGHT),
                      (6.1, -.5, WHITE), (5.0, -.2, WHITE), (4.4, 0, NAVY)], PLUNGER_Z)
    coil = bm.Builder('Spring')
    count, w = 7, 1.05
    rows, turn = [], 20
    for k in range(count * turn + 1):
        a, y = k * math.tau / turn, -6.0 - k * (SPRING - 7) / (count * turn)
        rows.append([coil.vert((5.0 + w * math.cos(t * math.tau / 8)) * math.cos(a), -(y - w * math.sin(t * math.tau / 8)),
                               PLUNGER_Z + (5.0 + w * math.cos(t * math.tau / 8)) * math.sin(a)) for t in range(8)])
    for p, q in zip(rows, rows[1:]):
        for t in range(8):
            coil.face([p[t], p[(t + 1) % 8], q[(t + 1) % 8], q[t]], CHROME if t in (0, 1, 6, 7) else STEEL, smooth=True)
    return [head.finish('free', model), coil.finish('free', model)]


def sleeve():
    b = bm.Builder('sleeve')
    x, _ = shapes.board(shapes.LANE, 0)
    y0, y1 = shapes.board(0, 270.5)[1], shapes.board(0, 281.6)[1]
    loop = [(x - 10, y0), (x + 10, y0), (x + 10, y1), (x - 10, y1)]
    ring = rings(b, loop, [(0, 0, NAVY), (0, 10.6, NAVY), (.7, 12.4, STEEL), (2.2, 12.9, CHROME), (3.2, 12.4, STEEL)])
    capped(b, ring, (64, 74, 124))
    return b.finish('guides', model)


EARTH, EARTH_LIGHT, EARTH_DARK = (150, 92, 58), (196, 134, 88), (92, 50, 42)


def burrows():
    """A low ring of broken earth where each small Diglett comes out."""
    b = bm.Builder('burrows')
    n = 22
    for i, (gx, gy) in enumerate(shapes.TRIO + [(160 - x, y) for x, y in shapes.TRIO]):
        noise = random.Random(5 + i)
        x, y = shapes.board(gx, gy)
        lumps = [noise.uniform(.8, 1.15) if j % 2 else noise.uniform(.45, .8) for j in range(n)]
        rows = []
        for j in range(n):
            c, d, k = math.cos(j * math.tau / n), math.sin(j * math.tau / n), lumps[j]
            rows.append([b.vert(x + u * c, y + u * d, DECK + v) for u, v in ((5.3, -.5), (5.7, .7 * k), (6.1, 1.1 * k), (6.6, .7 * k), (6.5 + .5 * k, -.3))])
        for j in range(n):
            p, q = rows[j], rows[(j + 1) % n]
            for k, colour in enumerate((EARTH_DARK, EARTH_LIGHT, EARTH, EARTH_DARK)):
                b.face([p[k], q[k], q[k + 1], p[k + 1]], tuple(min(255, round(v * (.86 + .2 * lumps[j]))) for v in colour))
    return b.finish('other', model)


NICHE_TOP, NICHE_PAD = (120, 20, 58), (70, 14, 50)


def niches():
    """The step at the foot of each outlane where Pikachu stands."""
    out = []
    for name, nodes in (('left', shapes.NICHE_STEP), ('right', shapes.mirror(shapes.NICHE_STEP))):
        b = bm.Builder('guide.niche_' + name)
        loop = set_back(loop_of(nodes))
        solid = thickness(loop)
        ring = rings(b, loop, [(0, 0, NAVY), (0, STEP - 2.4, BLUE_DEEP), (0, STEP - .8, STEEL), (.5, STEP, CHROME), (1.5, STEP, CHROME), (1.9, STEP - .5, NAVY)], solid)
        capped(b, ring, NICHE_TOP)
        # A pad under its feet, with the bolt it throws.
        x, y = shapes.board(shapes.NICHE[0] if name == 'left' else 160 - shapes.NICHE[0], shapes.NICHE[1] - .8)
        disc(b, x, y, [(7.6, STEP - .6, NAVY), (7.4, STEP + .3, GOLD), (6.4, STEP + .5, GOLD), (6.0, STEP + .2, NICHE_PAD)], 28)
        out.append(b.finish('guides', model))
    return out


STEP = 6.0


def letters(b, text, w, h, gap, z, high, colour, side):
    """Raised letters of our own (shapes.LETTERS), about the origin."""
    x = -(len(text) * w * (1 + gap) - w * gap) / 2
    for i, c in enumerate(text):
        x0 = x + i * w * (1 + gap)
        outer = []
        for j, part in enumerate(shapes.LETTERS[c]):
            loop = [(x0 + u * w, (v - .5) * h) for u, v in part]
            if (bm.area(loop) > 0) == bool(j):
                loop = loop[::-1]
            low, top = [b.vert(u, v, z) for u, v in loop], [b.vert(u, v, z + high) for u, v in loop]
            b.strip(low, top, side)
            outer.append([(u, v, t) for (u, v), t in zip(loop, top)])
        b.cap(outer, z + high, colour)


def facing(b, verts, inside, colour, **kw):
    """A face turned away from what is inside (Blender's space)."""
    points = [v.co for v in verts]
    middle = sum(points, Vector()) / len(points)
    normal = (points[1] - points[0]).cross(points[-1] - points[0])
    verts = list(verts)
    if normal.dot(middle - inside) < 0:
        verts = verts[::-1]
    return b.face(verts[::-1], colour, **kw)


def slot():
    """Its rim, its four studs and the well under its lids: dark, lit at its foot."""
    b = bm.Builder('slot')
    x, y = shapes.board(*shapes.SLOT)
    r = shapes.SLOT_RADIUS * shapes.SCALE
    disc(b, x, y, [(r + 2, 0, NAVY), (r + 1.8, 1.9, STEEL), (r + .8, 2.5, CHROME), (r - .4, 2.1, NAVY), (r - .8, .5, BLUE_DEEP), (r - 1.4, .4, BLUE), (r - 2.2, .3, BLUE_LIGHT)], 32)
    disc(b, x, y - 1.5, [(r - 1.9, .45, NAVY), (r - 2.7, .5, (6, 8, 22)), (r - 5, .5, (2, 3, 10))], 32)
    for way in (-1, 1):
        for side in (-1, 1):
            disc(b, x + side * (r + .9), y + way * (r + .9), [(1.7, 0, NAVY), (1.6, 1.9, STEEL), (.9, 2.4, BLUE_LIGHT)], 12)
    return b.finish('other', model)


def lids():
    """The slot's two halves, each with its mark: they draw back under the rim."""
    x, y = shapes.board(*shapes.SLOT)
    r = shapes.SLOT_RADIUS * shapes.SCALE - .5
    out = []
    for name, way in (('SlotUp', -1), ('SlotDown', 1)):
        b = bm.Builder(name)
        inside = Vector((x, -(y + way * r / 2), 0))
        half = lambda k, gap: [(x + math.copysign(math.sqrt(k * k - gap * gap), math.cos(a)) if i in (0, 16) else x + k * math.cos(a),  # noqa: E731
                                y + way * max(gap, k * math.sin(a))) for i, a in enumerate(np.linspace(0, math.pi, 17))]
        low, high, top = ([b.vert(u, v, z) for u, v in half(k, gap)] for k, gap, z in ((r, .35, .6), (r, .35, 1.5), (r - .7, .95, 1.9)))
        for under, over, colour in ((low, high, NAVY), (high, top, BLUE_LIGHT)):
            for i in range(17):
                facing(b, [under[i], under[(i + 1) % 17], over[(i + 1) % 17], over[i]], inside, colour)
        facing(b, top, inside, BLUE)
        facing(b, [b.vert(x + p, y + way * q, 1.98) for p, q in ((-2.5, 3.6), (2.5, 3.6), (0, 6.6))], inside, BLUE_DEEP)
        out.append(b.finish('other', model))
    return out


# ── Writing it ───────────────────────────────────────────────────────────

def triangles(obj):
    """Textured by the machine's sheet, plain, and painted by the plan."""
    out = ([], [], [])
    mesh = obj.data
    mesh.calc_loop_triangles()
    uv, col = mesh.uv_layers['UV'].data, mesh.color_attributes['Col'].data
    for tri in mesh.loop_triangles:
        poly = mesh.polygons[tri.polygon_index]
        if poly.normal.z < -.9 and obj['kind'] != 'free':
            continue
        verts = []
        for li in tri.loops:
            corner = mesh.loops[li]
            co = mesh.vertices[corner.vertex_index].co
            n = corner.normal if poly.use_smooth else poly.normal
            verts.append((co.x, -co.y, co.z, uv[li].uv[0], uv[li].uv[1], n.x, -n.y, n.z,
                          *(round(c * 255) for c in col[li].color[:3])))
        out[poly.material_index].append([verts[0], verts[2], verts[1]])
    return out


def write_part(lines, name, tris):
    lines.append(f'#define {PREFIX.upper()}_MODEL_{name.upper()} {len(tris)}')
    lines.append(f'static const float k{PREFIX}Model{name}[{max(1, len(tris))}][3][8] = {{')
    lines += ['    {' + ', '.join('{' + ', '.join('%.5f' % c if i in (3, 4) else '%.2f' % c for i, c in enumerate(v[:8])) + '}'
                                  for v in t) + '},' for t in tris] or ['    {{0}}']
    lines.append('};')
    lines.append(f'static const unsigned char k{PREFIX}Model{name}Colours[{max(1, len(tris))}][3][3] = {{')
    lines += ['    {' + ', '.join('{%d, %d, %d}' % v[8:] for v in t) + '},' for t in tris] or ['    {{0}}']
    lines.append('};')


def write_texture(lines, name, rgb):
    h, w, _ = rgb.shape
    packed = ((rgb[..., 0].astype(np.uint32) >> 3) << 11) | ((rgb[..., 1].astype(np.uint32) >> 2) << 5) | (rgb[..., 2].astype(np.uint32) >> 3)
    lines.append(f'#define {PREFIX.upper()}_MODEL_{name.upper()}_WIDTH {w}')
    lines.append(f'#define {PREFIX.upper()}_MODEL_{name.upper()}_ROWS {h}')
    lines.append(f'static const unsigned short k{PREFIX}Model{name}[{h} * {w}] = {{')
    lines += [','.join(map(str, row)) + ',' for row in packed.tolist()]
    lines.append('};')


def heights(objs, rows=478):
    """The relief's top a board pixel, for what stands on it."""
    from mathutils.bvhtree import BVHTree
    verts, polys = [], []
    for obj in objs:
        if obj['kind'] in ('guides', 'cabinet'):
            base = len(verts)
            verts += [v.co for v in obj.data.vertices]
            polys += [[base + i for i in p.vertices] for p in obj.data.polygons]
    tree = BVHTree.FromPolygons(verts, polys)
    out = np.zeros((rows, 256), np.uint8)
    for y in range(rows):
        for x in range(256):
            hit = tree.ray_cast(Vector((x + .5, -y - .5, 200)), Vector((0, 0, -1)))
            if hit[0] is not None and hit[0].z > .5:
                out[y, x] = min(255, round(hit[0].z))
    return out


def write_rest(lines, fixed, rows=478):
    """The backglass's logo and the relief's heights."""
    logo, alpha = machine.LOGO[0]
    lines.append(f'static const unsigned char k{PREFIX}ModelBackglassLogo[64 * 106 * 4] = {{')
    lines += [','.join(str(int(v)) for v in row.reshape(-1)) + ',' for row in np.concatenate((logo, alpha[..., None]), axis=2)]
    lines.append('};')
    tall = heights(fixed, rows)
    lines.append(f'#define {PREFIX.upper()}_MODEL_HEIGHT_ROWS {len(tall)}')
    lines.append(f'static const unsigned char k{PREFIX}ModelHeights[{len(tall)} * 256] = {{')
    lines += [','.join(map(str, row)) + ',' for row in tall.tolist()]
    lines.append('};')


def cut(objs):
    """The upright walls just above the floor (the bumpers at their collar):
    a segment of each triangle the plane crosses."""
    parts = {}
    for obj in objs:
        if obj['kind'] not in ('guides', 'moving') and obj.name not in ('cabinet', 'bumpers'):
            continue
        z = 3.8 if obj.name == 'bumpers' else 1.013
        mesh = obj.data
        mesh.calc_loop_triangles()
        out = parts.setdefault(obj.name, [])
        for tri in mesh.loop_triangles:
            i, j, k = tri.vertices
            hits = []
            # An edge from the same end in both its triangles: the same point.
            for m, n in (sorted(e) for e in ((i, j), (j, k), (k, i))):
                a, c = mesh.vertices[m].co, mesh.vertices[n].co
                if (a.z > z) != (c.z > z):
                    t = (z - a.z) / (c.z - a.z)
                    hits.append((round(a.x + t * (c.x - a.x), 3), round(-(a.y + t * (c.y - a.y)), 3)))
            if len(hits) == 2 and hits[0] != hits[1]:
                out.append(hits)
    # (The two Diglett are models of their own; what Blue has there, gb_blue.py.)
    if PREFIX != 'GbRed':
        return parts
    for side, gx in (('left', shapes.DIGLETT[0]), ('right', 160 - shapes.DIGLETT[0])):
        x, y = shapes.board(gx, shapes.DIGLETT[1])
        r = shapes.DIGLETT_RADIUS * shapes.SCALE
        ring = [(round(x + r * math.cos(j * math.tau / 40), 3), round(y + r * math.sin(j * math.tau / 40), 3)) for j in range(40)]
        parts['diglett.' + side] = [(ring[j], ring[(j + 1) % 40]) for j in range(40)]
    return parts


def start(plan_path, palette):
    """An empty scene, the plan's pixels and the machine's sheet."""
    global model
    bpy.ops.wm.read_factory_settings(use_empty=True)
    model = bpy.context.collection
    bm.MATERIALS[:] = [bpy.data.materials.new(n) for n in ('machine', 'plain', 'plan')]
    image = bpy.data.images.load(os.path.abspath(plan_path))
    w, h = image.size
    pixels = np.empty(w * h * 4, np.float32)
    image.pixels.foreach_get(pixels)
    plan = np.round(pixels.reshape(h, w, 4)[::-1, :, :3] * 255).astype(np.uint8)
    sheet = np.zeros((1024, 512, 3), np.uint8)
    machine.print_art(sheet, palette=palette)
    return plan, sheet


def write_places(lines, places):
    """What the renderer needs to know of where things are."""
    upper = PREFIX.upper()
    lines += [f'#define {upper}_{k} {v:.3f}f' for k, v in places.items()]
    lines.append(f'#define {upper}_PLAN_ROWS {PLAN_ROWS:.0f}')
    lines.append(f'#define {upper}_LAMPS {len(shapes.LAMPS)}')
    lines.append('/* the multiplier\'s digits: x, y, turn */')
    lines.append(f'static const float k{PREFIX}Digits[2][3] = {{%s}};' % ', '.join(
        '{%.2ff, %.2ff, %.4ff}' % (*shapes.board(x, y), math.radians(d)) for x, y, d in shapes.DIGITS))
    lines.append(f'#define {upper}_NICHE {{%.2ff, %.2ff}}' % shapes.board(*shapes.NICHE))
    groups = [lamp[0] for lamp in shapes.LAMPS]
    lines += [f'#define {upper}_LAMP_{g.upper()} {groups.index(g)}' for g in dict.fromkeys(groups)]
    lines.append('/* kind (0 dot, 1 bar, 2 arrow, 3 ball, 4 saver, 5 again), x, y, turn */' if not SHAPED else
                 '/* kind (%s), x, y, turn */' % ', '.join('%d %s' % (i, k) for i, k in enumerate(LENS)))
    lines.append(f'static const float k{PREFIX}Lamps[{len(shapes.LAMPS)}][4] = {{')
    for _, kind, x, y, degrees in shapes.LAMPS:
        x, y = shapes.board(x, y)
        lines.append('    {%d, %.2ff, %.2ff, %.4ff},' % (list(LENS).index(kind), x, y, math.radians(degrees)))
    lines.append('};')


def places_of():
    return {'LANE_X': shapes.board(shapes.LANE, 0)[0], 'LANE_Y': shapes.board(0, shapes.LANE_FOOT)[1], 'SPRING': SPRING, 'DECK': DECK,
            'STEP': STEP + .5, 'AXIS': shapes.board(80, 0)[0], 'DIAL_X': shapes.board(*shapes.DIAL)[0], 'DIAL_Y': shapes.board(*shapes.DIAL)[1],
            'DIAL_R': shapes.DIAL_RADIUS * shapes.SCALE, 'DIAL_Z': GUIDE + 1.7, 'GUIDE_Z': GUIDE,
            'SLOT_Y': shapes.board(*shapes.SLOT)[1], 'SLOT_R': shapes.SLOT_RADIUS * shapes.SCALE - .5}


def write_model(lines, out, cut_path, fixed, moving, plan, sheet):
    """The rest of the header, and the walls' cut (cut_path, or None)."""
    tops, sides, painted, ground = [], [], [], []
    for obj in fixed:
        a, c, d = triangles(obj)
        tops += a
        sides += c
        if obj.name == 'floor':
            ground += d
        else:
            painted += d
    for part in (tops, sides, painted, ground):
        part.sort(key=lambda t: min(v[1] for v in t))
    for name, part in (('Tops', tops), ('Sides', sides), ('RampTops', painted), ('LiveTops', []), ('Floor', ground)):
        write_part(lines, name, part)
    for obj in moving:
        write_part(lines, obj.name, triangles(obj)[1])
    write_texture(lines, 'TopTexture', sheet)
    write_texture(lines, 'RampTopTexture', plan)
    write_rest(lines, fixed)
    with open(out, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    parts = cut(fixed + moving)
    print(f'{PREFIX}: {len(tops)} of the machine, {len(sides)} plain, {len(painted)} painted triangles; '
          + ', '.join(f'{o.name} {len(o.data.polygons)}' for o in moving))
    if cut_path:
        with open(cut_path, 'w') as f:
            json.dump(parts, f)


def main():
    args = sys.argv[sys.argv.index('--') + 1:]
    palette = ((110, 6, 32), (222, 22, 42), (255, 92, 78))
    plan, sheet = start(args[0], palette)
    fixed = [cabinet()] + floor() + [crescent(), post('post_left', shapes.POST_LEFT), post('post_right', shapes.POST_RIGHT), bumper_beds(),
             slot(), sleeve(), burrows(), bezels()] + islands() + niches()
    fixed += machine.build(model, bm.Builder, palette=palette)
    moving = shutters() + [flap(), lane_gate()] + goo()
    moving += launcher() + lids() + [billboard()] + lenses()
    lines = ["/* Generated by 3ds_port/tools/board/blender/gb_red.py: the Game Boy's Red table. */", '#define GBRED_MODEL_MACHINE 1']
    write_places(lines, places_of())
    write_model(lines, args[1], args[2] if len(args) > 2 else None, fixed, moving, plan, sheet)


if __name__ == '__main__':
    main()
