"""The copyright screen's typeface, redrawn as outlines.

The original's text is a small rounded-square sans: capitals 7 pixels high,
the lower case 5, a thin weight of 1-pixel strokes and a bold one of
2-pixel stems with 1-pixel bars; curves are corners cut round. Each glyph
here is that design drawn with exact geometry: rectangles, 45-degree (or
the A's and N's steeper) bands and one corner radius per weight, in the
original's pixel units (x right from the glyph's left edge, y down from the
capitals' top; the lower case starts at y=2, the baseline is y=7).

A glyph is a list of shapes, a shape a list of contours (the later ones its
holes), a contour a list of (x, y, corner radius). Shapes may overlap: each
is filled on its own.
"""

R = 1.5     # thin weight: corner radius outside (inside R - 1)
r = 0.5
RB = 1.75   # bold weight: corner radius outside
rb = 0.3    # bold counters: nearly square


def rect(x0, y0, x1, y1, tl=0.0, tr=0.0, br=0.0, bl=0.0):
    return [(x0, y0, tl), (x1, y0, tr), (x1, y1, br), (x0, y1, bl)]


def box(x0, y0, x1, y1, rad):
    return rect(x0, y0, x1, y1, rad, rad, rad, rad)


def poly(*pts):
    return [p if len(p) == 3 else (p[0], p[1], 0.0) for p in pts]


THIN = {
    '0': [[box(0, 0, 4, 7, R), box(1, 1, 3, 6, r)]],
    '1': [[poly((0, 1), (1, 0), (2, 0), (2, 7), (1, 7), (1, 2), (0, 2))]],
    '2': [[poly((0, 2), (0, 0, R), (4, 0, R), (4, 3), (3, 3), (3, 1, r), (1, 1, r), (1, 2))],
          [poly((3, 2), (4, 2), (4, 3), (1, 6), (0, 6), (0, 5))],
          [rect(0, 6, 4, 7)]],
    '3': [[poly((0, 2), (0, 0, R), (4, 0, R), (4, 4, R), (1, 4), (1, 3), (3, 3, r), (3, 1, r), (1, 1, r), (1, 2))],
          [poly((1, 3), (4, 3, R), (4, 7, R), (0, 7, R), (0, 5), (1, 5), (1, 6, r), (3, 6, r), (3, 4, r), (1, 4))]],
    '5': [[poly((0, 0), (4, 0), (4, 1), (1, 1), (1, 3), (4, 3, R), (4, 7, R), (0, 7), (0, 6), (3, 6, r),
                (3, 4, r), (0, 4))]],
    '9': [[poly((0, 4, R), (0, 0, R), (4, 0, R), (4, 7, R), (0, 7), (0, 6), (3, 6, r), (3, 4)),
           box(1, 1, 3, 3, r)]],
    '-': [[rect(0, 3, 3, 4)]],
    '.': [[rect(0, 6, 1, 7)]],
    ' ': [],
    'C': [[poly((6, 2), (6, 0, R), (0, 0, R), (0, 7, R), (6, 7, R), (6, 5), (5, 5), (5, 6, r), (1, 6, r),
                (1, 1, r), (5, 1, r), (5, 2))]],
    'G': [[poly((5, 2), (5, 0, R), (0, 0, R), (0, 7, R), (5, 7), (5, 3), (3, 3), (3, 4), (4, 4), (4, 6),
                (1, 6, r), (1, 1, r), (4, 1, r), (4, 2))]],
    'E': [[rect(0, 0, 1, 7)], [rect(0, 0, 4, 1)], [rect(0, 3, 4, 4)], [rect(0, 6, 4, 7)]],
    'F': [[rect(0, 0, 1, 7)], [rect(0, 0, 4, 1)], [rect(0, 3, 4, 4)]],
    'I': [[rect(0, 0, 1, 7)]],
    'R': [[poly((0, 0), (5, 0, R), (5, 4, R), (1, 4), (1, 7), (0, 7)), box(1, 1, 4, 3, r)],
          [poly((3, 4), (4.1, 4), (5, 5.8), (5, 7), (4.5, 7))]],
    'K': [[rect(0, 0, 1, 7)],
          [poly((1, 2), (3, 0), (4.4, 0), (1, 3.4))],
          # The leg (slope 2, 1.2 across) starts on the arm's centre line.
          [poly((1.4333, 2.2667), (2.2333, 1.4667), (5, 7), (3.8, 7))]],
    'M': [[rect(0, 0, 1, 7)], [rect(5, 0, 6, 7)],
          [poly((0, 0), (1.414, 0), (3, 1.9), (4.586, 0), (6, 0), (3, 3.6))]],
    'r': [[rect(0, 2, 1, 7)], [poly((1, 3), (2, 2), (4, 2), (4, 3), (2.4, 3), (1, 4.4))]],
    'n': [[rect(0, 2, 1, 7)],
          [poly((1, 3), (2, 2), (4, 2, R), (4, 7), (3, 7), (3, 3, r), (2.4, 3), (1, 4.4))]],
    'e': [[poly((0, 7, R), (0, 2, R), (4, 2, R), (4, 5), (1, 5), (1, 6, r), (3.5, 6), (3.5, 7)),
           box(1, 3, 3, 4, 0.3)]],
    'a': [[poly((0, 2), (4, 2, R), (4, 7), (0, 7, R), (0, 4, R), (3, 4), (3, 3), (0, 3)), box(1, 5, 3, 6, 0.3)]],
    't': [[rect(1, 1, 2, 7)], [rect(0, 2, 3, 3)]],
    'u': [[poly((0, 2), (1, 2), (1, 6, r), (3, 6), (3, 2), (4, 2), (4, 7), (0, 7, R))]],
    's': [[poly((4, 2), (0, 2, R), (0, 5, R), (2, 5), (2, 4), (1, 4, r), (1, 3, r), (4, 3))],
          [poly((2, 4), (4, 4, R), (4, 7, R), (0, 7), (0, 6), (3, 6, r), (3, 5, r), (2, 5))]],
    'c': [[poly((4, 4), (3, 4), (3, 3, r), (1, 3, r), (1, 6, r), (3, 6, r), (3, 5), (4, 5), (4, 7, R), (0, 7, R),
                (0, 2, R), (4, 2, R))]],
    'i': [[rect(0, 0, 1, 1)], [rect(0, 2, 1, 7)]],
}


def circle(cx, cy, rad, n=64):
    import math
    return [(cx + rad * math.cos(2 * math.pi * k / n), cy + rad * math.sin(2 * math.pi * k / n), 0.0)
            for k in range(n)]


# The copyright sign: a ring 8 pixels across (from y=-1) round a small c.
THIN['©'] = [[circle(4, 3, 4), circle(4, 3, 3)],
             [poly((5.5, 1), (2, 1, R), (2, 5, R), (5.5, 5), (5.5, 4), (3, 4, r), (3, 2, r), (5.5, 2))]]

# The thin A: legs from a flat top 1.2 wide to a base 6 wide, 1.2 thick
# across, the bar at y=4.
_k = 2.4 / 7
THIN['A'] = [[poly((2.4, 0), (3.6, 0), (6, 7), (4.8, 7), (3.6 + 5 * _k - 1.2, 5), (2.4 - 5 * _k + 1.2, 5),
                   (1.2, 7), (0, 7)),
              poly((3, 1.75), (2.4 + 4 * _k, 4), (3.6 - 4 * _k, 4))]]

BOLD = {
    'P': [[poly((0, 0), (6, 0, RB), (6, 5, RB), (2, 5), (2, 7), (0, 7)), box(2, 1, 4, 4, rb)]],
    'o': [[box(0, 2, 6, 7, RB), box(2, 3, 4, 6, rb)]],
    'k': [[rect(0, 0, 2, 7)],
          [poly((4, 2), (6, 2), (3.5, 4.5), (1.5, 4.5))],
          [poly((2, 4.5), (4, 4.5), (6, 6.5), (6, 7), (4.5, 7))]],
    'é': [[poly((0, 7, RB), (0, 2, RB), (6, 2, RB), (6, 5), (2, 5), (2, 6, rb), (6, 6), (6, 7, 1.0)),
           box(2, 3, 4, 4, rb)],
          [poly((1, 1), (4, 1), (6, -1), (3, -1))]],
    'e': [[poly((0, 7, RB), (0, 2, RB), (6, 2, RB), (6, 5), (2, 5), (2, 6, rb), (6, 6), (6, 7, 1.0)),
           box(2, 3, 4, 4, rb)]],
    'm': [[rect(0, 2, 2, 7)], [rect(3, 2, 5, 7, 0, RB, 0, 0)], [rect(6, 2, 8, 7, 0, RB, 0, 0)],
          [rect(0, 3, 8, 4)]],
    'n': [[rect(0, 2, 2, 7)],
          [poly((2, 3), (3, 2), (6, 2, RB), (6, 7), (4, 7), (4, 3, rb), (3, 3), (2, 4))]],
    'N': [[rect(0, 0, 2, 7)], [rect(5, 0, 7, 7)],
          [poly((1, 0), (1.8, 0), (5, 3.2), (5, 5.75), (1, 1.75))]],
    'i': [[rect(0, 0, 2, 1)], [rect(0, 2, 2, 7)]],
    't': [[rect(1, 1, 3, 7)], [rect(0, 2, 4, 3)]],
    'd': [[poly((4, 0), (6, 0), (6, 7), (0, 7, RB), (0, 2, RB), (4, 2)), box(2, 3, 4, 6, rb)]],
    '.': [[rect(0, 6, 1, 7)]],
}
