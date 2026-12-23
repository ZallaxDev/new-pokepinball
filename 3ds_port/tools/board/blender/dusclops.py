"""Dusclops. Coordinates are in collision space, eight pixels left of BG3."""

import itertools
import math
from pathlib import Path

import art
import build_model as bm
import machine
import numpy as np
from sapphire import solid

ROOT = Path(__file__).resolve().parents[4] / 'graphics'
PALETTE = ((9, 21, 69), (40, 62, 146), (72, 187, 252))
INK = (11, 19, 53)
WHITE = (255, 255, 255)
# Centres sampled from the four closed collision contours. The feet of
# the painted stones are slightly below the centres.
GRAVES = [(54.5, 61), (166.5, 65), (64.5, 109), (186.5, 109)]


def prepare(data):
    # Blender's preview of material 3 uses the last of the five intro
    # palettes. The game samples the live layer on these same UVs.
    stage = ROOT / 'stage/dusclops'
    pal = art.palette(*(stage / f'anim_frame_{i:02}.gbapal' for i in range(20, 25)))
    tiles = (stage / 'dusclops_board_bg_tiles.4bpp').read_bytes()
    floor = art.compose(
        stage / 'dusclops_board_bg3_tilemap.bin', lambda r, c, t: tiles[t * 32 : t * 32 + 32], pal, 32
    )
    data['floor_full'] = [p for row in floor[: data['length']] for p in row]
    data['backdrop'] = PALETTE[0]


def backglass(atlas, cabinet, background):
    machine.bonus_backglass(atlas, background is not None, 'dusclops')


def live(b, points, uv=None, smooth=False):
    """Wrap BG3 over the relief, including the original palette animation."""
    verts = [b.vert(*p) for p in points]
    f = b.face(verts, WHITE, material=3, textured=True, smooth=smooth)
    for loop, (u, v) in zip(reversed(list(f.loops)), uv or [p[:2] for p in points]):
        loop[b.uv].uv = (min(255.5, max(0.5, u + 8)) / 256, 1 - min(191.5, max(0.5, v)) / 512)


def rect(b, l, t, r, d, z, uv=None):
    live(b, [(l, t, z), (r, t, z), (r, d, z), (l, d, z)], uv)


def ground(model):
    b = bm.Builder('dusclops.path')
    # Preserve the path, pools of moonlight and painted contact shadows.
    # Replace the standing parts of BG3 with adjacent ground under the stones.
    rows = sorted({0, 165, *(y + dy for x, y in GRAVES for dy in (-18, 3))})
    for t, d in itertools.pairwise(rows):
        left = 0
        for x, y in sorted(GRAVES):
            if y - 18 <= t < y + 3:
                l, r = x - 7.5, x + 7.5
                rect(b, left, t, l, d, 0)
                rect(b, l, t, r, d, 0, [(l - 2, t), (l - 1, t), (l - 1, d), (l - 2, d)])
                left = r
        rect(b, left, t, 240, d, 0)
    b.finish('other', model)


def banks(model):
    b = bm.Builder('dusclops.cliffs')
    # Each station runs from the ball-facing toe to the outer edge.
    # Corners and the two slopes follow the ball centre minus its radius.
    for sign in (-1, 1):

        def station(x, y, u, v, h, ox, oy, sign=sign):
            return [(120 + sign * a, c, z) for a, c, z in [(x, y, 0), (u, v, h), (ox, oy, h)]]

        # Level rim across the full width of the back. The two quarter
        # ellipses turn the cliff and its foot together into the side wall.
        sections = [station(32, 31, 32, 14, 14, 32, 0)]
        for i in range(17):
            theta = math.pi * i / 32
            s, c = math.sin(theta), math.cos(theta)
            ox, oy = (82 + 57 * i / 8, 0) if i <= 8 else (139, 46 * (i - 8) / 8)
            sections.append(station(82 + 15 * s, 46 - 15 * c, 82 + 19 * s, 46 - 32 * c, 14, ox, oy))
        sections.extend([station(97, 80, 101, 80, 12, 139, 80), station(97, 111, 101, 111, 10, 139, 111)])
        sections += [
            station(94, 120, 99, 121, 10, 139, 122),
            station(86, 126, 91, 128, 10, 139, 193),
            station(32, 162, 37, 165, 10, 37, 193),
            station(32, 193, 37, 193, 10, 37, 193),
        ]
        for a, c in itertools.pairwise(sections):
            for j in range(2):
                face = [a[j], c[j], c[j + 1], a[j + 1]]
                if len(set(face)) >= 3:
                    live(b, list(dict.fromkeys(face)), smooth=True)
        # Extend only a plain patch of turf below the last painted row.
        rect(b, 120 + sign * 37, 193, 120 + sign * 139, 215, 10, [(120 + sign * 57, 190)] * 4)
        for low, high in ((162, 193), (193, 215)):
            x = 120 + sign * (32 if low == 162 else 37)
            top = 0 if low == 162 else 10
            live(
                b,
                [(x, low, top), (x, high, top), (x, high, -12), (x, low, -12)],
                [(x, 163), (x, 190), (x, 190), (x, 163)],
            )
        live(
            b,
            [
                (120 + sign * 32, 193, 0),
                (120 + sign * 37, 193, 10),
                (120 + sign * 37, 193, -12),
                (120 + sign * 32, 193, -12),
            ],
        )
    # Three upper stone courses and the stairway down the drain.
    for start, end, levels in [(0, 31, [14, 11, 7, 3]), (165, 193, [0, -3, -6, -9])]:
        last = levels[0]
        for i, z in enumerate(levels):
            y = start + i * (end - start) / 4
            d = start + (i + 1) * (end - start) / 4
            if last != z:
                live(
                    b,
                    [(88, y, last), (152, y, last), (152, y, z), (88, y, z)],
                    [(88, y - 2), (152, y - 2), (152, y), (88, y)],
                )
            rect(b, 88, y, 152, d, z)
            last = z
    live(b, [(88, 31, 3), (152, 31, 3), (152, 31, 0), (88, 31, 0)], [(88, 28), (152, 28), (152, 30), (88, 30)])
    solid(b, [(-4, -21), (260, -21), (260, 0), (-4, 0)], -5, 14, PALETTE[0], INK)
    solid(b, [(83, 192), (157, 192), (157, 216), (83, 216)], -15, -10, INK, INK)
    b.finish('cabinet', model)


def stones(model):
    for i, (x, y) in enumerate(GRAVES):
        b = bm.Builder(f'dusclops.gravestone.{i}')
        # Chamfered rectangular shaft, moulding, narrower stepped cap.
        # The front samples the stone's own inset and light/shadow boundary.
        last = None
        prev = None
        for w, depth, z, row in [
            (7.5, 5, 0, 1.5),
            (7.5, 5, 11, -9),
            (7, 4.5, 12, -10),
            (5, 3, 12, -11),
            (5, 3, 15, -15),
            (4, 2, 16, -16.5),
        ]:
            ring = [
                (x + u, y + v, z)
                for u, v in [
                    (-w + 1, -depth),
                    (w - 1, -depth),
                    (w, 1 - depth),
                    (w, depth - 1),
                    (w - 1, depth),
                    (1 - w, depth),
                    (-w, depth - 1),
                    (-w, 1 - depth),
                ]
            ]
            tex = [(x + (u - x) * 0.91, y + row) for u, v, _ in ring]
            if prev:
                for j in range(8):
                    live(
                        b, [prev[j - 1], prev[j], ring[j], ring[j - 1]], [last[j - 1], last[j], tex[j], tex[j - 1]]
                    )
            prev, last = ring, tex
        live(b, ring, [(x + (u - x) * 0.8, y - 16.5 + (v - y) * 0.35) for u, v, _ in ring])
        # Give the front plaque its own projecting bevel.
        base = base_uv = None
        for j, (w, low, high, depth) in enumerate([(4.3, 4.1, 10.1, 5), (3.7, 4.7, 9.5, 5.55)]):
            plate = [
                (x - w, y + depth, low),
                (x + w, y + depth, low),
                (x + w, y + depth, high),
                (x - w, y + depth, high),
            ]
            uv = [(u, y + 2 - z) for u, _, z in plate]
            if j:
                for k in range(4):
                    live(
                        b,
                        [base[k - 1], base[k], plate[k], plate[k - 1]],
                        [base_uv[k - 1], base_uv[k], uv[k], uv[k - 1]],
                    )
                live(b, plate, uv)
            base, base_uv = plate, uv
        b.finish('guides', model)


def trees(model):
    # The two foreground trunks and forked branches traced from BG1.
    b = bm.Builder('dusclops.trees')

    def limb(path):
        # Keep the forked limbs above the painted margins. Their projection
        # at the default pitch should clear the gravestones and both bats.
        prev = None
        for x, y, z, r in path:
            y += 14 if y > 115 else 10
            ring = [b.vert(x + r * math.cos(a), y, z + r * math.sin(a)) for a in np.arange(10) * math.tau / 10]
            if not prev:
                b.face(ring, INK)
            else:
                for i, col in enumerate(
                    [
                        (5, 21, 83),
                        (18, 52, 126),
                        (42, 84, 157),
                        (9, 29, 89),
                        (28, 62, 139),
                        (4, 17, 79),
                        (5, 21, 83),
                        (10, 32, 98),
                        (9, 28, 91),
                        (3, 11, 57),
                    ]
                ):
                    b.face([prev[i - 1], prev[i], ring[i], ring[i - 1]], col, smooth=True)
            prev = ring
        b.face(ring, INK)

    limb(
        [(15, -25, 26, 15), (13, 0, 26, 15), (7, 36, 23, 13), (-1, 66, 21, 10), (-5, 108, 16, 6), (-5, 139, 10, 2)]
    )
    limb([(7, 46, 22, 6), (30, 32, 26, 4), (54, 18, 28, 3), (81, 16, 30, 2.4), (107, -7, 33, 0.3)])
    limb([(36, 29, 25, 2), (44, 14, 30, 1.6), (40, 7, 31, 1), (47, 0, 32, 0.2)])
    limb(
        [
            (225, -25, 26, 15),
            (229, 0, 26, 15),
            (236, 40, 22, 12),
            (244, 94, 21, 11),
            (246, 151, 20, 10),
            (250, 194, 13, 6),
        ]
    )
    limb(
        [
            (243, 138, 20, 4),
            (218, 144, 23, 3),
            (202, 157, 24, 2.5),
            (185, 158, 25, 2),
            (173, 166, 26, 1.6),
            (160, 163, 26, 0.2),
        ]
    )
    limb([(209, 151, 24, 2), (189, 139, 26, 1.7), (185, 133, 27, 1), (179, 130, 27, 0.2)])
    b.finish('other', model)


def build(model, materials):
    bm.MATERIALS[:] = materials
    ground(model)
    banks(model)
    stones(model)
    trees(model)
    machine.build(model, bm.Builder, short=True, palette=PALETTE)
    return list(model.objects)
