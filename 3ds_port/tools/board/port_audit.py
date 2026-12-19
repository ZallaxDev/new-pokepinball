#!/usr/bin/env python3
"""The 3D table against the original board, from straight above: the floor's
texture, the model's geometry and the game's collision map.

Run with a Python that has numpy (Blender's: model.sh's BLENDER_PY).

1. Floor: where the port shows floor (no model triangle), its colour (the
   game's live layer where the floor texture's alpha is set, the texture's
   own colour elsewhere) against the GBA's picture (BG1 over BG2 over BG3):
   - structure: the GBA draws a guide, wall or ramp (BG1/BG2) there;
   - recoloured: the port changed the floor's art (static paint);
   - leftover paint: the GBA's painted walls and shadows the port keeps on
     its floor, more than EDGE pixels from the model;
   - hidden art: the GBA's floor drawing the model covers.
2. Physics: the ball's footprint (the collision map's reachable centres,
   grown by its radius) against the model's relief: where the relief stands
   inside the footprint (the ball goes into it) and where the footprint's
   edge has no relief within GAP pixels (the ball bounces off nothing).
(The ramp layer's map walls off little beyond the ramps: the ball on them is
checked by scene.py's ramp ball check, on the model's own heights.)

usage: port_audit.py NAME OUT_DIR
Writes OUT_DIR/NAME_audit.png (GBA | port | categories), one enlarged
sheet per category (NAME_audit_CATEGORY.png) and prints every defect.
"""
import os
import re
import sys
from collections import deque

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
from art import main_bg1, main_layers  # noqa: E402
from collision import Page, grid  # noqa: E402
from gen_table import BOARDS, RAMP_COLOURS, wall_paint  # noqa: E402
from model_check import read_model, write_png  # noqa: E402

ROOT = os.path.normpath(os.path.join(HERE, '../../..'))
HEIGHT = 448
RADIUS = 7
EDGE = 10
GAP = 3
MIN_SIZE = 6
# Where the ball's centre starts, per layer (board pixels).
SEEDS = {'ruby': {'floor': (128, 300)}}
# Not the model's: the flippers, the launcher's plunger, the pockets.
SPRITE_AREAS = {'ruby': [(60, 360, 190, 448), (225, 370, 256, 448)]}


def read_array(text, name, count):
    m = re.search(r'%s\[[^=]*= \{(.*?)\n\};' % name, text, re.S)
    values = np.array([int(v) for v in re.findall(r'\d+', m.group(1))], np.int32)
    return values[:count]


def raster(model, scale=2):
    """The model from above at scale per pixel: colour, height, and which
    part (1 tops, 2 sides, 3 ramp tops, 4 live tops)."""
    w, h = 256 * scale, HEIGHT * scale
    z = np.full((h, w), -1e9)
    colour = np.zeros((h, w, 3), np.int32)
    part = np.zeros((h, w), np.int8)
    for pid, key, tex in ((1, 'tops', 'top_texture'), (3, 'ramp_tops', 'ramp_texture'), (2, 'sides', None),
                          (4, 'live_tops', None)):
        tris, cols = model[key]
        tw, th, texels = model[tex] if tex else (0, 0, None)
        texels = np.array(texels) if texels is not None else None
        for tri, col in zip(tris, cols):
            (x0, y0, z0, u0, v0), (x1, y1, z1, u1, v1), (x2, y2, z2, u2, v2) = [t[:5] for t in tri]
            area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
            if abs(area) < 1e-6:
                continue
            xa, xb = max(0, int(min(x0, x1, x2) * scale)), min(w - 1, int(max(x0, x1, x2) * scale) + 1)
            ya, yb = max(0, int(min(y0, y1, y2) * scale)), min(h - 1, int(max(y0, y1, y2) * scale) + 1)
            if xa > xb or ya > yb:
                continue
            py, px = np.mgrid[ya:yb + 1, xa:xb + 1]
            x, y = (px + 0.5) / scale, (py + 0.5) / scale
            a = ((x1 - x) * (y2 - y) - (x2 - x) * (y1 - y)) / area
            b = ((x2 - x) * (y0 - y) - (x0 - x) * (y2 - y)) / area
            c = 1 - a - b
            zz = a * z0 + b * z1 + c * z2
            inside = (a >= 0) & (b >= 0) & (c >= 0) & (zz > z[py, px])
            if not inside.any():
                continue
            py, px, zz = py[inside], px[inside], zz[inside]
            z[py, px] = zz
            part[py, px] = pid
            if texels is not None:
                u = a[inside] * u0 + b[inside] * u1 + c[inside] * u2
                v = a[inside] * v0 + b[inside] * v1 + c[inside] * v2
                tx = np.clip((u * tw).astype(int), 0, tw - 1)
                ty = np.clip(((1 - v) * th).astype(int), 0, th - 1)
                t = texels[ty * tw + tx]
                colour[py, px] = np.stack([(t >> 11 & 31) << 3, (t >> 5 & 63) << 2, (t & 31) << 3], -1)
            else:
                colour[py, px] = [sum(v[i] for v in col) // 3 for i in range(3)]
    return colour, z, part


def shifts(radius):
    r = int(np.ceil(radius))
    return [(dx, dy, np.hypot(dx, dy)) for dy in range(-r, r + 1) for dx in range(-r, r + 1)
            if np.hypot(dx, dy) <= radius]


def shifted(mask, dx, dy, fill=False):
    out = np.full_like(mask, fill)
    h, w = mask.shape
    out[max(0, dy):h + min(0, dy), max(0, dx):w + min(0, dx)] = \
        mask[max(0, -dy):h + min(0, -dy), max(0, -dx):w + min(0, -dx)]
    return out


def distance_to(mask, limit):
    """Per pixel, the distance to the nearest set pixel of mask (up to limit,
    else limit + 1)."""
    out = np.full(mask.shape, limit + 1.0)
    for dx, dy, d in shifts(limit):
        out = np.where(shifted(mask, dx, dy) & (d < out), d, out)
    return out


def components(mask):
    """8-connected parts of mask, largest first: lists of (x, y)."""
    seen = np.zeros_like(mask)
    found = []
    for y, x in zip(*np.nonzero(mask)):
        if seen[y, x]:
            continue
        seen[y, x] = True
        stack, cells = [(x, y)], []
        while stack:
            cx, cy = stack.pop()
            cells.append((cx, cy))
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    nx, ny = cx + dx, cy + dy
                    if 0 <= nx < mask.shape[1] and 0 <= ny < mask.shape[0] and mask[ny, nx] and not seen[ny, nx]:
                        seen[ny, nx] = True
                        stack.append((nx, ny))
        found.append(cells)
    return sorted(found, key=len, reverse=True)


def reachable(rows, seeds, height):
    """The ball's centres the collision map lets through, from seeds
    (board pixels), at board pixels (any of its half-pixel samples)."""
    h = min(len(rows), height * 2)
    wall = np.array([[t & 15 != 0 for t, _ in row] for row in rows[:h]])
    kind = np.array([[t & 15 for t, _ in row] for row in rows[:h]])
    open_ = np.zeros_like(wall)
    queue = deque()
    for sx, sy in seeds:
        if not wall[sy * 2, sx * 2]:
            open_[sy * 2, sx * 2] = True
            queue.append((sx * 2, sy * 2))
    while queue:
        x, y = queue.popleft()
        for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            if 0 <= nx < 512 and 0 <= ny < h and not wall[ny, nx] and not open_[ny, nx]:
                open_[ny, nx] = True
                queue.append((nx, ny))
    centres = open_.reshape(h // 2, 2, 256, 2).any(axis=(1, 3))
    kinds = kind.reshape(h // 2, 2, 256, 2).max(axis=(1, 3))
    out = np.zeros((height, 256), bool)
    out[:h // 2] = centres
    kind_out = np.zeros((height, 256), np.int8)
    kind_out[:h // 2] = kinds
    return out, kind_out


def grow(mask, radius):
    out = np.zeros_like(mask)
    for dx, dy, _ in shifts(radius):
        out |= shifted(mask, dx, dy)
    return out


def main():
    name, out_dir = sys.argv[1], sys.argv[2]
    board = BOARDS[name]
    os.makedirs(out_dir, exist_ok=True)
    bg3, bg2 = main_layers(ROOT, name)
    bg1 = main_bg1(ROOT, name)

    def layer(img):
        a = np.zeros((HEIGHT, 256, 3), np.int32)
        has = np.zeros((HEIGHT, 256), bool)
        for y in range(HEIGHT):
            for x in range(256):
                if img[y][x] is not None:
                    a[y, x] = img[y][x]
                    has[y, x] = True
        return a, has

    c3, h3 = layer(bg3)
    c2, h2 = layer(bg2)
    c1, h1 = layer(bg1)
    gba = np.where(h1[..., None], c1, np.where(h2[..., None], c2, c3))

    text = open(os.path.join(ROOT, '3ds_port/build', f'{name}_table.h')).read()
    tex = read_array(text, f'k{name.capitalize()}FloorTexture', 512 * 256).reshape(512, 256)[:HEIGHT]
    alpha = (tex & 1).astype(bool)
    static = np.stack([(tex >> 11 & 31) << 3, (tex >> 6 & 31) << 3, (tex >> 1 & 31) << 3], -1)
    # 5 bits: compare the art at the same depth.
    c3q = c3 >> 3 << 3
    port_floor = np.where(alpha[..., None], c3q, static)

    model_path = os.path.join(ROOT, '3ds_port/build', f'{name}_model.h')
    model = read_model(model_path)
    mtext = open(model_path).read()
    m = re.search(r'ModelLiveTops\[\]\[3\]\[8\] = \{(.*?)\n\};', mtext, re.S)
    values = [float(v) for v in re.findall(r'-?\d+\.\d+', m.group(1))] if m else []
    model['live_tops'] = ([[values[t * 24 + v * 8: t * 24 + v * 8 + 8] for v in range(3)]
                           for t in range(len(values) // 24)], [[(255, 255, 255)] * 3] * (len(values) // 24))
    heights = read_array(mtext, f'k{name.capitalize()}ModelHeights', 472 * 256).reshape(472, 256)[:HEIGHT]
    colour, z, part = raster(model)
    # One sample per board pixel (its centre).
    colour, z, part = colour[1::2, 1::2], z[1::2, 1::2], part[1::2, 1::2]
    covered = part > 0
    port = np.where(covered[..., None], np.where((part == 4)[..., None], c3q, colour), port_floor)
    r, g, b = colour[..., 0], colour[..., 1], colour[..., 2]
    ramp_plate = covered & (r > 180) & (g > 100) & (g < 200) & (b < 90)
    ramp_rail = covered & (g > r + 50) & (g > b + 50)
    # (The launcher's lane is a sunken top in the ramps' orange.)
    ramp_model = (ramp_plate | ramp_rail) & (z > 2)
    relief = heights > 1
    sprite = np.zeros((HEIGHT, 256), bool)
    for x0, y0, x1, y1 in SPRITE_AREAS.get(name, []):
        sprite[y0:y1, x0:x1] = True

    gba_ramp = h2 & ~h1 & np.array([[tuple(c2[y, x]) in RAMP_COLOURS for x in range(256)] for y in range(HEIGHT)])
    paint = np.array([[wall_paint(bg3[y][x]) for x in range(256)] for y in range(HEIGHT)])
    near_model = distance_to(covered, EDGE) <= EDGE
    floor_shown = ~covered
    differs = np.any(port >> 3 != gba >> 3, -1)

    floor_rows = grid([Page(f'{ROOT}/data/board_data/collision/{name}', p) for p in board['floor']])
    seeds = SEEDS[name]
    centres, kinds = reachable(floor_rows, [seeds['floor']], HEIGHT)
    footprint = grow(centres, RADIUS)
    near_wall = distance_to(~footprint, EDGE) <= EDGE

    categories = {}
    # 1. The floor.
    categories['structure_missing'] = (
        floor_shown & (h1 | gba_ramp) & ~sprite,
        'the GBA draws a guide/ramp (BG1/BG2), the port shows bare floor')
    categories['recoloured_far'] = (
        floor_shown & ~h1 & ~h2 & ~alpha & np.any(static >> 3 != c3 >> 3, -1) & ~near_model,
        'floor art repainted by the port more than %d px from any model' % EDGE)
    categories['recoloured_near'] = (
        floor_shown & ~h1 & ~h2 & ~alpha & np.any(static >> 3 != c3 >> 3, -1) & near_model & ~paint,
        'floor drawing (not wall paint) repainted next to the model')
    categories['leftover_paint'] = (
        floor_shown & ~h1 & ~h2 & paint & ~np.any(port >> 3 != c3 >> 3, -1) & ~sprite & near_wall,
        'the GBA\'s painted walls/outlines kept on the port\'s floor (within %d px of a wall)' % EDGE)
    categories['hidden_art'] = (
        covered & ~ramp_model & ~h1 & ~h2 & ~paint & ~sprite & (distance_to(~covered, 3) > 3) & differs,
        'floor drawing the model\'s relief covers (more than 3 px inside it)')
    categories['ramp_over_floor'] = (
        ramp_model & ~h2 & ~h1,
        'the port\'s ramp where the GBA shows only floor')
    categories['ramp_missing'] = (
        gba_ramp & ~ramp_model,
        'the GBA\'s ramp where the port has none')

    # 2. Physics.
    to_relief = distance_to(relief, 8)
    to_centre = distance_to(centres, RADIUS + 1)
    categories['ball_into_relief'] = (
        footprint & relief & ~sprite & ~ramp_model & (to_centre < RADIUS - 1),
        'the relief stands more than 1 px into where the ball rolls')
    edge = footprint & grow(~footprint, 1.0)
    # The footprint's edge against a wall of the map (not the table's end).
    wall_kind = np.zeros((HEIGHT, 256), np.int8)
    for dx, dy, _ in shifts(RADIUS + 2):
        wall_kind = np.maximum(wall_kind, shifted(kinds, dx, dy, 0))
    categories['bounce_on_nothing'] = (
        edge & (to_relief > GAP) & ~sprite & (wall_kind > 0) & ~ramp_model,
        'the ball bounces more than %d px before any relief' % GAP)

    # Report.
    shown = np.where(differs[..., None], port, port // 3)
    panel = np.zeros((HEIGHT, 256, 3), np.int32)
    palette = [(255, 60, 60), (255, 160, 0), (255, 255, 0), (0, 220, 255), (200, 0, 255), (255, 120, 200),
               (120, 255, 120), (255, 255, 255), (60, 120, 255), (255, 0, 120), (0, 255, 160)]
    panel[:] = gba // 4
    print(f'{name}: floor pixels shown {floor_shown.sum()}, differing in colour from the GBA '
          f'{(floor_shown & differs).sum()}')
    for n, (key, (mask, what)) in enumerate(categories.items()):
        panel[mask] = palette[n % len(palette)]
        parts = [p for p in components(mask) if len(p) >= MIN_SIZE]
        print(f'\n{key}: {what}: {int(mask.sum())} px, {len(parts)} parts of {MIN_SIZE}+ px')
        sheet = []
        for i, cells in enumerate(parts):
            xs, ys = [c[0] for c in cells], [c[1] for c in cells]
            box = (int(min(xs)), int(min(ys)), int(max(xs)) + 1, int(max(ys)) + 1)
            gc = np.bincount([int((gba[y, x] >> 3) @ np.array([1024, 32, 1])) for x, y in cells]).argmax()
            pc = np.bincount([int((port[y, x] >> 3) @ np.array([1024, 32, 1])) for x, y in cells]).argmax()
            rgb = lambda v: ((int(v) >> 10 & 31) << 3, (int(v) >> 5 & 31) << 3, (int(v) & 31) << 3)  # noqa: E731
            extra = ''
            if key == 'ball_into_relief':
                extra = f', up to {RADIUS - min(to_centre[y, x] for x, y in cells):.1f} px deep'
            if key == 'bounce_on_nothing':
                extra = f', relief {min(to_relief[y, x] for x, y in cells):.0f}-' \
                        f'{max(to_relief[y, x] for x, y in cells):.0f} px away, map type ' \
                        f'{np.bincount([wall_kind[y, x] for x, y in cells]).argmax()}'
            if i < 25:
                print(f'  #{i + 1} {box} {len(cells)} px, GBA {rgb(gc)}, port {rgb(pc)}{extra}')
            if i < 12:
                m_ = 8
                x0, y0 = max(0, box[0] - m_), max(0, box[1] - m_)
                x1, y1 = min(256, box[2] + m_), min(HEIGHT, box[3] + m_)
                k = max(2, min(8, 240 // max(x1 - x0, y1 - y0)))
                hit = np.zeros((HEIGHT, 256), bool)
                for x, y in cells:
                    hit[y, x] = True
                for y in range(y0, y1):
                    row = []
                    for img in (gba, port):
                        for x in range(x0, x1):
                            row += [tuple(int(v) for v in img[y, x])] * k
                        row += [(255, 255, 255)] * 2
                    for x in range(x0, x1):
                        row += [palette[n % len(palette)] if hit[y, x] else tuple(int(v) // 3 for v in gba[y, x])] * k
                    sheet += [row] * k
                sheet.append(None)
        if sheet:
            width = max(len(r) for r in sheet if r)
            rows = [(r + [(30, 30, 30)] * (width - len(r))) if r else [(255, 255, 255)] * width for r in sheet]
            write_png(os.path.join(out_dir, f'{name}_audit_{key}.png'), rows)
    rows = []
    for y in range(HEIGHT):
        row = []
        for img in (gba, port, panel):
            for x in range(256):
                row += [tuple(int(v) for v in img[y, x])] * 2
            row += [(255, 255, 255)] * 4
        rows += [row, row]
    write_png(os.path.join(out_dir, f'{name}_audit.png'), rows)
    print('\nlegend (NAME_audit.png, third panel):')
    for n, key in enumerate(categories):
        print(f'  {palette[n % len(palette)]}: {key}')


if __name__ == '__main__':
    main()
