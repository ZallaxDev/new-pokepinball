#!/usr/bin/env python3
"""The bonus boards' modelled walls against the collision maps their ROM plays
by: gb_red_walls.py's check, for 3ds_port/tools/board/gb_bonus_shapes.py.

    gb_bonus_walls.py ROM [OUT.png] [--model DIR]

Each board with the way in open and shut. The map is read by the game's own
reader (src/nx_gb_walls.c). --model: the models' walls, which stand back from
the map (gb_red_shapes.SET_BACK), as blender/gb_bonus.py left them cut in
DIR/gbNAME_cut.json. OUT.png is made from the player's ROM: it stays out of git.
"""
import ctypes
import json
import math
import pathlib
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image, ImageDraw

HERE = pathlib.Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parents[1] / '3ds_port/tools/board')]
import gb_bonus_shapes as shapes  # noqa: E402
import gb_red_walls as red  # noqa: E402

NUMBER = {'gengar': 0, 'mewtwo': 1, 'meowth': 2, 'diglett': 3, 'seel': 4}  # nx_gb_walls.h
WIDTH, HEIGHT = 184, 160
FOOT = shapes.FLIPPERS
LANE = 161      # past it the way in is the old game's alone (gb_bonus_shapes.LANES)


def reader(folder):
    lib = pathlib.Path(folder) / 'walls.so'
    subprocess.run(['cc', '-O2', '-shared', '-fPIC', '-I', str(HERE.parent / 'include'), str(HERE.parent / 'src/nx_gb_walls.c'),
                    '-o', str(lib), '-lm'], check=True)
    return ctypes.CDLL(str(lib))


def loop(name, closed):
    return [(x, y) for x, y in shapes.curve(shapes.field(name, closed), .7)]


def drawn(polygon):
    image = Image.new('L', (WIDTH * red.FINE, HEIGHT * red.FINE), 1)
    ImageDraw.Draw(image).polygon([(x * red.FINE - .5, y * red.FINE - .5) for x, y in polygon], 0)
    return np.array(image)


def cut(path, closed):
    """The model's inside, back in the old pixels; shut by its gate."""
    parts = json.load(open(path))
    red.WIDTH, red.HEIGHT = WIDTH, HEIGHT

    def part(name):
        return red.filled([[((x - red.shapes.OFFSET[0]) / red.shapes.SCALE * red.FINE, (y - red.shapes.OFFSET[1]) / red.shapes.SCALE * red.FINE)
                            for x, y in s] for s in red.closed(parts[name], name)])

    mask = ~part('facing' if 'facing' in parts else 'cabinet')
    if closed:  # and what is past the gate
        mask |= part('Gate')
        mask[:110 * red.FINE, round((152 + shapes.SET_BACK + .2) * red.FINE):] = True
    return mask


def main():
    args, model = sys.argv[1:], None
    if '--model' in args:
        i = args.index('--model')
        model = pathlib.Path(args[i + 1])
        del args[i:i + 2]
    rom = pathlib.Path(args[0]).read_bytes()
    worst_all, pictures = 0, []
    with tempfile.TemporaryDirectory() as folder:
        lib = reader(folder)
        for name in shapes.BOARDS:
            for closed in (0, 1):
                solid = np.array([[lib.GbWalls_BonusSolid(rom, NUMBER[name], closed, x, y) if x < 176 and y < 152 else 0 if 48 <= x < 112 else 1
                                   for x in range(WIDTH)] for y in range(HEIGHT)], np.uint8)
                # Only what bounds the ball's side.
                inside = Image.fromarray(np.where(solid, 0, 255).astype(np.uint8)).copy()
                ImageDraw.floodfill(inside, (80, 100), 128)
                solid = np.where(np.array(inside) == 128, 0, 1)
                edges = red.edges_of(solid, 1)
                edges = edges[(edges[:, 1] < FOOT) & (edges[:, 0] < LANE)]
                mask = cut(model / f'gb{name}_cut.json', closed) if model else drawn(loop(name, closed))
                if model:
                    centres = red_resting(solid, edges)
                    off = red.nearest(centres, red.edges_of(mask)) - (red.shapes.CONTACT + red.shapes.SET_BACK)
                    points, far = centres, abs(off)
                else:
                    ours = red.edges_of(mask)
                    ours = ours[(ours[:, 1] < FOOT) & (ours[:, 0] < LANE)]
                    points = np.concatenate([edges, ours])
                    far = np.concatenate([red.nearest(edges, red.edges_of(mask)), red.nearest(ours, red.edges_of(solid, 1))])
                worst_all = max(worst_all, far.max())
                seen = []
                for i in np.argsort(-far):
                    if far[i] > red.LIMIT and all(math.dist(points[i], q) > 6 for q in seen):
                        seen.append(tuple(points[i]))
                print('%-8s %-6s %5d places: mean %.2f  95%% %.2f  max %.2f  %s' % (
                    name, 'shut' if closed else 'open', len(far), far.mean(), np.percentile(far, 95), far.max(),
                    ' '.join('(%.0f,%.0f)' % p for p in seen[:8])))
                pictures.append(red.picture(solid, np.zeros_like(solid), mask, 0))
    limit = red.THIN if model else red.LIMIT
    print('worst %.2f pixels: %s' % (worst_all, 'fail' if worst_all > limit else 'pass'))
    if len(args) > 1:
        sheet = Image.new('RGB', (len(shapes.BOARDS) * pictures[0].width, 2 * pictures[0].height))
        for i, p in enumerate(pictures):
            sheet.paste(p, (i // 2 * p.width, i % 2 * p.height))
        sheet.save(args[1])
    return 1 if worst_all > limit else 0


def red_resting(solid, edges):
    red.WIDTH, red.HEIGHT = WIDTH, HEIGHT + 4
    return red.resting(np.pad(solid, ((0, 4), (0, 0))), edges)


if __name__ == '__main__':
    sys.exit(main())
