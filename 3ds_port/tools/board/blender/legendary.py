"""Shared 280-unit cabinet, basin and mineral clusters for Kyogre and Groudon."""

import itertools
import math
from pathlib import Path

import art
import bpy
import build_model as bm
import numpy as np
from sapphire import solid
from shape import distance

WHITE = (255, 255, 255)


def layer(name, number):
    stage = Path(__file__).resolve().parents[4] / 'graphics/stage' / name
    tiles = (stage / f'{name}_board_bg_tiles.4bpp').read_bytes()
    palette = 'groudon_lava' if name == 'groudon' else 'kyogre_board'
    return art.compose(
        stage / f'{name}_board_bg{number}_tilemap.bin',
        lambda r, c, t: tiles[t * 32 : t * 32 + 32],
        art.palette(stage / f'{palette}.gbapal'),
        32,
    )


def pack_texture(atlas, filename, rows=512):
    # The atlas stores display RGB, so avoid Blender's sRGB-to-linear conversion.
    image = bpy.data.images.load(str(Path(__file__).with_name(filename)))
    image.colorspace_settings.name = 'Non-Color'
    image.scale(512, rows)
    pixels = np.array(image.pixels[:], dtype=np.float32).reshape(rows, 512, 4)[::-1, :, :3]
    atlas[:rows] = np.rint(pixels * 255).astype(np.uint8)
    bpy.data.images.remove(image)


def surface(b, points, gradient=None):
    f = b.face(
        [b.vert(*p) for p in points], WHITE, material=3 if gradient is not None else 2, textured=True, smooth=True
    )
    for loop in f.loops:
        p = loop.vert.co
        u, v = p.x + 8, -p.y
        if gradient is None:
            # BG3 repeats after row 255. Preserve the water tile frequency.
            loop[b.uv].uv = (u / 256, 1 - v / 512)
            continue
        # Bleed the bank texture a few texels down its submerged edge.
        # The shoreline itself stays at the original zero contour.
        dy, dx = gradient
        i, j = min(255, int(v)), min(255, int(u))
        reach = max(0, 3.2 - 0.45 * p.z) / max(1, math.hypot(dx[i, j], dy[i, j]))
        u += dx[i, j] * reach
        v += dy[i, j] * reach
        if u > 255.5:
            u = 511 - u
        if v > 255.5:
            v = 511 - v
        loop[b.uv].uv = (np.clip(u, 0.5, 255.5) / 256, 1 - np.clip(v, 0.5, 255.5) / 512)


def basin(model, name, palette, layer):
    # The playfield runs through the upper channel and out under the flippers.
    b = bm.Builder(f'{name}.floor')
    surface(b, [(0, 0, 0), (240, 0, 0), (240, 256, 0), (0, 256, 0)])
    surface(b, [(0, 256, 0), (240, 256, 0), (240, 280, -7), (0, 280, -7)])
    b.finish('other', model)['live_bg3'] = True

    # Use the actual transparent channel as the zero contour. The raised
    # shelf recedes gently into the banks. Pick out the individual rocks
    # from the highlights of the original tile art, below the flat rim.
    land = np.array([p is not None for row in layer for p in row])
    depth = np.array(distance(~land, 256, 256)) - np.array(distance(land, 256, 256))
    depth = depth.reshape(256, 256)
    gradient = np.gradient(depth)
    red = np.array([[p[0] if p else 0 for p in row] for row in layer])
    z = np.clip(depth * 1.15, -4, 12)
    z += np.clip(1 - abs(depth - 11) / 10, 0, 1) * (red - 112) / 26
    b = bm.Builder(f'{name}.shore')
    xs = [-5, *range(0, 249, 4), 261]
    for x, right in itertools.pairwise(xs):
        for y in range(0, 280, 4):
            points = [
                (a, v, z[min(v, 255), min(a + 8, 255)])
                for a, v in [(x, y), (right, y), (right, y + 4), (x, y + 4)]
            ]
            if max(p[2] for p in points) > 0:
                surface(b, points, gradient)
    b.finish('cabinet', model)
    b = bm.Builder(f'{name}.header')
    solid(b, [(-5, -21), (261, -21), (261, 0), (-5, 0)], -5, 12, palette[0], (7, 14, 39))
    b.finish('cabinet', model)


def crystals(model, name, colours):
    # The four 24x24 sprite groups share the same three-prism silhouette.
    # Their anchor is the foot of the cluster, not the top of the tallest tip.
    b = bm.Builder(f'{name}.crystals')
    for x, y in [(227, 76), (5, 92), (235, 196), (19, 228)]:
        for dx, dy, lean, rise, radius in [(-2, 0, -8, 17, 4.7), (1, -1, 6, 12, 4), (1, 3, 7, 5, 3.2)]:
            root = np.array([x + dx, y + dy, 10.0])
            axis = np.array([lean, -3, rise])
            side = np.array([rise, 0, -lean], float)
            side /= np.linalg.norm(side)
            front = np.cross(axis, side)
            front /= np.linalg.norm(front)
            rings = []
            for t, r in [(0, 0.64), (0.68, 1)]:
                rings.append(
                    [
                        b.vert(*(root + axis * t + radius * r * (side * math.cos(a) + front * math.sin(a))))
                        for a in np.arange(6) * math.tau / 6
                    ]
                )
            tip = b.vert(*(root + axis))
            lo, hi = rings
            for i, colour in enumerate(colours):
                b.face([lo[i - 1], lo[i], hi[i], hi[i - 1]], colour)
                b.face([hi[i - 1], hi[i], tip], colours[(i + 1) % 6])
    b.finish('other', model)['crystals'] = True
