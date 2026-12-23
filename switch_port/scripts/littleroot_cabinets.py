"""Bake the cabinets' shadows for the Littleroot background.

Usage: littleroot_cabinets.py [OUT_PNG]

Writes switch_port/assets/littleroot/cabinets.png: for each cabinet, the
part of the sun map it covers, in the map's own projection and units
(littleroot.py's sunlight), one under the other. The cabinets are the faces
machine.py builds for the tables' models, taken without Blender. Run it
again when their shape changes. The builds do not run this: they pack the
committed file (littleroot_pack.py).
"""
from pathlib import Path
import sys

import numpy as np
from PIL import Image

HERE = Path(__file__).resolve().parent
BOARD = HERE.parents[1] / '3ds_port/tools/board'
sys.path[:0] = [str(HERE), str(BOARD), str(BOARD / 'blender')]
import machine
from littleroot_pack import CABINETS, PATCH_X, PATCH_Y, PATCH_W, PATCH_H, FULL

DEPTH = 2048
FLOOR = -280            # nx_table.c's FloorZ, under a cabinet
CENTRE = (10., 6.65)    # littleroot.glsl's villageCentre: the board's (128, 220)


def cabinet(length):
    """The cabinet's triangles, in map cells."""
    triangles = []

    class Caster:
        loops = ()

        def __init__(self, name):
            pass

        def vert(self, x, y, z):
            return CENTRE[0] + (x-128)/112, CENTRE[1] + (y-220)/112, (z-FLOOR)/112

        def face(self, vertices, colour=None, material=None):
            triangles.extend((vertices[0], b, c) for b, c in zip(vertices[1:], vertices[2:]))
            return self

        def finish(self, name, model):
            pass

    machine.build(None, Caster, short=length != FULL, length=length)
    # The playfield closes its top.
    top = Caster('top')
    top.face([top.vert(x, y, 0) for x, y in ((-18,-20), (274,-20), (274,length), (-18,length))])
    return np.array(triangles)


def shadow(triangles):
    """Sun-space height, as littleroot.py's sunlight(), without cutouts."""
    depth = np.zeros((DEPTH, DEPTH), np.float32)
    for x, y, h in triangles.transpose(0, 2, 1):
        x = (x + .85*h + 14)*DEPTH/48
        y = (y + .55*h + 46)*DEPTH/72
        left, right = int(x.min()), int(x.max())+1
        top, bottom = int(y.min()), int(y.max())+1
        det = (x[1]-x[0])*(y[2]-y[0]) - (x[2]-x[0])*(y[1]-y[0])
        if abs(det) < 1e-6:
            continue
        py, px = np.ogrid[top:bottom, left:right]
        px, py = px+.5-x[0], py+.5-y[0]
        b = (px*(y[2]-y[0]) - py*(x[2]-x[0]))/det
        c = (py*(x[1]-x[0]) - px*(y[1]-y[0]))/det
        a = 1-b-c
        inside = (a >= -1e-6) & (b >= -1e-6) & (c >= -1e-6)
        target = depth[top:bottom, left:right]
        target[inside] = np.maximum(target[inside], (a*h[0] + b*h[1] + c*h[2])[inside])
    return np.uint8(np.clip(depth*63.75, 0, 255))


if __name__ == '__main__':
    patches = []
    for length in CABINETS:
        whole = shadow(cabinet(length))
        rows, columns = np.nonzero(whole)
        print(f'{length}: x {columns.min()}..{columns.max()}, y {rows.min()}..{rows.max()}')
        patch = whole[PATCH_Y:PATCH_Y+PATCH_H, PATCH_X:PATCH_X+PATCH_W]
        # Nothing cut, and a border left for the shader's filter.
        if np.count_nonzero(patch[2:-2, 2:-2]) != np.count_nonzero(whole):
            sys.exit(f'{length}: the shadow does not fit the patch')
        patches.append(patch)
    out = Path(sys.argv[1] if len(sys.argv) > 1 else HERE.parent / 'assets/littleroot/cabinets.png')
    Image.fromarray(np.concatenate(patches)).save(out, optimize=True)
    print(out, out.stat().st_size, 'bytes')
