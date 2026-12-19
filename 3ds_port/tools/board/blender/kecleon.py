"""Kecleon's grove. Coordinates follow the 256-wide bonus board tilemap."""

import itertools
import math
from pathlib import Path

import build_model as bm
import legendary
import machine
import numpy as np
from sapphire import disk, solid, tube

MOSS = (15, 169, 138)
BARK = (107, 62, 24)
GOLD = (246, 183, 41)
IVORY = (248, 249, 216)
INK = (27, 38, 48)
BRICK = (200, 46, 22)
POND = [
    (109, 94),
    (112, 89),
    (118, 85),
    (129, 85),
    (144, 89),
    (154, 94),
    (157, 98),
    (153, 105),
    (142, 111),
    (128, 116),
    (119, 116),
    (112, 111),
    (109, 104),
]


def prepare(data):
    # Remove baked-in obstacles and rope highlights from the sand and turf.
    # Preserve the three branching paths, grass transitions and pond print.
    art = np.array([c or MOSS for c in data['floor_original']], np.uint8).reshape(-1, 256, 3)
    y, x = np.indices(art.shape[:2])
    sand = (art[:, :, 0] > 220) & (art[:, :, 1] > 120) & (art[:, :, 2] < 160)
    water = (x >= 108) & (x <= 158) & (y >= 84) & (y <= 117) & (art[:, :, 2] > 180)
    turf = (art[:, :, 0] < 35) & (art[:, :, 1] > 105) & (art[:, :, 2] > 80) & (art[:, :, 1] > art[:, :, 2])
    art[~(sand | water | turf)] = MOSS
    art[58:84, 179:204] = [255, 209, 94]
    art[82:113, 54:80] = art[82:113, 29:55]
    art[20:53, 99:161] = art[20:53, 163:164]
    art[182:193, 88:152] = [235, 144, 61]
    data['floor_full'] = art.reshape(-1, 3).tolist()
    data['backdrop'] = list(MOSS)


def backglass(atlas, cabinet, background):
    # Reserve the original clean ground for Sharp in the lower half of
    # the top atlas. The pond has a separate live surface.
    cabinet[448:880] = cabinet[:432]
    legendary.pack_texture(cabinet, 'kecleon_ground.png', 432)
    legendary.pack_texture(atlas, 'kecleon_leaves.png')
    # Inset the original catch portrait in a sunlit green marquee.
    title = cabinet[900:1020, :200]
    y, x = np.mgrid[:120, :200]
    a = np.arctan2(y - 58, x - 151)
    r = np.hypot(y - 58, x - 151)
    glow = np.maximum(0, 1 - r / 97)
    burst = glow * (0.8 + 0.2 * np.cos(18 * a))
    panel = atlas[900:1020, :200]
    panel[:] = np.stack((8 + 135 * burst, 63 + 170 * burst, 50 + 40 * glow), axis=-1)
    zigzag = abs((x % 40) - 20) * 0.69
    panel[abs(y - 93 - zigzag) < 5] = GOLD
    panel[abs(y - 93 - zigzag) < 3] = BRICK
    panel[(r > 39) & (r < 41)] = IVORY
    if background is None:  # (only what is ours)
        return
    # Keep the logo's outlines, replacing just the blue radial background.
    rows = np.linspace(0, 119, 72).astype(int)[:, None]
    cols = np.linspace(0, 199, 119).astype(int)
    mask = ~background[rows, cols]
    panel[18:90, :119][mask] = title[rows, cols][mask]
    # The catch sprite is tiled in four hardware objects (32+16 each way).
    path = Path(__file__).resolve().parents[4] / 'graphics/mon_catch_sprites/catch_mon_58_kecleon_0'
    raw = np.fromfile(path.with_suffix('.4bpp'), np.uint8)
    tiles = np.stack((raw % 16, raw // 16), axis=1).reshape(36, 8, 8)
    order = np.block(
        [
            [np.arange(16).reshape(4, 4), np.arange(16, 24).reshape(4, 2)],
            [np.arange(24, 32).reshape(2, 4), np.arange(32, 36).reshape(2, 2)],
        ]
    )
    palette = np.fromfile(path.with_suffix('.gbapal'), '<u2').astype(np.int32)
    rgb = np.array([(palette >> n) & 31 for n in (0, 5, 10)]).T * 255 // 31
    sprite = rgb[tiles[order].transpose(0, 2, 1, 3).reshape(48, 48)]
    sprite = sprite[np.linspace(0, 47, 94).round().astype(int)[:, None], np.linspace(0, 47, 94).round().astype(int)]
    mask = np.any(sprite != sprite[0, 0], axis=2)
    panel[10:104, 106:200][mask] = sprite[mask]


def banks(model):
    b = bm.Builder('grove.floor')
    # A shallow physical recess masks live ripples and reflections.
    outer = [(-4, 0), (260, 0), (260, 192), (-4, 192)]
    rings = [[(x, y, b.vert(x, y, 0)) for x, y in loop] for loop in [outer, POND]]
    b.cap(rings, 0, IVORY, material=0, textured=True)
    low = [b.vert(x, y, -1.2) for x, y in POND]
    b.strip(low, [p[2] for p in rings[1]], (214, 143, 59), flip=True)
    b.face(low, IVORY, material=3, textured=True)
    b.finish('other', model)
    b = bm.Builder('grove.banks')
    # Follow the outer play boundary and the two kickers down to the pivots.
    edge = [
        (-4, -2),
        (260, -2),
        (260, 193),
        (151, 193),
        (151, 161),
        (194, 132),
        (212, 119),
        (216, 112),
        (216, 43),
        (211, 36),
        (203, 32),
        (39, 32),
        (32, 35),
        (26, 41),
        (24, 49),
        (24, 111),
        (27, 118),
        (34, 125),
        (88, 161),
        (88, 193),
        (-4, 193),
    ]
    for z0, z1, col, side, bevel in [
        (-6, 8, (135, 58, 18), (85, 40, 16), 1),
        (8, 12, (0, 148, 121), (163, 73, 25), 1.4),
        (12, 14, (15, 191, 155), (0, 128, 96), 1),
    ]:
        solid(b, edge, z0, z1, col, side, bevel)
    solid(b, [(-4, -22), (260, -22), (260, 2), (-4, 2)], -4, 17, (11, 101, 64), INK)
    # The return trough is below the gap between the flippers.
    solid(b, [(-4, 192), (260, 192), (260, 214), (-4, 214)], -14, -9, INK, INK)
    for l, r in [(-4, 88), (151, 260)]:
        solid(b, [(l, 190), (r, 190), (r, 208), (l, 208)], -5, 13, (9, 113, 95), INK)
    for v in (179, 185, 191):
        solid(b, [(88, v), (151, v), (151, v + 2), (88, v + 2)], -0.25, 0.2, (193, 105, 44), BARK, 0.1)
    b.finish('cabinet', model)


def fence(model):
    b = bm.Builder('grove.fence')
    for side in (-1, 1):
        x = 120 + side * 108
        inner = 120 + side * 53
        posts = [(x, 1), (x, 53), (x, 123), (inner, 165), (inner, 199)]
        for u, v in posts:
            disk(
                b,
                u,
                v,
                [(4, 14, BARK), (3.8, 15, BRICK), (3.7, 25, BRICK), (3.4, 26, (255, 101, 46)), (2.4, 26.6, GOLD)],
                10,
            )
        for (u, v), (s, t) in itertools.pairwise(posts):
            tube(b, np.array([[u, v, 22], [(u + s) / 2, (v + t) / 2, 21], [s, t, 22]], float), 1.15, IVORY, 8)
    b.finish('other', model)


def obstacles(model):
    b = bm.Builder('grove.boulder')
    rng = np.random.default_rng(38)
    last = None
    for radius, z, dx, palette in [
        (1, 0, 0, ()),
        (0.97, 7, 0, [(132, 79, 14), (164, 99, 17), (106, 62, 18)]),
        (0.75, 16, 1, [(214, 146, 52), (243, 192, 87), (180, 116, 34)]),
        (0.41, 21, 3, [(252, 218, 122), (221, 168, 75), (251, 195, 96)]),
    ]:
        ring = [
            b.vert(185 + dx + radius * 11 * math.cos(a), 77 + radius * 8 * math.sin(a), z * rng.uniform(0.85, 1.1))
            for a in np.arange(10) * math.pi / 5
        ]
        if last:
            for i in range(10):
                b.face([last[i - 1], last[i], ring[i]], palette[i % 3])
                b.face([last[i - 1], ring[i], ring[i - 1]], palette[(i + 1) % 3])
        last = ring
    b.face(last, (255, 216, 130))
    b.finish('other', model)
    b = bm.Builder('grove.sign')

    def panel(x, z, d=0):
        return [x, 104 - 0.32 * (x - 49) + d, z * 1.28]

    for x in (49, 70):
        tube(b, np.array([panel(x, 0), panel(x, 22)]), 1.55, (211, 214, 224), 8)
    for d, shade in [(-1, INK), (1, (152, 151, 177)), (1.4, IVORY)]:
        inset = 1 if d > 1 else 0
        ring = [
            b.vert(*panel(x, z, d))
            for x, z in [
                (49 + inset, 21 - inset),
                (70 - inset, 21 - inset),
                (70 - inset, 6 + inset),
                (49 + inset, 6 + inset),
            ]
        ]
        if d < 0:
            b.face(ring, shade)
        else:
            b.strip(last, ring, shade)
        last = ring
    b.face(last, IVORY)
    for path in [
        [(53, 11), (53, 16), (55, 16), (56, 12), (57, 16), (59, 16), (59, 11)],
        [(61, 16), (66, 16), (65, 13), (62, 13), (63, 11), (66, 11)],
    ]:
        tube(b, np.array([panel(x, z, 1.8) for x, z in path]), 0.65, (218, 51, 75))
    b.finish('other', model)


def trunk(model, x, y, z, size, phase):
    b = bm.Builder('grove.trunk')
    # The buttress roots taper into the longitudinal folds in the bark.
    n = 72
    last = None
    for h, radius, flare in [
        (-1, 15, 11), (1, 15, 10), (3, 14, 8), (6, 13, 5),
        (11, 12, 2.8), (18, 12, 1.5), (26, 13, 1), (33, 15, 1.3), (38, 17, 2),
    ]:
        ring, colours = [], []
        for i in range(n):
            a = i * math.tau / n
            grain = 6 * a + phase + .055 * h + .42 * math.sin(3 * a + phase)
            root = (.5 + .5 * math.cos(grain)) ** 2 * (.85 + .15 * math.sin(4 * a + phase))
            r = size * (radius + root * flare + .6 * math.sin(5 * a + phase + h * .11))
            ring.append(b.vert(x + r * math.cos(a) + size * math.sin(h * .15),
                               y + .69 * r * math.sin(a), z + h * size))
            light = (.79 + .18 * math.sin(grain + .8) + .09 * math.cos(2 * grain + h * .09)
                     + .08 * math.sin(19 * a) - .08 * math.cos(a) - .15 * (h > 26))
            colours.append(tuple(min(255, round(v * light)) for v in (251, 193, 72)))
        if last:
            for i in range(n):
                b.face([last[i-1], last[i], ring[i], ring[i-1]], colours[i], smooth=True)
        last = ring
    b.face(last, BARK)
    b.finish('other', model)


def crown(model, x, y, z, size, phase, moving, rng):
    b = bm.Builder('grove.crown')
    # A single curved surface keeps the painted leaf veins continuous from
    # the crown to the drooping edge, even where boughs meet.
    width = 43 if moving else 37
    depth = 25
    count = 96
    offset = rng.uniform(.44, .56)
    flip = -1 if phase > 1.6 else 1

    def patch(points, shade):
        f = b.face([b.vert(x + size * u, y + size * v, z + size * w) for u, v, w in points],
                   (shade, shade, shade), material=2, smooth=True)
        for loop, (u, v, w) in zip(f.loops, reversed(points)):
            # Project on a tilted plane facing the player. Keep one scale
            # throughout the tree instead of stretching each branch to fit.
            s = .5 + flip * u / (width * 2.32)
            t = offset + (.71 * v - .71 * (w - 39)) / 89
            loop[b.uv].uv = (s, 1 - .5 * t)

    # Uneven sprays of leaves hang from a gently lobed dome. Share each
    # tip's length between the edge and the tucked-under closing rings.
    tips = rng.uniform(2.4, 5.2, count // 3)
    last = None
    for radius, h, fringe, shade in [
        (.12, 57, 0, 248), (.32, 55, 0, 250), (.56, 51, 0, 245),
        (.75, 46, 0, 234), (.89, 40, 0, 222), (.97, 34, .1, 202),
        (.99, 30, .45, 184), (.97, 28, 1, 155), (.86, 28, .5, 120),
        (.57, 29, 0, 88), (.27, 30, 0, 82),
    ]:
        ring = []
        for i in range(count):
            a = math.tau * i / count
            lobe = math.sin(5 * a + phase) + .55 * math.sin(8 * a - phase)
            tip = tips[i // 3] if i % 3 == 1 else 0
            r = radius * (1 + .044 * lobe) + fringe * tip / 95
            u = width * r * math.cos(a)
            v = depth * r * math.sin(a)
            w = h + radius * (1.7 * lobe + .8 * math.sin(13 * a)) - fringe * tip
            ring.append((u, v, w))
        if last:
            for i in range(count):
                patch([last[i-1], last[i], ring[i], ring[i-1]], shade)
        else:
            patch(ring, shade)
        last = ring
    obj = b.finish('other', model)
    if moving:
        obj['canopy'] = True


def woodland(model):
    rng = np.random.default_rng(26)
    for i, (x, y, z, size) in enumerate([
        (120, 35, 0, 1.15), (10, 37, 14, .74), (235, 82, 14, .81),
        (22, 180, 14, .82), (218, 180, 14, .84),
    ]):
        trunk(model, x, y, z, size, i*.85)
        crown(model, x, y, z + 4 * size, size, i * .85, i == 0, rng)
    b = bm.Builder('grove.plants')
    # Small folded leaves under the flowers and at the roots.
    for x, y in [
        (8, 73),
        (9, 92),
        (10, 115),
        (215, 14),
        (247, 139),
        (14, 147),
        (39, 180),
        (54, 189),
        (192, 187),
        (211, 166),
        (238, 108),
        (247, 45),
        (8, 160),
    ]:
        for i in range(10):
            a = i * math.tau / 10
            dx, dy = math.cos(a), math.sin(a)
            length = rng.uniform(6, 12)
            root = b.vert(x, y, 14)
            ridge = b.vert(x + 4 * dx, y + 4 * dy, 18)
            tip = b.vert(x + length * dx, y + length * dy, rng.uniform(14, 17))
            for sign, col in [(-1, (11, 109, 48)), (1, (117, 196, 44))]:
                edge = b.vert(x + 5 * dx + sign * 2 * dy, y + 5 * dy - sign * 2 * dx, 15.7)
                b.face([root, ridge, edge], col)
                b.face([ridge, tip, edge], col)
    b.finish('other', model)
    b = bm.Builder('grove.blossoms')
    for x, y in [(8, 70), (11, 82), (9, 93), (210, 12), (222, 14), (247, 139), (14, 147)]:
        for i in range(5):
            a = i * math.tau / 5
            disk(
                b,
                x + 3.1 * math.cos(a),
                y + 3.1 * math.sin(a),
                [(2.9, 14, (154, 28, 116)), (2.4, 17, (255, 57, 169)), (1, 18, (255, 151, 202))],
                6,
            )
        disk(b, x, y, [(2, 16, GOLD), (1.6, 19, IVORY)], 7)
    b.finish('other', model)


def build(model, materials):
    bm.MATERIALS[:] = materials
    banks(model)
    fence(model)
    obstacles(model)
    woodland(model)
    machine.build(model, bm.Builder, short=True)
    return list(model.objects)
