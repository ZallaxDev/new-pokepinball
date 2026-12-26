"""The Game Boy tables' bonus boards, modelled in Blender from their hand-drawn
outlines (../gb_bonus_shapes.py). The machine's body is the other bonus boards'
(machine.py) and the tools are the Red table's (gb_red.py); each board's walls
and scenery are its own, after the old game's.

blender -b --python gb_bonus.py -- NAME PLAN.png OUT.h CUT.json

NAME: diglett, gengar, mewtwo, meowth or seel. PLAN.png is that board painted from above, and
under it the strips its walls take their texture from
(switch_port/scripts/gb_bonus_art.py). OUT.h: as gb_red.py's, with the parts
that come and go or are drawn several times apart.
"""
import json
import math
import os
import random
import sys

import bpy
import numpy as np
from mathutils import Matrix, Vector

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import build_model as bm  # noqa: E402
import gb_bonus_shapes as shapes  # noqa: E402
import gb_red as gb  # noqa: E402
import machine  # noqa: E402
from gb_red import capped, disc, loop_of, parallel, plan_uv, rings, set_back, thickness  # noqa: E402

LENGTH = 304            # the cabinet's: the flippers as far from the front as the main table's
ROWS = 384              # the plan's sheet: the board, and from STRIP on the walls' strips
STRIP, STRIP_ROWS = 316, 32
SLAB = (-4.6, -20.0, 271.0, 290.0)   # (its right end is under the rail)
NAVY, STEEL, CHROME, WHITE = gb.NAVY, gb.STEEL, gb.CHROME, gb.WHITE
INK = (22, 22, 44)

board = shapes.board
model = None


def drawn(name, closed=False):
    """A board's inside as it is drawn, back from the ball."""
    return set_back(loop_of(shapes.field(name, closed)), True)


def walk(line, step, closed=False):
    """Places along a line `step` apart, evenly: (x, y, the way's x, y)."""
    line = [np.array(p[:2], float) for p in line] + ([np.array(line[0][:2], float)] if closed else [])
    total = sum(np.linalg.norm(b - a) for a, b in zip(line, line[1:]))
    count = max(1, round(total / step))
    out, gone, k = [], 0.0, 0
    for i in range(count + (0 if closed else 1)):
        want = total * i / count
        while k < len(line) - 2 and gone + np.linalg.norm(line[k + 1] - line[k]) < want - 1e-9:
            gone += np.linalg.norm(line[k + 1] - line[k])
            k += 1
        way = (line[k + 1] - line[k]) / max(1e-9, np.linalg.norm(line[k + 1] - line[k]))
        out.append((*(line[k] + way * (want - gone)), *way))
    return out


def dense(loop, step=3.0):
    """A closed outline with points no more than `step` apart, its corners kept."""
    out = []
    for a, b in zip(loop, loop[1:] + loop[:1]):
        n = max(1, math.ceil(math.dist(a, b) / step))
        out += [(a[0] + (b[0] - a[0]) * i / n, a[1] + (b[1] - a[1]) * i / n) for i in range(n)]
    return out


def outward(loop):
    """Of the hole's outline, the side where the cabinet is, at each point."""
    p = np.array(loop)
    way = np.roll(p, -1, 0) - np.roll(p, 1, 0)
    way /= np.maximum(np.linalg.norm(way, axis=1), 1e-9)[:, None]
    side = np.stack([way[:, 1], -way[:, 0]], 1)
    return side if bm.area(loop) > 0 else -side


def tone(colour, by):
    return tuple(max(0, min(255, round(v * by))) for v in colour)


def block(b, x, y, w, d, z0, z1, side, top=None, turn=0.0, bevel=.5, light=None):
    """An upright box about x, y, turned (radians), its top edge bevelled."""
    c, s = math.cos(turn), math.sin(turn)
    loop = [(x + u * w / 2 * c - v * d / 2 * s, y + u * w / 2 * s + v * d / 2 * c) for u, v in ((-1, -1), (1, -1), (1, 1), (-1, 1))]
    return prism(b, loop, z0, z1, side, top, bevel, light)


def prism(b, loop, z0, z1, side, top=None, bevel=.5, light=None):
    steps = [(0, z0, side), (0, z1 - bevel, side)]
    if bevel:
        steps.append((bevel, z1, light or top or side))
    ring = rings(b, loop, steps)
    capped(b, ring, top or side)


def turned(b, before, matrix, x, y, z):
    """What was made since `before`, turned about a place of the board."""
    pivot = Matrix.Translation((x, -y, z))
    full = pivot @ matrix @ pivot.inverted()
    for v in set(b.bm.verts) - before:
        v.co = full @ v.co


def beam(b, p, q, r, colour, n=6):
    """A bar between two places (x, y, z)."""
    p, q = Vector((p[0], -p[1], p[2])), Vector((q[0], -q[1], q[2]))
    axis = (q - p).normalized()
    side = axis.cross(Vector((0, 0, 1)) if abs(axis.z) < .9 else Vector((1, 0, 0))).normalized()
    up = side.cross(axis)
    ends = [[b.bm.verts.new(e + (side * math.cos(k * math.tau / n + .5) + up * math.sin(k * math.tau / n + .5)) * r) for k in range(n)]
            for e in (p, q)]
    middle = (p + q) / 2
    faces = [(ends[0][k], ends[0][(k + 1) % n], ends[1][(k + 1) % n], ends[1][k]) for k in range(n)] + [tuple(ends[0]), tuple(ends[1])]
    for f in faces:
        gb.facing(b, f, middle, colour, smooth=len(f) == 4 and n > 4)


def ball(b, x, y, z, r, colours, n=18, rows=8, squash=1.0):
    """A sphere (or its upper part): colours from its foot to its top."""
    last = None
    for i in range(rows + 1):
        a = -math.pi / 2 + math.pi * i / rows
        c = colours[min(len(colours) - 1, int(i / (rows + 1) * len(colours)))]
        rr = max(.02 * r, r * math.cos(a))
        ring = [b.vert(x + rr * math.cos(j * math.tau / n), y + rr * math.sin(j * math.tau / n), z + r * squash * math.sin(a)) for j in range(n)]
        if last:
            b.strip(last, ring, c, smooth=True)
        last = ring
    b.face(last, colours[-1])


# ── The board ────────────────────────────────────────────────────────────

def back_rise(y):
    """How far the ground behind has climbed, under the raised header."""
    return np.interp(y, [-20, -8, 4, 14, 22, 29, 35], [44, 31, 19.5, 11, 5.4, 1.6, 0])


def cabinet(loop, steps, deck, foot=None):
    """The walls round the hole (steps: how far out, height, colour) and the
    ground outside. foot: (height, strip's first row, its board units along
    the whole strip): the wall's face up to there has the plan's strip."""
    b = bm.Builder('cabinet')
    loop = dense(loop, 9.0)  # (a rim joins each point to the nearest: none may be far)
    solid = thickness(loop)
    outside = lambda x, y: -solid(x, y)  # noqa: E731
    inner = rings(b, loop, steps, outside, hole=True)
    x0, y0, x1, y1 = SLAB
    outer = [(x, y, b.vert(x, y, deck)) for x, y in ((x0, y0), (x1, y0), (x1, y1), (x0, y1))]
    before = set(b.bm.faces)
    b.cap([outer, inner], deck, WHITE, constraints=[((-60, y), (320, y)) for y in (-8, 4, 14, 22, 29, 35)])
    for f in set(b.bm.faces) - before:
        c = f.calc_center_median()
        if c.x < 270:
            plan_uv(b, f)
    for v in b.bm.verts:
        y = -v.co.y
        if v.co.z > deck - .2 and y < 35:
            v.co.z += back_rise(y)
    out = [b.finish('cabinet', model)]
    if foot:
        b = bm.Builder('facing')
        paint_foot(b, loop, *foot)
        out.append(b.finish('guides', model))
    return out


def paint_foot(b, loop, height, row, unit):
    """The wall's face under where its own begins, with the strip along it."""
    line = dense(loop, 4.0)
    way = 1 if bm.area(loop) > 0 else -1
    line = line[::way]          # the inside on the left, as strips want it
    side = outward(line) * 0
    along = 0.0
    n = len(line)
    verts = [[b.vert(x + u, y + v, z) for (x, y), (u, v) in zip(line, side)] for z in (0, height)]
    for i in range(n):
        j = (i + 1) % n
        step = math.dist(line[i], line[j])
        f = b.face([verts[0][j], verts[0][i], verts[1][i], verts[1][j]], WHITE, smooth=True)
        if f is None:
            continue
        strip_uv(b, f, {verts[0][i]: (along, 1), verts[1][i]: (along, 0), verts[0][j]: (along + step, 1), verts[1][j]: (along + step, 0)}, row, unit)
        along = (along + step) % unit


def strip_uv(b, f, places, row, unit):
    """places: each corner's (board units along, 0 the strip's top .. 1 its foot).
    The strip repeats every `unit` along, and has room for one face more."""
    f.material_index = 2
    for corner in f.loops:
        along, down = places[corner.vert]
        corner[b.uv].uv = (along / 256, 1 - (row + .4 + down * (STRIP_ROWS - .8)) / ROWS)
        corner[b.col] = (1, 1, 1, 1)


def floor(holes=()):
    """The playfield, and the holes let into it: (x, y, rx, ry)."""
    b = bm.Builder('floor')
    edge = [(0, 40), (269, 40), (269, 310), (0, 310)]
    cuts = []
    for x, y, rx, ry in holes:
        cuts.append([(x + rx * math.cos(j * math.tau / 24), y + ry * math.sin(j * math.tau / 24)) for j in range(24)])
    before = set(b.bm.faces)
    b.cap([[(u, v, b.vert(u, v, 0)) for u, v in ring] for ring in [edge] + cuts], 0, WHITE)
    for f in set(b.bm.faces) - before:
        plan_uv(b, f)
    for (x, y, _, _), ring in zip(holes, cuts):
        ring = ring[::-1] if bm.area(ring) > 0 else ring
        last = None
        for k, z, colour in ((1, 0, INK), (1, -2.4, (104, 62, 48)), (.97, -7, (66, 36, 38)), (.9, -14, (30, 18, 28))):
            now = [b.vert(x + (u - x) * k, y + (v - y) * k, z) for u, v in ring]
            if last:
                b.strip(last, now, colour)
            last = now
        b.face(last, (14, 9, 18))
    return b.finish('cabinet', model)


def hood(b, colours, angular, deck, height=17.0):
    """What the ball comes out from under: a low arch over the lane's end that
    dies away into the ground behind it. colours: rim, light, body, inside."""
    rim, light, body, inside = colours
    n = 16
    ax, ay = board(shapes.MOUTH, 0)
    way = np.array([1.0, -1 / 1.5]) / math.hypot(1, 1 / 1.5)
    side = np.array([-way[1], way[0]])
    middle = np.array(board(shapes.MOUTH, 92.5 - (shapes.MOUTH - 152) / 1.5))
    half = 13.4

    def arch(back, r, tall, low=-.3):
        out = []
        for k in range(n + 1):
            a = math.pi * k / n
            u, v = -math.cos(a), math.sin(a)
            if angular:     # a square hatch with its corners cut
                k0 = max(abs(u), v) + .32 * min(abs(u), v)
                u, v = u / k0, v / k0
            p = middle + way * back + side * u * (half + r)
            out.append(b.vert(p[0], p[1], low + v * (tall - low)))
        return out

    rows = [(arch(.8, -.6, height - .6), inside), (arch(0, 0, height), rim), (arch(-.5, 1.0, height + 1.2), light), (arch(.2, 2.2, height + 2.2), light),
            (arch(2.6, 2.4, height + 2.3), rim), (arch(2.9, 1.2, height + 1.2), rim), (arch(9, .8, height), body), (arch(15, -1.5, height - 1.6, deck - 4), body),
            (arch(21, -5, deck + 2.6, deck - 4), body), (arch(26, -9, deck - .4, deck - 4), body)]
    for (p, _), (q, colour) in zip(rows, rows[1:]):
        for k in range(n):
            b.face([p[k], p[k + 1], q[k + 1], q[k]], colour, smooth=not angular)
    first, last = rows[0][0], arch(11, -2.6, height - 2.4)
    for k in range(n):
        b.face([first[k + 1], first[k], last[k], last[k + 1]], tone(inside, .5 + .4 * math.sin(math.pi * k / n)))
    b.face(last[::-1], tone(inside, .4))


def gate_loop(thick=3.0):
    """The piece that shuts the way in: from the lane's upper corner to the slope."""
    x = 152 + shapes.SET_BACK
    far = x + thick / shapes.SCALE
    up, down = lambda v: 85.2 - (v - 152) / 1.5 - 1.9, lambda v: 105 - (v - 144) / 1.5 + 1.7  # noqa: E731
    # (The old wall is round where it meets the slope.)
    bend = shapes.curve([(147.2, down(147.2), 0), (149.4, 102.4), (151.4, 98.6), (152.9, 94.4), (x, 90.6, 0)], .8, False)
    return [board(x, up(x)), board(far, up(far)), board(far, down(far))] + [board(*p) for p in bend]


def bush(b, x, y, z, r, colours, seed):
    noise = random.Random(seed)
    for k in range(5):
        a, d = k * math.tau / 5 + noise.uniform(-.3, .3), r * (.55 if k else 0)
        ball(b, x + d * math.cos(a), y + d * math.sin(a), z + r * .35, r * noise.uniform(.55, .75), colours, 12, 6, .85)


def tuft(b, x, y, z, high, colour, seed, blades=5):
    """Blades of grass that lean out of one place."""
    noise = random.Random(seed)
    for k in range(blades):
        a = k * math.tau / blades + noise.uniform(-.4, .4)
        lean, tall, w = noise.uniform(.35, .75) * high, high * noise.uniform(.7, 1), high * .13
        c, s = math.cos(a), math.sin(a)
        foot = [b.vert(x + .5 * c - w * s, y + .5 * s + w * c, z), b.vert(x + .5 * c + w * s, y + .5 * s - w * c, z)]
        tip = b.vert(x + lean * c, y + lean * s, z + tall)
        for face in ([*foot, tip], [foot[1], foot[0], tip]):
            b.face(face, tone(colour, noise.uniform(.85, 1.15)))


def rock(b, x, y, z, r, colour, seed, squash=.75):
    noise = random.Random(seed)
    n = 9
    kick = [noise.uniform(.8, 1.15) for _ in range(n)]
    last = None
    for k, h, shade in ((1, 0, .6), (1.04, .35, .75), (.8, .8, 1), (.42, 1.02, 1.2)):
        ring = [b.vert(x + r * k * kick[j] * math.cos(j * math.tau / n), y + r * k * kick[j] * math.sin(j * math.tau / n),
                       z + r * squash * h * (.9 + .1 * kick[(j * 3) % n])) for j in range(n)]
        if last:
            b.strip(last, ring, tone(colour, shade))
        last = ring
    b.face(last, tone(colour, 1.25))


# ── Diglett ──────────────────────────────────────────────────────────────

GREEN, GREEN_DEEP, MINT, MINT_LIGHT = (44, 118, 88), (22, 66, 56), (86, 206, 160), (186, 248, 214)
CLAY, CLAY_LIGHT, CLAY_DARK = (186, 122, 76), (226, 168, 112), (120, 70, 50)


def mound(b, x, y, rx, ry, wide, high, seed, n=22):
    """A low ring of broken earth round a hole: the ball goes over it."""
    noise = random.Random(seed)
    lumps = [noise.uniform(.85, 1.15) if j % 2 else noise.uniform(.5, .85) for j in range(n)]
    rows = []
    for j in range(n):
        c, s, k = math.cos(j * math.tau / n), math.sin(j * math.tau / n), lumps[j]
        rows.append([b.vert(x + (rx + u) * c, y + (ry + u) * s, v) for u, v in
                     ((-.15, -.6), (.1, .75 * high * k), (.35 * wide, high * k), (.75 * wide, .6 * high * k), (wide * (.9 + .25 * k), -.15))])
    for j in range(n):
        p, q = rows[j], rows[(j + 1) % n]
        for k, colour in enumerate((CLAY_DARK, CLAY_LIGHT, CLAY, CLAY_DARK)):
            b.face([p[k], q[k], q[k + 1], p[k + 1]], tone(colour, .86 + .2 * lumps[j]))


def earth_heap(b, x, y, z, r, seed):
    noise = random.Random(seed)
    n = 14
    last = None
    for k, h, colour in ((1.12, -.3, CLAY_DARK), (.92, .22, CLAY), (.62, .52, CLAY), (.3, .68, CLAY_LIGHT)):
        ring = []
        for j in range(n):
            q = k * noise.uniform(.9, 1.1)
            ring.append(b.vert(x + r * q * math.cos(j * math.tau / n), y + r * .72 * q * math.sin(j * math.tau / n), z + r * h * noise.uniform(.92, 1.08)))
        if last:
            b.strip(last, ring, tone(colour, noise.uniform(.95, 1.05)))
        last = ring
    b.face(last, CLAY_LIGHT)
    for k, (u, v, size) in enumerate(((1.5, .35, .15), (1.32, .75, .1), (-1.45, .5, .12))):
        rock(b, x + r * u, y + r * v, z - .2, r * size, CLAY, seed * 31 + k)


def diglett():
    loop = drawn('diglett')
    deck = 12.0
    steps = [(0, 11.6, GREEN), (.35, 12.8, MINT), (1.3, 13.4, MINT_LIGHT), (3.2, 13.4, MINT), (4.0, 12.7, MINT), (4.2, deck + .1, GREEN_DEEP)]
    fixed = cabinet(loop, steps, deck, (11.6, STRIP, 240))
    holes = [(*board(x, y), shapes.HOLE_RADIUS * 1.4, shapes.HOLE_RADIUS * 1.4 * .86) for x, y in shapes.HOLES]
    dx, dy = board(*shapes.DUGTRIO)
    fixed.append(floor(holes))
    b = bm.Builder('mounds')
    for i, (x, y, rx, ry) in enumerate(holes):
        mound(b, x, y, rx, ry, 2.7, 1.15, 11 + i)
    fixed.append(b.finish('other', model))
    b = bm.Builder('scenery')
    hood(b, (MINT, MINT_LIGHT, GREEN, (16, 44, 40)), False, deck)
    for x, y, r, s in ((34, 36, 15, 1), (206, 36, 17, 3)):
        earth_heap(b, x, y, deck + back_rise(y), r, s)
    # Pick and shovel, left in the heaps.
    for x, y, lean, tool in ((30, 38, .28, 'shovel'), (206, 40, -.3, 'pick')):
        z = deck + back_rise(y) + 6
        top = (x + 22 * math.sin(lean), y - 3, z + 20)
        beam(b, (x, y, z), top, .95, (206, 150, 84), 8)
        if tool == 'shovel':
            beam(b, (top[0] - 3.4, top[1], top[2]), (top[0] + 3.4, top[1], top[2]), 1.1, (224, 60, 56), 8)
        else:
            for way in (-1, 1):
                beam(b, top, (top[0] + way * 8, top[1], top[2] - 3.2), 1.25, CHROME if way > 0 else STEEL, 6)
    for i, (x, y, r) in enumerate(((64, 38, 7), (176, 36, 6))):
        bush(b, x, y, deck + back_rise(y), r, [GREEN_DEEP, (36, 128, 78), (70, 178, 98), (136, 222, 124)], 40 + i)
    fixed.append(b.finish('other', model))
    b = bm.Builder('Gate')
    loop = gate_loop()
    ring = rings(b, loop, [(0, 0, GREEN_DEEP), (0, 10.8, GREEN), (.4, 12.2, MINT), (.9, 12.8, MINT_LIGHT)])
    capped(b, ring, MINT)
    # Dugtrio's hole, there from when it comes up: about its own middle.
    burrow = bm.Builder('Burrow')
    rx, ry = shapes.DUGTRIO_HOLE[0] * 1.4, shapes.DUGTRIO_HOLE[1] * 1.4
    mound(burrow, 0, 0, rx, ry, 3.6, 1.6, 7, 34)
    ring = [burrow.vert(rx * math.cos(a), ry * math.sin(a), .25) for a in np.linspace(0, math.tau, 35)[:-1]]
    gb.facing(burrow, ring, Vector((0, 0, -5)), (22, 12, 20))
    return fixed, [b.finish('moving', model), burrow.finish('free', model)]


# ── Gengar ───────────────────────────────────────────────────────────────

NIGHT, NIGHT_DEEP, NIGHT_LIGHT = (40, 58, 156), (18, 24, 78), (112, 146, 236)
IRON, IRON_LIGHT = (16, 18, 40), (66, 76, 136)
STONE, STONE_LIGHT, STONE_DARK = (92, 122, 224), (182, 204, 255), (40, 54, 138)


def fence(b, line, z, tall, step=6.6):
    """Iron railings along a line: bars with spear heads, and two rails."""
    places = walk(line, step)
    for i, (x, y, u, v) in enumerate(places):
        noise = random.Random(i * 7 + round(x))
        h = tall * noise.uniform(.97, 1.03)
        post = i % 6 == 0 or i == len(places) - 1
        r = 1.6 if post else 1.05
        disc(b, x, y, [(r, z - .5, IRON), (r, z + h - 3, IRON), (r * .8, z + h - 2.6, IRON_LIGHT)], 6)
        if post:
            ball(b, x, y, z + h - .6, 2.1, [IRON, IRON, IRON_LIGHT], 8, 5)
        else:
            disc(b, x, y, [(.5, z + h - 2.8, IRON), (1.9, z + h - .7, IRON), (.12, z + h + 3.8, IRON_LIGHT)], 4)
    for h in (.26, .8):
        for p, q in zip(places, places[1:]):
            beam(b, (p[0], p[1], z + tall * h), (q[0], q[1], z + tall * h), .8, IRON, 4)


def brick_wall(b, a, c, n, thick, high, row):
    """A low wall whose face runs from a to c, `thick` towards n, with the
    bricks' strip on it and stones along its top."""
    a, c = np.array(a, float), np.array(c, float)
    size = np.linalg.norm(c - a)
    u = (c - a) / size
    middle = (a + c) / 2 + n * thick / 2
    middle = Vector((middle[0], -middle[1], high / 2))
    face = lambda s, d: a + u * s + n * d  # noqa: E731
    for p, q in ((face(0, 0), face(size, 0)), (face(size, thick), face(0, thick)), (face(size, 0), face(size, thick)), (face(0, thick), face(0, 0))):
        count = max(1, math.ceil(math.dist(p, q) / 12))
        for i in range(count):
            s, t = p + (q - p) * i / count, p + (q - p) * (i + 1) / count
            quad = [b.vert(*s, 0), b.vert(*t, 0), b.vert(*t, high), b.vert(*s, high)]
            f = gb.facing(b, quad, middle, WHITE)
            x0, x1 = 12 * i % 120, 12 * i % 120 + math.dist(s, t)
            strip_uv(b, f, dict(zip(quad, ((x0, 1), (x1, 1), (x1, 0), (x0, 0)))), row, 120)
    # The stones that cover it, a little wider, each its own.
    count = round(size / 13)
    for i in range(count):
        noise = random.Random(i * 13 + row)
        s0, s1 = size * i / count + .25 - (1 if i == 0 else 0), size * (i + 1) / count - .25 + (1 if i == count - 1 else 0)
        quad = [tuple(face(s, d)) for s, d in ((s0, -.5), (s1, -.5), (s1, thick + .5), (s0, thick + .5))]
        shade = noise.uniform(.86, 1.1)
        prism(b, quad, high - .1, high + 1.9 + noise.uniform(-.2, .3), tone(NIGHT_DEEP, shade), tone((48, 62, 158), shade), .6, tone((92, 122, 224), shade))


def headstone(b, w, d, tall, seed=0):
    """A grave about the origin: two steps and a round-topped slab."""
    block(b, 0, 0, w, d, -.5, 3.6, STONE_DARK, STONE, bevel=.8, light=STONE_LIGHT)
    block(b, 0, -.6, w * .84, d * .72, 3.4, 7.0, STONE_DARK, STONE, bevel=.8, light=STONE_LIGHT)
    # The slab stands up: its outline is in x and z.
    half, y0, y1, z0 = w * .33, 1.7, -4.3, 6.8
    line = [(-half, z0), (half, z0), (half, z0 + tall * .62)]
    line += [(half * math.cos(a), z0 + tall * .62 + tall * .38 * math.sin(a)) for a in np.linspace(0, math.pi, 13)[1:-1]] + [(-half, z0 + tall * .62)]
    centre = Vector((0, -(y0 + y1) / 2, z0 + tall / 2))
    mid = z0 + tall / 2
    shrink = lambda p, k: (p[0] * k, mid + (p[1] - mid) * (1 - (1 - k) * half * 2 / tall))  # noqa: E731
    loops = [(line, y1, STONE_DARK), (line, y0 - .7, STONE), ([shrink(p, .93) for p in line], y0, STONE_LIGHT), ([shrink(p, .8) for p in line], y0, STONE_LIGHT),
             ([shrink(p, .76) for p in line], y0 - .5, STONE_DARK)]
    last = None
    for points, y, colour in loops:
        now = [b.vert(x, y, z) for x, z in points]
        if last:
            for i in range(len(now)):
                j = (i + 1) % len(now)
                gb.facing(b, [last[i], last[j], now[j], now[i]], centre, colour, smooth=False)
        last = now
    gb.facing(b, last, centre, STONE)
    gb.facing(b, [b.vert(x, y1, z) for x, z in line], centre, STONE_DARK)
    # What is cut into it: the old board's four lines of short marks.
    for i in range(4):
        z, marks = z0 + tall * (.77 - i * .145), (4, 5, 5, 4)[i]
        for j in range(marks):
            x, u = (j - (marks - 1) / 2) * half * .27, half * .092
            quad = [b.vert(x + sx * u, y0 - .42, z + v) for sx, v in ((-1, -.62), (1, -.62), (1, .62), (-1, .62))]
            gb.facing(b, quad, centre, STONE_DARK)


def dead_tree(b, x, y, z, tall, seed):
    noise = random.Random(seed)
    bark, light = (52, 40, 92), (98, 80, 156)

    def limb(p, way, length, r, depth):
        steps = 4
        path = [np.array(p, float)]
        for i in range(steps):
            way = way + np.array([noise.uniform(-.28, .28), noise.uniform(-.18, .18), noise.uniform(-.05, .2)])
            way /= np.linalg.norm(way)
            path.append(path[-1] + way * length / steps)
        for i, (s, t) in enumerate(zip(path, path[1:])):
            taper(b, s, t, r * (1 - .16 * i), r * (1 - .16 * (i + 1)), bark if i % 2 or depth else light)
        if depth < 2:
            for k in range(3 if depth == 0 else 2):
                at = path[2 + (k + 1) % 3 if depth == 0 else 2 + k]
                a = k * 2.2 + noise.uniform(-.5, .5) + seed
                limb(at, np.array([math.cos(a), .45 * math.sin(a), noise.uniform(.35, .8)]), length * noise.uniform(.5, .66), r * .55, depth + 1)

    limb((x, y, z - 1), np.array([noise.uniform(-.2, .2), 0, 1.0]), tall, tall * .085, 0)


def taper(b, p, q, r0, r1, colour, n=6):
    p, q = Vector((p[0], -p[1], p[2])), Vector((q[0], -q[1], q[2]))
    axis = (q - p).normalized()
    side = axis.cross(Vector((0, 1, 0)) if abs(axis.y) < .9 else Vector((1, 0, 0))).normalized()
    up = side.cross(axis)
    ends = [[b.bm.verts.new(e + (side * math.cos(k * math.tau / n) + up * math.sin(k * math.tau / n)) * r) for k in range(n)] for e, r in ((p, r0), (q, r1))]
    for k in range(n):
        gb.facing(b, [ends[0][k], ends[0][(k + 1) % n], ends[1][(k + 1) % n], ends[1][k]], (p + q) / 2, colour, smooth=True)
    gb.facing(b, ends[1], (p + q) / 2, colour)


def gengar():
    loop = drawn('gengar')
    deck = 1.35
    steps = [(0, 0, NIGHT_DEEP), (0, 1.1, NIGHT_DEEP), (.5, deck, NIGHT)]
    fixed = cabinet(loop, steps, deck) + [floor()]
    b = bm.Builder('guide.bricks')
    # From the fence's foot to the flippers, as thick as they are drawn.
    back = shapes.SET_BACK * 1.4
    for p, q in ((board(6.0, 98.4), board(55.6, 131.4)), (board(161.0, 93.7), board(104.4, 131.4))):
        p, q = np.array(p), np.array(q)
        u = (q - p) / np.linalg.norm(q - p)
        n = np.array([-u[1], u[0]]) if u[0] > 0 else np.array([u[1], -u[0]])
        brick_wall(b, p + n * back, q + n * back, n, 5.6, 14.5, STRIP)
    fixed.append(b.finish('guides', model))
    b = bm.Builder('fence')
    line = [board(*p) for p in shapes.curve([(8, 98.6, 0), (8, 30, 6), (152, 30, 6), (152, 84.6, 0)], .9, False)]
    line = [(x + (u * (shapes.SET_BACK * 1.4 + 1.1)), y + v * (shapes.SET_BACK * 1.4 + 1.1)) for (x, y), (u, v) in zip(line, sides_of(line))]
    fence(b, line, deck - .3, 21)
    fixed.append(b.finish('other', model))
    b = bm.Builder('scenery')
    for x, y, tall, s in ((36, 38, 30, 3), (208, 38, 32, 5)):
        dead_tree(b, x, y, deck + back_rise(y), tall, s)
    for i, (x, y, k, a) in enumerate(((84, 40, .62, -.2), (160, 42, .6, .24))):
        before = set(b.bm.verts)
        headstone(b, 22 * k, 17 * k, 20 * k)
        turned(b, before, Matrix.Rotation(-a, 4, 'Z') @ Matrix.Rotation(a * .5, 4, 'Y'), 0, 0, 0)
        for v in set(b.bm.verts) - before:
            v.co += Vector((x, -y, deck + back_rise(y)))
    for i, (x, y) in enumerate(((20, 64), (44, 262), (12, 236), (58, 284), (204, 238), (190, 266), (246, 262), (212, 284), (228, 88), (242, 66), (72, 60), (172, 62), (10, 116), (12, 160),
                                (238, 196), (34, 226), (66, 266), (180, 286))):
        tuft(b, x, y, deck + back_rise(y), 6.5, (70, 104, 196) if i % 3 else (150, 178, 150), 90 + i, 6)
    fixed.append(b.finish('other', model))
    b = bm.Builder('Gate')
    x0, y0 = gate_loop()[0]
    y1 = gate_loop()[2][1]
    x0 += 1.1
    fence(b, [(x0, y0 + .5), (x0, y1 - 1)], -.4, 17, 4.6)
    grave = bm.Builder('Grave')
    headstone(grave, 25.4, 24.6, 20.5)
    return fixed, [b.finish('moving', model), grave.finish('moving', model)]


def sides_of(line):
    """Of an open line, the unit way to its left at each place (y down: the
    outside of one that goes up, across and down)."""
    p = np.array(line)
    way = np.gradient(p, axis=0)
    way /= np.maximum(np.linalg.norm(way, axis=1), 1e-9)[:, None]
    return np.stack([way[:, 1], -way[:, 0]], 1)


# ── Mewtwo ───────────────────────────────────────────────────────────────

PLATE, PLATE_LIGHT, PLATE_DARK, PLATE_DEEP = (138, 136, 192), (214, 214, 250), (88, 84, 146), (44, 42, 92)
CYAN, CYAN_LIGHT, TEAL = (64, 214, 236), (206, 252, 255), (20, 92, 112)
CABLE, CABLE_LIGHT = (214, 28, 44), (255, 112, 104)


def rivet(b, x, y, z, r=1.5):
    disc(b, x, y, [(r, z - .3, PLATE_DARK), (r * .86, z + .6, PLATE), (r * .4, z + 1.0, PLATE_LIGHT)], 10)


def hose(b, path, r, colours, n=9):
    """A thick cable with rings, along a curve through places (x, y, z)."""
    points = [np.array(p, float) for p in path]
    line = []
    for i in range(len(points) - 1):
        a, c = points[max(0, i - 1)], points[min(len(points) - 1, i + 2)]
        for t in np.linspace(0, 1, 9)[:-1]:
            p, q = points[i], points[i + 1]
            line.append(.5 * (2 * p + (q - a) * t + (2 * a - 5 * p + 4 * q - c) * t * t + (3 * p - a - 3 * q + c) * t ** 3))
    line.append(points[-1])
    for i, (p, q) in enumerate(zip(line, line[1:])):
        taper(b, p, q + (q - p) * .06, r * (1.1 if i % 2 else 1), r * (1.1 if i % 2 else 1), colours[i % 2], n)


def mewtwo():
    loop = drawn('mewtwo')
    deck = 12.0
    steps = [(0, 0, INK), (0, 1.4, PLATE_DEEP), (0, 9.8, PLATE_DARK), (.5, 12.2, PLATE), (1.4, 13.5, PLATE_LIGHT), (2.2, 13.9, PLATE), (7.4, 13.9, PLATE), (8.2, 13.3, PLATE_LIGHT),
             (8.7, deck + .1, PLATE_DEEP)]
    fixed = cabinet(loop, steps, deck) + [floor()]
    b = bm.Builder('rivets')
    solid = thickness(loop)
    middle = parallel(loop, 4.8, lambda x, y: -solid(x, y), True)
    for x, y, _, _ in walk(middle, 22, True):
        if y < 262 and x < 232:
            rivet(b, x, y, 13.9, 1.9)
    fixed.append(b.finish('other', model))
    b = bm.Builder('device')
    # What holds Mewtwo: a round plate in the floor, with four clamps.
    x, y = board(80, 39)
    r = 14.6 * 1.4
    disc(b, x, y, [(r + 1.2, 0, INK), (r + .9, .9, PLATE_DARK), (r - .8, 1.35, (236, 238, 246)), (r - 2.4, 1.2, (112, 114, 134)), (r - 2.9, 1.0, (160, 163, 178)), (r * .5, 1.05, (172, 175, 190)),
                   (r * .47, 1.0, (128, 131, 150)), (r * .43, 1.0, (178, 181, 195)), (1.5, 1.05, (186, 189, 202))], 44)
    gb.facing(b, [b.vert(x + u, y + v, 1.3) for u, v in ((-3.4, r * .72), (-1.7, r * .56), (1.7, r * .56), (3.4, r * .72))], Vector((x, -y, -20)), (74, 76, 98))
    for a in (.62, math.pi - .62, math.pi + .5, -.5):
        block(b, x + (r + .4) * math.cos(a), y + (r + .4) * math.sin(a), 5.4, 7.4, 0, 1.9, PLATE_DARK, PLATE, a, .5, PLATE_LIGHT)
    fixed.append(b.finish('other', model))
    b = bm.Builder('scenery')
    hood(b, (PLATE, PLATE_LIGHT, PLATE_DARK, (22, 22, 48)), True, deck)
    # The generator behind, and its two cables to the plate.
    block(b, x, 26, 58, 18, deck, deck + 17, PLATE_DARK, PLATE, bevel=1.2, light=PLATE_LIGHT)
    block(b, x, 24, 40, 13, deck + 16.6, deck + 22, PLATE_DEEP, PLATE_DARK, bevel=1.0, light=PLATE_LIGHT)
    for u in (-13, 13):
        disc(b, x + u, 24, [(5.6, deck + 21, PLATE_DARK), (5.6, deck + 24, PLATE_LIGHT), (4.6, deck + 24.4, TEAL), (4.6, deck + 29, CYAN), (3.4, deck + 31, CYAN_LIGHT)], 18)
    face = 35.2
    for u in (-20, 20):
        gb.facing(b, [b.vert(x + u + p, face, q) for p, q in ((-5.5, deck + 4), (5.5, deck + 4), (5.5, deck + 11), (-5.5, deck + 11))], Vector((x, -26, 20)), (16, 30, 58))
        for i in range(4):
            gb.facing(b, [b.vert(x + u + p, face + .15, q) for p, q in ((-4.4 + 2.3 * i, deck + 5), (-2.8 + 2.3 * i, deck + 5), (-2.8 + 2.3 * i, deck + 6.4 + (i * 5 % 4)),
                                                                      (-4.4 + 2.3 * i, deck + 6.4 + (i * 5 % 4)))], Vector((x, -26, 20)), CYAN)
    # The frame stops at the machine, as the old one does: a dark bed the
    # cables come through.
    top = board(0, 24)[1] - shapes.SET_BACK * 1.4
    block(b, x, top - 6.2, 45, 12.6, 0, 11.4, INK, PLATE_DEEP, bevel=.4, light=PLATE_DARK)
    for u in (-24.5, 24.5):
        block(b, x + u, top - 5.4, 6, 14.6, 0, 16.2, PLATE_DARK, PLATE, bevel=1.0, light=PLATE_LIGHT)
        rivet(b, x + u, top - 1.6, 16.2, 1.7)
    for u in (-9.5, 9.5):
        hose(b, [(x + u * .9, 34, deck + 9), (x + u * .92, 42, deck + 5), (x + u * .95, 52, deck + 2.6), (x + u, 62, deck + 2.4), (x + u, 69.5, 9.5), (x + u * 1.02, 73.5, 1.0)], 3.2,
             (CABLE, CABLE_LIGHT))
    fixed.append(b.finish('other', model))
    b = bm.Builder('Gate')
    loop = gate_loop()
    ring = rings(b, loop, [(0, 0, INK), (0, 3.2, INK), (0, 6.0, (255, 196, 40)), (0, 8.8, INK), (0, 11.4, (255, 196, 40)), (.5, 12.8, PLATE_LIGHT)])
    capped(b, ring, PLATE)
    orb = bm.Builder('Orb')
    r = shapes.ORB_RADIUS * 1.4
    ball(orb, 0, 0, 0, r, [(18, 40, 128), (22, 62, 176), (26, 96, 222), (36, 140, 246), (70, 190, 255), (150, 232, 255), (240, 254, 255)], 26, 14)
    return fixed, [b.finish('moving', model), orb.finish('free', model)]


# ── Meowth ───────────────────────────────────────────────────────────────

ORANGE, ORANGE_DEEP, CREAM, BROWN = (242, 118, 16), (178, 68, 10), (255, 240, 208), (104, 46, 16)
GOLD, GOLD_LIGHT, GOLD_DEEP = (255, 204, 32), (255, 244, 150), (206, 104, 12)


def koban(b, x, y, z, rx=4.3, ry=6.4, thick=1.7, n=26):
    """The oval coin that Meowth wears and throws, flat about a place: a
    raised rim and the marks struck across it."""
    oval = lambda k: [(x + rx * k * math.cos(a), y + ry * k * math.sin(a)) for a in np.linspace(0, math.tau, n + 1)[:-1]]  # noqa: E731
    h = thick / 2
    face = [(1, h * .5, GOLD), (.92, h, GOLD), (.8, h, GOLD_LIGHT), (.74, h * .62, GOLD_DEEP)]
    middle = Vector((x, -y, z))
    # The same on both sides: it is seen from both as it flies.
    band = [[b.vert(u, v, z + up) for u, v in oval(k)] for k, up in [(k, -up) for k, up, _ in face[::-1]] + [(k, up) for k, up, _ in face]]
    colours = [GOLD_DEEP, GOLD_LIGHT, GOLD, GOLD, GOLD, GOLD_LIGHT, GOLD_DEEP]
    for low, high, colour in zip(band, band[1:], colours):
        b.strip(low, high, colour, smooth=True)
    for way, ring in ((-1, band[0]), (1, band[-1])):
        gb.facing(b, ring, middle, GOLD)
        for v in (-.42, -.14, .14, .42):
            wide, up = .56 * math.sqrt(1 - (v / .8) ** 2) * rx, z + way * h * .7
            gb.facing(b, [b.vert(x + p * wide, y + v * ry + q * .42, up) for p, q in ((-1, -1), (1, -1), (1, 1), (-1, 1))], middle, GOLD_DEEP)


def star(name, colour, light, r=8.0):
    """What is left for a moment of a coin that is taken: four points."""
    b = bm.Builder(name)
    points = [(r * k * math.cos(a), r * k * math.sin(a)) for a, k in ((j * math.tau / 8, .3 if j % 2 else 1) for j in range(8))]
    for z, way in ((.5, 1), (-.5, -1)):
        middle, ring = b.vert(0, 0, z * 2.4), [b.vert(u, v, 0) for u, v in points]
        for j in range(8):
            face = [middle, ring[j], ring[(j + 1) % 8]]
            gb.facing(b, face, Vector((0, 0, -9 * way)), light if j % 2 else colour)
    return b.finish('free', model)


def cross():
    """The sign before how many times a blow counts (the digits are the Red table's)."""
    b = bm.Builder('Cross')
    for way in (-1, 1):
        c, s = math.cos(way * math.pi / 4), math.sin(way * math.pi / 4)
        loop = [(u * c - v * s, u * s + v * c) for u, v in ((-2.7, -.72), (2.7, -.72), (2.7, .72), (-2.7, .72))]
        prism(b, loop, 0, .5 + .01 * way, (150, 150, 150), (255, 255, 255), 0)
    return b.finish('free', model)


def sockets(b, deck, rim, light, dark):
    x0, y0 = board(*shapes.METER[0])
    x1 = board(*shapes.METER[-1])[0]
    r, z = 6.2, deck + .3
    turn = [(x1 + r * math.cos(a), y0 + r * math.sin(a)) for a in np.linspace(-math.pi / 2, math.pi / 2, 10)]
    turn += [(x0 + r * math.cos(a), y0 + r * math.sin(a)) for a in np.linspace(math.pi / 2, 3 * math.pi / 2, 10)]
    gb.facing(b, [b.vert(x, y, z) for x, y in turn], Vector(((x0 + x1) / 2, -y0, z - 5)), dark)
    for p in shapes.METER:
        x, y = board(*p)
        disc(b, x, y, [(4.5, deck - .2, rim), (4.5, deck + .7, light), (3.9, deck + 1.0, light), (3.7, deck + .35, dark)], 20)


def yarn(b, x, y, z, r, colours):
    """A ball of wool: rings of thread wound three ways over it."""
    deep, body, light = colours
    ball(b, x, y, z, r, [deep, deep, body, body], 22, 10)
    for k, (turn, lean) in enumerate(((.2, .5), (1.3, .9), (2.4, .35), (.9, 1.25), (2.9, 1.1))):
        axis = Matrix.Rotation(turn, 3, 'Z') @ Matrix.Rotation(lean, 3, 'X')
        for way in (-.3, 0, .3):
            wide, off = r * 1.015 * math.sqrt(1 - way * way), r * 1.015 * way
            path = [axis @ Vector((wide * math.cos(a), wide * math.sin(a), off)) for a in np.linspace(0, math.tau, 25)]
            for p, q in zip(path, path[1:]):
                if min(p.z, q.z) > -r * .6 and (k * 7 + round(way * 9)) % 3:
                    taper(b, (x + p.x, y - p.y, z + p.z), (x + q.x, y - q.y, z + q.z), r * .085, r * .085, light if way > .1 else body, 5)


def coin_heap(b, x, y, z, r, count, seed):
    noise = random.Random(seed)
    for k in range(count):
        high = k / count
        a, d = noise.uniform(0, math.tau), r * (1 - high) * math.sqrt(noise.uniform(.1, 1))
        before = set(b.bm.verts)
        px, py, pz = x + d * math.cos(a), y + .62 * d * math.sin(a), z + 1.2 + high * r * .62
        koban(b, px, py, pz, 4.6, 6.8, 1.9, 16)
        turned(b, before, Matrix.Rotation(noise.uniform(0, math.pi), 4, 'Z') @ Matrix.Rotation(noise.uniform(-.55, .55), 4, 'X') @ Matrix.Rotation(noise.uniform(-.4, .4), 4, 'Y'),
               px, py, pz)


def meowth():
    loop = drawn('meowth')
    deck = 12.0
    steps = [(0, 0, INK), (0, 1.3, INK), (0, 5.2, BROWN), (0, 11.4, ORANGE_DEEP), (.35, 12.7, CREAM), (1.3, 13.4, (255, 252, 240)), (3.0, 13.4, CREAM), (3.8, 12.7, CREAM),
             (4.0, deck + .1, BROWN)]
    fixed = cabinet(loop, steps, deck) + [floor()]
    b = bm.Builder('sockets')
    sockets(b, deck, BROWN, (255, 178, 70), (70, 30, 14))
    fixed.append(b.finish('other', model))
    b = bm.Builder('scenery')
    hood(b, (CREAM, (255, 252, 240), ORANGE, (58, 24, 12)), False, deck)
    coin_heap(b, 36, 33, deck + back_rise(33), 17, 26, 4)
    coin_heap(b, 176, 30, deck + back_rise(30), 9, 9, 9)
    yarn(b, 206, 32, deck + back_rise(32) + 9, 12, ((150, 24, 40), (226, 52, 62), (255, 128, 120)))
    fixed.append(b.finish('other', model))
    b = bm.Builder('Gate')
    ring = rings(b, gate_loop(), [(0, 0, INK), (0, 1.3, INK), (0, 5.2, BROWN), (0, 11.0, ORANGE_DEEP), (.4, 12.3, CREAM), (.9, 12.8, (255, 252, 240))])
    capped(b, ring, CREAM)
    coin = bm.Builder('Coin')
    koban(coin, 0, 0, 0)
    return fixed, [b.finish('moving', model), coin.finish('free', model), star('Star', (255, 222, 40), (255, 250, 180)), cross()]


# ── Seel ─────────────────────────────────────────────────────────────────

SEA, SEA_DEEP, ICE, ICE_LIGHT = (64, 160, 214), (24, 78, 150), (170, 226, 248), (240, 252, 255)
YELLOW, YELLOW_DEEP, RED = (248, 200, 36), (206, 136, 10), (226, 62, 20)


def ice(b, x, y, z, r, tall, seed):
    """A block of ice with cut faces."""
    noise = random.Random(seed)
    n = 7
    kick = [noise.uniform(.82, 1.15) for _ in range(n)]
    last = None
    for k, h, colour in ((1.0, -.1, SEA), (1.02, .3, SEA), (.86, .72, ICE), (.6, 1.0, ICE_LIGHT)):
        ring = [b.vert(x + r * k * kick[j] * math.cos(j * math.tau / n), y + r * .74 * k * kick[j] * math.sin(j * math.tau / n),
                       z + tall * h * (.86 + .14 * kick[(j * 2) % n])) for j in range(n)]
        if last:
            b.strip(last, ring, colour)
        last = ring
    b.face(last, ICE_LIGHT)


def beach_ball(b, x, y, z, r, n=36, rows=18):
    """Six gores, red, white and yellow, leaning."""
    before = set(b.bm.verts)
    last = None
    for i in range(rows + 1):
        a = -math.pi / 2 + math.pi * i / rows
        rr = max(.02 * r, r * math.cos(a))
        ring = [b.vert(x + rr * math.cos(j * math.tau / n), y + rr * math.sin(j * math.tau / n), z + r * math.sin(a)) for j in range(n)]
        if last:
            for j in range(n):
                k = (j + 1) % n
                b.face([last[j], last[k], ring[k], ring[j]], (RED, WHITE, (52, 134, 226), WHITE, YELLOW, WHITE)[j * 6 // n], smooth=True)
        last = ring
    b.face(last, WHITE)
    turned(b, before, Matrix.Rotation(.5, 4, 'Y') @ Matrix.Rotation(.75, 4, 'X'), x, y, z)


def seel():
    loop = drawn('seel')
    deck = 12.0
    steps = [(0, 0, SEA_DEEP), (0, 1.6, ICE_LIGHT), (0, 6.2, SEA), (0, 11.2, ICE), (.4, 12.8, ICE_LIGHT), (1.4, 13.6, WHITE), (3.1, 13.6, ICE_LIGHT), (3.9, 12.8, ICE), (4.1, deck + .1, YELLOW_DEEP)]
    fixed = cabinet(loop, steps, deck) + [floor()]
    b = bm.Builder('sockets')
    sockets(b, deck, YELLOW_DEEP, (255, 232, 130), (120, 62, 4))
    fixed.append(b.finish('other', model))
    b = bm.Builder('scenery')
    hood(b, (ICE, ICE_LIGHT, YELLOW, (18, 52, 96)), False, deck)
    for i, (x, y, r, tall) in enumerate(((26, 30, 14, 20), (44, 34, 11, 12), (30, 41, 8, 7), (214, 29, 13, 17), (228, 36, 8, 9))):
        ice(b, x, y, deck + back_rise(y) - 1, r, tall, 21 + i)
    beach_ball(b, 190, 34, deck + back_rise(34) + 8, 10.5)
    fixed.append(b.finish('other', model))
    b = bm.Builder('Gate')
    ring = rings(b, gate_loop(), [(0, 0, SEA_DEEP), (0, 1.6, ICE_LIGHT), (0, 6.2, SEA), (0, 11.0, ICE), (.4, 12.4, ICE_LIGHT), (.9, 12.9, WHITE)])
    capped(b, ring, ICE_LIGHT)
    pearl = bm.Builder('Pearl')
    ball(pearl, 0, 0, 0, 3.7, [(150, 34, 8), (214, 58, 10), (244, 98, 16), (255, 148, 36), (255, 206, 84), (255, 246, 190)], 18, 10)
    drop = bm.Builder('Drop')
    ball(drop, 0, 0, 0, 1.0, [(96, 176, 226), (150, 214, 246), (224, 246, 255)], 8, 5)
    # A ring on the water, of radius 1, open here and there.
    ripple = bm.Builder('Ripple')
    for a0, a1 in ((.1, 1.7), (2.0, 3.0), (3.3, 4.9), (5.2, 6.1)):
        steps = np.linspace(a0, a1, 10)
        for p, q in zip(steps, steps[1:]):
            wide = lambda a: .055 * math.sin(math.pi * (a - a0) / (a1 - a0)) + .012  # noqa: E731
            quad = [(1 - wide(p), p), (1 + wide(p), p), (1 + wide(q), q), (1 - wide(q), q)]
            gb.facing(ripple, [ripple.vert(r * math.cos(a), r * math.sin(a), 0) for r, a in quad], Vector((0, 0, -5)), (255, 255, 255))
    return fixed, [b.finish('moving', model), pearl.finish('free', model), drop.finish('free', model), ripple.finish('free', model), cross()]


PALETTES = {'diglett': ((20, 62, 54), (44, 140, 104), (134, 236, 184)), 'gengar': ((20, 20, 70), (66, 58, 178), (244, 226, 110)),
            'mewtwo': ((40, 38, 84), (122, 118, 184), (226, 224, 255)),
            'meowth': ((84, 34, 16), (226, 104, 20), (255, 226, 140)), 'seel': ((22, 62, 128), (74, 170, 224), (232, 250, 255))}


def main():
    global model
    name, plan_path, out, cut_path = sys.argv[sys.argv.index('--') + 1:]
    bpy.ops.wm.read_factory_settings(use_empty=True)
    model = gb.model = bpy.context.collection
    gb.PLAN_ROWS = float(ROWS)
    gb.PREFIX = 'Gb' + name.capitalize()
    bm.MATERIALS[:] = [bpy.data.materials.new(n) for n in ('machine', 'plain', 'plan')]
    image = bpy.data.images.load(os.path.abspath(plan_path))
    w, h = image.size
    pixels = np.empty(w * h * 4, np.float32)
    image.pixels.foreach_get(pixels)
    plan = np.round(pixels.reshape(h, w, 4)[::-1, :, :3] * 255).astype(np.uint8)
    sheet = np.zeros((1024, 512, 3), np.uint8)
    machine.print_art(sheet, palette=PALETTES[name])
    fixed, moving = {'diglett': diglett, 'gengar': gengar, 'mewtwo': mewtwo, 'meowth': meowth, 'seel': seel}[name]()
    fixed += machine.build(model, bm.Builder, short=True, palette=PALETTES[name], length=LENGTH, backlit=False)

    upper = gb.PREFIX.upper()
    lines = ["/* Generated by 3ds_port/tools/board/blender/gb_bonus.py: the %s bonus board of the Game Boy tables. */" % name.capitalize(),
             f'#define {upper}_MODEL_MACHINE 1']
    if name == 'gengar':
        lines.append('static const float kGbGengarGraves[%d][2] = {%s};' % (len(shapes.GRAVES), ', '.join('{%.2ff, %.2ff}' % board(*p) for p in shapes.GRAVES)))
    if name == 'diglett':
        lines.append('static const float kGbDiglettBurrow[2] = {%.2ff, %.2ff};' % board(*shapes.DUGTRIO))
    if name in ('meowth', 'seel'):
        lines.append('static const float k%sMeter[%d][2] = {%s};' % (gb.PREFIX, len(shapes.METER), ', '.join('{%.2ff, %.2ff}' % board(*p) for p in shapes.METER)))
    tops, sides, painted, ground = [], [], [], []
    for obj in fixed:
        a, c, d = gb.triangles(obj)
        tops += a
        sides += c
        (ground if obj.name == 'floor' else painted).extend(d)
    for part in (tops, sides, painted, ground):
        part.sort(key=lambda t: min(v[1] for v in t))
    for part_name, part in (('Tops', tops), ('Sides', sides), ('RampTops', painted), ('LiveTops', []), ('Floor', ground)):
        gb.write_part(lines, part_name, part)
    for obj in moving:
        gb.write_part(lines, obj.name, gb.triangles(obj)[1])
    gb.write_texture(lines, 'TopTexture', sheet)
    gb.write_texture(lines, 'RampTopTexture', plan)
    gb.write_rest(lines, fixed, 312)
    with open(out, 'w') as f:
        f.write('\n'.join(lines) + '\n')
    with open(cut_path, 'w') as f:
        json.dump(gb.cut(fixed + [o for o in moving if o.name == 'Gate']), f)
    print(f'gb_bonus {name}: {len(tops)} of the machine, {len(sides)} plain, {len(painted)} painted triangles; '
          + ', '.join(f'{o.name} {len(o.data.polygons)}' for o in moving))


if __name__ == '__main__':
    main()
