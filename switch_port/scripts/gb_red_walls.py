#!/usr/bin/env python3
"""The Red table's modelled walls against the collision map its ROM plays by,
and the Blue one's.

    gb_red_walls.py [--blue] ROM [OUT.png] [--model FILE]

For each of the table's states (wStageCollisionState: Red has eight, Blue two,
the launch lane open and closed) it takes the walls'
outline from the map, a point at the middle of every pixel's edge, and gives
how far each is from our outline (gb_red_shapes.py, gb_blue_shapes.py) and the other way round, in
the Game Boy's pixels. A staircase of pixels is up to about 0.7 from the line it
stands for. It fails when a wall the ball can touch is more than 1 pixel off.

--model: the model's own triangles cut just above the playfield (a list of
segments that blender/gb_red.py leaves next to the model). They stand back from
the map (gb_red_shapes.SET_BACK) for the ball, which is drawn larger than the
old table's: at every place where its centre can stop against the map, how far
the drawn ball then is from the drawn wall (under 0 it is that much inside it),
and where that is more than LIMIT from what SET_BACK should leave.

OUT.png: the map over our walls from above, every state. It is made from the
player's ROM: it stays out of git.
"""
import concurrent.futures
import json
import math
import pathlib
import sys

import numpy as np
from PIL import Image, ImageDraw

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / '3ds_port/tools/board'))
BLUE = '--blue' in sys.argv
if BLUE:
    import gb_blue_shapes as shapes  # noqa: E402
else:
    import gb_red_shapes as shapes  # noqa: E402

# In the ROM (the disassembly's StageRedField*Collision*): the map of 32 x 32
# tiles of each state's top half, the 8 x 8 masks of each pair of states.
TOP_MAPS = (0xB9800, 0xB9000, 0xB8800, 0xB8000, 0xB7400, 0xB6C00, 0xB3000, 0xBD000)
TOP_MASKS = (0xBB000, 0xBB800, 0xBC000, 0xBC800)
BOTTOM_MAP, BOTTOM_MASKS = 0xBD800, 0xD9000
if BLUE:
    TOP_MAPS, TOP_MASKS = (0xC1000, 0xC2800), (0xC0800,)
    BOTTOM_MAP, BOTTOM_MASKS = 0xC4000, 0xAF000
STATES = len(TOP_MAPS)
WIDTH, HEIGHT, TOP_ROWS = 192, 280, 136
# Bottom tiles that are no wall: the wild Pokémon's place and the flippers'
# (their masks change with them).
MOVING = 0xD0
LIMIT, THIN = 1.0, 1.5


def half(rom, where, masks):
    tiles = np.frombuffer(rom[where:where + 1024], np.uint8).reshape(32, 32)
    bits = np.unpackbits(np.frombuffer(rom[masks:masks + 0x800], np.uint8).reshape(256, 8, 1), axis=2)
    return bits[tiles].transpose(0, 2, 1, 3).reshape(256, 256), np.kron(tiles, np.ones((8, 8), int))


def collision(rom, state):
    """The table's picture-sized mask: 1 solid, and where it does not count."""
    top, _ = half(rom, TOP_MAPS[state], TOP_MASKS[state // 2])
    bottom, ids = half(rom, BOTTOM_MAP, BOTTOM_MASKS)
    # The maps are in the sprites' space, 16 rows under the picture's.
    solid = np.concatenate([top[16:16 + TOP_ROWS, :WIDTH], bottom[16:16 + HEIGHT - TOP_ROWS, :WIDTH]]).copy()
    ids = np.concatenate([np.zeros((TOP_ROWS, WIDTH), int), ids[16:16 + HEIGHT - TOP_ROWS, :WIDTH]])
    solid[ids >= MOVING] = 0
    solid[270:, 74:86] = 0  # the post between the flippers: src/nx_gb_walls.c
    return solid, ids >= MOVING


def reachable(solid, radius=4.5):
    """Where some part of the ball can be: its centres' region from inside the
    field, grown back by its radius."""
    r = math.ceil(radius)
    disc = [(dx, dy) for dx in range(-r, r + 1) for dy in range(-r, r + 1) if dx * dx + dy * dy <= radius * radius]
    pad = np.pad(solid, r, constant_values=1)
    free = np.ones_like(solid, bool)
    for dx, dy in disc:
        free &= pad[r + dy:r + dy + HEIGHT, r + dx:r + dx + WIDTH] == 0
    seen = np.zeros_like(free)
    stack = [(x, y) for x, y in ((80, 150), (166, 200)) if free[y, x]]
    for x, y in stack:
        seen[y, x] = True
    while stack:
        x, y = stack.pop()
        for u, v in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            if 0 <= u < WIDTH and 0 <= v < HEIGHT and free[v, u] and not seen[v, u]:
                seen[v, u] = True
                stack.append((u, v))
    out = np.zeros_like(seen)
    for dx, dy in disc + [(dx * 1.4, dy * 1.4) for dx, dy in disc]:
        dx, dy = round(dx), round(dy)
        ys, xs = np.nonzero(seen)
        ys, xs = ys + dy, xs + dx
        good = (ys >= 0) & (ys < HEIGHT) & (xs >= 0) & (xs < WIDTH)
        out[ys[good], xs[good]] = True
    return out


def map_edges(solid, still, touched):
    """The middles of the map's edges the ball can touch."""
    points = []
    for y in range(HEIGHT):
        for x in range(WIDTH):
            for u, v, px, py in ((x + 1, y, x + 1, y + .5), (x, y + 1, x + .5, y + 1)):
                if u >= WIDTH or v >= HEIGHT or solid[y, x] == solid[v, u]:
                    continue
                if still[y, x] or still[v, u] or not (touched[y, x] or touched[v, u]):
                    continue
                points.append((px, py))
    # (The engine's ball waits at LANE_FOOT, and there is no lane under it.)
    return np.array([p for p in points if p[0] < 156 or p[1] < shapes.LANE_FOOT + shapes.CONTACT])


def polygons(state):
    """Our solids of a state: (outline, whether it is a hole) and round things."""
    solids = [shapes.curve(n) for n in (*shapes.ISLANDS.values(), *shapes.DIGLETTS.values())]
    if not state & 1:
        solids += [shapes.curve(n) for n in shapes.SHUTTERS]
    field = shapes.curve(shapes.FIELD)
    if BLUE:
        if state:
            solids.append(shapes.curve(shapes.LANE_GATE, closed=False) + LANE_BEHIND)
        return field, solids + [round_solid(p) for p in shapes.SHELLDER]
    if state >= 2:
        gate = shapes.curve(shapes.LANE_GATE, closed=False)
        solids.append(gate + [(161, 85), (161, 136), (173, 136), (173, 80), (160, 45), (140, 22), (110, 8), (87, 8)])
    if not state & 2:
        solids.append(shapes.curve(shapes.FLAP))
    ditto = {0: shapes.DITTO_MIDDLE, 1: shapes.DITTO_MIDDLE, 2: shapes.DITTO_LARGE, 3: None}[state // 2]
    if ditto is not None:
        line = shapes.curve(ditto, closed=False)
        if state // 2 == 2:
            line = shapes.curve(shapes.CRESCENT_TOP, closed=False) + line
            solids.append(line + [(8, 92), (8, 6), (80, 6), (120, 12), (150, 36), (152, 88)])
        else:
            solids.append(line + [(8, 73), (8, 6), (31, 6)])
    return field, solids + [round_solid(p) for p in shapes.VOLTORB]


# Behind Blue's shut lane: the map is solid there down to where its foot begins.
LANE_BEHIND = [(149.6, 52), (157, 66), (161, 80), (161, 136), (177, 136), (177, 78), (160, 34), (134, 12), (104, 1), (88, 1)]


def round_solid(p):
    r = shapes.VOLTORB_RADIUS
    return [(p[0] + r * math.cos(a * math.pi / 24), p[1] + r * math.sin(a * math.pi / 24)) for a in range(48)]


FINE = 8


def drawn(state):
    """Our solids as a mask, FINE cells a pixel."""
    field, solids = polygons(state)
    image = Image.new('L', (WIDTH * FINE, HEIGHT * FINE), 1)
    draw = ImageDraw.Draw(image)
    draw.polygon([(x * FINE - .5, y * FINE - .5) for x, y in field], 0)
    for s in solids:
        draw.polygon([(x * FINE - .5, y * FINE - .5) for x, y in s], 1)
    return np.array(image)


def edges_of(mask, fine=None):
    """The boundary cells' middles, in pixels."""
    a = np.argwhere(mask[:, 1:] != mask[:, :-1])
    b = np.argwhere(mask[1:] != mask[:-1])
    return np.concatenate([np.stack([a[:, 1] + 1, a[:, 0] + .5], 1), np.stack([b[:, 1] + .5, b[:, 0] + 1], 1)]) / (fine or FINE)


def nearest(points, others):
    out = np.empty(len(points))
    for i in range(0, len(points), 512):
        d = points[i:i + 512, None] - others[None]
        out[i:i + 512] = np.sqrt((d * d).sum(2).min(1))
    return out


def resting(solid, edges):
    """The ball's centres where it touches the map and no wall is nearer."""
    turns = np.arange(32) * math.tau / 32
    at = (edges[:, None] + shapes.CONTACT * np.stack([np.cos(turns), np.sin(turns)], 1)[None]).reshape(-1, 2)
    x, y = at[:, 0].astype(int), at[:, 1].astype(int)
    good = (x > 0) & (y > 0) & (x < WIDTH) & (y < HEIGHT - 4)
    at = at[good]
    at = at[solid[y[good], x[good]] == 0]
    return at[nearest(at, edges_of(solid.astype(np.uint8), 1)) > shapes.CONTACT - .06]


def touch(rom, state, model):
    """As check(), of the drawn ball against the drawn walls."""
    solid, still = collision(rom, state)
    edges = map_edges(solid, still, reachable(solid, shapes.CONTACT))
    mask = cut_mask(model, state)
    centres = resting(np.where(still, 0, solid), edges)
    far = ~still[np.clip(centres[:, 1].astype(int), 0, HEIGHT - 1), np.clip(centres[:, 0].astype(int), 0, WIDTH - 1)]
    centres = centres[far]
    if BLUE:  # the lane is drawn narrowing little by little (FIELD_DRAWN): the ball goes up its middle
        centres = centres[(centres[:, 0] < 166) | (centres[:, 1] < 98) | (centres[:, 1] > 138)]
    if state >= (1 if BLUE else 2):  # behind the shut lane: nobody is there
        centres = centres[(centres[:, 0] < 156) | (centres[:, 1] > 150)]
    gap = nearest(centres, edges_of(mask)) - shapes.BALL
    off = gap - (shapes.CONTACT + shapes.SET_BACK - shapes.BALL)  # from where it was meant to be
    lines = ['%5d  %6d %8.2f %8.2f %8.2f %8.2f %8.2f %6.2f%%' % (state, len(gap), gap.mean(), np.percentile(gap, 2), np.percentile(gap, 98), gap.min(), gap.max(), 100 * (abs(off) > LIMIT).mean())]
    seen = []
    for p, v in sorted(zip(centres[abs(off) > LIMIT].tolist(), off[abs(off) > LIMIT]), key=lambda t: -abs(t[1])):
        if all(math.dist(p, q) > 6 for q, _ in seen):
            seen.append((p, v))
    if seen:
        lines.append('       off: ' + ' '.join('(%.0f,%.0f) %.2f' % (*p, v) for p, v in seen[:12]))
    return '\n'.join(lines), abs(off).max(), picture(solid, still, mask, state)


def check(rom, state, model):
    """A state's lines of the report, its worst distance and its picture."""
    solid, still = collision(rom, state)
    touched = reachable(solid)
    edges = map_edges(solid, still, touched)
    mask = drawn(state)
    ours = edges_of(mask)
    there = nearest(edges, ours)
    # Ours, where the ball touches: near where some of it can be.
    ix, iy = np.clip(ours[:, 0].astype(int), 0, WIDTH - 1), np.clip(ours[:, 1].astype(int), 0, HEIGHT - 1)
    count = ((ours[:, 0] < 156) | (ours[:, 1] < shapes.LANE_FOOT + shapes.CONTACT)) & touched[iy, ix] & ~still[iy, ix] & (ours[:, 1] < HEIGHT - 1.5) & (ours[:, 0] > 1) & (ours[:, 0] < 190)
    for dx, dy in ((2, 0), (-2, 0), (0, 2), (0, -2)):
        count &= ~still[np.clip(iy + dy, 0, HEIGHT - 1), np.clip(ix + dx, 0, WIDTH - 1)]
    back = nearest(ours[count], edges)
    lines = ['%5d  %6d %20.2f %5.2f %5.2f %20.2f %5.2f %5.2f' % (
        state, len(edges), there.mean(), np.percentile(there, 95), there.max(), back.mean(),
        np.percentile(back, 95), back.max())]
    for d, points in ((there, edges), (back, ours[count])):
        seen = []
        for p, v in sorted(zip(points[d > LIMIT].tolist(), d[d > LIMIT]), key=lambda t: -t[1]):
            if all(math.dist(p, q) > 6 for q, _ in seen):
                seen.append((p, v))
        if seen:
            lines.append('       off: ' + ' '.join('(%.0f,%.0f) %.2f' % (*p, v) for p, v in seen[:8]) + (' and %d more' % (len(seen) - 8) if len(seen) > 8 else ''))
    return '\n'.join(lines), max(there.max(), back.max()), picture(solid, still, mask, state)


def main():
    args = sys.argv[1:]
    model = None
    if BLUE:
        args.remove('--blue')
    if '--model' in args:
        i = args.index('--model')
        model = json.load(open(args[i + 1]))
        del args[i:i + 2]
    rom = open(args[0], 'rb').read()
    print('state  points   map to walls: mean   95%   max    walls to map: mean   95%   max' if model is None else
          'state  places  ball to wall: mean     2%      98%      min      max  over 1')
    with concurrent.futures.ProcessPoolExecutor() as pool:
        results = list(pool.map(touch if model else check, [rom] * STATES, range(STATES), [model] * STATES))
    for lines, _, _ in results:
        print(lines)
    worst_all, pictures = max(r[1] for r in results), [r[2] for r in results]
    # (A piece's thin end cannot stand back from both its sides.)
    bad = worst_all > (THIN if model else LIMIT)
    print('worst %.2f pixels: %s' % (worst_all, 'fail' if bad else 'pass'))
    if len(args) > 1:
        sheet = Image.new('RGB', (sum(p.width for p in pictures[:4]), (len(pictures) + 3) // 4 * pictures[0].height))
        for i, p in enumerate(pictures):
            sheet.paste(p, (i % 4 * p.width, i // 4 * p.height))
        sheet.save(args[1])
    return 1 if bad else 0


def picture(solid, still, mask, state, k=4):
    """Ours in blue under the map in red: violet where both agree."""
    step = FINE // k
    ours = mask[step // 2::step, step // 2::step]
    rom = np.kron(solid, np.ones((k, k), np.uint8))
    moving = np.kron(still, np.ones((k, k), np.uint8))
    rgb = np.full((*ours.shape, 3), 245, np.uint8)
    rgb[(ours == 1) & (rom == 1)] = (118, 110, 150)
    rgb[(ours == 1) & (rom == 0)] = (30, 110, 255)
    rgb[(ours == 0) & (rom == 1)] = (255, 40, 60)
    rgb[moving == 1] = (200, 225, 200)
    image = Image.fromarray(rgb)
    ImageDraw.Draw(image).text((6, 4), 'state %d' % state, (255, 255, 255))
    return image


def filled(segments):
    """What closed loops of segments enclose, by the crossings to the left."""
    out = np.zeros((HEIGHT * FINE, WIDTH * FINE + 1), np.int32)
    for (x0, y0), (x1, y1) in segments:
        if y0 > y1:
            x0, y0, x1, y1 = x1, y1, x0, y0
        for row in range(max(0, math.ceil(y0 - .5)), min(HEIGHT * FINE, math.ceil(y1 - .5))):
            x = x0 + (row + .5 - y0) * (x1 - x0) / (y1 - y0)
            out[row, min(WIDTH * FINE, max(0, math.ceil(x - .5)))] += 1
    return np.cumsum(out, 1)[:, :-1] % 2 == 1


def closed(segments, name, most=.4):
    """The loops with their hair-thin gaps shut (slivers that the modeller
    dropped at sharp corners); one wider than `most` pixels is a hole in the
    model, and an error."""
    ends = {}
    for s in segments:
        for p in map(tuple, s):
            ends[p] = ends.get(p, 0) + 1
    odd = [p for p, n in ends.items() if n % 2]
    out = list(segments)
    while odd:
        a, b = min(((p, q) for i, p in enumerate(odd) for q in odd[i + 1:]), key=lambda e: math.dist(*e))
        if math.dist(a, b) > most * shapes.SCALE:
            raise SystemExit('%s is open at %s: %.2f to the nearest end' % (name, a, math.dist(a, b)))
        out.append((a, b))
        odd.remove(a)
        odd.remove(b)
    return out


def cut_mask(model, state):
    """The model's own walls: what its triangles leave on a plane. Behind a
    thin wall that shuts a way (the lane's gate, Ditto) the map is solid and
    the model open: there the ball never is, and it is filled as the map."""
    def part(name):
        cells = [[((x - shapes.OFFSET[0]) / shapes.SCALE * FINE, (y - shapes.OFFSET[1]) / shapes.SCALE * FINE) for x, y in s]
                 for s in closed(model[name], name)]
        return filled(cells)

    shown = [n for n in model if n.startswith(('guide.', 'diglett.')) or n == 'bumpers']
    if BLUE:
        shown.append('Button')
        mask = ~part('cabinet')
        for name in shown + ['LaneGate'] * state:
            mask |= part(name)
        behind = Image.new('L', (WIDTH * FINE, HEIGHT * FINE), 0)
        if state:
            line = [(x + 1.6, y - 1.6) for x, y in shapes.curve(shapes.LANE_GATE, closed=False)]
            ImageDraw.Draw(behind).polygon([(x * FINE, y * FINE) for x, y in line + LANE_BEHIND], 1)
        return (mask | (np.array(behind) == 1)).astype(np.uint8)
    if not state & 1:
        shown += ['Shutter0', 'Shutter1', 'Shutter2']
    if not state & 2:
        shown.append('Flap')
    if state >= 2:
        shown.append('LaneGate')
    goo = {0: 'GooMiddle', 1: 'GooMiddle', 2: 'GooLarge', 3: None}[state // 2]
    if goo:
        shown.append(goo)
    mask = ~part('cabinet')
    for name in shown:
        mask |= part(name)
    behind = Image.new('L', (WIDTH * FINE, HEIGHT * FINE), 0)
    draw = ImageDraw.Draw(behind)
    if state >= 2:
        line = shapes.curve(shapes.LANE_GATE, closed=False)
        side = [(x + 2.4, y - 1.8) for x, y in line]
        draw.polygon([(x * FINE, y * FINE) for x, y in side + [(136.5, 39.8), (146.6, 49.4), (153.6, 61), (158, 73), (160.5, 86), (160.5, 136), (174, 136), (174, 80), (160, 45), (140, 22), (110, 8), (92, 8)]], 1)
    if goo == 'GooMiddle':
        draw.polygon([(x * FINE, y * FINE) for x, y in [(8, 73), (8, 6), (31, 6), (26, 24), (13, 60)]], 1)
    elif goo:
        draw.polygon([(x * FINE, y * FINE) for x, y in [(8, 90), (8, 6), (42, 6), (42, 32), (24, 50), (12, 80)]], 1)
        line = shapes.curve(shapes.CRESCENT_TOP, closed=False)
        line = [(x + (x - 80) * .03, y + (y - 92) * .04) for x, y in line]
        draw.polygon([(x * FINE, y * FINE) for x, y in line + [(42, 6), (80, 6), (120, 12), (150, 36), (152, 88)]], 1)
    return (mask | (np.array(behind) == 1)).astype(np.uint8)


if __name__ == '__main__':
    sys.exit(main())
