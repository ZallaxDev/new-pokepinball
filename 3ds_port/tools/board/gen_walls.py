#!/usr/bin/env python3
"""Board geometry from the collision maps: wall segments and flipper shapes.

The collision maps say where the ball's centre may not go: every wall is a
thin line of samples (half-pixel resolution) whose angle is the collision
normal, pointing to the side the ball is on. The visible wall is that line
moved one ball radius away from the ball. Samples are chained into
polylines (8-connected walk), moved, simplified (Douglas-Peucker) and
written as segments with the normal facing the ball, per layer, for the 3D
table renderer to extrude.

Flippers: the shared flipper map (13 frames of 96x96 samples, the left
flipper, relative to the flipper origin) marks the area the ball's centre
may not enter; its outline moved inward by the radius is the flipper, given
as a polygon per frame, triangulated.

usage: gen_walls.py OUT.h NAME ROOT LAYER=PAGE[,PAGE..] [LAYER=...] [--flippers FILE]
"""
import math
import struct
import sys

from collision import Page, grid

EPSILON = 0.9  # half-pixels
# The ball's radius, in half-pixels.
RADIUS = 14
NEIGHBOURS = [(1, 0), (0, 1), (-1, 0), (0, -1), (1, 1), (-1, 1), (1, -1), (-1, -1)]


def normal_of(angle):
    """Collision normal in board coordinates (y down), towards the ball."""
    a = angle * 2 * math.pi / 65536
    return math.cos(a), -math.sin(a)


def trace(mask):
    """Polylines covering every set sample (thin lines)."""
    height, width = len(mask), len(mask[0])
    seen = [[False] * width for _ in range(height)]

    def free(x, y):
        return 0 <= x < width and 0 <= y < height and mask[y][x] and not seen[y][x]

    def degree(x, y):
        return sum(1 for dx, dy in NEIGHBOURS
                   if 0 <= x + dx < width and 0 <= y + dy < height and mask[y + dy][x + dx])

    lines = []
    # Start from line ends first so open lines come out whole.
    starts = [(x, y) for y in range(height) for x in range(width) if mask[y][x]]
    starts.sort(key=lambda p: degree(*p))
    for sx, sy in starts:
        if seen[sy][sx]:
            continue
        line = [(sx, sy)]
        seen[sy][sx] = True
        x, y = sx, sy
        while True:
            for dx, dy in NEIGHBOURS:
                if free(x + dx, y + dy):
                    x, y = x + dx, y + dy
                    seen[y][x] = True
                    line.append((x, y))
                    break
            else:
                break
        if len(line) > 2 and abs(line[-1][0] - sx) <= 1 and abs(line[-1][1] - sy) <= 1:
            line.append((sx, sy))
        if len(line) > 1:
            lines.append(line)
    return lines


def simplify(points, epsilon):
    if len(points) < 3:
        return points
    (x0, y0), (x1, y1) = points[0][:2], points[-1][:2]
    dx, dy = x1 - x0, y1 - y0
    length = math.hypot(dx, dy)
    best, index = 0.0, 0
    for i in range(1, len(points) - 1):
        px, py = points[i][:2]
        d = math.hypot(px - x0, py - y0) if length == 0 else abs(dy * px - dx * py + x1 * y0 - y1 * x0) / length
        if d > best:
            best, index = d, i
    if best <= epsilon:
        return [points[0], points[-1]]
    return simplify(points[:index + 1], epsilon)[:-1] + simplify(points[index:], epsilon)


def moved(line, angle_at):
    """Points moved one radius away from the ball, with their normals."""
    out = []
    for x, y in line:
        nx, ny = normal_of(angle_at(x, y))
        out.append((x - RADIUS * nx, y - RADIUS * ny, nx, ny))
    return out


def wall_segments(rows, with_type=False):
    """Segments (x0, y0, x1, y1, nx, ny[, type]) in half-pixels, the normal
    towards the ball scaled by 127; type: the collision type most samples of
    the segment's polyline have."""
    mask = [[(t & 15) != 0 for t, _ in row] for row in rows]
    segments = []
    for line in trace(mask):
        kinds = {}
        for x, y in line:
            kinds[rows[y][x][0] & 15] = kinds.get(rows[y][x][0] & 15, 0) + 1
        kind = max(kinds, key=kinds.get)
        points = simplify(moved(line, lambda x, y: rows[y][x][1]), EPSILON)
        for a, b in zip(points, points[1:]):
            nx, ny = a[2] + b[2], a[3] + b[3]
            n = math.hypot(nx, ny) or 1
            segment = (round(a[0]), round(a[1]), round(b[0]), round(b[1]),
                       round(127 * nx / n), round(127 * ny / n))
            segments.append(segment + (kind,) if with_type else segment)
    return segments


def boundary_loop(filled):
    """The outline samples of a filled region, as one closed polyline."""
    height, width = len(filled), len(filled[0])

    def inside(x, y):
        return 0 <= x < width and 0 <= y < height and filled[y][x]

    edge = [[inside(x, y) and any(not inside(x + dx, y + dy) for dx, dy in NEIGHBOURS[:4])
             for x in range(width)] for y in range(height)]
    lines = trace(edge)
    return max(lines, key=len) if lines else []


def convex_hull(points):
    """Monotone chain; counter-clockwise in a y-up frame."""
    pts = sorted(set(points))
    if len(pts) < 3:
        return pts

    def cross(o, a, b):
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])

    lower, upper = [], []
    for p in pts:
        while len(lower) >= 2 and cross(lower[-2], lower[-1], p) <= 0:
            lower.pop()
        lower.append(p)
    for p in reversed(pts):
        while len(upper) >= 2 and cross(upper[-2], upper[-1], p) <= 0:
            upper.pop()
        upper.append(p)
    return lower[:-1] + upper[:-1]


def triangulate(polygon):
    """A flipper is convex: its hull, as a triangle fan."""
    points = convex_hull(polygon)
    return points, [(0, i, i + 1) for i in range(1, len(points) - 1)]


def flipper_shapes(path, frames):
    data = open(path, 'rb').read()
    shapes = []
    for f in range(frames):
        values = struct.unpack_from('<9216H', data, f * 96 * 96 * 2)
        filled = [[(values[y * 96 + x] & 15) != 0 for x in range(96)] for y in range(96)]
        loop = boundary_loop(filled)
        points = moved(loop, lambda x, y: values[y * 96 + x] & 0xFFF0)
        shapes.append(triangulate([(round(p[0]), round(p[1])) for p in points]))
    return shapes


def main():
    args = sys.argv[1:]
    flippers = None
    if '--flippers' in args:
        i = args.index('--flippers')
        flippers = args[i + 1]
        del args[i:i + 2]
    out, name, root = args[:3]
    layers = [arg.split('=', 1) for arg in args[3:]]
    prefix = f'k{name.capitalize()}'
    body = [f'/* Generated by 3ds_port/tools/board/gen_walls.py from {root}. */',
            '/* Wall segments in half-pixels: x0, y0, x1, y1, then the normal towards',
            ' * the ball (x, y) scaled by 127. */']
    for layer, pages in layers:
        rows = grid([Page(root, p) for p in pages.split(',')])
        segments = wall_segments(rows)
        body.append(f'static const short {prefix}{layer.capitalize()}Walls[][6] = {{')
        body += ['    {%d, %d, %d, %d, %d, %d},' % s for s in segments]
        body.append('};')
        print(f'{name} {layer}: {len(segments)} segments')
    if flippers:
        body.append('/* Left flipper outline per frame, in half-pixels from the flipper origin,')
        body.append(' * and its triangles (indices into the outline). */')
        shapes = flipper_shapes(flippers, 11)
        for f, (points, triangles) in enumerate(shapes):
            body.append(f'static const short kFlipper{f}Points[][2] = {{' + ', '.join(f'{{{x}, {y}}}' for x, y in points) + '};')
            body.append(f'static const unsigned char kFlipper{f}Triangles[][3] = {{'
                        + ', '.join(f'{{{a}, {b}, {c}}}' for a, b, c in triangles) + '};')
            print(f'flipper frame {f}: {len(points)} points, {len(triangles)} triangles')
        body.append('static const struct { const short (*points)[2]; unsigned count; const unsigned char (*triangles)[3]; unsigned triangleCount; } kFlipperFrames[] = {')
        for f in range(len(shapes)):
            body.append(f'    {{kFlipper{f}Points, sizeof(kFlipper{f}Points) / sizeof(kFlipper{f}Points[0]), '
                        f'kFlipper{f}Triangles, sizeof(kFlipper{f}Triangles) / sizeof(kFlipper{f}Triangles[0])}},')
        body.append('};')
    open(out, 'w').write('\n'.join(body) + '\n')


if __name__ == '__main__':
    main()
