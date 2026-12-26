"""The Blue table's walls, drawn by hand: what its model (blender/gb_blue.py),
its playfield art (switch_port/scripts/gb_blue_art.py) and the wall check
(switch_port/scripts/gb_red_walls.py --blue) share.

Units, nodes and scale are gb_red_shapes.py's, and so is what is the same on
both tables: the lower half but for the ends of its rails, the drain, the
niches, the launch lane's foot, the picture. All of its own upper half is even
on both sides of x = 80. Nothing here is copied from the game: the check
measures it against the collision map in the player's ROM.
"""
from gb_red_shapes import *  # noqa: F401,F403
from gb_red_shapes import FIELD_DRAWN as _RED_DRAWN, FIELD as _RED, _DRAIN, _NICHE

# ── Where the ball can be: a hole in the cabinet ──

# The left side from the arch's top down to the outlane.
_ARCH = [(80.0, 4.0), (72.0, 4.4), (62.5, 6.2), (53.4, 9.4), (45.2, 13.6), (37.2, 18.8), (30.2, 24.6), (23.4, 32.2), (18.0, 40.6),
         (13.4, 50.2), (10.2, 60.4), (8.4, 70.6)]
_SIDE = [(8.0, 82.0), (8.8, 96.0), (10.2, 110.0), (12.2, 124.0), (15.0, 139.6), (18.0, 151.6), (21.2, 159.0), (24.0, 163.6, .8)]
# Poliwag's button and Psyduck are Pokémon and parts of their own (BUTTON).
_LOWER = [(24, 197.4, 1.0), (17, 199.0), (10.6, 204.0), (8, 214.5), (8, 230.0, 4.0), (8, 248.0, 5.0)]
# The launch lane: over the arch, wider than its foot.
_LANE = [(101.0, 4.3), (112.0, 6.0), (122.4, 9.4), (133.0, 14.2), (143.0, 21.0), (151.4, 28.6), (159.0, 37.4), (165.4, 47.2),
         (170.4, 58.0), (173.8, 68.2), (175.0, 79.0)]
_WEDGE = [(161, 80.0, 6.0), (159.6, 74.2), (156.4, 63.2), (152.0, 53.6), (145.0, 44.8, .2)]


def _across(nodes):
    return [(160 - n[0], *n[1:]) for n in nodes]


FIELD = [
    *_ARCH[::-1], *_LANE, (175, 135.6, .2), (172, 136.4, .2), (172, 281.0, 0), (161, 281.0, 0), *_WEDGE,
    *_across([(11.0, 57.4), (8.8, 67.4)]), *_across(_SIDE), *_across(_LOWER),
    (104, 279.6, 0), (104, 281.0, 0), (56, 281.0, 0), (56, 279.6, 0),
    *_LOWER[::-1], *_SIDE[::-1],
]

# As it is drawn: the niches at the foot of the outlanes and the drain, as on
# the Red table; the lane narrows little by little instead of in a step.
FIELD_DRAWN = list(FIELD)
_i, _j = FIELD.index((8, 248.0, 5.0)), FIELD.index((152, 248.0, 5.0))
FIELD_DRAWN[_i:_i + 1] = _NICHE[3:0:-1]
FIELD_DRAWN[_j:_j + 1] = mirror(_NICHE[3:0:-1])
_i = FIELD_DRAWN.index((175, 135.6, .2))
FIELD_DRAWN[_i:_i + 2] = [(174.6, 100.0), (172.4, 132.0), (172, 150.0, 0)]
# The wedge between it and the orbit, thin as it is, keeps its point: what
# SET_BACK takes from it is given back on the lane's side.
_i = FIELD_DRAWN.index(_WEDGE[1])
FIELD_DRAWN[_i:_i + 4] = [(160.4, 73.6), (157.0, 62.7), (152.3, 52.6), (140.0, 38.6, .1)]
# Psyduck's burrow in the right-hand wall: its head turns round, and the bill
# comes out, without touching anything. The ball stops at its head.
_i = FIELD_DRAWN.index((136.0, 163.6, .8)) + 1
FIELD_DRAWN[_i:_i] = [(136, 175.0, 1.0), (144.6, 175.0, 8.0), (144.6, 193.0, 8.0), (136, 193.0, 1.0)]
_i = FIELD_DRAWN.index((104, 279.6, 0))
FIELD_DRAWN[_i:_i + 4] = mirror(_DRAIN[::-1]) + _DRAIN[::-1]

# ── What stands in the field ──

# The two green islands, each with a channel in from the middle: Slowpoke is at
# the end of the left one, Cloyster of the right.
LEFT_ISLAND = [
    (48, 31.4, .4), (48, 51.6, 2.0), (44.0, 58.4), (41.2, 66.4), (40.2, 73.6), (42.2, 80.4), (47.6, 85.2), (54.0, 87.8), (72.4, 97.0, .3),
    (40, 97.0, .5), (40, 111.0, .5), (72.4, 111.0, .3), (54.0, 120.6), (48.0, 124.6), (45.4, 130.2), (45.4, 136.6), (47.4, 142.6),
    (50.2, 148.6, .6), (38.2, 155.0, .8), (32.2, 148.4), (27.8, 140.0), (24.8, 128.0), (22.6, 114.4), (22.0, 100.0), (22.2, 84.6),
    (23.8, 71.2), (27.0, 57.8), (31.2, 48.0), (37.2, 39.6),
]
RIGHT_ISLAND = mirror(LEFT_ISLAND)
# As they are drawn. Their feet end in a target, a push button in the face the
# ball strikes (it adds to the bonus multiplier): the wall stands back for it.
LEFT_TARGET = [(49.0, 149.2, .5), (39.4, 154.4, .5), (37.6, 151.0, .1), (47.2, 145.8, .1)]
LEFT_ISLAND_DRAWN = list(LEFT_ISLAND)
_i = LEFT_ISLAND.index((50.2, 148.6, .6))
LEFT_ISLAND_DRAWN[_i:_i + 2] = [(49.0, 146.3, .4), (36.2, 153.0, .4)]
# Slowpoke sits on the wall at the end of its channel. Cloyster stands on the
# floor: its channel goes on under it, and the ball stops where the wall is.
RIGHT_ISLAND_DRAWN = list(LEFT_ISLAND_DRAWN)
_i = RIGHT_ISLAND_DRAWN.index((40, 97.0, .5))
RIGHT_ISLAND_DRAWN[_i:_i + 2] = [(31.4, 97.0, 4.0), (31.4, 111.0, 4.0)]
RIGHT_ISLAND_DRAWN = mirror(RIGHT_ISLAND_DRAWN)
POST_LEFT = [(65, 24, 1.6), (71, 24, 1.6), (71, 40, 1.4), (65, 40, 1.4)]
POST_RIGHT = mirror(POST_LEFT)
LEFT_RAIL = [
    (22.4, 207.2, 1.0), (24, 208.6, .8), (24.0, 231.2, 9.0), (48, 247.0, .6), (48, 259.6, .6), (19.2, 240.0, 9.0), (19.2, 213.4, 2.0),
]
RIGHT_RAIL = mirror(LEFT_RAIL)

# What sticks out of the cabinet's straight sides: Poliwag's button at the left
# (part of the model), and Psyduck, seen from behind, at the right.
BUTTON = [(22.6, 176.0, 0), (27.6, 176.0, 1.2), (30, 178.6, 1.4), (30, 189.4, 1.4), (27.6, 192.0, 1.2), (22.6, 192.0, 0)]
DIGLETTS = {'button': BUTTON, 'psyduck': mirror(BUTTON)}
# Where Poliwag stands on the cabinet, the three figures of each side, and
# Psyduck with its balloon.
POLIWAG, PSYDUCK, BALLOON = (13.2, 190.6), (135.4, 184.2), (150.6, 153.0)
COUNT_LEFT, COUNT_RIGHT = [(8.0, 170.4), (13.0, 169.8), (18.0, 170.4)], [(143.6, 168.6), (149.4, 168.6), (155.2, 168.6)]
# The spinner's axle, across the right-hand channel, where the ball strikes the
# plate: its middle, on the board (the game's row there has 16 rows of margin).
SPINNER = (210.1, 173.0, 9.5)
SCREWS = [(9, 8.6), (153, 11), (33.5, 11), (171, 27), (27.5, 270), (132.5, 270), (166.5, 288.4)]

ISLANDS = {
    'left_island': LEFT_ISLAND, 'right_island': RIGHT_ISLAND, 'post_left': POST_LEFT, 'post_right': POST_RIGHT,
    'left_rail': LEFT_RAIL, 'right_rail': RIGHT_RAIL, 'left_sling': LEFT_SLING, 'right_sling': RIGHT_SLING,
}
# As drawn their ends go under the flippers' hubs, as Red's.
LEFT_RAIL_DRAWN = LEFT_RAIL[:3] + [(52.0, 249.6, 1.0), (58.2, 256.4, .8), (58.2, 265.2, 2.0), (55.6, 265.5, 1.0)] + LEFT_RAIL[5:]
RIGHT_RAIL_DRAWN = mirror(LEFT_RAIL_DRAWN)

# The lane's end, closed once the ball has come out: solid from this line to
# the arch. It goes on the orbit's own curve.
LANE_GATE = [(84, 4.0, 0), *_across(_ARCH[1:9]), (146.0, 46.6, 0)]
SHUTTERS, FLAP = [], []

# ── Round things the ball hits: the three Shellder ──

SHELLDER = [(59, 70), (80, 54), (101, 70)]
SHELLDER_RADIUS = 5.0
VOLTORB, VOLTORB_RADIUS = SHELLDER, SHELLDER_RADIUS

# ── Places ──

DIAL, DIAL_RADIUS = (32.6, 87.4), 8.4       # Pikachu's charge, on the left island
SLOWPOKE, CLOYSTER = (45.0, 104.0), (115.0, 104.0)
DIGITS = [(37.6, 140.0, 0), (122.4, 140.0, 0)]  # the bonus multiplier's, over the islands' feet

# ── Lights (gb_red_shapes.LAMPS). Kinds of its own: corner (a right angle's
# triangle), wedge (a wide arrow), field (the way the field pushes, which the
# renderer turns) and bolt ──

LAMPS = [
    # The three lanes at the top that upgrade the ball: a lamp and its switch
    # (the middle ones a little higher than the old table's, clear of the Shellder's head).
    ('upgrade', 'dot', 56, 35.0, 0), ('upgrade', 'dot', 80, 21.4, 0), ('upgrade', 'dot', 104, 35.0, 0),
    ('switch', 'bar', 56, 42.2, 0), ('switch', 'bar', 80, 28.6, 0), ('switch', 'bar', 104, 42.2, 0),
    # The orbits' switches.
    ('orbit', 'bolt', 20.4, 52.6, 0), ('orbit', 'bolt', 139.6, 52.6, 0), ('orbit', 'bolt', 19.6, 140.6, 0), ('orbit', 'bolt', 140.4, 140.6, 0),
    # The arrows: the left orbit's three, the right's three, the inner ones.
    ('left', 'corner', 33.8, 165.2, 0), ('left', 'corner', 37.8, 173.2, 0), ('left', 'corner', 41.8, 181.2, 0),
    ('right', 'corner', 126.2, 165.2, -90), ('right', 'corner', 122.2, 173.2, -90), ('right', 'corner', 118.2, 181.2, -90),
    ('inner', 'wedge', 69.4, 157.6, 97), ('inner', 'wedge', 90.6, 157.6, -97), ('inner', 'wedge', 80, 159.8, 0),
    # C, A, V, E over the lanes, and their switches.
    ('cave', 'dot', 13.4, 211.4, 0), ('cave', 'dot', 29.6, 211.4, 0), ('cave', 'dot', 130.4, 211.4, 0), ('cave', 'dot', 146.6, 211.4, 0),
    ('lane', 'bar', 13.8, 221.4, 0), ('lane', 'bar', 29.8, 221.4, 0), ('lane', 'bar', 130.2, 221.4, 0), ('lane', 'bar', 146.2, 221.4, 0),
    ('caught', 'ball', 66.5, 222.4, 0), ('caught', 'ball', 80, 222.4, 0), ('caught', 'ball', 93.5, 222.4, 0),
    ('saver', 'saver', 80, 241.0, 0), ('again', 'again', 80, 250.6, 0),
    # Between the channels.
    ('field', 'field', 80, 105.2, 0),
]
UNDER_FLAP = None

LETTERS = {  # (BLUE)
    **LETTERS,
    'B': [[(0, 0), (.72, 0), (.96, .18), (.96, .38), (.84, .49), (1, .62), (1, .82), (.76, 1), (0, 1)],
          [(.3, .22), (.6, .22), (.66, .28), (.66, .34), (.6, .4), (.3, .4)], [(.3, .6), (.62, .6), (.7, .66), (.7, .72), (.62, .78), (.3, .78)]],
    'L': [[(0, 0), (.3, 0), (.3, .76), (1, .76), (1, 1), (0, 1)]],
    'U': [[(0, 0), (.3, 0), (.3, .7), (.38, .77), (.62, .77), (.7, .7), (.7, 0), (1, 0), (1, .8), (.76, 1), (.24, 1), (0, .8)]],
}
