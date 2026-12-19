#!/usr/bin/env python3
"""The launcher icon: the menus' pokeball (switch_port/art/menu/png, drawn
for the port) on a navy disc, at each density, into OUT/mipmap-*/.

  make_icon.py OUT
"""
import os
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
BALL = os.path.join(HERE, '..', '..', 'switch_port', 'art', 'menu', 'png', 'pokeball.png')
SIZES = {'mdpi': 48, 'hdpi': 72, 'xhdpi': 96, 'xxhdpi': 144, 'xxxhdpi': 192}


def icon(size):
    big = size * 4
    img = Image.new('RGBA', (big, big), (0, 0, 0, 0))
    draw = ImageDraw.Draw(img)
    draw.ellipse((big * 0.02, big * 0.02, big * 0.98, big * 0.98), fill=(20, 35, 79, 255))
    ball = Image.open(BALL).convert('RGBA')
    side = int(big * 0.7)
    ball = ball.resize((side, side), Image.LANCZOS)
    img.alpha_composite(ball, ((big - side) // 2, (big - side) // 2))
    return img.resize((size, size), Image.LANCZOS)


def main():
    out = sys.argv[1]
    for name, size in SIZES.items():
        d = os.path.join(out, f'mipmap-{name}')
        os.makedirs(d, exist_ok=True)
        icon(size).save(os.path.join(d, 'ic_launcher.png'))


if __name__ == '__main__':
    main()
