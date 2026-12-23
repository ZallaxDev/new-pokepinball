"""Sky Pillar's moving rooftop and two independent cloud layers."""

from pathlib import Path

import art
import build_model as bm
import legendary
import machine
import numpy as np

PALETTE = ((12, 46, 55), (21, 137, 108), (247, 185, 48))


def prepare(data):
    stage = Path(__file__).resolve().parents[4] / 'graphics/stage/rayquaza'
    tiles = (stage / 'rayquaza_board_bg_tiles.4bpp').read_bytes()
    rows = art.compose(
        stage / 'rayquaza_board_bg2_tilemap.bin',
        lambda r, c, t: tiles[t * 32 : t * 32 + 32],
        art.palette(stage / 'rayquaza_board.gbapal'),
        64,
    )
    global tower
    tower = np.array([[p or (0, 0, 0) for p in row] for row in rows[256:]], np.uint8)
    data['ramp_full'] = [p for row in rows[256:] for p in row]


def backglass(atlas, cabinet, background):
    machine.bonus_backglass(atlas, background is not None, 'rayquaza')
    legendary.pack_texture(cabinet, 'rayquaza_tower.png')
    if background is None:  # (only what is ours)
        return
    # Both atlases use identical UVs. Keep unfiltered BG2 for Sharp.
    atlas[:512] = tower.repeat(2, axis=0).repeat(2, axis=1)


def relief(x, y):
    # The ivory coping rolls over into the terracotta walls. The central
    # opening descends in eight-pixel steps under the flippers.
    edge = min(x - 16, 224 - x)
    if y > 256:
        return -7
    if y >= 230 and 88 <= x <= 152:
        return -min(6, (y - 230) // 8 * 2)
    wall = np.clip(min(8 - edge, 6), 0, 6) * 2
    back = min(12, max(0, 96 - y))
    front = min(12, max(0, (y - 222) * 3)) if edge < 72 else 0
    z = max(wall, back, front)
    if 8 <= edge <= 68 and 181 <= y < 224:
        # Derive the broken rock profile from the original blue stone pixels.
        r, g, b = map(int, tower[y, x + 8])
        if b > r + 8:
            z = max(z, min(1, (y - 181 - (edge - 8) * .68) / 5) * (4 + b / 32))
    return z


def build(model, materials):
    bm.MATERIALS[:] = materials
    sky = bm.Builder('rayquaza.sky')
    sky.face([sky.vert(x, y, -8) for x, y in [(-5, -42), (253, -42), (253, 296), (-5, 296)]],
             legendary.WHITE, material=2, textured=True)
    sky.finish('other', model)['live_bg3'] = True
    b = bm.Builder('rayquaza.tower')
    xs = [*range(16, 26), *range(26, 90, 2), 152, *range(154, 216, 2), *range(216, 225)]
    ys = [80, 81, 85, 86, 96, 180, *range(182, 224, 2), 224, 226, 230, 237, 238, 245, 246, 253, 254, 256, 288]
    for x, right in zip(xs, xs[1:]):
        for y, bottom in zip(ys, ys[1:]):
            points = [(x, y), (right, y), (right, bottom), (x, bottom)]
            f = b.face([b.vert(u, v, relief(u, v)) for u, v in points],
                       legendary.WHITE, material=3, textured=True, smooth=True)
            for loop in f.loops:
                p = loop.vert.co
                # Continue the front face below the last GBA row into the drain.
                v = -p.y
                if v > 230 and (right <= 88 or x >= 152):
                    v = 230 + (v - 230) * 25 / 58
                loop[b.uv].uv = (np.clip(p.x + 8, 25, 231) / 256, 1 - np.clip(v, 81, 255) / 512)
    b.finish('cabinet', model)
    machine.build(model, bm.Builder, short=True, length=288, palette=PALETTE)
    return list(model.objects)
