"""The walls and places of the Game Boy tables' bonus boards, drawn by hand:
what their models (blender/gb_bonus.py), their painted plans
(switch_port/scripts/gb_bonus_art.py) and the wall check
(switch_port/scripts/gb_bonus_walls.py) share.

Units, nodes and scale are gb_red_shapes.py's, whose board() these use as it
is; y counts from the top of the sprites' space, 16 rows over the picture.
Measured by the check against the player's ROM; nothing here is copied from it.
"""
from gb_red_shapes import SCALE, SET_BACK, board, curve, mirror  # noqa: F401

BOARDS = ('diglett', 'gengar', 'mewtwo', 'meowth', 'seel')

# The left slope, down to the flipper, and the way out: straight, as the old
# game draws it. (Its map goes on nine pixels more along the slope, where the
# flipper turns, and opens under it: no wall is seen there.) The floor ends in
# the other tables' drain (switch_port/src/nx_drain.h).
CHANNEL = 56.6  # its left side
_FOOT = [(CHANNEL, 132.4, 1.6)]
FLIPPERS = 130  # from this row down the flippers are what the ball meets
DRAIN = 174.4

# Where the wall begins to turn into the slope, and how round it does.
_BEND = {'diglett': 21.0, 'gengar': 15.0, 'mewtwo': 21.0, 'meowth': 21.0, 'seel': 21.0}
_TOP = {'diglett': 32, 'gengar': 30, 'mewtwo': 24, 'meowth': 24, 'seel': 24}


def _left(name):
    """The left half, from the drain up to the middle of the top."""
    top = _TOP[name]
    out = [(CHANNEL, DRAIN, 0)] + _FOOT[::-1] + [(8, 100.1, _BEND[name]), (8, top, 11.5)]
    if name == 'diglett':  # the recess where Dugtrio is
        out += [(65, top, .3), (65, 28.5), (66.6, 25.0), (69.8, 21.7), (74.4, 19.6), (80, 19.0)]
    return out


def field(name, closed=False):
    """The board's inside: a hole in the cabinet. closed: the way in is shut."""
    left = _left(name)
    right = mirror([n for n in left if n[0] != 80])
    if closed:
        return left + right
    # The way in, over the right slope. The old board shows a pocket, round on
    # Diglett's and square on Mewtwo's, and none on the open graveyard; the
    # ball has been on its way since column 176, under the ground.
    at = next(i for i, n in enumerate(right) if tuple(n[:2]) == (152, 100.1))
    lane = [(152, 85.2, .8)] + LANES[name]
    return left + right[:at] + lane + right[at + 1:]


LANES = {'diglett': [(166.6, 75.5, 4.2), (166.6, 90.4, 4.2)], 'mewtwo': [(166.0, 75.9, .6), (166.0, 90.8, .6)],
         'gengar': [(186, 62.5, 0), (186, 77.4, 0)], 'meowth': [(166.6, 75.5, 4.2), (166.6, 90.4, 4.2)], 'seel': [(166.6, 75.5, 4.2), (166.6, 90.4, 4.2)]}
MOUTH = 163.0  # what covers the ball on its way begins here

# The gate that shuts it: a line, from the top down.
GATE = [(152, 84.0), (152, 99.2)]

# The corner of each one's place, in the old game's order of columns
# (bridge/nx_gb_bonus.c), and where in it its hole is.
DIGLETT = [
    (8, 40), (8, 56), (8, 72), (24, 48), (24, 64), (24, 80), (40, 40), (40, 56), (40, 72), (40, 88), (56, 48), (56, 64), (56, 80), (56, 96),
    (72, 56), (72, 72), (72, 88), (88, 48), (88, 64), (88, 80), (88, 96), (104, 40), (104, 56), (104, 72), (104, 88), (120, 48), (120, 64),
    (120, 80), (136, 40), (136, 56), (136, 72),
]
HOLES = [(x + 8, y + 9.5) for x, y in DIGLETT]
HOLE_RADIUS = 5.6
DUGTRIO = (80, 41.5)
DUGTRIO_HOLE = (14.5, 6.2)

GRAVES = [(x + 12, y + 10.2) for x, y in ((24, 72), (56, 48), (104, 80), (112, 40))]
GRAVE = 9.0     # half a side of what the ball meets

MEWTWO = (80, 34)
ORBIT = (80, 32, 26.0)
ORB_RADIUS = 8.2

# What Meowth's and Seel's boards count up to: a row of 20 over the top wall,
# from end to end of the old screen.
METER = [(8.4 + 7.537 * i, 15.4) for i in range(20)]

