#!/usr/bin/env python3
"""Prepare a release of models.pack for the models' repository (a fork of
Pokemon-3D-api/assets), where the game downloads it from on its first run.

    models_release.py TAG         for example models-1; never one already published

It takes build/models/models.pack (make -C switch_port PLATFORM=host models) and
  - checks that every model in it is, byte for byte, a file of that repository;
  - leaves in build/release/TAG the pack, CREDITS.md (each model's author,
    licence and source, as its file says) and notes.md (the release's text);
  - writes models.lock: the address, size and SHA-256 the game will ask for.
Then it says the command that publishes it, which is for a person to run. A
release is never changed afterwards: the games out there ask for that file. A
new one gets a new tag, and the old one stays for the versions that use it.
"""
import hashlib
import json
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys

HERE = Path(__file__).resolve().parent.parent
REPOSITORY, ORIGINAL = "ZallaxDev/assets", "Pokemon-3D-api/assets"
NOTES = """The 3D Pokémon of a fan-made pinball game, in the one file that it downloads the first time it is run.

`models.pack` is made from {count} files of this repository (`models/opt/regular`). They were **changed** for the \
game: posed, turned and cut to the poses the boards show, some of their textures mended or painted over, some meshes \
simplified, and all of it converted to the game's own format and compressed. Nothing in it is taken from the pinball game's ROM.

- The models come from [{original}](https://github.com/{original}), by Sudhanshu Ambastha and contributors.
- {named} of the files name their author and licence: `CREDITS.md` lists them all, with a link to each. Two are CC \
BY-NC: this file is **not for commercial use**.
- Pokémon and its characters belong to Nintendo, Creatures Inc. and GAME FREAK inc. This is a fan project, with no \
relation to them.

To install it by hand (a console without a connection), copy `models.pack` into the game's data folder.

`models.pack`: {size:,} bytes, SHA-256 `{sha}`
"""


def asset(path):
    data = path.read_bytes()
    return json.loads(data[20:20 + struct.unpack_from("<I", data, 12)[0]])["asset"].get("extras", {})


def link(text):
    """ "NAME (URL)" as a link."""
    found = re.fullmatch(r"(.*) \((https?://\S+)\)", text or "")
    return "[%s](%s)" % (found[1].replace("|", "\\|"), found[2]) if found else (text or "").replace("|", "\\|")


def main(tag):
    if not re.fullmatch(r"[a-z0-9.-]+", tag):
        sys.exit("models_release.py: %s is not a tag" % tag)
    pack = HERE / "build/models/models.pack"
    subprocess.run(["make", "-s", "-C", HERE, "PLATFORM=host", "models"], check=True)
    if subprocess.run(["gh", "release", "view", tag, "-R", REPOSITORY], capture_output=True).returncode == 0:
        sys.exit("models_release.py: %s is published already: use another tag" % tag)
    files = sorted((HERE / "assets").glob("**/*.glb"))
    tree = json.loads(subprocess.run(["gh", "api", "repos/%s/git/trees/main?recursive=1" % REPOSITORY],
                                     capture_output=True, check=True).stdout)
    theirs = {e["sha"]: e["path"] for e in tree["tree"] if e["path"].startswith("models/opt/regular/")}
    sums = subprocess.run(["git", "hash-object", *files], capture_output=True, text=True, check=True).stdout.split()
    unknown = [str(f.relative_to(HERE)) for f, s in zip(files, sums) if s not in theirs]
    if unknown:
        sys.exit("models_release.py: not in %s, so without a known origin: %s" % (REPOSITORY, " ".join(unknown)))
    # (One species has the same file on several views.)
    models = {theirs[s]: f for f, s in zip(files, sums)}
    rows, named = [], 0
    for path in sorted(models, key=lambda p: int(re.search(r"(\d+)[^/]*$", p)[1])):
        extras = asset(models[path])
        named += bool(extras.get("author"))
        rows.append("| %s | [%s](https://github.com/%s/blob/main/%s) | %s | %s | %s |" % (
            models[path].stem.capitalize(), path.rsplit("/", 1)[1], REPOSITORY, path,
            link(extras.get("author")) or "not named in the file", link(extras.get("license")) or "not stated in the file",
            "[%s](%s)" % ((extras.get("title") or "source").replace("|", "\\|").replace("[", "(").replace("]", ")"),
                          extras["source"]) if extras.get("source") else ""))
    data = pack.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
    out = HERE / "build/release" / tag
    out.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(pack, out / "models.pack")
    (out / "notes.md").write_text(NOTES.format(count=len(models), named=named, size=len(data), sha=sha, original=ORIGINAL))
    (out / "CREDITS.md").write_text(
        "# The models in models.pack\n\nAll of them from [%s](https://github.com/%s), by Sudhanshu Ambastha and "
        "contributors, and changed for the game: posed, partly repainted and simplified, and converted to its format. "
        "Author, licence and source are what each file says.\n\n"
        "| Pokémon | File | Author | Licence | Source |\n|---|---|---|---|---|\n%s\n" % (ORIGINAL, ORIGINAL, "\n".join(rows)))
    lock = HERE / "models.lock"
    head = "".join(l + "\n" for l in lock.read_text().splitlines() if l.startswith("#"))
    lock.write_text(head + "url https://github.com/%s/releases/download/%s/models.pack\nsize %d\nsha256 %s\n"
                    % (REPOSITORY, tag, len(data), sha))
    print("%s: %d models, %d with their author named; models.lock written. To publish it:\n" % (out, len(models), named))
    print("gh release create %s -R %s --target main --title '3D models (%s)' --notes-file %s %s %s"
          % (tag, REPOSITORY, tag, *((out / n).relative_to(HERE.parent) for n in ("notes.md", "models.pack", "CREDITS.md"))))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
