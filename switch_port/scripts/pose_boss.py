"""Pose a bonus board Pokémon's 3D model by hand against its sprite's frames.

    pose_boss.py info NAME                         parts, loose pieces (islands) and bones, in rest units
    pose_boss.py bones NAME OUT.png                the unposed model with its bones, front and side
    pose_boss.py sprites NAME OUT.png              every frame of the sprite
    pose_boss.py show NAME OUT.png [FRAMES] [SIDES]  each frame: the sprite | the model at the same place and
                                                   scale; with SIDES (front,side,above) also those views
    pose_boss.py between NAME OUT.png A B [A B..]  the way from frame A to frame B, in five steps
    pose_boss.py pick NAME FRAME X Y [X Y ...]     what is at that pixel of show's model panel
    pose_boss.py sheet NAME PART OUT.png           a part's texture, UVs numbered, and its wireframe
    pose_boss.py game NAME OUT.png [FIRST STEP LAST [DEBUG]]   from the game itself: 3D over GBA
    pose_boss.py game egg_NAME OUT.png [ruby|sapphire]   a hatchling's way over its board, a close-up of
                                                   each sprite frame with the sprite under it

FRAMES: "0-4,7" (every frame of the JSON, one of each kind, when left out).
Run from switch_port after a host build. "game" links a private copy of the
game with this Pokémon's JSON, so several can run at once. The JSON's keys are
in boss_models.py and catch_models.py.
"""
import json
import math
import os
from pathlib import Path
import re
import shutil
import sys
import tempfile

import numpy as np
from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HERE / "scripts"))
ARGS = sys.argv[1:]
import pose_catch as P  # noqa: E402
import boss_models as B  # noqa: E402
import boss_sprites as S  # noqa: E402
C = P.C
BOARD = dict(duskull="dusclops", sealeo="spheal", whiscash="spheal", pelipper="spheal")
BACK = (120, 150, 120)


def source(name, kind):
    folder, name = ("egg", name[4:]) if name.startswith("egg_") else ("boss", name)
    return HERE / f"assets/{folder}/{name}.{kind}"


def load(name):
    return json.loads(source(name, "json").read_text())


def glb(name):
    return source(name, "glb")


P.load, P.glb = load, glb  # info and sheet, as for the wild encounters


def span(text):
    out = []
    for piece in text.split(","):
        first, _, last = piece.partition("-")
        out += range(int(first), int(last or first) + 1)
    return out


def points(made, frame, t=None, other=None):
    """The model's vertices as a frame shows them, about its origin on the
    ground: positions, normals, uv. With other, t of the way there."""
    def rows(f):
        return np.array(made["rows"][made["names"].index(f["pose"])])
    v, f = rows(frame), dict(frame)
    if other is not None:
        w = rows(other)
        # As in PoseBoss, the tail has intermediate shapes. The stance
        # still moves between the two sprite frames over the whole interval.
        blend = t
        for first, last, start in ((24, 25, 63), (28, 29, 67)):
            frames = made["frames"]
            if start not in frames or frames[start]["pose"] != "unroll1" + ("R" if first == 28 else ""):
                continue
            if (frame, other) in ((frames[first], frames[last]), (frames[last], frames[first])):
                keys = [first, *range(start, start + 4), last]
                if frame == frames[last]:
                    keys.reverse()
                segment = min(4, int(t * 5))
                v, w = (rows(frames[k]) for k in keys[segment:segment + 2])
                blend = t * 5 - segment
        v = np.concatenate([v[:, :3] + (w[:, :3] - v[:, :3]) * blend, w[:, 3:5],
                            v[:, 5:] + (w[:, 5:] - v[:, 5:]) * blend], 1)
        for k in (*B.STAND, "ground"):
            a, b = f[k], other[k]
            if k in ("yaw", "tilt", "roll"):
                a = b + math.remainder(a - b, 2 * math.pi)
            f[k] = a + (b - a) * t
    def turn(p, size, flat, middle):
        x, y, z = p.T
        c, s = math.cos(f["yaw"]), math.sin(f["yaw"])
        x, z = x * c + z * s, z * c - x * s
        y = y * flat
        c, s = math.cos(f["tilt"]), math.sin(f["tilt"])
        y, z = y * c + z * s, z * c - y * s
        c, s = math.cos(f["roll"]), math.sin(f["roll"])
        x, y = x * c - (y - middle) * s, middle + x * s + (y - middle) * c
        return np.stack([x, y, z], 1) * size
    place = turn(v[:, :3], f["scale"], f["flat"], made["middle"]) + (f["slide"], f["lift"] + f["ground"], f["ahead"])
    return place, turn(v[:, 5:], 1, 1, 0), v[:, 3:5]


def draw(made, posed, size, origin, zoom, how="game"):
    """A software render: the picture and, per pixel, its triangle."""
    v, n, uv = posed
    c, s = math.cos(C.PITCH), math.sin(C.PITCH)
    x, y, z = v.T
    if how == "game":
        # On the GBA's screen the ground goes down one pixel per pixel.
        sx, sy, depth = x, y * c - z * s, z * c + y * s
    elif how == "front":
        sx, sy, depth = x, y, z
    elif how == "side":
        sx, sy, depth = -z, y, x
    else:
        sx, sy, depth = x, -z, y
    width, height = size
    px, py = (origin[0] + sx) * zoom, (origin[1] - sy) * zoom
    tri = np.array(made["triangles"]).reshape(-1, 3)
    atlas = np.clip(np.asarray(made["atlas"], np.float32) * made["tint"], 0, 255)
    h, w = atlas.shape[:2]
    light = np.array([-.35, .75, .56])
    shade = .62 + .42 * np.clip(n @ light / np.maximum(np.linalg.norm(n, axis=1), 1e-6), 0, 1)
    out = np.full((height, width, 3), BACK, np.float32)
    zbuf, ids = np.full((height, width), -1e9), np.full((height, width), -1)
    corners_x, corners_y = px[tri], py[tri]
    boxes = np.stack([corners_x.min(1), corners_x.max(1), corners_y.min(1), corners_y.max(1)], 1)
    for k, (a, b, d) in enumerate(tri):
        x0, x1 = max(0, int(boxes[k, 0])), min(width - 1, int(boxes[k, 1]) + 1)
        y0, y1 = max(0, int(boxes[k, 2])), min(height - 1, int(boxes[k, 3]) + 1)
        area = (px[b] - px[a]) * (py[d] - py[a]) - (px[d] - px[a]) * (py[b] - py[a])
        if x1 < x0 or y1 < y0 or abs(area) < 1e-9:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
        wb = ((gx - px[a]) * (py[d] - py[a]) - (px[d] - px[a]) * (gy - py[a])) / area
        wd = ((px[b] - px[a]) * (gy - py[a]) - (gx - px[a]) * (py[b] - py[a])) / area
        wa = 1 - wb - wd
        deep = wa * depth[a] + wb * depth[b] + wd * depth[d]
        window = (slice(y0, y1 + 1), slice(x0, x1 + 1))
        hit = (wa >= -1e-6) & (wb >= -1e-6) & (wd >= -1e-6) & (deep > zbuf[window])
        if not hit.any():
            continue
        u = wa * uv[a, 0] + wb * uv[b, 0] + wd * uv[d, 0]
        t = 1 - (wa * uv[a, 1] + wb * uv[b, 1] + wd * uv[d, 1])
        texel = atlas[np.clip((t * h).astype(int), 0, h - 1), np.clip((u * w).astype(int), 0, w - 1)]
        out[window][hit] = np.clip(texel * (wa * shade[a] + wb * shade[b] + wd * shade[d])[..., None], 0, 255)[hit]
        zbuf[window][hit] = deep[hit]
        ids[window][hit] = k
    inside = ids >= 0
    edge = np.zeros_like(inside)
    edge[1:] |= inside[1:] != inside[:-1]
    edge[:, 1:] |= inside[:, 1:] != inside[:, :-1]
    edge[1:] |= (np.abs(zbuf[1:] - zbuf[:-1]) > 4) & inside[1:]
    edge[:, 1:] |= (np.abs(zbuf[:, 1:] - zbuf[:, :-1]) > 4) & inside[:, 1:]
    out[edge] = 25
    return Image.fromarray(out.astype(np.uint8)), ids


def made_of(name):
    config = load(name)
    made = B.build(name, glb(name), config)
    made["tint"] = config.get("tint", [1, 1, 1])
    made["anchor"] = config["anchor"]
    return made


def zoom_for(size):
    return max(2, min(8, 420 // max(size)))


def panel(made, pictures, k, how="game", zoom=None, frame=None, t=None, other=None):
    """The model where the sprite's picture k has it."""
    image, anchor = pictures[k]
    zoom = zoom or zoom_for(image.size)
    origin = (anchor[0] + made["anchor"][0], anchor[1] + made["anchor"][1])
    if how != "game":
        origin = (image.width / 2, image.height * .75)
    posed = points(made, frame or made["frames"][k], t, other)
    return draw(made, posed, (image.width * zoom, image.height * zoom), origin, zoom, how)


def sprite(pictures, k, zoom=None):
    image, _ = pictures[k]
    zoom = zoom or zoom_for(image.size)
    out = Image.new("RGB", (image.width * zoom, image.height * zoom), BACK)
    big = image.resize(out.size, Image.NEAREST)
    out.paste(big, (0, 0), big)
    return out


def grid(cells, across):
    w, h = max(c.width for c in cells), max(c.height for c in cells)
    out = Image.new("RGB", (w * min(across, len(cells)) , h * -(-len(cells) // across)), "white")
    for i, c in enumerate(cells):
        out.paste(c, (i % across * w, i // across * h))
    return out


def row(images, text):
    out = Image.new("RGB", (sum(i.width for i in images) + 6, images[0].height + 6), "white")
    x = 0
    for i in images:
        out.paste(i, (x, 0))
        x += i.width
    ImageDraw.Draw(out).text((4, 2), text, fill="yellow", stroke_width=1, stroke_fill="black")
    return out


def show(name, out, which=None, sides=""):
    made, pictures = made_of(name), S.frames(name)
    if which is None:
        seen, which = set(), []
        for k in sorted(pictures):
            key = json.dumps(made["frames"].get(k))
            if k in made["frames"] and key not in seen:
                seen.add(key)
                which.append(k)
    cells = []
    for k in which:
        if k not in made["frames"] or k not in pictures:
            continue
        images = [sprite(pictures, k), panel(made, pictures, k)[0]]
        images += [panel(made, pictures, k, how)[0] for how in sides.split(",") if how]
        cells.append(row(images, f"{k} {made['frames'][k]['pose']}"))
    sheet = grid(cells, max(1, 1900 // cells[0].width))
    sheet.save(out)
    print(out, sheet.size, "%d triangles" % (len(made["triangles"]) // 3))


def between(name, out, pairs):
    made, pictures = made_of(name), S.frames(name)
    cells = []
    for a, b in zip(pairs[::2], pairs[1::2]):
        fa, fb = made["frames"][a], made["frames"][b]
        images = [panel(made, pictures, a, frame=fa, t=t, other=fb, zoom=3)[0] for t in (0, .25, .5, .75, 1)]
        cells.append(row(images, f"{a} -> {b}"))
    grid(cells, 1).save(out)


def bones(name, out):
    config = load(name)
    bare = {k: v for k, v in config.items() if k not in ("poses", "frames", "ref", "size")}
    bare |= {"poses": {"rest": {}}, "frames": {"0": "rest"}, "tall": 45}
    made = B.build(name, glb(name), bare)
    made["tint"] = [1, 1, 1]
    model = made["model"]
    for bone, parts in model.rig.items():
        print(bone, "moves", sum(1 for share in model.shares.values() if any(n == bone for n, _ in share)), "vertices")
    rest, _, _ = model.rest()
    flat = np.array([p for part in rest for p in part])
    frame = made["frames"][0]
    posed = points(made, frame)
    both = []
    for how, axis, sign in (("front", 0, 1), ("side", 2, -1)):
        zoom, size = 11, (90, 80)
        picture, _ = draw(made, posed, (size[0] * zoom, size[1] * zoom), (45, 70), zoom, how)
        fx = np.polyfit(flat[:, axis], (45 + sign * posed[0][:, axis]) * zoom, 1)
        fy = np.polyfit(flat[:, 1], (70 - posed[0][:, 1]) * zoom, 1)
        pen = ImageDraw.Draw(picture)
        own = [(name, 1, bone["at"], 0, 0) for name, bone in model.rig.items()]
        for bone, share, at, _, _ in own + (P.bones(model) if model.rigged else []):
            if share >= .008:
                x, y = np.polyval(fx, at[axis]), np.polyval(fy, at[1])
                pen.ellipse((x - 3, y - 3, x + 3, y + 3), fill="red")
                pen.text((x + 4, y - 5), C.joint_name(bone), fill=(0, 0, 160))
        both.append(picture)
    grid(both, 2).save(out)


def pick(name, k, spots):
    made, pictures = made_of(name), S.frames(name)
    _, ids = panel(made, pictures, k)
    model = made["model"]
    rest, _, _ = model.rest()
    starts = np.cumsum([0] + [len(p[0]) for p in model.parts])
    names = [model.doc["nodes"][j].get("name", "") for j in model.doc["skins"][0]["joints"]] if model.rigged else []
    for x, y in zip(spots[::2], spots[1::2]):
        hit = ids[int(y), int(x)]
        if hit < 0:
            print(x, y, "background")
            continue
        i = made["triangles"][3 * hit]
        part = int(np.searchsorted(starts, i, "right") - 1)
        v = i - starts[part]
        island = next(j for j, piece in enumerate(model.islands(part)) if v in piece)
        line = "%s %s: part %d island %d, rest (%.2f, %.2f, %.2f), uv (%.3f, %.3f)" % (
            x, y, part, island, *rest[part][v], *model.parts[part][0][v][1])
        skins = model.parts[part][2][v] if model.parts[part][3] is None else ()
        if skins:
            line += ", bones " + ", ".join("%s %.2f" % (names[int(j)], w) for j, w in zip(skins[:4], skins[4:]) if w > .05)
        print(line)


TRACE = """
#include <stdio.h>
#include <stdlib.h>
#include "nx_table.h"
unsigned NxPlatform_FrameCount(void);
void __real_NxVideo_SetBoardFrame(const void *frame, const NxTableState *table);
void __wrap_NxVideo_SetBoardFrame(const void *frame, const NxTableState *table)
{
    static FILE *out;
    if (out == NULL)
        out = fopen(getenv("EGG_TRACE"), "w");
    if (table != NULL && table->bossCount)
    {
        const NxTableBoss *boss = &table->bosses[table->bossCount - 1];
        fprintf(out, "%u %u %g %g %g %u %g %g\\n", NxPlatform_FrameCount(), boss->frame, boss->x, boss->y, boss->z,
                boss->support, boss->raised, boss->taken);
        fflush(out);
    }
    __real_NxVideo_SetBoardFrame(frame, table);
}
"""
# Where the hatchling at (x, y)/100 shows on a 1080x1920 screen: over 1, x, y, xy, yy.
WALK = {("ruby", 0): ((125, 396, -76, 26, 11), (187, 82, 116, -40, 55)),
        ("sapphire", 0): ((89, 215, 49, 106, -37), (-223, 161, 366, -65, 16)),
        ("sapphire", 3): ((268, 354, -327, 91, 61), (1218, -464, -393, 171, 103))}  # down the tube
START = {"ruby": "720 START\n724 -\n820 A\n824 -\n1250 A\n1254 -\n1400 A\n1404 -\n1550 A\n1554 -\n1800 ZR\n1870 -\n"
                 + "".join(f"{f} {'ZR' if f // 25 % 2 else 'ZL'}\n{f + 8} -\n" for f in range(1960, 2400, 25)) + "2400 ZR\n2470 -\n",
         "sapphire": "720 START\n724 -\n820 A\n824 -\n1250 A\n1254 -\n1390 RIGHT\n1393 -\n1470 A\n1474 -\n1550 A\n1554 -\n"
                     "1620 A\n1624 -\n1800 ZR\n1870 -\n2100 A\n2104 -\n2200 ZR\n2280 -\n2400 A\n2480 -\n"}


def linked(name, work, more=""):
    """A private copy of the game with this Pokémon's JSON, in work."""
    (work / "m.bin").write_bytes(B.bake(name, glb(name), load(name)))
    P.private_game(work, f"boss/{name}={work / 'm.bin'}")
    if more:
        link_more(work, more)
    (work / "settings.txt").write_text("pokemon_3d 1\n")


def link_more(work, more):
    """The game in work linked again with more in it."""
    (work / "pinballnx").unlink()
    lines = P.run(["make", "-n", "PLATFORM=host", "-W", "src/nx_platform.c", "build/host/pinballnx"], cwd=HERE).splitlines()
    link = next(l for l in lines if " -o build/host/pinballnx " in l + " ")
    link = re.sub(r"-o build/host/pinballnx(?=\s|$)", more + " -o " + str(work / "pinballnx"), link)
    P.run(link, shell=True, cwd=HERE)


def species(name):
    text = (HERE.parent / "include/constants/species.h").read_text()
    return int(re.search(r"#define SPECIES_%s\s+(\d+)" % name.upper(), text)[1])


def egg_game(name, out, board=None):
    """The game twice: where the hatchling is at each moment, then close-ups."""
    board = board or ("sapphire" if name[4:] in "lotad surskit azurill gulpin igglybuff chinchou".split() else "ruby")
    hits = (4300, 4390)
    debug = {"ruby": "2235:hatchid%d,2420:ballhold", "sapphire": "1900:hatchid%d,2180:ballhold"}[board] % species(name[4:])
    debug += "".join(f",{f}:egghit" for f in hits)
    work, pictures = Path(tempfile.mkdtemp(dir=HERE / "build")), S.frames(name)
    try:
        (work / "t.c").write_text(TRACE)
        P.run(["gcc", "-Iinclude", "-fno-pie", "-c", str(work / "t.c"), "-o", str(work / "t.o")], cwd=HERE)
        linked(name, work, f"{work}/t.o -Wl,--wrap=NxVideo_SetBoardFrame")
        (work / "input_script.txt").write_text(START[board])
        zoom, last = 2, hits[1] + 260
        env = dict(os.environ, PINBALL_DEBUG=debug, PINBALL_DATA_DIR=str(work), PINBALL_HEADLESS="1",
                   PINBALL_EXIT_FRAME=str(last + 3), EGG_TRACE=str(work / "trace"))
        P.run([str(work / "pinballnx")], env=dict(env, PINBALL_SIZE="270x480"), cwd=HERE)
        way = {int(l[0]): [int(l[1]), *map(float, l[2:])] for l in map(str.split, (work / "trace").read_text().splitlines())}
        wanted, ticks = [], sorted(way)
        def held(t):  # how long this frame has been shown
            n = 0
            while t - n - 1 in way and way[t - n - 1][0] == way[t][0]:
                n += 1
            return n
        cry = [t for t in ticks if way[t][0] == 1 and way[t][4] == 6]
        rest = [t for t in ticks if way[t][0] == 0 and way[t][4] == 6]
        wanted += cry[::max(1, len(cry) // 4)][:4] + rest[len(rest) // 3:][:1]
        leap = [t for t in ticks if way[t][4] == 6 and way[t][0] > 1]
        wanted += leap[4::max(1, len(leap) // 4)][:4]
        walk = [t for t in ticks if way[t][4] != 6 and way[t][6] == 0 and t < hits[0] and held(t) >= 6]
        wanted += [t for t in ticks if way[t][4] == 3][10::60][:2]
        for k in range(2, 14):
            wanted += [t for t in walk if way[t][0] == k][-1:]
        wanted += [t for t in ticks if t >= hits[0] and way[t][0] == 14][2::10][:3]
        taken = [t for t in ticks if way[t][6] > 0]
        wanted += [hits[1] + 60] * (hits[1] + 60 in way) + taken[::max(1, len(taken) // 4)][:4]
        (work / "dump_frames.txt").write_text("".join(f"{f}\n" for f in sorted(set(wanted))))
        P.run([str(work / "pinballnx")], env=dict(env, PINBALL_SIZE=f"{1080 * zoom}x{1920 * zoom}"), cwd=HERE)
        cells = []
        for t in wanted:
            k, x, y, z, support, raised, _ = way[t]
            if support == 6:
                at = (362 - 104 * (1 - raised), 300 + 120 * (1 - raised)) if board == "ruby" else (887, 75)
                at = (at[0], max(75, at[1] - 2.6 * z))
            else:
                over = (1, x / 100, y / 100, x * y / 10000, y * y / 10000)
                at = [sum(a * b for a, b in zip(over, row)) for row in WALK[board, int(support)]]
            x0, y0 = min(max(0, at[0] - 75), 930) * zoom, max(0, at[1] - 75) * zoom
            shot = Image.open(work / f"screen_{t:05d}.bmp").convert("RGB").crop((x0, y0, x0 + 150 * zoom, y0 + 150 * zoom))
            cell = Image.new("RGB", (262, 432), "white")
            cell.paste(shot.resize((260, 260), Image.LANCZOS), (0, 0))
            image, _ = pictures[k]
            small = image.crop(image.getbbox())
            small = small.resize((small.width * 7, small.height * 7), Image.NEAREST)
            cell.paste(small, (130 - small.width // 2, 430 - small.height), small)
            cells.append(P.label(cell, f"{t}: {k}"))
        grid(cells, 7).save(out)
    finally:
        shutil.rmtree(work)


def game(name, out, first=2400, step=40, last=3600, debug=None):
    work = Path(tempfile.mkdtemp(dir=HERE / "build"))
    try:
        linked(name, work)
        flip = ""
        for f in range(2000, last, 50):
            flip += f"{f} {'ZR' if f // 50 % 2 else 'ZL'}\n{f + 8} -\n"
        (work / "input_script.txt").write_text("720 START\n724 -\n820 A\n824 -\n1250 A\n1254 -\n1400 A\n1404 -\n1550 A\n1554 -\n" + flip)
        frames = list(range(first, last + 1, step))
        (work / "dump_frames.txt").write_text("".join(f"{f}\n" for f in frames))
        env = dict(os.environ, PINBALL_DEBUG=f"1900:{BOARD.get(name, name)}" + (f",{debug}" if debug else ""),
                   PINBALL_SIZE="1080x1920", PINBALL_DATA_DIR=str(work), PINBALL_HEADLESS="1", PINBALL_EXIT_FRAME=str(last + 3))
        P.run([str(work / "pinballnx")], env=env, cwd=HERE)
        cells = []
        for f in frames:
            a = Image.open(work / f"screen_{f:05d}.bmp").convert("RGB").resize((360, 640), Image.LANCZOS).crop((0, 100, 360, 560))
            b = Image.open(work / f"frame_{f:05d}.bmp").convert("RGB").resize((360, 240), Image.NEAREST)
            cell = Image.new("RGB", (360, 704), "white")
            cell.paste(a, (0, 0))
            cell.paste(b, (0, 460))
            cells.append(P.label(cell, str(f)))
        grid(cells, 6).save(out)
    finally:
        shutil.rmtree(work)


if __name__ == "__main__":
    what, name, rest = (*ARGS[:2], ARGS[2:]) if len(ARGS) > 1 else (None, None, ())
    if what == "info":
        P.info(name)
    elif what == "bones":
        bones(name, rest[0])
    elif what == "sprites":
        pictures = S.frames(name)
        cells = [row([sprite(pictures, k)], str(k)) for k in sorted(pictures)]
        grid(cells, max(1, 1900 // cells[0].width)).save(rest[0])
    elif what == "show":
        show(name, rest[0], span(rest[1]) if len(rest) > 1 and rest[1] != "all" else None, rest[2] if len(rest) > 2 else "")
    elif what == "between":
        between(name, rest[0], [int(v) for v in rest[1:]])
    elif what == "pick":
        pick(name, int(rest[0]), [float(v) for v in rest[1:]])
    elif what == "sheet":
        P.sheet(name, int(rest[0]), rest[1])
    elif what == "game" and name.startswith("egg_"):
        egg_game(name, *rest[:2])
    elif what == "game":
        game(name, rest[0], *map(int, rest[1:4]), *rest[4:5])
    else:
        sys.exit(__doc__)
