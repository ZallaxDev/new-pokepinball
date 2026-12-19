#!/usr/bin/env python3
"""Board collision maps (data/board_data/collision) as half-pixel grids.

A page is 256x256 px: 64x64 cells of 4x4 px (s16 tile ids, tiledata), each
tile 8x8 half-pixel samples of angle (u16, angledata) and type (u8,
typedata): low nibble BoardCollisionType (0 none, 1 wall, 2 bumper,
3 slingshot, 4 outer wall, 5 conditional), high nibble a trigger id.
"""
import struct

PAGE_CELLS = 64
SAMPLES = 8


class Page:
    def __init__(self, root, name):
        base = f'{root}/{name}'
        self.tiles = struct.unpack(f'<{PAGE_CELLS * PAGE_CELLS}h', open(f'{base}_tiledata.bin', 'rb').read())
        angles = open(f'{base}_angledata.bin', 'rb').read()
        self.angles = struct.unpack(f'<{len(angles) // 2}H', angles)
        self.types = open(f'{base}_typedata.bin', 'rb').read()

    def sample(self, hx, hy):
        """(type, angle) at half-pixel (hx, hy) of the page."""
        tile = self.tiles[(hy // SAMPLES) * PAGE_CELLS + hx // SAMPLES]
        i = tile * 64 + (hy % SAMPLES) * SAMPLES + hx % SAMPLES
        return self.types[i], self.angles[i]


def grid(pages):
    """Rows of (type, angle) at half-pixel resolution for stacked pages."""
    rows = []
    for page in pages:
        for hy in range(PAGE_CELLS * SAMPLES):
            rows.append([page.sample(hx, hy) for hx in range(PAGE_CELLS * SAMPLES)])
    return rows


# The ball's radius, in half-pixels (gen_walls.py's RADIUS).
BALL_RADIUS = 14
# Walls the ball's footprint stops at: walls, slingshots, the outer wall.
# Bumpers and gates (conditional walls) are not the relief's.
FOOTPRINT_WALLS = (1, 3, 4)


def ball_clearance(rows, seed, length):
    """Per board pixel (length x 256, flat), the signed distance in pixels
    to the edge of the ball's footprint (every point the ball covers: its
    centres reachable from seed, a board pixel, grown by its radius):
    negative inside (how far from the edge), positive outside."""
    from collections import deque

    from shape import distance
    h, w = 2 * length, PAGE_CELLS * SAMPLES
    wall = [(rows[y][x][0] & 15) in FOOTPRINT_WALLS if y < len(rows) else True
            for y in range(h) for x in range(w)]
    centre = [False] * (w * h)
    start = 2 * seed[1] * w + 2 * seed[0]
    centre[start] = True
    queue = deque([start])
    while queue:
        i = queue.popleft()
        x, y = i % w, i // w
        for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
            j = ny * w + nx
            if 0 <= nx < w and 0 <= ny < h and not wall[j] and not centre[j]:
                centre[j] = True
                queue.append(j)
    to_centre = distance(centre, w, h)
    covered = [d <= BALL_RADIUS for d in to_centre]
    to_edge = distance([not c for c in covered], w, h)
    out = []
    for y in range(length):
        for x in range(256):
            i = 2 * y * w + 2 * x
            samples = (i, i + 1, i + w, i + w + 1)
            outside = sum(to_centre[j] for j in samples) / 4 - BALL_RADIUS
            inside = sum(to_edge[j] for j in samples) / 4
            out.append(round((outside if outside > 0 else -inside) / 2, 2))
    return out
