"""Pose a wild encounter's 3D model by hand against its catch sprite.

    pose_catch.py info NAME                    parts, loose pieces (islands) and bones, in rest units
    pose_catch.py show NAME OUT.png [--bones]  sprite | model at rest, sprite | model hit, then the model
                                               from the front, its right side and above (rest)
    pose_catch.py pick NAME rest|hit X Y ...   what is at that pixel of show's model panel
    pose_catch.py sheet NAME PART OUT.png      a part's texture, UVs numbered, and its wireframe
    pose_catch.py game NAME OUT.png [BOARD]    the same four panels from the game itself

Run from switch_port after a host build (build/host/read_model). "game" links
a private copy of the game with this species' JSON, so several can run at once.
Rest units: the unposed model is 1 high, x and z centred, y up from the ground,
+z its front; image right is +x while yaw is 0.
"""
import json
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

import numpy as np
from PIL import Image, ImageDraw

HERE = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(HERE / "scripts"))
ARGS, sys.argv = sys.argv[1:], [sys.argv[0], "", "", "", str(HERE / "build/host/read_model")]
import catch_models as C  # noqa: E402

CELL = 476  # a panel's side: 60 board pixels, as the game's crops
ZOOM = CELL / 60


def load(name):
    path = HERE / f"assets/catch/{name}.json"
    return json.loads(path.read_text()) if path.exists() else {}


def glb(name):
    return HERE / f"assets/catch/{name}.glb"


def view(made, rows, how="game"):
    """A software render of the baked model: the picture and, per pixel, its triangle."""
    v = np.array([r[:3] for r in rows])
    n = np.array([r[5:8] for r in rows])
    uv = np.array([r[3:5] for r in rows])
    c, s = math.cos(C.PITCH), math.sin(C.PITCH)
    if how == "game":
        sx, sy, depth = v[:, 0], v[:, 1] * c - v[:, 2] * s, v[:, 2] * c + v[:, 1] * s
    elif how == "front":
        sx, sy, depth = v[:, 0], v[:, 1], v[:, 2]
    elif how == "side":  # from the model's image-right side: its front is at the left
        sx, sy, depth = -v[:, 2], v[:, 1], v[:, 0]
    else:  # above, the front downwards
        sx, sy, depth = v[:, 0], -v[:, 2], v[:, 1]
    tri = np.array(made["triangles"]).reshape(-1, 3)
    ref = sy[tri].min() if how == "game" else (sy[tri].min() + sy[tri].max()) / 2
    px = CELL / 2 + sx * ZOOM
    py = CELL - (60 - 54) * ZOOM - (sy - ref) * ZOOM if how == "game" else CELL / 2 - (sy - ref) * ZOOM
    atlas = np.clip(np.asarray(made["atlas"], np.float32) * made["tint"], 0, 255)
    h, w = atlas.shape[:2]
    light = np.array([-.35, .75, .56])
    shade = .62 + .42 * np.clip(n @ light, 0, 1)
    out = np.full((CELL, CELL, 3), 150, np.float32)
    zbuf = np.full((CELL, CELL), -1e9)
    ids = np.full((CELL, CELL), -1)
    for k, (a, b, d) in enumerate(tri):
        x0, x1 = max(0, int(min(px[a], px[b], px[d]))), min(CELL - 1, int(max(px[a], px[b], px[d])) + 1)
        y0, y1 = max(0, int(min(py[a], py[b], py[d]))), min(CELL - 1, int(max(py[a], py[b], py[d])) + 1)
        area = (px[b] - px[a]) * (py[d] - py[a]) - (px[d] - px[a]) * (py[b] - py[a])
        if x1 < x0 or y1 < y0 or abs(area) < 1e-9:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
        wb = ((gx - px[a]) * (py[d] - py[a]) - (px[d] - px[a]) * (gy - py[a])) / area
        wd = ((px[b] - px[a]) * (gy - py[a]) - (gx - px[a]) * (py[b] - py[a])) / area
        wa = 1 - wb - wd
        z = wa * depth[a] + wb * depth[b] + wd * depth[d]
        hit = (wa >= -1e-6) & (wb >= -1e-6) & (wd >= -1e-6) & (z > zbuf[y0:y1 + 1, x0:x1 + 1])
        if not hit.any():
            continue
        u = wa * uv[a, 0] + wb * uv[b, 0] + wd * uv[d, 0]
        t = 1 - (wa * uv[a, 1] + wb * uv[b, 1] + wd * uv[d, 1])
        texel = atlas[np.clip((t * h).astype(int), 0, h - 1), np.clip((u * w).astype(int), 0, w - 1)]
        colour = texel * (wa * shade[a] + wb * shade[b] + wd * shade[d])[..., None]
        out[y0:y1 + 1, x0:x1 + 1][hit] = np.clip(colour, 0, 255)[hit]
        zbuf[y0:y1 + 1, x0:x1 + 1][hit] = z[hit]
        ids[y0:y1 + 1, x0:x1 + 1][hit] = k
    edge = np.zeros_like(ids, bool)
    inside = ids >= 0
    edge[1:] |= inside[1:] != inside[:-1]
    edge[:, 1:] |= inside[:, 1:] != inside[:, :-1]
    jump = np.zeros_like(edge)
    jump[1:] |= np.abs(zbuf[1:] - zbuf[:-1]) > 4
    jump[:, 1:] |= np.abs(zbuf[:, 1:] - zbuf[:, :-1]) > 4
    out[edge | (jump & inside)] = 25
    return Image.fromarray(out.astype(np.uint8)), ids, (px, py)


def sprite_panel(name, frame):
    """The sprite as the game draws it: the first palette for every frame."""
    art = C.sprite_image(name, frame).copy()
    art.putpalette(C.sprite_image(name, 0).getpalette())
    mask = Image.frombytes("L", art.size, bytes(255 if v else 0 for v in art.tobytes()))
    box = C.sprite_box(name)
    panel = Image.new("RGB", (60, 60), (150, 150, 150))
    panel.paste(art.convert("RGB"), (round(30 - (box[0] + box[2]) / 2), 54 - box[3]), mask)
    return panel.resize((CELL, CELL), Image.NEAREST)


def bones(model):
    """name, subtree's share of the skin, position, parent bone; rest units."""
    _, centre, size = model.rest()
    nodes, joints = model.doc["nodes"], model.doc["skins"][0]["joints"]
    mass = dict.fromkeys(range(len(joints)), 0.0)
    for points, _, skins, world, _ in model.parts:
        if world is None:
            for s in skins:
                for j, w in zip(s[:4], s[4:]):
                    mass[int(j)] += w
    total = sum(mass.values()) or 1
    out, index = [], {n: k for k, n in enumerate(joints)}
    def visit(i, parent, above, depth):
        world = C.multiply(parent, C.node_matrix(nodes[i]))
        here = i in index
        row = None
        if here:
            at = tuple((world[12 + k] - centre[k]) / size for k in range(3))
            row = [nodes[i].get("name", ""), 0, at, above, depth]
            out.append(row)
        share = mass[index[i]] / total if here else 0
        for child in nodes[i].get("children", []):
            share += visit(child, world, row[0] if row else above, depth + here)
        if row:
            row[1] = share
        return share
    scene = model.doc["scenes"][model.doc.get("scene", 0)]
    for root in scene["nodes"]:
        visit(root, (1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1), "", 0)
    return out


def describe(points):
    lo = [min(p[k] for p in points) for k in range(3)]
    hi = [max(p[k] for p in points) for k in range(3)]
    return "x %.2f..%.2f  y %.2f..%.2f  z %.2f..%.2f" % tuple(v for k in range(3) for v in (lo[k], hi[k]))


def info(name):
    config = load(name)
    model = C.Model(glb(name), set(config.get("skip", ())), config.get("cut", ()), config.get("paint"),
                    config.get("round", ()), config.get("triangles"), config.get("loose", ()), config.get("back"))
    rest, _, _ = model.rest()
    print(name, "with a skeleton" if model.rigged else "WITHOUT a skeleton (use moves)")
    for k, part in enumerate(model.parts):
        material = model.doc["materials"][part[4]["material"]].get("name", "") if "material" in part[4] else ""
        art = model.swatches.get(k) or model.image(part[4])
        print(f"part {k}: {len(part[0])} vertices, material {material!r}, texture {art.size}, {describe(rest[k])}")
        pieces = model.islands(k)
        for j, piece in enumerate(pieces[:40]):
            if len(pieces) > 1:
                print(f"   island {j}: {len(piece)} vertices, {describe([rest[k][i] for i in piece])}")
        if len(pieces) > 40:
            print(f"   ... {len(pieces)} islands")
    if model.rigged:
        print("bones (share of the skin with its children, joint position):")
        for bone, share, at, _, depth in bones(model):
            if share >= .002:
                print("  " + "  " * depth + "%s  %.3f  (%.2f, %.2f, %.2f)" % (bone, share, *at))
    print("json:", json.dumps(config))


def label(image, text):
    ImageDraw.Draw(image).text((5, 4), text, fill="black")
    return image


def show(name, out, marks=False):
    made = C.build(name, glb(name), load(name))
    panels = [label(sprite_panel(name, 0), f"{name}: sprite rest"), label(view(made, made["rows"][0])[0], "model rest"),
              label(sprite_panel(name, 2), "sprite hit"), label(view(made, made["rows"][1])[0], "model hit")]
    small = [label(view(made, made["rows"][k], how)[0], f"{text} {how}").resize((CELL * 2 // 3,) * 2, Image.LANCZOS)
             for k, text in ((0, "rest"), (1, "hit")) for how in ("front", "side", "above")]
    sheet = Image.new("RGB", (CELL * 4, CELL + small[0].height), "white")
    for i, p in enumerate(panels):
        sheet.paste(p, (CELL * i, 0))
    for i, p in enumerate(small):
        sheet.paste(p, (p.width * i, CELL))
    if marks and made["model"].rigged:
        bare = {k: v for k, v in load(name).items() if k not in ("idle", "hit")}
        bare["idle"] = bare["hit"] = {"tilt": 0, "bends": {}, "arms": 0}
        flat = C.build(name, glb(name), bare)
        model = flat["model"]
        rest, _, _ = model.rest()
        both = []
        for how in ("front", "side"):
            picture, _, (px, py) = view(flat, flat["rows"][0], how)
            pen = ImageDraw.Draw(picture)
            all_rest = np.array([p for part in rest for p in part])
            axis = {"front": 0, "side": 2}[how]
            fx, fy = np.polyfit(all_rest[:, axis], px, 1), np.polyfit(all_rest[:, 1], py, 1)
            for bone, share, at, _, _ in bones(model):
                if share >= .012:
                    x, y = np.polyval(fx, at[axis]), np.polyval(fy, at[1])
                    pen.ellipse((x - 3, y - 3, x + 3, y + 3), fill="red")
                    pen.text((x + 4, y - 5), C.joint_name(bone), fill=(0, 0, 160))
            both.append(label(picture, f"unposed, {how}"))
        extra = Image.new("RGB", (sheet.width, sheet.height + CELL), "white")
        extra.paste(sheet, (0, 0))
        for i, p in enumerate(both):
            extra.paste(p, (CELL * i, sheet.height))
        sheet = extra
    sheet.save(out)


def pick(name, pose, spots):
    made = C.build(name, glb(name), load(name))
    _, ids, _ = view(made, made["rows"][pose == "hit"])
    model = made["model"]
    rest, _, _ = model.rest()
    starts = np.cumsum([0] + [len(p[0]) for p in model.parts])
    names = [model.doc["nodes"][j].get("name", "") for j in model.doc["skins"][0]["joints"]] if model.rigged else []
    for x, y in zip(spots[::2], spots[1::2]):
        k = ids[int(y), int(x)]
        if k < 0:
            print(x, y, "background")
            continue
        i = made["triangles"][3 * k]
        part = int(np.searchsorted(starts, i, "right") - 1)
        v = i - starts[part]
        island = next(j for j, piece in enumerate(model.islands(part)) if v in piece)
        line = "%s %s: part %d island %d, rest (%.2f, %.2f, %.2f), uv (%.3f, %.3f)" % (
            x, y, part, island, *rest[part][v], *model.parts[part][0][v][1])
        skins = model.parts[part][2][v] if model.parts[part][3] is None else ()
        if skins:
            line += ", bones " + ", ".join("%s %.2f" % (names[int(j)], w) for j, w in zip(skins[:4], skins[4:]) if w > .05)
        print(line)


def sheet(name, part, out):
    config = load(name)
    model = C.Model(glb(name), set(config.get("skip", ())), config.get("cut", ()), config.get("paint"),
                    config.get("round", ()), config.get("triangles"), config.get("loose", ()), config.get("back"))
    points, indices, _, _, prim = model.parts[part]
    art = model.swatches.get(part) or model.image(prim)
    scale = 900 / max(art.size)
    size = (round(art.width * scale), round(art.height * scale))
    picture = Image.new("RGB", (size[0] * 2 + 10, size[1]), "white")
    picture.paste(art.resize(size, Image.LANCZOS), (0, 0))
    wires = art.resize(size, Image.LANCZOS)
    pen = ImageDraw.Draw(wires)
    for t in range(0, len(indices) - 2, 3):
        pen.polygon([(points[i][1][0] % 1 * size[0], points[i][1][1] % 1 * size[1]) for i in indices[t:t + 3]], outline=(255, 0, 255))
    for k in range(1, 10):
        pen.line((k * size[0] / 10, 0, k * size[0] / 10, size[1]), fill=(0, 255, 255))
        pen.line((0, k * size[1] / 10, size[0], k * size[1] / 10), fill=(0, 255, 255))
        pen.text((k * size[0] / 10 + 2, 2), f".{k}", fill="white", stroke_width=1, stroke_fill="black")
        pen.text((2, k * size[1] / 10 + 2), f".{k}", fill="white", stroke_width=1, stroke_fill="black")
    picture.paste(wires, (size[0] + 10, 0))
    picture.save(out)


def run(command, **kw):
    done = subprocess.run(command, capture_output=True, text=True, **kw)
    if done.returncode:
        sys.exit(f"{command if isinstance(command, str) else command[0]}: {done.stderr[-1500:]}")
    return done.stdout


def private_game(work, *entries):
    """The host build in work, with these entries of its models.pack replaced."""
    shutil.copy(HERE / "build/host/pinballnx", work / "pinballnx")  # (a link's packs are those beside the real one)
    for pack in (HERE / "build/host").glob("*.pack"):
        if pack.name != "models.pack":
            (work / pack.name).symlink_to(pack)
    run([sys.executable, "scripts/models_pack.py", "--put", "build/host/models.pack", str(work / "models.pack"), *entries], cwd=HERE)


def game(name, out, board):
    work = Path(tempfile.mkdtemp(dir=HERE / "build"))
    try:
        (work / "m.bin").write_bytes(C.bake(name, glb(name), load(name)))
        private_game(work, f"catch/{C.species_id(name)}={work / 'm.bin'}")
        species = int(re.search(r"#define SPECIES_%s\s+(\d+)" % name.upper(),
                                (C.ROOT / "include/constants/species.h").read_text())[1])
        data = {}
        for mode in (0, 1):
            d = work / str(mode)
            d.mkdir()
            (d / "settings.txt").write_text(f"pokemon_3d {mode}\n")
            move, choose = ("1390 RIGHT\n1393 -\n", "1470 A\n1474 -\n") if board == "sapphire" else ("", "")
            (d / "input_script.txt").write_text("720 START\n724 -\n820 A\n824 -\n1250 A\n1254 -\n" + move
                                                + "1400 A\n1404 -\n" + choose + "1550 A\n1554 -\n")
            (d / "dump_frames.txt").write_text("2280\n2326\n")
            env = dict(os.environ, PINBALL_DEBUG=f"1700:catchmode,1900:catchid{species},2000:reveal,2310:catchhit",
                       PINBALL_SIZE="1920x1080", PINBALL_DATA_DIR=str(d), PINBALL_HEADLESS="1", PINBALL_EXIT_FRAME="2330")
            run([str(work / "pinballnx")], env=env, cwd=HERE)
            if f"catch hit 1, species {species}" not in (d / "log.txt").read_text():
                sys.exit("the hit was not registered")
            for frame in (2280, 2326):
                left, top = (870, 460) if board == "ruby" else (880, 465)
                data[mode, frame] = Image.open(d / f"screen_{frame:05d}.bmp").convert("RGB").crop((left, top, left + 180, top + 180))
        sheet = Image.new("RGB", (CELL * 4, CELL), "white")
        for i, (mode, frame, text) in enumerate(((0, 2280, "GBA rest"), (1, 2280, "3D rest"), (0, 2326, "GBA hit"), (1, 2326, "3D hit"))):
            sheet.paste(label(data[mode, frame].resize((CELL, CELL), Image.LANCZOS if mode else Image.NEAREST), f"{name}: {text}"), (CELL * i, 0))
        sheet.save(out)
    finally:
        shutil.rmtree(work)


if __name__ == "__main__":
    what, name, rest = ARGS[0], ARGS[1], ARGS[2:]
    if what == "info":
        info(name)
    elif what == "show":
        show(name, rest[0], "--bones" in rest)
    elif what == "pick":
        pick(name, rest[0], [float(v) for v in rest[1:]])
    elif what == "sheet":
        sheet(name, int(rest[0]), rest[1])
    elif what == "game":
        game(name, rest[0], rest[1] if len(rest) > 1 else "ruby")
    else:
        sys.exit(__doc__)
