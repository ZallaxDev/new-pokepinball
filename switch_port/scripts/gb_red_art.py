#!/usr/bin/env python3
"""Paint the Red table's sheets: its own art, with nothing of the ROM in it.

    gb_red_art.py plan OUT.png     the board from above, 256 x 512 board units
    gb_red_art.py lamps OUT.png    the lamps' lenses, tinted by the renderer

The plan has the playfield, the cabinet's deck and the tops of the guides, each
where its piece stands (3ds_port/tools/board/gb_red_shapes.py): the model takes
its texture from straight above.
"""
import math
import pathlib
import sys

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / '3ds_port/tools/board'))
import gb_red_shapes as shapes  # noqa: E402

SCALE = 4   # the sheet's pixels a board unit
OVER = 2    # drawn that much larger
K = SCALE * OVER
SIZE = (256 * K, 512 * K)

INK = (30, 26, 58)
CREAM = (232, 206, 170)
WHITE = (236, 226, 212)
PEACH = (238, 190, 142)
CORAL = (214, 120, 84)
SKY = (56, 150, 214)
SKY_DEEP = (48, 120, 200)
LEMON = (252, 206, 70)
LIME = (168, 206, 36)
LIME_PALE = (214, 222, 120)
RED = (220, 22, 42)
RED_LIGHT = (240, 52, 62)
RED_DARK = (172, 8, 34)


def at(p):
    x, y = shapes.board(*p)
    return x * K, y * K


def path(nodes, closed=True):
    return [at(p) for p in shapes.curve(nodes, .7, closed)]


def mask(draw_it, blur=0.0):
    """What draw_it draws in white, its edge blurred by blur board units."""
    m = Image.new('L', SIZE, 0)
    draw_it(ImageDraw.Draw(m))
    return m.filter(ImageFilter.GaussianBlur(blur * K)) if blur else m


def polygon(points):
    return mask(lambda d: d.polygon(points, 255))


def stood_back(nodes, way):
    """A piece as the model has it: grown (1) or shrunk (-1) by shapes.SET_BACK."""
    points, width = path(nodes), 2 * shapes.SET_BACK * shapes.SCALE * K

    def draw(d):
        d.polygon(points, 255)
        # (Pillow's own round joints leave spikes on a curve of short lines.)
        for a, b in zip(points, points[1:] + points[:1]):
            d.line([a, b], 255 if way > 0 else 0, round(width))
            d.ellipse((a[0] - width / 2, a[1] - width / 2, a[0] + width / 2, a[1] + width / 2), 255 if way > 0 else 0)
    return mask(draw)


def ellipse(centre, r, ry=None):
    x, y = at(centre)
    a, b = r * shapes.SCALE * K, (ry or r) * shapes.SCALE * K
    return mask(lambda d: d.ellipse((x - a, y - b, x + a, y + b), 255))


def both(*masks):
    out = masks[0]
    for m in masks[1:]:
        out = ImageChops.multiply(out, m)
    return out


def less(a, b):
    return ImageChops.subtract(a, b)


def fill(image, colour, m, share=1.0):
    if share < 1:
        m = m.point(lambda v: round(v * share))
    image.paste(colour, (0, 0), m)


def rays(centre, count, share, r0, r1, turn=0.0):
    """A fan of wedges: each takes `share` of its step."""
    def draw(d):
        cx, cy = at(centre)
        for i in range(count):
            a, b = ((i + turn) / count) * math.tau, ((i + turn + share) / count) * math.tau
            s = shapes.SCALE * K
            d.polygon([(cx + r * s * math.cos(t), cy + r * s * math.sin(t)) for r, t in
                       ((r0, a), (r1, a), (r1, b), (r0, b))], 255)
    return mask(draw)


def star(centre, points, outer, inner, turn=0.0):
    cx, cy = at(centre)
    s = shapes.SCALE * K
    return [(cx + (outer if i % 2 == 0 else inner) * s * math.cos((i / points + turn) * math.pi),
             cy + (outer if i % 2 == 0 else inner) * s * math.sin((i / points + turn) * math.pi)) for i in range(2 * points)]


BOLT = [(.42, -1), (-.62, .12), (-.10, .12), (-.44, 1), (.66, -.24), (.10, -.24)]


def bolt(centre, r, turn=0.0):
    cx, cy = at(centre)
    s = r * shapes.SCALE * K
    c, n = math.cos(turn), math.sin(turn)
    return [(cx + s * (x * c - y * n), cy + s * (x * n + y * c)) for x, y in BOLT]


def outline(image, points, colour, width, closed=True):
    d = ImageDraw.Draw(image)
    line = points + points[:2] if closed else points
    d.line(line, colour, round(width * K), 'curve')


def word(text, x, y, w, h, gap=.22, slant=.18):
    """Board units; a mask of our own block letters."""
    def draw(d):
        for i, c in enumerate(text):
            x0 = x + i * w * (1 + gap)
            for j, part in enumerate(shapes.LETTERS[c]):
                d.polygon([((x0 + (u - (v - .5) * slant) * w) * K, (y + v * h) * K) for u, v in part], 0 if j else 255)
    return mask(draw)


ARCH = (80, 92)      # the arches' common centre
BALL = (80, 201)     # the large Poké Ball under the picture


def playfield(image, field):
    fill(image, CREAM, field)
    # The orbit's floor: warm bands that follow the arches.
    upper = mask(lambda d: d.rectangle((0, 0, SIZE[0], at((0, 124))[1]), 255), 9)
    fill(image, PEACH, both(field, upper, ellipse(ARCH, 200)), .85)
    fill(image, WHITE, both(field, upper, less(ellipse(ARCH, 74.0), ellipse(ARCH, 71.6))))
    fill(image, (226, 164, 112), both(field, upper, ellipse(ARCH, 62)))
    fill(image, CORAL, both(field, upper, less(ellipse(ARCH, 61.2), ellipse(ARCH, 59.8))), .55)
    fill(image, (240, 192, 138), both(field, upper, rays(ARCH, 24, .5, 20, 60, .1)), .9)
    # The Voltorb's ground, inside the roof and the two blue guides.
    arena = polygon([at(p) for p in [(46, 80), (51, 64), (62, 53), (76, 46), (92, 43.5), (110, 49), (110.5, 88), (106, 116),
                                     (84, 127), (62, 121), (50, 100)]]).filter(ImageFilter.GaussianBlur(1.1 * K))
    fill(image, SKY, both(field, arena))
    trio = (80.5, 88)
    fill(image, (92, 182, 232), both(field, arena, rays(trio, 18, .5, 0, 60, .3)), .9)
    fill(image, LEMON, both(field, arena, polygon(star(trio, 12, 37, 25, .04))))
    fill(image, (255, 232, 142), both(field, polygon(star(trio, 12, 31.5, 21.5, .04))))
    for x, y in shapes.VOLTORB:
        fill(image, (40, 52, 122), ellipse((x, y), 12.6))
        fill(image, (252, 206, 70), ellipse((x, y), 11.9))
        fill(image, (60, 84, 170), ellipse((x, y), 11.0))
    for c, r, t in (((77.5, 64), 5.2, .35), ((101, 96), 5.6, -.2), ((62.5, 104), 4.6, .3)):
        fill(image, (40, 52, 122), polygon(bolt(c, r * 1.3, t)))
        fill(image, (255, 246, 200), polygon(bolt(c, r, t)))
    # Under the roof: blue, with the light's own field.
    for s in shapes.SHUTTERS:
        fill(image, SKY_DEEP, both(field, polygon(path(s))))
    slats = mask(lambda d: [d.line((x * K, 60 * K, (x + 50) * K, 140 * K), 255, round(1.1 * K)) for x in range(20, 190, 4)])
    for s in shapes.SHUTTERS:
        fill(image, (76, 158, 222), both(polygon(path(s)), slats))
    # The lower half: a Poké Ball as large as the field, on the bare floor.
    ball = ellipse(BALL, 64)
    top = mask(lambda d: d.rectangle((0, 0, SIZE[0], at(BALL)[1]), 255))
    fill(image, PEACH, both(field, less(mask(lambda d: d.rectangle((0, at(BALL)[1], *SIZE), 255)), ball)))
    fill(image, CORAL, both(field, less(ellipse(BALL, 69.4), ellipse(BALL, 68.2)), ImageChops.invert(top)), .55)
    fill(image, (206, 62, 66), both(field, ball, top))
    fill(image, (220, 78, 76), both(field, ball, top, rays(BALL, 36, .5, 0, 80)))
    fill(image, (242, 234, 224), both(field, less(ball, top)))
    # (Its own shade: a crescent with a clean edge, not a gradient.)
    fill(image, (220, 206, 208), both(field, less(less(ball, top), ellipse((BALL[0] + 3, BALL[1] - 7), 64))))
    y0 = at((0, BALL[1] - 3.2))[1]
    band = mask(lambda d: d.rectangle((0, y0, SIZE[0], at((0, BALL[1] + 3.2))[1]), 255))
    fill(image, (62, 44, 86), both(field, ball, band))
    fill(image, (62, 44, 86), both(field, less(ellipse(BALL, 65.6), ellipse(BALL, 63.2))))
    # The launch lane: two greens and the way up.
    lane = both(field, polygon([at(p) for p in [(161, 290), (161, 100), (158, 72), (150, 54), (136, 39), (124, 27.6), (112, 20),
                                                (99, 14.3), (87, 11), (87, 6), (120, 6), (160, 30), (178, 80), (178, 290)]]))
    fill(image, LIME_PALE, lane)
    # (All the way, round the arch too.)
    way = [at(p) for p in shapes.curve([(166.5, 281), (166.5, 200), (166.5, 110), (165.6, 88), (161.6, 71), (154.6, 56), (145.2, 44), (133, 33.6), (119, 25.4),
                                        (104, 19.4)], 1, False)]
    def chevrons(d):
        gone, step = 0, 12 * K
        for p, q in zip(way, way[1:]):
            gone += math.dist(p, q)
            if gone < step:
                continue
            gone -= step
            u = ((q[0] - p[0]) / math.dist(p, q), (q[1] - p[1]) / math.dist(p, q))
            d.polygon([(q[0] + K * (a * u[0] - c * u[1]), q[1] + K * (a * u[1] + c * u[0])) for a, c in
                       ((-4.5, -12), (3.5, 0), (-4.5, 12), (-9, 12), (-1, 0), (-9, -12))], 255)
    ribs = mask(chevrons)
    fill(image, LIME, both(lane, ribs))
    edge = both(lane, less(ellipse(ARCH, 84), ellipse(ARCH, 82.4)))
    fill(image, LIME, both(edge, mask(lambda d: d.rectangle((0, 0, SIZE[0], at((0, 86))[1]), 255))))


def shade_walls(image, solid):
    """A soft line of shade where the floor meets a wall."""
    near = solid.filter(ImageFilter.GaussianBlur(1.6 * K))
    fill(image, (120, 92, 128), less(near, solid), .42)


def grown(m, r):
    """A mask grown by r board units (shrunk, if negative)."""
    a = np.pad(np.asarray(m) > 127, 64 * OVER, 'edge')
    a = a if r > 0 else ~a
    y, x = np.ogrid[:a.shape[0], :a.shape[1]]
    y, x = np.minimum(y, a.shape[0] - y), np.minimum(x, a.shape[1] - x)
    near = np.fft.irfft2(np.fft.rfft2(a) * np.fft.rfft2(x * x + y * y <= (r * K) ** 2), a.shape) > .5
    near = (near if r > 0 else ~near)[64 * OVER:-64 * OVER, 64 * OVER:-64 * OVER]
    return Image.fromarray(near.astype(np.uint8) * 255)


def pinstripe(deck):
    """The white line on the cabinet: always as far from the wall and as wide,
    round at the corners, and only where there is room for it. It breaks round
    the screws and the small Diglett, and runs out at the front."""
    x0, y0 = shapes.board(66.1 - shapes.SET_BACK, 285)
    deck = less(deck, mask(lambda d: d.rectangle((x0 * K, y0 * K, (2 * shapes.board(80, 0)[0] - x0) * K, SIZE[1]), 255)))
    room = grown(grown(deck, -(6.6 + 4)), 4)
    line = less(room, grown(room, -1.3))
    def gaps(d):
        for places, r in ((shapes.SCREWS, 4.6), (shapes.TRIO + shapes.mirror([(*p, 0) for p in shapes.TRIO]), 8.6)):
            for p in places:
                x, y = at(p[:2])
                d.ellipse((x - r * K, y - r * K, x + r * K, y + r * K), 255)
        # (Nor between those and the large one, in the wall's straight part.)
        for a, b in ((8, 24), (136, 152)):
            d.rectangle((*at((a, 172)), *at((b, 199))), 255)
        # At the right it ends in the arch's last screw and in the lane's, the
        # cabinet has no room for it beyond.
        d.rectangle((*at((153.5, 0)), *at((180, 98))), 255)
        d.rectangle((*at((148, 28.5)), *at((180, 98))), 255)
        d.rectangle((*at((166.5, 284)), *at((190, 340))), 255)
    return less(line, mask(gaps))


def cabinet(image, field):
    deck = ImageChops.invert(field)
    fill(image, RED, deck)
    stripes = mask(lambda d: [d.polygon([(x * K, 0), ((x + w) * K, 0), ((x + w - 210) * K, 512 * K), ((x - 210) * K, 512 * K)], 255)
                              for x, w in ((60, 14), (82, 5), (232, 22), (262, 7), (400, 18), (428, 6))])
    fill(image, RED_LIGHT, both(deck, stripes), .75)
    # Darker towards the back, under the header.
    fill(image, RED_DARK, both(deck, mask(lambda d: d.rectangle((0, 0, SIZE[0], 30 * K), 255), 10)), .6)
    fill(image, (255, 226, 214), pinstripe(deck))
    name = word('RED', 176, 6, 15, 17)
    fill(image, RED_DARK, ImageChops.offset(name, round(1.2 * K), round(1.4 * K)))
    fill(image, (255, 238, 224), name)
    staryu(image, deck, (9.6, 157.6))
    # Whose the niches are.
    for x in (16.2, 143.8):
        u, v = shapes.board(x, 274.4)
        pika = word('PIKA', u - 11.4, v, 4.8, 7.2, .24, 0)
        fill(image, RED_DARK, ImageChops.offset(pika, round(.7 * K), round(.8 * K)))
        fill(image, LIME_PALE, pika)


def staryu(image, deck, c):
    """Staryu, printed over the left Diglett: on its foot over its shadow, as
    on the old table, in its own colours."""
    turn = .54
    ink = (92, 8, 34)

    def ray(at_angle, r):
        return c[0] + r * math.cos(at_angle), c[1] + r * math.sin(at_angle)

    def round_star(outer, inner, wide):
        """A star with its corners rounded, `wide` further out than its points."""
        points = star(c, 5, outer, inner, turn)
        size = wide * shapes.SCALE * K

        def draw(d):
            d.polygon(points, 255)
            for a, b in zip(points, points[1:] + points[:1]):
                d.line([a, b], 255, round(2 * size))
                d.ellipse((a[0] - size, a[1] - size, a[0] + size, a[1] + size), 255)
        return both(deck, mask(draw))

    fill(image, ink, both(deck, ellipse((c[0], c[1] + 8.6), 6.6, 1.2)), .8)
    fill(image, ink, round_star(7.3, 3.9, 1.1))
    body = round_star(7.3, 3.9, .45)
    fill(image, (214, 142, 54), body)
    # Each arm has a ridge: the side to the light is brighter.
    for i in range(5):
        a = (i * .4 + turn) * math.pi
        side = a - .2 * math.pi if math.cos(a - math.pi / 2 + .7) > 0 else a + .2 * math.pi
        fill(image, (248, 190, 92), both(body, polygon([at(c), at(ray(a, 9)), at(ray(side, 5.6))])))
    # The gold that holds its jewel, with a strap between each two arms.
    for i in range(5):
        a = ((i + .5) * .4 + turn) * math.pi
        for wide, colour in ((1.5, ink), (.8, (255, 218, 84))):
            u, v = math.cos(a + math.pi / 2) * wide, math.sin(a + math.pi / 2) * wide
            p, q = ray(a, 2), ray(a, 4.5)
            fill(image, colour, both(body, polygon([at((p[0] - u, p[1] - v)), at((q[0] - u, q[1] - v)), at((q[0] + u, q[1] + v)),
                                                    at((p[0] + u, p[1] + v))])))
    for r, colour in ((3.7, ink), (3.15, (255, 218, 84)), (2.3, ink), (1.85, (226, 30, 48))):
        fill(image, colour, both(deck, ellipse(c, r)))
    fill(image, (255, 240, 232), both(deck, ellipse((c[0] + .55, c[1] - .65), .6)))


BLUE = (52, 170, 246)
BLUE_LIGHT = (122, 214, 255)
BLUE_DEEP = (24, 112, 226)


def island(image, nodes, body=BLUE, light=BLUE_LIGHT, deep=BLUE_DEEP, streaks=True):
    top = stood_back(nodes, -1)
    fill(image, body, top)
    if streaks:
        lines = mask(lambda d: [d.polygon([(x * K, 60 * K), ((x + w) * K, 60 * K), ((x + w - 90) * K, 440 * K), ((x - 90) * K, 440 * K)], 255)
                                for x, w in ((92, 8), (104, 3), (150, 3), (200, 10), (215, 3), (262, 9), (275, 3))])
        fill(image, light, both(top, lines), .55)


def plan(out):
    image = Image.new('RGB', SIZE, RED)
    field = stood_back(shapes.FIELD_DRAWN, 1)
    playfield(image, field)
    solid = ImageChops.invert(field)
    for nodes in shapes.ISLANDS.values():
        solid = ImageChops.lighter(solid, stood_back(nodes, -1))
    shade_walls(image, solid)
    cabinet(image, field)
    drawn = {**shapes.ISLANDS, 'left_rail': shapes.LEFT_RAIL_DRAWN, 'right_rail': shapes.RIGHT_RAIL_DRAWN}
    for name, nodes in drawn.items():
        if name == 'crescent':
            island(image, nodes, LIME, (236, 250, 150), (120, 170, 20), False)
        elif name.endswith('sling'):
            island(image, nodes, BLUE_LIGHT, WHITE)
        else:
            island(image, nodes)
    # What the original draws on the floor for good: the lanes' small marks.
    image.resize((256 * SCALE, 512 * SCALE), Image.LANCZOS).save(out)


def main():
    kind, out = sys.argv[1:]
    {'plan': plan}[kind](out)


if __name__ == '__main__':
    main()
