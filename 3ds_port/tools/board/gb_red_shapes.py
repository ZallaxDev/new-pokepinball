"""The Red table's walls, drawn by hand: the outlines its model
(blender/gb_red.py), its playfield art (switch_port/scripts/gb_red_art.py) and
the wall check (switch_port/scripts/gb_red_walls.py) share.

Units are the Game Boy's pixels on the table's whole picture, 192 x 280 (the
lower half starts at row 136); board() takes them to the board's units, Ruby's:
the ball, the flippers and the Pokémon there are have their own size.

An outline is a list of nodes: (x, y) is a point the curve goes smoothly
through; (x, y, r) a corner, rounded by r (0: sharp). Between two corners
with no smooth node there is a straight line. They are measured by the check
against the collision map in the player's ROM; nothing here is copied from it.
"""
import math

# As the engine has it (switch_port/include/nx_gb_walls.h): 1.4, Ruby's axis
# over x = 80, its flippers' height over y = 260.5.
SCALE = 1.4
OFFSET = (7.75, 35.3)

# The ball's centre stops CONTACT away from the old table's wall, but the ball
# as drawn is Ruby's, BALL wide: a wall drawn on its line would have the ball
# sunk in it, and none fits between the rails and the slings. What is drawn
# stands back from the line.
CONTACT = 3.5
BALL = 7.5 / SCALE
SET_BACK = 1.5


def board(x, y):
    return x * SCALE + OFFSET[0], y * SCALE + OFFSET[1]


def mirror(nodes, axis=80.0):
    """The same piece on the other side of the lower half's axis."""
    return [(2 * axis - n[0], *n[1:]) for n in reversed(nodes)]


# ── Where the ball can be in some state of the table: a hole in the cabinet ──

_LOWER_LEFT = [
    (29, 168.4, .6), (24.0, 176.9, .8), (24, 197.4, 1.0), (17, 199.0), (10.6, 204.0), (8, 214.5), (8, 230.0, 4.0), (8, 248.0, 5.0),
]
FIELD = [
    # The way up to the hole where Ditto sits.
    (11, 60.0, 0), (11.3, 18.0), (13.4, 12.2), (17.5, 10.0), (21.7, 12.2), (23.8, 18.4), (24, 32.1, .8), (30.4, 32.1, .8),
    # The orbit's outer wall and the launch lane's, one arch.
    (39.3, 24.5), (48, 19.1), (56.8, 15.2), (67.9, 12.1), (79.8, 11.0), (95.3, 11.0), (108.1, 13.1), (121.3, 17.3),
    (134, 24.0), (146.7, 33.2), (156.5, 45.2), (164.7, 59.7), (170, 76.0), (172, 91.0), (172, 120.0, 0), (172, 281.0, 0),
    # The launch lane, its inner wall up to the wedge between it and the orbit.
    # (The ROM's is two pixels narrower from y = 264: the engine's ball does
    # not go under LANE_FOOT.)
    (161, 281.0, 0), (161, 100.0, 0), (160.8, 85.9), (158.4, 72.7), (154, 60.8),
    (147, 49.2), (135.6, 38.9, .3), (142.9, 51.8), (147.7, 66.9), (149, 81.0), (149, 98.6, 9.0),
    *mirror(_LOWER_LEFT[::-1]),
    (104, 279.6, 0), (104, 281.0, 0), (56, 281.0, 0), (56, 279.6, 0),
    *_LOWER_LEFT[::-1],
    (11, 98.6, 9.0),
]

# As it is drawn: at the foot of each outlane the cabinet has a niche, where
# the Pikachu that throws the ball back stands, on a step whose front is the
# wall.
_NICHE = [(8, 230.0, 4.0), (8, 265.6, 1.6), (21.6, 265.6, 1.6), (21.6, 257.0, .8), (56, 279.6, 0)]
_i, _j = FIELD.index((8, 248.0, 5.0)), FIELD.index((152, 248.0, 5.0))
FIELD_DRAWN = list(FIELD)
FIELD_DRAWN[_i:_i + 1] = _NICHE[3:0:-1]
FIELD_DRAWN[_j:_j + 1] = mirror(_NICHE[3:0:-1])
# The wedge's point loses more to SET_BACK than a wall does.
FIELD_DRAWN[FIELD_DRAWN.index((135.6, 38.9, .3))] = (135.1, 38.4, .3)
# At the foot the way goes on to Ruby's drain, where the floor ends and the
# ball falls under the front (switch_port/src/nx_drain.h has its place).
_DRAIN = [(56, 279.6, 3.0), (66.1, 284.6, 1.0), (66.1, 294.4, 0)]
_i = FIELD_DRAWN.index((104, 279.6, 0))
FIELD_DRAWN[_i:_i + 4] = mirror(_DRAIN[::-1]) + _DRAIN[::-1]
NICHE_STEP = [(3, 246.2, 0), (10, 249.3, 2.0), (25, 259.2, 0), (25, 270, 0), (3, 270, 0)]
NICHE = (14.7, 260.0)                        # Pikachu's feet, on the left

# ── What stands in the field in every state ──

CRESCENT = [
    (38, 42.7, .3), (49.8, 31.9), (62.6, 25.4), (78.3, 22.1), (91.3, 23.3), (104.5, 28.5), (117.4, 39.3, .3), (102.9, 32.4),
    (89.5, 29.3), (74.9, 28.9), (58.3, 32.7),
]
LEFT_ISLAND = [
    (49.8, 65.6, .4), (45.6, 73.0), (42.6, 87.2), (42, 100.6), (44.1, 113.9), (49.2, 124.7), (54.9, 127.9), (59.2, 129.4, 1.2),
    (67.4, 121.0, 1.2), (63.7, 112.4), (56.6, 105.2), (51.2, 98.3), (48.2, 89.4), (48.2, 80.4), (49.8, 74.8, 2.0),
]
RIGHT_ISLAND = [
    (110, 49.0, .6), (119.7, 55.1), (129.1, 65.6), (134.7, 77.4), (136.7, 88.8), (137, 102.2), (134.6, 115.9), (131.2, 131.2),
    (126.6, 146.0), (121.7, 153.2, 1.2), (114.6, 146.1, 1.2), (121.6, 138.3), (125.7, 126.1), (129.8, 109.8), (131.1, 97.8),
    (128.9, 88.7), (123.7, 85.0), (118.4, 88.2), (116.1, 95.8), (115, 108.4), (109.4, 121.0, 1.6), (102.9, 113.6, 1.6),
    (106.8, 104.0), (109, 89.2), (110, 73.8, 12.0),
]
LEFT_GUIDE = [
    (31.8, 83.8, .6), (26.7, 87.7), (24.1, 93.9), (22.9, 103.1), (25, 114.1), (27.9, 128.1), (31.3, 139.8), (33.7, 147.9),
    (38.4, 153.2, 1.4), (45.4, 145.8, 1.4), (38.2, 138.4), (34.7, 127.9), (30.8, 112.2), (29, 102.3), (29.6, 93.1),
]
POST_LEFT = [(66, 49.8, 1.0), (69.2, 46.4, 1.0), (72, 47.6, 1.0), (72, 61.0, 1.0), (68.0, 63.2, 1.2), (66, 61.6, 1.0)]
POST_RIGHT = [(88, 45.0, 1.6), (89.6, 42.8, 1.2), (93.2, 43.2, 1.2), (94, 45.4, 1.0), (94, 54.0, 1.6), (92.2, 56.0, 1.2),
              (89, 55.7, 1.4), (88, 53.6, 1.2)]
# The rails between the lanes at the sides, down to the flippers.
LEFT_RAIL = [
    (22.7, 207.2, 1.0), (24, 208.7, .8), (24.2, 231.0, 5.0), (51, 249.5, 1.5), (51, 262.4, 1.5), (19.2, 240.8, 9.0), (19.2, 214.4, 2.0),
]
LEFT_SLING = [
    (39.0, 210.6, 1.6), (51.8, 236.2, 1.0), (48.9, 237.1, 1.0), (35.3, 227.3, 5.0), (35.8, 211.2, 2.2),
]
# The two Diglett that put their heads out of the cabinet's straight side: no
# part of the wall, but Pokémon of their own (a head each, as the ball meets it).
LEFT_DIGLETT = [
    (22.6, 176.9, 0), (24.0, 176.9, .4), (28.4, 178.6), (30, 181.2), (30, 187.8), (28.2, 190.4), (24, 191.6, .4), (22.6, 191.6, 0),
]
RIGHT_DIGLETT = mirror(LEFT_DIGLETT)
# As they are drawn: lying out of the straight wall, their heads round
# (26.7, 184.3); they draw back to (22.7, 184.3) before the ball touches them.
DIGLETT, DIGLETT_RADIUS = (22.7, 184.3), 5.8
# The three small ones on the cabinet, close together, that count the blows:
# half out, and up from the last to the first.
TRIO = [(10.6, 179.3), (14.9, 186.2), (7.6, 191.4)]
# The cabinet's screws, as the old table has them, and one of ours under the
# launch lane, where the white line ends.
SCREWS = [(6, 6), (150, 7), (33.5, 20.5), (153, 27), (19.0, 170.8), (141.0, 170.8), (27.5, 270), (132.5, 270), (166.5, 288.4)]
DIGLETTS = {'left_diglett': LEFT_DIGLETT, 'right_diglett': RIGHT_DIGLETT}
RIGHT_RAIL, RIGHT_SLING = mirror(LEFT_RAIL), mirror(LEFT_SLING)
# As it is drawn (before SET_BACK), its end goes under the flipper's hub: the ball goes from one to the other.
LEFT_RAIL_DRAWN = LEFT_RAIL[:3] + [
    (55.0, 252.3, 1.0), (58.2, 257.6, .8), (58.2, 265.2, 2.0), (55.6, 265.5, 1.0),
] + LEFT_RAIL[5:]
RIGHT_RAIL_DRAWN = mirror(LEFT_RAIL_DRAWN)
# As it is drawn, with SET_BACK already taken from it: its ends are too sharp
# for that to be left to the model.
LEFT_SLING_DRAWN = [(38.07, 212.1, .4), (50.05, 236.07, .8), (37.0, 226.66, 4.0), (37.0, 212.1, .4)]
RIGHT_SLING_DRAWN = mirror(LEFT_SLING_DRAWN)

ISLANDS = {
    'crescent': CRESCENT, 'left_island': LEFT_ISLAND, 'right_island': RIGHT_ISLAND, 'left_guide': LEFT_GUIDE,
    'post_left': POST_LEFT, 'post_right': POST_RIGHT, 'left_rail': LEFT_RAIL, 'right_rail': RIGHT_RAIL,
    'left_sling': LEFT_SLING, 'right_sling': RIGHT_SLING,
}

# ── What is there in some states only (wStageCollisionState, 0 to 7) ──

# The roof over the Voltorb, down when bit 0 is clear.
SHUTTERS = [
    [(48.6, 67.2, .3), (57.6, 55.8), (67.4, 48.4, .3), (67.4, 62.9, .3), (57.7, 67.8), (48.6, 76.6, .3)],
    [(70.6, 46.4, .3), (80.2, 43.2), (90, 43.0, .3), (90, 55.7, .3), (81.2, 57.4), (70.6, 61.6, .3)],
    [(92, 43.0, .3), (101.8, 45.3), (111.4, 49.2, .3), (111, 74.0, .3), (105.1, 60.7), (99, 56.9), (92, 55.7, .3)],
]
# The flap between the crescent and the right wall: up while the launch lane is
# open (states 0, 1, 4 and 5).
FLAP = [
    (87, 22.2, .3), (100, 22.9), (112.9, 26.1), (125.3, 31.2), (136.6, 39.6), (143.8, 52.4), (149.2, 67.7), (150.2, 84.0, .3),
    (147.4, 77.0), (143, 66.9), (134.9, 54.7), (124.3, 44.0), (111.8, 35.7), (99, 28.8),
]
# The lane's end, closed once the ball has come out (states 2, 3, 6 and 7):
# solid from this line to the arch.
LANE_GATE = [
    (87, 11.3, 0), (99, 13.8), (112.3, 19.2), (124.2, 27.5), (135.8, 39.2, 0),
]
# Ditto. Middle (0 to 3): over the hole's way up. Large (4 and 5): stretched to
# the crescent, the outer orbit shut. Small (6 and 7): nothing solid.
DITTO_MIDDLE = [
    (30.4, 32.3, 0), (24.4, 39.5), (18.4, 49.3), (13.9, 60.5), (11, 76.0, 0),
]
# (With the flap up too, the crescent's inner side is then the wall.)
CRESCENT_TOP = [
    (150.2, 84.0, 0), (147.4, 77.0), (143, 66.9), (134.9, 54.7), (124.3, 44.0), (111.8, 35.7), (102.9, 32.4), (89.5, 29.3), (74.9, 28.9),
    (58.3, 32.7), (38.8, 42.4, 0),
]
DITTO_LARGE = [
    (38.8, 42.4, 0), (27.1, 54.5), (18.9, 67.1), (13.7, 80.1), (11, 95.0, 0),
]

# ── Round things the ball hits ──

VOLTORB = [(66, 86), (91, 76.7), (85, 104)]
VOLTORB_RADIUS = 8.0


def _spline(a, b, c, d, step):
    """Centripetal Catmull-Rom from b to c (c left out)."""
    def knot(t, p, q):
        return t + max(1e-6, math.dist(p, q)) ** .5
    t0 = 0.0
    t1 = knot(t0, a, b)
    t2 = knot(t1, b, c)
    t3 = knot(t2, c, d)
    out = []
    n = max(1, math.ceil(math.dist(b, c) / step))
    for i in range(n):
        t = t1 + (t2 - t1) * i / n

        def mix(p, q, u, v):
            return tuple(((v - t) * pi + (t - u) * qi) / (v - u) for pi, qi in zip(p, q))
        a1, a2, a3 = mix(a, b, t0, t1), mix(b, c, t1, t2), mix(c, d, t2, t3)
        b1, b2 = mix(a1, a2, t0, t2), mix(a2, a3, t1, t3)
        out.append(mix(b1, b2, t1, t2))
    return out


def curve(nodes, step=1.0, closed=True):
    """The outline as points at most step apart along its curves."""
    n = len(nodes)
    count = n if closed else n - 1
    sharp = [len(k) == 3 for k in nodes]
    pts = [tuple(k[:2]) for k in nodes]

    def near(i, way):
        """A neighbour for the spline: past a corner, a reflection."""
        j = i + way
        if not closed and not 0 <= j < n or sharp[i % n]:
            o = pts[(i - way) % n]
            p = pts[i % n]
            return (2 * p[0] - o[0], 2 * p[1] - o[1])
        return pts[j % n]

    line = []
    for i in range(count):
        j = (i + 1) % n
        if sharp[i] and sharp[j]:
            line.append([pts[i]])
        else:
            line.append(_spline(near(i, -1), pts[i], pts[j], near(i + 1, 1), step))
    if not closed:
        line.append([pts[-1]])
    # Round the corners: an arc between the points r's tangent away.
    out = []
    for i, seg in enumerate(line):
        r = nodes[i][2] if sharp[i] else 0
        if r <= 0 or (not closed and i in (0, n - 1)):
            out += seg
            continue
        before, after = line[i - 1], line[i]
        p = pts[i]
        a = before[-1]
        b = after[1] if len(after) > 1 else pts[(i + 1) % n]
        da, db = math.dist(p, a), math.dist(p, b)
        ua, ub = ((a[0] - p[0]) / da, (a[1] - p[1]) / da), ((b[0] - p[0]) / db, (b[1] - p[1]) / db)
        cos = max(-1.0, min(1.0, ua[0] * ub[0] + ua[1] * ub[1]))
        half = math.acos(cos) / 2
        reach = min(r / max(1e-3, math.tan(half)), (da if len(before) == 1 else 1e9) * .48,
                    (db if len(after) == 1 else 1e9) * .48)
        s, e = _back(before, p, reach), _along(after, pts[(i + 1) % n], reach)
        while out and len(before) > 1 and math.dist(out[-1], p) < reach:
            out.pop()
        steps = max(2, round((math.pi - 2 * half) / .35))
        for k in range(steps + 1):
            t = k / steps
            out.append(tuple((1 - t) ** 2 * s[c] + 2 * t * (1 - t) * p[c] + t * t * e[c] for c in (0, 1)))
        out += [q for q in after[1:] if math.dist(q, p) > reach]
    return out


def _back(before, p, reach):
    if len(before) == 1:
        a = before[0]
        d = math.dist(a, p)
        return p[0] + (a[0] - p[0]) * reach / d, p[1] + (a[1] - p[1]) * reach / d
    a = min(before, key=lambda q: abs(math.dist(q, p) - reach))
    d = math.dist(a, p) or 1
    return p[0] + (a[0] - p[0]) * reach / d, p[1] + (a[1] - p[1]) * reach / d


def _along(after, end, reach):
    p = after[0]
    if len(after) == 1:
        d = math.dist(end, p)
        return p[0] + (end[0] - p[0]) * reach / d, p[1] + (end[1] - p[1]) * reach / d
    a = min(after[1:], key=lambda q: abs(math.dist(q, p) - reach))
    d = math.dist(a, p) or 1
    return p[0] + (a[0] - p[0]) * reach / d, p[1] + (a[1] - p[1]) * reach / d


# ── Places, for the model, the art and the renderer ──

HOLE, HOLE_RADIUS = (17.5, 17.6), 6.0       # the way out of the table that Ditto shuts
DIAL, DIAL_RADIUS = (120.4, 72.2), 8.4      # Pikachu's charge
STARYU = (55.6, 115.4)
LANE, LANE_FOOT = 167.0, 239.0               # the launch lane's middle, and where the ball waits in it
FLIPPER, FLIPPER_ROUND = (56.96, 260.9), 4.0  # the left one's hub, as Ruby's stands here, and what it needs to turn
SCREEN = (96, 300, 145, 333)                # the portrait, in the board's units: where the engine has it
SLOT, SLOT_RADIUS = (80, 143.5), 7.0

# ── Lights: inserts let into the floor ──
#
# (group, kind, x, y, degrees clockwise). The renderer takes them in this
# order; a group's first is GBRED_LAMP_<GROUP>. Kinds: dot (round), bar
# (upright, 4 x 6.4) and arrow (points up).

# The orbit's last is under the flap, which the engine always has up: no rim.
UNDER_FLAP = (132, 44.5)
LAMPS = [
    # The three under the roof that upgrade the ball, and the switch by each.
    ('upgrade', 'dot', 58, 61, 0), ('upgrade', 'dot', 80, 50, 0), ('upgrade', 'dot', 102, 51, 0),
    ('switch', 'bar', 58, 68.2, 0), ('switch', 'bar', 80, 57.2, 0), ('switch', 'bar', 102, 58.2, 0),
    # The orbit's switches, in the ROM's order, and the one only seen with the
    # orbit open.
    ('orbit', 'bar', 28, 44.5, 22), ('orbit', 'bar', 41.5, 52.5, 52), ('orbit', 'bar', 37, 83, 0), ('orbit', 'bar', 18, 107, 0),
    ('orbit', 'bar', 38.4, 116.5, -14), ('orbit', 'bar', 123.6, 52.5, -52), ('orbit', 'bar', 142, 107, 0),
    ('orbit', 'bar', 132, 44.5, -22),
    # The arrows: the left orbit's three, the right's three, the inner ones.
    ('left', 'arrow', 31.8, 154.6, 97), ('left', 'arrow', 37.8, 164.2, 97), ('left', 'arrow', 43.6, 174.4, 97),
    ('right', 'arrow', 128.2, 154.6, -97), ('right', 'arrow', 122.2, 164.2, -97), ('right', 'arrow', 116.4, 174.4, -97),
    ('inner', 'arrow', 55.6, 146, 97), ('inner', 'arrow', 104.4, 146, -97), ('inner', 'arrow', 80, 160.6, 0),
    # C, A, V, E over the lanes, and their switches.
    ('cave', 'dot', 13.4, 211.4, 0), ('cave', 'dot', 29.6, 211.4, 0), ('cave', 'dot', 130.4, 211.4, 0), ('cave', 'dot', 146.6, 211.4, 0),
    ('lane', 'bar', 13.8, 221.4, 0), ('lane', 'bar', 29.8, 221.4, 0), ('lane', 'bar', 130.2, 221.4, 0), ('lane', 'bar', 146.2, 221.4, 0),
    # Under the picture, the Poké Balls of what has been caught.
    ('caught', 'ball', 66.5, 222.4, 0), ('caught', 'ball', 80, 222.4, 0), ('caught', 'ball', 93.5, 222.4, 0),
    # Between the flippers.
    ('saver', 'saver', 80, 241.0, 0), ('again', 'again', 80, 250.6, 0),
]
# The bonus multiplier's two digits, at the ends of the guides.
DIGITS = [(39.6, 146.0, -18), (120.4, 146.0, 18)]

# ── Letters of our own ──
#
# Each a list of parts in a box of 1 x 1: the first is solid, the others holes.

LETTERS = {
    'R': [[(0, 0), (.7, 0), (1, .22), (1, .42), (.76, .6), (1, 1), (.68, 1), (.48, .64), (.3, .64), (.3, 1), (0, 1)],
          [(.3, .22), (.62, .22), (.7, .3), (.7, .38), (.62, .44), (.3, .44)]],
    'E': [[(0, 0), (1, 0), (1, .24), (.3, .24), (.3, .39), (.86, .39), (.86, .61), (.3, .61), (.3, .76), (1, .76), (1, 1), (0, 1)]],
    'D': [[(0, 0), (.66, 0), (1, .28), (1, .72), (.66, 1), (0, 1)], [(.3, .23), (.56, .23), (.7, .38), (.7, .62), (.56, .77), (.3, .77)]],
    'S': [[(.2, 0), (1, 0), (1, .24), (.36, .24), (.3, .3), (.3, .38), (.8, .38), (1, .56), (1, .82), (.8, 1), (0, 1), (0, .76), (.64, .76),
           (.7, .7), (.7, .62), (.2, .62), (0, .44), (0, .18)]],
    'A': [[(.3, 0), (.7, 0), (1, .3), (1, 1), (.7, 1), (.7, .76), (.3, .76), (.3, 1), (0, 1), (0, .3)], [(.3, .36), (.42, .24), (.58, .24), (.7, .36), (.7, .52), (.3, .52)]],
    'C': [[(.24, 0), (1, 0), (1, .24), (.4, .24), (.3, .34), (.3, .66), (.4, .76), (1, .76), (1, 1), (.24, 1), (0, .78), (0, .22)]],
    'V': [[(0, 0), (.32, 0), (.5, .62), (.68, 0), (1, 0), (.66, 1), (.34, 1)]],
    'G': [[(.24, 0), (1, 0), (1, .24), (.4, .24), (.3, .34), (.3, .66), (.4, .76), (.7, .76), (.7, .62), (.52, .62), (.52, .4), (1, .4), (1, 1), (.24, 1), (0, .78),
           (0, .22)]],
    'I': [[(.34, 0), (.66, 0), (.66, 1), (.34, 1)]],
    'N': [[(0, 0), (.3, 0), (.7, .52), (.7, 0), (1, 0), (1, 1), (.7, 1), (.3, .48), (.3, 1), (0, 1)]],
    'P': [[(0, 0), (.7, 0), (1, .22), (1, .5), (.7, .7), (.3, .7), (.3, 1), (0, 1)], [(.3, .23), (.62, .23), (.7, .3), (.7, .42), (.62, .48), (.3, .48)]],
    'K': [[(0, 0), (.3, 0), (.3, .36), (.66, 0), (1, 0), (1, .06), (.6, .48), (1, .94), (1, 1), (.66, 1), (.3, .62), (.3, 1), (0, 1)]],
    '0': [[(.24, 0), (.76, 0), (1, .2), (1, .8), (.76, 1), (.24, 1), (0, .8), (0, .2)], [(.38, .22), (.62, .22), (.7, .3), (.7, .7), (.62, .78), (.38, .78), (.3, .7), (.3, .3)]],
    '1': [[(.36, 0), (.7, 0), (.7, 1), (.38, 1), (.38, .32), (.14, .32), (.14, .14)]],
    '2': [[(.06, .02), (.74, .02), (1, .2), (1, .46), (.42, .78), (1, .78), (1, 1), (0, 1), (0, .74), (.7, .38), (.7, .28), (.64, .24), (.06, .24)]],
    '3': [[(0, 0), (.76, 0), (1, .18), (1, .4), (.88, .5), (1, .6), (1, .82), (.76, 1), (0, 1), (0, .78), (.64, .78), (.7, .72), (.7, .64), (.64, .6), (.2, .6), (.2, .4),
           (.64, .4), (.7, .36), (.7, .28), (.64, .22), (0, .22)]],
    '4': [[(0, 0), (.3, 0), (.3, .4), (.64, .4), (.64, 0), (.94, 0), (.94, 1), (.64, 1), (.64, .64), (0, .64)]],
    '5': [[(0, 0), (.96, 0), (.96, .23), (.3, .23), (.3, .38), (.76, .38), (1, .56), (1, .82), (.76, 1), (0, 1), (0, .77), (.62, .77), (.7, .7), (.7, .66), (.62, .6), (0, .6)]],
    '6': [[(.3, 0), (.9, 0), (.9, .22), (.4, .22), (.3, .3), (.3, .38), (.76, .38), (1, .56), (1, .82), (.76, 1), (.24, 1), (0, .82), (0, .24)],
          [(.3, .6), (.62, .6), (.7, .66), (.7, .72), (.62, .78), (.38, .78), (.3, .72)]],
    '7': [[(0, 0), (1, 0), (1, .22), (.58, 1), (.22, 1), (.62, .24), (0, .24)]],
    '8': [[(.24, 0), (.76, 0), (1, .17), (1, .38), (.88, .49), (1, .6), (1, .83), (.76, 1), (.24, 1), (0, .83), (0, .6), (.12, .49), (0, .38), (0, .17)],
          [(.3, .22), (.7, .22), (.7, .38), (.3, .38)], [(.3, .6), (.7, .6), (.7, .78), (.3, .78)]],
    '9': [[(.1, 1), (.1, .78), (.6, .78), (.7, .7), (.7, .62), (.24, .62), (0, .44), (0, .18), (.24, 0), (.76, 0), (1, .18), (1, .76), (.7, 1)],
          [(.38, .22), (.62, .22), (.7, .28), (.7, .34), (.62, .4), (.38, .4), (.3, .34), (.3, .28)]],
}
