"""Where each face of Ruby's shop is on its paintable sheet.

The shop's meshes carry one colour a face. On export each face gets its place
on one square sheet instead (scene.py), so that the shop can be painted by
hand; switch_port/scripts/shop_art.py makes the sheet: today's colours from
the triangles written here, or the painted picture.

Sheet pixels are those of the painting (SIZE a side, y down). The parts are
laid out as someone would draw them: the wall and its cornice unrolled with
the door in the middle, the dome from above with the front down, and the
doors, a window, the entrance and the sign's two faces seen from the front.
Faces that only close a solid (edges, backs) share plain squares.
"""
import json
import math

SIZE = 2048
SHOP = 'shop.'
# The door's half width about the drum's axis, and the sill (build_model.py's
# place_shop builds the shop about the drum, with y towards the door).
ARC = math.pi / 8

# The unrolled wall: heights where its profile turns, and the length up the
# profile to there (radius and height of each ring).
RINGS = [(29.5, 12.8), (32, 24), (32.5, 32), (32.5, 72), (35, 73), (36.5, 75), (36.5, 81), (35.7, 83), (34.7, 83.3)]
WALL = (8, 8, 2032, 708)
DOME = (416, 1140, 400)
DOOR, DOOR_SCALE = (16, 1556, 480, 480), 16
WINDOWS, WINDOW_SCALE = [(840, 740, 312, 334), (840, 1090, 312, 334)], 22
ENTRANCE, ENTRANCE_SCALE = (520, 1556, 366, 470), 10
# The sign's faces: a crop of the original's 64 x 40 picture (x0, y0, width,
# height), SIGN_SCALE sheet pixels each of its own.
SIGN_CROP, SIGN_SCALE = (9, 4, 54, 34), 16
SIGNS = [(1176, 736, 864, 544), (1176, 1296, 864, 544)]
SQUARE = 96
SQUARES = {'metal': (1176, 1880), 'dark metal': (1296, 1880), 'sign edge': (1416, 1880)}

PARTS = {
    'wall': (WALL, 'Wall and cornice, unrolled. The door is in the middle, the back at both ends'),
    'dome': ((DOME[0] - DOME[2], DOME[1] - DOME[2], 2 * DOME[2], 2 * DOME[2]), 'Dome from above, its front down'),
    'door': (DOOR, 'Doors (both leaves, closed) and lintel'),
    'window left': (WINDOWS[0], 'Left window'),
    'window right': (WINDOWS[1], 'Right window'),
    'entrance': (ENTRANCE, 'Inside the doors: left side, back, right side; floor below'),
    'sign shop': (SIGNS[0], 'Sign: SHOP face'),
    'sign evo': (SIGNS[1], 'Sign: EVO face'),
}


def _along(z):
    """How far up the wall's profile a height is, from 0 to 1."""
    lengths = [0.]
    for (r0, z0), (r1, z1) in zip(RINGS, RINGS[1:]):
        lengths.append(lengths[-1] + math.hypot(r1 - r0, z1 - z0))
    for i in range(len(RINGS) - 1):
        z0, z1 = RINGS[i][1], RINGS[i + 1][1]
        if z <= z1 or i == len(RINGS) - 2:
            t = min(1., max(0., (z - z0) / (z1 - z0)))
            return (lengths[i] + t * (lengths[i + 1] - lengths[i])) / lengths[-1]


def _place(name, points):
    """The part a face is on and its corners there. points: (x, y, z), x to
    the right and y towards whoever faces the door."""
    radius = [math.hypot(x, y) for x, y, _ in points]
    angle = [math.atan2(x, y) for x, y, _ in points]
    zs = [z for _, _, z in points]
    if name.startswith('shop.dome'):
        out = []
        for x, y, z in points:
            u, v = x / 34.7, (y + 2) / 26.7
            flat = math.hypot(u, v)
            r = DOME[2] * (1 - min(1., math.atan2(max(0., z - 83.3) / 28, flat) / (math.pi / 2)))
            out.append((DOME[0] + (r * u / flat if flat > 1e-6 else 0),
                        DOME[1] + (r * v / flat if flat > 1e-6 else 0)))
        return 'dome', out
    if name.startswith('shop.windows'):
        side = angle[0] > 0
        x0, y0, w, h = WINDOWS[side]
        centre = .93 if side else -.93
        return ('window right' if side else 'window left',
                [(x0 + w / 2 + (a - centre) * 33 * WINDOW_SCALE, y0 + h / 2 - (z - 45) * WINDOW_SCALE)
                 for a, z in zip(angle, zs)])

    def on_door():
        x0, y0, w, h = DOOR
        return 'door', [(x0 + w / 2 + a * 32.5 * DOOR_SCALE, y0 + h - (z - 32) * DOOR_SCALE)
                        for a, z in zip(angle, zs)]
    if name.startswith('shop.door'):
        outer = min(radius) > 29.9 and max(angle) - min(angle) > 1e-3 and max(zs) - min(zs) > 1e-3
        if outer:
            return on_door()
        ends = max(angle) - min(angle) < 1e-3
        return 'dark metal' if ends else 'metal', None
    if name.startswith('shop.body'):
        x0, y0, w, h = ENTRANCE
        sill = 32
        s = ENTRANCE_SCALE
        if max(zs) - min(zs) < .05 and max(zs) < sill + .2:
            return 'entrance', [(x0 + w / 2 + x * s, y0 + 27 * s + (y - 14) * s) for x, y, _ in points]
        if max(radius) < 17:
            return 'entrance', [(x0 + w / 2 + a * 16 * s, y0 + (sill + 26 - z) * s) for a, z in zip(angle, zs)]
        if min(radius) < 17:  # a side: from the back out to the doors' track
            side = 1 if angle[0] > 0 else -1
            return 'entrance', [(x0 + w / 2 + side * (ARC * 16 + r - 16) * s, y0 + (sill + 26 - z) * s)
                                for r, z in zip(radius, zs)]
        if max(zs) - min(zs) < .05 or (max(angle) - min(angle) < 1e-3 and min(radius) > 30):
            return 'metal', None  # the lintel's underside, the slots of the track
        if max(radius) > 32.9 and max(abs(a) for a in angle) < ARC + .06 and min(radius) > 32.9:
            return on_door()  # lintel and door posts
    # The drum: a ring's corner at the very back belongs to both ends.
    middle = math.atan2(sum(x for x, _, _ in points), sum((y + 2 if z > 70 else y) for _, y, z in points))
    x0, y0, w, h = WALL
    out = []
    for x, y, z in points:
        a = math.atan2(x / (1 if z < 70 else _reach(z)), (y + 2) / (_reach(z) - 8) if z > 70 else y)
        a = middle + math.remainder(a - middle, math.tau)
        out.append((x0 + w / 2 + a / math.pi * w / 2, y0 + h * (1 - _along(z))))
    return 'wall', out


def _reach(z):
    """The wall's radius at a height (its eaves recede: place_shop's ring)."""
    for (r0, z0), (r1, z1) in zip(RINGS, RINGS[1:]):
        if z <= z1:
            return r0 + (r1 - r0) * max(0., (z - z0) / (z1 - z0))
    return RINGS[-1][0]


TRIANGLES = []


def place(name, corners, colours):
    """Texture coordinates of one triangle of the shop. corners: in the
    shop's own frame, y towards the door; colours: its three corners'. Kept
    for write()."""
    part, spots = _place(name, corners)
    if spots is None:
        x, y = SQUARES[part]
        spots = [(x + SQUARE / 2, y + SQUARE / 2)] * 3
    TRIANGLES.append([part, [[round(c, 3) for c in p] for p in spots], [list(c) for c in colours]])
    return [(x / SIZE, 1 - y / SIZE) for x, y in spots]


def write(path, sign):
    """The sheet's layout and the triangles with their colours, in the order
    they were modelled (what is in relief comes after what it covers)."""
    json.dump({'size': SIZE, 'parts': {k: {'box': box, 'text': text} for k, (box, text) in PARTS.items()},
               'squares': SQUARES, 'square': SQUARE, 'signs': SIGNS, 'sign_crop': SIGN_CROP,
               'sign_scale': SIGN_SCALE, 'sign': sign, 'triangles': TRIANGLES}, open(path, 'w'))
