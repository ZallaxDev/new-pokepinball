#!/usr/bin/env python3
"""Write MODELS.md, at the repository's root: every 3D Pokémon the game uses,
with its author, a link and its licence, as the model's own file says.

    models_credits.py                    writes MODELS.md
    models_credits.py --check            fails if MODELS.md is not what it would write
    models_credits.py --library DIR      also checks every model against DIR/NUMBER.glb
                                         (a copy of the models' repository's
                                         models/opt/regular): byte for byte, or
                                         but for the textures models_textures.py
                                         swapped

Nothing is typed by hand. The species and their National Pokédex numbers come
from the tracker (switch_port/POKEMON_3D.md: its GLB column names the file kept
in git); author, licence, title and source from the `asset.extras` of that
.glb, which the models' repository keeps from Sketchfab; the commit the game
downloads from switch_port/models.lock. A model whose file names no author or
licence is listed as its respective author's and, ultimately, Pokémon's, and
as naming none: nothing is guessed.

It fails (and writes nothing) when an entry cannot be made: a row of the tracker
without its file, a count of species other than the tracker's total, a file
not tracked by git, a .glb under switch_port/assets/ that no species of
the tracker claims, two different files for one species, or, with --library,
a file that is not the models' repository's own.
"""
import argparse
import hashlib
from pathlib import Path
import re
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parent))
from models_release import BRANCH, KEPT, ORIGINAL, REPOSITORY, SOURCE, SOURCE_COMMIT, UNNAMED, asset, link  # noqa: E402

PORT = Path(__file__).resolve().parent.parent
ROOT = PORT.parent
OUT = ROOT / "MODELS.md"
SPECIES_ROW = re.compile(r"^\| *(?:\d+|—) *\| *(\d+) *\|")  # —: not one of this game's species
TOTAL = re.compile(r"^\| Source GLB in Git \| *(\d+) *\| *(\d+) *\|")
ROW = re.compile(r"^\| *(\d+|—) *\| *(\d+) *\| *([^|]+?) *\|.*?\[Git\]\((assets/[^)]+\.glb)\)")

HEAD = """# 3D Pokémon models

<!-- Written by switch_port/scripts/models_credits.py; do not edit by hand. -->

Every Pokémon the game shows in 3D is a model from the `models/opt/regular/` folder of
[{original}](https://github.com/{original}), by Sudhanshu Ambastha and contributors. That
project's MIT licence covers only its code; its documents state that the models are fan-made
and non-commercial, that the characters belong to The Pokémon Company, Nintendo and GAME FREAK,
and that whoever uses them answers for that use.

The game changes the models: it poses, turns and cuts them, mends or repaints some textures,
simplifies some meshes and converts all of them to its own format. Their textures are the same
pictures without the loss of that folder's WebP, from the files they were optimised from, which
the same author's earlier [{source}](https://github.com/{source}/tree/{source_commit}/models/glb/regular)
keeps ({lossy}). They are not in this
repository or in its releases: on the first run the game downloads them, already converted, as
one `models.pack` (and, for who adds the Game Boy tables, a second `models-gb.pack`) from the `{branch}` branch of [{fork}](https://github.com/{fork}), a fork that
keeps the original files ({release}). That branch carries its own `CREDITS.md` with the same rows.

Author, licence and source below are what each model's file says (its glTF `asset.extras`,
kept from Sketchfab). The models whose file names nobody belong to their respective authors and,
ultimately, to The Pokémon Company, Nintendo and GAME FREAK, and their row says so: those authors are
not known to this project yet, and no licence beyond the repository's statement above has been found.
{noncommercial} models are CC BY-NC 4.0, so the models, and any build that carries them, are **not for
commercial use**. Those under CC BY-SA stay under it as they are changed here.

| | Count |
|---|---:|
| Species | {species} |
| Author named in the file | {named} |
| Licence named in the file | {licensed} |
| Author or licence not named in the file | {missing_count} |

Licences named: {licences}.

| # | Pokémon | Model | Author | Licence | Source |
|---:|---|---|---|---|---|
"""


def tracker():
    """{national: (name, path)} from POKEMON_3D.md; a species can have several rows."""
    species, errors, total = {}, [], None
    for line in (PORT / "POKEMON_3D.md").read_text().splitlines():
        if TOTAL.match(line):
            total = sum(map(int, TOTAL.match(line).groups()))
        found = ROW.match(line)
        if not found:
            if SPECIES_ROW.match(line):
                errors.append("POKEMON_3D.md: a row without its model's file: %s" % line[:60])
            continue
        national, name, path = int(found[2]), found[3].strip(), found[4]
        # (A species can sit in several tables, with a copy of its file in another view's folder:
        # the copies are compared below.)
        if national in species and species[national][0] != name:
            errors.append("POKEMON_3D.md: #%d is both %s (%s) and %s (%s)"
                          % (national, *species[national], name, path))
        species.setdefault(national, (name, path))
    if total is None:
        errors.append("POKEMON_3D.md: no \"Source GLB in Git\" total")
    elif total != len(species):
        errors.append("POKEMON_3D.md: its total is %d species, its rows name %d" % (total, len(species)))
    return species, errors


def release():
    for line in (PORT / "models.lock").read_text().splitlines():
        found = re.fullmatch(r"url \S*/([0-9a-f]{40})/models\.pack", line)
        if found:
            return "commit [`%s`](https://github.com/%s/tree/%s), pinned by `switch_port/models.lock`" % (
                found[1][:12], REPOSITORY, found[1])
    return "the commit pinned by `switch_port/models.lock`"


def build(library):
    species, errors = tracker()
    files = sorted((PORT / "assets").glob("**/*.glb"))
    tracked = set(subprocess.run(["git", "-C", PORT, "ls-files", "assets"], capture_output=True, text=True,
                                 check=True).stdout.split())
    digest = {f: hashlib.sha256(f.read_bytes()).hexdigest() for f in files}
    claimed = {}
    for national, (name, path) in species.items():
        glb = PORT / path
        if not glb.exists() or path not in tracked:
            errors.append("%s (#%d): %s is not in git" % (name, national, path))
            continue
        claimed[national] = glb
    # Every copy of a species' model (it can sit in several views) must be the same file.
    by_stem = {}
    for national, glb in claimed.items():
        by_stem.setdefault(glb.stem, national)
    for f in files:
        national = by_stem.get(f.stem)
        if national is None:
            errors.append("%s: no species of POKEMON_3D.md has this model" % f.relative_to(ROOT))
        elif digest[f] != digest[claimed[national]]:
            errors.append("%s differs from %s, the file POKEMON_3D.md names for #%d"
                          % (f.relative_to(ROOT), claimed[national].relative_to(ROOT), national))
    if library:
        from models_textures import blob, origin, same_model
        for national, glb in claimed.items():
            theirs = Path(library) / ("%d.glb" % national)
            ours = glb.read_bytes()
            made = origin(ours)
            if not theirs.exists():
                errors.append("%s: no %s/%d.glb" % (glb.relative_to(ROOT), library, national))
            elif made:  # its textures swapped for its original's: the rest must be the library's
                if made["model"]["blob"] != blob(theirs.read_bytes()) or not same_model(ours, theirs.read_bytes()):
                    errors.append("%s is not %s/%d.glb with other textures" % (glb.relative_to(ROOT), library, national))
            elif hashlib.sha256(theirs.read_bytes()).hexdigest() != digest[glb]:
                errors.append("%s is not %s/%d.glb byte for byte" % (glb.relative_to(ROOT), library, national))
    if errors:
        sys.exit("models_credits.py: cannot write MODELS.md:\n  " + "\n  ".join(errors))

    rows, named, licensed, missing, licences = [], 0, 0, [], {}
    for national in sorted(claimed):
        name, glb = species[national][0], claimed[national]
        extras = asset(glb)
        author, licence = extras.get("author"), extras.get("license")
        named += bool(author)
        licensed += bool(licence)
        if not (author and licence):
            missing.append(name)
        if licence:
            short = re.sub(r" \(.*", "", licence)
            licences[short] = licences.get(short, 0) + 1
        source = ""
        if extras.get("source"):
            title = (extras.get("title") or "source").replace("|", "\\|").replace("[", "(").replace("]", ")")
            source = "[%s](%s)" % (title, extras["source"])
        rows.append("| %d | %s | [%d.glb](https://github.com/%s/blob/main/models/opt/regular/%d.glb) | %s | %s | %s |" % (
            national, name, national, ORIGINAL, national,
            link(author) or UNNAMED[0], link(licence) or UNNAMED[1], source))
    from models_textures import origin
    lossy = sum(origin(glb.read_bytes()) is None for glb in claimed.values())
    text = HEAD.format(lossy="all but %d, still that folder's own" % lossy if lossy else KEPT,
                       noncommercial=licences.get("CC-BY-NC-4.0", 0), original=ORIGINAL, source=SOURCE, source_commit=SOURCE_COMMIT, fork=REPOSITORY, branch=BRANCH, release=release(),
                       species=len(rows), named=named, licensed=licensed, missing_count=len(missing),
                       licences=", ".join("%s (%d)" % kv for kv in sorted(licences.items(), key=lambda kv: -kv[1])))
    return text + "\n".join(rows) + "\n", missing


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--check", action="store_true", help="fail if MODELS.md is out of date")
    parser.add_argument("--library", help="the models' repository's models/opt/regular, to compare with")
    args = parser.parse_args()
    text, missing = build(args.library)
    if args.check:
        if not OUT.exists() or OUT.read_text() != text:
            sys.exit("models_credits.py: MODELS.md is out of date: run switch_port/scripts/models_credits.py")
        print("MODELS.md is up to date: %d species, %d without author or licence in their file"
              % (text.count("](https://github.com/%s/blob/main/models/" % ORIGINAL), len(missing)))
        return
    OUT.write_text(text)
    print("%s: written; %d species without author or licence in their file" % (OUT.relative_to(ROOT), len(missing)))


if __name__ == "__main__":
    main()
