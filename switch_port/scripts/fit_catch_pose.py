"""Fit a wild encounter's 3D poses to its original catch sprite.

    fit_catch_pose.py NAME READ_MODEL [--evals N] [--preview OUT.png] [--seed N]

The catch sprite has two poses: at rest (frame 0; frame 1
is a second idle frame, hardly different) and hit (frame 2). For each, this searches the
model's turn, tilt and roll and, when it has a skeleton, the rotations of
the bones that carry most of its mesh (head, neck, spine, limbs, tail,
ears, whatever the rig calls them), until its silhouette and the layout of
its colours, seen from the table camera, match the sprite's. The hit
starts from the rest pose and stays near it, so the renderer's easing
between the two reads as the sprite's gesture rather than a jump.

The result replaces "idle" and "hit" in assets/catch/NAME.json, with
"spread" set so the packer scales the model by height as the fit did;
every other key there (cut, skip, paint, tint, eyes, lift...) is kept.
"""
import json
import math
from pathlib import Path
import random
import sys

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

sys.path.insert(0, str(Path(__file__).parent))
import catch_models as C  # noqa: E402

SIZE = 96  # the sprite's 48 pixels, doubled
PAD = 40  # room around it, so what sticks out of the sprite's frame counts
FULL = SIZE + 2 * PAD
COS, SIN = math.cos(C.PITCH), math.sin(C.PITCH)
MAX_BONES = 14
LIMIT = 1.2  # radians a bone may turn about each axis
YAW = 1.7  # the model's front (+Z) stays towards the camera, as the sprites face it
TILT = (-.15, 1.0)  # leaning forward would show the camera the top of the head
ROLL = .5
SKIP_BONES = ("finger", "toe", "end", "eff", "eye", "lod", "skin", "mch-", "vis", "org-", "tweak", "light")


def sprite(name, frame):
    """The sprite's mask and colours on the raster, and its bounds in sprite pixels."""
    path = sorted((C.ROOT / "graphics/mon_catch_sprites").glob(
        "catch_mon_*_%s_%d.png" % (C.SPRITE_NAMES.get(name, name), frame)))[0]
    art = Image.open(path)
    mask = Image.fromarray(((np.asarray(art) != 0) * 255).astype(np.uint8))  # index 0 is clear
    box = mask.getbbox()
    rgb = np.asarray(art.convert("RGB").resize((SIZE, SIZE), Image.NEAREST), np.float32)
    mask = np.asarray(mask.resize((SIZE, SIZE), Image.NEAREST)) > 127
    rgb = np.pad(rgb, ((PAD, PAD), (PAD, PAD), (0, 0)))
    mask = np.pad(mask, PAD)
    return mask, rgb, box


def blur(a, radius):
    img = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8))
    return np.asarray(img.filter(ImageFilter.GaussianBlur(radius)), np.float32)


def features(mask, rgb):
    """What the score compares: the mask, a soft mask, and per-pixel colour
    relative to the picture's own average, so a model whose palette is a
    little off can still match the sprite's layout of colours."""
    soft = blur(mask * 255.0, 3) / 255
    inside = rgb[mask]
    if len(inside) < 10:
        return mask, soft, None
    lum = rgb.mean(2)
    chroma = rgb / (rgb.sum(2, keepdims=True) + 40)
    chroma = chroma - chroma[mask].mean(0)
    rel = lum / max(1.0, lum[mask].mean()) - 1
    return mask, soft, np.concatenate([chroma * 3, rel[..., None] * .6], 2)


class Fitter:
    def __init__(self, name, config):
        self.name = name
        self.config = config
        # The yaw that turns the model's front to the camera: 0 for +Z.
        self.base = config.get("facing", 0.0)
        self.model = m = C.Model(C.ROOT / ("switch_port/assets/catch/%s.glb" % name),
                                 set(config.get("skip", ())), config.get("cut", ()), config.get("paint"))
        tint = np.array(config.get("tint", [1, 1, 1]), np.float32)
        images, maps = C.regions(m, config)
        # Flat arrays of every part: positions, skins, drawn triangles and their colours.
        xyz, joints, weights, tris, colours, rigid = [], [], [], [], [], []
        offset = 0
        for (points, indices, skins, world, _), art, mapping in zip(m.parts, images, maps):
            pts = np.array([p[0] for p in points], np.float64).reshape(-1, 3)
            if world is not None:
                pts = np.c_[pts, np.ones(len(pts))] @ np.array(world).reshape(4, 4)
                pts = pts[:, :3]
                rigid.append(np.ones(len(points), bool))
                joints.append(np.zeros((len(points), 4), int))
                weights.append(np.zeros((len(points), 4)))
            else:
                rigid.append(np.zeros(len(points), bool))
                s = np.array(skins, np.float64).reshape(-1, 8)
                joints.append(s[:, :4].astype(int))
                weights.append(s[:, 4:])
            xyz.append(pts)
            pixels = art.convert("RGB")
            px = np.asarray(pixels, np.float32)
            idx = np.array(indices, int).reshape(-1, 3)
            for t in idx:
                u = sum(points[i][1][0] for i in t) / 3
                v = sum(points[i][1][1] for i in t) / 3
                u, v = mapping(u, v)
                x = min(art.width - 1, max(0, int(min(max(u, 0), 1) * art.width)))
                y = min(art.height - 1, max(0, int(min(max(v, 0), 1) * art.height)))
                colours.append(np.minimum(255, px[y, x] * tint))
            tris.append(idx + offset)
            offset += len(points)
        self.xyz = np.concatenate(xyz)
        self.joint = np.concatenate(joints)
        self.weight = np.concatenate(weights)
        self.rigid_vertex = np.concatenate(rigid)
        self.tris = np.concatenate(tris)
        self.colours = [tuple(int(c) for c in col) for col in colours]
        self.drawn = np.unique(self.tris)
        self.bones = self.pick_bones() if m.rigged else []
        self.head = None  # the joint whose turn says where the face looks
        if m.rigged:
            names = [C.joint_name(m.doc["nodes"][n].get("name", "")).lower() for n in m.doc["skins"][0]["joints"]]
            heads = [k for k, n in enumerate(names) if n.endswith("head") or n == "head1"]
            self.head = heads[0] if heads else None
        self.targets = {f: sprite(name, f) for f in (0, 2)}
        self.target_features = {f: features(t[0], t[1]) for f, t in self.targets.items()}

    def pick_bones(self):
        """The bones worth turning: the ones whose subtree carries a fair
        share of the skin, fingers, toes and helper bones left out."""
        doc = self.model.doc
        joints = doc["skins"][0]["joints"]
        node_joint = {n: k for k, n in enumerate(joints)}
        mass = np.zeros(len(joints))
        skinned = ~self.rigid_vertex
        np.add.at(mass, self.joint[skinned].ravel(), self.weight[skinned].ravel())
        mass /= max(1e-9, mass.sum())
        sub = {}
        def subtree(n):
            total = mass[node_joint[n]] if n in node_joint else 0
            for c in doc["nodes"][n].get("children", []):
                total += subtree(c)
            sub[n] = total
            return total
        for root in doc["scenes"][doc.get("scene", 0)]["nodes"]:
            subtree(root)
        names = {}
        for n in joints:
            name = doc["nodes"][n].get("name", "")
            low = name.lower()
            if not name or any(s in low for s in SKIP_BONES) or name in names.values():
                continue
            if .025 <= sub.get(n, 0) <= .7:
                names[n] = name
        ranked = sorted(names, key=lambda n: -sub[n])[:MAX_BONES]
        # Jaws are small but carry the sprites' open mouths.
        for n in joints:
            short = C.joint_name(doc["nodes"][n].get("name", "")).lower()
            if short in ("jaw", "lowerjaw", "lowerbeak", "lowerjaw1") and n not in ranked:
                names[n] = doc["nodes"][n]["name"]
                ranked.append(n)
        bones = []
        self.mass = {}
        for n in ranked:
            name = names[n]
            short = C.joint_name(name).lower()
            # Only heads and necks turn about the vertical: a body turning
            # there would face away from the camera behind the yaw's back.
            axes = "xyz" if any(k in short for k in ("head", "neck")) and sub[n] < .45 else "xz"
            bones.append((name, axes))
            self.mass[name] = sub[n]
        return bones

    # ------------------------------------------------------------------ pose

    def pose(self, spec):
        """Every vertex's position for a pose, as catch_models.Model.pose
        places it (that code stays the reference; check() compares them)."""
        p = self.xyz.copy()
        if self.model.rigged:
            bends = {k: (tuple(v[0]), v[1]) for k, v in spec.get("bends", {}).items()}
            mats = np.array(C.posed_joints(self.model.doc, self.model.view, bends, spec.get("arms", 0)))
            mats = mats.reshape(-1, 4, 4)
            if self.head is not None:
                # The head's turn from its rest pose, applied to the front.
                rest = getattr(self, "head_rest", None)
                if rest is None:
                    rest = self.head_rest = np.linalg.inv(np.array(C.posed_joints(
                        self.model.doc, self.model.view, {}, 0))[self.head].reshape(4, 4)[:3, :3])
                front = np.array([-math.sin(self.base), 0, math.cos(self.base)])
                self.face = front @ rest @ mats[self.head][:3, :3]
            sk = ~self.rigid_vertex
            w = self.weight[sk]
            w = w / np.maximum(w.sum(1, keepdims=True), 1e-9)
            m = (mats[self.joint[sk]] * w[:, :, None, None]).sum(1)
            h = np.c_[self.xyz[sk], np.ones(sk.sum())]
            p[sk] = np.einsum("vi,vij->vj", h, m)[:, :3]
        if not self.model.rigged:
            self.face = np.array([-math.sin(self.base), 0, math.cos(self.base)])
        elif self.head is None:
            self.face = np.array([-math.sin(self.base), 0, math.cos(self.base)])
        x, y, z = p[:, 0].copy(), p[:, 1].copy(), p[:, 2].copy()
        low, high = y.min(), y.max()
        span = np.abs(x).max()
        size = high - low
        def turn(a, b, pa, pb, angle):
            c, s = math.cos(angle), math.sin(angle)
            return pa + c * (a - pa) - s * (b - pb), pb + s * (a - pa) + c * (b - pb)
        fx, fy, fz = self.face / max(1e-9, np.linalg.norm(self.face))
        if spec.get("yaw"):
            z, x = turn(z, x, 0, 0, spec["yaw"])
            fz, fx = turn(fz, fx, 0, 0, spec["yaw"])
        if spec.get("tilt"):
            y, z = turn(y, z, low, 0, -spec["tilt"])
            fy, fz = turn(fy, fz, 0, 0, -spec["tilt"])
        if spec.get("roll"):
            x, y = turn(x, y, 0, low + size / 2, spec["roll"])
            fx, fy = turn(fx, fy, 0, 0, spec["roll"])
        self.facing = fy * SIN + fz * COS  # 1 when the face looks into the camera
        if spec.get("squash"):
            y = low + (y - low) * (1 - spec["squash"])
        if spec.get("fold"):
            reach, amount, droop = (list(spec["fold"]) + [0, 0])[:3]
            edge = reach * span
            out = np.maximum(np.abs(x) - edge, 0)
            x = np.where(out > 0, np.copysign(edge + out * (1 - amount), x), x)
            y = y - out * amount * droop
            z = z - out * amount * .3
        return np.c_[x, y, z]

    def check(self):
        """The fast pose against the packer's, on a sample pose."""
        spec = {"yaw": .4, "tilt": .3, "roll": .1, "bends": {b: [[1, 0, 0], .3] for b, _ in self.bones[:3]}}
        if not self.model.rigged:
            spec["fold"] = [.3, .4, .5]
        ref = np.array([p[0] for part in self.model.pose(spec) for p in part])
        return float(np.abs(ref - self.pose(spec)).max())

    # ---------------------------------------------------------------- render

    def placement(self, pts):
        """Centre, scale and offsets that put the rest pose on the sprite's
        box, as the packer centres and scales it."""
        d = pts[self.drawn]
        cx = (d[:, 0].min() + d[:, 0].max()) / 2
        low = d[:, 1].min()
        feet = d[d[:, 1] < low + .15 * (d[:, 1].max() - low)]
        cz = (feet[:, 2].min() + feet[:, 2].max()) / 2
        sy = (d[:, 1] - low) * COS - (d[:, 2] - cz) * SIN
        box = self.targets[0][2]
        k = SIZE / 48
        scale = (box[3] - box[1]) * k / max(1e-6, sy.max() - sy.min())
        ox = (box[0] + box[2]) / 2 * k + PAD
        oy = box[3] * k + sy.min() * scale + PAD
        return cx, cz, scale, ox, oy

    def draw(self, pts, place):
        cx, cz, scale, ox, oy = place
        ground = pts[self.drawn][:, 1].min()  # each pose stands on the floor
        x = (pts[:, 0] - cx) * scale + ox
        y = oy - ((pts[:, 1] - ground) * COS - (pts[:, 2] - cz) * SIN) * scale
        depth = (pts[:, 2] * COS + pts[:, 1] * SIN)[self.tris].mean(1)
        order = np.argsort(depth)
        xy = np.stack([x, y], 1)[self.tris]
        picture = Image.new("RGB", (FULL, FULL))
        mask = Image.new("L", (FULL, FULL))
        dp, dm = ImageDraw.Draw(picture), ImageDraw.Draw(mask)
        for t in order:
            poly = [tuple(v) for v in xy[t]]
            dp.polygon(poly, fill=self.colours[t])
            dm.polygon(poly, fill=255)
        return np.asarray(mask) > 127, np.asarray(picture, np.float32)

    # ----------------------------------------------------------------- score

    def spec(self, params):
        spec = {"yaw": params["yaw"], "tilt": params["tilt"], "roll": params["roll"],
                "arms": params.get("arms", 0.0), "squash": 0}
        if self.model.rigged:
            # Bones held by hand ("hold") keep their turn; the fit works around them.
            spec["bends"] = dict(self.config.get("hold", {}))
            for name, axes in self.bones:
                if name in spec["bends"]:
                    continue
                axis = [params.get(name + "." + a, 0.0) for a in "xyz"]
                angle = math.sqrt(sum(a * a for a in axis))
                if angle > 1e-3:
                    spec["bends"][name] = [[a / angle for a in axis], angle]
        else:
            spec["fold"] = [.3, params["fold"], .4]
            spec["squash"] = params["squash"]
        return spec

    def keys(self):
        keys = ["yaw", "tilt", "roll"] + (["arms"] if self.model.rigged and not self.config.get("hold")
                                          else [] if self.model.rigged else ["fold", "squash"])
        for name, axes in self.bones:
            if name not in self.config.get("hold", {}):
                keys += [name + "." + a for a in axes]
        return keys

    def clamp(self, k, v):
        bounds = {"yaw": (-YAW, YAW), "tilt": TILT, "roll": (-ROLL, ROLL), "fold": (0, .95), "squash": (0, .25),
                  "arms": (-1.5, 1.6)}
        if "." in k:
            # Bones carrying much of the body bend less: skins tear past that.
            limit = LIMIT if self.mass[k.rsplit(".", 1)[0]] < .4 else .6
            return min(limit, max(-limit, v))
        lo, hi = bounds[k]
        if k == "tilt" and "tilt" in self.config:
            lo, hi = self.config["tilt"]  # a range set by hand
        if k == "yaw":
            lo, hi = lo + self.base, hi + self.base
        return min(hi, max(lo, v))

    def score(self, params, frame, place=None, anchor=None):
        pts = self.pose(self.spec(params))
        if place is None:
            place = self.placement(pts)
        mask, picture = self.draw(pts, place)
        tmask, tsoft, tfeat = self.target_features[frame]
        _, soft, feat = features(mask, picture)
        union = (mask | tmask).sum()
        iou = (mask & tmask).sum() / max(1, union)
        softness = 1 - np.abs(soft - tsoft).sum() / max(1.0, tsoft.sum() + soft.sum())
        colour = 0.0
        both = mask & tmask
        if feat is not None and tfeat is not None and both.sum() > 20:
            diff = np.abs(feat - tfeat)[both].sum(1)
            # Matching colour counts over the union: misplaced parts score nothing.
            colour = np.clip(1 - diff, 0, 1).sum() / max(1, union)
        cost = sum((.02 + .3 * self.mass[k.rsplit(".", 1)[0]]) * v * v for k, v in params.items() if "." in k)
        # The sprites face the camera: turning away needs a clear gain.
        cost += .6 * max(0.0, abs(params["yaw"] - self.base) - .5) ** 2
        # ...and look into it, as the sprites do, from the table camera's height.
        cost += .35 * (1 - self.facing)
        cost += .5 * params["roll"] ** 2 + .8 * params.get("squash", 0) ** 2
        cost += .4 * max(0.0, params["tilt"] - .45) ** 2 + .4 * max(0.0, -params["tilt"] - .15) ** 2
        if anchor:
            cost += .012 * sum((params[k] - anchor.get(k, 0)) ** 2 for k in params)
        return iou + .6 * softness + .9 * colour - cost, place

    # ---------------------------------------------------------------- search

    def search(self, frame, start, evals, place=None, anchor=None, seed=1, step=.45):
        rnd = random.Random(seed)
        keys = self.keys()
        best = {k: start.get(k, 0.0) for k in keys}
        best_score, best_place = self.score(best, frame, place, anchor)
        sigma = {k: step for k in keys}
        for n in range(evals):
            trial = dict(best)
            chosen = rnd.sample(keys, min(len(keys), rnd.choice((1, 1, 2, 2, 3, 4))))
            for k in chosen:
                trial[k] = self.clamp(k, trial[k] + rnd.gauss(0, sigma[k]))
            s, p = self.score(trial, frame, place, anchor)
            if s > best_score:
                best, best_score, best_place = trial, s, p
                for k in chosen:
                    sigma[k] = min(.8, sigma[k] * 1.25)
            else:
                for k in chosen:
                    sigma[k] = max(.03, sigma[k] * .93)
        return best, best_score, best_place

    def fit(self, evals, seed=1):
        # The facing first: a sweep of turn and tilt.
        starts = []
        for yaw in self.base + np.linspace(-YAW, YAW, 13):
            for tilt in (-.25, 0, .3, .6, .9):
                for arms in ((0.0, 1.0) if self.model.rigged else (0.0,)):
                    p = {k: 0.0 for k in self.keys()}
                    p.update(yaw=float(yaw), tilt=self.clamp("tilt", tilt))
                    if self.model.rigged:
                        p["arms"] = arms
                    starts.append((self.score(p, 0)[0], p))
        starts.sort(key=lambda s: -s[0])
        # Keep distinct facings among the best starts.
        picked = []
        for s, p in starts:
            if all(abs(p["yaw"] - q["yaw"]) > .4 for _, q in picked):
                picked.append((s, p))
            if len(picked) == 3:
                break
        results = [self.search(0, p, evals // 4, seed=seed + i) for i, (_, p) in enumerate(picked)]
        idle, _, _ = max(results, key=lambda r: r[1])
        idle, idle_score, place = self.search(0, idle, evals // 2, seed=seed + 7, step=.25)
        hit, hit_score, _ = self.search(2, idle, evals // 2, place, anchor=idle, seed=seed + 11, step=.35)
        return idle, idle_score, hit, hit_score, place

    def preview(self, idle, hit, place, out):
        k = 2
        sheet = Image.new("RGB", (FULL * 4 * k + 30, FULL * k + 16), "white")
        for j, (params, frame) in enumerate(((idle, 0), (hit, 2))):
            _, colours, _ = self.targets[frame]
            _, picture = self.draw(self.pose(self.spec(params)), place)
            for i, img in enumerate((colours, picture)):
                tile = Image.fromarray(img.astype(np.uint8)).resize((FULL * k, FULL * k), Image.NEAREST)
                sheet.paste(tile, (j * (2 * FULL * k + 30) + i * FULL * k, 0))
        ImageDraw.Draw(sheet).text((2, FULL * k + 2), self.name, fill="black")
        sheet.save(out)


def main():
    name = sys.argv[1]
    args = sys.argv[3:]
    sys.argv = [sys.argv[0], sys.argv[2]]  # catch_models' model reader
    evals = int(args[args.index("--evals") + 1]) if "--evals" in args else 2400
    seed = int(args[args.index("--seed") + 1]) if "--seed" in args else 1
    out = args[args.index("--preview") + 1] if "--preview" in args else None
    path = C.ROOT / ("switch_port/assets/catch/%s.json" % name)
    config = json.loads(path.read_text()) if path.exists() else {}
    if config.get("posed"):
        raise SystemExit("%s is posed by hand (pose_catch.py); drop \"posed\" from its JSON to fit it again" % name)
    fitter = Fitter(name, config)
    error = fitter.check()
    if error > 1e-3:
        raise SystemExit("%s: fast pose differs from the packer's by %g" % (name, error))
    idle, idle_score, hit, hit_score, place = fitter.fit(evals, seed)
    keep = {k: v for k, v in config.items() if k not in ("idle", "hit", "fit", "spread", "size")}
    rounded = lambda spec: json.loads(json.dumps(spec), parse_float=lambda f: round(float(f), 3))
    keep["idle"] = rounded(fitter.spec(idle))
    keep["hit"] = rounded(fitter.spec(hit))
    keep["spread"] = 9  # scale by height, as the fit placed it
    keep["fit"] = [round(idle_score, 3), round(hit_score, 3)]
    path.write_text(json.dumps(keep) + "\n")
    if out:
        fitter.preview(idle, hit, place, out)
    print(name, "bones %d rest %.3f hit %.3f" % (len(fitter.bones), idle_score, hit_score), flush=True)


if __name__ == "__main__":
    main()
