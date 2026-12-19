#!/usr/bin/env python3
"""Scene 1's yellow band (switch_port/art/intro/s1_bg1.svg) as vectors: its
recorded picture holds the colour it had before its palette came up, so it
is drawn from the original's lines (slopes 1:2 and 1:4) instead.

    scene1_art.py
"""
import math
import os
import sys


OUT = os.path.join(os.path.dirname(__file__), '..', 'art', 'intro')

BROWN = '#8c2910'
YELLOW = '#ffde73'


def svg(view, body, defs=''):
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="%s">\n%s%s</svg>\n' %
            (' '.join('%g' % v for v in view), '<defs>%s</defs>\n' % defs if defs else '', body))


def path(d, fill, extra=''):
    return '  <path d="%s" fill="%s"%s/>\n' % (d, fill, extra)


def pts(points):
    return 'M' + ' L'.join('%.3f,%.3f' % tuple(p) for p in points) + ' Z'


# ── The bands (layers 1 and 2, 512 x 256) ─────────────────────────────────

def bands():
    edge = lambda y: 256 - y / 2               # the band's left edge
    split = lambda x: 51 + (x - 230.5) / 4     # brown above, yellow below
    yellow = [(edge(51), 51), (496, split(496)), (496, 256), (edge(256), 256)]
    brown = [(edge(0), 0), (496, 0), (496, split(496)), (edge(51), 51)]
    bg1 = svg((0, 0, 512, 256), path(pts(yellow), YELLOW))
    bg2 = svg((0, 0, 512, 256), path(pts(brown), BROWN) + path(pts(yellow), YELLOW))
    return bg1, bg2


def main():
    os.makedirs(OUT, exist_ok=True)
    open(os.path.join(OUT, 's1_bg1.svg'), 'w').write(bands()[0])


if __name__ == '__main__':
    main()
