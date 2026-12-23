#!/usr/bin/env python3
"""Ruby and Sapphire lights drawn as vectors for the remastered board backgrounds: the
E-V-O and G-E-T arrows, the four lane lights (H-O-L-E), the ball upgrade's
three lights, the saver sign, the three above it (Poke Balls, CATCH!, EVO), and the
glass capsules and bar set in the floor.

    ruby_lights_art.py OUT.svg [sapphire]

switch_port/assets/ruby_lights.svg is this script's output, kept in the
repository; board_lights.py turns it into the table's data. Drawn by hand
after the board's own: every shape is placed in board pixels where the
original's is, with its colours, in each of the states the game shows it in
(unlit, lit). Nothing is traced from the pixels: the arrows are rounded
polygons, the letters strokes of one small font, the lights circles.

Each piece is a <g data-piece> with one <g data-state> per look; the table
shows the first whose data-when holds (conditions on the game's live
layer, see board_lights.py). A band (data-ref="out") goes under each
piece, wider than its outline: there the table shows the playfield around
the piece, so no pixel of the original's edge stays in sight.

(The HATCH, BUMPER, MART and CATCH arrows and the centre ball are redrawn
by the Ruby 3D finish, scripts/ruby_inserts.py and shaders/ruby_finish.glsl.)
"""
import math
import sys

SAPPHIRE = sys.argv[2:] == ['sapphire']

# The board's palette (BG colours as the board draws them).
OUTLINE = '#425a5a'
EVO_OFF, EVO_ON = '#08ad00', '#00e700'
EVO_LETTER_OFF = '#8cde94'
GET_OFF, GET_ON = '#b50042', '#f71021'
GET_LETTER_OFF = '#ef425a'
if SAPPHIRE:
    OUTLINE = '#29365b'
    EVO_OFF, EVO_ON, EVO_LETTER_OFF = '#006b29', '#00ce4a', '#009c4a'
    GET_OFF, GET_ON, GET_LETTER_OFF = '#d60039', '#f73921', '#adadad'
NAVY = '#183984'
CREAM, TAN = '#ffdead', '#ceb573'
LANE_ON = '#d60039'
GLASS, GLINT = '#d6e7ff', '#0884d6'
BALL_RIM_OFF, BALL_TOP_OFF = '#ff9c8c', '#ffdede'
WHITE = '#ffffff'

# Strokes, in board pixels: the letters inside the small arrows, the lane
# lights' letters.
THIN = 1.05
LANE = 1.3
# How far a piece's band reaches past its outline.
BAND = 1.6

out = []


def f(v):
    return ('%.3f' % v).rstrip('0').rstrip('.')


def pts(points):
    return ' '.join('%s,%s' % (f(x), f(y)) for x, y in points)


def glow(off, on):
    """How much brighter the lit colour is (the table's lamps: the most any
    channel rises over the unlit art)."""
    a = [int(off[i:i + 2], 16) for i in (1, 3, 5)]
    b = [int(on[i:i + 2], 16) for i in (1, 3, 5)]
    return max(0, max(y - x for x, y in zip(a, b))) / 255


# ── Geometry ───────────────────────────────────────────────────────────────

def norm(v):
    d = math.hypot(*v)
    return (v[0] / d, v[1] / d)


def rounded(poly, r):
    """A closed path through the polygon with its corners rounded (radius r,
    less where an edge is short)."""
    n = len(poly)
    d = ''
    for i in range(n):
        p, v, q = poly[i - 1], poly[i], poly[(i + 1) % n]
        a, b = norm((p[0] - v[0], p[1] - v[1])), norm((q[0] - v[0], q[1] - v[1]))
        cos = max(-1.0, min(1.0, a[0] * b[0] + a[1] * b[1]))
        half = math.acos(cos) / 2
        t = r / math.tan(half) if half > 1e-3 else 0
        t = min(t, 0.45 * math.dist(p, v), 0.45 * math.dist(q, v))
        s, e = (v[0] + a[0] * t, v[1] + a[1] * t), (v[0] + b[0] * t, v[1] + b[1] * t)
        d += ('M' if i == 0 else 'L') + '%s,%s Q%s,%s %s,%s ' % (f(s[0]), f(s[1]), f(v[0]), f(v[1]), f(e[0]), f(e[1]))
    return d + 'Z'


def inset(poly, d):
    """The convex polygon moved in by d on every side (clockwise on screen)."""
    lines = []
    n = len(poly)
    area = sum(poly[i][0] * poly[(i + 1) % n][1] - poly[(i + 1) % n][0] * poly[i][1] for i in range(n))
    s = 1 if area > 0 else -1
    for i in range(n):
        a, b = poly[i], poly[(i + 1) % n]
        t = norm((b[0] - a[0], b[1] - a[1]))
        nrm = (-t[1] * s, t[0] * s)  # inward
        lines.append(((a[0] + nrm[0] * d, a[1] + nrm[1] * d), t))
    res = []
    for i in range(n):
        (p, u), (q, w) = lines[i - 1], lines[i]
        den = u[0] * w[1] - u[1] * w[0]
        if abs(den) < 1e-9:
            res.append(q)
            continue
        k = ((q[0] - p[0]) * w[1] - (q[1] - p[1]) * w[0]) / den
        res.append((p[0] + u[0] * k, p[1] + u[1] * k))
    return res


def shift(poly, dx, dy):
    return [(x + dx, y + dy) for x, y in poly]


def mirror(poly, axis=120):
    return [(2 * axis - x, y) for x, y in reversed(poly)]


def arc_points(cx, cy, r, a0, a1, step=2.0):
    """Points along a circle from angle a0 to a1 (degrees, y down)."""
    n = max(2, int(abs(a1 - a0) / step) + 1)
    return [(cx + r * math.cos(math.radians(a0 + (a1 - a0) * i / (n - 1))),
             cy + r * math.sin(math.radians(a0 + (a1 - a0) * i / (n - 1)))) for i in range(n)]


# ── Letters ────────────────────────────────────────────────────────────────
# Stroke centre lines, in a box from its top-left corner: the small
# arrows' letters 4x5, the lane lights' 6x6. A glyph starting with F is an
# area instead (filled, its outline round it).
THIN_GLYPHS = {
    'E': 'M3.6,0.5H0.5V4.5H3.6M0.5,2.5H3.2',
    'V': 'M0.3,0.4L2,4.6L3.7,0.4',
    'O': 'M1.3,0.5H2.7Q3.5,0.5 3.5,1.3V3.7Q3.5,4.5 2.7,4.5H1.3Q0.5,4.5 0.5,3.7V1.3Q0.5,0.5 1.3,0.5Z',
    'G': 'M3.5,1.2Q3.4,0.5 2.6,0.5H1.3Q0.5,0.5 0.5,1.3V3.7Q0.5,4.5 1.3,4.5H2.7Q3.5,4.5 3.5,3.7V2.6H2.1',
    'T': 'M0.2,0.5H3.8M2,0.5V4.6',
    '1': 'M0.9,1.4L2.1,0.5V4.6',
    '5': 'M3.4,0.5H0.7V2.3H2.6Q3.5,2.3 3.5,3.2V3.6Q3.5,4.5 2.6,4.5H0.5',
}
THIN_GLYPHS['0'] = THIN_GLYPHS['O']
LANE_GLYPHS = {
    'H': 'M1.2,0.8V5.2M4.8,0.8V5.2M1.2,3H4.8',
    'O': 'M3,0.9A2.1,2.1 0 1 1 2.99,0.9Z',
    'L': 'M1.4,0.8V5.2H4.7',
    'E': 'M4.7,0.8H1.4V5.2H4.7M1.4,3H4.3',
}


def letters(word, places, glyphs, width, colour, outline=None, outline_width=0, size=1.0):
    """A word's letters at their boxes' top-left corners, the glyphs scaled
    by size: the outline under all of them first (it joins their edges)."""
    width, outline_width = width / size, outline_width / size
    s = ''
    if outline:
        for c, (x, y) in zip(word, places):
            g = glyphs[c]
            fill = outline if g[0] == 'F' else 'none'
            w = 2 * outline_width if g[0] == 'F' else width + 2 * outline_width
            s += ('<path transform="translate(%s,%s) scale(%s)" d="%s" fill="%s" stroke="%s" stroke-width="%s" '
                  'stroke-linejoin="round" stroke-linecap="square"/>\n'
                  % (f(x), f(y), f(size), g.lstrip('F'), fill, outline, f(w)))
    for c, (x, y) in zip(word, places):
        g = glyphs[c]
        if g[0] == 'F':
            s += '<path transform="translate(%s,%s) scale(%s)" d="%s" fill="%s"/>\n' % (
                f(x), f(y), f(size), g[1:], colour)
        else:
            s += ('<path transform="translate(%s,%s) scale(%s)" d="%s" fill="none" stroke="%s" stroke-width="%s" '
                  'stroke-linejoin="miter" stroke-miterlimit="3" stroke-linecap="square"/>\n'
                  % (f(x), f(y), f(size), g, colour, f(width)))
    return s


def band(shapes):
    """The band under a piece: its outline's shapes, wider by BAND."""
    s = '<g data-ref="out" fill="#000" stroke="#000" stroke-linejoin="round" stroke-linecap="round">\n'
    for kind, data in shapes:
        if kind == 'poly':
            s += '<path d="%s" stroke-width="%s"/>\n' % (data, f(2 * BAND))
        elif kind == 'word':
            word, places, glyphs, width = data
            for c, (x, y) in zip(word, places):
                s += ('<path transform="translate(%s,%s)" d="%s" fill="none" stroke-width="%s"/>\n'
                      % (f(x), f(y), glyphs[c], f(width + 2 * BAND)))
        elif kind == 'circle':
            cx, cy, r = data
            s += '<circle cx="%s" cy="%s" r="%s" stroke-width="%s"/>\n' % (f(cx), f(cy), f(r), f(2 * BAND))
        elif kind == 'area':
            # An original's footprint (pixel edges), and the soft pixels
            # its outline has round it.
            s += '<path d="%s" stroke-width="1.3"/>\n' % data
        elif kind == 'box':
            # Exactly the box: the original's pixels, and nothing round them.
            x, y, w, h = data
            s += '<rect x="%s" y="%s" width="%s" height="%s" stroke="none"/>\n' % (f(x), f(y), f(w), f(h))
        elif kind == 'rect':
            x, y, w, h = data
            s += '<rect x="%s" y="%s" width="%s" height="%s" stroke-width="%s"/>\n' % (
                f(x), f(y), f(w), f(h), f(2 * BAND))
    return s + '</g>\n'


# ── The pieces ─────────────────────────────────────────────────────────────

pieces = []   # (name, band shapes, [(state name, when, glow, svg)])


def triangle(tip, base, half):
    """An isosceles triangle: its tip, the middle of its base, half the base."""
    ax, ay = norm((tip[0] - base[0], tip[1] - base[1]))
    px, py = -ay, ax
    return [tip, (base[0] + px * half, base[1] + py * half), (base[0] - px * half, base[1] - py * half)]


def small_arrow(name, poly, letter, glyphs, off, on, letter_off, probe, footprint):
    """An arrow with its letters upright in its wide part, clear of the
    outline. footprint: where the board's own arrow is, for the band to
    cover it too."""
    outer = rounded(poly, 1.4)
    fill = rounded(inset(poly, 1.0), 0.9)
    # The tip: the corner farthest from the middle of the other two.
    k = max(range(3), key=lambda i: math.dist(poly[i], ((poly[i - 1][0] + poly[i - 2][0]) / 2,
                                                        (poly[i - 1][1] + poly[i - 2][1]) / 2)))
    tip, bx, by = poly[k], (poly[k - 1][0] + poly[k - 2][0]) / 2, (poly[k - 1][1] + poly[k - 2][1]) / 2
    cx, cy = bx + 0.32 * (tip[0] - bx), by + 0.32 * (tip[1] - by)
    # Two letters (10) a little closer than their boxes.
    left = cx - (2 + 1.8 * (len(letter) - 1)) * ARROW_LETTER
    boxes = [(left + 3.6 * ARROW_LETTER * i, cy - 2.5 * ARROW_LETTER) for i in range(len(letter))]

    def look(colour, lc):
        s = '<path d="%s" fill="%s"/>\n<path d="%s" fill="%s"/>\n' % (outer, OUTLINE, fill, colour)
        return s + letters(letter, boxes, glyphs, THIN * ARROW_LETTER, lc, size=ARROW_LETTER)

    pieces.append((name, [('poly', outer), ('area', 'M%sZ' % 'L'.join('%s,%s' % p for p in footprint))],
                   [(name + '_on', 'lit %d,%d' % probe, glow(off, on), look(on, WHITE)),
                    (name + '_off', '', 0, look(off, letter_off))]))


# E-V-O down the left, G-E-T down the right (the same arrows, mirrored),
# pointing up the lanes beside them, a step apart; their letters a little
# smaller than the board's, to sit inside.
EVO_TIP, EVO_BASE = (34.6, 257.6), (42.6, 272.6)
EVO_HALF = 5.2
ARROW_LETTER = 0.7
# The board's own arrows, outline included (only to be covered).
EVO_FOOTPRINT = [(33, 258), (34, 257), (36, 257), (47, 268), (47, 270), (43, 274), (40, 276), (37, 276),
                 (36, 273), (34, 266), (33, 262)]
for i, letter in enumerate('EVO'):
    dx, dy = 10 * i, 16.2 * i
    small_arrow('evo_' + letter.lower(), triangle((EVO_TIP[0] + dx, EVO_TIP[1] + dy),
                                                  (EVO_BASE[0] + dx, EVO_BASE[1] + dy), EVO_HALF),
                letter, THIN_GLYPHS, EVO_OFF, EVO_ON, EVO_LETTER_OFF,
                (int(round(42 + dx)), int(round(268 + dy))), shift(EVO_FOOTPRINT, dx, dy))
for i, letter in enumerate('GET'):
    dx, dy = -10 * i, 16.2 * i
    small_arrow('get_' + letter.lower(), mirror(triangle((EVO_TIP[0] - dx, EVO_TIP[1] + dy),
                                                         (EVO_BASE[0] - dx, EVO_BASE[1] + dy), EVO_HALF)),
                letter, THIN_GLYPHS, GET_OFF, GET_ON, GET_LETTER_OFF,
                (int(round(197 + dx)), int(round(270 + dy))), mirror(shift(EVO_FOOTPRINT, -dx, dy)))


def lune(cx, cy, r, k, towards):
    """The part of a disc (r) outside the same disc moved k away from the
    direction towards (degrees, y down): its crescent on that side."""
    ox, oy = cx - k * math.cos(math.radians(towards)), cy - k * math.sin(math.radians(towards))
    half = math.degrees(math.acos(k / (2 * r)))
    # Where the circles cross, seen from each centre.
    outer = arc_points(cx, cy, r, towards - (180 - half), towards + (180 - half), 3)
    inner = arc_points(ox, oy, r, towards + half, towards - half, 3)
    return outer + inner


def bar(x, y, w, h):
    """A navy-framed white bar (under a light, or on its own)."""
    return ('<rect x="%s" y="%s" width="%s" height="%s" rx="0.7" fill="%s"/>\n'
            '<rect x="%s" y="%s" width="%s" height="%s" rx="0.3" fill="%s"/>\n'
            % (f(x), f(y), f(w), f(h), NAVY, f(x + 1), f(y + 1), f(w - 2), f(h - 2), WHITE))


# Sapphire's coin lane starts under the charger, parallel to E-V-O.
if SAPPHIRE:
    for label, tip, base, half, probe in [
        ('1', (48, 231), (54, 246), 5.8, (52, 241)),
        ('5', (55, 247), (61, 261), 6, (58, 255)),
        ('10', (62, 263), (68, 277), 6.7, (66, 271)),
    ]:
        poly = triangle(tip, base, half)
        small_arrow('coin_' + label, poly, label, THIN_GLYPHS, '#0063bd', '#0084ff',
                    '#adadad', probe, poly)
else:
    # The coins' arrows (1, 5, 10) up the left lane, in E-V-O's colours: their
    # corners, the last one wider for its two figures.
    COIN_ARROW = [(65.9, 199.2), (60.6, 219.5), (75.9, 216.0)]
    COIN_TEN = [(75.9, 236.2), (73.6, 255.6), (88.9, 250.4)]
    COIN_FOOTPRINT = [(65, 200), (67, 200), (75, 214), (75, 216), (70, 218), (66, 219), (62, 219), (61, 218),
                      (61, 215), (63, 208)]
    small_arrow('coin_1', COIN_ARROW, '1', THIN_GLYPHS, EVO_OFF, EVO_ON, EVO_LETTER_OFF, (66, 207), COIN_FOOTPRINT)
    small_arrow('coin_5', shift(COIN_ARROW, 5, 18), '5', THIN_GLYPHS, EVO_OFF, EVO_ON, EVO_LETTER_OFF, (71, 225),
                shift(COIN_FOOTPRINT, 5, 18))
    small_arrow('coin_10', COIN_TEN, '10', THIN_GLYPHS, EVO_OFF, EVO_ON, EVO_LETTER_OFF, (78, 243),
                [(75, 237), (78, 237), (88, 249), (88, 251), (81, 254), (78, 255), (75, 255), (74, 254), (74, 238)])


def light(name, cx, cy, r, letter, shade, probe):
    """A round light with its bar below: unlit a cream disc (shaded by the
    wall beside it: shade, how far, and the side), lit red with its letter
    in white. r: the navy ring's outer radius."""
    ring = '<circle cx="%s" cy="%s" r="%s" fill="none" stroke="%s" stroke-width="1"/>\n' % (
        f(cx), f(cy), f(r - 0.5), NAVY)
    under = bar(cx - 2, cy + r + 3, 4, 7)
    off = '<circle cx="%s" cy="%s" r="%s" fill="%s"/>\n' % (f(cx), f(cy), f(r - 0.8), CREAM)
    if shade:
        off += '<polygon points="%s" fill="%s"/>\n' % (pts(lune(cx, cy, r - 0.8, *shade)), TAN)
    on = '<circle cx="%s" cy="%s" r="%s" fill="%s"/>\n' % (f(cx), f(cy), f(r - 0.8), LANE_ON)
    if letter:
        on += letters(letter, [(cx - 3, cy - 3)], LANE_GLYPHS, LANE, WHITE)
    pieces.append((name, [('circle', (cx, cy, r - 0.7)), ('rect', (cx - 2, cy + r + 3, 4, 7))],
                   [(name + '_on', 'lit %d,%d' % probe, glow(CREAM, LANE_ON), on + ring + under),
                    (name + '_off', '', 0, off + ring + under)]))


# The lane lights over the four lanes, H-O-L-E (the left ones shaded by
# their guide). Their probes, where the letter's stroke is: cream unlit.
light('lane_h', 33, 348, 5, 'H', (0.9, 225), (30, 346))
light('lane_o', 57, 348, 5, 'O', (1.9, 225), (54, 347))
light('lane_l', 183, 348, 5, 'L', None, (180, 347))
light('lane_e', 207, 348, 5, 'E', None, (204, 347))
# The ball upgrade's lights over the three top lanes, shaded from the left.
for i, cx in enumerate((88, 109, 130) if SAPPHIRE else (117, 138, 159)):
    light('power_up_%d' % i, cx, 109, 4, None, (1.5, 180), (cx, 109))


def ellipse(cx, cy, rx, ry, tilt, steps=36):
    """An ellipse turned tilt degrees (clockwise, y down) as a polygon."""
    c, s = math.cos(math.radians(tilt)), math.sin(math.radians(tilt))
    out = []
    for i in range(steps):
        a = 2 * math.pi * i / steps
        x, y = rx * math.cos(a), ry * math.sin(a)
        out.append((cx + x * c - y * s, cy + x * s + y * c))
    return out


def capsule(name, cx, cy, tilt):
    """A glass capsule set in the floor: navy rim, pale blue glass, a white
    core and two blue glints on opposite sides (the same turned half way
    round)."""
    s = '<g transform="translate(%s,%s) rotate(%s)">\n' % (f(cx), f(cy), f(tilt))
    s += '<ellipse rx="2.45" ry="4.25" fill="%s"/>\n' % NAVY
    s += '<ellipse rx="1.6" ry="3.4" fill="%s"/>\n' % GLASS
    s += '<ellipse cx="-0.95" cy="-0.8" rx="0.6" ry="1.35" fill="%s"/>\n' % GLINT
    s += '<ellipse cx="0.95" cy="0.8" rx="0.6" ry="1.35" fill="%s"/>\n' % GLINT
    s += '<ellipse rx="1.0" ry="2.65" fill="%s"/>\n' % WHITE
    s += '</g>\n'
    outline = 'M%sZ' % 'L'.join('%s,%s' % (f(x), f(y)) for x, y in ellipse(cx, cy, 2.45, 4.25, tilt))
    pieces.append((name, [('poly', outline)], [(name, '', 0, s)]))


if SAPPHIRE:
    capsule('capsule_0', 202.5, 132, -23.4)
    capsule('capsule_1', 44.5, 228, -23.4)
else:
    capsule('capsule_0', 36.5, 132, 23.4)
    capsule('capsule_1', 67.5, 129, 23.4)
capsule('capsule_2', 30.5, 248, -23.4)
capsule('capsule_3', 210.5, 248, 23.4)
if not SAPPHIRE:
    pieces.append(('bar', [('rect', (61, 188, 5, 8))], [('bar', '', 0, bar(61, 188, 5, 8))]))


# The three lights over the saver: in turn a Poke Ball each, or the
# letters of CATCH! or EVO, unlit or lit. Letters in boxes 15 high, their
# strokes' centres; a slot shows two of CATCH!'s letters, one of EVO's.
WORD_GLYPHS = {
    'C': 'M5.5,4.2V1.9H1.5V12.1H5.5V9.8',
    'A': 'M1.5,12.1V1.9H5.5V12.1M1.5,7H5.5',
    'T': 'M1.5,1.9H5.5M3.5,1.9V12.1',
    'H': 'M1.5,1.9V12.1M5.5,1.9V12.1M1.5,7H5.5',
    '!': 'M1.5,1.9V8.6M1.5,11.6V12.1',
    'E': 'M12.5,1.9H1.5V12.1H12.5M1.5,7H11.5',
    # A chevron: both strokes as wide as the other letters', meeting flat.
    'V': 'FM0.9,1.2H2.45L7,10.97L11.55,1.2H13.1L7.7,12.8H6.3Z',
    'O': 'M1.5,1.9H12.5V12.1H1.5Z',
}
WORD, WORD_OUTLINE = 1.4, 0.9
CATCH_SLOTS = [('CA', (97, 105)), ('TC', (113, 121)), ('H!', (129, 139))]
EVO_SLOTS = [('E', (97,)), ('V', (113,)), ('O', (129,))]
# Pixels that tell each look apart, and their index then (the board's
# catch light tiles, bank 0): lit ball, CATCH! lit, unlit, EVO lit, unlit.
CATCH_PROBES = [
    [(101, 338, 15), (111, 337, 9), (111, 337, 6), (104, 337, 9), (104, 337, 6)],
    [(117, 338, 15), (117, 337, 9), (117, 337, 6), (116, 338, 9), (116, 338, 6)],
    [(133, 338, 15), (131, 338, 9), (131, 338, 6), (132, 337, 9), (132, 337, 6)],
]


def catch_light(slot):
    cx, cy = 104.0 + 16 * slot, 344.0

    def ball(rim, top, bottom):
        # Turned an eighth: the red half up and left, the button in the
        # middle of the seam.
        r = 5.5
        s = '<circle cx="%s" cy="%s" r="%s" fill="%s"/>\n' % (f(cx), f(cy), f(r), bottom)
        s += '<polygon points="%s" fill="%s"/>\n' % (pts(arc_points(cx, cy, r, -45, -225, 3)), top)
        k = r * math.sqrt(0.5)
        s += '<path d="M%s,%sL%s,%s" stroke="%s" stroke-width="0.8"/>\n' % (
            f(cx + k), f(cy - k), f(cx - k), f(cy + k), rim)
        s += '<circle cx="%s" cy="%s" r="%s" fill="none" stroke="%s" stroke-width="1"/>\n' % (f(cx), f(cy), f(r), rim)
        s += '<circle cx="%s" cy="%s" r="1.6" fill="%s" stroke="%s" stroke-width="1"/>\n' % (
            f(cx), f(cy), WHITE, rim)
        return s

    def word(text, xs, outline, fill):
        return letters(text, [(x, 337) for x in xs], WORD_GLYPHS, WORD, fill, outline, WORD_OUTLINE)

    p = CATCH_PROBES[slot]
    if SAPPHIRE:
        # Same tiles laid out in palette bank 8, with different ink indices.
        p = [(x, y, {15: 137, 9: 134, 6: 141}[index]) for x, y, index in p]
    when = ['index %d,%d %d' % q for q in p]
    name = 'catch_%d' % slot
    states = [(name + '_ball_on', when[0], 0, ball(NAVY, LANE_ON, WHITE)),
              (name + '_catch_on', when[1], 0, word(*CATCH_SLOTS[slot], LANE_ON, WHITE)),
              (name + '_catch_off', when[2], 0, word(*CATCH_SLOTS[slot], TAN, CREAM)),
              (name + '_evo_on', when[3], 0, word(*EVO_SLOTS[slot], LANE_ON, WHITE)),
              (name + '_evo_off', when[4], 0, word(*EVO_SLOTS[slot], TAN, CREAM)),
              (name + '_ball_off', '', 0, ball(BALL_RIM_OFF, BALL_TOP_OFF, WHITE))]
    x0 = 97 if slot == 0 else 96 + 16 * slot
    pieces.append((name, [('box', (x0, 337, 96 + 16 * slot + 16 - x0 - (1 if slot == 2 else 0), 15))], states))


for slot in range(3):
    catch_light(slot)


# The saver lamp sits between the slingshots. The renderer puts the
# table's ball saver behind the lettering from the packed model.
SAVER_GLYPHS = {
    'S': 'M5.2,0H1.5Q0,0 0,1.5Q0,3 1.5,3H3.7Q5.2,3 5.2,4.5Q5.2,6 3.7,6H0',
    'A': 'M0,6L2.3,0H3.5L5.8,6M1.1,4H4.7',
    'V': 'M0,0L2.5,6H3.3L5.8,0',
    'E': 'M5,0H0V6H5M0,3H4.3',
    'R': 'M0,6V0H3.5Q5.4,0 5.4,1.65Q5.4,3.3 3.5,3.3H0M3,3.3L5.5,6',
}


def saver(lit):
    ink = ('#0074ee' if lit else '#ef8c52') if SAPPHIRE else (LANE_ON if lit else BALL_RIM_OFF)
    face = WHITE if lit else CREAM
    places = [(x, 376) for x in (104, 112.6, 120.2, 128.7, 136.6)]
    # Shear around the middle of the letters (y = 379).
    s = '<g transform="matrix(1 0 -0.2 1 75.8 0)">\n'
    s += letters('SAVER', places, SAVER_GLYPHS, 1.75, face, ink, 1.05)
    return s + '</g>\n'


# The wing at (125,371) changes from sand to blue on Ruby and red on
# Sapphire. Follow the swept layer through the last five seconds' flash.
pieces.append(('saver', [('rect', (100, 360, 45, 27))],
               [('saver_on', 'lit 125,371', .32, saver(True)),
                ('saver_off', '', 0, saver(False))]))


def write(path):
    xs = []
    body = '<g id="bands">\n'
    for name, shapes, states in pieces:
        body += '<!-- %s -->\n' % name + band(shapes)
    body += '</g>\n'
    for name, shapes, states in pieces:
        body += '<g data-piece="%s">\n' % name
        for state, when, g, svg in states:
            attrs = ' data-when="%s"' % when if when else ''
            if g:
                attrs += ' data-glow="%s"' % f(g)
            body += '<g data-state="%s"%s>\n%s</g>\n' % (state, attrs, svg)
        body += '</g>\n'
    head = ('<?xml version="1.0" encoding="UTF-8"?>\n'
            '<!-- Generated by switch_port/scripts/ruby_lights_art.py: Ruby\'s lights, in board pixels. -->\n'
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="24 102 192 288" width="1536" height="2304">\n')
    if SAPPHIRE:
        head = head.replace("Ruby's", "Sapphire's")
    open(path, 'w').write(head + body + '</svg>\n')


if __name__ == '__main__':
    write(sys.argv[1])
