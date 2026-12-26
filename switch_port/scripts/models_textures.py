#!/usr/bin/env python3
"""Give every 3D Pokémon in switch_port/assets/ its textures without loss.

    models_textures.py LIBRARY ORIGINALS          rewrite the models in assets/
    models_textures.py LIBRARY ORIGINALS --check  fail if one is not what it would write
    ... --only NUMBER...                          these species alone (National numbers)

The models come from the models' repository (ORIGINAL in models_release.py), as
its models/opt/regular/NUMBER.glb: Draco meshes and lossy WebP textures, the
textures often of a few kilobytes and visibly blocky. The same author's earlier
repository (SOURCE below, archived) keeps the files that those were optimised
from, as they came from Sketchfab or the author's own conversion: the same
meshes and the same pictures, in PNG, at the same or a higher resolution.

LIBRARY is a copy of the first's models/opt/regular, ORIGINALS one of the
second's models/glb/regular at commit SOURCE_COMMIT (NUMBER.glb in both). For
each species of the tracker (switch_port/POKEMON_3D.md), the file kept in git
is the library's file with only its images changed: every other byte of every
buffer view, every mesh, node, skin and material stays, so that what the
models' JSON say of their vertices, primitives and parts still holds. Each
image becomes the original's same picture, brought to the library image's size
and channels (no alpha where the library had none), stored as lossless WebP.
A picture is only taken when it matches the library's (PSNR of at least
MATCH dB over its visible texels; the library's loss alone stays above it, a
different picture falls far below); otherwise the library's image is kept, and
said so. Images the optimiser made (colour palettes) have no original and stay.

The file's glTF root `extras.pinball` says where it comes from: the library
file and its git blob, and the original and its git blob, which
models_release.py and models_credits.py check against those repositories.
"""
import argparse
import hashlib
from io import BytesIO
import json
import math
from pathlib import Path
import struct
import sys

import numpy as np
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parent))
from models_credits import tracker  # noqa: E402
from models_release import ORIGINAL, SOURCE, SOURCE_COMMIT  # noqa: E402

PORT = Path(__file__).resolve().parent.parent
MATCH = 24.0


def blob(data):
    """The file's git blob id, as `git hash-object` gives it."""
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def split(data):
    """(glTF JSON, binary chunk) of a GLB."""
    if data[:4] != b"glTF":
        raise ValueError("not a GLB")
    size = struct.unpack_from("<I", data, 12)[0]
    doc = json.loads(data[20:20 + size])
    at = 20 + size
    return doc, data[at + 8:at + 8 + struct.unpack_from("<I", data, at)[0]] if at < len(data) else b""


def join(doc, binary):
    text = json.dumps(doc, ensure_ascii=False, separators=(",", ":")).encode()
    text += b" " * (-len(text) % 4)
    binary += b"\0" * (-len(binary) % 4)
    body = struct.pack("<II", len(text), 0x4E4F534A) + text + struct.pack("<II", len(binary), 0x004E4942) + binary
    return struct.pack("<4sII", b"glTF", 2, 12 + len(body)) + body


def view(doc, binary, index):
    bv = doc["bufferViews"][index]
    at = bv.get("byteOffset", 0)
    return binary[at:at + bv["byteLength"]]


def pictures(doc, binary):
    return [(im.get("name") or "", Image.open(BytesIO(view(doc, binary, im["bufferView"])))) for im in doc.get("images", [])]


def psnr(original, theirs):
    """Over the texels the original shows (alpha above 8), in dB."""
    a = np.asarray(original.convert("RGBA"), float)
    b = np.asarray(theirs.convert("RGBA"), float)
    shown = a[..., 3] > 8
    if not shown.any():
        return 99.0
    mse = ((a[..., :3] - b[..., :3]) ** 2)[shown].mean()
    return 99.0 if mse == 0 else 10 * math.log10(255 * 255 / mse)


def has_alpha(im):
    return im.mode in ("RGBA", "LA", "PA") or (im.mode == "P" and "transparency" in im.info)


def fitted(original, theirs):
    """The original picture at the library image's size and channels."""
    im = original.convert("RGBA")
    if im.size != theirs.size:
        im = im.resize(theirs.size, Image.LANCZOS)
    return im if has_alpha(theirs) else im.convert("RGB")


def choose(theirs, originals):
    """(index of the original that is this picture, its PSNR), or (None, best PSNR).
    Of pictures that match as well, the one of the same name."""
    scored = [(psnr(fitted(im, theirs[1]), theirs[1]), bool(theirs[0]) and other == theirs[0], k)
              for k, (other, im) in enumerate(originals)
              # never a picture of another shape, nor a smaller one made larger
              if abs(im.width / im.height - theirs[1].width / theirs[1].height) <= 0.01 and im.width >= theirs[1].width]
    if not scored:
        return None, -1.0
    score, _, k = max(scored, key=lambda s: (s[0] + 0.01 * s[1], s[1]))
    return (k, score) if score >= MATCH else (None, score)


def encode(im):
    out = BytesIO()
    im.save(out, "WEBP", lossless=True, quality=100, method=6, exact=True)
    return out.getvalue()


def rewrite(library, original, number):
    """The library's model with the original's pictures, and what was done to each image."""
    doc, binary = split(library)
    theirs = pictures(doc, binary)
    originals = pictures(*split(original))
    replace, notes = {}, []
    for k, picture in enumerate(theirs):
        found, score = choose(picture, originals)
        if found is None:
            notes.append("image %d (%s) kept: no original matches (best %.1f dB)" % (k, picture[0] or "unnamed", score))
            continue
        im = fitted(originals[found][1], picture[1])
        replace[doc["images"][k]["bufferView"]] = encode(im)
        notes.append("image %d (%s) %dx%d from original image %d (%s, %dx%d), %.1f dB" % (
            k, picture[0] or "unnamed", *picture[1].size, found, originals[found][0] or "unnamed",
            *originals[found][1].size, score))
    if len(doc.get("buffers", [])) != 1:
        raise ValueError("expected one buffer")
    out = bytearray()
    for k, bv in enumerate(doc["bufferViews"]):
        data = replace[k] if k in replace else view(doc, binary, k)
        out += b"\0" * (-len(out) % 4)
        bv["byteOffset"], bv["byteLength"] = len(out), len(data)
        out += data
    doc["buffers"][0]["byteLength"] = len(out)
    doc.setdefault("extras", {})["pinball"] = {
        "model": {"repository": ORIGINAL, "path": "models/opt/regular/%d.glb" % number, "blob": blob(library)},
        "textures": {"repository": SOURCE, "commit": SOURCE_COMMIT, "path": "models/glb/regular/%d.glb" % number,
                     "blob": blob(original), "images": len(replace)},
    }
    return join(doc, bytes(out)), notes


def origin(data):
    """extras.pinball of a model in assets/, or None for a library file as it came."""
    return split(data)[0].get("extras", {}).get("pinball")


def same_model(ours, library):
    """Whether ours is the library's file with only its images changed."""
    a, abin = split(ours)
    b, bbin = split(library)
    images = {im["bufferView"] for im in b.get("images", [])}
    if len(a["bufferViews"]) != len(b["bufferViews"]):
        return False
    place = ("byteOffset", "byteLength")
    for k, (mine, theirs) in enumerate(zip(a["bufferViews"], b["bufferViews"])):
        if {x: v for x, v in mine.items() if x not in place} != {x: v for x, v in theirs.items() if x not in place}:
            return False
        if k not in images and view(a, abin, k) != view(b, bbin, k):
            return False
    strip = lambda d: {k: v for k, v in d.items() if k not in ("bufferViews", "buffers", "extras")}
    return strip(a) == strip(b)


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("library", help="the models' repository's models/opt/regular")
    parser.add_argument("originals", help="%s's models/glb/regular at %s" % (SOURCE, SOURCE_COMMIT[:12]))
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--quiet", action="store_true")
    parser.add_argument("--only", type=int, nargs="+", help="these species alone")
    args = parser.parse_args()
    species, errors = tracker()
    if errors:
        sys.exit("\n".join(errors))
    if args.only:
        species = {n: species[n] for n in args.only}
    files = sorted((PORT / "assets").glob("**/*.glb"))
    stale, kept, before, after = [], 0, 0, 0
    for national, (name, path) in sorted(species.items()):
        library = (Path(args.library) / ("%d.glb" % national)).read_bytes()
        original = (Path(args.originals) / ("%d.glb" % national)).read_bytes()
        made, notes = rewrite(library, original, national)
        kept += sum("kept" in n for n in notes)
        if not args.quiet:
            print("%d %s:\n  %s" % (national, name, "\n  ".join(notes)))
        for f in files:
            if f.stem != Path(path).stem:
                continue
            before += len(library)
            after += len(made)
            if args.check:
                if f.read_bytes() != made:
                    stale.append(str(f.relative_to(PORT)))
            elif f.read_bytes() != made:
                f.write_bytes(made)
    if stale:
        sys.exit("models_textures.py: not what it would write: %s" % " ".join(stale))
    print("%d species; %d images without an original kept as they were; files %.1f MB from %.1f MB" % (
        len(species), kept, after / 1e6, before / 1e6))


if __name__ == "__main__":
    main()
