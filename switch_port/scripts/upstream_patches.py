#!/usr/bin/env python3
"""Our changes to pret/pokepinballrs as a patch series, written from this repository.

    switch_port/scripts/upstream_patches.py write     # rewrite patches/pokepinballrs/
    switch_port/scripts/upstream_patches.py check     # prove the series (fetches from GitHub)

The decompilation's paths are the top-level names of the commit pinned in upstream.lock
(src/, include/, asm/, data/, tools/, the Makefile...). Everything else in this
repository (switch_port/, android_port/, 3ds_port/, assets/, the docs) is ours whole
and is not part of the series.

`write` diffs the pinned commit against HEAD (or --rev) over those paths:
  - files that differ only because pret keeps them with CRLF line ends and this
    repository has them in LF go to crlf-to-lf.txt (paths only, no content);
  - every other change, text only, goes to one patch per topic (TOPICS below);
  - a change to the game's data (baserom, graphics, sound), a binary change, or a
    path no topic claims stops it: such a change cannot be published as a patch, or
    needs a topic chosen on purpose.

`check` proves the series: what `write` would produce is what is committed; a clean
fetch of the pinned commit with upstream_bootstrap.py gives, file by file (bytes and
executable bit), the same tree as HEAD over those paths; running the bootstrap again
changes nothing; a tree edited after the bootstrap is put right; and a patch that no
longer applies stops the bootstrap and names that patch.
"""

from __future__ import annotations

import argparse
import hashlib
import os
import re
import shutil
import subprocess
import sys
import tempfile

try:
    import tomllib
except ImportError:  # Python < 3.11
    sys.exit("upstream_patches: needs Python 3.11 or newer (tomllib)")
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PATCHES = ROOT / "patches" / "pokepinballrs"
BOOTSTRAP = Path(__file__).resolve().parent / "upstream_bootstrap.py"
EOL_LIST = "crlf-to-lf.txt"
DELETED_LIST = "deleted.txt"

# First match wins. A path the game does not build differently on GBA goes where it
# reads best; anything new that matches none of these stops `write`.
TOPICS = [
    ("0001-repository-files", [".gitattributes", ".gitignore", ".github/**"]),
    ("0002-portable-types-and-memory-map", [
        "include/gba/**", "include/types.h", "include/global.h", "include/link.h",
        "include/titlescreen.h", "include/agb_sram.h", "src/agb_sram.c"]),
    ("0003-platform-layer", ["include/platform.h", "include/platform/**", "src/platform/**"]),
    ("0004-board-hooks", [
        "src/all_board_*.c", "src/main_board_*.c", "src/*_process3*.c", "src/ruby_*.c",
        "src/sapphire_*.c"]),
    ("0005-screens-and-save", ["src/*.c", "include/*.h"]),
    ("0006-build-and-tools", [
        "Makefile", "*.mk", "ld_script*", "*.sed", "*.sh", "*.pl", "tools/**", "asm/**",
        "data/**", "constants/**", "include/**", "src/**"]),
]
# The game's own data: never in a patch (it comes from pret's repository).
REFUSED = ["baserom.xdelta", "graphics/**", "sound/**", "*.gba", "*.sha1"]


def fail(message: str) -> None:
    sys.exit("upstream_patches: " + message)


def glob_regex(pattern: str) -> re.Pattern:
    out = ""
    i = 0
    while i < len(pattern):
        if pattern.startswith("**", i):
            out += ".*"
            i += 2
        elif pattern[i] == "*":
            out += "[^/]*"
            i += 1
        else:
            out += re.escape(pattern[i])
            i += 1
    return re.compile(out + r"\Z")


def matcher(patterns: list[str]):
    regs = [glob_regex(p) for p in patterns]
    return lambda path: any(r.match(path) for r in regs)


CACHE = ROOT / "build" / "upstream-objects"  # the pinned commit alone, fetched once
BASE_ENV: dict[str, str] = {}


def clean_env() -> dict[str, str]:
    """The environment without the variables that point git at another repository
    (GIT_DIR, GIT_WORK_TREE, GIT_INDEX_FILE...), as a git hook would have them set."""
    names = subprocess.run(["git", "rev-parse", "--local-env-vars"], text=True,
                           stdout=subprocess.PIPE, check=True).stdout.split()
    return {k: v for k, v in os.environ.items() if k not in names}


ENV = clean_env()


def git(*args: str, env=None, data: bytes | None = None) -> bytes:
    return subprocess.run(["git", "-c", "core.autocrlf=false", *args], cwd=ROOT,
                          env=dict(env or ENV, **BASE_ENV),
                          input=data, check=True, stdout=subprocess.PIPE).stdout


def read_lock() -> dict:
    return tomllib.loads((ROOT / "upstream.lock").read_text(encoding="utf-8"))["pokepinballrs"]


def lock_commit() -> str:
    return read_lock()["commit"]


def use_base() -> str:
    """Make the pinned commit readable here without fetching it into this repository:
    a bare shallow fetch in build/, seen through git's alternates. No remote, no ref,
    and this repository's history is not touched."""
    lock = read_lock()
    commit = lock["commit"]
    if not (CACHE / "HEAD").exists():
        CACHE.mkdir(parents=True, exist_ok=True)
        subprocess.run(["git", "init", "-q", "--bare", str(CACHE)], check=True, env=ENV)
    has = subprocess.run(["git", "-C", str(CACHE), "cat-file", "-e", commit + "^{commit}"],
                         stderr=subprocess.DEVNULL, env=ENV).returncode == 0
    if not has:
        print("upstream_patches: fetching pret/pokepinballrs %s into %s"
              % (commit[:12], CACHE.relative_to(ROOT)), flush=True)
        if subprocess.run(["git", "-C", str(CACHE), "fetch", "-q", "--depth", "1",
                           lock["repository"], commit], env=ENV).returncode != 0:
            fail("cannot fetch %s from %s" % (commit, lock["repository"]))
    BASE_ENV["GIT_ALTERNATE_OBJECT_DIRECTORIES"] = str(CACHE / "objects")
    return commit


def ls_tree(rev: str, paths: list[str] | None = None) -> dict[str, tuple[str, str]]:
    out = {}
    raw = git("ls-tree", "-r", "-z", "--full-tree", rev, "--", *(paths or []))
    for entry in raw.split(b"\0"):
        if entry:
            meta, path = entry.split(b"\t", 1)
            mode, kind, sha = meta.decode().split()
            if kind == "blob":
                out[path.decode()] = (mode, sha)
    return out


def read_blobs(shas: list[str]) -> dict[str, bytes]:
    if not shas:
        return {}
    raw = git("cat-file", "--batch", data="".join(s + "\n" for s in shas).encode())
    blobs, pos = {}, 0
    while pos < len(raw):
        end = raw.index(b"\n", pos)
        sha, _, size = raw[pos:end].decode().split()
        blobs[sha] = raw[end + 1:end + 1 + int(size)]
        pos = end + 1 + int(size) + 1
    return blobs


def upstream_paths(base: str) -> list[str]:
    return [n for n in git("ls-tree", "--name-only", "-z", base).decode().split("\0") if n]


def split_diff(diff: str) -> list[tuple[str, str]]:
    blocks = []
    for block in re.split(r"(?=^diff --git )", diff, flags=re.M):
        if block.startswith("diff --git "):
            m = re.match(r"diff --git a/(.+) b/\1\n", block)
            if m is None:
                fail("cannot tell the path of: " + block.split("\n", 1)[0])
            blocks.append((m.group(1), block))
    return blocks


def build(rev: str) -> dict[str, str]:
    """{file name in patches/pokepinballrs/: text}: the patches and the two path lists."""
    base = use_base()
    top = upstream_paths(base)
    theirs, ours = ls_tree(base), ls_tree(rev, top)

    # Line ends: pret's CRLF files that this repository keeps in LF.
    candidates = [p for p in theirs if p in ours and theirs[p][1] != ours[p][1]]
    blobs = read_blobs(sorted({theirs[p][1] for p in candidates} | {ours[p][1] for p in candidates}))
    eol = sorted(p for p in candidates
                 if b"\r\n" in blobs[theirs[p][1]] and b"\r\n" not in blobs[ours[p][1]])

    # The pinned tree with those files in LF, as upstream_bootstrap.py leaves it before
    # the patches, in a scratch index: the series is the diff from there.
    with tempfile.TemporaryDirectory(prefix="pinball-upstream-") as tmp:
        env = dict(ENV, GIT_INDEX_FILE=str(Path(tmp) / "index"))
        git("read-tree", base, env=env)
        for p in eol:
            data = blobs[theirs[p][1]].replace(b"\r\n", b"\n")
            sha = git("hash-object", "-w", "--no-filters", "--stdin", data=data).decode().strip()
            git("update-index", "--cacheinfo", "%s,%s,%s" % (theirs[p][0], sha, p), env=env)
        normalized = git("write-tree", env=env).decode().strip()

    diff = git("diff", "--no-renames", "--no-color", "--no-ext-diff", "--full-index",
               normalized, rev, "--", *top).decode("utf-8")
    refused, topics = matcher(REFUSED), [(name, matcher(globs)) for name, globs in TOPICS]
    groups: dict[str, list[str]] = {name: [] for name, _ in TOPICS}
    problems, deleted = [], []
    for path, block in split_diff(diff):
        if "\ndeleted file mode " in block:
            deleted.append(path)  # by path: a patch would carry the whole of pret's file
        elif refused(path):
            problems.append("%s: the game's data cannot go in a patch" % path)
        elif "\nBinary files " in block or "\nGIT binary patch" in block:
            problems.append("%s: binary change" % path)
        else:
            for name, match in topics:
                if match(path):
                    groups[name].append(block)
                    break
            else:
                problems.append("%s: no topic in TOPICS claims it" % path)
    if problems:
        fail("changes to the decompilation that cannot be written as patches:\n  "
             + "\n  ".join(problems))
    header = ("Pokemon Pinball port: changes to pret/pokepinballrs %s, %s.\n"
              "Written by switch_port/scripts/upstream_patches.py; applied by "
              "switch_port/scripts/upstream_bootstrap.py.\n\n")
    patches = {name + ".patch": header % (base, name.split("-", 1)[1].replace("-", " "))
               + "".join(blocks) for name, blocks in groups.items() if blocks}
    patches[EOL_LIST] = (
        "# pret keeps these files with CRLF line ends; this repository has them in LF.\n"
        "# upstream_bootstrap.py converts them before applying the patches.\n"
        "# Written by switch_port/scripts/upstream_patches.py.\n" + "".join(p + "\n" for p in eol))
    patches[DELETED_LIST] = (
        "# pret's files this repository does not have. upstream_bootstrap.py deletes them\n"
        "# before applying the patches.\n"
        "# Written by switch_port/scripts/upstream_patches.py.\n" + "".join(p + "\n" for p in deleted))
    return patches


def series_files() -> dict[str, str]:
    return {p.name: p.read_text(encoding="utf-8") for p in PATCHES.iterdir()
            if p.suffix == ".patch" or p.name in (EOL_LIST, DELETED_LIST)} if PATCHES.is_dir() else {}


def warn_uncommitted(rev: str) -> None:
    if rev != "HEAD":
        return
    top = upstream_paths(use_base())
    dirty = git("status", "--porcelain", "--", *top).decode().strip()
    if dirty:
        print("upstream_patches: note: uncommitted changes in the decompilation's paths are "
              "not in the series (it is written from HEAD):\n" + dirty, file=sys.stderr)


def cmd_write(args) -> int:
    warn_uncommitted(args.rev)
    files = build(args.rev)
    PATCHES.mkdir(parents=True, exist_ok=True)
    for old in series_files():
        if old not in files:
            (PATCHES / old).unlink()
    for name, text in files.items():
        (PATCHES / name).write_text(text, encoding="utf-8", newline="\n")
    print("upstream_patches: %s -> %s" % (summary(files), PATCHES.relative_to(ROOT)))
    return 0


def summary(files: dict[str, str]) -> str:
    count = lambda name: sum(1 for line in files[name].splitlines() if line and line[0] != "#")
    return "%d patches, %d files to LF, %d deleted" % (
        sum(1 for n in files if n.endswith(".patch")), count(EOL_LIST), count(DELETED_LIST))


def blob_sha(data: bytes) -> str:
    return hashlib.sha1(b"blob %d\0" % len(data) + data).hexdigest()


def tree_state(tree: Path) -> dict[str, tuple[str, str]]:
    """{path: (git mode, blob sha)} of every file in the tree but .git."""
    out = {}
    for directory, dirs, files in os.walk(tree):
        dirs[:] = [d for d in dirs if not (directory == str(tree) and d == ".git")]
        for name in files:
            f = Path(directory) / name
            rel = f.relative_to(tree).as_posix()
            if f.is_symlink():
                out[rel] = ("120000", blob_sha(os.readlink(f).encode()))
            else:
                mode = "100755" if os.access(f, os.X_OK) else "100644"
                out[rel] = (mode, blob_sha(f.read_bytes()))
    return out


def compare(tree: Path, rev: str) -> list[str]:
    want = ls_tree(rev, upstream_paths(use_base()))
    have = tree_state(tree)
    diffs = []
    for p in sorted(set(want) | set(have)):
        if p not in have:
            diffs.append("missing in the bootstrapped tree: " + p)
        elif p not in want:
            diffs.append("only in the bootstrapped tree: " + p)
        elif have[p][1] != want[p][1]:
            diffs.append("content differs: " + p)
        elif have[p][0] != want[p][0]:
            diffs.append("mode differs (%s here, %s in %s): %s" % (have[p][0], want[p][0], rev, p))
    return diffs


def run_bootstrap(tree: Path, *extra: str) -> subprocess.CompletedProcess:
    r = subprocess.run([sys.executable, str(BOOTSTRAP), "--dir", str(tree), *extra],
                       text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                       env=dict(ENV, LC_ALL="C"))  # git's messages, in English
    return r


def cmd_check(args) -> int:
    ok = True

    def step(name: str, passed: bool, detail: str = "") -> None:
        nonlocal ok
        ok &= passed
        print("%s %s%s" % ("PASS" if passed else "FAIL", name, ("\n" + detail) if detail else ""),
              flush=True)

    files = build(args.rev)
    current = series_files() == files
    step("the committed series is what `write` makes from %s (%s)" % (args.rev, summary(files)),
         current,
         "" if current else "  run switch_port/scripts/upstream_patches.py write")

    tmp = None
    if args.dir:
        tree = args.dir.resolve()
    else:
        tmp = Path(tempfile.mkdtemp(prefix="pinball-upstream-check-"))
        tree = tmp / "upstream"
    try:
        r = run_bootstrap(tree, "--clean")
        step("bootstrap from %s" % ("a clean fetch" if tmp else tree), r.returncode == 0,
             "" if r.returncode == 0 else r.stdout)
        if r.returncode != 0:
            return 1
        diffs = compare(tree, args.rev)
        step("the bootstrapped tree is %s's, file by file, over the decompilation's paths "
             "(%d files)" % (args.rev, len(tree_state(tree))), not diffs, "\n".join("  " + d for d in diffs[:50]))

        before = tree_state(tree)
        r = run_bootstrap(tree)
        same = r.returncode == 0 and "already in place" in r.stdout and tree_state(tree) == before
        step("a second run changes nothing", same, "" if same else r.stdout)

        target = tree / "src" / "main.c"
        target.write_bytes(target.read_bytes() + b"/* edited */\n")
        r = run_bootstrap(tree)
        fixed = r.returncode == 0 and "changed after the patches were applied (src/main.c)" in r.stdout and not compare(tree, args.rev)
        step("a tree edited after the bootstrap is put right", fixed, "" if fixed else r.stdout)

        with tempfile.TemporaryDirectory(prefix="pinball-upstream-broken-") as broken:
            broken_dir = Path(broken)
            for p in PATCHES.iterdir():
                shutil.copy2(p, broken_dir / p.name)
            victim = broken_dir / "0004-board-hooks.patch"
            text = victim.read_text(encoding="utf-8")
            # Change one context line: the patch no longer matches pret's file.
            text = re.sub(r"(?m)^ (\S.*)$", lambda m: " " + m.group(1) + " /* drifted */", text, count=1)
            victim.write_text(text, encoding="utf-8")
            r = run_bootstrap(tree, "--patches", str(broken_dir))
            clear = (r.returncode != 0 and "0004-board-hooks.patch no longer applies" in r.stdout
                     and "patch failed" in r.stdout)
            step("a patch that no longer applies stops the bootstrap and names it", clear,
                 "" if clear else r.stdout)
            if clear:
                print("  " + "\n  ".join(line for line in r.stdout.splitlines()
                                         if line.startswith(("error:", "upstream_bootstrap:"))))

        r = run_bootstrap(tree)
        back = r.returncode == 0 and not compare(tree, args.rev)
        step("after that failure, the next run brings the tree back", back, "" if back else r.stdout)

        with tempfile.TemporaryDirectory(prefix="pinball-upstream-older-") as older:
            older_dir = Path(older)
            for p in PATCHES.iterdir():
                shutil.copy2(p, older_dir / p.name)
            (older_dir / "0009-stale.patch").write_text(
                "diff --git a/src/platform/zz_stale.c b/src/platform/zz_stale.c\n"
                "new file mode 100644\n--- /dev/null\n+++ b/src/platform/zz_stale.c\n"
                "@@ -0,0 +1 @@\n+int zz_stale;\n", encoding="utf-8")
            r1 = run_bootstrap(tree, "--patches", str(older_dir))
            made = (tree / "src/platform/zz_stale.c").exists()
            r2 = run_bootstrap(tree)
            gone = (r1.returncode == 0 and made and r2.returncode == 0
                    and not compare(tree, args.rev))
            step("a file an earlier series made is gone after the next series", gone,
                 "" if gone else r1.stdout + r2.stdout)
    finally:
        if tmp and not args.keep:
            shutil.rmtree(tmp, ignore_errors=True)
        elif tmp:
            print("upstream_patches: tree kept at %s" % tree)
    print("upstream_patches: check %s" % ("passed" if ok else "FAILED"))
    return 0 if ok else 1


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest="cmd", required=True)
    w = sub.add_parser("write", help="rewrite patches/pokepinballrs/ from this repository")
    w.add_argument("--rev", default="HEAD", help="the commit to diff against the pinned one")
    c = sub.add_parser("check", help="prove the series against a clean fetch")
    c.add_argument("--rev", default="HEAD", help="the commit the tree must equal")
    c.add_argument("--dir", type=Path, help="bootstrap there (reused) instead of a temporary folder")
    c.add_argument("--keep", action="store_true", help="keep the temporary tree")
    args = ap.parse_args()
    return cmd_write(args) if args.cmd == "write" else cmd_check(args)


if __name__ == "__main__":
    sys.exit(main())
