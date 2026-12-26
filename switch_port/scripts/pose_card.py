#!/usr/bin/env python3
"""Poses the Pokédex's models as the species' portraits, for the cards.

    pose_card.py fit NAME...         looks for the view that fits the portrait best,
                                     round the directions of the "view" it has in
                                     assets/card/NAME.json, and writes it there
    pose_card.py tune NAME...        the same a little round the whole view it has
    pose_card.py pin NAME MX,MY=PX,PY...
                                     turns and slides the view so that what is at MX,MY of
                                     the model's picture goes to PX,PY, the same thing in the
                                     portrait (both in the portrait's pixels, 0-48 and 0-32
                                     from the upper left corner); three or more (eyes, nose,
                                     a paw) also turn it, two only size and slide it
    pose_card.py clash NAME...       where the pose puts a part of the body through another one
                                     that was away from it when standing
    pose_card.py show OUT NAME...    portrait | model, many in a sheet
    pose_card.py look OUT NAME       large, with rulers in pixels: portrait | model; below,
                                     the pose from the front, its left side and above
    pose_card.py bones NAME          its parts, bones and present pose

Draws with the game's shader on an EGL context; no window. The portraits of the
Game Boy's Pokémon (dex_models.py's GB_NAMES) come from that game's ROM:
PINBALL_GB_ROM=FILE.
"""
import ctypes
import json
import math
import os
from pathlib import Path
import re
import sys

os.environ.setdefault("PYOPENGL_PLATFORM", "egl")
import numpy as np  # noqa: E402
from OpenGL import EGL, GL  # noqa: E402
from PIL import Image, ImageDraw  # noqa: E402

HERE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HERE / "scripts"))
import dex_models as D  # noqa: E402

CARDS = HERE / "assets/card"
ASPECT = 1.5
INK = .014  # of the picture's half height


# ---------- drawing ----------

def context():
    display = EGL.eglGetDisplay(EGL.EGL_DEFAULT_DISPLAY)
    EGL.eglInitialize(display, None, None)
    EGL.eglBindAPI(EGL.EGL_OPENGL_API)
    configs, count = (EGL.EGLConfig * 1)(), ctypes.c_long()
    EGL.eglChooseConfig(display, [EGL.EGL_SURFACE_TYPE, EGL.EGL_PBUFFER_BIT, EGL.EGL_RENDERABLE_TYPE,
                                  EGL.EGL_OPENGL_BIT, EGL.EGL_NONE], configs, 1, count)
    made = EGL.eglCreateContext(display, configs[0], EGL.EGL_NO_CONTEXT,
                                [EGL.EGL_CONTEXT_MAJOR_VERSION, 4, EGL.EGL_CONTEXT_MINOR_VERSION, 5, EGL.EGL_NONE])
    EGL.eglMakeCurrent(display, EGL.EGL_NO_SURFACE, EGL.EGL_NO_SURFACE, made)
    return display, made


def shader(kind, name):
    def text(path):
        return re.sub(r'#include "(.+)"', lambda m: text(path.parent / m[1]), path.read_text())
    it = GL.glCreateShader(kind)
    GL.glShaderSource(it, "#version 450\n#define MED\n" + text(HERE / "shaders" / name))
    GL.glCompileShader(it)
    if not GL.glGetShaderiv(it, GL.GL_COMPILE_STATUS):
        raise RuntimeError(GL.glGetShaderInfoLog(it))
    return it


class Stage:
    def __init__(self):
        self.context = context()
        self.program = GL.glCreateProgram()
        for kind, name in ((GL.GL_VERTEX_SHADER, "fe_model.vert"), (GL.GL_FRAGMENT_SHADER, "fe_model.frag")):
            GL.glAttachShader(self.program, shader(kind, name))
        GL.glLinkProgram(self.program)
        GL.glUseProgram(self.program)
        GL.glEnable(GL.GL_DEPTH_TEST)
        GL.glDepthFunc(GL.GL_LEQUAL)
        self.block = GL.glGenBuffers(1)
        self.targets = {}

    def target(self, w, h, samples):
        if (w, h, samples) not in self.targets:
            def buffer(samples, depth):
                f = GL.glGenFramebuffers(1)
                GL.glBindFramebuffer(GL.GL_FRAMEBUFFER, f)
                for kind, at in ((GL.GL_RGBA8, GL.GL_COLOR_ATTACHMENT0), (GL.GL_DEPTH_COMPONENT24, GL.GL_DEPTH_ATTACHMENT))[:1 + depth]:
                    r = GL.glGenRenderbuffers(1)
                    GL.glBindRenderbuffer(GL.GL_RENDERBUFFER, r)
                    GL.glRenderbufferStorageMultisample(GL.GL_RENDERBUFFER, samples, kind, w, h)
                    GL.glFramebufferRenderbuffer(GL.GL_FRAMEBUFFER, at, GL.GL_RENDERBUFFER, r)
                return f
            self.targets[w, h, samples] = buffer(samples, True), buffer(0, False)
        return self.targets[w, h, samples]

    def load(self, mesh):
        """(rows, triangles, atlas, tint, tall)"""
        self.mesh = mesh
        rows, triangles, atlas, self.tint, self.tall = mesh
        data, index = np.array(rows, "f4"), np.array(triangles, "u4")
        self.count = len(index)
        self.array = GL.glGenVertexArrays(1)
        GL.glBindVertexArray(self.array)
        GL.glBindBuffer(GL.GL_ARRAY_BUFFER, GL.glGenBuffers(1))
        GL.glBufferData(GL.GL_ARRAY_BUFFER, data, GL.GL_STATIC_DRAW)
        GL.glBindBuffer(GL.GL_ELEMENT_ARRAY_BUFFER, GL.glGenBuffers(1))
        GL.glBufferData(GL.GL_ELEMENT_ARRAY_BUFFER, index, GL.GL_STATIC_DRAW)
        for at, size, offset in ((0, 3, 0), (1, 2, 12), (2, 3, 20)):
            GL.glEnableVertexAttribArray(at)
            GL.glVertexAttribPointer(at, size, GL.GL_FLOAT, False, 32, ctypes.c_void_p(offset))
        GL.glBindTexture(GL.GL_TEXTURE_2D, GL.glGenTextures(1))
        GL.glPixelStorei(GL.GL_UNPACK_ALIGNMENT, 1)
        GL.glTexImage2D(GL.GL_TEXTURE_2D, 0, GL.GL_RGB8, *atlas.size, 0, GL.GL_RGB, GL.GL_UNSIGNED_BYTE, atlas.tobytes())
        GL.glTexParameteri(GL.GL_TEXTURE_2D, GL.GL_TEXTURE_MAX_LEVEL, 3)
        GL.glGenerateMipmap(GL.GL_TEXTURE_2D)
        GL.glTexParameteri(GL.GL_TEXTURE_2D, GL.GL_TEXTURE_MIN_FILTER, GL.GL_LINEAR_MIPMAP_LINEAR)

    def draw(self, views, w, h, window=1, ink=True, samples=4):
        """A w x h picture (float RGBA, premultiplied) of each view; window: how
        many times wider and higher than the portrait's frame it sees."""
        across = max(1, min(len(views), 2048 // w))
        most = across * (4096 // h)
        if len(views) > most:
            return np.concatenate([self.draw(views[k:k + most], w, h, window, ink, samples)
                                   for k in range(0, len(views), most)])
        down = -(-len(views) // across)
        many, one = self.target(across * w, down * h, samples)
        GL.glBindFramebuffer(GL.GL_FRAMEBUFFER, many)
        GL.glViewport(0, 0, across * w, down * h)
        GL.glClearColor(0, 0, 0, 0)
        GL.glClear(GL.GL_COLOR_BUFFER_BIT | GL.GL_DEPTH_BUFFER_BIT)
        GL.glBindVertexArray(self.array)
        for k, view in enumerate(views):
            mvp, model = matrices(view, self.tall, window)
            GL.glViewport(k % across * w, k // across * h, w, h)
            for outline in (1, 0) if ink else (0,):
                block = np.concatenate([mvp.T.ravel(), model.T.ravel(), [*self.tint, outline * INK / view["zoom"]],
                                        [0, 0, EYE, 0], [0, 1, 0, 0]]).astype("f4")
                GL.glBindBufferBase(GL.GL_UNIFORM_BUFFER, 0, self.block)
                GL.glBufferData(GL.GL_UNIFORM_BUFFER, block, GL.GL_STREAM_DRAW)
                GL.glDepthMask(not outline)
                GL.glDrawElements(GL.GL_TRIANGLES, self.count, GL.GL_UNSIGNED_INT, None)
        GL.glDepthMask(True)
        GL.glBindFramebuffer(GL.GL_READ_FRAMEBUFFER, many)
        GL.glBindFramebuffer(GL.GL_DRAW_FRAMEBUFFER, one)
        GL.glBlitFramebuffer(0, 0, across * w, down * h, 0, 0, across * w, down * h, GL.GL_COLOR_BUFFER_BIT, GL.GL_NEAREST)
        GL.glBindFramebuffer(GL.GL_READ_FRAMEBUFFER, one)
        raw = np.frombuffer(GL.glReadPixels(0, 0, across * w, down * h, GL.GL_RGBA, GL.GL_UNSIGNED_BYTE), "u1")
        raw = raw.reshape(down, h, across, w, 4)[:, ::-1].transpose(0, 2, 1, 3, 4).reshape(-1, h, w, 4)
        return raw[:len(views)].astype("f4") / 255


EYE = 5.0  # the eye's distance, in model units


def matrices(view, tall, window=1):
    """As src/fe_dex_model.c's: the model turned about its middle (yaw, then
    pitch towards the viewer, then roll), seen from EYE, zoom and x, y in
    half heights of the picture."""
    c, s = math.cos(view["yaw"]), math.sin(view["yaw"])
    yaw = np.array([[c, 0, s, 0], [0, 1, 0, 0], [-s, 0, c, 0], [0, 0, 0, 1]])
    c, s = math.cos(view["pitch"]), math.sin(view["pitch"])
    pitch = np.array([[1, 0, 0, 0], [0, c, -s, 0], [0, s, c, 0], [0, 0, 0, 1]])
    c, s = math.cos(view["roll"]), math.sin(view["roll"])
    roll = np.array([[c, -s, 0, 0], [s, c, 0, 0], [0, 0, 1, 0], [0, 0, 0, 1]])
    down = np.eye(4)
    down[1, 3] = -tall / 2
    model = roll @ pitch @ yaw @ down
    k, n, f = view["zoom"] * EYE / window, EYE - 3, EYE + 3
    project = np.array([[k / ASPECT, 0, -view["x"] / ASPECT / window, view["x"] / ASPECT / window * EYE],
                        [0, k, -view["y"] / window, view["y"] / window * EYE],
                        [0, 0, -(f + n) / (f - n), EYE * (f + n) / (f - n) - 2 * f * n / (f - n)],
                        [0, 0, -1, EYE]])
    return project @ model, model


# ---------- the models ----------

def mesh(name, card=None):
    """What Stage.load takes: the model in the card's pose."""
    glb, config = D.source(name)
    if card is None:
        card = D.card(name)[1]
    _, rest = D.posed(model := D.read(glb, config), config)
    place = D.frame(model, rest)
    config = D.merged(config, card)
    rows, triangles, atlas, _ = D.build(glb, config, place)
    return rows, triangles, atlas, config.get("tint", (1, 1, 1)), place[1] / place[3]


def gb_portrait(name):
    """Index and colours of its picture in the Game Boy's Pokédex (src/nx_gb_mons.c)."""
    rom = Path(os.environ["PINBALL_GB_ROM"]).read_bytes()
    def far(table):  # a pointer of three bytes in bank 4
        a, b, bank = rom[4 * 0x4000 + (table & 0x3fff) + 3 * D.GB_NAMES.index(name):][:3]
        return bank * 0x4000 + ((a | b << 8) & 0x3fff)
    tiles = np.frombuffer(rom, "u1", 24 * 16, far(0x6b50)).reshape(4, 6, 8, 2)
    second = np.frombuffer(rom, "u1", 24, far(0x6d15)).reshape(4, 6) & 1
    bits = np.unpackbits(tiles, axis=-1).reshape(4, 6, 8, 2, 8)
    index = bits[..., 0, :] + 2 * bits[..., 1, :] + 4 * second[..., None, None]
    return index.transpose(0, 2, 1, 3).reshape(32, 48), np.frombuffer(rom, "<u2", 8, far(0x6eda))


def portrait(name):
    if name not in D.names()[:D.COUNT]:
        index, colours = gb_portrait(name)
        return cut_out(index, colours, False)
    text = (HERE.parent / "data/graphics/mon_portraits.inc").read_text()
    files = re.findall(r"mon_portraits/(\w+)_portrait.4bpp", text)
    file = HERE.parent / "graphics/mon_portraits" / (files[D.names().index(name)] + "_portrait.4bpp")
    tiles = np.frombuffer(file.read_bytes(), "u1")
    colours = np.frombuffer(file.with_suffix(".gbapal").read_bytes(), "<u2")
    # As bridge/nx_frontend_bridge.c's NxFrontend_MonPortrait: 3 x 2 blocks of 2 x 2 tiles; colour 0 is clear.
    index = np.stack([tiles & 15, tiles >> 4], 1).reshape(2, 3, 2, 2, 8, 8).transpose(0, 2, 4, 1, 3, 5).reshape(32, 48)
    return cut_out(index, colours, index == 0)


def cut_out(index, colours, empty):
    rgb = np.stack([(colours[index] >> k & 31) * 255 // 31 for k in (0, 5, 10)], -1)
    # The white round the Pokémon is painted: what reaches it from the border.
    white = (rgb.min(-1) >= 246) | empty
    clear = np.zeros((34, 50), bool)
    clear[[0, -1]] = clear[:, [0, -1]] = True
    for _ in range(200):
        grown = clear.copy()
        grown[1:] |= clear[:-1]
        grown[:-1] |= clear[1:]
        grown[:, 1:] |= clear[:, :-1]
        grown[:, :-1] |= clear[:, 1:]
        grown[1:-1, 1:-1] &= white
        if (grown == clear).all():
            break
        clear = grown
    rgb = np.concatenate([rgb, ~clear[1:-1, 1:-1, None] * 255], -1)
    out = Image.fromarray(rgb.astype("u1"))
    return out


# ---------- the search ----------

def goal(name):
    a = np.array(portrait(name), "f4") / 255
    a[..., :3] *= a[..., 3:]
    return a


def halved(a):
    return a.reshape(*a.shape[:-3], a.shape[-3] // 2, 2, a.shape[-2] // 2, 2, a.shape[-1]).mean((-4, -2))


def soften(a):
    """A little blur, so that near misses count."""
    p = np.pad(a, ((0, 0), (1, 1), (1, 1), (0, 0)), "edge")
    p = (p[:, :-2] + 2 * p[:, 1:-1] + p[:, 2:]) / 4
    return (p[:, :, :-2] + 2 * p[:, :, 1:-1] + p[:, :, 2:]) / 4


def score(pictures, want):
    """How far each is from the portrait: outline, and colours after the best
    straight change of palette (the sprites' is not the models')."""
    got, want = soften(pictures), soften(want[None])[0]
    outline = ((got[..., 3] - want[..., 3]) ** 2).mean((1, 2))
    w = (got[..., 3] * want[..., 3]).reshape(len(got), -1)
    total = w.sum(1) + 1e-3
    solid = lambda a: (a[..., :3] / np.maximum(a[..., 3:], .05)).reshape(*a.shape[:-3], -1, 3)
    x, y = solid(got), np.broadcast_to(solid(want), (len(got), want.shape[0] * want.shape[1], 3))
    mx, my = (np.einsum("np,npc->nc", w, a) / total[:, None] for a in (x, y))
    x, y = x - mx[:, None], y - my[:, None]
    xx = np.einsum("np,npi,npj->nij", w, x, x, optimize=True) / total[:, None, None]
    xy = np.einsum("np,npi,npj->nij", w, x, y, optimize=True) / total[:, None, None]
    ridge = .05
    m = np.linalg.solve(xx + ridge * np.eye(3), xy + ridge * np.eye(3))
    left = (np.einsum("np,npi->n", w, (y - np.einsum("npi,nij->npj", x, m)) ** 2) / total
            + .5 * ((mx - my) ** 2).sum(1))
    spread = np.einsum("np,npi->n", w, y ** 2) / total
    cover = total / want[..., 3].sum()
    return outline * 4 + (left * np.minimum(cover, 1) + (spread + .05) * np.maximum(1 - cover, 0)) * 1.0


KEYS = ("yaw", "pitch", "roll", "zoom", "x", "y")


def as_view(row):
    return dict(zip(KEYS, map(float, row)))


def wide(stage, want, near):
    """Rough places to start from: the directions round the one given at many
    sizes, slid over the portrait at half its size."""
    views = [dict(yaw=near["yaw"] + yaw, pitch=near["pitch"] + pitch, roll=near["roll"] + roll, zoom=zoom, x=0, y=0)
             for yaw in (-.5, -.25, 0, .25, .5) for pitch in (-.5, -.25, 0, .25, .5)
             for roll in (-.4, -.2, 0, .2, .4) for zoom in 1.1 * 1.25 ** np.arange(8)]
    window = 3
    got = halved(stage.draw(views, 24 * window * 2, 16 * window * 2, window, False, 0))
    small = halved(want)
    grey = np.array([.3, .59, .11], "f4")
    def channels(a):
        alpha = a[..., 3]
        light = a[..., :3] @ grey
        mean = .5
        return np.stack([alpha * 2.2, (light - mean * alpha) * 1.2, (a[..., 0] - light) * 1.2, (a[..., 2] - light) * 1.2], 1)
    g, t = channels(got), channels(small[None])[0]
    size = (16 * window + 16, 24 * window + 24)
    f = np.fft.rfft2(g, size)
    cross = np.fft.irfft2((f * np.conj(np.fft.rfft2(t, size))).sum(1), size)
    box = np.fft.irfft2(np.fft.rfft2((g ** 2).sum(1), size) * np.conj(np.fft.rfft2(np.ones((16, 24)), size)), size)
    loss = (box - 2 * cross)[:, :16 * (window - 1) + 1, :24 * (window - 1) + 1]
    out = []
    flat = loss.reshape(len(views), -1)
    best = flat.argmin(1)
    order = np.argsort(flat[np.arange(len(views)), best])
    for k in order:
        v = views[k]
        row, column = divmod(int(best[k]), loss.shape[2])
        here = [v["yaw"], v["pitch"], v["roll"], v["zoom"], -(column + 12 - 12 * window) / 8, (row + 8 - 8 * window) / 8]
        # x, y: how far the picture's middle has to slide
        if all(abs(math.remainder(here[0] - o[0], 2 * math.pi)) + abs(here[1] - o[1]) + abs(here[2] - o[2]) > .3
               or abs(math.log(here[3] / o[3])) > .3 for o in out):
            out.append(here)
        if len(out) == 28:
            break
    return np.array(out)


def closer(stage, want, start, near, rounds=26, spread=1.0, random=np.random.default_rng(1)):
    """Each start walks downhill by trial; the best of all."""
    step = np.array([.28, .2, .16, .16, .16, .13]) * spread
    at = np.array(start, float)
    value = score(halved(stage.draw([as_view(r) for r in at], 96, 64, 1, True, 0)), want)
    for k in range(rounds):
        if k in (8, 14, 20):  # the poor ones out
            keep = np.argsort(value)[:max(2, len(at) // 3)]
            at, value = at[keep], value[keep]
        tries = max(8, 640 // len(at))
        noise = random.normal(size=(len(at), tries, 6)) * step * .87 ** k
        noise *= random.random((len(at), tries, 6)) < .6
        new = at[:, None] + noise
        new[..., 3] = at[:, None, 3] * np.exp(noise[..., 3])
        for at_key, key in enumerate(KEYS[:3]):  # not far from where it was told to look
            new[..., at_key] = np.clip(new[..., at_key], near[key] - .7, near[key] + .7)
        new[..., 3] = np.clip(new[..., 3], .7, 9)
        got = score(halved(stage.draw([as_view(r) for r in new.reshape(-1, 6)], 96, 64, 1, True, 0)), want).reshape(len(at), tries)
        # Great turns have to be worth it.
        pick = got.argmin(1)
        better = got[np.arange(len(at)), pick] < value
        at[better], value[better] = new[np.arange(len(at)), pick][better], got.min(1)[better]
    best = value.argmin()
    return at[best], float(value[best])


def write(name, card):
    CARDS.mkdir(exist_ok=True)
    lines = []
    for key, value in card.items():
        if isinstance(value, dict) and key in ("bends", "rig", "poses"):
            inner = ",\n".join("  %s: %s" % (json.dumps(k), json.dumps(v)) for k, v in value.items())
            lines.append("%s: {\n%s}" % (json.dumps(key), inner))
        elif isinstance(value, list) and len(json.dumps(value)) > 110:
            lines.append("%s: [\n%s]" % (json.dumps(key), ",\n".join("  " + json.dumps(v) for v in value)))
        else:
            lines.append("%s: %s" % (json.dumps(key), json.dumps(value)))
    (CARDS / (name + ".json")).write_text("{" + ",\n ".join(lines) + "}\n")


def fit(name, again=False):
    card = D.card(name)[1]
    stage.load(mesh(name, card))
    want = goal(name)
    near = card["view"]
    if again:
        at, value = closer(stage, want, [[near[k] for k in KEYS]] * 4, near, 22, .5)
    else:
        at, value = closer(stage, want, wide(stage, want, near), near)
    at[0] = math.remainder(at[0], 2 * math.pi)
    card["view"] = {k: round(float(v), 3) for k, v in zip(KEYS, at)}
    write(name, card)
    return value


def under(view, spots):
    """The model's points seen at these places of its picture."""
    rows, triangles, _, _, tall = stage.mesh
    points = np.array(rows, float)[:, :3]
    mvp, _ = matrices(view, tall)
    flat = np.c_[points, np.ones(len(points))] @ mvp.T
    flat = flat[:, :3] / flat[:, 3:]
    corners = np.array(triangles).reshape(-1, 3)
    a, b, c = (flat[corners[:, k]] for k in range(3))
    out = []
    for x, y in spots:
        q = np.array([x / 24 - 1, 1 - y / 16])
        area = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (c[:, 0] - a[:, 0]) * (b[:, 1] - a[:, 1])
        area = np.where(abs(area) < 1e-12, 1e-12, area)
        v = ((q[0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (c[:, 0] - a[:, 0]) * (q[1] - a[:, 1])) / area
        w = ((b[:, 0] - a[:, 0]) * (q[1] - a[:, 1]) - (q[0] - a[:, 0]) * (b[:, 1] - a[:, 1])) / area
        depth = a[:, 2] * (1 - v - w) + b[:, 2] * v + c[:, 2] * w
        depth[(v < 0) | (w < 0) | (v + w > 1)] = 9
        k = depth.argmin()
        if depth[k] == 9:
            sys.exit("nothing of the model at %g,%g" % (x, y))
        i, j, l = corners[k]
        out.append(points[i] * (1 - v[k] - w[k]) + points[j] * v[k] + points[l] * w[k])
    return np.array(out)


def pin(name, pairs):
    card = D.card(name)[1]
    stage.load(mesh(name, card))
    pairs = np.array([[[float(c) for c in q.split(",")] for q in p.split("=")] for p in pairs])
    points = under(card["view"], pairs[:, 0])
    first = np.array([card["view"][k] for k in KEYS])
    turns = len(pairs) > 2
    hold = np.array([4, 4, 4, .05, 0, 0]) if turns else np.array([1e3, 1e3, 1e3, 0, 0, 0])
    def miss(v):
        mvp, _ = matrices(as_view([*v[:3], math.exp(v[3]), *v[4:]]), stage.tall)
        q = np.c_[points, np.ones(len(points))] @ mvp.T
        at = np.c_[(q[:, 0] / q[:, 3] + 1) * 24, (1 - q[:, 1] / q[:, 3]) * 16]
        return np.r_[(at - pairs[:, 1]).ravel(), (v - start) * hold]
    start = np.array([*first[:3], math.log(first[3]), *first[4:]])
    v, damp = start.copy(), 1e-2
    for _ in range(200):
        r = miss(v)
        j = np.stack([(miss(v + 1e-5 * e) - r) / 1e-5 for e in np.eye(6)], 1)
        step = np.linalg.solve(j.T @ j + damp * np.eye(6), -j.T @ r)
        step *= min(1, .3 / max(1e-9, abs(step).max()))
        if (miss(v + step) ** 2).sum() < (r ** 2).sum():
            v, damp = v + step, damp / 2
        else:
            damp *= 4
    off = miss(v)[:2 * len(pairs)].reshape(-1, 2)
    card["view"] = {k: round(float(a), 3) for k, a in zip(KEYS, [*v[:3], math.exp(v[3]), *v[4:]])}
    write(name, card)
    print(name, json.dumps(card["view"]), "left over, in pixels:", [tuple(round(float(c), 1) for c in o) for o in off])


def through(points, corners, edges, size=250):
    """(edge, triangle) numbers of the edges that cross triangles."""
    a, b, c = (points[corners[:, k]] for k in range(3))
    low, high = np.minimum(np.minimum(a, b), c), np.maximum(np.maximum(a, b), c)
    e1, e2, out = b - a, c - a, []
    np.seterr(invalid="ignore")
    for at in range(0, len(edges), size):
        some = edges[at:at + size]
        p, q = points[some[:, 0]], points[some[:, 1]]
        near = ((np.minimum(p, q)[:, None] <= high) & (np.maximum(p, q)[:, None] >= low)).all(2)
        i, t = np.nonzero(near)
        way = q[i] - p[i]
        h = np.cross(way, e2[t])
        det = (e1[t] * h).sum(1)
        with np.errstate(divide="ignore", invalid="ignore"):
            s = p[i] - a[t]
            u = (s * h).sum(1) / det
            k = np.cross(s, e1[t])
            v = (way * k).sum(1) / det
            along = (e2[t] * k).sum(1) / det
        good = (abs(det) > 1e-12) & (u > 0) & (v > 0) & (u + v < 1) & (along > 0) & (along < 1)
        out.append(np.stack([i[good] + at, t[good]], 1))
    return np.concatenate(out) if out else np.zeros((0, 2), int)


def clash(name, apart=.09):
    """Crossings that the pose makes between places at least this far from
    each other in the standing model, and are in the frame."""
    card = D.card(name)[1]
    glb, config = D.source(name)
    stand = mesh(name, {k: v for k, v in D.merged(config, card).items() if k in ("grids", "split", "extra", "hide", "cut", "loose")})
    posed = mesh(name, card)
    if len(stand[0]) != len(posed[0]):
        print("%-11s not comparable: the pose has other vertices" % name)
        return
    rest, now = (np.array(m[0], float)[:, :3] for m in (stand, posed))
    corners = np.array(posed[1]).reshape(-1, 3)
    edges = np.unique(np.sort(np.concatenate([corners[:, [0, 1]], corners[:, [1, 2]], corners[:, [2, 0]]]), 1), axis=0)
    hits = through(now, corners, edges)
    far = np.linalg.norm(rest[edges[hits[:, 0]]].mean(1) - rest[corners[hits[:, 1]]].mean(1), axis=1) > apart
    hits = hits[far]
    old = {tuple(h) for h in through(rest, corners, edges).tolist()}
    hits = np.array([h for h in hits.tolist() if tuple(h) not in old], int).reshape(-1, 2)
    if len(hits):
        mvp, _ = matrices(card["view"], posed[4])
        q = np.c_[now[corners[hits[:, 1]]].mean(1), np.ones(len(hits))] @ mvp.T
        at = np.c_[(q[:, 0] / q[:, 3] + 1) * 24, (1 - q[:, 1] / q[:, 3]) * 16]
        inside = (at[:, 0] > -2) & (at[:, 0] < 50) & (at[:, 1] > -2) & (at[:, 1] < 34)
        hits, at = hits[inside], at[inside]
    spots = []
    for xy, (e, t) in zip(at if len(hits) else [], hits):
        for spot in spots:
            if abs(spot[0] - xy).max() < 4:
                spot[1] += 1
                break
        else:
            spots.append([xy, 1, rest[edges[e]].mean(0), rest[corners[t]].mean(0)])
    spots.sort(key=lambda s: -s[1])
    print("%-11s %s" % (name, "clear" if not spots else "%d crossings" % sum(s[1] for s in spots)))
    for xy, n, one, two in spots[:8]:
        print("    %3d at %2.0f,%2.0f of the picture: what stands at %s with what stands at %s"
              % (n, *xy, one.round(2).tolist(), two.round(2).tolist()))


# ---------- the pictures to look at ----------

def over(picture):
    rgb = picture[..., :3] + 1 - picture[..., 3:]  # white, as the portraits
    return Image.fromarray((rgb * 255 + .5).astype("u1"))


def row(name, k=8, parts=3):
    card = D.card(name)[1]
    stage.load(mesh(name, card))
    w, h = 48 * k, 32 * k
    ref = Image.new("RGB", (48, 32), "white")
    face = portrait(name)
    ref.paste(face, (0, 0), face)
    view = card.get("view", dict(yaw=-.5, pitch=.2, roll=0, zoom=1.5, x=0, y=0))
    got = over(stage.draw([view], w, h)[0])
    out = Image.new("RGB", (w * parts + 6 * (parts - 1), h), "white")
    out.paste(ref.resize((w, h), Image.NEAREST), (0, 0))
    out.paste(got, (w + 6, 0))
    if parts > 2:
        out.paste(Image.blend(ref.resize((w, h), Image.BICUBIC), got, .5), (2 * w + 12, 0))
    return out


def show(out, names, across=3, k=6, parts=2):
    cells = [row(n, k, parts) for n in names]
    w, h = cells[0].size
    sheet = Image.new("RGB", ((w + 14) * across, (h + 20) * -(-len(cells) // across)), "white")
    pen = ImageDraw.Draw(sheet)
    for i, (cell, name) in enumerate(zip(cells, names)):
        x, y = i % across * (w + 14), i // across * (h + 20)
        pen.text((x + 2, y + 2), name, fill="red")
        sheet.paste(cell, (x, y + 16))
    sheet.save(out)


def look(out, name):
    top = row(name, 14, 2)
    S = top.width // 3
    card = D.card(name)[1]
    cells = []
    views = [dict(yaw=yaw, pitch=pitch, roll=0, zoom=1.35, x=0, y=0) for yaw, pitch in ((0, 0), (math.pi / 2, 0), (0, 1.5707))]
    got = stage.draw(views, S, int(S / ASPECT))
    sheet = Image.new("RGB", (top.width, top.height + 20 + int(S / ASPECT)), "white")
    sheet.paste(top, (0, 0))
    pen = ImageDraw.Draw(sheet)
    for left in (0, 48 * 14 + 6):
        for x in range(0, 48, 4):
            pen.line((left + x * 14, 0, left + x * 14, 14 if x % 8 else top.height), fill="#f0a" if x % 8 == 0 else "#888")
            if x % 8 == 0:
                pen.text((left + x * 14 + 3, 1), str(x), fill="#f0a")
        for y in range(0, 32, 4):
            pen.line((left, y * 14, left + (14 if y % 8 else 48 * 14), y * 14), fill="#f0a" if y % 8 == 0 else "#888")
            if y % 8 == 0:
                pen.text((left + 3, y * 14 + 1), str(y), fill="#f0a")
    for i, (g, word) in enumerate(zip(got, ("front", "its left side (+x)", "from above"))):
        sheet.paste(over(g), (i * S, top.height + 20))
        pen.text((i * S + 4, top.height + 5), word, fill="red")
    sheet.save(out)


def bones(name):
    glb, config = D.source(name)
    card = D.card(name)[1]
    model = D.read(glb, D.merged(config, card))
    rest, _, _ = model.rest()
    print("##", name, glb.relative_to(HERE))
    print("dex:", json.dumps({k: v for k, v in config.items() if k != "rig"})[:1500])
    print("card:", json.dumps({k: v for k, v in card.items() if k != "rig"})[:3000])
    for i, part in enumerate(rest):
        used = [part[j] for j in set(model.parts[i][1])]
        if used:
            box = [[round(f(p[k] for p in used), 2) for k in range(3)] for f in (min, max)]
            print("part %d: %d triangles, %d pieces, box %s" % (i, len(model.parts[i][1]) // 3, len(model.islands(i)), box))
    if model.rigged:
        import catch_models as C
        nodes, world = model.doc["nodes"], {}
        joints = set(model.doc["skins"][0]["joints"])
        def visit(i, parent):
            world[i] = C.multiply(parent, C.node_matrix(nodes[i]))
            for child in nodes[i].get("children", []):
                visit(child, world[i])
        for root in model.doc["scenes"][model.doc.get("scene", 0)]["nodes"]:
            visit(root, (1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1))
        _, centre, size = model.rest()
        def tell(i, deep):
            if i in joints:
                at = [round((world[i][12 + k] - centre[k]) / size, 2) for k in range(3)]
                print("  " * deep + C.joint_name(nodes[i].get("name", "")), at)
            for child in nodes[i].get("children", []):
                tell(child, deep + (i in joints))
        for root in model.doc["scenes"][model.doc.get("scene", 0)]["nodes"]:
            tell(root, 1)
    else:
        print("no skeleton")
    for n, bone in model.rig.items():
        print("rig", n, json.dumps({k: v for k, v in bone.items() if k in ("at", "to", "parent")}))


if __name__ == "__main__":
    what, rest = sys.argv[1], sys.argv[2:]
    sys.argv = [sys.argv[0], str(HERE / "build/host/read_model")]  # ruby_models.decode runs the last argument
    stage = Stage() if what != "bones" else None
    if what in ("fit", "tune"):
        for name in rest:
            print("%-11s %.4f %s" % (name, fit(name, what == "tune"), json.dumps(D.card(name)[1]["view"])), flush=True)
    elif what == "clash":
        for name in rest:
            clash(name)
    elif what == "pin":
        pin(rest[0], rest[1:])
    elif what == "show":
        show(rest[0], rest[1:])
    elif what == "look":
        look(*rest)
    elif what == "bones":
        bones(*rest)
    else:
        sys.exit(__doc__)
