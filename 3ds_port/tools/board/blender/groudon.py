"""Groudon's basalt field, red crystals and falling rocks."""

import math

import build_model as bm
import legendary
import machine
import numpy as np
from sapphire import tube

PALETTE = ((65, 12, 20), (183, 32, 24), (255, 101, 28))


def prepare(data):
    data['ramp_full'] = [pixel for row in legendary.layer('groudon', 3) for pixel in row]


def backglass(atlas, cabinet, background):
    machine.bonus_backglass(atlas, background is not None, 'groudon')
    legendary.pack_texture(cabinet, 'groudon_shore.png')
    legendary.pack_texture(atlas, 'groudon_lava.png')


def boulder(model, stage):
    # The 80x80 half-pixel hit map includes the ball radius. Keep the
    # footprint fixed as the top chips away. The engine positions instances.
    b = bm.Builder(f'groudon.boulder.{stage}')
    outline = [(-10, -5), (-4, -10), (4, -11), (10, -6), (11, 2), (7, 9), (-2, 11), (-9, 7), (-11, 1)]
    last = None
    for level, (r, h) in enumerate([(0.78, 0), (1, 7), (0.81, 16), (0.45, 22)]):
        ring = []
        for i, (x, y) in enumerate(outline):
            chip = stage * max(0, level - 1) * (1.7 if i in (3, 4, 5) else 0.55)
            z = h + (1.5 * math.sin(4 * i + level) if level else 0) - chip
            ring.append(b.vert(x * r - level * 0.42, y * r, z))
        if last:
            for i in range(len(ring)):
                tint = (i * 3 + level) % 5
                col = (99 + level * 21 + tint * 5, 39 + level * 14 + tint * 4, 22 + level * 6 + tint * 3)
                b.face([last[i - 1], last[i], ring[i], ring[i - 1]], col)
        last = ring
    b.face(last, (195, 109, 55))
    # Narrow fractures follow the front facets.
    for side in range(stage):
        path = (
            [[-3, 4, 21], [0, 6, 17], [-2, 9, 13], [1, 10.7, 8]]
            if not side
            else [[2, 5, 16], [0, 7, 14], [4, 9, 10], [3, 10, 6]]
        )
        tube(b, np.array(path, float), 0.6, (55, 19, 14), 5)
    obj = b.finish('other', model)
    obj['boulder'] = stage
    obj.hide_render = True
    obj.hide_set(True)


def build(model, materials):
    bm.MATERIALS[:] = materials
    legendary.basin(model, 'groudon', PALETTE, legendary.layer('groudon', 2))
    legendary.crystals(
        model,
        'groudon',
        [(115, 9, 10), (218, 24, 16), (255, 95, 49), (255, 241, 185), (255, 56, 24), (181, 13, 16)],
    )
    for stage in range(3):
        boulder(model, stage)
    machine.build(model, bm.Builder, short=True, length=280, palette=PALETTE)
    return list(model.objects)
