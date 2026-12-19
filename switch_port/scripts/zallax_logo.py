#!/usr/bin/env python3
"""The Zallax logo, built from exact geometry, as the pieces the intro
animates (switch_port/art/intro/zallax_*.svg).

    zallax_logo.py              writes the pieces
    zallax_logo.py --sheet OUT  also the whole logo, large, to look at

The design is the author's logo (an Illustrator drawing whose outlines were
traced by hand); this redraws it with straight lines, circular arcs and
shared angles: every diagonal of the wordmark at one slope, every terminal
cut at the other, the mark point-symmetric about its centre with its outer
edges at 45 degrees. Coordinates are the drawing's (points of an A4 page);
each piece is written already placed in the intro's 240x160 design space,
so the intro moves it about the pivots printed by this script.
"""
import math
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
import stroke_font  # noqa: E402

OUT = os.path.join(os.path.dirname(__file__), '..', 'art', 'intro')


# ── Geometry ─────────────────────────────────────────────────────────────

def sub(a, b):
    return (a[0] - b[0], a[1] - b[1])


def unit(v):
    n = math.hypot(*v)
    return (v[0] / n, v[1] / n)


def rounded(points):
    """Path data of a closed polygon [(x, y, r)...], each corner rounded
    with a circular arc of radius r (tangent to both sides)."""
    n = len(points)
    corners = []
    for i, (x, y, r) in enumerate(points):
        p = (x, y)
        a, b = points[i - 1][:2], points[(i + 1) % n][:2]
        u, v = unit(sub(a, p)), unit(sub(b, p))
        cosang = max(-1.0, min(1.0, u[0] * v[0] + u[1] * v[1]))
        ang = math.acos(cosang)
        t = r / math.tan(ang / 2) if r > 0 else 0.0
        t1 = (p[0] + u[0] * t, p[1] + u[1] * t)
        t2 = (p[0] + v[0] * t, p[1] + v[1] * t)
        d1 = sub(p, a)
        d2 = sub(b, p)
        sweep = 1 if d1[0] * d2[1] - d1[1] * d2[0] > 0 else 0
        corners.append((t1, t2, r, sweep, t))
    for i in range(n):
        seg = math.dist(points[i][:2], points[(i + 1) % n][:2])
        if corners[i][4] + corners[(i + 1) % n][4] > seg + 1e-6:
            raise ValueError('corner radii too large on side %d (%s)' % (i, points[i]))
    fmt = lambda p: '%.3f,%.3f' % p
    d = 'M' + fmt(corners[0][1])
    for i in list(range(1, n)) + [0]:
        t1, t2, r, sweep, _ = corners[i]
        d += ' L' + fmt(t1)
        if r > 0:
            d += ' A%g,%g 0 0 %d %s' % (r, r, sweep, fmt(t2))
    return d + ' Z'


def line_x(x0, y0, k, y):
    """x at height y of the line through (x0, y0) going down-right with
    slope k (dy/dx)."""
    return x0 + (y - y0) / k


def tangent_point(p, c, r, pick):
    """The point where a line from p touches the circle (c, r); pick chooses
    between the two."""
    dx, dy = c[0] - p[0], c[1] - p[1]
    d = math.hypot(dx, dy)
    a = math.atan2(dy, dx)
    off = math.asin(r / d)
    pts = []
    for s in (1, -1):
        b = a + s * off
        L = math.sqrt(d * d - r * r)
        pts.append((p[0] + math.cos(b) * L, p[1] + math.sin(b) * L))
    return pick(pts)


def intersect(p, dp, q, dq):
    """Intersection of the lines p + s dp and q + t dq."""
    den = dp[0] * dq[1] - dp[1] * dq[0]
    s = ((q[0] - p[0]) * dq[1] - (q[1] - p[1]) * dq[0]) / den
    return (p[0] + dp[0] * s, p[1] + dp[1] * s)


# ── The mark ─────────────────────────────────────────────────────────────

C = (287.5, 305.8)       # centre of symmetry
DIAMOND = 176.5          # centre to the diamond's corners
DOT = (114.3, -93.0)     # centre to the dots
DOT_R = 27.0


def rot180(pts):
    return [(2 * C[0] - x, 2 * C[1] - y, r) for x, y, r in pts]


def hook():
    """The lower right hook (the other is it turned half a turn)."""
    B = (C[0], C[1] + DIAMOND)
    R = (C[0] + DIAMOND, C[1])
    tip = (368.3, 255.4)
    tip_dir = (29.1, 51.2)                     # the tip's inner edge
    inner = 713.5                              # inner edge: x + y = inner
    stem = 272.0                               # the stem's x
    s = (inner - tip[0] - tip[1]) / (tip_dir[0] + tip_dir[1])
    p2 = (tip[0] + tip_dir[0] * s, tip[1] + tip_dir[1] * s)
    p3 = (stem, inner - stem)
    p4 = (stem, 355.4)
    # The bowl: a circle tangent to the outer edge x - y = B.x - B.y.
    bowl_r = 35.5
    cy = 404.0
    cx = cy + (B[0] - B[1]) + bowl_r * math.sqrt(2)
    tp = tangent_point(p4, (cx, cy), bowl_r, lambda ps: min(ps, key=lambda q: q[0]))
    p5 = intersect(p4, sub(tp, p4), B, (-1, -1))
    return [(tip[0], tip[1], 0.8), (p2[0], p2[1], 5.0), (p3[0], p3[1], 19.0), (p4[0], p4[1], 0.8),
            (p5[0], p5[1], bowl_r), (B[0], B[1], 1.2), (R[0], R[1], 1.2)]


def bar():
    ang = math.radians(-11.1)
    u = (math.cos(ang), math.sin(ang))
    n = (-u[1], u[0])
    e = unit((29.1, 51.2))
    h, L = 17.6, 68.0
    eu = e[0] * u[0] + e[1] * u[1]
    en = e[0] * n[0] + e[1] * n[1]
    at = lambda s, sig: (C[0] + u[0] * s + n[0] * sig, C[1] + u[1] * s + n[1] * sig)
    tl = at(-L - h * eu / en, -h)
    tr = at(L - h * eu / en, -h)
    br = at(L + h * eu / en, h)
    bl = at(-L + h * eu / en, h)
    return [(tl[0], tl[1], 1.5), (tr[0], tr[1], 10.0), (br[0], br[1], 1.5), (bl[0], bl[1], 10.0)]


# ── The wordmark ─────────────────────────────────────────────────────────

Y0, Y1 = 527.4, 605.3    # cap top, baseline
W = 17.2                 # stems and bars
K = 1.4                  # every diagonal's slope (dy/dx), about 54.5 degrees
D = 21.5                 # a diagonal stroke's width, measured across


def letter_z():
    yb = Y0 + W                                  # under the top bar
    yt = Y1 - W                                  # over the bottom bar
    left, right = 93.0, 165.7
    diag_in = lambda y: right - (y - Y0) / K     # the diagonal's right edge
    diag_out = lambda y: right - D - (y - Y0) / K
    return [(left, Y0, 0.8), (right, Y0, 1.5), (diag_in(yt), yt, 11.0),
            (232.2 - W / K, yt, 1.0), (232.2, Y1, 1.0), (diag_out(Y1), Y1, 28.5),
            (diag_out(yb), yb, 1.0), (left + W / K, yb, 2.0)]


def letter_a():
    apex, base = (186.2, Y0), 569.9
    half = (base - Y0) / K
    return [(apex[0], apex[1], 1.0), (apex[0] + half, base, 1.0), (197.2, base, 5.0),
            (apex[0], 559.6, 1.5), (175.2, base, 5.0), (apex[0] - half, base, 1.0)]


def letter_l():
    x0, x1 = 233.5, 233.5 + W
    yt = Y1 - W
    end = 285.0
    return [(x0, Y0, 2.5), (x1, Y0, 2.5), (x1, yt, 12.0), (end - W / K, yt, 1.0), (end, Y1, 1.0),
            (x0, Y1, 29.0)]


def letter_lax():
    """The second L, the A and the X: one outline."""
    x0, x1 = 287.3, 287.3 + W
    yt = Y1 - W
    apex = (365.6, 525.6)
    up_l = lambda y: apex[0] - (y - apex[1]) / K          # A's left leg, outer
    up_r = lambda y: apex[0] + (y - apex[1]) / K          # A's right leg, outer
    in_l = lambda y: apex[0] + D - (y - apex[1]) / K      # A's left leg, inner
    in_r = lambda y: apex[0] - D + (y - apex[1]) / K      # A's right leg, inner
    inner_apex_y = apex[1] + D * K
    # The X: '/' whole, '\' in two arms; ' /' edges through (443.8, 552.9).
    xa, ya = 443.8, 552.9
    sl_ul = lambda y: xa - (y - ya) / K                   # '/' upper left edge
    sl_lr = lambda y: xa + D - (y - ya) / K               # '/' lower right edge
    bs_l = lambda y: 404.1 + (y - Y0) / K                 # '\' left edge
    bs_r = lambda y: 404.1 + D + (y - Y0) / K             # '\' right edge

    def meet(f, g, y0=500.0, y1=620.0):
        for _ in range(80):
            ym = (y0 + y1) / 2
            if (f(y0) - g(y0)) * (f(ym) - g(ym)) <= 0:
                y1 = ym
            else:
                y0 = ym
        return (f(y0), y0)

    u_turn = meet(up_r, sl_ul)
    crotch_l = meet(bs_l, sl_ul)
    crotch_t = meet(bs_r, sl_ul)
    crotch_r = meet(bs_r, sl_lr)
    crotch_b = meet(bs_l, sl_lr)
    return [
        (x0, Y0, 2.5), (x1, Y0, 2.5), (x1, yt, 12.0), (up_l(yt), yt, 7.0),
        (apex[0], apex[1], 1.2), (u_turn[0], u_turn[1], 9.0),
        (crotch_l[0], crotch_l[1], 1.5), (bs_l(Y0), Y0, 2.5), (bs_r(Y0), Y0, 2.5),
        (crotch_t[0], crotch_t[1], 1.5), (sl_ul(Y0), Y0, 2.5), (sl_lr(Y0), Y0, 2.5),
        (crotch_r[0], crotch_r[1], 1.5), (bs_r(Y1), Y1, 2.0), (bs_l(Y1), Y1, 2.0),
        (crotch_b[0], crotch_b[1], 1.5), (sl_lr(Y1), Y1, 2.0), (in_r(Y1), Y1, 2.0),
        (apex[0], inner_apex_y, 1.5), (in_l(Y1), Y1, 2.0), (x0, Y1, 29.0),
    ]


def letter_tri():
    apex = (365.6, 588.0)
    half = (Y1 - apex[1]) / K
    return [(apex[0], apex[1], 1.0), (apex[0] + half, Y1, 1.0), (apex[0] - half, Y1, 1.0)]


# ── Placement and colour ─────────────────────────────────────────────────

SCALE = 0.19
TOP = 130.1                  # the mark's top
PRESENTS = 'PRESENTS'
PRESENTS_CAP = 4.4           # design pixels
PRESENTS_GAP = 7.0           # glyph units between letters
PRESENTS_WEIGHT = 0.62
GAP_WORD_PRESENTS = 8.5      # design pixels

block_h = (Y1 - TOP) * SCALE + GAP_WORD_PRESENTS + PRESENTS_CAP
TX = 120 - C[0] * SCALE
TY = (160 - block_h) / 2 - TOP * SCALE


def place(p):
    return (TX + p[0] * SCALE, TY + p[1] * SCALE)


MARK_GRADIENT = ('<linearGradient id="g" gradientUnits="userSpaceOnUse" x1="120" y1="490" x2="460" y2="130">'
                 '<stop offset="0" stop-color="#3d1fc9"/><stop offset="0.42" stop-color="#8f2be3"/>'
                 '<stop offset="0.72" stop-color="#ea3a9d"/><stop offset="1" stop-color="#ff8f3f"/>'
                 '</linearGradient>')
WORD_GRADIENT = ('<linearGradient id="g" gradientUnits="userSpaceOnUse" x1="0" y1="%g" x2="0" y2="%g">'
                 '<stop offset="0" stop-color="#2e2850"/><stop offset="1" stop-color="#14121f"/>'
                 '</linearGradient>' % (Y0, Y1))
PRESENTS_COLOUR = '#8a84a6'


def piece(d, gradient):
    return ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 240 160">\n'
            '<defs>%s</defs>\n'
            '<g transform="matrix(%g 0 0 %g %g %g)">\n'
            '  <path d="%s" fill="url(#g)"/>\n</g>\n</svg>\n' % (gradient, SCALE, SCALE, TX, TY, d))


def circle(c, r):
    return ('M%.3f,%.3f A%g,%g 0 1 0 %.3f,%.3f A%g,%g 0 1 0 %.3f,%.3f Z' %
            (c[0] - r, c[1], r, r, c[0] + r, c[1], r, r, c[0] - r, c[1]))


def presents_letters():
    """Each letter of PRESENTS as its own picture (the intro spreads them)."""
    sy = PRESENTS_CAP / 10
    total = stroke_font.width(PRESENTS, PRESENTS_GAP) * sy
    x = 120 - total / 2
    top = TY + Y1 * SCALE + GAP_WORD_PRESENTS
    out = []
    for c in PRESENTS:
        d = stroke_font.path(c)
        out.append(('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 240 160">\n'
                    '  <path d="%s" fill="none" stroke="%s" stroke-width="%g" %s '
                    'transform="matrix(%g 0 0 %g %g %g)"/>\n</svg>\n' %
                    (d, PRESENTS_COLOUR, PRESENTS_WEIGHT / sy, stroke_font.STYLE, sy, sy, x, top)))
        x += (stroke_font.GLYPHS[c][0] + PRESENTS_GAP) * sy
    return out, top


def pieces():
    dot_a = (C[0] + DOT[0], C[1] + DOT[1])
    dot_b = (C[0] - DOT[0], C[1] - DOT[1])
    p = {
        'zallax_hook_a': piece(rounded(hook()), MARK_GRADIENT),
        'zallax_hook_b': piece(rounded(rot180(hook())), MARK_GRADIENT),
        'zallax_dot_a': piece(circle(dot_a, DOT_R), MARK_GRADIENT),
        'zallax_dot_b': piece(circle(dot_b, DOT_R), MARK_GRADIENT),
        'zallax_bar': piece(rounded(bar()), MARK_GRADIENT),
        'zallax_z': piece(rounded(letter_z()), WORD_GRADIENT),
        'zallax_a': piece(rounded(letter_a()), WORD_GRADIENT),
        'zallax_l': piece(rounded(letter_l()), WORD_GRADIENT),
        'zallax_lax': piece(rounded(letter_lax()), WORD_GRADIENT),
        'zallax_tri': piece(rounded(letter_tri()), WORD_GRADIENT),
    }
    p['zallax_ring'] = ('<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 240 160">\n<defs>%s</defs>\n'
                        '<g transform="matrix(%g 0 0 %g %g %g)">\n  <path d="%s" fill="none" stroke="url(#g)" '
                        'stroke-width="5"/>\n</g>\n</svg>\n' % (MARK_GRADIENT, SCALE, SCALE, TX, TY, circle(C, 200)))
    letters, top = presents_letters()
    for i, svg in enumerate(letters):
        p['zallax_presents_%d' % i] = svg
    pivots = {'centre': place(C), 'dot_a': place(dot_a), 'dot_b': place(dot_b),
              'word_y': (TY + Y0 * SCALE, TY + Y1 * SCALE), 'presents_y': top,
              'word_x': (TX + 93 * SCALE, TX + 484.4 * SCALE)}
    return p, pivots


def main():
    os.makedirs(OUT, exist_ok=True)
    p, pivots = pieces()
    for name, svg in p.items():
        open(os.path.join(OUT, name + '.svg'), 'w').write(svg)
    for k, v in pivots.items():
        print(k, v)
    if len(sys.argv) > 2 and sys.argv[1] == '--sheet':
        # The whole logo in the drawing's coordinates, for a large look.
        body = ''.join('<path d="%s" fill="#000"/>' % rounded(f()) for f in
                       (hook, lambda: rot180(hook()), bar, letter_z, letter_a, letter_l, letter_lax, letter_tri))
        body += '<path d="%s"/><path d="%s"/>' % (circle((C[0] + DOT[0], C[1] + DOT[1]), DOT_R),
                                                  circle((C[0] - DOT[0], C[1] - DOT[1]), DOT_R))
        open(sys.argv[2], 'w').write('<svg xmlns="http://www.w3.org/2000/svg" viewBox="80 110 420 510">%s</svg>' % body)


if __name__ == '__main__':
    main()
