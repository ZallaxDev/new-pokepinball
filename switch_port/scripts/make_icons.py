#!/usr/bin/env python3
"""The game's icon on every platform, from the logo's layers
(switch_port/art/menu/logo/N.png, drawn by hand by the maintainer: PROVENANCE.md),
on the main menu's background: its white and yellow sun rays (src/fe_menu.c).

The Switch's is the whole logo, as the menu shows it. Android's and the PC's are
the logo's Poké Ball with its black trail (layer 0), without lettering.

  make_icons.py           writes the committed icons (run again after changing
                          the logo, after menu_art.py, or this script):
                            switch_port/icon/icon.jpg      Switch, 256x256 JPEG
                            switch_port/icon/icon.ico      Windows, 16 to 256
                            switch_port/linux/new-pokepinball.png   Linux, 256
  make_icons.py android OUT   Android's launcher icon into OUT (the build's res
                          folder, android_port/scripts/build.sh): adaptive
                          (the rays behind, the ball and trail in the safe
                          circle in front) and the older square PNGs, at each
                          density.
  make_icons.py macos OUT macOS's icon into OUT, an AppIcon.iconset for iconutil
                          (macos_port/scripts/build.sh): the square icon with
                          the rounded corners and the margins macOS's have,
                          which it does not round itself.
"""
import os
import sys

import numpy as np
from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = os.path.join(HERE, '..')
LOGO = os.path.join(PORT, 'art', 'menu', 'logo')
MENU = os.path.join(PORT, 'art', 'menu', 'png')  # scripts/menu_art.py's
RAYS_TURN = -np.pi / 18 * 1.5  # one ray straight up
N = 1024  # the drawing's size; every output is scaled down from it

DENSITIES = {'mdpi': 1, 'hdpi': 1.5, 'xhdpi': 2, 'xxhdpi': 3, 'xxxhdpi': 4}
# macOS's rounded square within the drawing's N, and its corners' radius.
MACOS_SHAPE, MACOS_RADIUS = 824, 185


def layer(i):
    return Image.open(os.path.join(LOGO, f'{i}.png')).convert('RGBA')


# ---------- the main menu's background (src/fe_menu.c) ----------

def menu_background(side):
    """TitleBackground's gradient, without its thin lines and drifting
    outlines: at an icon's size they are only noise."""
    top, bottom = np.array((255, 255, 255.0)), np.array((0xdf, 0xe9, 0xf3))
    k = np.linspace(0, 1, side)[:, None, None]
    return np.broadcast_to(top + (bottom - top) * k, (side, side, 3)).copy()


def rays(img, centre, radius):
    """Rays(): 18 sun rays, each half its share of the turn, fading from the
    centre (.55 of #FFCF1F) through .18 at .45 of the radius to nothing."""
    side = img.shape[0]
    y, x = np.mgrid[0:side, 0:side] + .5
    x, y = x - centre[0], y - centre[1]
    r = np.hypot(x, y) / radius
    step = 2 * np.pi / 18
    lit = np.mod(np.arctan2(y, x) - RAYS_TURN, step) < step / 2
    alpha = np.interp(r, (0, .45, 1), (.55, .18, 0)) * .9 * lit
    return img + (np.array((255, 207, 31.0)) - img) * alpha[..., None]


def sunburst(side, radius, centre=(.5, .5)):
    """The menu's background with its rays, side wide; radius and centre in
    sides. Worked at twice the size: smooth edges."""
    s = side * 2
    img = rays(menu_background(s), (centre[0] * s, centre[1] * s), radius * s)
    img = Image.fromarray(np.round(img).astype(np.uint8), 'RGB')
    return img.resize((side, side), Image.LANCZOS).convert('RGBA')


# ---------- the Switch's: the whole logo ----------

def menu_logo():
    """The finished logo as the menu draws it (LogoDone: the outlined base,
    NEW on it, the shadow under both), from the menu's own pictures; on a
    clear canvas the logo's size plus the shadow's margin."""
    with open(os.path.join(MENU, 'offsets.txt')) as f:
        at = {n: (int(x), int(y)) for n, x, y in (l.split() for l in f if not l.startswith('#'))}

    def pic(name):
        return Image.open(os.path.join(MENU, name + '.png')).convert('RGBA')

    w, h = layer(0).size
    m = 2 * -at['logo_shadow'][0]
    out = Image.new('RGBA', (w + 2 * m, h + 2 * m))
    shadow = pic('logo_shadow')
    out.alpha_composite(shadow.resize((shadow.width * 2, shadow.height * 2), Image.LANCZOS),
                        (m + at['logo_shadow'][0], m + at['logo_shadow'][1] + 22))
    out.alpha_composite(pic('logo_base'), (m + at['logo_base'][0], m + at['logo_base'][1]))
    out.alpha_composite(pic('logo_4'), (m + at['logo_4'][0], m + at['logo_4'][1]))
    return out, m


def switch_icon():
    logo, m = menu_logo()
    width = logo.width - 2 * m
    s = N * .96 / width
    logo = logo.resize((round(logo.width * s), round(logo.height * s)), Image.LANCZOS)
    img = sunburst(N, width * s * 1.27 / N)  # the rays' reach beside the logo's width, as in the menu
    img.alpha_composite(logo, ((N - logo.width) // 2, (N - logo.height) // 2))
    return img.convert('RGB')


# ---------- Android's and the PC's: the ball and its trail ----------

def ball_and_trail():
    """Layer 0, the Poké Ball and its black trail, cropped."""
    im = layer(0)
    return im.crop(im.getbbox())


def enclosing_circle(im):
    """The smallest circle round what is drawn: its centre and radius."""
    a = np.array(im.getchannel('A'))
    pts = []
    for row in range(a.shape[0]):
        cols = np.flatnonzero(a[row] > 8)
        if cols.size:
            pts += [(cols[0], row + .5), (cols[-1] + 1, row + .5)]
    pts = np.array(pts, float)
    c = (pts.min(0) + pts.max(0)) / 2
    for i in range(4000):
        d = pts - c
        far = np.argmax((d ** 2).sum(1))
        c = c + d[far] * .5 / (i + 2)
    return c, np.sqrt(((pts - c) ** 2).sum(1).max())


def mark(side, width):
    """The ball and trail `width` of the icon wide, in its middle."""
    art = ball_and_trail()
    art = art.resize((round(side * width), round(side * width * art.height / art.width)), Image.LANCZOS)
    out = Image.new('RGBA', (side, side))
    out.alpha_composite(art, ((side - art.width) // 2, (side - art.height) // 2))
    return out


def backdrop(side, zoom=1.0):
    """The rays behind the ball and trail; zoom: how much of the side shows
    (Android's layers are larger than its mask)."""
    return sunburst(side, 1.05 * zoom)


def square(rounded):
    """The icon: the ball and trail on the rays, corners rounded or not."""
    img = backdrop(N)
    img.alpha_composite(mark(N, .90))
    if rounded:
        mask = Image.new('L', (N * 4, N * 4))
        ImageDraw.Draw(mask).rounded_rectangle((0, 0, N * 4 - 1, N * 4 - 1), radius=180 * 4, fill=255)
        img.putalpha(mask.resize((N, N), Image.LANCZOS))
    return img


def macos_icon():
    """The square icon, smaller, rounded and in the middle of a clear canvas."""
    side = MACOS_SHAPE
    shape = square(False).resize((side, side), Image.LANCZOS)
    mask = Image.new('L', (side * 4, side * 4))
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, side * 4 - 1, side * 4 - 1), radius=MACOS_RADIUS * 4, fill=255)
    shape.putalpha(mask.resize((side, side), Image.LANCZOS))
    out = Image.new('RGBA', (N, N))
    out.paste(shape, ((N - side) // 2,) * 2)
    return out


def adaptive_front():
    """Android's front layer: 108 units, the ball and trail whole inside the
    66-unit circle every launcher's mask keeps."""
    art = ball_and_trail()
    centre, r = enclosing_circle(art)
    s = N * 33 / 108 / r
    art = art.resize((round(art.width * s), round(art.height * s)), Image.LANCZOS)
    out = Image.new('RGBA', (N, N))
    out.paste(art, (round(N / 2 - centre[0] * s), round(N / 2 - centre[1] * s)))
    return out


def save_committed():
    os.makedirs(os.path.join(PORT, 'icon'), exist_ok=True)
    switch_icon().resize((256, 256), Image.LANCZOS).save(
        os.path.join(PORT, 'icon', 'icon.jpg'), quality=92, optimize=True)
    rounded = square(True)
    rounded.resize((256, 256), Image.LANCZOS).save(
        os.path.join(PORT, 'icon', 'icon.ico'),
        sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
    png = rounded.resize((256, 256), Image.LANCZOS)
    png.save(os.path.join(PORT, 'linux', 'new-pokepinball.png'), optimize=True)


def save_android(out):
    rounded = square(True)
    front = adaptive_front()
    back = backdrop(N, 72 / 108).convert('RGB')  # opaque, the whole 108 units
    for name, scale in DENSITIES.items():
        d = os.path.join(out, f'mipmap-{name}')
        os.makedirs(d, exist_ok=True)
        rounded.resize((round(48 * scale),) * 2, Image.LANCZOS).save(os.path.join(d, 'ic_launcher.png'))
        front.resize((round(108 * scale),) * 2, Image.LANCZOS).save(
            os.path.join(d, 'ic_launcher_foreground.png'))
        back.resize((round(108 * scale),) * 2, Image.LANCZOS).save(
            os.path.join(d, 'ic_launcher_background.png'))
    d = os.path.join(out, 'mipmap-anydpi-v26')
    os.makedirs(d, exist_ok=True)
    with open(os.path.join(d, 'ic_launcher.xml'), 'w') as f:
        f.write('<?xml version="1.0" encoding="utf-8"?>\n'
                '<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n'
                '    <background android:drawable="@mipmap/ic_launcher_background"/>\n'
                '    <foreground android:drawable="@mipmap/ic_launcher_foreground"/>\n'
                '</adaptive-icon>\n')


def save_macos(out):
    full = macos_icon()
    os.makedirs(out, exist_ok=True)
    for points in (16, 32, 128, 256, 512):
        for scale, suffix in ((1, ''), (2, '@2x')):
            full.resize((points * scale,) * 2, Image.LANCZOS).save(
                os.path.join(out, f'icon_{points}x{points}{suffix}.png'), optimize=True)


def main():
    if len(sys.argv) == 3 and sys.argv[1] == 'android':
        save_android(sys.argv[2])
    elif len(sys.argv) == 3 and sys.argv[1] == 'macos':
        save_macos(sys.argv[2])
    elif len(sys.argv) == 1:
        save_committed()
    else:
        sys.exit(__doc__)


if __name__ == '__main__':
    main()
