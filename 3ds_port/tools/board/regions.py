#!/usr/bin/env python3
"""What each part of a board is, from its playfield collision map.

The map's walls are lines the ball's centre stops at, and they split the
free samples into regions:

- the playfield: the region the ball plays in (the one over the drain, open
  to the board's bottom edge); what is visible of it reaches one ball radius
  past the walls;
- structures: regions enclosed by walls (machines, slingshots, lane guides);
  the visible block is the region shrunk by one radius, where the 3D walls
  stand (gen_walls.py);
- outside: the rest (beyond the outer walls).

All at half-pixel resolution, as the map.
"""
from collections import deque

from gen_walls import RADIUS

PLAYFIELD, STRUCTURE, OUTSIDE = 1, 2, 0


def _distance(width, height, sources, inside, cap):
    """Steps (8-connected) from the sources, through samples where inside(i)
    is true, up to cap; None elsewhere."""
    dist = [None] * (width * height)
    queue = deque()
    for i in sources:
        dist[i] = 0
        queue.append(i)
    while queue:
        i = queue.popleft()
        d = dist[i] + 1
        if d > cap:
            continue
        x, y = i % width, i // width
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1), (1, 1), (-1, 1), (1, -1), (-1, -1)):
            nx, ny = x + dx, y + dy
            if 0 <= nx < width and 0 <= ny < height:
                j = ny * width + nx
                if dist[j] is None and inside(j):
                    dist[j] = d
                    queue.append(j)
    return dist


def classify(rows, length, seed):
    """(kinds, heights, width, height, play): per half-pixel sample of the first
    `length` pixels, PLAYFIELD, STRUCTURE (the visible block) or OUTSIDE,
    and the block height of each structure sample (by the collision type
    most of its walls have: outer walls 16, slingshots 12, else 10). seed:
    a free point of the playfield (half-pixels). play: whether each sample
    is in the ball's region."""
    height, width = min(len(rows), 2 * length), len(rows[0])
    wall = bytearray(width * height)
    for y in range(height):
        row = rows[y]
        for x in range(width):
            if row[x][0] & 15:
                wall[y * width + x] = 1

    # Free regions, 4-connected (thin 8-connected wall lines close them).
    label = [0] * (width * height)
    border, kinds_seen = {}, {}
    count = 0
    for start in range(width * height):
        if label[start] or wall[start]:
            continue
        count += 1
        label[start] = count
        queue = deque([start])
        touches, types = False, {}
        while queue:
            i = queue.popleft()
            x, y = i % width, i // width
            if x in (0, width - 1) or y in (0, height - 1):
                touches = True
            for nx, ny in ((x + 1, y), (x - 1, y), (x, y + 1), (x, y - 1)):
                if 0 <= nx < width and 0 <= ny < height:
                    j = ny * width + nx
                    if wall[j]:
                        t = rows[ny][nx][0] & 15
                        types[t] = types.get(t, 0) + 1
                    elif not label[j]:
                        label[j] = count
                        queue.append(j)
        border[count] = touches
        kinds_seen[count] = max(types, key=types.get) if types else 1

    sx, sy = seed
    while wall[sy * width + sx]:
        sy -= 1
    play = label[sy * width + sx]

    # The playfield's visible part: its samples and those within a radius.
    near_play = _distance(width, height, [i for i in range(width * height) if label[i] == play],
                          lambda j: True, RADIUS)
    # Structures' blocks: their samples at least a radius from anything else.
    enclosed = [i for i in range(width * height) if label[i] and label[i] != play and not border[label[i]]]
    enclosed_set = set(enclosed)
    edge = [i for i in range(width * height) if i not in enclosed_set]
    from_edge = _distance(width, height, edge, lambda j: j in enclosed_set, RADIUS)

    kinds = bytearray(width * height)
    heights = bytearray(width * height)
    for i in range(width * height):
        if near_play[i] is not None:
            kinds[i] = PLAYFIELD
        elif i in enclosed_set and from_edge[i] is None:
            kinds[i] = STRUCTURE
            heights[i] = {4: 16, 3: 12}.get(kinds_seen[label[i]], 10)
    return kinds, heights, width, height, [label[i] == play for i in range(width * height)]
