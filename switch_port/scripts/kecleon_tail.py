"""Replace the painted disc with a tapered, winding tube on Kecleon's own rig."""
from math import cos, sin, tau, dist
from bisect import bisect_left

from catch_models import normalise


def cross(a, b):
    return normalise([a[i-2]*b[i-1] - a[i-1]*b[i-2] for i in range(3)])


def mix(a, b, t):
    return [x + (y - x) * t for x, y in zip(a, b)]


SIDES, RINGS = 8, 40


class Tail:
    def __init__(self, model, card=False):
        self.card = card
        rest, self.centre, self.size = model.rest()
        indices = model.parts[0][1]
        # Cut at the first ring behind the hips. Reuse the disc's private
        # vertices so all poses still share one index buffer and UV atlas.
        tail = {i for i, (x, y, z) in enumerate(rest[0]) if z < -.115 and y < .5}
        body = []
        for j in range(0, len(indices), 3):
            tri = indices[j:j+3]
            if not tail.issuperset(tri):
                body.extend(tri)
        rim = {rest[0][i]: i for i in tail.intersection(body)}
        assert len(rim) == SIDES
        self.root = [rim[max(rim, key=lambda p: p[0]*cos(a) + p[1]*sin(a))]
                     for a in (i*tau/SIDES for i in range(SIDES))]
        assert len(set(self.root)) == SIDES
        self.uv = (.61, -.60)  # Plain green beside the painted curl.
        free = sorted(tail.difference(body))
        self.rings = [free[i:i+SIDES] for i in range(0, RINGS*SIDES, SIDES)]
        self.end = free[RINGS*SIDES]
        # Duplicate the seam so no triangle samples across the painted disc.
        self.seam = free[-SIDES:]
        assert self.seam[0] > self.end
        previous = self.seam
        for ring in self.rings:
            for i in range(SIDES):
                body.extend([previous[i-1], ring[i-1], previous[i], previous[i], ring[i-1], ring[i]])
            previous = ring
        for i in range(SIDES):
            body.extend([previous[i-1], self.end, previous[i]])
        indices[:] = body

    def pose(self, part, transform, opening):
        matrix, offset = transform
        def world(p):
            return [c + self.size*(d + sum(x*y for x, y in zip(row, p)))
                    for c, d, row in zip(self.centre, offset, matrix)]

        # The lower turn feeds the stem as the tip travels up. Keep a hook
        # at full extension. Measure along the curve to space the rings.
        spiral = []
        for j in range(101):
            t = j / 100
            a = -.48 + t * (8.1 - 4.8*opening)
            radius = .177 - (.137 - .066*opening)*t
            spiral.append(world((0, .312 + .5*opening + radius*sin(a),
                                 -.29 + .052*opening - radius*cos(a))))
        for i, j in zip(self.seam, self.root):
            part[i] = [part[j][0], self.uv, part[j][2]]
        root = [sum(part[i][0][k] for i in self.root)/SIDES for k in range(3)]
        control = (0, -.06, -.49) if self.card else (0, .05 + .13*opening, -.39)
        start = mix(root, world(control), .76 if self.card else .55)
        end = mix(spiral[0], spiral[1], -10 - 26*opening)
        path = []
        for j in range(40):
            t = j / 40
            a, b, c = mix(root, start, t), mix(start, end, t), mix(end, spiral[0], t)
            path.append(mix(mix(a, b, t), mix(b, c, t), t))
        path.extend(spiral)
        lengths = [0]
        for a, b in zip(path, path[1:]):
            lengths.append(lengths[-1] + dist(a, b))
        axis = normalise([row[0] for row in matrix])
        for j, ring in enumerate(self.rings, 1):
            t = j / (RINGS + .48)
            length = t * lengths[-1]
            k = bisect_left(lengths, length)
            middle = mix(path[k-1], path[k], (length-lengths[k-1])/(lengths[k]-lengths[k-1]))
            side = cross(axis, [x-y for x, y in zip(path[k], path[k-1])])
            radius = self.size*(.062 - .030*t)
            if j == RINGS:
                radius *= .78
            for i, index in enumerate(ring):
                a = i*tau/SIDES
                n = [x*cos(a) + y*sin(a) for x, y in zip(axis, side)]
                part[index] = [tuple(x + radius*y for x, y in zip(middle, n)), self.uv, n]
        part[self.end] = [path[-1], self.uv, normalise([x-y for x, y in zip(path[-1], path[-2])])]
