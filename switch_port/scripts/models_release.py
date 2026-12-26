#!/usr/bin/env python3
"""Prepare models.pack and models-gb.pack for the branch of the models' repository
(a fork of Pokemon-3D-api/assets) that the game downloads them from: the first on
its first run, the second only for who adds the Game Boy tables.

    models_release.py               prepare the branch's next commit
    models_release.py --lock COMMIT once it is pushed: check it there, write models.lock
    models_release.py --check       check that models.lock's files are there, as it says

The branch (BRANCH) is the repository's own files plus, at its root, the packs,
their CREDITS.md (each model's author, licence and source, as its file says) and
a PINBALL.md that says what they are. Each version of the models is one more
commit on it that changes only those; none is ever changed or taken
away, because the games out there each ask for the file of one commit, by its
raw address. A pack that has not changed keeps the address it has in
models.lock, of the commit where it was new.

Preparing takes both from build/models (make -C switch_port PLATFORM=host
models), checks that every model in them is, byte for byte, a file of the
repository's main branch, or one with only its textures swapped for its
original's (models_textures.py, which writes in it which file and which
original), or one of those without its animations (STRIPPED), and leaves in build/models-branch a git repository whose BRANCH is the branch as it is now plus that commit (the branch's files
are not fetched: only its last commit and its trees). It writes
models.lock for that commit and says the command that publishes it, which is
for a person to run. Prepared again with nothing changed, it keeps its commit.
"""
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import urllib.error
import urllib.request

HERE = Path(__file__).resolve().parent.parent
REPOSITORY, ORIGINAL, BRANCH = "ZallaxDev/assets", "Pokemon-3D-api/assets", "pinball-assets"
# Where the models' lossless textures come from (models_textures.py).
SOURCE, SOURCE_COMMIT = "Sudhanshu-Ambastha/Pokemon-3D-api", "eaccd7e5e9522623d6d41249131a0aeb676388da"
REMOTE = "https://github.com/%s.git" % REPOSITORY
RAW = "https://raw.githubusercontent.com/%s/%%s/%%s" % REPOSITORY  # commit, file
MEDIA = "https://media.githubusercontent.com/media/%s/%%s/%%s" % REPOSITORY  # if it were in LFS
# Of a model whose file names nobody (nothing is guessed): its author, and its licence.
UNNAMED = "its respective author and, ultimately, Pokémon", "not named in the file"
# The library's files that we have without their animations, which the game does not play: all the rest is theirs.
STRIPPED = {"assets/boss/mewtwo.glb": "models/opt/regular/150.glb"}
MADE, OUT, LOCK = HERE / "build/models", HERE / "build/models-branch", HERE / "models.lock"
PACKS = {"models.pack": "", "models-gb.pack": "gameboy_"}  # and what goes before their lines in models.lock
README = """# The 3D Pokémon of a fan-made pinball game

On this branch, beside this repository's own files, `models.pack` is the file that the game downloads the first time \
it is run, `models-gb.pack` the one it downloads only for who adds the tables of the Game Boy's pinball, and \
`CREDITS.md` the credits of both. Each version of them is a new commit; none is ever changed, since each version \
of the game asks for the files of one commit.

They are made from {count} files of this repository (`models/opt/regular` on `main`). They were **changed** \
for the game: posed, turned and cut to the poses the boards show, their textures taken without loss from the files they were \
optimised from (kept in the same author's earlier [{source}](https://github.com/{source}); {lossy}), some of them mended or \
painted over, some meshes simplified, and all of it converted to the game's own format and compressed. Nothing in them is taken from the \
pinball game's ROM.

- The models come from [{original}](https://github.com/{original}), by Sudhanshu Ambastha and contributors.
- {named} of the files name their author and licence: `CREDITS.md` lists them all, with a link to each. The others belong \
to their respective authors, whom their files do not name. Some are CC \
BY-NC: these files are **not for commercial use**. Those under CC BY-SA stay under it as they are changed here.
- Pokémon and its characters belong to Nintendo, Creatures Inc. and GAME FREAK inc. This is a fan project, with no \
relation to them.

To install them by hand (a console without a connection), copy them into the game's data folder.

{sums}
"""


def asset(path):
    data = path.read_bytes()
    return json.loads(data[20:20 + struct.unpack_from("<I", data, 12)[0]])["asset"].get("extras", {})


def link(text):
    """ "NAME (URL)" as a link."""
    found = re.fullmatch(r"(.*) \((https?://\S+)\)", text or "")
    return "[%s](%s)" % (found[1].replace("|", "\\|"), found[2]) if found else (text or "").replace("|", "\\|")


def origin(data):
    """extras.pinball of a model whose textures models_textures.py swapped, or None."""
    return json.loads(data[20:20 + struct.unpack_from("<I", data, 12)[0]]).get("extras", {}).get("pinball")


def pieces(data):
    """What a model's file holds: its description, and the bytes of each of its buffer's views."""
    size = struct.unpack_from("<I", data, 12)[0]
    about, buffer = json.loads(data[20:20 + size]), data[28 + size:]
    return about, [buffer[v.get("byteOffset", 0):v.get("byteOffset", 0) + v["byteLength"]] for v in about["bufferViews"]]


def stripped(data, whole):
    """Whether a model is that whole one with nothing but its animations taken out."""
    (ours, mine), (theirs, all_of_it) = pieces(data), pieces(whole)
    same = ("asset", "extras", "nodes", "skins", "materials", "textures", "samplers", "scenes")
    return "animations" not in ours and set(mine) <= set(all_of_it) and all(ours.get(k) == theirs.get(k) for k in same)


def run(*args, cwd=None, data=None):
    return subprocess.run(args, cwd=cwd, input=data, capture_output=True, check=True).stdout


def git(*args, data=None):
    return run("git", *args, cwd=OUT, data=data).decode().strip()


# (The library changed these after the originals: their files give other pictures.)
KEPT = "all but Bulbasaur, Corphish, Flygon and Marill, whose earlier files have other pictures"


def lossless(files):
    """How many of the models have their originals' textures, in words."""
    lossy = sum(origin(f.read_bytes()) is None for f in files)
    return "all but %d, still as they are on `main`" % lossy if lossy else KEPT


def credits():
    """CREDITS.md, and how many models there are and how many name their author."""
    files = sorted((HERE / "assets").glob("**/*.glb"))
    tree = json.loads(run("gh", "api", "repos/%s/git/trees/main?recursive=1" % REPOSITORY))
    theirs = {e["sha"]: e["path"] for e in tree["tree"] if e["path"].startswith("models/opt/regular/")}
    # A model whose textures were swapped for its originals' (models_textures.py)
    # says which file of the repository it was and which original gave them.
    textures = json.loads(run("gh", "api", "repos/%s/git/trees/%s?recursive=1" % (SOURCE, SOURCE_COMMIT)))
    originals = {e["sha"]: e["path"] for e in textures["tree"] if e["path"].startswith("models/glb/regular/")}
    sums, unknown = [], []
    for f, s in zip(files, run("git", "hash-object", *files).decode().split()):
        made = origin(f.read_bytes())
        if made:
            s = made["model"]["blob"]
            if theirs.get(s) != made["model"]["path"]:
                unknown.append(str(f.relative_to(HERE)))
            if originals.get(made["textures"]["blob"]) != made["textures"]["path"]:
                unknown.append("%s (its textures)" % f.relative_to(HERE))
        elif (path := STRIPPED.get(str(f.relative_to(HERE)))) in theirs.values():
            s = next(sha for sha, name in theirs.items() if name == path)
            whole = run("gh", "api", "-H", "Accept: application/vnd.github.raw", "repos/%s/git/blobs/%s" % (REPOSITORY, s))
            if not stripped(f.read_bytes(), whole):
                unknown.append(str(f.relative_to(HERE)))
        elif s not in theirs:
            unknown.append(str(f.relative_to(HERE)))
        sums.append(s)
    if unknown:
        sys.exit("models_release.py: not in %s or %s, so without a known origin: %s"
                 % (REPOSITORY, SOURCE, " ".join(unknown)))
    # (One species has the same file on several views.)
    models = {theirs[s]: f for f, s in zip(files, sums)}
    rows, named = [], 0
    for path in sorted(models, key=lambda p: int(re.search(r"(\d+)[^/]*$", p)[1])):
        extras = asset(models[path])
        named += bool(extras.get("author"))
        rows.append("| %s | [%s](https://github.com/%s/blob/main/%s) | %s | %s | %s |" % (
            models[path].stem.capitalize(), path.rsplit("/", 1)[1], REPOSITORY, path,
            link(extras.get("author")) or UNNAMED[0], link(extras.get("license")) or UNNAMED[1],
            "[%s](%s)" % ((extras.get("title") or "source").replace("|", "\\|").replace("[", "(").replace("]", ")"),
                          extras["source"]) if extras.get("source") else ""))
    text = ("# The models in models.pack and models-gb.pack\n\nAll of them from [%s](https://github.com/%s), by Sudhanshu Ambastha and "
            "contributors, and changed for the game: posed, partly repainted and simplified, and converted to its format. "
            "Their textures are the same pictures without the loss, from the files they were optimised from, kept in "
            "the same author's earlier [%s](https://github.com/%s/tree/%s/models/glb/regular) (%s). "
            "Author, licence and source are what each file says. Those whose file names nobody belong to their respective "
            "authors and, ultimately, to The Pokémon Company, Nintendo and GAME FREAK.\n\n"
            "| Pokémon | File | Author | Licence | Source |\n|---|---|---|---|---|\n%s\n"
            % (ORIGINAL, ORIGINAL, SOURCE, SOURCE, SOURCE_COMMIT, lossless(files), "\n".join(rows)))
    return text, len(models), named


def read_lock():
    """What models.lock says of each pack it has: {file: (url, size, sha256)}."""
    lines = dict(l.split() for l in LOCK.read_text().splitlines() if l and not l.startswith("#"))
    return {name: (lines[key + "url"], int(lines[key + "size"]), lines[key + "sha256"])
            for name, key in PACKS.items() if key + "url" in lines}


def write_lock(packs):
    head = "".join(l + "\n" for l in LOCK.read_text().splitlines() if l.startswith("#"))
    LOCK.write_text(head + "".join("%surl %s\n%ssize %d\n%ssha256 %s\n" % (key, packs[name][0], key, packs[name][1], key, packs[name][2])
                                   for name, key in PACKS.items() if name in packs))


def address(name, size, sha, commit):
    """Where the pack is: the commit models.lock has for that same file, if it was published, or this one."""
    had = read_lock().get(name)
    if had and had[1:] == (size, sha):
        try:
            with urllib.request.urlopen(urllib.request.Request(had[0], method="HEAD"), timeout=60):
                return had[0]
        except urllib.error.HTTPError as e:
            if e.code != 404:
                raise
    return RAW % (commit, name)


def prepare():
    subprocess.run(["make", "-s", "-C", HERE, "PLATFORM=host", "models"], check=True)
    text, count, named = credits()
    packs = {name: (len(data), hashlib.sha256(data).hexdigest())
             for name, data in ((name, (MADE / name).read_bytes()) for name in PACKS)}
    if not (OUT / ".git").is_dir():
        OUT.mkdir(parents=True, exist_ok=True)
        git("init", "-q", "-b", BRANCH)
    # The branch as it is now: only its last commit, without its files (the new
    # commit is made from ours, and only needs it as its parent).
    heads = run("git", "ls-remote", REMOTE, "refs/heads/" + BRANCH).decode().split()
    parent = None
    if heads:
        git("fetch", "-q", "--depth=1", "--filter=blob:none", REMOTE, "+refs/heads/%s:refs/remotes/fork/%s" % (BRANCH, BRANCH))
        parent = git("rev-parse", "refs/remotes/fork/%s" % BRANCH)
        if parent != heads[0]:
            sys.exit("models_release.py: the fetched %s is not the one the server names" % BRANCH)
    for name in PACKS:
        shutil.copyfile(MADE / name, OUT / name)
    (OUT / "CREDITS.md").write_text(text)
    (OUT / "PINBALL.md").write_text(README.format(count=count, named=named, lossy=lossless(sorted((HERE / "assets").glob("**/*.glb"))), sums="\n".join("- `%s`: {:,} bytes, SHA-256 `%s`".format(size) % (name, sha) for name, (size, sha) in packs.items()), original=ORIGINAL, source=SOURCE))
    # The parent's tree, with ours put in it: its other files stay as they are.
    # Made without an index, which would fetch every file of the branch.
    ours = {name: git("hash-object", "-w", "--no-filters", name) for name in (*PACKS, "CREDITS.md", "PINBALL.md")}
    rows = [row for row in (git("ls-tree", parent).splitlines() if parent else []) if row.split("\t", 1)[1] not in ours]
    rows += ["100644 blob %s\t%s" % (sha, name) for name, sha in ours.items()]
    tree = git("mktree", "--missing", data=("\n".join(rows) + "\n").encode())
    mine = subprocess.run(["git", "rev-parse", "-q", "--verify", "refs/heads/%s" % BRANCH], cwd=OUT,
                          capture_output=True, text=True).stdout.strip()
    if parent and git("rev-parse", parent + "^{tree}") == tree:
        commit, new = parent, False
    elif mine and git("rev-parse", mine + "^{tree}") == tree and git("log", "-1", "--format=%P", mine) == (parent or ""):
        commit, new = mine, True
    else:
        commit = git("commit-tree", tree, *(["-p", parent] if parent else []),
                     data=b"models.pack, models-gb.pack: %d models\n" % count)
        new = True
    git("update-ref", "refs/heads/%s" % BRANCH, commit)
    git("symbolic-ref", "HEAD", "refs/heads/%s" % BRANCH)
    write_lock({name: (address(name, *what, commit), *what) for name, what in packs.items()})
    print("%s: %d models, %d with their author named; models.lock written for commit %s." % (
        os.path.relpath(OUT), count, named, commit))
    if not new:
        print("The branch has these packs already: nothing to publish.")
        return
    # A push that is not a fast-forward is refused: an old commit is never lost.
    print("To publish it (%s):\n" % ("one more commit on %s" % BRANCH if parent else "the first commit of a new branch, %s" % BRANCH))
    print("git -C %s push %s %s:refs/heads/%s" % (os.path.relpath(OUT), REMOTE, commit, BRANCH))
    print("\nThen check it there: %s --check" % os.path.relpath(__file__))


def fetch(url, into):
    with urllib.request.urlopen(url, timeout=60) as answer, open(into, "wb") as out:
        shutil.copyfileobj(answer, out, 1 << 20)


def published(commit, name):
    """The address of a pack on that commit of the branch, its size and SHA-256, as GitHub gives it;
    None if that commit has none of that name."""
    if not re.fullmatch(r"[0-9a-f]{40}", commit):
        sys.exit("models_release.py: %s is not a whole commit" % commit)
    tip = run("git", "ls-remote", REMOTE, "refs/heads/" + BRANCH).decode().split()
    if not tip:
        sys.exit("models_release.py: %s has no branch %s" % (REPOSITORY, BRANCH))
    with tempfile.TemporaryDirectory() as tmp:
        if tip[0] != commit:
            # An older commit of the branch is fine too, as long as it is on it.
            run("git", "init", "-q", tmp)
            run("git", "-C", tmp, "fetch", "-q", "--filter=blob:none", REMOTE, BRANCH)
            if subprocess.run(["git", "-C", tmp, "merge-base", "--is-ancestor", commit, "FETCH_HEAD"]).returncode:
                sys.exit("models_release.py: %s is not on %s's %s" % (commit, REPOSITORY, BRANCH))
        url, got = RAW % (commit, name), Path(tmp) / name
        try:
            fetch(url, got)
        except urllib.error.HTTPError as e:
            if e.code == 404:
                return None
            raise
        if got.read_bytes()[:40].startswith(b"version https://git-lfs"):
            url = MEDIA % (commit, name)
            fetch(url, got)
        data = got.read_bytes()
    if not data.startswith(b"PINBALLM"):
        sys.exit("models_release.py: %s is not a pack of models" % url)
    return url, len(data), hashlib.sha256(data).hexdigest()


def lock(commit):
    packs = {name: found for name, found in ((name, published(commit, name)) for name in PACKS) if found}
    if "models.pack" not in packs:
        sys.exit("models_release.py: %s has no models.pack" % commit)
    packs = {name: (address(name, *what, commit) if url == RAW % (commit, name) else url, *what)
             for name, (url, *what) in packs.items()}
    write_lock(packs)
    for name, (url, size, sha) in packs.items():
        print("models.lock: %s, %d bytes, %s" % (url, size, sha))
        if (MADE / name).exists() and hashlib.sha256((MADE / name).read_bytes()).hexdigest() != sha:
            print("(build/models/%s is not that file: the models have changed since it was published)" % name)
    if "models-gb.pack" not in packs:
        print("(that commit has no models-gb.pack: the game will offer none)")


def check():
    for name, says in read_lock().items():
        found = re.fullmatch(r"https://(?:raw|media)\.githubusercontent\.com/(?:media/)?%s/([0-9a-f]{40})/%s"
                             % (re.escape(REPOSITORY), re.escape(name)), says[0])
        if not found:
            sys.exit("models.lock: %s is not %s on a commit of %s" % (says[0], name, REPOSITORY))
        there = published(found[1], name)
        if there != says:
            sys.exit("models.lock does not say what %s has: %s" % (REPOSITORY, "%s, %d bytes, %s" % there if there else "no %s there" % name))
        print("models.lock: %s is there, %d bytes, as it says" % there[:2])
    if "models-gb.pack" not in read_lock():
        print("models.lock has no models-gb.pack: the game offers none")


if __name__ == "__main__":
    if sys.argv[1:] == []:
        prepare()
    elif sys.argv[1:] == ["--check"]:
        check()
    elif len(sys.argv) == 3 and sys.argv[1] == "--lock":
        lock(sys.argv[2])
    else:
        sys.exit(__doc__)
