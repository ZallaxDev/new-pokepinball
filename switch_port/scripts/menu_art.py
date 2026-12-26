#!/usr/bin/env python3
"""Makes the title menu's pictures (art/menu/png/) from the project logo's
layers (art/menu/logo/0..6.png); run by hand when they change, its output is
kept in git so builds need neither them nor this script.

  python3 scripts/menu_art.py

Pictures:
  logo_N        each logo layer cropped to what it covers (offsets.txt has
                where it sits in the 1319x726 logo)
  logo_ball, logo_trail  layer 0 split into the ball and its speed trail,
                for the logo's entrance
  logo_outline  the white border round the whole logo (full-logo.png has it,
                the layers do not): their joined silhouette grown by 6 px,
                on a canvas MARGIN px larger on every side, which it goes past
  logo_base     the finished logo less NEW, on that canvas (NEW is always drawn on its own,
                so its idle pulse never shows a second copy under it)
  logo_shadow   the outline's silhouette, blurred, at half size
  pokeball      a pokeball, for cursors and the press start line
The menus' words were pictures here too (t_*) until they became run-time
text now, in the player's language (fe_menu.c draws them in the same looks).
"""
import os

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
ART = os.path.join(HERE, '..', 'art', 'menu')
OUT = os.path.join(ART, 'png')
LOGO_W, LOGO_H = 1319, 726
MARGIN = 12  # (the letters reach the logo's own edge)
NAVY = (20, 35, 79, 255)

offsets = []


def save(name, im, ox=0, oy=0):
    im.save(os.path.join(OUT, name + '.png'), optimize=True)
    offsets.append('%s %d %d' % (name, ox, oy))


def logo():
    layers = [Image.open(os.path.join(ART, 'logo', '%d.png' % i)).convert('RGBA') for i in range(7)]
    for i, im in enumerate(layers):
        x0, y0, x1, y1 = im.getbbox()
        x0, y0 = max(x0 - 2, 0), max(y0 - 2, 0)
        x1, y1 = min(x1 + 2, LOGO_W), min(y1 + 2, LOGO_H)
        save('logo_%d' % i, im.crop((x0, y0, x1, y1)), x0, y0)

    # Layer 0 split for its entrance: the ball alone (it spins in), then
    # the speed trail (it streaks out from behind the ball).
    bx, by, br = 439, 363, 358
    disc = Image.new('L', (LOGO_W * 4, LOGO_H * 4))
    ImageDraw.Draw(disc).ellipse(((bx - br) * 4, (by - br) * 4, (bx + br) * 4, (by + br) * 4), fill=255)
    disc = disc.resize((LOGO_W, LOGO_H), Image.LANCZOS)
    a0 = layers[0].split()[3]
    ball = layers[0].copy()
    ball.putalpha(Image.fromarray((np.array(a0, np.uint32) * np.array(disc) // 255).astype(np.uint8)))
    trail = layers[0].copy()
    trail.putalpha(Image.fromarray((np.array(a0, np.uint32) * (255 - np.array(disc)) // 255).astype(np.uint8)))
    for name, im in (('logo_ball', ball), ('logo_trail', trail)):
        x0, y0, x1, y1 = im.getbbox()
        save(name, im.crop((x0, y0, x1, y1)), x0, y0)

    comp = Image.new('RGBA', (LOGO_W, LOGO_H))
    for im in layers:
        comp.alpha_composite(im)
    # The outline: the joined silhouette grown by a 6 px disc, worked at 2x
    # for a smooth edge (matches full-logo.png to 0.2/255 mean alpha, but for
    # the left, where that one's is cut).
    w, h = LOGO_W + 2 * MARGIN, LOGO_H + 2 * MARGIN
    large = Image.new('L', (w, h))
    large.paste(comp.split()[3], (MARGIN, MARGIN))
    sil = np.array(large.resize((w * 2, h * 2), Image.BILINEAR)) > 127
    r = 12
    pad = np.pad(sil, r + 2)
    grown = np.zeros_like(pad)
    for dy in range(-r, r + 1):
        for dx in range(-r, r + 1):
            if dx * dx + dy * dy <= r * r + r:
                grown |= np.roll(np.roll(pad, dy, 0), dx, 1)
    grown = grown[r + 2:-(r + 2), r + 2:-(r + 2)]
    alpha = Image.fromarray((grown * 255).astype(np.uint8)).resize((w, h), Image.LANCZOS)
    outline = Image.new('RGBA', (w, h), (255, 255, 255, 0))
    outline.putalpha(alpha)
    save('logo_outline', outline, -MARGIN, -MARGIN)

    base = outline.copy()
    for i in (0, 3, 6, 5, 1, 2):
        base.alpha_composite(layers[i], (MARGIN, MARGIN))
    save('logo_base', base, -MARGIN, -MARGIN)

    # Shadow: 60 px margin each side at full size, kept at half size.
    m = 60
    sh = Image.new('L', (LOGO_W + 2 * m, LOGO_H + 2 * m))
    sh.paste(alpha, (m - MARGIN, m - MARGIN))
    sh = sh.filter(ImageFilter.GaussianBlur(16)).resize(((LOGO_W + 2 * m) // 2, (LOGO_H + 2 * m) // 2), Image.LANCZOS)
    shadow = Image.new('RGBA', sh.size, (16, 30, 70, 0))
    shadow.putalpha(sh.point(lambda v: v * 115 // 255))
    save('logo_shadow', shadow, -m, -m)


def pokeball():
    s = 4  # drawn at 4x, then reduced: smooth edges
    n = 256 * s
    im = Image.new('RGBA', (n, n))
    d = ImageDraw.Draw(im)
    c, r = n / 2, n / 2 - 2 * s
    i = r * .86
    d.ellipse((c - r, c - r, c + r, c + r), fill=NAVY)
    d.pieslice((c - i, c - i, c + i, c + i), 180, 360, fill=(227, 32, 58, 255))
    d.pieslice((c - i, c - i, c + i, c + i), 0, 180, fill=(255, 255, 255, 255))
    d.rectangle((c - i, c - r * .1, c + i, c + r * .1), fill=NAVY)
    d.ellipse((c - r * .34, c - r * .34, c + r * .34, c + r * .34), fill=NAVY)
    d.ellipse((c - r * .2, c - r * .2, c + r * .2, c + r * .2), fill=(255, 255, 255, 255))
    # Highlight on the red half.
    hl = Image.new('RGBA', (n, n))
    ImageDraw.Draw(hl).ellipse((c - i * .62, c - i * .61, c - i * .22, c - i * .39), fill=(255, 255, 255, 140))
    hl = hl.rotate(34, center=(c - i * .42, c - i * .5))
    im.alpha_composite(hl)
    save('pokeball', im.resize((256, 256), Image.LANCZOS))


def main():
    os.makedirs(OUT, exist_ok=True)
    for f in os.listdir(OUT):
        os.remove(os.path.join(OUT, f))
    logo()
    pokeball()
    with open(os.path.join(OUT, 'offsets.txt'), 'w') as f:
        f.write('# name x y: where a picture sits in its whole (logo pixels)\n')
        f.write('\n'.join(offsets) + '\n')


if __name__ == '__main__':
    main()
