#!/usr/bin/env python3
"""The 3D table of a board, built from its collision maps.

Everything is geometry; the board's background art is only read for
colours (zone colours, softened and reduced to a few, never as texture):

- Playfield: its own texture, the art's large colour zones with clean edges
  (reduced colours, majority filter), darkened near the walls.
- Ramps: a height field every RAMP_CELL pixels over the ramp layer's area
  (where the ramp art is), rising from the entries (CHANGE_LAYER_UP
  triggers of the playfield map) and falling to the exits (CHANGE_LAYER_DOWN
  triggers of the ramp map).
- Walls: the collision walls (gen_walls.py), each segment with its colour
  (the painted wall behind it), height by collision type and base height
  (ramp rails stand on the ramp).

usage: gen_table.py OUT.h NAME REPO_ROOT
"""
from art import bonus_layers, main_bg1, main_layers

# Each board: collision pages of the playfield and of the ramps (stacked
# downwards), visible length, and its art.
# wire_ramps: the ramps are wire rails (no sides down to the playfield).
# mart: the Pokémon Mart's model (centre x, y and radius), whose painted
# picture comes off the cabinet; mart_sign: its sign's box in the art.
# floor_end: the bottom wall's row, below which is outside the table.
# length: rows the table shows, down to a little below the flippers
# (gFieldBoardConfigs' flipperOriginY: 376 main, 144 Dusclops and Kecleon,
# 208 the others).
# The main boards' launcher: Spoink and the ball in its lane (board pixels,
# DrawSpoinkSprite), outside the playfield's fill but shown with it.
LAUNCHER = (231, 376, 252, 416)
# The kickback pockets at the bottom of the main boards' outer lanes (where
# Pikachu stands): the code, not the collision map, takes the ball there, so
# the relief would cover them. Their boxes; the pocket is the art's blues.
KICKBACK_HOLES = [(20, 384, 40, 405), (198, 384, 218, 405)]
POCKET_COLOURS = {(0, 99, 189), (24, 57, 132)}
POCKET_FLOOR = (0, 99, 189)


RAMP_COLOURS = {(255, 165, 8), (16, 90, 8), (24, 189, 24), (214, 255, 214), (41, 222, 33), (8, 156, 16)}
RAMP_WALL_COLOURS = {(16, 90, 8), (24, 189, 24), (41, 222, 33), (8, 156, 16)}


def ramp_drawing(bg3, bg2, bg1, reach=4):
    """The ramps as drawn: the ramp layer's ramp colours, and where they come
    down, their ends painted on the layers below (ramp colours next to the
    ramp layer's, within reach pixels). Per pixel, the colour or None."""
    rows = min(len(bg2), LENGTH)
    out = [[bg2[y][x] if bg2[y][x] in RAMP_COLOURS else None for x in range(256)] for y in range(rows)]
    dist = {(x, y): 0 for y in range(rows) for x in range(256) if out[y][x]}
    queue = deque(dist)
    while queue:
        x, y = queue.popleft()
        for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            if 0 <= nx < 256 and 0 <= ny < rows and (nx, ny) not in dist and dist[(x, y)] < reach:
                c = (bg1[ny][nx] if bg1 else None) or bg3[ny][nx]
                if c in RAMP_COLOURS:
                    dist[(nx, ny)] = dist[(x, y)] + 1
                    out[ny][nx] = c
                    queue.append((nx, ny))
    return out


LANE_COLOURS = {(255, 165, 8), (214, 123, 8), (214, 0, 57)}


def launcher_pocket(launcher, art):
    """The launcher's lane as drawn (its orange floor and red edge, reached
    from its middle) and Spoink's whole box at its bottom: cut out of the
    relief like the kickback pockets, so Spoink fits as it does on the GBA
    (drawn over the lane's edges)."""
    x0, y0, x1, y1 = launcher
    seed = ((x0 + x1) // 2, y0 - 76)
    lane = {seed}
    queue = deque(lane)
    while queue:
        x, y = queue.popleft()
        for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            if (x0 - 16 <= nx <= x1 and y0 - 236 <= ny < y1 and (nx, ny) not in lane
                    and art[ny][nx] in LANE_COLOURS):
                lane.add((nx, ny))
                queue.append((nx, ny))
    # Spoink's box, within the lane's outer edge (the outer wall stays).
    row = [x for x, y in lane if y == y0 - 16]
    right = max(row) if row else x1
    lane |= {(x, y) for y in range(y0, y1) for x in range(x0, right + 1)}
    return sorted(lane)


BUTTON_COLOURS = {(255, 214, 0), (247, 247, 148), (239, 115, 8), (181, 99, 8)}
BUTTON_LIGHT = (255, 214, 0)


def buttons(art):
    """The round lights drawn at the guides' ends: blobs of the lights'
    colours, about round (as wide as tall, filling most of their box) and
    lit (their yellow in them). (x, y, radius) each, board pixels."""
    seen, out = set(), []
    for y in range(min(len(art), LENGTH)):
        for x in range(256):
            if (x, y) in seen or art[y][x] not in BUTTON_COLOURS:
                continue
            stack, cells = [(x, y)], []
            seen.add((x, y))
            while stack:
                cx, cy = stack.pop()
                cells.append((cx, cy))
                for nx, ny in ((cx + 1, cy), (cx - 1, cy), (cx, cy + 1), (cx, cy - 1)):
                    if (0 <= nx < 256 and 0 <= ny < min(len(art), LENGTH) and (nx, ny) not in seen
                            and art[ny][nx] in BUTTON_COLOURS):
                        seen.add((nx, ny))
                        stack.append((nx, ny))
            xs, ys = [c[0] for c in cells], [c[1] for c in cells]
            w, h = max(xs) - min(xs) + 1, max(ys) - min(ys) + 1
            lit = sum(1 for cx, cy in cells if art[cy][cx] == BUTTON_LIGHT)
            if 5 <= w <= 12 and 0.75 <= w / h <= 1.34 and len(cells) >= 0.6 * w * h and lit >= 6:
                out.append((sum(xs) / len(xs) + 0.5, sum(ys) / len(ys) + 0.5, math.sqrt(len(cells) / math.pi)))
    return out


def pockets(holes, art):
    """Each kickback pocket's pixels, from the art's blues in its box."""
    return [[(x, y) for y in range(y0, y1) for x in range(x0, x1) if art[y][x] in POCKET_COLOURS]
            for x0, y0, x1, y1 in holes]

BOARDS = {
    'ruby': dict(floor=['boardtop_normal', 'boardbottom'], ramps=['topramps'], length=472, floor_end=448,
                 launcher=LAUNCHER, kickback_holes=KICKBACK_HOLES, mart=(213, 62, 27), mart_sign=(194, 56, 242, 81),
                 # Where the ball rolls (its footprint, from the map), from here.
                 ball_seed=(128, 300),
                 # The ramps, modelled: strokes along the drawing's centre
                 # line (board pixels), their width, and whether each end
                 # comes down to the floor (else it ends open, up high).
                 ramp_paths=[
                     # Fitted to the ramp art (model_check.py's classes): the
                     # plate on its orange, the rails on its green edges.
                     dict(points=[(86, 64), (76, 68), (52, 79), (33, 97), (23, 120), (21, 143), (24, 167), (31, 190), (43, 210),
                                  (55, 230)],
                          widths=[16, 21, 21, 20, 18, 17, 16, 20, 8, 6], floor=(False, True)),
                     # Right ramp: one lane up from the bottom, forking at the
                     # V into the arm to the top and the Mart's door.
                     dict(points=[(129, 64), (135, 67), (159, 78), (169, 86), (179, 98), (188, 120), (193, 137), (200, 153),
                                  (192, 175), (179, 201), (170, 222)],
                          widths=[15, 20, 19, 20, 19, 17, 19, 29, 25, 25, 20], floor=(False, True)),
                     dict(points=[(222, 108), (218, 120), (214, 134), (208, 147)], widths=[18, 19, 19, 20],
                          floor=(False, False)),
                 ]),
    'sapphire': dict(floor=['boardtop', 'boardbottom'], ramps=['topramp', 'hatchexitramp'], length=472, floor_end=448,
                     launcher=LAUNCHER, kickback_holes=KICKBACK_HOLES, wire_ramps=True, ball_seed=(128, 300)),
    'dusclops': dict(art=('dusclops', 'dusclops_board_bg3_tilemap.bin', 'dusclops_board_bg2_tilemap.bin',
                          'dusclops_board.gbapal', 'dusclops_board_bg_tiles.4bpp'), length=216),
    'kecleon': dict(art=('kecleon', 'kecleon_board_bg3_tilemap.bin', 'kecleon_board_bg2_tilemap.bin',
                         'kecleon_board.gbapal', 'kecleon_board_bg_tiles.4bpp'), length=216),
    'kyogre': dict(art=('kyogre', 'kyogre_board_bg3_tilemap.bin', 'kyogre_board_bg2_tilemap.bin',
                        'kyogre_board.gbapal', 'kyogre_board_bg_tiles.4bpp')),
    'groudon': dict(collision='kyogre',
                    art=('groudon', 'groudon_board_bg3_tilemap.bin', 'groudon_board_bg2_tilemap.bin',
                         'groudon_lava.gbapal', 'groudon_board_bg_tiles.4bpp')),
    'rayquaza': dict(art=('rayquaza', 'rayquaza_board_bg3_tilemap.bin', 'rayquaza_board_bg2_tilemap.bin',
                          'rayquaza_board.gbapal', 'rayquaza_board_bg_tiles.4bpp')),
    'spheal': dict(art=('spheal', 'spheal_board_bgwater_tilemap.bin', 'spheal_board_bg_tilemap.bin',
                        'spheal_board.gbapal', 'spheal_board_bg_tiles.4bpp')),
}
import math
import sys
import os
from collections import deque

from collision import Page, ball_clearance, grid
from gen_walls import RADIUS, wall_segments
from regions import OUTSIDE, PLAYFIELD, STRUCTURE, classify
from shape import contours, distance, sample, simplify

CELL = 8
RAMP_CELL = 2
PLAY_BAND = 8
LENGTH = 472           # rows of the playfield kept (set per board in main)
RAMP_TOP = 32.0        # ramp height, pixels
RAMP_CLEARANCE = 5.0   # over the relief it crosses, pixels
RAMP_SMOOTH = 6        # ramp cells averaged around each one
RAMP_RISE = 36         # ramp cells to reach the top
TRIGGER_UP, TRIGGER_DOWN = 2, 3
COLOURS = 14


def blur_sample(image, x, y, radius):
    r = g = b = n = 0
    for yy in range(max(0, y - radius), min(len(image), y + radius + 1)):
        row = image[yy]
        for xx in range(max(0, x - radius), min(len(row), x + radius + 1)):
            p = row[xx]
            if p is not None:
                r += p[0]
                g += p[1]
                b += p[2]
                n += 1
    return (r // n, g // n, b // n) if n else None


def quantise(colours, count):
    """Median cut: the colours replaced by `count` representative ones."""
    boxes = [list(set(colours))]
    while len(boxes) < count:
        boxes.sort(key=len)
        box = boxes.pop()
        if len(box) < 2:
            boxes.append(box)
            break
        ranges = [max(c[i] for c in box) - min(c[i] for c in box) for i in range(3)]
        axis = ranges.index(max(ranges))
        box.sort(key=lambda c: c[axis])
        boxes += [box[:len(box) // 2], box[len(box) // 2:]]
    centres = []
    for box in boxes:
        centres.append(tuple(sum(c[i] for c in box) // len(box) for i in range(3)))

    def nearest(c):
        return min(centres, key=lambda k: sum((k[i] - c[i]) ** 2 for i in range(3)))
    return {c: nearest(c) for c in set(colours)}


def zones(image, height, count, radius):
    """The image reduced to `count` colours, each pixel then given the colour
    most of its (2 radius + 1)^2 neighbourhood has: large painted zones with
    clean edges, small details gone. Transparent pixels stay None."""
    width = len(image[0])
    pixels = [p for row in image[:height] for p in row if p is not None]
    # The zones' colours: the art's most used exact colours.
    frequency = {}
    for p in pixels:
        frequency[p] = frequency.get(p, 0) + 1
    common = sorted(frequency, key=frequency.get, reverse=True)[:count]
    mapping = {c: min(common, key=lambda k: sum((k[i] - c[i]) ** 2 for i in range(3))) for c in frequency}
    palette = sorted(set(mapping.values()))
    index = {c: i for i, c in enumerate(palette)}
    labels = [[index[mapping[p]] if p is not None else -1 for p in row] for row in image[:height]]
    # Per colour, a summed-area table of its pixels.
    tables = []
    for k in range(len(palette)):
        t = [[0] * (width + 1) for _ in range(height + 1)]
        for y in range(height):
            run = 0
            row, above, out = labels[y], t[y], t[y + 1]
            for x in range(width):
                run += row[x] == k
                out[x + 1] = above[x + 1] + run
        tables.append(t)
    result = [[None] * width for _ in range(height)]
    for y in range(height):
        y0, y1 = max(0, y - radius), min(height, y + radius + 1)
        for x in range(width):
            if labels[y][x] < 0:
                continue
            x0, x1 = max(0, x - radius), min(width, x + radius + 1)
            best, best_k = -1, 0
            for k, t in enumerate(tables):
                n = t[y1][x1] - t[y0][x1] - t[y1][x0] + t[y0][x0]
                if n > best:
                    best, best_k = n, k
            result[y][x] = palette[best_k]
    return result


def wall_distance(rows, height):
    """Pixels from the nearest wall line (collision samples), capped at 8."""
    width = 256
    dist = [[8] * width for _ in range(height)]
    queue = deque()
    for hy in range(min(len(rows), height * 2)):
        for hx, (t, _) in enumerate(rows[hy]):
            if t & 15 and dist[hy // 2][hx // 2]:
                dist[hy // 2][hx // 2] = 0
                queue.append((hx // 2, hy // 2))
    while queue:
        x, y = queue.popleft()
        d = dist[y][x] + 1
        if d >= 8:
            continue
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, ny = x + dx, y + dy
            if 0 <= nx < width and 0 <= ny < height and dist[ny][nx] > d:
                dist[ny][nx] = d
                queue.append((nx, ny))
    return dist


def pixel_kinds(kinds, width):
    """Per pixel, the region (regions.py) of its half-pixel samples: the
    playfield if any is, else a structure if any is, else outside."""
    out = []
    for y in range(LENGTH):
        row = []
        for x in range(256):
            samples = [kinds[(2 * y + dy) * width + 2 * x + dx] for dy in (0, 1) for dx in (0, 1)
                       if (2 * y + dy) * width + 2 * x + dx < len(kinds)]
            row.append(PLAYFIELD if PLAYFIELD in samples else STRUCTURE if STRUCTURE in samples else OUTSIDE)
        out.append(row)
    return out


def painted_shadows(bg3, kind, floor_end):
    """The floor's painted shadows: colours common on the playfield that are
    a darker shade (each channel 0.6-0.92 of another's) of a commoner floor
    colour, mapped to that colour."""
    counts = {}
    for y in range(floor_end):
        for x in range(256):
            c = bg3[y][x]
            if c and kind[y][x] == PLAYFIELD:
                counts[c] = counts.get(c, 0) + 1
    common = [c for c, n in sorted(counts.items(), key=lambda t: -t[1]) if n >= 300]
    shadows = {}
    for dark in common:
        for light in common:
            if counts[light] <= counts[dark] or light == dark:
                continue
            ratios = [d / l for d, l in zip(dark, light) if l > 40]
            if len(ratios) == 3 and all(0.6 <= r <= 0.92 for r in ratios) and max(ratios) - min(ratios) < 0.25:
                shadows[dark] = light
                break
    return shadows


def wall_paint(c):
    """The walls' painted faces and outlines (their blues and navies, their
    white highlights): never floor next to a wall, where the model stands."""
    return c is not None and ((c[2] > c[0] + 40 and c[2] >= c[1] and min(c) < 200) or c == (255, 255, 255))


# Where the original paints a ramp's end on the floor: its colours, joined
# to the ramp's drawing (the launcher's lane, right of LANE_X, keeps its own).
RAMP_PAINT = RAMP_COLOURS | {(214, 123, 8), (181, 99, 8)}
LANE_X = 225
RAMP_REACH = 10
RAMP_SHADING = {(66, 90, 90), (41, 222, 33), (214, 255, 214), (24, 189, 24), (8, 156, 16), (16, 90, 8)}


def ramp_paint(bg3, bg2, bg1):
    """The floor pixels painting the ramps (the model's swept ramps stand
    above): the ramps' drawing and the ramp colours joined to it."""
    drawing = ramp_drawing(bg3, bg2, bg1)
    seen = {(x, y) for y in range(len(drawing)) for x in range(256) if drawing[y][x] and x < LANE_X}
    queue = deque(seen)
    while queue:
        x, y = queue.popleft()
        for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            if (0 <= nx < LANE_X and 0 <= ny < LENGTH and (nx, ny) not in seen and (nx, ny) not in KEEP_PAINT
                    and bg3[ny][nx] in RAMP_PAINT):
                seen.add((nx, ny))
                queue.append((nx, ny))
    painted = {p for p in seen if bg3[p[1]][p[0]] in RAMP_PAINT}
    # Near the ramps' drawing (RAMP_REACH pixels) their ends' shading too
    # (dark grey, the greens of their rails): not joined to the drawing
    # everywhere, it stayed on the floor beside the modelled ramps.
    near = set(seen)
    frontier = list(seen)
    for _ in range(RAMP_REACH):
        nxt = []
        for x, y in frontier:
            for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                if 0 <= nx < LANE_X and 0 <= ny < LENGTH and (nx, ny) not in near:
                    near.add((nx, ny))
                    nxt.append((nx, ny))
        frontier = nxt
    painted |= {(x, y) for x, y in near if (x, y) not in KEEP_PAINT and bg3[y][x] in RAMP_PAINT | RAMP_SHADING}
    return painted


def floor_texture(bg3, rows, kind, live, floor_end, pieces=None, painted_ramps=frozenset(), near_cabinet=frozenset(),
                  clearance=None, ramps_drawn=frozenset()):
    """The table's texture, RGBA5551, 256 x 512 (rows past LENGTH repeat).
    The board's own art everywhere above floor_end, darkened near the walls
    on the playfield (baked ambient occlusion); below, its colour zones,
    dimmed, alpha 0. With live art (main boards: the game redraws lights and
    indicators in its background layer), only the shade, alpha 1, for the
    renderer to multiply the game's live layer by. The floor's painted
    shadows stay (beside a model, model_floor and floor_shadows see to the
    pieces' paint and to them). clearance (ball_clearance): the walls' painted faces the
    ball rolls over (the GBA draws them below the wall's top, where the
    model has none) come off within BALL_EDGE pixels of the wall."""
    painted = zones(bg3, LENGTH, 4, 14)
    dist = wall_distance(rows, LENGTH)
    # The playfield's edge (FLOOR_EDGE pixels next to anything raised) has
    # the walls' painted outlines and shadows: it takes the colour of the
    # playfield just beyond (static: alpha 0 even with live art).
    edge = [[None] * 256 for _ in range(LENGTH)]
    depth = [[None] * 256 for _ in range(LENGTH)]
    queue = deque()
    for y in range(LENGTH):
        for x in range(256):
            if kind[y][x] != PLAYFIELD:
                depth[y][x] = 0
                queue.append((x, y))
    while queue:
        x, y = queue.popleft()
        if depth[y][x] >= FLOOR_EDGE:
            continue
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, ny = x + dx, y + dy
            if 0 <= nx < 256 and 0 <= ny < LENGTH and depth[ny][nx] is None:
                depth[ny][nx] = depth[y][x] + 1
                queue.append((nx, ny))
    # Each edge pixel: the commonest colour of the playfield beyond the edge
    # within EDGE_LOOK pixels (not a shadow), so the strip carries no
    # fragments of the drawing.
    shade_of = painted_shadows(bg3, kind, floor_end)
    for y in range(LENGTH):
        for x in range(256):
            if kind[y][x] != PLAYFIELD or (depth[y][x] is None and (x, y) not in near_cabinet):
                continue
            counts = {}
            for yy in range(max(0, y - EDGE_LOOK), min(LENGTH, y + EDGE_LOOK + 1)):
                for xx in range(max(0, x - EDGE_LOOK), min(256, x + EDGE_LOOK + 1)):
                    c = bg3[yy][xx]
                    if c and kind[yy][xx] == PLAYFIELD and depth[yy][xx] is None and not wall_paint(c):
                        counts[c] = counts.get(c, 0) + 1
            edge[y][x] = max(counts, key=counts.get) if counts else None

    # The walls' painted faces the ball rolls over: the pieces' colours next
    # to the footprint's edge, joined to it (a light's ring near a wall is
    # the floor's drawing and stays).
    # (Not beside a ramp's drawing: the walls there are the ramp's, the
    # floor's drawing runs up to them.)
    by_ramps = {(x + dx, y + dy) for x, y in ramps_drawn for dy in range(-RAMP_SIDE, RAMP_SIDE + 1)
                for dx in range(-RAMP_SIDE, RAMP_SIDE + 1)}
    faces = set()
    if clearance is not None:
        # Anything but the floor's main colours and their painted shadows
        # (a face's outlines and highlights too).
        counts = {}
        for y in range(floor_end):
            for x in range(256):
                if bg3[y][x] and clearance[y * 256 + x] < 0:
                    counts[bg3[y][x]] = counts.get(bg3[y][x], 0) + 1
        main_colours = {c for c, n in counts.items() if n >= 2500}

        def face(c):
            return c is not None and c not in main_colours and c not in shade_of
        candidates = {(x, y) for y in range(floor_end) for x in range(256)
                      if -BALL_EDGE < clearance[y * 256 + x] < BALL_EDGE and (x, y) not in KEEP_PAINT
                      and (x, y) not in by_ramps and face(bg3[y][x])}
        queue = deque(p for p in candidates if clearance[p[1] * 256 + p[0]] > -1.5)
        faces = set(queue)
        while queue:
            x, y = queue.popleft()
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    n = (x + dx, y + dy)
                    if n in candidates and n not in faces:
                        faces.add(n)
                        queue.append(n)

    def around(x, y):
        """A painted face's replacement off the relief's edge: the commonest
        colour of the floor deeper in the ball's area, not paint."""
        for reach in (EDGE_LOOK, 2 * EDGE_LOOK):
            counts = {}
            for yy in range(max(0, y - reach), min(LENGTH, y + reach + 1)):
                for xx in range(max(0, x - reach), min(256, x + reach + 1)):
                    c = bg3[yy][xx]
                    if c and kind[yy][xx] == PLAYFIELD and not wall_paint(c) and clearance[yy * 256 + xx] <= -BALL_EDGE:
                        counts[c] = counts.get(c, 0) + 1
            if counts:
                return max(counts, key=counts.get)
        return None

    # What fills a ramp's paint: one of the floor's own main colours (the
    # playfield's commonest), the one most around it.
    common = {}
    for y in range(floor_end):
        for x in range(256):
            if kind[y][x] == PLAYFIELD and bg3[y][x]:
                common[bg3[y][x]] = common.get(bg3[y][x], 0) + 1
    base = {c for c, n in common.items() if n >= 2500}
    unramped = {}
    for x, y in painted_ramps:
        counts = {}
        for reach in (6, 12, 24):
            for yy in range(max(0, y - reach), min(LENGTH, y + reach + 1)):
                for xx in range(max(0, x - reach), min(256, x + reach + 1)):
                    c = bg3[yy][xx]
                    c = shade_of.get(c, c)
                    if c in base and kind[yy][xx] == PLAYFIELD and (xx, yy) not in painted_ramps:
                        counts[c] = counts.get(c, 0) + 1
            if counts:
                break
        unramped[(x, y)] = max(counts, key=counts.get) if counts else bg3[y][x]
    texture = []
    for y in range(512):
        sy = min(y, LENGTH - 1)
        row = []
        for x in range(256):
            alpha = 0
            if sy < floor_end and kind[sy][x] == PLAYFIELD and (x, sy) in painted_ramps:
                # A ramp's end painted on the floor: the floor around it.
                r, g, b = unramped[(x, sy)]
                shade = 1.0
            elif sy >= floor_end:
                r, g, b = painted[sy][x] or (200, 80, 90)
                shade = 0.78
            elif (x, sy) not in KEEP_PAINT and ((kind[sy][x] == PLAYFIELD and (x, sy) not in by_ramps and (
                    (depth[sy][x] is not None and (
                        pieces is None or bg3[sy][x] in pieces or bg3[sy][x] is None
                        or bg3[sy][x] in RAISED_COLOURS or wall_paint(bg3[sy][x])))
                    or ((x, sy) in near_cabinet and wall_paint(bg3[sy][x]))))
                    or (x, sy) in faces):
                # Only the pieces' own paint is replaced; the floor's drawing
                # near them (lights, shadows) stays.
                r, g, b = edge[sy][x] or (around(x, sy) if clearance else None) or bg3[sy][x] or (200, 80, 90)
                shade = 1.0
            else:
                shade = 1.0 if kind[sy][x] == PLAYFIELD else 1.0
                if live:
                    r = g = b = 255
                    alpha = 1
                else:
                    r, g, b = bg3[sy][x] or painted[sy][x] or (200, 80, 90)
            r, g, b = int(r * shade), int(g * shade), int(b * shade)
            row.append(((r >> 3) << 11) | ((g >> 3) << 6) | ((b >> 3) << 1) | alpha)
        texture.append(row)
    return texture


# The floor beside a modelled table (Switch): the Blender model's footprint
# (its relief heights, <board>_model.h) is not quite the relief's outline the
# floor texture was cut along, and the model stands in for every piece, so
# no pixel of the pieces' 2D drawing may stay next to it. FIELD_MIN: pixels
# a colour covers on the playfield to be one of the floor's own large fields
# (Ruby's felt and sand, Sapphire's amber and cream). FRINGE_REACH: pixels
# from the model where anything but a field's colour is the pieces' paint.
# SHADOW_NEAR: a painted shadow is one touching a piece within this.
FIELD_MIN = 8000
FRINGE_REACH = 2.5
SHADOW_NEAR = 2


def model_footprint(path):
    """The model's footprint from above (rows of booleans), from the relief
    heights its header carries (blender/scene.py), or None without one."""
    import re
    if not os.path.exists(path):
        return None
    text = open(path).read()
    start = text.find('ModelHeights[')
    if start < 0:
        return None
    body = text[text.index('{', start) + 1:text.index('};', start)]
    values = [int(v) for v in re.findall(r'\d+', body)]
    return [[v > 0 for v in values[y * 256:(y + 1) * 256]] for y in range(len(values) // 256)]


def floor_fields(bg3, kind, floor_end):
    """The floor's own colours: its large fields, the colours common enough
    to be its zones (base), and its painted shadows (darker shades of a
    field, each channel 0.6-0.96 of it), mapped to the field."""
    counts = {}
    for y in range(floor_end):
        for x in range(256):
            c = bg3[y][x]
            if c and kind[y][x] == PLAYFIELD:
                counts[c] = counts.get(c, 0) + 1
    fields = {c for c, n in counts.items() if n >= FIELD_MIN}
    base = {c for c, n in counts.items() if n >= 2500}
    shadows = {}
    for dark, n in counts.items():
        if n < 300 or dark in fields:
            continue
        best = None
        for light in fields:
            ratios = [d / l for d, l in zip(dark, light)]
            spread = max(ratios) - min(ratios)
            if all(0.6 <= r <= 0.96 for r in ratios) and spread < 0.25 and (best is None or spread < best[0]):
                best = (spread, light)
        if best:
            shadows[dark] = best[1]
    return fields, base, shadows


def model_floor(texture, bg3, kind, floor_end, footprint, painted_ramps, pieces, wire_ramps=frozenset()):
    """The floor texture beside the model (in place): the pieces' drawing
    comes off wherever the model is or within FRINGE_REACH of it (any colour
    but the fields' and their shadows', joined to more of the pieces' own
    colours up to FLOOR_EDGE), so do wire ramps' rails painted on the floor
    (neutral greys and their white, in patches reaching wire_ramps: pixels
    the model's rails run over), and everything the texture fills (but the
    ramps' paint) takes the colour of the nearest floor that stays, so the
    fill continues the floor's zones under and around the pieces."""
    fields, base, shadows = floor_fields(bg3, kind, floor_end)

    def floor_colour(c):
        return shadows.get(c, c)
    rows = min(floor_end, len(footprint))
    near = distance([footprint[y][x] if y < rows else False for y in range(LENGTH) for x in range(256)], 256, LENGTH)
    static = [[not (texture[y][x] & 1) for x in range(256)] for y in range(LENGTH)]
    queue = deque()
    for y in range(rows):
        for x in range(256):
            if static[y][x] or (x, y) in KEEP_PAINT:
                continue
            c = bg3[y][x]
            if footprint[y][x] or (near[y * 256 + x] <= FRINGE_REACH and floor_colour(c) not in fields):
                static[y][x] = True
                queue.append((x, y))
    # The rails: patches of grey (and the white on them) reaching the ramps.
    def grey(c):
        return c is not None and max(c) - min(c) <= 12

    seen = set()
    for y in range(rows):
        for x in range(256):
            if (x, y) in seen or (x, y) not in wire_ramps or not grey(bg3[y][x]) or bg3[y][x] == (255, 255, 255):
                continue
            patch, todo = [], deque([(x, y)])
            seen.add((x, y))
            while todo:
                px, py = todo.popleft()
                patch.append((px, py))
                for dy in (-1, 0, 1):
                    for dx in (-1, 0, 1):
                        n = (px + dx, py + dy)
                        if 0 <= n[0] < 256 and 0 <= n[1] < rows and n not in seen and grey(bg3[n[1]][n[0]]):
                            seen.add(n)
                            todo.append(n)
            # With their outline: what is not a field's colour next to them.
            ring = {(px + dx, py + dy) for px, py in patch for dy in (-1, 0, 1) for dx in (-1, 0, 1)}
            for px, py in set(patch) | {p for p in ring if p in wire_ramps and 0 <= p[1] < rows
                                        and floor_colour(bg3[p[1]][p[0]]) not in fields}:
                if not static[py][px] and (px, py) not in KEEP_PAINT:
                    static[py][px] = True
                    queue.append((px, py))
    # The pieces' paint joined to that, up to FLOOR_EDGE from the model.
    while queue:
        x, y = queue.popleft()
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, ny = x + dx, y + dy
            if (0 <= nx < 256 and 0 <= ny < rows and not static[ny][nx] and (nx, ny) not in KEEP_PAINT
                    and near[ny * 256 + nx] <= FLOOR_EDGE
                    and (bg3[ny][nx] in (pieces or ()) or bg3[ny][nx] in RAISED_COLOURS or wall_paint(bg3[ny][nx]))):
                static[ny][nx] = True
                queue.append((nx, ny))
    # The nearest floor that stays, its shadows lit (the model casts its
    # own): breadth first, eight ways, then a majority over 5 x 5 so the
    # zones' edges under the pieces run as smooth as the floor's.
    fill = [[None] * 256 for _ in range(LENGTH)]
    queue = deque()
    for y in range(floor_end):
        for x in range(256):
            c = floor_colour(bg3[y][x])
            if not static[y][x] and kind[y][x] == PLAYFIELD and c in base:
                fill[y][x] = c
                queue.append((x, y))
    while queue:
        x, y = queue.popleft()
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                nx, ny = x + dx, y + dy
                if 0 <= nx < 256 and 0 <= ny < floor_end and fill[ny][nx] is None:
                    fill[ny][nx] = fill[y][x]
                    queue.append((nx, ny))
    for y in range(floor_end):
        for x in range(256):
            if not static[y][x] or (x, y) in painted_ramps or fill[y][x] is None:
                continue
            counts = {}
            for yy in range(max(0, y - 2), min(floor_end, y + 3)):
                for xx in range(max(0, x - 2), min(256, x + 3)):
                    c = fill[yy][xx]
                    if c is not None:
                        counts[c] = counts.get(c, 0) + 1
            r, g, b = max(counts, key=lambda c: (counts[c], c == fill[y][x]))
            texture[y][x] = ((r >> 3) << 11) | ((g >> 3) << 6) | ((b >> 3) << 1)
    return shadows


def floor_shadows(texture, bg3, floor_end, shadows, raised):
    """The painted shadows the floor still shows live (a field's darker
    shade, in a patch touching a raised piece within SHADOW_NEAR): per pixel
    an index into the (dark, lit) colour pairs (0: none). The renderer lights
    them while the real shadows are on."""
    pairs = sorted(shadows.items())
    index = {dark: i + 1 for i, (dark, _) in enumerate(pairs)}
    near = distance(raised, 256, LENGTH)
    marks = [[0] * 256 for _ in range(LENGTH)]
    seen = set()
    for y in range(floor_end):
        for x in range(256):
            if (x, y) in seen or not (texture[y][x] & 1) or bg3[y][x] not in index:
                continue
            # The patch of shadow (eight ways, live pixels of any shadow).
            patch, queue = [(x, y)], deque([(x, y)])
            seen.add((x, y))
            while queue:
                px, py = queue.popleft()
                for dy in (-1, 0, 1):
                    for dx in (-1, 0, 1):
                        nx, ny = px + dx, py + dy
                        if (0 <= nx < 256 and 0 <= ny < floor_end and (nx, ny) not in seen
                                and texture[ny][nx] & 1 and bg3[ny][nx] in index):
                            seen.add((nx, ny))
                            patch.append((nx, ny))
                            queue.append((nx, ny))
            if any(near[py * 256 + px] <= SHADOW_NEAR for px, py in patch):
                for px, py in patch:
                    marks[py][px] = index[bg3[py][px]]
    return pairs, marks


def ruby_return_height(x, y):
    """The deck is still six pixels high at the guide ends.
    Its landing runs diagonally from (40, 218) to (58, 205).
    """
    return max(0., min(RAMP_TOP, .56 * (247 - .72 * x - y)))


def ruby_side_lanes(texture, bg3):
    """Continue the sand under the physical walls. The GBA's green outlines
    and offset shadows otherwise make detached strips along both lanes.
    Stations are (row, outer edge, inner edge) in the left half of BG3."""
    stations = [(124, 28, 54), (144, 16, 43), (166, 10, 36),
                (198, 7, 37), (218, 8, 39), (240, 12, 45),
                (258, 17, 51), (276, 24, 55), (290, 37, 61), (300, 50, 67),
                (310, 65, 74), (320, 78, 82), (330, 90, 90)]
    sand = (31 << 11) | (27 << 6) | (21 << 1)  # (255, 222, 173), RGBA5551
    for (y0, a, b), (y1, c, d) in zip(stations, stations[1:]):
        for y in range(y0, y1):
            t = (y - y0) / (y1 - y0)
            outer, inner = a + t * (c - a), b + t * (d - b)
            # Blend both sides of the narrowing tips into the green felt.
            margin = 4 if y >= 295 else 0
            for x in range(round(outer) - margin, round(inner) + margin):
                for col in (x, 239 - x):
                    if (col, y) in KEEP_PAINT and bg3[y][col] not in ((206, 181, 115), (99, 189, 115)):
                        continue
                    # Keep the live EVO / GET letters and their outlines.
                    if y >= 252 and bg3[y][col] in ((8, 173, 0), (181, 0, 66), (66, 90, 90)):
                        continue
                    if margin:
                        weight = max(0, min(1, x + 1 - outer, inner - x))
                        r = round(17 + 14 * weight)
                        b5 = round(18 + 3 * weight)
                        texture[y][col] = (r << 11) | (27 << 6) | (b5 << 1)
                    else:
                        texture[y][col] = sand
    # Carry the sand to the back wall too, without repainting the switches.
    for y in range(80, 155):
        for x in range(16, 222):
            if bg3[y][x] in ((206, 181, 115), (99, 189, 115), (140, 222, 148)) and (
                    (x - 120)**2 + (y - 194)**2 > 102**2):
                texture[y][x] = sand

    # The west guide crosses the return above green felt. Filling its
    # footprint from the nearest lane leaves sand along the blue corner.
    green = (17 << 11) | (27 << 6) | (18 << 1)
    for y in range(148, 204):
        for x in range(44, 55):
            texture[y][x] = green

    # The orange tip beyond the west crossing is printed on the floor.
    # Preserve it between the two separate ends of the blue guide.
    for y in range(188, 235):
        for x in range(23, 59):
            if x + y < 224 or y > 188 + .74 * x or x < 25 + .53 * (y - 200):
                continue
            texture[y][x] = ((31 << 11) | (20 << 6) | (1 << 1)
                             if bg3[y][x] == (255, 165, 8) else green)

    # Clear the painted bevels behind the physical guide at the pond
    # and the duplicate guide below the outside rail. Keep the end of
    # the orange lane on BG3 where it meets the live MART arrow.
    for y in range(168, 216):
        for x in range(152, 187):
            if 261 <= x + y * .5 <= 268 and bg3[y][x] not in ((24, 57, 132), (214, 231, 255)):
                texture[y][x] = green
    orange = (31 << 11) | (20 << 6) | (1 << 1)
    for y in range(215, 249):
        for x in range(154, 191):
            if y < 241 and bg3[y][x] in ((255, 165, 8), (214, 123, 8)):
                # The physical wall already casts the long amber shadow.
                # Preserve the live border and text of MART by replacing
                # only the ramp's two palette colours.
                texture[y][x] = orange
            elif 171 <= x < 188 and y >= 228:
                texture[y][x] = sand if x + y * .5 >= 299 else green
    # The right edge of the runway narrows into the tip of MART. Blend
    # its outermost pixel into the felt instead of ending on a tile edge.
    for y in range(228, 241):
        edge = 178 - .96 * (y - 228)
        for x in range(166, 179):
            if texture[y][x] in (green, orange):
                t = max(0, min(1, edge - x))
                texture[y][x] = (round(17 + 14 * t) << 11) | (round(27 - 7 * t) << 6) | (round(18 - 17 * t) << 1)


def ramp_art(bg2, heights, rows):
    """The ramps' own art (BG2) as their texture, RGBA5551, over the ramp
    cells and a cell around them; transparent elsewhere and where the art
    is (wire ramps show the playfield through). 8 rows when no ramps."""
    if not any(h for row in heights for h in row):
        return [[0] * 256 for _ in range(8)]
    texture = []
    for y in range(rows):
        row = []
        for x in range(256):
            cx, cy = x // RAMP_CELL, y // RAMP_CELL
            near = any(0 <= cy + dy < len(heights) and 0 <= cx + dx < len(heights[0]) and heights[cy + dy][cx + dx]
                       for dy in (-1, 0, 1) for dx in (-1, 0, 1))
            p = bg2[y][x] if y < len(bg2) and near else None
            row.append(((p[0] >> 3) << 11) | ((p[1] >> 3) << 6) | ((p[2] >> 3) << 1) | 1 if p else 0)
        texture.append(row)
    return texture


# Heights of the relief (pixels): the walls painted around the playfield and
# the structures, and the cabinet further out.
WALL_HEIGHT, CABINET_HEIGHT = 16, 24
FLOOR_EDGE = 10
# The walls' painted faces next to the ball: how far from the wall they reach.
BALL_EDGE = 8
RAMP_SIDE = 4
CABINET_PAINT = 18
EDGE_LOOK = 6


# Distance codes in the shape texture: 128 at an outline, SHAPE_SCALE per
# pixel (inside positive).
SHAPE_SCALE = 16
# Cells within this many pixels of an outline get the surfaces on both sides
# (the alpha test cuts them on the outline).
SHAPE_MARGIN = 1.5


# How far from the physical outline the drawing may move it (pixels).
ART_REACH = 4
CLOSE = 2.0


def piece_colours(raised, art, floor_end):
    """The colours the drawing paints its raised pieces with: those found
    mostly inside them (well inside vs well outside the physical outline)."""
    inside, outside = {}, {}
    for y in range(floor_end):
        for x in range(256):
            c = art[y][x]
            d = raised[y * 256 + x]
            if c is None:
                continue
            if d > 2:
                inside[c] = inside.get(c, 0) + 1
            elif d < -6:
                # Well away from any piece: the floor's own colours.
                outside[c] = outside.get(c, 0) + 1
    return {c for c, n in inside.items() if n >= 20 and n > 1.5 * outside.get(c, 0)}


def fit_to_art(raised, art, floor_end, covered=None):
    """The raised parts' outline moved to their drawing's silhouette: within
    ART_REACH of the physical outline a pixel is raised when the drawing
    paints a piece colour there. The new outline's signed distance, softened
    so it runs smooth between pixels."""
    pieces = piece_colours(raised, art, floor_end)
    # Painted shadows (the ramps' over the guides) hide the pieces' real
    # edge: there the outline stays physical.
    shadows = set(painted_shadows(art, [[PLAYFIELD] * 256 for _ in range(LENGTH)], floor_end))
    mask = []
    for y in range(LENGTH):
        for x in range(256):
            d = raised[y * 256 + x]
            c = art[y][x] if y < floor_end else None
            if y >= floor_end or abs(d) > ART_REACH or c is None or c in shadows \
                    or (covered and covered[y][x] is not None):
                mask.append(d > 0)
            else:
                # Raised only next to a piece (d > -2): specks of piece colour
                # on the floor (lights) stay floor.
                mask.append(c in pieces and d > -2.5)
    # Closed (thin highlights painted on a piece are part of it).
    near = distance(mask, 256, LENGTH)
    grown = [d_ <= CLOSE for d_ in near]
    back = distance(grown, 256, LENGTH)
    far = distance([not g for g in grown], 256, LENGTH)
    mask = [g and f > CLOSE for g, f in zip(grown, far)]
    # Only parts that stand physically (lights painted near none are floor).
    seen = bytearray(256 * LENGTH)
    for start in range(256 * LENGTH):
        if not mask[start] or seen[start]:
            continue
        seen[start] = 1
        members, queue, real = [], deque([start]), False
        while queue:
            i = queue.popleft()
            members.append(i)
            real = real or raised[i] > 0
            x, y = i % 256, i // 256
            for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                if 0 <= nx < 256 and 0 <= ny < LENGTH and mask[ny * 256 + nx] and not seen[ny * 256 + nx]:
                    seen[ny * 256 + nx] = 1
                    queue.append(ny * 256 + nx)
        if not real:
            for i in members:
                mask[i] = False
    inside = distance([not m for m in mask], 256, LENGTH)
    outside = distance(mask, 256, LENGTH)
    signed = [(i - 0.5) if m else -(o - 0.5) for m, i, o in zip(mask, inside, outside)]
    soft = _box3(signed)
    return [40.0 if i // 256 >= floor_end else max(-10.0, min(40.0, v)) for i, v in enumerate(soft)]


SPECK = 16
# fit_to_art_exact's raised colours, for the scene (walls' painted faces)
# and the floor's edge (their paint left on the floor is replaced).
RAISED_COLOURS = []
# Floor pixels whose drawing stays even next to the relief (the pockets).
KEEP_PAINT = set()
ART_EXACT_REACH = 6


def fit_to_art_exact(raised, art, floor_end, covered=None):
    """The raised parts as drawn, pixel for pixel: a colour is a raised
    one when most of its pixels stand on the physical relief (the walls'
    paint, the guides' tops and painted sides), floor otherwise (the
    playfield, its shades and lanes). Specks of raised colour away from the
    physical relief (lights) stay floor, and small holes in a piece (its
    highlights) are part of it. Under the ramps, and past floor_end, the
    physical outline stays. A signed distance (pixels, inside positive)."""
    counts = {}
    for y in range(floor_end):
        for x in range(256):
            c = art[y][x]
            if c is not None and not (covered and covered[y][x] is not None):
                t = counts.setdefault(c, [0, 0])
                t[raised[y * 256 + x] > 0] += 1
    raised_colours = {c for c, (f, r) in counts.items() if r >= f}
    RAISED_COLOURS[:] = sorted(raised_colours)
    mask = []
    for y in range(LENGTH):
        for x in range(256):
            c = art[y][x] if y < floor_end else None
            d = raised[y * 256 + x]
            # The drawing decides near the physical outline; away from it
            # the physics does (the same colours paint floor details).
            if c is None or (covered and covered[y][x] is not None) or abs(d) > ART_EXACT_REACH:
                mask.append(d > 0)
            else:
                mask.append(c in raised_colours)

    def components(value):
        seen = bytearray(256 * LENGTH)
        for start in range(256 * LENGTH):
            if mask[start] != value or seen[start]:
                continue
            seen[start] = 1
            members, queue = [], deque([start])
            while queue:
                i = queue.popleft()
                members.append(i)
                x, y = i % 256, i // 256
                for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                    j = ny * 256 + nx
                    if 0 <= nx < 256 and 0 <= ny < LENGTH and mask[j] == value and not seen[j]:
                        seen[j] = 1
                        queue.append(j)
            yield members

    for members in list(components(True)):
        if len(members) < SPECK * 8 and not any(raised[i] > 0 for i in members):
            for i in members:
                mask[i] = False
    for members in list(components(False)):
        if len(members) < SPECK:
            for i in members:
                mask[i] = True
    inside = distance([not m for m in mask], 256, LENGTH)
    outside = distance(mask, 256, LENGTH)
    signed = [(i - 0.5) if m else -(o - 0.5) for m, i, o in zip(mask, inside, outside)]
    return [40.0 if i // 256 >= floor_end else max(-10.0, min(40.0, v)) for i, v in enumerate(signed)]


def _box3(field):
    out = [0.0] * len(field)
    for y in range(LENGTH):
        for x in range(256):
            total = n = 0
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    yy, xx = y + dy, x + dx
                    if 0 <= yy < LENGTH and 0 <= xx < 256:
                        total += field[yy * 256 + xx]
                        n += 1
            out[y * 256 + x] = total / n
    return out


def relief_shape(play, width, height, regions, floor_end, art=None, covered=None):
    """The relief's two levels as signed distances per pixel (pixels, inside
    positive), both from the outline the ball's radius ends at: the pieces
    standing free in the table (guides, slingshots, posts), and the
    cabinet (everything raised joined to the board's edge: the outer walls
    and what hangs off them, one piece). Rows from floor_end are cabinet."""
    dist = distance(play, width, height)
    radius = RADIUS / 2
    raised = []
    for y in range(LENGTH):
        for x in range(256):
            cells = [dist[(2 * y + dy) * width + 2 * x + dx] for dy in (0, 1) for dx in (0, 1)
                     if 2 * y + dy < height]
            d = sum(cells) / len(cells) / 2 if cells else 99
            raised.append(40.0 if y >= floor_end else max(-10.0, min(40.0, d - radius)))
    if art is not None:
        # Only for its colour vote (RAISED_COLOURS: the walls' paint the
        # floor's edge replaces): the relief stands where the ball meets it.
        fit_to_art_exact(raised, art, floor_end, covered)
    # The raised pieces joined to the board's edge are the cabinet.
    outer = bytearray(256 * LENGTH)
    queue = deque()
    for y in range(LENGTH):
        for x in range(256):
            if (x in (0, 255) or y in (0, LENGTH - 1)) and raised[y * 256 + x] > 0:
                outer[y * 256 + x] = 1
                queue.append((x, y))
    while queue:
        x, y = queue.popleft()
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, ny = x + dx, y + dy
            if 0 <= nx < 256 and 0 <= ny < LENGTH and not outer[ny * 256 + nx] and raised[ny * 256 + nx] > 0:
                outer[ny * 256 + nx] = 1
                queue.append((nx, ny))
    # Each level's field: the distance over its own pieces and the floor,
    # below zero over the other level's pieces (no outline there).
    walls = [-10.0 if outer[i] else d for i, d in enumerate(raised)]
    cabinet = [d if outer[i] or d <= 0 else -10.0 for i, d in enumerate(raised)]
    return walls, cabinet


def shape_faces(field, level, art):
    """The vertical faces along a level's outline: segments (x0, y0, x1, y1
    in 1/16 pixels, normal towards the lower side * 127, bottom and top, and
    the colour of the art behind it: its most common one a few pixels in)."""
    lo, hi = 0, WALL_HEIGHT if level == 1 else CABINET_HEIGHT
    faces = []
    for line in contours(field, 256, LENGTH, 0.0):
        points = simplify(line, 0.08)
        start = len(faces)
        for (x0, y0), (x1, y1) in zip(points, points[1:]):
            dx, dy = x1 - x0, y1 - y0
            length = math.hypot(dx, dy)
            if length < 0.05:
                continue
            nx, ny = dy / length, -dx / length
            mx, my = (x0 + x1) / 2, (y0 + y1) / 2
            if sample(field, 256, LENGTH, mx + nx * 0.5, my + ny * 0.5) > \
                    sample(field, 256, LENGTH, mx - nx * 0.5, my - ny * 0.5):
                nx, ny = -nx, -ny
            behind = []
            for k in range(2, 7):
                px, py = int(mx - nx * k), int(my - ny * k)
                if 0 <= px < 256 and 0 <= py < LENGTH and art[py][px] is not None:
                    behind.append(art[py][px])
            colour = max(set(behind), key=behind.count) if behind else (200, 200, 200)
            faces.append((round(x0 * 16), round(y0 * 16), round(x1 * 16), round(y1 * 16),
                          round(nx * 127), round(ny * 127), lo, hi, *colour))
        # The colour eased along the outline (no patches between segments),
        # and each end's normal shared with the next segment's (smooth
        # shading on curves; corners sharper than 50 degrees stay sharp).
        run = faces[start:]
        for i in range(len(run)):
            near = run[max(0, i - 12):i + 13]
            mean = tuple(sum(f[8 + c] for f in near) // len(near) for c in range(3))
            ends = []
            for j in (i - 1, i + 1):
                n = (run[i][4], run[i][5])
                if 0 <= j < len(run) and run[j][4] * n[0] + run[j][5] * n[1] > 127 * 127 * 0.64:
                    sx, sy = n[0] + run[j][4], n[1] + run[j][5]
                    k = math.hypot(sx, sy) or 1
                    n = (round(sx / k * 127), round(sy / k * 127))
                ends.append(n)
            faces[start + i] = run[i][:4] + ends[0] + ends[1] + run[i][6:8] + mean
    return faces


def ramp_shape(bg2, heights, rows, channel=None):
    """The ramps' outline, smooth: their art's coverage near the ramp cells,
    blurred, as codes 0-255 (above 128: ramp) per pixel for the renderer's
    alpha test, and the faces along it: segments (x0, y0, x1, y1 in 1/16
    pixels, normal outwards * 127, ramp height at each end, then the plate's
    colour and the rail's, the art's main colour near there and its edge's)."""
    columns, cell_rows = len(heights[0]), len(heights)

    def ramp_cell(cx, cy):
        return 0 <= cx < columns and 0 <= cy < cell_rows and heights[cy][cx] > 0

    mask = [0.0] * (256 * rows)
    for y in range(min(rows, LENGTH)):
        for x in range(256):
            cx, cy = x // RAMP_CELL, y // RAMP_CELL
            near = any(ramp_cell(cx + dx, cy + dy) for dy in (-1, 0, 1) for dx in (-1, 0, 1))
            if near and bg2[y][x] is not None and ramp_cell(cx, cy):
                mask[y * 256 + x] = 1.0
    if channel is not None:
        # The channel's own distance: the outline where the rails are, and
        # only where the ramp stands off the floor (its exits are floor).
        for y in range(rows):
            for x in range(256):
                f = channel[y * 256 + x] if y < LENGTH else -10.0
                cx, cy = x // RAMP_CELL, y // RAMP_CELL
                raised = ramp_cell(cx, cy) and heights[cy][cx] >= 2
                mask[y * 256 + x] = max(0.0, min(1.0, 0.5 + f / 4)) if raised else 0.0
    kernel = [1, 4, 6, 4, 1]
    for _ in range(0 if channel is not None else 2):
        tmp = [0.0] * (256 * rows)
        for y in range(rows):
            for x in range(256):
                tmp[y * 256 + x] = sum(kernel[k] * mask[y * 256 + min(255, max(0, x + k - 2))] for k in range(5)) / 16
        for y in range(rows):
            for x in range(256):
                mask[y * 256 + x] = sum(kernel[k] * tmp[min(rows - 1, max(0, y + k - 2)) * 256 + x]
                                        for k in range(5)) / 16
    if not any(any(r) for r in heights):
        return [0] * (256 * rows), []

    def height_at(x, y):
        # Bilinear over the cells' corners as the renderer makes them.
        cx, cy = x / RAMP_CELL, y / RAMP_CELL
        best = 0
        for dy in (-1, 0, 1):
            for dx in (-1, 0, 1):
                if ramp_cell(int(cx) + dx, int(cy) + dy):
                    best = max(best, heights[int(cy) + dy][int(cx) + dx])
        return best

    def art(x, y):
        x, y = min(255, max(0, int(x))), min(LENGTH - 1, max(0, int(y)))
        return bg2[y][x]

    faces = []
    for line in contours(mask, 256, rows, 0.5):
        points = simplify(line, 0.08)
        for (x0, y0), (x1, y1) in zip(points, points[1:]):
            dx, dy = x1 - x0, y1 - y0
            length = math.hypot(dx, dy)
            if length < 0.05:
                continue
            nx, ny = dy / length, -dx / length
            mx, my = (x0 + x1) / 2, (y0 + y1) / 2
            if sample(mask, 256, rows, mx + nx * 0.5, my + ny * 0.5) > sample(mask, 256, rows, mx - nx * 0.5,
                                                                              my - ny * 0.5):
                nx, ny = -nx, -ny
            h0, h1 = height_at(x0 - nx * 1.5, y0 - ny * 1.5), height_at(x1 - nx * 1.5, y1 - ny * 1.5)
            if not h0 and not h1:
                continue
            edge = art(mx - nx * 1, my - ny * 1) or art(mx - nx * 2, my - ny * 2) or (200, 200, 200)
            inner = [art(mx - nx * k, my - ny * k) for k in range(3, 9)]
            inner = [c for c in inner if c is not None]
            plate = max(set(inner), key=inner.count) if inner else edge
            plate = tuple(v * 3 // 4 for v in plate)
            faces.append((round(x0 * 16), round(y0 * 16), round(x1 * 16), round(y1 * 16), round(nx * 127),
                          round(ny * 127), h0, h1, *plate, *edge))
    return [max(0, min(255, round(v * 255))) for v in mask], faces


def clean_raised(art, walls):
    """The raised parts' own colours only: the ball's outline lies outside
    the painted objects, so the edge of a raised part covers some painted
    floor. There, and where no colour is, a raised pixel takes the colour of
    the nearest pixel of that part that is not the floor's (the floor's
    colours: those covering a twentieth or more of the playfield away from
    any wall)."""
    counts = {}
    for y in range(LENGTH):
        for x in range(256):
            if walls[y * 256 + x] < -6 and art[y][x]:
                counts[art[y][x]] = counts.get(art[y][x], 0) + 1
    total = sum(counts.values()) or 1
    floor_colours = {c for c, n in counts.items() if n >= total * 0.05}
    raised = [[walls[y * 256 + x] > -1.5 for x in range(256)] for y in range(LENGTH)]
    # Only the strip along the outline is painted floor; deeper in, every
    # colour is the part's own.
    edge = [[-1.5 < walls[y * 256 + x] < 5 for x in range(256)] for y in range(LENGTH)]
    queue = deque()
    filled = [[None] * 256 for _ in range(LENGTH)]
    for y in range(LENGTH):
        for x in range(256):
            if raised[y][x] and art[y][x] and (art[y][x] not in floor_colours or not edge[y][x]):
                filled[y][x] = art[y][x]
                queue.append((x, y))
    while queue:
        x, y = queue.popleft()
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            nx, ny = x + dx, y + dy
            if 0 <= nx < 256 and 0 <= ny < LENGTH and raised[ny][nx] and filled[ny][nx] is None:
                filled[ny][nx] = filled[y][x]
                queue.append((nx, ny))
    for y in range(LENGTH):
        for x in range(256):
            if edge[y][x] and filled[y][x] and (art[y][x] is None or art[y][x] in floor_colours):
                art[y][x] = filled[y][x]


# The cabinet's top is plain this far in from its outline: there the GBA
# paints its wall tops as lines, which perspective turns into staircases.
CABINET_PLAIN = 14


def plain_edge(art, cabinet):
    """The cabinet's own colour (its most common) along its outline."""
    counts = {}
    for i, d in enumerate(cabinet):
        y, x = divmod(i, 256)
        if d > 0 and art[y][x]:
            counts[art[y][x]] = counts.get(art[y][x], 0) + 1
    if not counts:
        return
    colour = max(counts, key=counts.get)
    for i, d in enumerate(cabinet):
        y, x = divmod(i, 256)
        if -1.5 < d < CABINET_PLAIN:
            art[y][x] = colour


RAMP_PLAIN = 4


def plain_ramp_edge(art, mask):
    """The ramps' own main colour along their outline (RAMP_PLAIN pixels in
    from where the ramp mask falls under half), where the art paints rails."""
    depth = [None] * (256 * LENGTH)
    queue = deque()
    for i in range(256 * LENGTH):
        if mask[i] < 128:
            depth[i] = 0
            queue.append(i)
    while queue:
        i = queue.popleft()
        if depth[i] >= RAMP_PLAIN:
            continue
        x, y = i % 256, i // 256
        for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            if 0 <= nx < 256 and 0 <= ny < LENGTH and depth[ny * 256 + nx] is None:
                depth[ny * 256 + nx] = depth[i] + 1
                queue.append(ny * 256 + nx)
    counts = {}
    for i in range(256 * LENGTH):
        c = art[i // 256][i % 256]
        if mask[i] >= 128 and c:
            counts[tuple(c)] = counts.get(tuple(c), 0) + 1
    if not counts:
        return
    main = max(counts, key=counts.get)
    for i in range(256 * LENGTH):
        if mask[i] >= 128 and depth[i] is not None and depth[i] > 0:
            art[i // 256][i % 256] = main


def plain_under(art, cabinet, ramp_mask):
    """The cabinet's own colour under (and a little around) the ramps."""
    counts = {}
    for i, d in enumerate(cabinet):
        y, x = divmod(i, 256)
        if d > 0 and art[y][x]:
            counts[tuple(art[y][x])] = counts.get(tuple(art[y][x]), 0) + 1
    colour = max(counts, key=counts.get)
    near = [False] * (256 * LENGTH)
    for i in range(256 * LENGTH):
        if ramp_mask[i] > 64:
            y, x = divmod(i, 256)
            for dy in range(-4, 5):
                for dx in range(-4, 5):
                    if 0 <= y + dy < LENGTH and 0 <= x + dx < 256:
                        near[(y + dy) * 256 + x + dx] = True
    for i, d in enumerate(cabinet):
        if d > 0 and near[i]:
            art[i // 256][i % 256] = colour


def plain_disc(art, cabinet, cx, cy, radius):
    """The cabinet's own colour over a disc (and the Mart's shadow side)."""
    counts = {}
    for i, d in enumerate(cabinet):
        y, x = divmod(i, 256)
        if d > 0 and art[y][x]:
            counts[tuple(art[y][x])] = counts.get(tuple(art[y][x]), 0) + 1
    colour = max(counts, key=counts.get)
    # The picture's box: the shop and its sign reach the board's edge.
    for y in range(max(0, cy - radius - 14), min(LENGTH, cy + radius + 24)):
        for x in range(max(0, cx - radius - 14), 256):
            if cabinet[y * 256 + x] > 0:
                art[y][x] = colour


def is_guide_blue(c):
    return c is not None and c[2] > 120 and c[2] > c[0] + 60 and c[2] >= c[1]


def plain_guides(art, raised):
    """The raised pixels of the guides' blues (and the whites and pale
    blues painted on them, next to those blues) in the most common of those
    blues, in place."""
    counts = {}
    for y in range(LENGTH):
        for x in range(256):
            c = art[y][x]
            if raised[y * 256 + x] > 0 and is_guide_blue(c):
                counts[c] = counts.get(c, 0) + 1
    if not counts:
        return
    # The guides' own blue, not their painted dark faces.
    bright = {c: n for c, n in counts.items() if max(c) >= 150}
    blue = max(bright or counts, key=(bright or counts).get)
    guide = [[raised[y * 256 + x] > 0 and is_guide_blue(art[y][x]) for x in range(256)] for y in range(LENGTH)]
    for y in range(LENGTH):
        for x in range(256):
            c = art[y][x]
            if raised[y * 256 + x] <= 0 or c is None:
                continue
            pale = min(c) > 180
            near = any(guide[yy][xx] for yy in range(max(0, y - 2), min(LENGTH, y + 3))
                       for xx in range(max(0, x - 2), min(256, x + 3)))
            if guide[y][x] or (pale and near):
                art[y][x] = blue


# The cabinet's rows from the top kept as drawn (the logo, the title).
CABINET_ART_ROWS = 45
# The guides joined to the cabinet, as scene.py's GUIDE_TOP.
CABINET_GUIDE = (72, 148, 242)
CABINET_RIM = 4.0


def plain_cabinet(art, cabinet):
    """The cabinet's top as a 3D table has it: its pink, its white trims,
    the guides' blue, and the logo rows at the top as drawn; the faces,
    outlines and shades the GBA paints in pseudo-3D become pink."""
    counts = {}
    for y in range(LENGTH):
        for x in range(256):
            if cabinet[y * 256 + x] > 0 and art[y][x]:
                counts[art[y][x]] = counts.get(art[y][x], 0) + 1
    if not counts:
        return
    pink = max(counts, key=counts.get)
    # Blue on the cabinet is a guide only where it is thick: the thin blue
    # bands along its edges are the walls' faces the GBA paints there (the
    # model has those faces upright).
    blue = [[cabinet[y * 256 + x] > 0 and is_guide_blue(art[y][x]) for x in range(256)] for y in range(LENGTH)]
    core = [[blue[y][x] and all(blue[yy][xx] for yy in range(y - 2, y + 3) for xx in range(x - 2, x + 3)
                                if 0 <= yy < LENGTH and 0 <= xx < 256) for x in range(256)] for y in range(LENGTH)]
    thick = [[blue[y][x] and any(core[yy][xx] for yy in range(max(0, y - 2), min(LENGTH, y + 3))
                                 for xx in range(max(0, x - 2), min(256, x + 3))) for x in range(256)]
             for y in range(LENGTH)]
    for y in range(CABINET_ART_ROWS, LENGTH):
        for x in range(256):
            c = art[y][x]
            if cabinet[y * 256 + x] > 0 and thick[y][x]:
                # A guide joined to the cabinet: one flat blue (no painted
                # navy faces nor highlights).
                art[y][x] = CABINET_GUIDE
            elif cabinet[y * 256 + x] > 0 and c == (255, 255, 255) and any(
                    thick[yy][xx] for yy in range(max(0, y - 2), min(LENGTH, y + 3))
                    for xx in range(max(0, x - 2), min(256, x + 3))):
                art[y][x] = CABINET_GUIDE
            elif cabinet[y * 256 + x] > 0 and c and c != (255, 255, 255):
                art[y][x] = pink
            # The white highlights the GBA paints along the top's inner edge
            # (its pseudo-3D rim) too: only the trim line, away from the
            # edge, stays (one white line).
            elif 0 < cabinet[y * 256 + x] <= CABINET_RIM and c == (255, 255, 255) and x not in (0, 255):
                art[y][x] = pink


def write_scene(path, bg3, bg2, bg1, walls, cabinet, ramp_mask, heights, floor_end, mart=None, mart_sign=None,
                ramp_paths=None, holes=None, texture=None, clearance=None, channel=None):
    """What blender/scene.py models a board from, as JSON: the relief's two
    signed distance fields and the ramps' coverage (per pixel), the ramps'
    height per cell, and the art reduced to its main colours (per pixel,
    the playfield's and the ramps' layers)."""
    import json
    bg3_raw = bg3
    # The playfield layer with the layer over it (BG1, the tops of guides
    # and walls) where that one is drawn.
    if bg1 is not None:
        bg3 = [[b if b is not None else a for a, b in zip(r3, r1)] for r3, r1 in zip(bg3, bg1)] + bg3[len(bg1):]
    sign = None
    if mart_sign:
        x0, y0, x1, y1 = mart_sign
        sign = {'box': list(mart_sign), 'size': [x1 - x0, y1 - y0],
                'pixels': [list(bg3[y][x]) if bg3[y][x] else None for y in range(y0, y1) for x in range(x0, x1)]}
    floor = zones(bg3, LENGTH, 16, 1)
    ramps = zones(bg2, LENGTH, 8, 1)
    raised = [max(a, b) for a, b in zip(walls, cabinet)]
    clean_raised(floor, raised)
    plain_edge(floor, cabinet)
    # The ramps' painted rails along their edge: the model has real ones.
    ramp_full = [list(row) for row in bg2[:LENGTH]]
    plain_ramp_edge(ramps, ramp_mask)
    plain_ramp_edge(ramp_full, ramp_mask)
    # The full-colour art too, cleaned alike, for the HD textures.
    # The relief now stands where its drawing is (fit_to_art_exact): the
    # cabinet's top wears it as drawn, trims included; the guides joined to
    # it are plain plastic in their dominant blue (their painted sides and
    # highlights would streak a 3D top).
    floor_full = [list(row) for row in bg3[:LENGTH]]
    plain_guides(floor_full, raised)
    plain_cabinet(floor_full, cabinet)
    if mart:
        # The Mart is a model: its painted picture comes off the cabinet.
        for art in (floor, floor_full):
            plain_disc(art, cabinet, *mart)
    # Under the ramps the cabinet's art paints their lanes: plain there.
    for art in (floor, floor_full):
        plain_under(art, cabinet, ramp_mask)
    # The cabinet's own colour: the most common one where it stands.
    counts = {}
    for y in range(LENGTH):
        for x in range(256):
            if cabinet[y * 256 + x] > 0 and floor[y][x]:
                counts[floor[y][x]] = counts.get(floor[y][x], 0) + 1
    json.dump({
        'length': LENGTH, 'floor_end': floor_end, 'ramp_cell': RAMP_CELL,
        'walls': [round(v, 2) for v in walls], 'cabinet': [round(v, 2) for v in cabinet],
        'ramp_mask': ramp_mask[:256 * LENGTH], 'ramp_heights': heights,
        'floor_art': [list(p) if p else None for row in floor for p in row],
        'ramp_art': [list(p) if p else None for row in ramps for p in row],
        'floor_full': [list(p) if p else None for row in floor_full for p in row],
        'ramp_full': [list(p) if p else None for row in ramp_full for p in row],
        'wall_height': WALL_HEIGHT, 'cabinet_height': CABINET_HEIGHT,
        'backdrop': list(max(counts, key=counts.get)) if counts else [200, 60, 90],
        'mart': list(mart) if mart else None,
        'ramp_paths': ramp_paths,
        'pockets': [[list(p) for p in hole] for hole in holes or []],
        'raised_colours': [list(c) for c in RAISED_COLOURS],
        'buttons': [list(b) for b in buttons(bg3)] if bg1 is not None else [],
        # The kickback pockets' floor colour (the launcher's lane keeps its art).
        'pocket_colours': [list(POCKET_FLOOR) for _ in KICKBACK_HOLES] + [None] * (len(holes or []) - len(KICKBACK_HOLES))
                          if holes else [],
        # The ramps as drawn (ramp_paths only give their heights).
        'ramp_drawing': ([list(p) if p else None for row in ramp_drawing(bg3_raw, bg2, bg1) for p in row]
                         if ramp_paths else None),
        'sign': sign,
        # Per pixel, the signed distance to the ball's footprint's edge
        # (collision.ball_clearance; negative where the ball rolls).
        'ball_clearance': clearance,
        # Per pixel, how far inside the ramp layer's channel (ramp_channel,
        # restricted to the ramps; positive within its walls).
        'ramp_channel': [round(c, 2) for c in channel] if channel else None,
        'floor_original': [list(p) if p else None for row in bg3[:LENGTH] for p in row],
        'ramp_original': [list(p) if p else None for row in bg2[:LENGTH] for p in row],
        # The floor as the 3DS shows it (floor_texture: the live layer where
        # its alpha is set, its own colour where not), for the previews.
        'floor_shown': [list(bg3_raw[y][x] or (0, 0, 0)) if v & 1 else
                        [(v >> 11 & 31) * 255 // 31, (v >> 6 & 31) * 255 // 31, (v >> 1 & 31) * 255 // 31]
                        for y, row in enumerate(texture[:LENGTH]) for x, v in enumerate(row)] if texture else None,
    }, open(path, 'w'))


def coverage(walls, cabinet):
    """Per pixel, which surfaces the renderer lays (bit 0 the floor, bit 1
    the walls' top, bit 2 the cabinet's top), with a margin around each
    outline for the alpha test to cut."""
    out = []
    for i in range(256 * LENGTH):
        w, c = walls[i], cabinet[i]
        bits = 0
        if w < SHAPE_MARGIN:
            bits |= 1
        if w > -SHAPE_MARGIN and c < SHAPE_MARGIN:
            bits |= 2
        if c > -SHAPE_MARGIN:
            bits |= 4
        out.append(bits)
    return out


def ramp_channel(ramp_rows):
    """The ramps as the ramp layer's collision map has them: per pixel, how
    far inside a ramp's floor it is (pixels; the ball's centre's region on
    that layer, grown by its radius, so the outline is where the rails
    stop the ball). The region is the layer's free samples enclosed by its
    walls (the rest of the layer is walled off)."""
    height, width = min(len(ramp_rows), 2 * LENGTH), len(ramp_rows[0])
    label = [0] * (width * height)
    channel = [False] * (width * height)
    count = 0
    for start in range(width * height):
        if label[start] or ramp_rows[start // width][start % width][0] & 15:
            continue
        count += 1
        label[start] = count
        queue, members, border = deque([start]), [], False
        while queue:
            i = queue.popleft()
            members.append(i)
            x, y = i % width, i // width
            if x in (0, width - 1) or y in (0, height - 1):
                border = True
            for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                if 0 <= nx < width and 0 <= ny < height:
                    j = ny * width + nx
                    if not label[j] and not ramp_rows[ny][nx][0] & 15:
                        label[j] = count
                        queue.append(j)
        if not border:
            for i in members:
                channel[i] = True
    dist = distance(channel, width, height)
    radius = RADIUS / 2
    field = []
    for y in range(LENGTH):
        for x in range(256):
            cells = [dist[(2 * y + dy) * width + 2 * x + dx] for dy in (0, 1) for dx in (0, 1)
                     if 2 * y + dy < height]
            d = sum(cells) / len(cells) / 2 if cells else 99
            field.append(max(-10.0, min(10.0, radius - d)))
    return field


def restrict_channel(channel, bg2, mart):
    """The ramp layer's channel only where a ramp is drawn (its art, a few
    pixels around) or where it runs into the Mart: elsewhere the ball rolls
    on that layer at the floor's level (lanes painted on the playfield)."""
    near = [False] * (256 * LENGTH)
    for y in range(LENGTH):
        for x in range(256):
            if bg2[y][x] is not None:
                for dy in range(-3, 4):
                    for dx in range(-3, 4):
                        if 0 <= y + dy < LENGTH and 0 <= x + dx < 256:
                            near[(y + dy) * 256 + x + dx] = True
    for i in range(256 * LENGTH):
        y, x = divmod(i, 256)
        in_mart = mart and math.hypot(x - mart[0], y - mart[1]) < mart[2] + 24
        if not near[i] and not in_mart:
            channel[i] = min(channel[i], -10.0)


def ramp_field(bg2, floor_rows, ramp_rows, channel=None, floor_lane=None, under=None):
    """Height per ramp cell (0: no ramp) and its colour."""
    columns, rows = 256 // RAMP_CELL, LENGTH // RAMP_CELL
    bg2 = zones(bg2, LENGTH, 6, 3) + bg2[LENGTH:]
    mask = [[False] * columns for _ in range(rows)]
    colour = [[None] * columns for _ in range(rows)]
    for cy in range(rows):
        for cx in range(columns):
            pixels = [bg2[cy * RAMP_CELL + y][cx * RAMP_CELL + x]
                      for y in range(RAMP_CELL) for x in range(RAMP_CELL)]
            solid = [p for p in pixels if p is not None]
            if channel is not None:
                inside = sum(channel[(cy * RAMP_CELL + y) * 256 + cx * RAMP_CELL + x]
                             for y in range(RAMP_CELL) for x in range(RAMP_CELL)) > 0
                if inside:
                    mask[cy][cx] = True
                    colour[cy][cx] = tuple(sum(p[i] for p in solid) // len(solid) for i in range(3)) \
                        if solid else (200, 200, 200)
            elif len(solid) * 2 >= len(pixels):
                mask[cy][cx] = True
                colour[cy][cx] = tuple(sum(p[i] for p in solid) // len(solid) for i in range(3))

    def seeds(rows_, trigger):
        found = set()
        for hy, row in enumerate(rows_):
            if hy // 2 >= LENGTH:
                break
            for hx, (t, _) in enumerate(row):
                if t >> 4 == trigger:
                    cx, cy = hx // 2 // RAMP_CELL, hy // 2 // RAMP_CELL
                    # The trigger line may sit just off the ramp's art.
                    for dy in (-1, 0, 1):
                        for dx in (-1, 0, 1):
                            x, y = cx + dx, cy + dy
                            if 0 <= x < columns and 0 <= y < rows and mask[y][x]:
                                found.add((x, y))
        return found

    def distance(starts):
        dist = [[None] * columns for _ in range(rows)]
        queue = deque()
        for x, y in starts:
            dist[y][x] = 0
            queue.append((x, y))
        while queue:
            x, y = queue.popleft()
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                nx, ny = x + dx, y + dy
                if 0 <= nx < columns and 0 <= ny < rows and mask[ny][nx] and dist[ny][nx] is None:
                    dist[ny][nx] = dist[y][x] + 1
                    queue.append((nx, ny))
        return dist

    def need(cx, cy):
        """A ramp passes RAMP_CLEARANCE over the highest relief under its
        cell and the cells around it (guides, the cabinet)."""
        best = 0.0
        for y in range(max(0, (cy - 1) * RAMP_CELL), min(LENGTH, (cy + 2) * RAMP_CELL)):
            for x in range(max(0, (cx - 1) * RAMP_CELL), min(256, (cx + 2) * RAMP_CELL)):
                best = max(best, under[y * 256 + x])
        return best + RAMP_CLEARANCE if best > 0 else 0.0

    entries = distance(seeds(floor_rows, TRIGGER_UP))
    ends = seeds(ramp_rows, TRIGGER_DOWN)
    if floor_lane is not None:
        # Ramp cells next to the floor-level lane the layer continues as.
        for cy in range(rows):
            for cx in range(columns):
                if not mask[cy][cx]:
                    continue
                for y in range(max(0, (cy - 1) * RAMP_CELL), min(LENGTH, (cy + 2) * RAMP_CELL)):
                    if any(floor_lane[y * 256 + x] for x in range(max(0, (cx - 1) * RAMP_CELL),
                                                                    min(256, (cx + 2) * RAMP_CELL))):
                        ends.add((cx, cy))
                        break
    exits = distance(ends)
    raw = [[0.0] * columns for _ in range(rows)]
    for y in range(rows):
        for x in range(columns):
            if not mask[y][x]:
                continue
            rise = 1.0
            for dist in (entries, exits):
                if dist[y][x] is not None:
                    rise = min(rise, (dist[y][x] + 1) / RAMP_RISE)
            # Eased, so the slope meets the floor and the top smoothly.
            raw[y][x] = RAMP_TOP * (3 * rise * rise - 2 * rise * rise * rise)
            if under is not None:
                raw[y][x] = max(raw[y][x], need(x, y))
    # Smoothed inside the ramps.
    height = [[0] * columns for _ in range(rows)]
    for y in range(rows):
        for x in range(columns):
            if not mask[y][x]:
                continue
            total = n = 0
            for dy in range(-RAMP_SMOOTH, RAMP_SMOOTH + 1):
                for dx in range(-RAMP_SMOOTH, RAMP_SMOOTH + 1):
                    yy, xx = y + dy, x + dx
                    if 0 <= yy < rows and 0 <= xx < columns and mask[yy][xx]:
                        total += raw[yy][xx]
                        n += 1
            height[y][x] = max(1, round(total / n), math.ceil(need(x, y)) if under is not None else 0)
    return height, colour


def path_line(points, step=1.0):
    """A smooth curve through a ramp path's points (Catmull-Rom), every ~step
    pixels, and each sample's distance along it."""
    pts = [points[0]] + [tuple(p) for p in points] + [points[-1]]
    line = []
    for i in range(1, len(pts) - 2):
        p0, p1, p2, p3 = pts[i - 1], pts[i], pts[i + 1], pts[i + 2]
        n = max(1, int(math.hypot(p2[0] - p1[0], p2[1] - p1[1]) / step))
        for k in range(n):
            t = k / n
            line.append(tuple(0.5 * (2 * p1[j] + (-p0[j] + p2[j]) * t + (2 * p0[j] - 5 * p1[j] + 4 * p2[j] - p3[j]) * t * t
                                     + (-p0[j] + 3 * p1[j] - 3 * p2[j] + p3[j]) * t * t * t) for j in range(2)))
    line.append(tuple(points[-1]))
    along = [0.0]
    for a, b in zip(line, line[1:]):
        along.append(along[-1] + math.hypot(b[0] - a[0], b[1] - a[1]))
    return line, along


def ramp_profiles(heights, paths, under):
    """The ramp cells' heights along each ramp path: from each end on the
    floor one straight slope (the same angle all the way down) up to
    RAMP_TOP, level on top; the slope as gentle as RAMP_RISE allows but
    steep enough to pass RAMP_CLEARANCE over every guide under its middle
    (the cabinet's walls it runs beside are not crossed). Each cell takes
    the height of the path sample nearest it."""
    rows, columns = len(heights), len(heights[0])
    rise_len = RAMP_RISE * RAMP_CELL
    samples = []
    for path in paths:
        line, along = path_line(path['points'])
        total = along[-1]
        need = []
        for x, y in line:
            best = 0.0
            r = 2
            for yy in range(max(0, int(y) - r), min(LENGTH, int(y) + r + 1)):
                for xx in range(max(0, int(x) - r), min(256, int(x) + r + 1)):
                    if under[yy * 256 + xx] < CABINET_HEIGHT:
                        best = max(best, under[yy * 256 + xx])
            need.append(best + RAMP_CLEARANCE if best > 0 else 0.0)
        profile = [RAMP_TOP] * len(line)
        for low, first in ((path['floor'][0], True), (path['floor'][1], False)):
            if not low:
                continue
            dist = [s_ if first else total - s_ for s_ in along]
            slope = RAMP_TOP / rise_len
            for d, n in zip(dist, need):
                if n > 0 and d > 0:
                    slope = max(slope, n / d)
            profile = [min(p, slope * d) for p, d in zip(profile, dist)]
        samples += [(x, y, h) for (x, y), h in zip(line, profile)]
    out = [list(r) for r in heights]
    for cy in range(rows):
        for cx in range(columns):
            if not heights[cy][cx]:
                continue
            x, y = (cx + 0.5) * RAMP_CELL, (cy + 0.5) * RAMP_CELL
            best = min(samples, key=lambda q: (q[0] - x) ** 2 + (q[1] - y) ** 2)
            out[cy][cx] = max(1, round(best[2]))
    return out


def launcher_lane(rows, play, width, height, launcher):
    """The launcher's lane (where the ball waits on Spoink and goes up) joined
    to the ball's region: a one-way gate closes it, so the playfield's fill
    doesn't reach it and the relief would stand over it. The lane is the
    free samples between its walls, from Spoink's top up to where they meet,
    reached from the middle of its box."""
    x0, y0, x1, y1 = launcher
    seed = (x0 + x1, 2 * (y0 - 76))
    top, bottom = 2 * (y0 - 246), 2 * (y0 + 4)
    lane = {seed}
    queue = deque(lane)
    while queue:
        x, y = queue.popleft()
        for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            if (2 * (x0 - 41) <= nx < width and top <= ny <= bottom and ny < height and (nx, ny) not in lane
                    and not rows[ny][nx][0] & 15):
                lane.add((nx, ny))
                queue.append((nx, ny))
    # Below its walls' end, down to Spoink: the lane's width straight on.
    last = max(y for _, y in lane)
    xs = [x for x, y in lane if y == last]
    for y in range(last + 1, bottom + 1):
        for x in range(min(xs), max(xs) + 1):
            lane.add((x, y))
    out = list(play)
    for x, y in lane:
        out[y * width + x] = True
    return out


def play_extent(rows, band, launcher=None):
    """Per band of rows, the x range (pixels) the ball's centre can reach on
    the playfield above the flippers (None: none, or open to the board's
    sides). A 4-connected fill of the free samples from above the drain."""
    height, width = min(len(rows), 2 * (LENGTH - 28)), len(rows[0])
    sx, sy = width // 2, 2 * (LENGTH - 48)
    while rows[sy][sx][0] & 15:
        sy -= 1
    seen = bytearray(width * height)
    seen[sy * width + sx] = 1
    queue = deque([(sx, sy)])
    while queue:
        x, y = queue.popleft()
        for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            if 0 <= nx < width and 0 <= ny < height and not seen[ny * width + nx] and not rows[ny][nx][0] & 15:
                seen[ny * width + nx] = 1
                queue.append((nx, ny))
    out = []
    for b in range(LENGTH // band):
        xs = [x for y in range(2 * b * band, min(2 * (b + 1) * band, height)) for x in range(width) if seen[y * width + x]]
        if xs and max(xs) - min(xs) < 2 * 240:
            out.append((min(xs) // 2, (max(xs) + 1) // 2))
        else:
            out.append(None)
        if launcher and out[-1] and launcher[1] < (b + 1) * band and launcher[3] > b * band:
            out[-1] = (min(out[-1][0], launcher[0]), max(out[-1][1], launcher[2]))
    return out


def wall_colour(image, x, y, nx, ny):
    """The painted wall behind a wall segment (away from the ball), as a
    plastic colour: half way to white, never dark."""
    px, py = round(x - nx * 3), round(y - ny * 3)
    c = blur_sample(image, max(0, min(255, px)), max(0, min(511, py)), 1) or (230, 230, 230)
    c = tuple((v + 255) // 2 for v in c)
    return c


def main():
    global LENGTH
    out, name, root = sys.argv[1:4]
    board = BOARDS[name]
    collision = f'{root}/data/board_data/collision/{board.get("collision", name)}'
    if 'art' in board:
        LENGTH = board.get('length', 256)
        floor_rows = grid([Page(collision, 'board')])
        ramp_rows = None
        bg3 = bonus_layers(root, *board['art'])
        bg3 += [[None] * 256 for _ in range(512 - len(bg3))]
        bg2 = [[None] * 256 for _ in range(512)]
    else:
        LENGTH = board['length']
        floor_rows = grid([Page(collision, p) for p in board['floor']])
        ramp_rows = grid([Page(collision, p) for p in board['ramps']])
        bg3, bg2 = main_layers(root, name)

    kinds, _, width, half_rows, play = classify(floor_rows, LENGTH, (256, 2 * (LENGTH - 48)))
    if board.get('launcher'):
        play = launcher_lane(floor_rows, play, width, half_rows, board['launcher'])
    regions = pixel_kinds(kinds, width)
    floor_end = board.get('floor_end', LENGTH)
    drawn = None
    if 'art' not in board:
        top_layer = main_bg1(root, name)
        drawn = [[b if b is not None else a for a, b in zip(r3, r1)] for r3, r1 in zip(bg3, top_layer)]
    # (Under the ramps the drawing shows the ramps: the outline stays physical.
    # The ramp layer also draws some guides: only its ramp colours count.)
    covered = None
    if 'art' not in board:
        ramp_colours = RAMP_COLOURS
        covered = [[c if c in ramp_colours else None for c in row] for row in bg2]
        drawn = [[b if b is not None and b not in ramp_colours else a for a, b in zip(rd, r2)]
                 for rd, r2 in zip(drawn, bg2)] + drawn[len(bg2):]
    walls_d, cabinet_d = relief_shape(play, width, half_rows, regions, floor_end, drawn, covered)
    # The pockets are floor; the relief's smoothed outline stays inside them
    # (their pixels less a ring), the model cuts their exact shape.
    holes = pockets(board.get('kickback_holes', []), drawn or bg3)
    if board.get('launcher'):
        holes.append(launcher_pocket(board['launcher'], drawn or bg3))
    KEEP_PAINT.update(p for hole in holes for p in hole)
    if name in ('ruby', 'sapphire'):
        # The seven rollovers are drawn on live BG3. Wall cleanup used
        # to erase their navy rings and the white switches below them.
        upper = (118, 138, 160) if name == 'ruby' else (88, 109, 130)
        for cx, cy in [(x, 109) for x in upper] + [(x, 348) for x in (33, 57, 183, 207)]:
            KEEP_PAINT.update((x, y) for y in range(cy-6, cy+6)
                              for x in range(cx-6, cx+6))
            KEEP_PAINT.update((x, y) for y in range(cy+6, cy+16)
                              for x in range(cx-4, cx+4))
    if name == 'ruby':
        # The MART arrow touches the ramp's amber shadow. Its brown
        # fill and charcoal outline belong to the live indicator.
        KEEP_PAINT.update((x, y) for y in range(229, 249) for x in range(144, 167)
                          if bg3[y][x] in ((181, 99, 8), (66, 90, 90)))
        # The navy outline of the central display passes behind the
        # blue arch. It is printed on the floor, beyond the guide.
        KEEP_PAINT.update((x, y) for y in range(125, 201) for x in range(119, 174)
                          if bg3[y][x] == (24, 57, 132) and not top_layer[y][x])
        # Isolated lane switches on the sand-coloured paths.
        for cx, cy in ((37, 132), (67, 129), (64, 192), (31, 248), (210, 248)):
            KEEP_PAINT.update((x, y) for y in range(cy-6, cy+6)
                              for x in range(cx-4, cx+4))
    for hole in holes:
        inside = set(hole)
        for x, y in hole:
            if all(n in inside for n in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1))):
                walls_d[y * 256 + x] = min(walls_d[y * 256 + x], -1.0)
                cabinet_d[y * 256 + x] = min(cabinet_d[y * 256 + x], -1.0)
    # The floor ends where the relief's outline is (its pixels partly under
    # the relief count as raised).
    surface = [[PLAYFIELD if max(walls_d[y * 256 + x], cabinet_d[y * 256 + x]) <= 0.25 else OUTSIDE
                for x in range(256)] for y in range(LENGTH)]
    for x, y in (p for hole in holes for p in hole):
        surface[y][x] = PLAYFIELD
    pieces = None
    if drawn is not None:
        pieces = piece_colours([max(a, b) for a, b in zip(walls_d, cabinet_d)], drawn, floor_end)
    painted_ramps = ramp_paint(bg3, bg2, main_bg1(root, name)) if board.get('ramp_paths') else frozenset()
    # The cabinet's inner walls are painted on the GBA as wide bands (its
    # pseudo-3D faces) reaching past where the ball meets them: their paint
    # comes off the floor up to CABINET_PAINT pixels from the cabinet.
    near_cabinet = set()
    frontier = [(i % 256, i // 256) for i in range(256 * LENGTH) if cabinet_d[i] > 0]
    seen_ = set(frontier)
    for _ in range(CABINET_PAINT):
        nxt = []
        for x, y in frontier:
            for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                if 0 <= nx < 256 and 0 <= ny < LENGTH and (nx, ny) not in seen_:
                    seen_.add((nx, ny))
                    near_cabinet.add((nx, ny))
                    nxt.append((nx, ny))
        frontier = nxt
    clearance = ball_clearance(floor_rows, board['ball_seed'], LENGTH) if board.get('ball_seed') else None
    texture = floor_texture(bg3, floor_rows, surface, 'art' not in board, floor_end, pieces, painted_ramps,
                            near_cabinet, clearance,
                            {(x, y) for y in range(min(len(bg2), LENGTH)) for x in range(256) if bg2[y][x] in RAMP_COLOURS})
    ramps = None
    if ramp_rows is not None:
        channel = ramp_channel(ramp_rows)
        whole = list(channel)
        restrict_channel(channel, bg2, board.get('mart'))
        # Where the ramp layer runs on at the floor's level: the ramps come
        # down to it there.
        floor_lane = [w > 0 and c <= 0 for w, c in zip(whole, channel)]
        # The relief's height under each pixel, for the ramps to clear.
        under = [CABINET_HEIGHT if c > -1 else WALL_HEIGHT if w > -1 else 0.0 for w, c in zip(walls_d, cabinet_d)]
        ramps = ramp_field(bg2, floor_rows, ramp_rows, channel, floor_lane, under)[0], channel, under
    # With the table's model built (Switch): the floor beside it.
    footprint = model_footprint(os.path.join(os.path.dirname(out), f'{name}_model.h')) if 'art' not in board else None
    shadows = {}
    if footprint is not None:
        wire = set()
        if board.get('wire_ramps') and ramps:
            # Where the rails run: the ramps' cells and one around them.
            for cy, row in enumerate(ramps[0]):
                for cx, h in enumerate(row):
                    if h:
                        wire.update((x, y) for y in range((cy - 1) * RAMP_CELL, (cy + 2) * RAMP_CELL)
                                    for x in range((cx - 1) * RAMP_CELL, (cx + 2) * RAMP_CELL))
        shadows = model_floor(texture, bg3, surface, floor_end, footprint, painted_ramps, pieces, wire)
    if name == 'ruby':
        ruby_side_lanes(texture, bg3)
    if name == 'sapphire':
        # The nearest-colour wall fill copies slices of EVO and GET out
        # towards the cabinet. Restore the printed sand and live arrows,
        # stopping at the first pixel of their brown keyline on each row.
        for y in range(240, 310):
            for side in (-1, 1):
                for x in (range(8, 70) if side < 0 else range(224, 169, -1)):
                    c = bg3[y][x]
                    if c == (99, 82, 66):
                        break
                    if c in ((255, 173, 115), (255, 222, 173), (239, 140, 82), (239, 198, 156)):
                        texture[y][x] = 0xffff
                    elif 254 <= y < 306:
                        texture[y][x] = (31 << 11) | (21 << 6) | (14 << 1)
        for cx in (30, 210):
            for y in range(242, 254):
                for x in range(cx-5, cx+5):
                    texture[y][x] = 0xffff
    shadow_pairs, shadow_marks = [], None
    if footprint is not None:
        drawn_ramps = {(x, y) for y in range(min(len(bg2), LENGTH)) for x in range(256) if bg2[y][x] in RAMP_COLOURS}
        raised = [max(walls_d[y * 256 + x], cabinet_d[y * 256 + x]) > 0 or (x, y) in drawn_ramps
                  or (y < len(footprint) and footprint[y][x]) for y in range(LENGTH) for x in range(256)]
        shadow_pairs, shadow_marks = floor_shadows(texture, bg3, floor_end, shadows, raised)
    cover = coverage(walls_d, cabinet_d)
    faces = shape_faces(walls_d, 1, bg3) + shape_faces(cabinet_d, 2, bg3)
    if ramp_rows is not None:
        heights, channel, under = ramps
        if board.get('ramp_paths'):
            heights = ramp_profiles(heights, board['ramp_paths'], under)
            if name == 'ruby':
                # Render heights only. The return descends through the gap
                # between the guides, before the painted tip. Account for
                # the nine-cell maximum used when positioning the ball.
                for cy, row in enumerate(heights):
                    y = (cy + .5) * RAMP_CELL
                    if y < 140:
                        continue
                    for cx in range(68 // RAMP_CELL):
                        x = (cx + .5) * RAMP_CELL
                        if not row[cx]:
                            continue
                        # The disconnected strip on the guide side is
                        # outside the ramp, at playfield level.
                        if x >= 49 and 182 <= y < 198:
                            row[cx] = 1
                            continue
                        h = ruby_return_height(x + RAMP_CELL, y + RAMP_CELL)
                        row[cx] = max(1, min(row[cx], round(h)))
    else:
        rows_ = LENGTH // RAMP_CELL
        heights = [[0] * (256 // RAMP_CELL) for _ in range(rows_)]
        channel = None
    ramp_texture = ramp_art(bg2, heights, len(texture))
    # The ramps' outline is their drawing's silhouette (clean curves); the
    # physics decided where ramps stand and how high.
    ramp_mask, ramp_faces = ramp_shape(bg2, heights, len(ramp_texture))
    if len(sys.argv) > 4:
        # The scene's data for the modelled table (blender/scene.py).
        if ramp_rows is None:
            ramp_mask = [0] * (256 * LENGTH)
        write_scene(sys.argv[4], bg3, bg2, main_bg1(root, name) if 'art' not in board else None, walls_d, cabinet_d, ramp_mask, heights, floor_end,
                    board.get('mart'), board.get('mart_sign'), board.get('ramp_paths'), holes, texture, clearance, channel)
    painted = zones(bg3, LENGTH, 10, 2) + bg3[LENGTH:]
    def ramp_height(x, y, reach=1):
        cx, cy = int(x) // RAMP_CELL, int(y) // RAMP_CELL
        best = 0
        for dy in range(-reach, reach + 1):
            for dx in range(-reach, reach + 1):
                if 0 <= cy + dy < len(heights) and 0 <= cx + dx < len(heights[0]):
                    best = max(best, heights[cy + dy][cx + dx])
        return best

    def ramp_near(x, y, reach):
        cx, cy, r = int(x) // RAMP_CELL, int(y) // RAMP_CELL, reach // RAMP_CELL
        return any(0 <= cy + dy < len(heights) and 0 <= cx + dx < len(heights[0]) and heights[cy + dy][cx + dx]
                   for dy in range(-r, r + 1) for dx in range(-r, r + 1))

    walls = []
    for layer, rows in (('floor', floor_rows), ('ramps', ramp_rows)):
        if rows is None:
            continue
        for x0, y0, x1, y1, nx, ny, kind in wall_segments(rows, with_type=True):
            mx, my = (x0 + x1) / 4, (y0 + y1) / 4
            if my >= LENGTH + 8:
                continue
            # The ramp layer's map also walls off where no ramp is: only its
            # walls along a ramp are rails.
            if layer == 'ramps' and not ramp_near(mx, my, 6):
                continue
            c = wall_colour(painted if layer == 'floor' else bg2, mx, my, nx / 127, ny / 127)
            if layer == 'floor':
                # The relief stands where the floor's walls are.
                continue
            elif board.get('wire_ramps'):
                # Wire ramps: a rail along the ramp, at its height.
                base, height = max(0, ramp_height(mx, my, 3) - 1), 5
            else:
                # Solid ramps: their sides are part of the ramp (the
                # renderer drops them to the floor).
                continue
            walls.append((x0, y0, x1, y1, nx, ny, base, height, *c))

    extent = play_extent(floor_rows, PLAY_BAND, board.get('launcher'))

    # The cabinet around the table: the most common colour outside it.
    counts = {}
    for y in range(LENGTH):
        for x in range(256):
            if y >= floor_end:
                counts[texture[y][x]] = counts.get(texture[y][x], 0) + 1
    t = max(counts, key=counts.get) if counts else 0
    backdrop = (((t >> 11) & 31) << 3) << 16 | (((t >> 6) & 31) << 3) << 8 | (((t >> 1) & 31) << 3)

    prefix = f'k{name.capitalize()}'
    lines = [f'/* Generated by 3ds_port/tools/board/gen_table.py for {name}. */',
             f'#define {prefix.upper()[1:]}_CELL {CELL}',
             f'#define {prefix.upper()[1:]}_RAMP_CELL {RAMP_CELL}',
             f'#define {prefix.upper()[1:]}_LENGTH {LENGTH}',
             f'#define {prefix.upper()[1:]}_TEXTURE_ROWS {len(texture)}',
             f'#define {prefix.upper()[1:]}_LIVE_ART {int("art" not in board)}',
             f'#define {prefix.upper()[1:]}_BACKDROP 0x{backdrop:06X}',
             f'/* The playfield texture, RGBA5551, 256 x {len(texture)}, rows top to bottom. */',
             f'static const unsigned short {prefix}FloorTexture[{len(texture)} * 256] = {{']
    for row in texture:
        lines.append('    ' + ', '.join(str(v) for v in row) + ',')
    lines.append('};')
    # The floor's painted shadows (floor_shadows), for a renderer that asks
    # for them (TABLE_FLOOR_SHADOWS): none without the model.
    lines.append('#ifdef TABLE_FLOOR_SHADOWS')
    lines.append('/* The floor\'s painted shadows: their colour pairs (dark, lit; RGB), and per')
    lines.append(f' * pixel, rows top to bottom, 1 + the pair it shows (0: none). */')
    lines.append(f'#define {prefix.upper()[1:]}_FLOOR_SHADOW_PAIRS {len(shadow_pairs)}')
    lines.append(f'static const unsigned char {prefix}FloorShadowPairs[][6] = {{'
                 + ', '.join('{%d, %d, %d, %d, %d, %d}' % (*d, *l) for d, l in shadow_pairs or [((0,) * 3, (0,) * 3)])
                 + '};')
    if shadow_marks is None:
        lines.append(f'static const unsigned char {prefix}FloorShadows[1] = {{0}};')
    else:
        lines.append(f'static const unsigned char {prefix}FloorShadows[{LENGTH} * 256] = {{')
        for row in shadow_marks:
            lines.append('    ' + ','.join(str(v) for v in row) + ',')
        lines.append('};')
    lines.append('#endif')
    lines.append(f'/* Ramp height per {RAMP_CELL} px cell (0: no ramp). */')
    lines.append(f'static const unsigned char {prefix}RampHeight[{len(heights)}][{len(heights[0])}] = {{')
    for row in heights:
        lines.append('    {' + ', '.join(str(h) for h in row) + '},')
    lines.append('};')
    lines.append(f'#define {prefix.upper()[1:]}_RAMP_TEXTURE_ROWS {len(ramp_texture)}')
    lines.append(f'/* The ramps\' art, RGBA5551, 256 x {len(ramp_texture)} (0: see-through). */')
    lines.append(f'static const unsigned short {prefix}RampTexture[{len(ramp_texture)} * 256] = {{')
    for row in ramp_texture:
        lines.append('    ' + ', '.join(str(v) for v in row) + ',')
    lines.append('};')
    def code(d):
        return max(1, min(255, round(128 + d * SHAPE_SCALE)))
    lines.append(f'/* The relief\'s outlines: per pixel, signed distance codes (128 + {SHAPE_SCALE} per')
    lines.append(' * pixel, inside above) to the walls\' and the cabinet\'s, and which surfaces')
    lines.append(' * cover it (bit 0 floor, 1 walls\' top, 2 cabinet\'s top). */')
    lines.append(f'static const unsigned char {prefix}Shape[{LENGTH} * 256][3] = {{')
    for y in range(LENGTH):
        lines.append('    ' + ','.join('{%d,%d,%d}' % (code(walls_d[y * 256 + x]), code(cabinet_d[y * 256 + x]),
                                                         cover[y * 256 + x]) for x in range(256)) + ',')
    lines.append('};')
    lines.append(f'#define {prefix.upper()[1:]}_WALL_HEIGHT {WALL_HEIGHT}')
    lines.append(f'#define {prefix.upper()[1:]}_CABINET_HEIGHT {CABINET_HEIGHT}')
    lines.append('/* The relief\'s faces: x0, y0, x1, y1 (1/16 pixels), normals towards the')
    lines.append(' * lower side * 127 at each end, bottom and top (pixels), colour. */')
    lines.append(f'static const short {prefix}Faces[][13] = {{')
    lines += ['    {' + ', '.join(str(v) for v in f) + '},' for f in faces or [(0,) * 13]]
    lines.append('};')
    lines.append('/* The ramps\' smooth outline: coverage per pixel of the ramp texture\'s rows')
    lines.append(' * (above 128: ramp), and the faces along it: x0, y0, x1, y1 (1/16 pixels),')
    lines.append(' * normal outwards * 127, ramp height at each end, plate and rail colours. */')
    lines.append(f'static const unsigned char {prefix}RampMask[{len(ramp_mask)}] = {{')
    for y in range(0, len(ramp_mask), 256):
        lines.append('    ' + ','.join(str(v) for v in ramp_mask[y:y + 256]) + ',')
    lines.append('};')
    lines.append(f'static const short {prefix}RampFaces[][14] = {{')
    lines += ['    {' + ', '.join(str(v) for v in f) + '},' for f in ramp_faces or [(0,) * 14]]
    lines.append('};')
    lines.append(f'/* Per {PLAY_BAND} rows, the x range the ball reaches (pixels; 0, 0: none). */')
    lines.append(f'#define {prefix.upper()[1:]}_PLAY_BAND {PLAY_BAND}')
    lines.append(f'static const unsigned char {prefix}PlayExtent[][2] = {{'
                 + ', '.join('{%d, %d}' % (e or (0, 0)) for e in extent) + '};')
    lines.append('/* Walls: x0, y0, x1, y1 (half-pixels), normal to the ball (x, y)*127,')
    lines.append(' * base and height (pixels), colour. */')
    lines.append(f'static const short {prefix}Walls[][11] = {{')
    lines += ['    {%d, %d, %d, %d, %d, %d, %d, %d, %d, %d, %d},' % w for w in walls or [(0,) * 11]]
    lines.append('};')
    open(out, 'w').write('\n'.join(lines) + '\n')
    print(f'{name}: {len(walls)} walls, ramp cells {sum(1 for r in heights for h in r if h)}')


if __name__ == '__main__':
    main()
