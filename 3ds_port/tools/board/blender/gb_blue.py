"""The Game Boy's Blue table, modelled in Blender from its hand-drawn outlines
(../gb_blue_shapes.py) with the Red table's tools (gb_red.py), whose drain,
launcher, digits and lamps it shares.

blender -b --python gb_blue.py -- PLAN.png OUT.h [CUT.json]

PLAN.png: switch_port/scripts/gb_blue_art.py. OUT.h and CUT.json: as gb_red.py's,
as kGbBlueModelNAME; the parts that are the same as Red's are not repeated.
"""
import math
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path[:0] = [HERE, os.path.dirname(HERE)]
import build_model as bm  # noqa: E402
import gb_blue_shapes as shapes  # noqa: E402
import gb_red as gb  # noqa: E402
import machine  # noqa: E402
from gb_red import CHROME, DECK, GOLD, GUIDE, NAVY, STEEL, WHITE, capped, disc, guide, plan_uv, rings, set_back, loop_of, thickness  # noqa: E402

GREEN_DEEP, GREEN_SIDE, GREEN, GREEN_LIGHT = (0, 58, 34), (6, 112, 52), (30, 168, 92), (150, 244, 176)
TARGET_DARK, TARGET, TARGET_LIGHT = (40, 176, 104), (104, 236, 140), (226, 255, 232)
SKY, SKY_LIGHT = (88, 200, 252), (214, 244, 255)
PALETTE = ((10, 34, 122), (0, 84, 232), (84, 198, 255))
RED, RED_DARK, RED_LIGHT = (232, 24, 32), (132, 4, 20), (255, 120, 104)

gb.shapes = shapes
gb.PREFIX = 'GbBlue'
gb.GUIDES = (GREEN_DEEP, GREEN_SIDE, GREEN_LIGHT, GREEN)
gb.NARROW = True
gb.DIAL_BOLT = (GREEN, GREEN_DEEP)
gb.NICHE_TOP, gb.NICHE_PAD = (18, 52, 140), (12, 34, 96)
gb.GATE_TOP = (150, 214, 255)
# The cabinet's, by the names Red's have there: the wall, the bright edge and its foot.
gb.WINE_DEEP, gb.WINE, gb.LIME, gb.LIME_LIGHT = (6, 26, 104), (0, 66, 204), SKY, (240, 250, 255)
gb.RED, gb.RED_LIGHT, gb.RED_DARK = (0, 88, 240), SKY, (0, 56, 184)


# ── Lamps with an outline of their own ───────────────────────────────────

def corner(grow):
    """A triangle with a right angle, about the middle of the circle inside."""
    r = 2.2 + grow * .7
    leg = r / (1 - math.sqrt(.5))
    return shapes.curve([(-r, r - leg, .7), (leg - r, r, .7), (-r, r, .5)], .5)


def wedge(grow):
    g = grow * .8
    return shapes.curve([(0, -6.4 - 2 * g, .8), (6.4 + 1.7 * g, 4.6 + g, .8), (-6.4 - 1.7 * g, 4.6 + g, .8)], .5)


def field(grow):
    """The way the field between the channels pushes: an arrow head."""
    g = grow
    return shapes.curve([(0, -8.0 - 1.9 * g, .8), (7.6 + 1.6 * g, 6.8 + g, .8), (0, 3.4 + g, 1.0), (-7.6 - 1.6 * g, 6.8 + g, .8)], .5)


def bolt(grow):
    r = 5.6 + grow * 1.2
    wide = 1 + grow * .16
    return [(x * r * wide, y * r) for x, y in [(.42, -1), (-.62, .12), (-.10, .12), (-.44, 1), (.66, -.24), (.10, -.24)]]


gb.SHAPED = {'corner': corner, 'wedge': wedge, 'field': field, 'bolt': bolt}
gb.LENS = {**gb.LENS, **dict.fromkeys(gb.SHAPED)}


def field_rim():
    """What the field's arrow is on, which turns with it."""
    b = bm.Builder('FieldRim')
    loop = gb.turned(field(1.7), 0, 0, 0)
    ring = rings(b, loop, [(0, 0, NAVY), (.3, .5, NAVY), (.9, .7, CHROME), (1.3, .6, CHROME), (1.6, .3, NAVY)], thickness(loop))
    capped(b, ring, (24, 44, 120))
    return b.finish('free', gb.model)


# ── What stands in the field ─────────────────────────────────────────────

def floor():
    b = bm.Builder('floor')
    before = set(b.bm.faces)
    b.cap([[(u, v, b.vert(u, v, 0)) for u, v in [(0, 26), (256, 26), (256, 474), (0, 474)]]], 0, WHITE)
    for f in set(b.bm.faces) - before:
        plan_uv(b, f)
    return b.finish('cabinet', gb.model)


def islands():
    out = []
    for i, (name, nodes) in enumerate((('left_island', shapes.LEFT_ISLAND_DRAWN), ('right_island', shapes.RIGHT_ISLAND_DRAWN))):
        b, _ = guide(name, nodes, GUIDE)
        # The target in the face of its foot, and the round window of a digit.
        target = shapes.LEFT_TARGET if i == 0 else shapes.mirror(shapes.LEFT_TARGET)
        loop = set_back(loop_of(target))
        h = GUIDE - 1.2
        ring = rings(b, loop, [(0, .4, NAVY), (0, 1.6, NAVY), (0, 1.7, TARGET_DARK), (0, 4.2, TARGET), (0, h - 1.4, TARGET), (.4, h - .3, TARGET_LIGHT), (.9, h, TARGET_LIGHT)],
                     thickness(loop))
        capped(b, ring, TARGET)
        x, y = shapes.board(*shapes.DIGITS[i][:2])
        disc(b, x, y, [(7.4, GUIDE - .4, GREEN_DEEP), (7.4, GUIDE + .7, GREEN_DEEP), (6.7, GUIDE + 1.3, GREEN_LIGHT), (5.9, GUIDE + 1.2, WHITE),
                       (5.4, GUIDE + .4, NAVY), (5.0, GUIDE + .4, (4, 34, 30))], 32)
        if i == 0:
            gb.charge_dial(b)
        out.append(b.finish('guides', gb.model))
    return out


def bumper_beds():
    """Under each Shellder a pop bumper's body, as narrow as what the ball
    meets, and the cap the shell sits on, over the ball."""
    b = bm.Builder('bumpers')
    r = (shapes.SHELLDER_RADIUS - shapes.SET_BACK) * shapes.SCALE
    for p in shapes.SHELLDER:
        x, y = shapes.board(*p)
        disc(b, x, y, [(r + 4.2, 0, NAVY), (r + 3.8, .8, STEEL), (r + 1.8, 1.5, CHROME), (r + .2, 1.7, NAVY), (r, 2.6, NAVY),
                       (r, 3.2, (96, 40, 150)), (r, 6.6, (150, 84, 206)), (r + 1.4, 7.4, NAVY), (r + 1.8, 8.0, SKY), (r + 1.5, 8.4, SKY_LIGHT),
                       (r - 1, 8.6, NAVY)], 32)
    return b.finish('other', gb.model)


# ── The panels at the sides ──────────────────────────────────────────────

def button():
    """Poliwag's push button. It goes in, to the left, when it is hit."""
    b = bm.Builder('Button')
    loop = set_back(loop_of(shapes.BUTTON))
    h = 10.4
    ring = rings(b, loop, [(0, -.5, RED_DARK), (0, 3.4, RED_DARK), (0, h - 2.4, RED), (.7, h - .6, RED_LIGHT), (1.7, h, (255, 222, 214)), (2.3, h, RED_LIGHT)],
                 thickness(loop))
    capped(b, ring, RED)
    return b.finish('moving', gb.model)


def panels():
    """The button's collar in the wall, and the stands of the two Pokémon."""
    b = bm.Builder('panels')
    for x0, x1, y0, y1 in ((22.0, 24.0, 174.4, 193.6),):
        (x0, y0), (x1, y1) = shapes.board(x0, y0), shapes.board(x1, y1)
        ring = rings(b, [(x0, y0), (x1, y0), (x1, y1), (x0, y1)], [(0, 0, NAVY), (0, 10.4, NAVY), (.4, 11.4, STEEL), (.9, 11.6, CHROME)])
        capped(b, ring, CHROME)
    # Under Psyduck its burrow is dark.
    loop = loop_of([(136.6, 173.6, 1.0), (146.0, 173.6, 7.0), (146.0, 194.4, 7.0), (136.6, 194.4, 1.0)])
    capped(b, rings(b, loop if bm.area(loop) > 0 else loop[::-1], [(0, -.2, NAVY), (0, .35, NAVY)]), (8, 22, 84))
    x, y = shapes.board(*shapes.POLIWAG)
    disc(b, x, y, [(9.8, DECK - .4, NAVY), (9.8, DECK + .5, NAVY), (9.2, DECK + 1.0, SKY), (7.9, DECK + 1.1, SKY_LIGHT), (7.3, DECK + .8, (0, 66, 204))], 36)
    return b.finish('other', gb.model)


def axle():
    """What the spinner turns on: a rod from one wall of its channel to the
    other, held at both ends. The ball goes under it."""
    b = bm.Builder('axle')
    x, y, z = shapes.SPINNER
    n, last = 10, None
    for u in (x - 11.6, x + 12.0):
        now = [b.vert(u, y + 1.05 * math.cos(math.tau * j / n), z + 1.05 * math.sin(math.tau * j / n)) for j in range(n)]
        if last:
            b.strip(last, now, STEEL)
        last = now
    for u0, u1 in ((x - 11.6, x - 9.2), (x + 9.2, x + 12.0)):
        ring = rings(b, [(u0, y - 2.6), (u1, y - 2.6), (u1, y + 2.6), (u0, y + 2.6)], [(0, 6.4, NAVY), (0, 7.0, STEEL), (0, 11.6, STEEL), (.4, 12.1, CHROME)])
        capped(b, ring, CHROME)
    return b.finish('other', gb.model)


def balloon():
    """What Psyduck thinks: a balloon, and what is in it: the parts BalloonDots,
    BalloonAsk and BalloonBang."""
    x, y = shapes.board(*shapes.BALLOON)
    z = DECK + .5
    b = bm.Builder('balloon')
    for grow, z0, z1, colour in ((1.3, DECK - .3, z + 1.0, NAVY), (0, z + .4, z + 1.8, (250, 252, 255))):
        body = []
        # A tail down to its left, towards Psyduck.
        for j in range(44):
            a = math.tau * j / 44
            u, v = (10.4 + grow) * math.cos(a), (9.2 + grow) * math.sin(a)
            body.append((x + u, y + v))
        tip = (x - 13.6 - 1.6 * grow, y + 9.4 + .6 * grow)
        i = min(range(44), key=lambda k: math.dist(body[k], tip))
        loop = body[:i - 2] + [tip] + body[i + 3:]
        ring = rings(b, loop if bm.area(loop) > 0 else loop[::-1], [(0, z0, colour), (0, z1 - .3, colour), (.3, z1, colour)])
        capped(b, ring, colour)
    out = [b.finish('other', gb.model)]
    z += 1.8

    def part(name, pieces):
        b = bm.Builder(name)
        for loop in pieces:
            loop = [(x + u, y + v) for u, v in loop]
            ring = rings(b, loop if bm.area(loop) > 0 else loop[::-1], [(0, z - .2, NAVY), (0, z + .5, NAVY)])
            capped(b, ring, NAVY)
        out.append(b.finish('free', gb.model))

    def box(u, v, w, h):
        return [(u - w, v - h), (u + w, v - h), (u + w, v + h), (u - w, v + h)]
    part('BalloonDots', [box(-5, 0, 1.4, 1.4), box(0, 0, 1.4, 1.4), box(5, 0, 1.4, 1.4)])
    part('BalloonAsk', [[(-3.8, -2.6), (-3.4, -5.0), (-1.6, -6.4), (1.6, -6.4), (3.6, -5.0), (4.0, -2.6), (3.0, -.6), (1.3, .6), (1.3, 2.4), (-1.3, 2.4),
                         (-1.3, -.6), (.6, -1.8), (1.3, -2.8), (1.0, -3.8), (0, -4.2), (-1.0, -3.8), (-1.3, -2.6)], box(0, 5.0, 1.5, 1.4)])
    part('BalloonBang', [q for u in (-2.8, 2.8) for q in ([(u - 1.6, -6.4), (u + 1.6, -6.4), (u + 1.0, 2.2), (u - 1.0, 2.2)], box(u, 5.0, 1.4, 1.4))])
    return out


def standing(parts):
    """What the ball stops at that is no wall of the model: Psyduck, and the
    two who wait at the channels' ends."""
    for name, nodes in (('psyduck', shapes.mirror(shapes.BUTTON)), ('slowpoke', [(30, 94, 0), (40 - shapes.SET_BACK, 94, 0), (40 - shapes.SET_BACK, 114, 0), (30, 114, 0)]),
                        ('cloyster', [(120 + shapes.SET_BACK, 94, 0), (130, 94, 0), (130, 114, 0), (120 + shapes.SET_BACK, 114, 0)])):
        loop = [shapes.board(*p) for p in shapes.curve(nodes)]
        loop = set_back(loop if bm.area(loop) > 0 else loop[::-1]) if name == 'psyduck' else loop
        parts['guide.' + name] = [(loop[j], loop[(j + 1) % len(loop)]) for j in range(len(loop))]
    return parts


def main():
    args = sys.argv[sys.argv.index('--') + 1:]
    plan, sheet = gb.start(args[0], PALETTE)
    walls = gb.cut
    gb.cut = lambda objs: standing(walls(objs))
    inside = balloon()
    fixed = [gb.cabinet(), floor(), gb.post('post_left', shapes.POST_LEFT), gb.post('post_right', shapes.POST_RIGHT), bumper_beds(),
             gb.slot(), gb.sleeve(), gb.bezels(), panels(), axle(), inside[0]] + islands() + gb.rails() + gb.niches()
    fixed += machine.build(gb.model, bm.Builder, palette=PALETTE)
    moving = [gb.lane_gate(), button()] + gb.lids() + [gb.billboard()] + inside[1:] + [field_rim()] + [gb.lens(kind) for kind in gb.SHAPED]
    lines = ["/* Generated by 3ds_port/tools/board/blender/gb_blue.py: the Game Boy's Blue table. */", '#define GBBLUE_MODEL_MACHINE 1']

    x, y = shapes.board(27, 184)
    gb.write_places(lines, {**gb.places_of(), 'BUTTON_X': x, 'BUTTON_Y': y})
    for name, points in (('CountLeft', shapes.COUNT_LEFT), ('CountRight', shapes.COUNT_RIGHT)):
        lines.append(f'static const float kGbBlue{name}[3][2] = {{%s}};' % ', '.join('{%.2ff, %.2ff}' % shapes.board(*p) for p in points))
    gb.write_model(lines, args[1], args[2] if len(args) > 2 else None, fixed, moving, plan, sheet)


if __name__ == '__main__':
    main()
