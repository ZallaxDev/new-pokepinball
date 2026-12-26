#!/usr/bin/env python3
"""Paint the Blue table from above: its own art, with nothing of the ROM in it.

    gb_blue_art.py OUT.png     256 x 512 board units

As gb_red_art.py, with its tools and the outlines of
3ds_port/tools/board/gb_blue_shapes.py; the materials are in art/gb_blue/.
"""
import math
import pathlib
import sys

from PIL import Image, ImageChops, ImageDraw, ImageFilter

HERE = pathlib.Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parents[1] / '3ds_port/tools/board')]
import gb_blue_shapes as shapes  # noqa: E402
import gb_red_art as art  # noqa: E402

art.shapes = shapes
from gb_red_art import K, SCALE, SIZE, at, both, ellipse, fill, grown, less, mask, path, polygon, rays, stood_back, word  # noqa: E402

WHITE = (240, 248, 253)
FOAM = (222, 240, 252)
SHALLOW = (198, 228, 249)
WATER = (164, 212, 246)
SKY, SKY_LIGHT = (88, 196, 250), (128, 214, 255)
BLUE, BLUE_DEEP = (0, 88, 240), (8, 48, 170)
INK = (22, 52, 142)

ARCH = (80, 86)      # the middle of the upper half
ARENA = (80, 65)     # the Shellder's
WHIRL = (80, 201)    # the lower half's, behind the picture


def material(name, size):
    """A pattern over the whole plan, repeated every `size` board units."""
    tile = Image.open(HERE.parent / 'art/gb_blue' / f'{name}.png').convert('RGB').resize((round(size * K),) * 2, Image.LANCZOS)
    out = Image.new('RGB', SIZE)
    for y in range(0, SIZE[1], tile.height):
        for x in range(0, SIZE[0], tile.width):
            out.paste(tile, (x, y))
    return out


def tinted(image, dark, light):
    """The same drawing between two other colours."""
    grey = image.convert('L')
    low, high = grey.getextrema()
    grey = grey.point(lambda v: round(255 * (v - low) / max(1, high - low)))
    return Image.composite(Image.new('RGB', image.size, light), Image.new('RGB', image.size, dark), grey)


def band(y0, y1):
    return mask(lambda d: d.rectangle((0, at((0, y0))[1], SIZE[0], at((0, y1))[1]), 255))


def oval(centre, rx, ry):
    return ellipse(centre, rx, ry)


def playfield(image, field):
    image.paste(material('water', 150), (0, 0), field)
    # The orbit: the water between the arch and the islands, with the wash of
    # what goes round in it.
    upper = band(-30, 163)
    orbit = both(field, upper, less(Image.new('L', SIZE, 255), oval(ARCH, 57, 74)))
    fill(image, SHALLOW, orbit)
    fill(image, FOAM, both(orbit, rays(ARCH, 44, .42, 50, 130, .2)), .9)
    fill(image, WHITE, both(field, upper, less(oval(ARCH, 65.4, 81.4), oval(ARCH, 64.0, 80.0))))
    # Rings of a wave round the Shellder, inside the islands.
    arena = both(oval(ARCH, 57, 74), band(-30, 97))
    fill(image, SHALLOW, both(field, arena))
    for r, colour in ((41, WATER), (39, SHALLOW), (33, FOAM), (26, WATER), (24.4, SHALLOW), (17, FOAM), (9.5, WATER), (8, SHALLOW)):
        fill(image, colour, both(field, arena, oval(ARENA, r * 1.08, r)))
    for p in shapes.SHELLDER:
        for r, colour in ((10.0, INK), (9.4, SKY_LIGHT), (8.6, SKY)):
            fill(image, colour, both(field, ellipse(p, r)))
    # The lanes over them.
    for x, y0 in ((56, 30), (80, 16.4), (104, 30)):
        fill(image, WATER, both(field, polygon([at(p) for p in ((x - 4.6, y0 + 3), (x, y0 - 2.4), (x + 4.6, y0 + 3), (x + 4.6, y0 + 17.6), (x - 4.6, y0 + 17.6))])))
    # The channels, and what the field between them does: ripples to both ends.
    channel = both(field, band(96, 112), mask(lambda d: d.rectangle((*at((28, 90)), *at((132, 120))), 255)))
    fill(image, WATER, channel)
    def waves(d):
        for i in range(-9, 10):
            if abs(i) < 2:
                continue
            x, way = 80 + i * 5.4, 1 if i > 0 else -1
            d.polygon([at(p) for p in ((x - way * 1.6, 96), (x + way * 1.6, 104), (x - way * 1.6, 112), (x + way * .4, 112), (x + way * 3.6, 104), (x + way * .4, 96))], 255)
    fill(image, SKY_LIGHT, both(channel, mask(waves)))
    fill(image, WHITE, both(field, polygon([at(p) for p in ((80, 91), (90, 104), (80, 117), (70, 104))])))
    fill(image, FOAM, both(field, polygon([at(p) for p in ((80, 93.4), (88, 104), (80, 114.6), (72, 104))])))
    # The lower half: a whirl as large as the field, Poliwag's own drawing.
    lower = both(field, band(120, 330))
    whirl = ellipse(WHIRL, 66)
    outside = both(lower, less(band(WHIRL[1], 330), whirl))
    fill(image, SHALLOW, outside)
    fill(image, FOAM, both(outside, less(ellipse(WHIRL, 73.4), ellipse(WHIRL, 71.2))))
    fill(image, FOAM, both(lower, whirl))
    fill(image, WATER, both(lower, less(whirl, ellipse(WHIRL, 63.4))))
    fill(image, SHALLOW, both(lower, spiral(WHIRL, 62, 3.25, .46)))
    fill(image, WATER, both(lower, spiral(WHIRL, 62, 3.25, .07)))
    launch(image, field)


def spiral(centre, r, turns, share):
    """An arm from r in to the middle: `share` of the step between two turns wide."""
    step, count = r / turns, round(turns * 72)

    def edge(shift):
        out = []
        for i in range(count + 1):
            a, q = -i * math.tau / 72 + 2.2, max(0, r - step * (i / 72 + shift))
            out.append(at((centre[0] + q * math.cos(a), centre[1] + q * math.sin(a))))
        return out
    return polygon(edge(0) + edge(share)[::-1])


def launch(image, field):
    """The launch lane, light blue up its foot and over the arch, as wide as
    what the shut end leaves behind it."""
    gate = shapes.curve(shapes.LANE_GATE, 1, False)
    lane = both(field, polygon([at(p) for p in gate + [(153, 58), (157, 72), (158, 82), (158, 290), (180, 290), (180, 70), (150, 10), (110, 0), (88, 0)]]))
    fill(image, SKY, lane)
    way = [at(p) for p in shapes.curve([(166.5, 281), (166.5, 200), (167, 110), (167.4, 88), (164.6, 71), (158.4, 56), (149.4, 42.4), (137.6, 30.4), (124.6, 20.4),
                                        (108, 11)], 1, False)]

    def chevrons(d):
        gone, step = 0, 12 * K
        for p, q in zip(way, way[1:]):
            gone += math.dist(p, q)
            if gone < step:
                continue
            gone -= step
            u = ((q[0] - p[0]) / math.dist(p, q), (q[1] - p[1]) / math.dist(p, q))
            d.polygon([(q[0] + K * (a * u[0] - c * u[1]), q[1] + K * (a * u[1] + c * u[0])) for a, c in
                       ((-4.5, -14), (3.5, 0), (-4.5, 14), (-9, 14), (-1, 0), (-9, -14))], 255)
    fill(image, SKY_LIGHT, both(lane, mask(chevrons)))
    line = [at(p) for p in gate]
    fill(image, WHITE, both(field, mask(lambda d: d.line(line, 255, round(1.5 * K), 'curve'))))


def lines(deck):
    """The white line round the cabinet and the light one outside it."""
    x0, _ = shapes.board(66.1 - shapes.SET_BACK, 285)
    deck = less(deck, mask(lambda d: d.rectangle((x0 * K, at((0, 281))[1], (2 * shapes.board(80, 0)[0] - x0) * K, SIZE[1]), 255)))
    out = []
    for near, wide in ((6.4, 2.1), (9.4, 1.0)):
        room = grown(grown(deck, -(near + 3)), 3)
        out.append(less(room, grown(room, -wide)))

    def gaps(d):
        x, y = at(shapes.POLIWAG)
        for (x, y), r in ((at(shapes.POLIWAG), 13.4), *((at(p), 5.6) for p in shapes.SCREWS)):
            d.ellipse((x - r * K, y - r * K, x + r * K, y + r * K), 255)
        # Not on the light panel at the right, nor round the figures' at the left.
        d.rectangle((*at((134, 40)), *at((161, 262))), 255)
        d.rectangle((*at((-10, 163)), *at((21.4, 183))), 255)
        d.rectangle((*at((174, 60)), *at((190, 340))), 255)
        d.rectangle((*at((166.5, 284)), *at((190, 340))), 255)
    keep = ImageChops.invert(mask(gaps))
    return [both(line, keep) for line in out]


def cabinet(image, field):
    deck = ImageChops.invert(field)
    image.paste(material('deck', 200), (0, 0), deck)
    # The panel between the field and the launch lane is light blue.
    panel = both(deck, polygon([at(p) for p in ((140, 40), (154, 40), (161.6, 74), (161.6, 267), (152.6, 267), (152.6, 257), (142, 257), (136, 240), (136, 150))]))
    image.paste(tinted(material('deck', 130), (72, 184, 246), (112, 210, 255)), (0, 0), panel)
    fill(image, BLUE_DEEP, both(deck, mask(lambda d: d.rectangle((0, 0, SIZE[0], 30 * K), 255), 10)), .5)
    white, light = lines(deck)
    fill(image, SKY, light)
    fill(image, (244, 251, 255), white)
    name = word('BLUE', 158, 6, 14.6, 17)
    fill(image, INK, ImageChops.offset(name, round(1.2 * K), round(1.4 * K)))
    fill(image, (240, 250, 255), name)
    for x in (16.2, 143.8):
        u, v = shapes.board(x, 274.4)
        pika = word('PIKA', u - 11.4, v, 4.8, 7.2, .24, 0)
        fill(image, INK, ImageChops.offset(pika, round(.7 * K), round(.8 * K)))
        fill(image, (255, 240, 150), pika)


def guides(image):
    weave = material('guide', 88)
    drawn = {**shapes.ISLANDS, 'left_island': shapes.LEFT_ISLAND_DRAWN, 'right_island': shapes.RIGHT_ISLAND_DRAWN,
             'left_rail': shapes.LEFT_RAIL_DRAWN, 'right_rail': shapes.RIGHT_RAIL_DRAWN}
    for name, nodes in drawn.items():
        top = stood_back(nodes, -1)
        if name.endswith('island'):
            image.paste(weave, (0, 0), top)
        else:
            fill(image, (36, 178, 98), top)
            if name.endswith('sling'):
                fill(image, (232, 252, 240), less(top, ImageChops.offset(top, round((-.8 if 'left' in name else .8) * K), round(.45 * K))))


def main():
    out, = sys.argv[1:]
    image = Image.new('RGB', SIZE, BLUE)
    field = stood_back(shapes.FIELD_DRAWN, 1)
    playfield(image, field)
    solid = ImageChops.invert(field)
    drawn = {**shapes.ISLANDS, 'left_island': shapes.LEFT_ISLAND_DRAWN, 'right_island': shapes.RIGHT_ISLAND_DRAWN}
    for nodes in drawn.values():
        solid = ImageChops.lighter(solid, stood_back(nodes, -1))
    near = solid.filter(ImageFilter.GaussianBlur(1.6 * K))
    fill(image, (70, 110, 180), less(near, solid), .42)
    cabinet(image, field)
    guides(image)
    image.resize((256 * SCALE, 512 * SCALE), Image.LANCZOS).save(out)


if __name__ == '__main__':
    main()
