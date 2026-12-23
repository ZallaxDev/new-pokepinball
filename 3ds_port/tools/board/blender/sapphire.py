"""Sapphire in board pixels. The two wire pages share the same XY origin."""

import itertools
import math

import build_model as bm
import machine
import numpy as np

STEEL = (92, 102, 122)
SILVER = (201, 212, 224)
WHITE = (248, 253, 255)
DARK = (39, 43, 62)
RED = (222, 21, 33)
GOLD = (249, 203, 38)
BLUE = (17, 111, 223)
# Stations between opposite collision samples on topramp (depth 2) and
# hatchexitramp (depth 3). The upper return joins the left run at (86,54).
# Z is the rolling surface, before adding the ball's radius.
ROUTES = (
    (
        2,
        [
            (49, 237, 0),
            (44, 225, 2),
            (33, 208, 10),
            (24, 184, 22),
            (20, 153, 31),
            (23, 121, 34),
            (31, 94, 37),
            (49, 72, 40),
            (68, 60, 43),
            (86, 54, 45),
            (105, 54, 45),
            (128, 60, 40),
            (145, 72, 27),
            (155, 91, 12),
            (157, 111, 4),
            (157, 136, 0),
        ],
    ),
    (
        2,
        [
            (184, 233, 0),
            (191, 219, 3),
            (206, 202, 12),
            (224, 184, 24),
            (236, 167, 30),
            (240.5, 147, 32),
            (240.5, 114, 37),
            (240.5, 66, 38),
            (237, 51, 40),
            (226, 40, 42),
            (210, 36, 44),
            (195, 40, 45),
            (183, 52, 46),
            (179, 66, 47),
            (184, 82, 48),
        ],
    ),
    (
        3,
        [
            (184, 82, 48),
            (196, 92, 50),
            (210, 95, 52),
            (226, 91, 54),
            (236, 80, 56),
            (239, 65, 58),
            (234, 50, 60),
            (221, 38, 61),
            (202, 33, 61),
            (175, 33, 59),
            (146, 36, 53),
            (119, 42, 46),
            (98, 49, 45.7),
            (86, 54, 45),
        ],
    ),
)
LAUNCH = [
    (242, 410, 0),
    (242, 255, 0),
    (242, 245, 1),
    (242, 225, 7),
    (242, 185, 23),
    (242, 165, 31),
    (240.5, 147, 32),
]
lanes = []


def prepare(path, data):
    bm.load(path)
    # Keep the header print and apron. The raised hardware has its own
    # geometry, so erase the wire highlights and machine from the blue fascia.
    art = data['floor_original'][:]
    for y in range(84):
        for x in range(256):
            i = y * 256 + x
            c = art[i] or data['backdrop']
            if (y < 82 and x > 155) or (x >= 229 and y < 150):
                art[i] = [0, 108, 214]
            elif y < 83 and c[0] > 65 and max(c) - min(c) < 40 and (x > 98 or y > 52):
                art[i] = [16, 107, 206] if y < 45 else data['backdrop']
    # Do not project the original wire drawing onto the horizontal apron.
    for y in range(84, 172):
        for x in range(256):
            if (y < 114 and x < 67) or x > 226 or (y < 106 and x > 180):
                art[y * 256 + x] = data['backdrop']
    # The cabinet UVs wrap down the chamfer. Extend the blue beyond
    # the white keyline so the sand and arrow tips stay on the floor.
    for y in range(209, 311):
        for columns in (range(58), range(224, 182, -1)):
            white = False
            for x in columns:
                i = y * 256 + x
                if art[i] == [255, 255, 255]:
                    white = True
                elif white:
                    art[i] = [0, 99, 189]
    data['floor_full'] = art
    rock = data['floor_original'][:]
    for y in range(164, 186):
        for x in range(147, 161):
            rock[y * 256 + x] = rock[y * 256 + 162]
    data['ramp_full'] = rock


def export_lanes(lines):
    lower = sum(len(p) - 1 for layer, p in lanes if layer == 2)
    lines.append(f'#define SAPPHIRE_UPPER_START {lower}')
    lines.append(f'#define SAPPHIRE_LAUNCH_START {sum(len(p) - 1 for _, p in lanes)}')
    lines.append('static const float kSapphireRails[][2][3] = {')
    for _, path in lanes + [(0, LAUNCH)]:
        for a, b in itertools.pairwise(path):
            lines.append('    {{{{{:.3f},{:.3f},{:.3f}}},{{{:.3f},{:.3f},{:.3f}}}}},'.format(*a, *b))
    lines.append('};')
    # The live sign sprite shares the glass transform, down to its last row.
    lines.append('static const float kSapphireGlass[4][3] = {')
    for x, y in ((16, 132), (80, 132), (80, 172), (16, 172)):
        lines.append('    {%.4f, %.4f, %.4f},' % monitor_point(x, y, 61))
    lines.append('};')


def solid(b, loop, bottom, top, colour, side, bevel=1, art=False):
    rings = bm.prism(b, loop, [], lambda x, y: 10, bottom, top, colour, side, bevel)
    b.cap(rings, top, colour, material=2 if art else 1, textured=art)


def disk(b, x, y, profile, n=24):
    last = None
    for r, z, col in profile:
        ring = [b.vert(x + r * math.cos(j * math.tau / n), y + r * math.sin(j * math.tau / n), z) for j in range(n)]
        if last:
            b.strip(last, ring, col, smooth=True)
        last = ring
    b.face(last, col)


def tube(b, path, radius, colour, count=6):
    last = None
    for i, p in enumerate(path):
        tangent = path[min(i + 1, len(path) - 1)] - path[max(i - 1, 0)]
        across = np.array([-tangent[1], tangent[0], 0.0])
        if not np.linalg.norm(across):
            across = np.array([1.0, 0.0, 0.0])
        across /= np.linalg.norm(across)
        up = np.cross(tangent, across) / np.linalg.norm(tangent)
        ring = [
            b.vert(*(p + radius * (math.cos(a) * across + math.sin(a) * up)))
            for a in np.arange(count) * math.tau / count
        ]
        if last:
            b.strip(last, ring, colour, smooth=True)
        else:
            b.face(ring, colour)
        last = ring
    b.face(last, colour)


def rails(model, catmull):
    lanes.clear()
    for layer, points in ROUTES:
        path = np.array(catmull(points, 5))
        lanes.append((layer, path))
        # Inside the housing the ball follows the concealed channel.
        # End the exposed wires inside each sleeve.
        if layer == 3:
            path = path[path[:, 0] <= 175]
        elif points[0][0] > 100:
            path = path[path[:, 1] >= 94]
        b = bm.Builder('wire.' + ('upper' if layer == 3 else 'left' if points[0][0] < 100 else 'right'))
        centres = path.copy()
        centres[:, 1] += centres[:, 2] * bm.PROJECT
        delta = np.gradient(centres, axis=0)
        normal = np.stack([-delta[:, 1], delta[:, 0], np.zeros(len(path))], axis=1)
        normal /= np.linalg.norm(normal, axis=1)[:, None]
        # Two runners touch the sphere from below. The outer wires keep
        # its equator inside the turn. Leave the merge open at the fork.
        runners = centres.copy()
        slope = delta[:, 2] / np.linalg.norm(delta[:, :2], axis=1)
        runners[:, 2] += 7.5 - math.sqrt((7.5 + 1.15) ** 2 - 3.6**2) * np.sqrt(1 + slope**2)
        # At the two-way fork a ball on either runner also sweeps the
        # inside wire of the other branch. Sink the short shared section.
        runners[:, 2] -= 0.9 * np.clip(1 - abs(path[:, 0] - 98) / 14, 0, 1)
        runners[:, 2] -= 1.35 * np.clip(1 - np.hypot(path[:, 0] - 236, path[:, 1] - 170) / 15, 0, 1)
        for side in (-1, 1):
            tube(b, runners + side * 3.6 * normal, 1.15, SILVER)
            guard = centres + side * 9 * normal + [0, 0, 5]
            if layer == 3:
                guard = guard[:-9] if side == -1 else guard[:-2]
            elif points[0][0] > 100 and side == 1:
                # The launch wire takes over from the outer turn.
                # Turn into the inner launch guard under the fork, leaving
                # enough space alongside the incoming ball from either lane.
                turn = guard[path[:, 1] > 195]
                join = catmull([tuple(turn[-1]), (227, 210, 19), (232, 216, 17),
                                (233, 225 + 7 * bm.PROJECT, 12)], 2)
                tube(b, np.vstack((turn[:-1], join)), 1.15, WHITE)
                guard = guard[path[:, 1] <= 147]
            elif points[0][0] < 100 and side == -1:
                guard = guard[(path[:, 0] < 77) | (path[:, 0] > 132)]
                split = np.argmax(np.diff(guard[:, 0])) + 1
                tube(b, guard[:split], 1.15, WHITE)
                guard = guard[split:]
            tube(b, guard, 1.15, WHITE)
        for i in range(2, len(path) - 1, 6):
            if (80 < path[i, 0] < 134) or (layer == 2 and 221 < path[i, 0] and 150 < path[i, 1] < 196):
                continue
            tube(
                b,
                np.array(
                    [
                        runners[i] + u * normal[i] + [0, 0, h]
                        for u, h in [(-9, 5), (-9, 0), (-6, -2), (6, -2), (9, 0), (9, 5)]
                    ]
                ),
                0.95,
                STEEL,
            )
        obj = b.finish('ramps', model)
        obj['lane_projection'] = bm.PROJECT


def chute(model):
    # The launch channel feeds the straight before the spiral. The
    # right-hand entrance joins from below, through the gap in the guard.
    b = bm.Builder('wire.launch')
    for offset in (-3.6, 3.6, -9, 9):
        dz = 5 if abs(offset) == 9 else -1.35
        path = [[x + offset, y + z * bm.PROJECT, z + (max(-0.25, dz) if y >= 255 else dz)] for x, y, z in LAUNCH]
        if offset == -9:
            path = path[:-3]
        tube(b, np.array(path, float), 1.1, SILVER)
    for y, z in [(365, 0), (302, 0), (245, 1), (225, 7)]:
        tube(
            b,
            np.array(
                [
                    [233, y + z * bm.PROJECT, z + 5],
                    [233, y + z * bm.PROJECT, z - 2],
                    [251, y + z * bm.PROJECT, z - 2],
                    [251, y + z * bm.PROJECT, z + 5],
                ],
                float,
            ),
            1,
            STEEL,
        )
    b.finish('other', model)


def basket(model):
    """The Seedot cradle sits on the blue apron. Keep the centre hollow."""
    b = bm.Builder('seedot.basket')
    cx, cy = 26, 313
    shadow, bark, cane, straw = (74, 42, 38), (150, 88, 59), (245, 180, 129), (255, 224, 172)

    def point(a, radius, z):
        return (cx + radius * math.cos(a), cy + radius * math.sin(a), z)

    # A level circular lip and a shallow bowl, with room for three caps.
    last = None
    for radius, z, shade in [(10, 13, shadow), (11, 14, bark), (13.5, 17, bark),
                              (15.4, 21.5, bark), (15.4, 23, cane), (14.2, 23, straw),
                              (14.1, 21.4, shadow)]:
        row = [b.vert(*point(i * math.tau / 48, radius, z)) for i in range(48)]
        if last:
            b.strip(last, row, shade, smooth=True)
        last = row
    b.face(last, shadow)
    # Opposite diagonal reeds alternate over and under at each crossing.
    for i in range(20):
        for direction in (-1, 1):
            path = []
            for t in np.linspace(0, 1, 7):
                a = (i + direction * t) * math.tau / 20
                weave = .36 * direction * math.cos(math.tau * t)
                radius = 11.3 + 4.5 * (2 * t - t * t)
                path.append(point(a, radius + weave, 14 + 8 * t))
            tube(b, np.array(path), .91, cane if direction == 1 else (208, 142, 100), 5)
    for radius, z, r, shade in [(11, 14, .95, bark), (15.5, 21.6, .85, shadow),
                                (15.3, 22.9, 1.1, cane), (15, 23.8, .45, straw)]:
        tube(b, np.array([point(a, radius, z) for a in np.linspace(0, math.tau, 49)]), r, shade, 6)
    woven = b.finish('other', model)
    woven['net'] = True
    woven['lamp'] = True  # Retain the painted contrast between crossing reeds.


def returns(model):
    """Gold rollover contacts and the violet kickback wells of the original."""
    b = bm.Builder('returns')
    for mirror in (False, True):
        def at(x, y, z):
            return b.vert(240 - x if mirror else x, y, z)

        for radius, colour, height in [(3.5, (99, 36, 36), 5), (2.8, (255, 151, 24), 6),
                                       (1.7, (255, 231, 82), 6.6)]:
            arc = np.linspace(-math.pi / 2, math.pi / 2, 16)
            loop = [(46.8 + radius * math.cos(a), 312 + 6 * math.sin(a)) for a in arc]
            if mirror:
                loop = [(240 - x, y) for x, y in loop]
            solid(b, loop, 0, height, colour, colour, .25)
        for x0, x1, tint in [(24, 30, (128, 0, 104)), (30, 40, (177, 24, 136))]:
            y0, y1 = 391 + (x0-24)*.55, 391 + (x1-24)*.55
            a, c = at(x0, y0, 9), at(x1, y1, 9)
            b.face([a, c, at(x1, 411, 9), at(x0, 411, 9)], tint)
            b.face([a, c, at(x1, y1, 0), at(x0, y0, 0)], (77, 12, 86))
    b.finish('guides', model)


def stand_xy(u, v):
    # One rigid frame for the shop plinth, the post and its front screw.
    slope = .42
    c = 1 / math.hypot(1, slope)
    return 58.5 + c*(u + slope*v), 162.75 + c*(v - slope*u)


def shop(model):
    b = bm.Builder('mart.arch')
    # Two independent jambs leave the shop entrance open at ball height.
    for loop in [
        [(32, 163), (46, 151), (64, 161), (63, 176), (54, 184), (64, 205), (51, 212), (39, 188)],
        [(61, 155), (78, 148), (83, 167), (96, 190), (83, 197), (72, 179), (61, 177)],
    ]:
        solid(b, loop, 0, 15, WHITE, (167, 162, 167), 1.6)
    plinth = [stand_xy(u, v) for u, v in [(-19, -11), (19, -11), (19, 11), (-19, 11)]]
    solid(b, plinth, 15, 22, WHITE, (155, 151, 156), 2)
    b.finish('guides', model)
    # The switches face down the table, normal to the diagonal opening.
    b = bm.Builder('mart.targets')
    # Centre the red switch on the (51,212) to (64,205) end face,
    # three units forward along its normal.
    for x, y, colour in [(59, 211.3, RED), (91, 199, BLUE)]:

        def point(u, v, d, x=x, y=y):
            # Six-pixel signs on eight-pixel faces, at the same contacts.
            u, v = .75 * u, .75 * v
            return b.vert(x + 0.91 * u + 0.41 * d, y - 0.41 * u + 0.91 * d - 0.55 * v, 8 + v)

        last = None
        for radius, depth, shade in [(6.5, -6, DARK), (6.5, 1, DARK), (5.9, 2, SILVER), (5.3, 3, colour)]:
            ring = [point(radius * math.cos(a), radius * math.sin(a), depth) for a in np.arange(20) * math.pi / 10]
            if last:
                b.strip(last, ring, shade)
            last = ring
        b.face(last, colour)
        for w, h in [(3.9, 1.2), (1.2, 3.9)] if colour == RED else [(4, 1.2)]:
            b.face([point(u, v, 3.2) for u, v in [(-w, -h), (w, -h), (w, h), (-w, h)]], WHITE)
    b.finish('other', model)['lamp'] = True
    monitor(model)


def monitor_point(x, y, z):
    # Undo the artwork's diagonal baseline before turning the whole case
    # in the same frame as the post. The glass uses this transform too.
    a = math.atan2(13, 37)
    c, s = math.cos(a), math.sin(a)
    u, v, d = x - 46, y - 152, z - 61
    dy = s * u + c * v
    px, py = stand_xy(c * u - s * v, -8 + .6 * dy + .8 * d)
    return px, py, 66 - .8 * dy + .6 * d


def monitor(model):
    # The display sprite is drawn on the inclined plane at local z=61.
    # Trace the clipped corners of its aperture, then build outwards.
    pewter = (174, 169, 174)
    chalk = (241, 238, 239)
    umber = (99, 79, 74)
    seam = (51, 42, 48)
    b = bm.Builder('mart.stand')
    def post(u, v, z):
        # Rake the column towards the case along the plinth's depth axis.
        return stand_xy(u, v - .17 * max(0, z - 27))

    # Layered enamel foot and socket, aligned with the diagonal shop arch.
    foot = bm.rounded_rect((-14, -8, 14, 8), (4, 4, 4, 4), step=1.2)
    last = None
    for scale, z, shade in [(1, 22, seam), (1, 23, seam), (.96, 24, pewter), (.9, 25, chalk),
                             (.74, 25, WHITE), (.7, 26, umber), (.68, 27, pewter), (.54, 46, chalk),
                             (.6, 47, pewter), (.64, 48, seam), (.64, 52, umber)]:
        row = [b.vert(*post(u * scale, v * scale, z), z) for u, v in foot]
        if last:
            b.strip(last, row, shade, smooth=True)
        last = row
    b.face(last, pewter)
    # Seat the back of the post inside the tilted case, behind the glass.
    socket = [post(u, v, 52) for u, v in [(-5, -4), (5, -4), (5, -1), (-5, -1)]]
    solid(b, socket, 51, 53, umber, seam, .4)

    def front(u, v, d):
        return b.vert(*post(u, 5 + d, 37 + v), 37 + v)

    last = None
    for radius, depth, shade in [(4.6, -2, seam), (4.6, 1, seam), (4.1, 1.6, umber),
                                 (3.4, 1.9, pewter), (2.7, 2.2, chalk), (2.4, 2.5, WHITE)]:
        row = [front(radius * math.cos(a), radius * math.sin(a), depth)
               for a in np.arange(24) * math.tau / 24]
        if last:
            b.strip(last, row, shade, smooth=True)
        last = row
    b.face(last, pewter)
    b.face([front(u, v + .32 * u, 2.6) for u, v in [(-1.8, -.4), (1.8, -.4), (1.8, .4), (-1.8, .4)]], seam)
    b.finish('other', model)
    b = bm.Builder('mart.sign')
    aperture = [
        (19, 148),
        (22, 145),
        (62, 132),
        (68, 131),
        (72, 136),
        (73, 151),
        (68, 156),
        (31, 169),
        (25, 168),
        (21, 163),
    ]
    last = None
    for width, z, shade in [
        (4, 50, umber),
        (6.6, 53, umber),
        (6.6, 59, seam),
        (5.5, 61.8, chalk),
        (2.1, 61.8, pewter),
        (1.6, 62, umber),
        (0, 60.8, seam),
    ]:
        outline = bm.offset_ring(aperture, -width, lambda x, y: 20) if width else aperture
        ring = [b.vert(x, y, z) for x, y in outline]
        if last:
            b.strip(last, ring, shade)
        else:
            b.face(ring, umber)
        last = ring
    b.face(last, (0, 112, 83))
    # Pale return panel behind the right cheek of the cabinet.
    solid(b, [(75, 129), (82, 126), (83, 149), (77, 155)], 51, 58, chalk, pewter, 1)
    # Slotted grille between the two hinge plates.
    solid(b, [(33, 134), (54, 127), (55, 134), (34, 141)], 58, 63, chalk, pewter, 0.7)
    for i in range(3):
        x = 36 + i * 5.4
        y = 136 - (x - 36) * 0.33
        tube(b, np.array([[x, y, 63.1], [x + 3.6, y - 1.2, 63.1]]), 0.76, seam, 8)
    for x, y, dx, dy in [(28, 137, -18, -8), (59, 127, 13, -16)]:
        solid(
            b,
            [(x - 8, y), (x - 7, y - 4), (x + 6, y - 8), (x + 9, y - 4), (x + 7, y + 1), (x - 5, y + 5)],
            56,
            63,
            umber,
            seam,
            0.65,
        )
        # Each hinge has a dark washer and an inset steel screw.
        disk(b, x, y, [(4.6, 62, seam), (4.5, 64, seam), (3.3, 64.5, pewter), (2.6, 65, SILVER)], 12)
        disk(b, x - 1, y - 1, [(1.1, 65, WHITE), (0.8, 65.4, WHITE)], 8)
        a = np.array([x, y - 2, 61.5])
        v = np.array([dx, dy, 3.5])
        for lo, hi, r, shade in [
            (0.04, 0.56, 3.6, umber),
            (0.48, 0.62, 3.9, seam),
            (0.56, 1.08, 1.6, SILVER),
            (0.61, 0.72, 5.1, seam),
            (0.65, 0.77, 4.8, chalk),
            (0.86, 0.95, 3.7, seam),
            (0.9, 1.02, 3.4, chalk),
        ]:
            tube(b, np.array([a + lo * v, a + hi * v]), r, shade, 12)
        tube(b, np.array([a + 0.15 * v + [0, 0, 3.4], a + 0.5 * v + [0, 0, 3.4]]), 0.65, pewter)
    # Incline the entire chassis, including the aerials, around the glass.
    for vertex in b.bm.verts:
        x, y, z = monitor_point(vertex.co.x, -vertex.co.y, vertex.co.z)
        vertex.co = (x, -y, z)
    b.finish('other', model)


def pelipper_button(model):
    # Rounded enamel switch. Build the rim and letter in the same inclined
    # plane, with the socket embedded in the bank.
    b = bm.Builder('pelipper.button')

    def point(u, v, depth):
        z = 8.5 - v
        return b.vert(148.5 + u, 187 + .39 * u - .52 * z + depth, z)

    def panel(w, h, depth, radius):
        return [point(u, v, depth) for u, v in
                bm.rounded_rect((-w, -h, w, h), (radius,) * 4, step=radius / 4)]

    # The stone flares into the bank behind the thin metal trim.
    back = panel(10, 10.4, -10, 3.8)
    shoulder = panel(9.2, 9.6, -4.5, 3.3)
    for vertex in back + shoulder:
        x = vertex.co.x - 148.5
        vertex.co.z = max(0, vertex.co.z * (1 + .055 * math.sin(.7*x)))
    rim = panel(7.5, 8.5, -1.2, 2.6)
    lip = panel(6.7, 7.7, .1, 2.2)
    inset = panel(5.9, 6.9, .1, 1.8)
    face = panel(5.5, 6.5, -.35, 1.5)
    b.strip(back, shoulder, (245, 184, 67))
    b.strip(shoulder, rim, (221, 145, 44))
    b.strip(rim, lip, (111, 159, 200))
    b.strip(lip, inset, WHITE)
    b.strip(inset, face, (48, 78, 123))
    b.face(face, (20, 42, 84))
    b.face(back, (159, 87, 30))
    b.finish('guides', model)

    # The five animation frames colour the same stem pixel on BG3.
    # Sample its centre across a new outline, leaving the hole open.
    b = bm.Builder('pelipper.letter')
    outer = bm.rounded_rect((-3.9, -4.9, 4.1, 1.85), (.65, 3.35, 3.35, .65), step=.48)
    outer = [(u, v) for u, v in outer if u > 0]
    outer += [(-1.25, 1.85), (-1.25, 4.9), (-3.9, 4.9), (-3.9, -4.9)]
    inner = bm.rounded_rect((-1.25, -2.55, 1.6, -.5), (.16, 1, 1, .16), step=.32)
    rings = [[(u, v, point(u, v, -.18)) for u, v in contour] for contour in (outer, inner)]
    b.cap(rings, 0, WHITE, material=3, textured=True)
    for face in b.bm.faces:
        for loop in face.loops:
            loop[b.uv].uv = (151 / 256, 1 - 173.5 / 512)
    obj = b.finish('other', model)
    obj.data.materials[3] = bm.MATERIALS[0]
    obj['live_bg3'] = True
    obj['lamp'] = True


def lagoon(model):
    b = bm.Builder('lagoon')
    # Wind-worn sandstone. Keep each ledge a single colour across the
    # facets so the light describes the shape. Tuck grass into the seams.
    rng = np.random.default_rng(42)

    def rock(x, y, rx, ry, height, grassy=False):
        phase = rng.uniform(0, math.tau)
        angles = np.arange(9) * math.tau / 9 + phase
        profile = [(math.cos(a), math.sin(a), rng.uniform(.83, 1.08)) for a in angles]
        lean = rng.uniform(-.24, .24)
        sand = rng.choice([(245, 184, 67), (234, 162, 50), (255, 202, 81)])
        last = None
        for radius, level, colour in [
            (1, 0, None),
            (.98, .32, (159, 87, 30)),
            (.84, .71, (206, 126, 40)),
            (.60, .94, sand),
            (.43, 1, (110, 178, 40) if grassy else (255, 218, 112)),
        ]:
            ring = [b.vert(x + rx * (dx * r * radius + lean * level),
                           y + ry * dy * r * radius,
                           height * level * (1 + .11 * dx - .08 * dy))
                    for dx, dy, r in profile]
            if last:
                b.strip(last, ring, colour, smooth=True)
            last = ring
        b.face(last, (155, 214, 52) if grassy else (255, 222, 129))

    # Leave the ramp exit, the P switch and the two live digits clear.
    for block in [
        (141, 112, 8, 12, 12, True), (145, 119, 5, 8, 7),
        (172, 120, 7, 11, 9), (178, 131, 9, 13, 12),
        (186, 139, 10, 12, 15, True), (195, 149, 10, 12, 12),
        (203, 160, 8, 13, 14, True), (209, 173, 5, 11, 8),
        (146, 158, 10, 11, 13), (155, 155, 11, 12, 18, True),
        (165, 152, 11, 12, 16), (176, 152, 12, 12, 19, True),
        (185, 153, 9, 9, 12), (177, 161, 10, 8, 13),
        (168, 166, 10, 12, 17), (159, 168, 10, 13, 20, True),
        (140, 171, 6, 12, 14), (150, 168, 11, 10, 19, True),
        (163, 180, 7, 14, 14), (160, 191, 6, 12, 11, True),
        (157, 202, 6, 11, 10), (154, 211, 6, 9, 7),
        (151, 215, 4, 5, 4), (161, 204, 4, 8, 6), (165, 192, 4, 9, 7),
    ]:
        rock(*block)

    # Folded blades fan out from a buried root, with a lighter ridge.
    for x, y, z, size in [(141, 112, 10, 5), (187, 140, 13, 6), (203, 160, 12, 5),
                          (152, 156, 15, 7), (145, 168, 16, 5), (160, 169, 17, 7),
                          (167, 174, 13, 5), (160, 192, 9, 5), (155, 206, 6, 4)]:
        for i in range(7):
            a = i * 2.4
            dx, dy = math.cos(a), math.sin(a)
            length = size * rng.uniform(.7, 1.25)

            def blade(u, v, h):
                return b.vert(x + length * (dx * u - dy * v),
                              y + length * (dy * u + dx * v), z + length * h)

            root = blade(0, 0, -.38)
            ridge = blade(.37, 0, .74)
            tip = blade(1, 0, rng.uniform(.55, 1.12))
            for side, colour in [(1, (117, 211, 41)), (-1, (22, 151, 60))]:
                edge = blade(.43, .25 * side, .51)
                b.face([root, ridge, edge], (15, 111, 54))
                b.face([ridge, tip, edge], colour)
    for x in (98, 119):
        solid(b, bm.rounded_rect((x - 3, 102, x + 3, 122), (2,) * 4), 0, 13, WHITE, STEEL, 1)
    b.finish('guides', model)
    b = bm.Builder('palm')
    for i in range(5):
        disk(
            b,
            172 + i * 0.55,
            154 - i,
            [(3.5, 13 + i * 3, DARK), (4.5, 16 + i * 3, (156, 95, 22)), (3, 17 + i * 3, GOLD)],
            9,
        )
    for i in range(13):
        a = i * math.tau / 13
        length = 22 if i % 2 else 16

        def leaf(u, v, z, a=a):
            return b.vert(175 + u * math.cos(a) - v * math.sin(a), 149 + u * math.sin(a) + v * math.cos(a), z)

        root, tip = leaf(0, 0, 29), leaf(length, 1, 21 + i % 4)
        mid = leaf(9, 0, 33 + i % 3)
        for sign, colour in [(1, (0, 196, 86)), (-1, (0, 108, 58))]:
            edge = leaf(10, 4 * sign, 29)
            b.face([root, mid, edge], colour)
            b.face([mid, tip, edge], colour)
    b.finish('other', model)


def duct(b, start, end, radius, colour):
    # A hollow sleeve along the entering rail. Local X runs across the tube.
    start, end = np.array(start, float), np.array(end, float)
    axis = end - start
    across = np.array([-axis[1], axis[0], 0.0])
    across /= np.linalg.norm(across)
    up = np.cross(axis, across) / np.linalg.norm(axis)
    last = None
    for t, r, col in [
        (0, radius, colour),
        (0.90, radius, colour),
        (0.91, radius + 0.6, DARK),
        (0.98, radius + 0.6, colour),
        (1, radius, DARK),
        (1, radius - 1.6, DARK),
        (0, radius - 1.6, STEEL),
    ]:
        ring = [
            b.vert(*(start + t * axis + r * (across * math.cos(a) + up * math.sin(a))))
            for a in np.arange(24) * math.tau / 24
        ]
        if last:
            b.strip(last, ring, col, smooth=True)
        last = ring


def inlet(b, enamel, shoulder):
    # Join the arch to precisely the same vertices as the cylinder's
    # last unbroken course. The rail runs through the open underside.
    arch = []
    angles = []
    for v in shoulder:
        x, y, _ = v.co
        a = math.acos(np.clip((x - 240.5) / 12.5, -1, 1))
        angles.append(a)
        arch.append(b.vert(x, -y, 45 + 12.5 * math.sin(a)))
    for i in range(1, len(arch)):
        b.face([arch[i - 1], arch[i], shoulder[i], shoulder[i - 1]], RED, smooth=True)

    def jambs(ring):
        left, right = ring[0].co, ring[-1].co
        return [b.vert(left.x, -left.y, 33), *ring, b.vert(right.x, -right.y, 33)]

    last = jambs(arch)
    # The end of the opening falls just inside the left edge of the
    # moulding. Ease that side down to the vertical part of the arch.
    angles[0] = math.pi
    for radius, y, shade in [
        (12.5, 132, enamel),
        (12.9, 133, DARK),
        (12.9, 135, enamel),
        (12.5, 136, DARK),
        (10.6, 136, DARK),
        (10.6, 121, STEEL),
    ]:
        ring = jambs([b.vert(240.5 + radius * math.cos(a), y, 45 + radius * math.sin(a)) for a in angles])
        for i in range(1, len(ring)):
            b.face([last[i - 1], last[i], ring[i], ring[i - 1]], shade, smooth=True)
        last = ring


def incubator(model):
    # The casing encloses both turns. Open just the two sectors where
    # the entering and exiting wires run through the cylindrical side.
    b = bm.Builder('incubator.shell')
    x, y = 209, 83
    enamel = (245, 14, 12)
    green = (11, 196, 49)
    n = 80
    opening = 14  # 63 degrees from the tangent to the left jamb
    last = None
    for r, z, col in [
        (40, 32, DARK),
        (42, 34, WHITE),
        (43, 46, WHITE),
        (43, 48, DARK),
        (44, 49, (158, 10, 19)),
        (44, 54, RED),
        (44, 60, RED),
        (44, 76, enamel),
        (43, 78, enamel),
        (41, 80, (255, 86, 60)),
        (34, 80, enamel),
        (33, 79, DARK),
        (32, 78, STEEL),
        (31, 77, DARK),
    ]:
        ring = [b.vert(x + r * math.cos(a), y + r * math.sin(a), z) for a in np.arange(n) * math.tau / n]
        if last:
            for i in range(n):
                angle = (i + 0.5) * 360 / n
                if (i < opening and z <= 60) or (194 < angle < 246 and 48 < z <= 76):
                    continue
                j = (i + 1) % n
                shade = DARK if 78 < angle < 102 and 48 < z <= 54 else col
                b.face([last[i], last[j], ring[j], ring[i]], shade, smooth=True)
        if z == 60:
            shoulder = ring[: opening + 1][::-1]
        last = ring
    b.face(last, DARK)
    # Right-hand inlet and rear left exit have different elevations.
    inlet(b, enamel, shoulder)
    duct(b, (176, 59, 67), (161, 59, 64), 12, enamel)
    b.finish('other', model)
    b = bm.Builder('incubator.lights')
    for a in np.arange(8) * math.pi / 4:
        u, v = math.cos(a), math.sin(a)
        disk(b, x + 37 * u, y + 37 * v, [(3, 80, DARK), (2.6, 81, green), (1.9, 82, (62, 255, 92))], 12)
    disk(b, 241, 127, [(3.3, 57, DARK), (2.6, 58.5, green), (1.7, 59, (78, 255, 96))], 12)
    disk(b, 170, 59, [(3, 77, DARK), (2, 78, green)], 12)
    b.finish('other', model)['lamp'] = True
    b = bm.Builder('incubator.elevator')
    # Recessed transverse runners under the lift, visible between jaws.
    for offset in (-19, -10, 0, 10, 19):
        w = math.sqrt(31**2 - (abs(offset) + 4) ** 2)
        solid(
            b,
            [(x - w, y + offset - 4), (x + w, y + offset - 4), (x + w, y + offset + 4), (x - w, y + offset + 4)],
            77,
            78.5,
            (149, 142, 154),
            DARK,
            0.45,
        )
    for i in range(4):
        a = i * math.pi / 2
        u, v = math.cos(a), math.sin(a)
        solid(
            b,
            [
                (x + r * u - t * v, y + r * v + t * u)
                for r, t in ((13, -7), (29, -11), (34, -8), (34, 8), (29, 11), (13, 7))
            ],
            76,
            80,
            (202, 196, 203),
            STEEL,
            1,
        )
    disk(b, x, y, [(15, 76, DARK), (15, 79, DARK), (13, 81, WHITE), (11, 82, SILVER), (9, 82, STEEL)], 32)
    # A single projection keeps the moving shutters aligned at the seams.
    for face in b.bm.faces:
        if min(v.co.z for v in face.verts) < 78.45:
            continue
        face.material_index = 3
        for loop in face.loops:
            px, py, _ = loop.vert.co
            loop[b.uv].uv = ((208 + (px - x)) / 256, 1 - (50 + 0.80 * (-py - y)) / 512)
            loop[b.col] = (1, 1, 1, 1)
    b.finish('other', model)


def build(model, materials, catmull):
    bm.MATERIALS[:] = materials
    bm.MATERIALS[3] = materials[2]  # static BG1 for the Blender preview
    bm.cabinet(model, 'sapphire')
    bm.guides(model, 'sapphire')
    returns(model)
    basket(model)
    shop(model)
    chute(model)
    lagoon(model)
    pelipper_button(model)
    incubator(model)
    rails(model, catmull)
    machine.build(model, bm.Builder, sapphire=True)
    check_clearance(model)
    return list(model.objects)


def check_clearance(model):
    """Report any penetration of the rolling sphere into fixed scenery."""
    from mathutils.bvhtree import BVHTree

    samples = []
    for _, path in lanes + [(0, LAUNCH)]:
        for a, b in itertools.pairwise(path):
            samples.extend(np.linspace(a, b, 1 + math.ceil(math.dist(a, b))))
    for obj in model.objects:
        tree = BVHTree.FromPolygons([v.co for v in obj.data.vertices], [p.vertices[:] for p in obj.data.polygons])
        # Allow the wire's bevel at a join and a tenth of a pixel on scenery.
        limit = 6.7 if obj.name.startswith('wire.') else 7.4
        hits = [
            (round(x), round(y), round(d, 2))
            for x, y, z in samples
            if (d := tree.find_nearest((x, -y - z * bm.PROJECT, z + 7.5))[3]) < limit
        ]
        if hits:
            raise ValueError(f'ramp ball intersects {obj.name} at {hits[::4]}')
