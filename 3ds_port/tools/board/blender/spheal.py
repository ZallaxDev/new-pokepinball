"""Spheal's ice slides, pool, basket and cabinet."""

import math
from pathlib import Path

import art
import build_model as bm
import legendary
import machine
import numpy as np
from sapphire import tube
from shape import distance

PALETTE = ((28, 47, 105), (59, 130, 222), (159, 241, 255))


def layer(name):
    stage = Path(__file__).resolve().parents[4] / 'graphics/stage/spheal'
    tiles = (stage / 'spheal_board_bg_tiles.4bpp').read_bytes()
    return art.compose(
        stage / f'spheal_board_bg{name}_tilemap.bin',
        lambda r, c, t: tiles[t * 32 : t * 32 + 32],
        art.palette(stage / 'spheal_board.gbapal'),
        32,
    )


def prepare(data):
    data['ramp_full'] = [pixel for row in layer('water') for pixel in row]


def backglass(atlas, cabinet, background):
    machine.bonus_backglass(atlas, background is not None, 'spheal')
    legendary.pack_texture(cabinet, 'spheal_ice.png')


def ice(model):
    b = bm.Builder('spheal.pool')
    legendary.surface(b, [(0, 0, 0), (240, 0, 0), (240, 256, 0), (0, 256, 0)])
    legendary.surface(b, [(0, 256, 0), (240, 256, 0), (240, 280, -5), (0, 280, -5)])
    b.finish('other', model)['live_bg3'] = True

    # BG2's transparent opening is the waterline. The slides follow the
    # centre of each painted stripe from the pool to the Sealeo ledge.
    mask = np.array([p is not None for row in layer('') for p in row])
    depth = (np.array(distance(~mask, 256, 256)) - np.array(distance(mask, 256, 256))).reshape(256, 256)
    grad = np.gradient(depth)
    y, u = np.mgrid[:256, :256]
    x = np.minimum(u, 255 - u)
    path = [(71, 165), (44, 134), (32, 107), (30, 86), (36, 73), (48, 65),
            (61, 64), (73, 70), (81, 82), (88, 101)]
    radius = np.full(x.shape, 256.)
    for (a, b), (c, d) in zip(path, path[1:]):
        dx, dy = c - a, d - b
        t = np.clip(((x - a) * dx + (y - b) * dy) / (dx * dx + dy * dy), 0, 1)
        radius = np.minimum(radius, np.hypot(x - a - t * dx, y - b - t * dy))
    slope = np.clip((165 - y) / 80, 0, 1)
    slide = np.clip((15 - radius) / 6, 0, 1) * (4 + 16 * slope)
    snow = 5 + 15 * np.clip((119 - y) / 26, 0, 1) + 8 * np.clip((50 - x) / 30, 0, 1)
    z = np.minimum(np.maximum(slide, snow), np.maximum(-4, depth * 1.65))
    z += 2.4 * np.exp(-((radius - 10) / 1.9) ** 2) * slope
    b = bm.Builder('spheal.ice')
    xs = [-5, *range(0, 249, 3), 253]
    ys = [*range(0, 256, 3), 280]
    for x, right in zip(xs, xs[1:]):
        for y, bottom in zip(ys, ys[1:]):
            points = [(a, v, z[min(v, 255), min(a + 8, 255)])
                      for a, v in [(x, y), (right, y), (right, bottom), (x, bottom)]]
            if max(p[2] for p in points) > 0:
                legendary.surface(b, points, grad)
    b.finish('cabinet', model)


def basket(model):
    # The rim is fixed while the woven portion stretches from its upper edge.
    b = bm.Builder('spheal.hoop')
    tube(b, np.array([[120, 94, 20], [120, 102, 36], [120, 114, 36]], float), 2, (173, 195, 243), 10)
    for z, r, colour in [(35, 1.25, (77, 73, 152)), (36.3, 1, (248, 217, 240))]:
        tube(b, np.array([[120 + 15 * math.cos(a), 123 + 10 * math.sin(a), z]
                          for a in np.linspace(0, math.tau, 41)]), r, colour, 8)
    b.finish('other', model)
    b = bm.Builder('spheal.net')
    for i in range(16):
        for direction in (-1, 1):
            path = []
            for t in np.linspace(0, 1, 6):
                a = math.tau * (i + direction * 2 * t) / 16
                path.append([120 + (15 - 5 * t) * math.cos(a), 123 + (10 - 2 * t) * math.sin(a), 35 - 19 * t])
            tube(b, np.array(path), .46, (240, 242, 255) if direction > 0 else (167, 193, 244), 5)
    b.finish('other', model)['net'] = True


def build(model, materials):
    bm.MATERIALS[:] = materials
    ice(model)
    basket(model)
    machine.build(model, bm.Builder, short=True, length=280, palette=PALETTE)
    return list(model.objects)
