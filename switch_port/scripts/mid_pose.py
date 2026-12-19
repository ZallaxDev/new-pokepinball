"""The pose halfway between a catch model's rest and its hit.

Moving each vertex in a straight line squashes whatever turns: an arm that
swings half a turn would shrink to nothing on the way. Here every triangle
makes half of its own turn, and the mesh is put together again from those
triangles' edges (as-rigid-as-possible interpolation: a Poisson equation,
solved by conjugate gradients). Plain Python: the NX build's image has no numpy.
"""
import math


def sub(a, b):
    return (a[0] - b[0], a[1] - b[1], a[2] - b[2])


def cross(a, b):
    return (a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0])


def dot(a, b):
    return a[0]*b[0] + a[1]*b[1] + a[2]*b[2]


def unit(a):
    size = math.sqrt(dot(a, a))
    return (a[0] / size, a[1] / size, a[2] / size) if size > 1e-12 else None


def rotate(w, v):
    """v turned by the rotation vector w (axis times angle)."""
    angle = math.sqrt(dot(w, w))
    if angle < 1e-9:
        return v
    axis = (w[0] / angle, w[1] / angle, w[2] / angle)
    c, s = math.cos(angle), math.sin(angle)
    k, d = cross(axis, v), dot(axis, v) * (1 - c)
    return tuple(v[i] * c + k[i] * s + axis[i] * d for i in range(3))


def turn_between(p, q):
    """The rotation vector from triangle p to triangle q, or None."""
    frames = []
    edges = [(i, dot(sub(p[(i + 1) % 3], p[i]), sub(p[(i + 1) % 3], p[i]))) for i in range(3)]
    longest = max(edges, key=lambda e: e[1])[0]
    for t in (p, q):
        x = unit(sub(t[(longest + 1) % 3], t[longest]))
        n = cross(sub(t[1], t[0]), sub(t[2], t[0]))
        if x is None or dot(n, n) < 1e-10:
            return None
        n = unit(n)
        frames.append((x, cross(n, x), n))
    a, b = frames
    r = [[sum(b[k][i] * a[k][j] for k in range(3)) for j in range(3)] for i in range(3)]
    # Through the quaternion, sound near half a turn as well.
    trace = r[0][0] + r[1][1] + r[2][2]
    if trace > 0:
        s = math.sqrt(trace + 1) * 2
        quat = (s / 4, (r[2][1] - r[1][2]) / s, (r[0][2] - r[2][0]) / s, (r[1][0] - r[0][1]) / s)
    else:
        i = max(range(3), key=lambda k: r[k][k])
        j, k = (i + 1) % 3, (i + 2) % 3
        s = math.sqrt(max(1e-12, 1 + r[i][i] - r[j][j] - r[k][k])) * 2
        out = [0, 0, 0]
        out[i], out[j], out[k] = s / 4, (r[j][i] + r[i][j]) / s, (r[k][i] + r[i][k]) / s
        quat = ((r[k][j] - r[j][k]) / s, *out)
    size = math.sqrt(dot(quat[1:], quat[1:]))
    if size < 1e-9:
        return (0, 0, 0)
    angle = 2 * math.atan2(size, quat[0])
    if angle > math.pi:
        angle -= 2 * math.pi
    return tuple(c / size * angle for c in quat[1:])


def nearest_turn(w, to):
    """The same rotation as w, with the whole turns that bring it nearest to."""
    size = math.sqrt(dot(w, w))
    if size < 1e-6:
        size_to = math.sqrt(dot(to, to))
        turns = round(size_to / (2 * math.pi))
        return tuple(c / size_to * turns * 2 * math.pi for c in to) if turns else w
    axis = tuple(c / size for c in w)
    along = dot(axis, to)
    angle = size + 2 * math.pi * round((along - size) / (2 * math.pi))
    return tuple(c * angle for c in axis)


def halfway(rest, hit, triangles):
    """Rows (x, y, z, u, v, nx, ny, nz) halfway from rest to hit."""
    # Corners that share their place in both poses are one point.
    point, of = {}, []
    for a, b in zip(rest, hit):
        of.append(point.setdefault((*(round(c, 3) for c in a[:3]), *(round(c, 3) for c in b[:3])), len(point)))
    count = len(point)
    p0, p1 = [None] * count, [None] * count
    for i, k in enumerate(of):
        p0[k], p1[k] = tuple(rest[i][:3]), tuple(hit[i][:3])
    faces = [tuple(of[i] for i in triangles[t:t + 3]) for t in range(0, len(triangles), 3)]
    faces = [f for f in faces if len(set(f)) == 3]

    # Pieces that touch in both poses (a limb stuck into a body) hold together.
    parent = list(range(count))
    def find(i):
        while parent[i] != i:
            parent[i] = parent[parent[i]]
            i = parent[i]
        return i
    for a, b, c in faces:
        parent[find(b)] = find(a)
        parent[find(c)] = find(a)
    piece = [find(i) for i in range(count)]
    reach, links = 1.6, []
    grid = {}
    for i, p in enumerate(p0):
        grid.setdefault(tuple(int(c // reach) for c in p), []).append(i)
    for i, p in enumerate(p0):
        cell, best = tuple(int(c // reach) for c in p), {}
        for x in (-1, 0, 1):
            for y in (-1, 0, 1):
                for z in (-1, 0, 1):
                    for j in grid.get((cell[0] + x, cell[1] + y, cell[2] + z), ()):
                        if piece[j] == piece[i]:
                            continue
                        near = max(math.dist(p, p0[j]), math.dist(p1[i], p1[j]))
                        if near < reach and near < best.get(piece[j], (reach,))[0]:
                            best[piece[j]] = (near, j)
        links += [(i, j) for _, j in best.values()]

    # Each triangle's turn, unwound from its neighbours' so that a limb turns
    # one way all along, then smoothed.
    turns = [turn_between([p0[i] for i in f], [p1[i] for i in f]) for f in faces]
    area = [math.sqrt(dot(n, n)) for f in faces for n in [cross(sub(p0[f[1]], p0[f[0]]), sub(p0[f[2]], p0[f[0]]))]]
    around = [[] for _ in range(count)]
    for t, f in enumerate(faces):
        for i in f:
            around[i].append(t)
    joined = [[] for _ in range(count)]
    for i, j in links:
        joined[i].append(j)
        joined[j].append(i)
    done = [w is None for w in turns]
    for seed in sorted((t for t in range(len(faces)) if not done[t]), key=lambda t: dot(turns[t], turns[t])):
        if done[seed]:
            continue
        done[seed], queue = True, [seed]
        for t in queue:
            for i in faces[t]:
                for n in around[i]:
                    if not done[n]:
                        done[n] = True
                        turns[n] = nearest_turn(turns[n], turns[t])
                        queue.append(n)
    of_point = [(0, 0, 0)] * count
    for step in range(4):
        for i in range(count):
            total, w = 1e-9, [0, 0, 0]
            for t in around[i]:
                if turns[t] is not None:
                    total += area[t]
                    for k in range(3):
                        w[k] += turns[t][k] * area[t]
            of_point[i] = tuple(c / total for c in w)
        if step < 3:
            turns = [None if w is None else tuple(sum(of_point[i][k] for i in f) / 3 for k in range(3))
                     for w, f in zip(turns, faces)]

    # The edges the halfway mesh should have.
    middle = [tuple((a + b) / 2 for a, b in zip(p, q)) for p, q in zip(p0, p1)]
    wanted = {}
    for t, f in enumerate(faces):
        for a, b in ((0, 1), (1, 2), (2, 0)):
            i, j = f[a], f[b]
            if turns[t] is None:
                e = sub(middle[j], middle[i])
            else:
                half = tuple(c / 2 for c in turns[t])
                e0 = rotate(half, sub(p0[j], p0[i]))
                e1 = rotate(tuple(-c for c in half), sub(p1[j], p1[i]))
                e = tuple((x + y) / 2 for x, y in zip(e0, e1))
            if i > j:
                i, j, e = j, i, tuple(-c for c in e)
            wanted.setdefault((i, j), []).append(e)
    edges = [(i, j, 1.0, tuple(sum(e[k] for e in v) / len(v) for k in range(3))) for (i, j), v in wanted.items()]
    edges += [(i, j, .5, sub(middle[j], middle[i])) for i, j in links]
    # What turns least stays on its straight path; the rest hangs from it.
    for i, j in links:
        parent[find(j)] = find(i)
    least = {}
    for i in range(count):
        size = math.sqrt(dot(of_point[i], of_point[i]))
        least[find(i)] = min(least.get(find(i), 99), size)
    hold = [.02 * math.exp(-((math.sqrt(dot(w, w)) - least[find(i)]) / .35) ** 2) + 1e-6 for i, w in enumerate(of_point)]
    diagonal = list(hold)
    for i, j, weight, _ in edges:
        diagonal[i] += weight
        diagonal[j] += weight
    ends = [(i, j, weight) for i, j, weight, _ in edges]
    solved = []
    for k in range(3):
        x = [m[k] for m in middle]
        b = [h * m for h, m in zip(hold, x)]
        for i, j, weight, e in edges:
            b[i] -= weight * e[k]
            b[j] += weight * e[k]
        def apply(v):
            out = [d * c for d, c in zip(diagonal, v)]
            for i, j, weight in ends:
                out[i] -= weight * v[j]
                out[j] -= weight * v[i]
            return out
        r = [p - q for p, q in zip(b, apply(x))]
        z = [p / d for p, d in zip(r, diagonal)]
        p, rz = z, sum(map(float.__mul__, r, z))
        for _ in range(500):
            if rz < 1e-5:
                break
            ap = apply(p)
            alpha = rz / sum(map(float.__mul__, p, ap))
            x = [a + alpha * c for a, c in zip(x, p)]
            r = [a - alpha * c for a, c in zip(r, ap)]
            z = [a / d for a, d in zip(r, diagonal)]
            rz, old = sum(map(float.__mul__, r, z)), rz
            p = [a + rz / old * c for a, c in zip(z, p)]
        solved.append(x)

    def surface(points):
        """Each point's normal from the faces around it."""
        out = [(0, 0, 0)] * count
        for f in faces:
            n = cross(sub(points[f[1]], points[f[0]]), sub(points[f[2]], points[f[0]]))
            for i in f:
                out[i] = (out[i][0] + n[0], out[i][1] + n[1], out[i][2] + n[2])
        return [unit(n) for n in out]
    middle = list(zip(*solved))
    flat0, flat1, flat = surface(p0), surface(p1), surface(middle)
    rows = []
    for a, b, i in zip(rest, hit, of):
        half = tuple(c / 2 for c in of_point[i])
        n = unit([x + y for x, y in zip(rotate(half, tuple(a[5:8])), rotate(tuple(-c for c in half), tuple(b[5:8])))])
        if flat0[i] and flat1[i] and flat[i]:
            # A piece that changes shape as well leaves its normals behind:
            # they lean from the surface no more than they do in the poses.
            lean0, lean1 = dot(a[5:8], flat0[i]), dot(b[5:8], flat1[i])
            if lean0 * lean1 > 0:
                side = 1 if lean0 > 0 else -1
                if n is None or side * dot(n, flat[i]) < min(abs(lean0), abs(lean1)) - .1:
                    n = tuple(side * c for c in flat[i])
        rows.append((*middle[i], a[3], a[4], *(n or tuple(b[5:8]))))
    return rows
