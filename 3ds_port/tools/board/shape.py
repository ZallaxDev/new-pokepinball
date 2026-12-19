#!/usr/bin/env python3
"""The raised parts of a board as smooth shapes, from its collision map.

The ball's centre plays in one region of the map (regions.py); everything
farther than the ball's radius from that region stands up. The distance to
the region (exact Euclidean, at the map's half-pixel resolution) gives that
outline at sub-pixel precision, so curves come out round instead of
following the art's pixels:

- per pixel, signed distances to the outlines of the two levels of the
  relief (walls and structures; the cabinet further out), for the renderer
  to cut the raised tops with (an alpha test on the interpolated distance);
- the same outlines as polylines (marching squares on those distances, so
  they meet the cut tops exactly), for the vertical faces.
"""
import math

INF = float('inf')


def _edt_1d(f, n):
    """Squared distance transform of one line (Felzenszwalb & Huttenlocher)."""
    d = [0.0] * n
    v = [0] * n
    z = [0.0] * (n + 1)
    k = 0
    v[0] = 0
    z[0] = -INF
    z[1] = INF
    for q in range(1, n):
        if f[q] == INF:
            continue
        while True:
            p = v[k]
            if f[p] == INF:
                s = -INF
            else:
                s = ((f[q] + q * q) - (f[p] + p * p)) / (2 * q - 2 * p)
            if s <= z[k] and k > 0:
                k -= 1
                continue
            break
        if f[v[k]] == INF:
            v[k] = q
            z[k] = -INF
            z[k + 1] = INF
            continue
        k += 1
        v[k] = q
        z[k] = s
        z[k + 1] = INF
    if f[v[0]] == INF:
        return [INF] * n
    k = 0
    for q in range(n):
        while z[k + 1] < q:
            k += 1
        d[q] = (q - v[k]) ** 2 + f[v[k]]
    return d


def distance(sources, width, height):
    """Euclidean distance (in cells) from each cell to the nearest source
    cell; sources: flat list of booleans."""
    rows = []
    for y in range(height):
        rows.append(_edt_1d([0.0 if sources[y * width + x] else INF for x in range(width)], width))
    out = [0.0] * (width * height)
    for x in range(width):
        col = _edt_1d([rows[y][x] for y in range(height)], height)
        for y in range(height):
            out[y * width + x] = math.sqrt(col[y])
    return out


def sample(field, width, height, x, y):
    """Bilinear value of the field (values at cell centres) at (x, y)."""
    fx, fy = min(max(x - 0.5, 0), width - 1.001), min(max(y - 0.5, 0), height - 1.001)
    x0, y0 = int(fx), int(fy)
    tx, ty = fx - x0, fy - y0
    v00, v10 = field[y0 * width + x0], field[y0 * width + x0 + 1]
    v01, v11 = field[(y0 + 1) * width + x0], field[(y0 + 1) * width + x0 + 1]
    return (v00 * (1 - tx) + v10 * tx) * (1 - ty) + (v01 * (1 - tx) + v11 * tx) * ty


def contours(field, width, height, iso):
    """Polylines where the field (values at cell centres) crosses iso,
    lists of (x, y) in cell units (cell centres at +0.5): marching squares
    with linear interpolation, which is where a bilinear sample of the field
    meets iso along the cell edges."""
    def value(x, y):
        return field[y * width + x]

    graph = {}

    def link(a, b):
        graph.setdefault(a, []).append(b)
        graph.setdefault(b, []).append(a)

    for y in range(height - 1):
        for x in range(width - 1):
            # Corners: 0 top left, 1 top right, 2 bottom right, 3 bottom
            # left; edge e joins corners e and e + 1.
            c = [(x, y), (x + 1, y), (x + 1, y + 1), (x, y + 1)]
            v = [value(*p) for p in c]
            inside = [t > iso for t in v]
            if all(inside) or not any(inside):
                continue
            points = {}
            for e in range(4):
                if inside[e] != inside[(e + 1) % 4]:
                    (x0, y0), (x1, y1) = c[e], c[(e + 1) % 4]
                    t = (v[e] - iso) / (v[e] - v[(e + 1) % 4])
                    points[e] = (round(x0 + 0.5 + t * (x1 - x0), 4), round(y0 + 0.5 + t * (y1 - y0), 4))
            if len(points) == 2:
                a, b = points.values()
                link(a, b)
                continue
            # Saddle: the centre decides which corners the inside joins.
            centre = sum(v) / 4 > iso
            if inside[0] == centre:
                # Inside joined across 0-2 (or outside across 1-3): cut
                # around corners 1 and 3.
                link(points[0], points[1])
                link(points[2], points[3])
            else:
                link(points[3], points[0])
                link(points[1], points[2])
    lines = []
    seen = set()

    def walk(start):
        line = [start]
        seen.add(start)
        p = start
        while True:
            nxt = [q for q in graph[p] if q not in seen]
            if not nxt:
                if len(line) > 2 and start in graph[p]:
                    line.append(start)
                return line
            p = nxt[0]
            seen.add(p)
            line.append(p)

    for p in graph:
        if p not in seen and len(graph[p]) == 1:
            lines.append(walk(p))
    for p in graph:
        if p not in seen:
            lines.append(walk(p))
    return [l for l in lines if len(l) > 1]


def simplify(points, epsilon):
    """Douglas-Peucker, iterative."""
    if len(points) < 3:
        return points
    keep = [False] * len(points)
    keep[0] = keep[-1] = True
    stack = [(0, len(points) - 1)]
    while stack:
        i, j = stack.pop()
        (x0, y0), (x1, y1) = points[i], points[j]
        dx, dy = x1 - x0, y1 - y0
        length = math.hypot(dx, dy)
        best, index = 0.0, -1
        for k in range(i + 1, j):
            px, py = points[k]
            d = math.hypot(px - x0, py - y0) if length == 0 else abs(dy * px - dx * py + x1 * y0 - y1 * x0) / length
            if d > best:
                best, index = d, k
        if best > epsilon and index >= 0:
            keep[index] = True
            stack += [(i, index), (index, j)]
    return [p for p, k in zip(points, keep) if k]
