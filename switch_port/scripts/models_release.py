#!/usr/bin/env python3
"""Prepare models.pack for the branch of the models' repository (a fork of
Pokemon-3D-api/assets) that the game downloads it from on its first run.

    models_release.py               prepare the branch's next commit
    models_release.py --lock COMMIT once it is pushed: check it there, write models.lock
    models_release.py --check       check that models.lock's file is there, as it says

The branch (BRANCH) is the repository's own files plus, at its root, the pack,
its CREDITS.md (each model's author, licence and source, as its file says) and
a PINBALL.md that says what they are. Each version of the models is one more
commit on it that changes only those three; none is ever changed or taken
away, because the games out there each ask for the file of one commit, by its
raw address.

Preparing takes build/models/models.pack (make -C switch_port PLATFORM=host
models), checks that every model in it is, byte for byte, a file of the
repository's main branch, or one with only its textures swapped for its
original's (models_textures.py, which writes in it which file and which
original), and leaves in build/models-branch a git repository whose BRANCH is the branch as it is now plus that commit (the branch's files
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
import urllib.request

HERE = Path(__file__).resolve().parent.parent
REPOSITORY, ORIGINAL, BRANCH = "ZallaxDev/assets", "Pokemon-3D-api/assets", "pinball-assets"
# Where the models' lossless textures come from (models_textures.py).
SOURCE, SOURCE_COMMIT = "Sudhanshu-Ambastha/Pokemon-3D-api", "eaccd7e5e9522623d6d41249131a0aeb676388da"
REMOTE = "https://github.com/%s.git" % REPOSITORY
RAW = "https://raw.githubusercontent.com/%s/%%s/models.pack" % REPOSITORY
MEDIA = "https://media.githubusercontent.com/media/%s/%%s/models.pack" % REPOSITORY  # if it were in LFS
PACK, OUT, LOCK = HERE / "build/models/models.pack", HERE / "build/models-branch", HERE / "models.lock"
README = """# The 3D Pokémon of a fan-made pinball game

On this branch, beside this repository's own files, `models.pack` is the file that the game downloads the first time \
it is run, and `CREDITS.md` its credits. Each version of it is a new commit; none is ever changed, since each version \
of the game asks for the file of one commit.

`models.pack` is made from {count} files of this repository (`models/opt/regular` on `main`). They were **changed** \
for the game: posed, turned and cut to the poses the boards show, their textures taken without loss from the files they were \
optimised from (kept in the same author's earlier [{source}](https://github.com/{source})), some of them mended or \
painted over, some meshes simplified, and all of it converted to the game's own format and compressed. Nothing in it is taken from the \
pinball game's ROM.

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


def origin(data):
    """extras.pinball of a model whose textures models_textures.py swapped, or None."""
    return json.loads(data[20:20 + struct.unpack_from("<I", data, 12)[0]]).get("extras", {}).get("pinball")


def run(*args, cwd=None, data=None):
    return subprocess.run(args, cwd=cwd, input=data, capture_output=True, check=True).stdout


def git(*args, data=None):
    return run("git", *args, cwd=OUT, data=data).decode().strip()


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
            link(extras.get("author")) or "not named in the file", link(extras.get("license")) or "not stated in the file",
            "[%s](%s)" % ((extras.get("title") or "source").replace("|", "\\|").replace("[", "(").replace("]", ")"),
                          extras["source"]) if extras.get("source") else ""))
    text = ("# The models in models.pack\n\nAll of them from [%s](https://github.com/%s), by Sudhanshu Ambastha and "
            "contributors, and changed for the game: posed, partly repainted and simplified, and converted to its format. "
            "Their textures are the same pictures without the loss, from the files they were optimised from, kept in "
            "the same author's earlier [%s](https://github.com/%s/tree/%s/models/glb/regular). "
            "Author, licence and source are what each file says.\n\n"
            "| Pokémon | File | Author | Licence | Source |\n|---|---|---|---|---|\n%s\n"
            % (ORIGINAL, ORIGINAL, SOURCE, SOURCE, SOURCE_COMMIT, "\n".join(rows)))
    return text, len(models), named


def write_lock(url, size, sha):
    head = "".join(l + "\n" for l in LOCK.read_text().splitlines() if l.startswith("#"))
    LOCK.write_text(head + "url %s\nsize %d\nsha256 %s\n" % (url, size, sha))


def prepare():
    subprocess.run(["make", "-s", "-C", HERE, "PLATFORM=host", "models"], check=True)
    text, count, named = credits()
    data = PACK.read_bytes()
    sha = hashlib.sha256(data).hexdigest()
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
    shutil.copyfile(PACK, OUT / "models.pack")
    (OUT / "CREDITS.md").write_text(text)
    (OUT / "PINBALL.md").write_text(README.format(count=count, named=named, size=len(data), sha=sha, original=ORIGINAL, source=SOURCE))
    # The parent's tree, with ours put in it: its other files stay as they are.
    # Made without an index, which would fetch every file of the branch.
    ours = {name: git("hash-object", "-w", "--no-filters", name) for name in ("models.pack", "CREDITS.md", "PINBALL.md")}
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
                     data=b"models.pack: %d models\n" % count)
        new = True
    git("update-ref", "refs/heads/%s" % BRANCH, commit)
    git("symbolic-ref", "HEAD", "refs/heads/%s" % BRANCH)
    write_lock(RAW % commit, len(data), sha)
    print("%s: %d models, %d with their author named; models.lock written for commit %s." % (
        os.path.relpath(OUT), count, named, commit))
    if not new:
        print("The branch has this models.pack already: nothing to publish.")
        return
    # A push that is not a fast-forward is refused: an old commit is never lost.
    print("To publish it (%s):\n" % ("one more commit on %s" % BRANCH if parent else "the first commit of a new branch, %s" % BRANCH))
    print("git -C %s push %s %s:refs/heads/%s" % (os.path.relpath(OUT), REMOTE, commit, BRANCH))
    print("\nThen check it there: %s --check" % os.path.relpath(__file__))


def fetch(url, into):
    with urllib.request.urlopen(url, timeout=60) as answer, open(into, "wb") as out:
        shutil.copyfileobj(answer, out, 1 << 20)


def published(commit):
    """The address of models.pack on that commit of the branch, its size and SHA-256, as GitHub gives it."""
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
        url, got = RAW % commit, Path(tmp) / "models.pack"
        fetch(url, got)
        if got.read_bytes()[:40].startswith(b"version https://git-lfs"):
            url = MEDIA % commit
            fetch(url, got)
        data = got.read_bytes()
    if not data.startswith(b"PINBALLM"):
        sys.exit("models_release.py: %s is not a models.pack" % url)
    return url, len(data), hashlib.sha256(data).hexdigest()


def lock(commit):
    url, size, sha = published(commit)
    write_lock(url, size, sha)
    print("models.lock: %s, %d bytes, %s" % (url, size, sha))
    if PACK.exists() and hashlib.sha256(PACK.read_bytes()).hexdigest() != sha:
        print("(build/models/models.pack is not that file: the models have changed since it was published)")


def check():
    lines = dict(l.split(None, 1) for l in LOCK.read_text().splitlines() if l and not l.startswith("#"))
    found = re.fullmatch(r"https://(?:raw|media)\.githubusercontent\.com/(?:media/)?%s/([0-9a-f]{40})/models\.pack"
                         % re.escape(REPOSITORY), lines["url"].strip())
    if not found:
        sys.exit("models.lock: %s is not models.pack on a commit of %s" % (lines["url"].strip(), REPOSITORY))
    url, size, sha = published(found[1])
    if (url, size, sha) != (lines["url"].strip(), int(lines["size"]), lines["sha256"].strip()):
        sys.exit("models.lock does not say what %s has: %s, %d bytes, %s" % (REPOSITORY, url, size, sha))
    print("models.lock: %s is there, %d bytes, as it says" % (url, size))


if __name__ == "__main__":
    if sys.argv[1:] == []:
        prepare()
    elif sys.argv[1:] == ["--check"]:
        check()
    elif len(sys.argv) == 3 and sys.argv[1] == "--lock":
        lock(sys.argv[2])
    else:
        sys.exit(__doc__)
