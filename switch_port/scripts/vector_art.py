#!/usr/bin/env python3
"""Vector art for the port's own frontend: hand-drawn SVG files turned into
triangles for the GPU, written as C data.

    vector_art.py OUT.c ART.svg...       include/fe_art.h's data, and its
                                         numbers in fe_art_ids.h beside it
    vector_art.py --preview SCALE OUT.png ART.svg
                                         the triangles drawn with PIL, to check
                                         a drawing against its reference

Units are the SVG's user units (GBA pixels for the intro: a 240x160 screen),
so the art is placed exactly where the original's was and drawn sharp at any
resolution. Curves are flattened to within TOLERANCE units; fills are
triangulated (ear clipping, holes bridged), strokes become quads with round
or mitred joins and caps.

The SVG subset written by hand for this: <svg viewBox>, <g>, <path>,
<rect> (rx), <circle>, <ellipse>, <polygon>, <polyline>, <line>, <use>
of a <defs> element; transforms translate/scale/rotate/skewX/skewY/matrix;
fill, stroke, stroke-width, stroke-linejoin, stroke-linecap (butt, round, square),
stroke-miterlimit, opacity,
fill-opacity, stroke-opacity, fill-rule (nonzero is treated as evenodd:
contours must not cross); style="" with the same properties; colours #rgb,
#rrggbb, none, and url(#id) of a <linearGradient> or <radialGradient>
(gradientUnits="userSpaceOnUse", gradientTransform, <stop> offset,
stop-color, stop-opacity, spread pad). Gradients become vertex colours:
linear ones exactly (triangles are cut at each stop), radial ones by
cutting triangles small. data-clip="view" on <svg> cuts everything to the
viewBox (for tiles: a pattern may then be drawn past the box's edges). A drawing whose parts change
colour on their own (the original's palette swaps) is drawn as one file per
variant.

Triangulation: ear clipping after mapbox/earcut's approach (ISC license,
Copyright (c) 2016 Mapbox), simplified (no z-order index: the art's
polygons are small).
"""
import math
import re
import struct
import sys
import xml.etree.ElementTree as ET

TOLERANCE = 0.02
SVG_NS = '{http://www.w3.org/2000/svg}'
XLINK = '{http://www.w3.org/1999/xlink}href'

# ── Affine transforms (a, b, c, d, e, f) as in SVG's matrix() ─────────────

IDENTITY = (1.0, 0.0, 0.0, 1.0, 0.0, 0.0)


def mul(m, n):
    a, b, c, d, e, f = m
    A, B, C, D, E, F = n
    return (a * A + c * B, b * A + d * B, a * C + c * D, b * C + d * D, a * E + c * F + e, b * E + d * F + f)


def apply(m, p):
    a, b, c, d, e, f = m
    return (a * p[0] + c * p[1] + e, b * p[0] + d * p[1] + f)


def parse_transform(text):
    m = IDENTITY
    for name, args in re.findall(r'(\w+)\s*\(([^)]*)\)', text or ''):
        v = [float(x) for x in re.findall(r'[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?', args)]
        if name == 'translate':
            t = (1, 0, 0, 1, v[0], v[1] if len(v) > 1 else 0)
        elif name == 'scale':
            t = (v[0], 0, 0, v[1] if len(v) > 1 else v[0], 0, 0)
        elif name == 'rotate':
            r = math.radians(v[0])
            t = (math.cos(r), math.sin(r), -math.sin(r), math.cos(r), 0, 0)
            if len(v) == 3:
                t = mul(mul((1, 0, 0, 1, v[1], v[2]), t), (1, 0, 0, 1, -v[1], -v[2]))
        elif name == 'skewX':
            t = (1, 0, math.tan(math.radians(v[0])), 1, 0, 0)
        elif name == 'skewY':
            t = (1, math.tan(math.radians(v[0])), 0, 1, 0, 0)
        elif name == 'matrix':
            t = tuple(v)
        else:
            raise ValueError('transform ' + name)
        m = mul(m, t)
    return m


# ── Paths to polylines ───────────────────────────────────────────────────

def flatten_cubic(p0, p1, p2, p3, out, depth=0):
    # Flat enough when the control points are within tolerance of the chord.
    dx, dy = p3[0] - p0[0], p3[1] - p0[1]
    d1 = abs((p1[0] - p3[0]) * dy - (p1[1] - p3[1]) * dx)
    d2 = abs((p2[0] - p3[0]) * dy - (p2[1] - p3[1]) * dx)
    if depth > 16 or (d1 + d2) ** 2 <= TOLERANCE ** 2 * 16 * (dx * dx + dy * dy) + 1e-12 and \
            max(abs(p1[0] - p0[0]), abs(p1[1] - p0[1]), abs(p2[0] - p3[0]), abs(p2[1] - p3[1])) < 64:
        out.append(p3)
        return
    p01 = ((p0[0] + p1[0]) / 2, (p0[1] + p1[1]) / 2)
    p12 = ((p1[0] + p2[0]) / 2, (p1[1] + p2[1]) / 2)
    p23 = ((p2[0] + p3[0]) / 2, (p2[1] + p3[1]) / 2)
    p012 = ((p01[0] + p12[0]) / 2, (p01[1] + p12[1]) / 2)
    p123 = ((p12[0] + p23[0]) / 2, (p12[1] + p23[1]) / 2)
    mid = ((p012[0] + p123[0]) / 2, (p012[1] + p123[1]) / 2)
    flatten_cubic(p0, p01, p012, mid, out, depth + 1)
    flatten_cubic(mid, p123, p23, p3, out, depth + 1)


def arc_to_cubics(p0, rx, ry, phi, large, sweep, p1):
    # SVG implementation notes, F.6.5: endpoint to centre parametrisation.
    if rx == 0 or ry == 0:
        return [(p0, p0, p1, p1)]
    rx, ry = abs(rx), abs(ry)
    cp, sp = math.cos(math.radians(phi)), math.sin(math.radians(phi))
    dx, dy = (p0[0] - p1[0]) / 2, (p0[1] - p1[1]) / 2
    x1, y1 = cp * dx + sp * dy, -sp * dx + cp * dy
    lam = x1 * x1 / (rx * rx) + y1 * y1 / (ry * ry)
    if lam > 1:
        rx, ry = rx * math.sqrt(lam), ry * math.sqrt(lam)
    num = rx * rx * ry * ry - rx * rx * y1 * y1 - ry * ry * x1 * x1
    den = rx * rx * y1 * y1 + ry * ry * x1 * x1
    co = math.sqrt(max(0, num / den)) * (-1 if large == sweep else 1)
    cx1, cy1 = co * rx * y1 / ry, -co * ry * x1 / rx
    cx, cy = cp * cx1 - sp * cy1 + (p0[0] + p1[0]) / 2, sp * cx1 + cp * cy1 + (p0[1] + p1[1]) / 2

    def ang(ux, uy, vx, vy):
        a = math.atan2(ux * vy - uy * vx, ux * vx + uy * vy)
        return a

    t1 = ang(1, 0, (x1 - cx1) / rx, (y1 - cy1) / ry)
    dt = ang((x1 - cx1) / rx, (y1 - cy1) / ry, (-x1 - cx1) / rx, (-y1 - cy1) / ry)
    if not sweep and dt > 0:
        dt -= 2 * math.pi
    elif sweep and dt < 0:
        dt += 2 * math.pi
    n = max(1, int(math.ceil(abs(dt) / (math.pi / 2))))
    step = dt / n
    k = 4 / 3 * math.tan(step / 4)
    out = []
    for i in range(n):
        a0, a1 = t1 + i * step, t1 + (i + 1) * step

        def pt(a):
            x, y = rx * math.cos(a), ry * math.sin(a)
            return (cp * x - sp * y + cx, sp * x + cp * y + cy)

        def tan(a):
            x, y = -rx * math.sin(a), ry * math.cos(a)
            return (cp * x - sp * y, sp * x + cp * y)

        q0, q3 = pt(a0), pt(a1)
        d0, d3 = tan(a0), tan(a1)
        out.append((q0, (q0[0] + k * d0[0], q0[1] + k * d0[1]), (q3[0] - k * d3[0], q3[1] - k * d3[1]), q3))
    return out


def path_contours(d, m):
    """Polylines (closed flag, points) of path data d under transform m."""
    tokens = re.findall(r'[MmLlHhVvCcSsQqTtAaZz]|[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?', d)
    contours, cur, closed = [], None, False
    pos = (0.0, 0.0)
    start = pos
    last_ctrl = None
    cmd = None
    i = 0

    def num():
        nonlocal i
        v = float(tokens[i])
        i += 1
        return v

    def cubic(c1, c2, p):
        pts = []
        flatten_cubic(apply(m, pos), apply(m, c1), apply(m, c2), apply(m, p), pts)
        cur.extend(pts)

    while i < len(tokens):
        if re.match(r'[A-Za-z]', tokens[i]):
            cmd = tokens[i]
            i += 1
        rel = cmd.islower()
        c = cmd.upper()
        base = pos if rel else (0.0, 0.0)
        if c == 'M':
            if cur and len(cur) > 1:
                contours.append((closed, cur))
            p = (base[0] + num(), base[1] + num())
            cur, closed = [apply(m, p)], False
            pos = start = p
            cmd = 'l' if rel else 'L'
            last_ctrl = None
        elif c == 'Z':
            closed = True
            if cur and len(cur) > 1:
                contours.append((True, cur))
            cur = [apply(m, start)]
            pos = start
            last_ctrl = None
        elif c in 'LHV':
            if c == 'L':
                p = (base[0] + num(), base[1] + num())
            elif c == 'H':
                p = (base[0] + num(), pos[1])
            else:
                p = (pos[0], base[1] + num())
            cur.append(apply(m, p))
            pos = p
            last_ctrl = None
        elif c in 'CS':
            if c == 'C':
                c1 = (base[0] + num(), base[1] + num())
            else:
                c1 = (2 * pos[0] - last_ctrl[0], 2 * pos[1] - last_ctrl[1]) if last_ctrl else pos
            c2 = (base[0] + num(), base[1] + num())
            p = (base[0] + num(), base[1] + num())
            cubic(c1, c2, p)
            last_ctrl, pos = c2, p
        elif c in 'QT':
            if c == 'Q':
                q = (base[0] + num(), base[1] + num())
            else:
                q = (2 * pos[0] - last_ctrl[0], 2 * pos[1] - last_ctrl[1]) if last_ctrl else pos
            p = (base[0] + num(), base[1] + num())
            c1 = (pos[0] + 2 / 3 * (q[0] - pos[0]), pos[1] + 2 / 3 * (q[1] - pos[1]))
            c2 = (p[0] + 2 / 3 * (q[0] - p[0]), p[1] + 2 / 3 * (q[1] - p[1]))
            cubic(c1, c2, p)
            last_ctrl, pos = q, p
        elif c == 'A':
            rx, ry, phi, large, sweep = num(), num(), num(), num(), num()
            p = (base[0] + num(), base[1] + num())
            for q0, c1, c2, q3 in arc_to_cubics(pos, rx, ry, phi, int(large), int(sweep), p):
                pts = []
                flatten_cubic(apply(m, q0), apply(m, c1), apply(m, c2), apply(m, q3), pts)
                cur.extend(pts)
            pos = p
            last_ctrl = None
        else:
            raise ValueError('path command ' + cmd)
    if cur and len(cur) > 1:
        contours.append((closed, cur))
    return [(cl, dedupe(pts)) for cl, pts in contours]


def dedupe(pts):
    out = []
    for p in pts:
        if not out or abs(p[0] - out[-1][0]) > 1e-9 or abs(p[1] - out[-1][1]) > 1e-9:
            out.append(p)
    if len(out) > 2 and abs(out[0][0] - out[-1][0]) < 1e-9 and abs(out[0][1] - out[-1][1]) < 1e-9:
        out.pop()
    return out


def ellipse_path(cx, cy, rx, ry):
    k = 0.5522847498
    return ('M%r,%r C%r,%r %r,%r %r,%r C%r,%r %r,%r %r,%r C%r,%r %r,%r %r,%r C%r,%r %r,%r %r,%r Z' %
            (cx + rx, cy, cx + rx, cy + k * ry, cx + k * rx, cy + ry, cx, cy + ry,
             cx - k * rx, cy + ry, cx - rx, cy + k * ry, cx - rx, cy,
             cx - rx, cy - k * ry, cx - k * rx, cy - ry, cx, cy - ry,
             cx + k * rx, cy - ry, cx + rx, cy - k * ry, cx + rx, cy))


def rect_path(x, y, w, h, rx, ry):
    if rx <= 0 and ry <= 0:
        return 'M%r,%r H%r V%r H%r Z' % (x, y, x + w, y + h, x)
    rx = min(rx or ry, w / 2)
    ry = min(ry or rx, h / 2)
    return ('M%r,%r H%r A%r,%r 0 0 1 %r,%r V%r A%r,%r 0 0 1 %r,%r H%r A%r,%r 0 0 1 %r,%r V%r A%r,%r 0 0 1 %r,%r Z' %
            (x + rx, y, x + w - rx, rx, ry, x + w, y + ry, y + h - ry, rx, ry, x + w - rx, y + h,
             x + rx, rx, ry, x, y + h - ry, y + ry, rx, ry, x + rx, y))


# ── Triangulation ────────────────────────────────────────────────────────

def area2(pts):
    s = 0.0
    for i in range(len(pts)):
        x0, y0 = pts[i - 1]
        x1, y1 = pts[i]
        s += (x0 - x1) * (y0 + y1)
    return s


def point_in_poly(p, pts):
    x, y = p
    inside = False
    j = len(pts) - 1
    for i in range(len(pts)):
        xi, yi = pts[i]
        xj, yj = pts[j]
        if (yi > y) != (yj > y) and x < (xj - xi) * (y - yi) / (yj - yi) + xi:
            inside = not inside
        j = i
    return inside


class Node:
    __slots__ = ('i', 'x', 'y', 'prev', 'next', 'steiner')

    def __init__(self, i, x, y):
        self.i, self.x, self.y = i, x, y
        self.prev = self.next = None
        self.steiner = False


def linked(pts, start, clockwise):
    last = None
    order = range(len(pts)) if (area2(pts) > 0) == clockwise else range(len(pts) - 1, -1, -1)
    for k in order:
        n = Node(start + k, pts[k][0], pts[k][1])
        if last is None:
            n.prev = n.next = n
        else:
            n.next = last.next
            n.prev = last
            last.next.prev = n
            last.next = n
        last = n
    if last and last.x == last.next.x and last.y == last.next.y:
        remove(last)
        last = last.next
    return last


def remove(n):
    n.next.prev = n.prev
    n.prev.next = n.next


def tri_area(p, q, r):
    return (q.y - p.y) * (r.x - q.x) - (q.x - p.x) * (r.y - q.y)


def equals(a, b):
    return a.x == b.x and a.y == b.y


def filter_points(start, end=None):
    if start is None:
        return start
    end = end or start
    p = start
    while True:
        again = False
        if not p.steiner and (equals(p, p.next) or tri_area(p.prev, p, p.next) == 0):
            remove(p)
            p = end = p.prev
            if p is p.next:
                break
            again = True
        else:
            p = p.next
        if not (again or p is not end):
            break
    return end


def in_triangle(ax, ay, bx, by, cx, cy, px, py):
    return ((cx - px) * (ay - py) >= (ax - px) * (cy - py) and (ax - px) * (by - py) >= (bx - px) * (ay - py) and
            (bx - px) * (cy - py) >= (cx - px) * (by - py))


def is_ear(ear):
    a, b, c = ear.prev, ear, ear.next
    if tri_area(a, b, c) >= 0:
        return False
    p = ear.next.next
    while p is not ear.prev:
        if in_triangle(a.x, a.y, b.x, b.y, c.x, c.y, p.x, p.y) and tri_area(p.prev, p, p.next) >= 0:
            return False
        p = p.next
    return True


def sign(v):
    return (v > 0) - (v < 0)


def on_segment(p, q, r):
    return min(p.x, r.x) <= q.x <= max(p.x, r.x) and min(p.y, r.y) <= q.y <= max(p.y, r.y)


def intersects(p1, q1, p2, q2):
    o1, o2 = sign(tri_area(p1, q1, p2)), sign(tri_area(p1, q1, q2))
    o3, o4 = sign(tri_area(p2, q2, p1)), sign(tri_area(p2, q2, q1))
    if o1 != o2 and o3 != o4:
        return True
    if o1 == 0 and on_segment(p1, p2, q1):
        return True
    if o2 == 0 and on_segment(p1, q2, q1):
        return True
    if o3 == 0 and on_segment(p2, p1, q2):
        return True
    if o4 == 0 and on_segment(p2, q1, q2):
        return True
    return False


def locally_inside(a, b):
    if tri_area(a.prev, a, a.next) < 0:
        return tri_area(a, b, a.next) >= 0 and tri_area(a, a.prev, b) >= 0
    return tri_area(a, b, a.prev) < 0 or tri_area(a, a.next, b) < 0


def middle_inside(a, b):
    p, inside = a, False
    px, py = (a.x + b.x) / 2, (a.y + b.y) / 2
    while True:
        if (p.y > py) != (p.next.y > py) and p.next.y != p.y and \
                px < (p.next.x - p.x) * (py - p.y) / (p.next.y - p.y) + p.x:
            inside = not inside
        p = p.next
        if p is a:
            break
    return inside


def intersects_polygon(a, b):
    p = a
    while True:
        if p.i != a.i and p.next.i != a.i and p.i != b.i and p.next.i != b.i and intersects(p, p.next, a, b):
            return True
        p = p.next
        if p is a:
            break
    return False


def is_valid_diagonal(a, b):
    return (a.next.i != b.i and a.prev.i != b.i and not intersects_polygon(a, b) and
            (locally_inside(a, b) and locally_inside(b, a) and middle_inside(a, b) and
             (tri_area(a.prev, a, b.prev) or tri_area(a, b.prev, b)) or
             equals(a, b) and tri_area(a.prev, a, a.next) > 0 and tri_area(b.prev, b, b.next) > 0))


def split_polygon(a, b):
    a2, b2 = Node(a.i, a.x, a.y), Node(b.i, b.x, b.y)
    an, bp = a.next, b.prev
    a.next = b
    b.prev = a
    a2.next = an
    an.prev = a2
    b2.next = a2
    a2.prev = b2
    bp.next = b2
    b2.prev = bp
    return b2


def cure_local_intersections(start, tris):
    p = start
    while True:
        a, b = p.prev, p.next.next
        if not equals(a, b) and intersects(a, p, p.next, b) and locally_inside(a, b) and locally_inside(b, a):
            tris.append((a.i, p.i, b.i))
            remove(p)
            remove(p.next)
            p = start = b
        p = p.next
        if p is start:
            break
    return filter_points(p)


def split_earcut(start, tris):
    a = start
    while True:
        b = a.next.next
        while b is not a.prev:
            if a.i != b.i and is_valid_diagonal(a, b):
                c = split_polygon(a, b)
                a = filter_points(a, a.next)
                c = filter_points(c, c.next)
                earcut_linked(a, tris, 0)
                earcut_linked(c, tris, 0)
                return
            b = b.next
        a = a.next
        if a is start:
            break


def earcut_linked(ear, tris, pass_):
    if ear is None:
        return
    stop = ear
    while ear.prev is not ear.next:
        prev, nxt = ear.prev, ear.next
        if is_ear(ear):
            tris.append((prev.i, ear.i, nxt.i))
            remove(ear)
            ear = nxt.next
            stop = nxt.next
            continue
        ear = nxt
        if ear is stop:
            if pass_ == 0:
                earcut_linked(filter_points(ear), tris, 1)
            elif pass_ == 1:
                ear = cure_local_intersections(filter_points(ear), tris)
                earcut_linked(ear, tris, 2)
            elif pass_ == 2:
                split_earcut(ear, tris)
            break


def find_hole_bridge(hole, outer):
    p = outer
    hx, hy = hole.x, hole.y
    qx = -math.inf
    m = None
    while True:
        if p.y >= hy >= p.next.y or p.y <= hy <= p.next.y:
            if p.next.y != p.y:
                x = p.x + (hy - p.y) * (p.next.x - p.x) / (p.next.y - p.y)
                if hx >= x > qx:
                    qx = x
                    m = p if p.x < p.next.x else p.next
                    if x == hx:
                        return m
        p = p.next
        if p is outer:
            break
    if m is None:
        return None
    stop = m
    mx, my = m.x, m.y
    tan_min = math.inf
    p = m
    while True:
        if hx >= p.x >= mx and hx != p.x and \
                in_triangle(hx if hy < my else qx, hy, mx, my, qx if hy < my else hx, hy, p.x, p.y):
            tan = abs(hy - p.y) / (hx - p.x) if hx != p.x else math.inf
            if locally_inside(p, hole) and (tan < tan_min or tan == tan_min and
                                            (p.x > m.x or p.x == m.x and
                                             tri_area(m.prev, m, p.prev) < 0 and tri_area(p.next, m, m.next) < 0)):
                m = p
                tan_min = tan
        p = p.next
        if p is stop:
            break
    return m


def eliminate_holes(holes, outer):
    queue = []
    for h in holes:
        left = h
        p = h
        while True:
            if p.x < left.x or p.x == left.x and p.y < left.y:
                left = p
            p = p.next
            if p is h:
                break
        if h is h.next:
            left.steiner = True
        queue.append(left)
    queue.sort(key=lambda n: (n.x, n.y))
    for h in queue:
        bridge = find_hole_bridge(h, outer)
        if bridge is None:
            continue
        b2 = split_polygon(bridge, h)
        filter_points(b2, b2.next)
        outer = filter_points(bridge, bridge.next)
    return outer


def triangulate(outer, holes):
    """Triangles (index triples into outer + holes' points) of a polygon."""
    pts = list(outer)
    node = linked(outer, 0, True)
    if node is None or node.next is node.prev:
        return pts, []
    hole_nodes = []
    for h in holes:
        n = linked(h, len(pts), False)
        pts.extend(h)
        if n is not None:
            if n is n.next:
                n.steiner = True
            hole_nodes.append(n)
    if hole_nodes:
        node = eliminate_holes(hole_nodes, node)
    tris = []
    earcut_linked(node, tris, 0)
    return pts, tris


def fill_triangles(contours):
    """Even-odd fill of closed contours: (points, triangles) per region."""
    rings = [c for c in contours if len(c) >= 3 and abs(area2(c)) > 1e-9]
    depth = []
    for i, r in enumerate(rings):
        p = r[0]
        depth.append(sum(1 for j, s in enumerate(rings) if j != i and point_in_poly(p, s)))
    out = []
    for i, r in enumerate(rings):
        if depth[i] % 2:
            continue
        holes = [s for j, s in enumerate(rings) if depth[j] == depth[i] + 1 and point_in_poly(s[0], r)]
        out.append(triangulate(r, holes))
    return out


# ── Strokes ──────────────────────────────────────────────────────────────

def stroke_triangles(pts, closed, width, join, cap, miter_limit=4.0):
    tris = []
    hw = width / 2
    n = len(pts)
    if n < 2:
        return tris
    segs = list(range(n if closed else n - 1))

    def fan(c, a0, a1, r):
        if a1 < a0:
            a1 += 2 * math.pi
        steps = max(2, int(math.ceil((a1 - a0) / (2 * math.acos(max(-1, 1 - TOLERANCE / max(r, 1e-6)))))))
        prev = (c[0] + r * math.cos(a0), c[1] + r * math.sin(a0))
        for k in range(1, steps + 1):
            a = a0 + (a1 - a0) * k / steps
            q = (c[0] + r * math.cos(a), c[1] + r * math.sin(a))
            tris.append((c, prev, q))
            prev = q

    normals = []
    for s in segs:
        p, q = pts[s], pts[(s + 1) % n]
        dx, dy = q[0] - p[0], q[1] - p[1]
        L = math.hypot(dx, dy) or 1
        nx, ny = -dy / L * hw, dx / L * hw
        normals.append((nx, ny))
        a, b = (p[0] + nx, p[1] + ny), (p[0] - nx, p[1] - ny)
        c, d = (q[0] + nx, q[1] + ny), (q[0] - nx, q[1] - ny)
        tris.append((a, b, c))
        tris.append((b, d, c))
    joints = range(n) if closed else range(1, n - 1)
    for k in joints:
        n0 = normals[(k - 1) % len(normals)]
        n1 = normals[k % len(normals)]
        c = pts[k]
        if join == 'round':
            fan(c, 0, 2 * math.pi, hw)
        else:
            # Mitre (bevel past the limit): fill the gap on the outer side.
            cross = n0[0] * n1[1] - n0[1] * n1[0]
            sgn = 1 if cross > 0 else -1
            o0 = (c[0] - sgn * n0[0], c[1] - sgn * n0[1])
            o1 = (c[0] - sgn * n1[0], c[1] - sgn * n1[1])
            tris.append((c, o0, o1))
            mx, my = n0[0] + n1[0], n0[1] + n1[1]
            ml = math.hypot(mx, my)
            if join == 'miter' and ml > 1e-9:
                cosh = ml / (2 * hw)
                if cosh >= 1 / miter_limit:
                    L = hw / cosh
                    tip = (c[0] - sgn * mx / ml * L, c[1] - sgn * my / ml * L)
                    tris.append((o0, tip, o1))
    if not closed:
        for end, (p, nrm) in ((0, (pts[0], normals[0])), (1, (pts[-1], normals[-1]))):
            a = math.atan2(nrm[1], nrm[0])
            if cap == 'round':
                fan(p, a, a + math.pi, hw) if end == 0 else fan(p, a - math.pi, a, hw)
            elif cap == 'square':
                # Past the end: backwards at the start, forwards at the end.
                d = (-nrm[1], nrm[0]) if end == 0 else (nrm[1], -nrm[0])
                a0, b0 = (p[0] + nrm[0], p[1] + nrm[1]), (p[0] - nrm[0], p[1] - nrm[1])
                a1, b1 = (a0[0] + d[0], a0[1] + d[1]), (b0[0] + d[0], b0[1] + d[1])
                tris.append((a0, b0, a1))
                tris.append((b0, b1, a1))
    return tris


# ── SVG walk ─────────────────────────────────────────────────────────────

INHERITED = ('fill', 'stroke', 'stroke-width', 'stroke-linejoin', 'stroke-linecap', 'stroke-miterlimit',
             'fill-opacity', 'stroke-opacity',
             'fill-rule')


def parse_colour(text):
    text = (text or '').strip()
    if text in ('', 'none', 'transparent'):
        return None
    if text.startswith('#'):
        h = text[1:]
        if len(h) == 3:
            h = ''.join(c * 2 for c in h)
        return (int(h[0:2], 16), int(h[2:4], 16), int(h[4:6], 16))
    named = {'black': (0, 0, 0), 'white': (255, 255, 255)}
    if text in named:
        return named[text]
    raise ValueError('colour ' + text)


def styles(el, parent):
    st = {k: v for k, v in parent.items() if k in INHERITED}
    st['opacity'] = parent.get('opacity', 1.0)
    for k in INHERITED:
        if el.get(k) is not None:
            st[k] = el.get(k)
    for decl in (el.get('style') or '').split(';'):
        if ':' in decl:
            k, v = decl.split(':', 1)
            st[k.strip()] = v.strip()
    if el.get('opacity') is not None:
        st['opacity'] = parent.get('opacity', 1.0) * float(el.get('opacity'))
    cls = el.get('class') or ''
    m = re.search(r'tag-(\d+)', cls)
    if m:
        st['tag'] = int(m.group(1))
    elif 'tag' in parent:
        st['tag'] = parent['tag']
    return st


def inverse(m):
    a, b, c, d, e, f = m
    det = a * d - b * c
    return (d / det, -b / det, -c / det, a / det, (c * f - d * e) / det, (b * e - a * f) / det)


class Gradient:
    """A gradient as an affine/radial function of output-space points."""

    def __init__(self, el, ids, m):
        self.radial = el.tag.replace(SVG_NS, '') == 'radialGradient'
        src = el
        while not list(src) and (src.get(XLINK) or src.get('href')):
            src = ids[(src.get(XLINK) or src.get('href'))[1:]]
        self.stops = []
        for stop in src:
            st = styles(stop, {})
            off = stop.get('offset', '0')
            off = float(off[:-1]) / 100 if off.endswith('%') else float(off)
            off = max(off, self.stops[-1][0] if self.stops else 0.0)
            col = parse_colour(st.get('stop-color', stop.get('stop-color', '#000'))) or (0, 0, 0)
            self.stops.append((min(max(off, 0.0), 1.0), col, float(st.get('stop-opacity', stop.get('stop-opacity', 1)))))
        if (el.get('gradientUnits') or 'userSpaceOnUse') != 'userSpaceOnUse':
            raise ValueError('gradient %s: only gradientUnits="userSpaceOnUse"' % el.get('id'))
        g = mul(m, parse_transform(el.get('gradientTransform')))
        self.inv = inverse(g)
        self.scale = math.sqrt(abs(g[0] * g[3] - g[1] * g[2]))
        f = lambda k, d: float(el.get(k, d))
        if self.radial:
            self.c = (f('cx', 0.5), f('cy', 0.5))
            self.r = f('r', 0.5)
        else:
            self.p1 = (f('x1', 0), f('y1', 0))
            self.p2 = (f('x2', 1), f('y2', 0))

    def t(self, p):
        q = apply(self.inv, p)
        if self.radial:
            return math.hypot(q[0] - self.c[0], q[1] - self.c[1]) / self.r
        dx, dy = self.p2[0] - self.p1[0], self.p2[1] - self.p1[1]
        return ((q[0] - self.p1[0]) * dx + (q[1] - self.p1[1]) * dy) / (dx * dx + dy * dy)

    def colour(self, p, alpha):
        t = self.t(p)
        s = self.stops
        if t <= s[0][0]:
            c, o = s[0][1], s[0][2]
        elif t >= s[-1][0]:
            c, o = s[-1][1], s[-1][2]
        else:
            for (a, ca, oa), (b, cb, ob) in zip(s, s[1:]):
                if a <= t <= b:
                    u = 0.0 if b == a else (t - a) / (b - a)
                    c = tuple(ca[i] + (cb[i] - ca[i]) * u for i in range(3))
                    o = oa + (ob - oa) * u
                    break
        return tuple(int(round(v)) for v in c) + (int(round(255 * alpha * o)),)

    def triangles(self, p, q, r, alpha):
        """(p, q, r) cut where the colour stops being linear, each piece
        with its corners' colours."""
        out = []
        if self.radial:
            limit = max(self.r * self.scale / 40, 0.15)

            def cut(a, b, c, depth=0):
                ab, bc, ca = (math.dist(a, b), math.dist(b, c), math.dist(c, a))
                if max(ab, bc, ca) <= limit or depth > 12:
                    out.append((a, b, c))
                    return
                mid = lambda u, v: ((u[0] + v[0]) / 2, (u[1] + v[1]) / 2)
                if ab >= bc and ab >= ca:
                    m_ = mid(a, b); cut(a, m_, c, depth + 1); cut(m_, b, c, depth + 1)
                elif bc >= ca:
                    m_ = mid(b, c); cut(a, b, m_, depth + 1); cut(a, m_, c, depth + 1)
                else:
                    m_ = mid(c, a); cut(a, b, m_, depth + 1); cut(m_, b, c, depth + 1)
            cut(p, q, r)
        else:
            cuts = sorted(set(o for o, _, _ in self.stops))
            bands = list(zip([-math.inf] + cuts, cuts + [math.inf]))
            for lo, hi in bands:
                poly = [p, q, r]
                for bound, keep in ((lo, 1), (hi, -1)):
                    if math.isinf(bound) or not poly:
                        continue
                    nxt = []
                    for i, a in enumerate(poly):
                        b = poly[(i + 1) % len(poly)]
                        da, db = (self.t(a) - bound) * keep, (self.t(b) - bound) * keep
                        if da >= 0:
                            nxt.append(a)
                        if (da >= 0) != (db >= 0):
                            u = da / (da - db)
                            nxt.append((a[0] + (b[0] - a[0]) * u, a[1] + (b[1] - a[1]) * u))
                    poly = nxt
                for i in range(1, len(poly) - 1):
                    a, b, c = poly[0], poly[i], poly[i + 1]
                    if abs((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])) > 1e-9:
                        out.append((poly[0], poly[i], poly[i + 1]))
        return [(a, b, c, tuple(self.colour(v, alpha) for v in (a, b, c))) for a, b, c in out]


def corners(rgba):
    """A triangle's three vertex colours (one colour, or one per corner)."""
    return rgba if isinstance(rgba[0], tuple) else (rgba, rgba, rgba)


class Art:
    def __init__(self, path):
        self.root = ET.parse(path).getroot()
        vb = [float(v) for v in re.split(r'[ ,]+', self.root.get('viewBox').strip())]
        self.view = vb
        self.ids = {el.get('id'): el for el in self.root.iter() if el.get('id')}
        self.tris = []  # (p0, p1, p2, rgba or (rgba, rgba, rgba), tag)

    def walk(self, el, m, st):
        tag = el.tag.replace(SVG_NS, '')
        if tag in ('defs', 'title', 'desc', 'metadata') or el.get('display') == 'none':
            return
        st = styles(el, st)
        m = mul(m, parse_transform(el.get('transform')))
        if tag in ('svg', 'g'):
            for child in el:
                self.walk(child, m, st)
            return
        if tag == 'use':
            ref = self.ids[(el.get('href') or el.get(XLINK))[1:]]
            mm = mul(m, (1, 0, 0, 1, float(el.get('x', 0)), float(el.get('y', 0))))
            self.walk(ref, mm, st)
            return
        f = lambda k, d=0.0: float(el.get(k, d))
        if tag == 'path':
            d = el.get('d')
        elif tag == 'rect':
            d = rect_path(f('x'), f('y'), f('width'), f('height'), f('rx'), f('ry'))
        elif tag == 'circle':
            d = ellipse_path(f('cx'), f('cy'), f('r'), f('r'))
        elif tag == 'ellipse':
            d = ellipse_path(f('cx'), f('cy'), f('rx'), f('ry'))
        elif tag in ('polygon', 'polyline'):
            v = re.findall(r'[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)?', el.get('points'))
            d = 'M' + ' '.join(v) + (' Z' if tag == 'polygon' else '')
        elif tag == 'line':
            d = 'M%r,%r L%r,%r' % (f('x1'), f('y1'), f('x2'), f('y2'))
        else:
            raise ValueError('element ' + tag)
        contours = path_contours(d, m)
        t = st.get('tag', 0)
        fill = self.paint(st.get('fill', '#000'), m)
        if fill is not None and tag not in ('line', 'polyline'):
            alpha = st['opacity'] * float(st.get('fill-opacity', 1))
            for pts, tris in fill_triangles([c for _, c in contours]):
                for i, j, k in tris:
                    self.add(pts[i], pts[j], pts[k], fill, alpha, t)
        stroke = self.paint(st.get('stroke'), m)
        if stroke is not None:
            scale = math.sqrt(abs(m[0] * m[3] - m[1] * m[2]))
            w = float(st.get('stroke-width', 1)) * scale
            alpha = st['opacity'] * float(st.get('stroke-opacity', 1))
            for closed, pts in contours:
                for p, q, r in stroke_triangles(pts, closed, w, st.get('stroke-linejoin', 'miter'),
                                                st.get('stroke-linecap', 'butt'),
                                                float(st.get('stroke-miterlimit', 4))):
                    self.add(p, q, r, stroke, alpha, t)

    def paint(self, text, m):
        text = (text or '').strip()
        g = re.fullmatch(r'url\(#([^)]+)\)', text)
        if g:
            return Gradient(self.ids[g.group(1)], self.ids, m)
        return parse_colour(text)

    def add(self, p, q, r, paint, alpha, t):
        if isinstance(paint, Gradient):
            for a, b, c, cols in paint.triangles(p, q, r, alpha):
                self.tris.append((a, b, c, cols, t))
        else:
            self.tris.append((p, q, r, paint + (int(round(255 * alpha)),), t))

    def build(self):
        self.walk(self.root, IDENTITY, {'fill': '#000', 'opacity': 1.0})
        if self.root.get('data-clip') == 'view':
            self.tris = clip_to_box(self.tris, self.view)
        return self


def clip_to_box(tris, view):
    """Triangles cut to the viewBox, colours interpolated: for art that
    repeats (a tile), so each copy covers its own box and nothing more."""
    x0, y0, w, h = view
    planes = [(1, 0, -x0), (-1, 0, x0 + w), (0, 1, -y0), (0, -1, y0 + h)]   # a x + b y + c >= 0
    out = []
    for p, q, r, rgba, t in tris:
        cols = corners(rgba)
        poly = [(p, cols[0]), (q, cols[1]), (r, cols[2])]
        for a, b, c in planes:
            nxt = []
            for i, (pt, col) in enumerate(poly):
                pt2, col2 = poly[(i + 1) % len(poly)]
                d1, d2 = a * pt[0] + b * pt[1] + c, a * pt2[0] + b * pt2[1] + c
                if d1 >= 0:
                    nxt.append((pt, col))
                if (d1 >= 0) != (d2 >= 0):
                    k = d1 / (d1 - d2)
                    nxt.append(((pt[0] + (pt2[0] - pt[0]) * k, pt[1] + (pt2[1] - pt[1]) * k),
                                tuple(int(round(u + (v - u) * k)) for u, v in zip(col, col2))))
            poly = nxt
            if len(poly) < 3:
                break
        for i in range(1, len(poly) - 1):
            a, b, c = poly[0], poly[i], poly[i + 1]
            area = (b[0][0] - a[0][0]) * (c[0][1] - a[0][1]) - (b[0][1] - a[0][1]) * (c[0][0] - a[0][0])
            if abs(area) > 1e-9:
                same = a[1] == b[1] == c[1]
                out.append((a[0], b[0], c[0], a[1] if same else (a[1], b[1], c[1]), t))
    return out


def asset_name(path):
    return re.sub(r'\W', '_', path.rsplit('/', 1)[-1].rsplit('.', 1)[0])


def preview(scale, out, path):
    from PIL import Image, ImageDraw
    art = Art(path).build()
    x0, y0, w, h = art.view
    im = Image.new('RGBA', (int(w * scale), int(h * scale)), (0, 0, 0, 0))
    for p, q, r, rgba, _ in art.tris:
        rgba = tuple(sum(c[i] for c in corners(rgba)) // 3 for i in range(4))
        layer = Image.new('RGBA', im.size, (0, 0, 0, 0))
        ImageDraw.Draw(layer).polygon([((v[0] - x0) * scale, (v[1] - y0) * scale) for v in (p, q, r)], fill=rgba)
        im = Image.alpha_composite(im, layer) if rgba[3] < 255 else im
        if rgba[3] == 255:
            ImageDraw.Draw(im).polygon([((v[0] - x0) * scale, (v[1] - y0) * scale) for v in (p, q, r)], fill=rgba)
    im.save(out)
    print('%s: %d triangles' % (path, len(art.tris)))


def header(out, paths):
    lines = ['/* Generated by switch_port/scripts/vector_art.py from switch_port/art: do not edit. */',
             '#include "fe_art.h"', '']
    verts = bytearray()
    assets = []
    built = {}

    def add(name, tris, view):
        first = len(verts) // 12
        for p, q, r, rgba, _ in tris:
            for v, c in zip((p, q, r), corners(rgba)):
                verts.extend(struct.pack('<ff4B', v[0], v[1], *c))
        assets.append((name, first, len(verts) // 12 - first, view))

    for path in paths:
        if path.endswith('.svg'):
            art = Art(path).build()
            built[asset_name(path)] = art
            add(asset_name(path), art.tris, art.view)
    # NAME.variants: "NEW SOURCE #rrggbb=#rrggbb ...", SOURCE recoloured
    # (a palette trick of the original, such as two colours trading places).
    for path in paths:
        if not path.endswith('.variants'):
            continue
        for line in open(path):
            words = line.split()
            if not words or words[0].startswith('#'):
                continue
            new, source, swaps = words[0], words[1], words[2:]
            remap = {}
            for swap in swaps:
                a, b = swap.split('=')
                remap[tuple(int(a.strip('#')[i:i + 2], 16) for i in (0, 2, 4))] = \
                    tuple(int(b.strip('#')[i:i + 2], 16) for i in (0, 2, 4))
            art = built[source]
            tris = [(p, q, r, tuple(remap.get(tuple(c[:3]), tuple(c[:3])) + (c[3],) for c in corners(rgba)), x)
                    for p, q, r, rgba, x in art.tris]
            add(new, tris, art.view)
    lines.append('const unsigned char gFeArtVertices[] __attribute__((aligned(4))) = {')
    for i in range(0, len(verts), 12):
        lines.append('    ' + ','.join(str(b) for b in verts[i:i + 12]) + ',')
    lines.append('};')
    lines.append('const unsigned gFeArtVertexCount = %d;' % (len(verts) // 12))
    lines.append('')
    lines.append('const FeArtAsset gFeArtAssets[FE_ART_COUNT] = {')
    for name, first, count, view in assets:
        lines.append('    [FE_ART_%s] = {%d, %d, {%r, %r, %r, %r}},' % (name.upper(), first, count, *view))
    lines.append('};')
    lines.append('const char *const gFeArtNames[FE_ART_COUNT] = {')
    for name, *_ in assets:
        lines.append('    "%s",' % name)
    lines.append('};')
    hdr = ['/* Generated by switch_port/scripts/vector_art.py: do not edit. */', '#ifndef FE_ART_IDS_H',
           '#define FE_ART_IDS_H', 'enum', '{']
    for name, *_ in assets:
        hdr.append('    FE_ART_%s,' % name.upper())
    hdr += ['    FE_ART_COUNT', '};', '#endif', '']
    open(out, 'w').write('\n'.join(lines) + '\n')
    open(out.rsplit('/', 1)[0] + '/fe_art_ids.h', 'w').write('\n'.join(hdr))


if __name__ == '__main__':
    if sys.argv[1] == '--preview':
        preview(float(sys.argv[2]), sys.argv[3], sys.argv[4])
    else:
        header(sys.argv[1], sys.argv[2:])
