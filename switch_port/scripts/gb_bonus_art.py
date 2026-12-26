#!/usr/bin/env python3
"""Paint the sheets of the Game Boy tables' bonus boards.

    gb_bonus_art.py NAME OUT.png     NAME: diglett, gengar, mewtwo, meowth or seel

A sheet is the board from above, 256 x 312 board units, and under it the strip
that its walls take their texture from (3ds_port/tools/board/blender/
gb_bonus.py: STRIP, ROWS). The materials are in art/gb_bonus/: new pictures
after the old game's motifs (its README says where they come from), nothing
of the ROM. What stands where is gb_bonus_shapes.py's.
"""
import pathlib
import random
import sys

import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter

HERE = pathlib.Path(__file__).resolve().parent
sys.path[:0] = [str(HERE), str(HERE.parents[1] / '3ds_port/tools/board')]
import gb_bonus_shapes as shapes  # noqa: E402
import gb_red_art as art  # noqa: E402
from gb_red_art import K, SCALE, both, ellipse, fill, grown, less, mask, polygon, stood_back  # noqa: E402

ROWS, STRIP, STRIP_ROWS = 384, 316, 32
art.SIZE = SIZE = (256 * K, ROWS * K)
INK = (24, 24, 46)


def material(name):
    return Image.open(HERE.parent / 'art/gb_bonus' / f'{name}.png').convert('RGB')


def tiled(name, wide, tall=None):
    """A material repeated over the sheet, one tile `wide` board units."""
    tile = material(name).resize((round(wide * K), round((tall or wide) * K)), Image.LANCZOS)
    out = Image.new('RGB', SIZE)
    for y in range(0, SIZE[1], tile.height):
        for x in range(0, SIZE[0], tile.width):
            out.paste(tile, (x, y))
    return out


def stretched(name, box):
    """A material once, over a box of the board (x0, y0, x1, y1)."""
    out = Image.new('RGB', SIZE)
    x0, y0, x1, y1 = (round(v * K) for v in box)
    out.paste(material(name).resize((x1 - x0, y1 - y0), Image.LANCZOS), (x0, y0))
    return out


def strip(image, name, wide, repeat, share=1.0):
    """The walls' strip: a material `wide` units a tile, whole tiles in every
    `repeat` units; the rest of the sheet's width goes on with it. share: how
    much of the tile's height."""
    whole = material(name)
    tile = whole.crop((0, 0, whole.width, round(whole.height * share))).resize((round(wide * K), STRIP_ROWS * K), Image.LANCZOS)
    assert repeat % wide == 0
    for x in range(0, SIZE[0], tile.width):
        image.paste(tile, (x, STRIP * K))


def near_walls(image, field, colour, wide, share):
    """A crisp band of shade along the walls' foot."""
    fill(image, colour, less(field, grown(field, -wide)), share)


def diglett(image, field):
    image.paste(tiled('diglett_deck', 90), (0, 0))
    fill(image, (16, 52, 46), both(ImageChops.invert(field), mask(lambda d: d.rectangle((0, 0, SIZE[0], 44 * K), 255), 12)), .45)
    image.paste(stretched('diglett_floor', (0, 50, 256, 306)), (0, 0), field)
    near_walls(image, field, (206, 178, 142), 5.5, .55)
    near_walls(image, field, (160, 120, 96), 1.5, .5)
    fill(image, (252, 250, 246), field, .5)
    # Trodden earth round each hole.
    for i, (x, y) in enumerate(shapes.HOLES):
        noise = random.Random(i)
        rx, ry = 9.0, 7.8
        ring = [(x + rx * k * np.cos(a), y + ry * k * np.sin(a)) for a, k in ((j * np.pi / 9, noise.uniform(.86, 1.08)) for j in range(18))]
        fill(image, (222, 184, 138), both(field, polygon([art.at(p) for p in shapes.curve(ring, .5)])))
    strip(image, 'diglett_wall', 80, 240)


def gengar(image, field):
    image.paste(stretched('gengar_ground', (-6, 28, 262, 306)), (0, 0))
    fill(image, (14, 18, 74), mask(lambda d: d.rectangle((0, 0, SIZE[0], 40 * K), 255), 14), .8)
    # Night: what the moon lights is seen through its blue.
    image.paste(ImageChops.multiply(image, Image.new('RGB', SIZE, (236, 236, 240))))
    outside = ImageChops.invert(field)
    fill(image, (20, 26, 92), outside, .16)
    # What the fence and the walls stand on, darker.
    walls = mask(lambda d: (d.rectangle((0, 0, *art.at((153.5, 90))), 255), d.polygon([art.at(p) for p in ((4, 92), (153, 84), (161, 92), (104, 133), (56, 133))], 255)))
    fill(image, (18, 22, 84), both(walls, less(grown(field, 3.6), field)), .6)
    fill(image, (24, 30, 104), both(walls, less(field, grown(field, -2.2))), .5)
    strip(image, 'gengar_brick', 40, 120, .5)


def mewtwo(image, field):
    image.paste(tiled('mewtwo_plates', 128, 128), (0, 0))
    fill(image, (40, 38, 88), both(ImageChops.invert(field), mask(lambda d: d.rectangle((0, 0, SIZE[0], 44 * K), 255), 12)), .5)
    image.paste(stretched('mewtwo_floor', (0, 50, 256, 306)), (0, 0), field)
    fill(image, (250, 251, 255), field, .78)
    near_walls(image, field, (112, 112, 156), 5.0, .4)
    near_walls(image, field, (56, 54, 96), 1.4, .5)
    # The orbs' way round, let into the floor.
    x, y, r = shapes.ORBIT
    for a, b, colour, share in ((r + 2.2, r - 2.2, (96, 100, 140), .55), (r + 1.0, r - 1.0, (84, 206, 226), .8)):
        fill(image, colour, both(field, less(ellipse((x, y), a), ellipse((x, y), b))), share)
    strip(image, 'mewtwo_plates', 48, 240)


def shelf(image, deep):
    """The bed that the row of 20 is set in, over the top wall."""
    (x0, y), (x1, _) = shapes.METER[0], shapes.METER[-1]
    for wide, colour, share in ((4.6, deep, .9), (3.7, tuple(round(v * .55) for v in deep), .9)):
        bed = [(x0 - wide, y - wide), (x1 + wide, y - wide), (x1 + wide, y + wide), (x0 - wide, y + wide)]
        fill(image, colour, polygon([art.at(p) for p in shapes.curve([(*p, wide * .98) for p in bed], .3)]), share)


def meowth(image, field):
    # (A print is 16 old pixels from the next, as there.)
    image.paste(tiled('meowth_deck', 89.6), (0, 0))
    fill(image, (92, 40, 8), both(ImageChops.invert(field), mask(lambda d: d.rectangle((0, 0, SIZE[0], 38 * K), 255), 12)), .35)
    shelf(image, (124, 56, 10))
    image.paste(stretched('meowth_floor', (0, 50, 256, 306)), (0, 0), field)
    near_walls(image, field, (222, 178, 130), 5.5, .6)
    near_walls(image, field, (150, 92, 52), 1.5, .5)


def seel(image, field):
    image.paste(tiled('seel_deck', 89.6, 67.2), (0, 0))
    fill(image, (150, 84, 0), both(ImageChops.invert(field), mask(lambda d: d.rectangle((0, 0, SIZE[0], 38 * K), 255), 12)), .3)
    shelf(image, (196, 120, 8))
    image.paste(stretched('seel_floor', (0, 50, 256, 306)), (0, 0), field)
    near_walls(image, field, (112, 184, 214), 6.0, .55)
    near_walls(image, field, (236, 250, 255), 2.0, .75)


def main():
    name, out = sys.argv[1:]
    image = Image.new('RGB', SIZE, INK)
    field = stood_back(shapes.field(name), 1)
    {'diglett': diglett, 'gengar': gengar, 'mewtwo': mewtwo, 'meowth': meowth, 'seel': seel}[name](image, field)
    image.resize((256 * SCALE, ROWS * SCALE), Image.LANCZOS).save(out)


if __name__ == '__main__':
    main()
