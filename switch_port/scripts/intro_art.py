#!/usr/bin/env python3
"""Writes the intro's text art (switch_port/art/intro/): the copyright
screen, the title's 44 frames and its sparkle, in scripts/stroke_font.py's
hand-drawn letters.

    intro_art.py ROOT     ROOT: the repository (data/rom_2.s is read)

The title's frames keep the original's choreography: each frame places
letters where the original's sprite set gIntroTitleTextAnimFrameN puts its
letter tiles (positions and sizes only; a letter in an 8x8 box is the
letter squashed as it lands). The files are committed; run this again only
to change the letters' look.
"""
import math
import os
import re
import sys

sys.path.insert(0, os.path.dirname(__file__))
import stroke_font  # noqa: E402

WHITE = '#ffffff'
OUT = os.path.join(os.path.dirname(__file__), '..', 'art', 'intro')


def svg(view, body):
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="%s">\n%s</svg>\n' %
            (' '.join('%g' % v for v in view), body))


def text(s, x, top, cap, weight, colour=WHITE, sx=None, gap=2.4):
    """s with its capitals' top at (x, top), cap height cap pixels, stroke
    weight in pixels; sx: horizontal scale (default the vertical one)."""
    sy = cap / 10
    sx = sy if sx is None else sx
    return ('  <path d="%s" fill="none" stroke="%s" stroke-width="%g" %s '
            'transform="matrix(%g 0 0 %g %g %g)"/>\n' %
            (stroke_font.path(s, gap), colour, weight / math.sqrt(sx * sy), stroke_font.STYLE, sx, sy, x, top))


# ── Copyright ────────────────────────────────────────────────────────────

# Each line as the original sets it: (row, [(text, first column of each
# glyph, bold)]). The rows' capitals start one pixel under the row's y.
COPYRIGHT = [
    (48, [('\u00a9', [56], False), ('2003', [65, 70, 75, 80], False),
          ('Pok\u00e9mon.', [113, 120, 127, 134, 141, 150, 157, 164], True)]),
    (64, [('\u00a91995-2003', [56, 65, 68, 73, 78, 83, 87, 92, 97, 102], False),
          ('Nintendo', [113, 121, 124, 131, 136, 143, 150, 157], True)]),
    (80, [('\u00a91995-2003', [56, 65, 68, 73, 78, 83, 87, 92, 97, 102], False),
          ('CreaturesInc.', [113, 120, 125, 130, 135, 139, 144, 149, 154, 161, 163, 168, 173], False)]),
    (96, [('\u00a91995-2003', [56, 65, 68, 73, 78, 83, 87, 92, 97, 102], False),
          ('GAMEFREAKinc.', [113, 119, 126, 133, 140, 145, 151, 156, 163, 171, 173, 178, 183], False)]),
]


def copyright():
    import copyright_font as F
    from zallax_logo import rounded
    body = ''
    for row, runs in COPYRIGHT:
        for s, columns, bold in runs:
            glyphs = F.BOLD if bold else F.THIN
            for c, x in zip(s, columns):
                for shape in glyphs[c]:
                    d = ' '.join(rounded([(x + px, row + 1 + py, rad) for px, py, rad in contour])
                                 for contour in shape)
                    body += '  <path d="%s" fill="%s"/>\n' % (d, WHITE)
    return svg((0, 0, 256, 256), body)


# ── The title ────────────────────────────────────────────────────────────

LETTERS = 'Pokémnibal'
# Letter tiles: the first copy (0..10), the second (11..21), squashed (64..74);
# m is two tiles wide.
TILE_LETTER = {}
for base in (0x00, 0x0b, 0x40):
    for i, c in enumerate('Poké'):
        TILE_LETTER[base + i] = c
    TILE_LETTER[base + 4] = 'm'
    for i, c in enumerate('nibal'):
        TILE_LETTER[base + 6 + i] = c
TILE_LETTER[0x24] = 'm'  # the lower half of m, as it rises: drawn squashed

SIZES = {'8x8': (8, 8), '8x16': (8, 16), '16x8': (16, 8), '16x16': (16, 16), '32x16': (32, 16),
         '16x32': (16, 32), '32x32': (32, 32), '64x64': (64, 64)}


def sprite_sets(root):
    src = open(os.path.join(root, 'data', 'rom_2.s')).read()
    sets = {}
    for m in re.finditer(r'^gIntroTitleTextAnimFrame(\d+)SpriteSet::.*?\n\.2byte \d+\n((?:\s+packed_sprite_oaml.*\n)+)',
                         src, re.M):
        pieces = []
        for line in m.group(2).strip().split('\n'):
            d = dict(re.findall(r'(\w+)=([^,\s]+)', line))
            w, h = SIZES[d['spriteSize'].replace('SPRITE_SIZE_', '')]
            pieces.append((int(d['x'], 0), int(d['y'], 0), w, h, int(d['tileNum'], 0)))
        sets[int(m.group(1))] = pieces
    return sets


def letter(c, x, y, w, h):
    """c in a w x h box at (x, y): a 16-high box holds it standing (cap
    height 12, weight 2.2), an 8-high one squashed to half."""
    gw = stroke_font.GLYPHS[c][0]
    weight = 2.2
    cap = 12 if h == 16 else 6
    top = y + (2 if h == 16 else 1)
    sy = cap / 10
    sx = min(1.2, (w - weight - 0.6) / gw) if gw > 0 else sy
    x0 = x + (w - gw * sx) / 2
    return text(c, x0, top, cap, weight if h == 16 else 1.9, sx=sx)


def star(r, rot=0.0, colour=WHITE, waist=0.13):
    """A four-pointed sparkle of radius r about (0, 0)."""
    pts = []
    for k in range(4):
        a = math.radians(rot + 90 * k)
        b = math.radians(rot + 90 * k + 45)
        pts.append((math.sin(a) * r, -math.cos(a) * r, math.sin(b) * r * waist * 1.4, -math.cos(b) * r * waist * 1.4))
    d = 'M%.3f,%.3f' % pts[0][:2]
    for k in range(4):
        tip = pts[(k + 1) % 4]
        d += ' Q%.3f,%.3f %.3f,%.3f' % (pts[k][2], pts[k][3], tip[0], tip[1])
    return '  <path d="%s Z" fill="%s"/>\n' % (d, colour)


def rays(r, rot, width, colour):
    body = ''
    for k in range(2):
        a = math.radians(rot + 90 * k)
        dx, dy = math.sin(a) * r, -math.cos(a) * r
        body += ('  <line x1="%.3f" y1="%.3f" x2="%.3f" y2="%.3f" stroke="%s" stroke-width="%g" '
                 'stroke-linecap="round"/>\n' % (-dx, -dy, dx, dy, colour, width))
    return body


# The sparkle (frames 37..43): a speck, a star growing, then thin rays.
SPARKLE = {
    37: (lambda: star(1.2), (-8, -8, 16, 16)),
    38: (lambda: star(5.5), (-16, -16, 32, 32)),
    39: (lambda: star(9), (-16, -16, 32, 32)),
    40: (lambda: star(12, 8), (-16, -16, 32, 32)),
    41: (lambda: rays(22, 20, 0.9, '#e8e8f0') + star(10, 14), (-24, -24, 48, 48)),
    42: (lambda: rays(24, 28, 0.8, '#e0e0e8') + star(3.5, 28), (-24, -24, 48, 48)),
    43: (lambda: rays(24, 34, 0.55, '#b8b8c8') + star(2, 34, '#d8d8e0'), (-24, -24, 48, 48)),
}


def title(sets, n):
    if n in SPARKLE:
        draw, view = SPARKLE[n]
        return svg(view, draw())
    pieces = sets[n]
    if n == 36:
        # The finished title as one picture (the original's four 32x16
        # pieces, scaled together as it recedes): frame 35's letters.
        pieces = [p for p in sets[35]]
    body = ''
    for x, y, w, h, tile in pieces:
        if tile in TILE_LETTER:
            body += letter(TILE_LETTER[tile], x, y, w, h)
    xs = [p[0] for p in pieces] + [p[0] + p[2] for p in pieces]
    ys = [p[1] for p in pieces] + [p[1] + p[3] for p in pieces]
    return svg((min(xs), min(ys), max(xs) - min(xs), max(ys) - min(ys)), body)


def main():
    root = sys.argv[1]
    os.makedirs(OUT, exist_ok=True)
    open(os.path.join(OUT, 'copyright.svg'), 'w').write(copyright())
    sets = sprite_sets(root)
    for n in range(44):
        open(os.path.join(OUT, 'title_%d.svg' % n), 'w').write(title(sets, n))


if __name__ == '__main__':
    main()
