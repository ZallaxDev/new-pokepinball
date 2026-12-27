#!/usr/bin/env python3
"""Make the decompilation tree the port builds on: pinned pret/pokepinballrs plus our patches.

    switch_port/scripts/upstream_bootstrap.py              # -> build/upstream
    switch_port/scripts/upstream_bootstrap.py --dir D      # somewhere else
    switch_port/scripts/upstream_bootstrap.py --clean      # also delete untracked files there

1. Reads upstream.lock and fetches exactly that commit of pret/pokepinballrs into the
   tree (a shallow fetch of one commit; nothing else of pret's history).
2. Makes the files listed in patches/pokepinballrs/crlf-to-lf.txt end their lines in LF
   (pret keeps some with CRLF; this repository has them normalized) and deletes the
   files listed in deleted.txt. Both lists hold paths only, never content.
3. Applies patches/pokepinballrs/*.patch in name order (git apply).
4. In the public repository, which has no decompilation of its own, copies its own
   folders (OVERLAY: switch_port/, android_port/, 3ds_port/, ios_port/, macos_port/) into the tree, and the
   notices that the credits screen is made from (NOTICES), so that
   their relative paths (switch_port's ROOT := ..) find the decompilation as they do
   here. Every run copies them again and removes the files a previous run copied that
   are gone; what was built there (build/ folders) stays. Here, where the
   decompilation is this repository itself, there is nothing to copy (--overlay forces it).

Running it again does nothing when the tree is already the pinned commit with this
series in place. Otherwise (another commit, another series, files edited there) it
resets the tracked files to the pinned commit, removes the files an earlier series had
made, and applies the series again; build outputs, being untracked, are kept unless
--clean. A patch that no longer applies stops it with the patch's name and git's
reason, and the next run starts again from the pinned commit.

The tree is generated: do not keep work there. Baserom, graphics and sound come from
pret's own repository; nothing of the game's data is in this repository's patches.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import shutil
import stat
import subprocess
import sys
from pathlib import Path, PurePosixPath

try:
    import tomllib
except ImportError:  # Python < 3.11
    sys.exit("upstream_bootstrap: needs Python 3.11 or newer (tomllib)")

ROOT = Path(__file__).resolve().parents[2]
LOCK = ROOT / "upstream.lock"
PATCHES = ROOT / "patches" / "pokepinballrs"
EOL_LIST = "crlf-to-lf.txt"
DELETED_LIST = "deleted.txt"
MARKER = "pinball-bootstrap"  # inside .git, so that it is not a file of the tree
OWNED = "pinball-upstream"     # inside .git: this script made the tree
OVERLAY = ["switch_port", "android_port", "3ds_port", "ios_port", "macos_port"]
NOTICES = ["NOTICE.md", "MODELS.md", "LICENSE-PORT.md", "PROVENANCE.md", "upstream.lock", "licenses"]  # (CREDITS_SOURCES, in the Makefile)
OVERLAY_LIST = "pinball-overlay.json"  # inside .git: the files the last overlay copied
OVERLAY_SKIP = {"build", "deps", ".gradle", "__pycache__", "local.mk", "local.properties"}


def fail(message: str) -> None:
    sys.exit("upstream_bootstrap: " + message)


def clean_env() -> dict[str, str]:
    """The environment without the variables that point git at another repository
    (GIT_DIR, GIT_WORK_TREE, GIT_INDEX_FILE...), as a git hook would have them set."""
    names = subprocess.run(["git", "rev-parse", "--local-env-vars"], text=True,
                           stdout=subprocess.PIPE, check=True).stdout.split()
    return {k: v for k, v in os.environ.items() if k not in names}


ENV = clean_env()


def git(tree: Path, *args: str, check: bool = True, quiet: bool = False) -> subprocess.CompletedProcess:
    cmd = ["git", "-c", "core.autocrlf=false", "-c", "advice.detachedHead=false", *args]
    if not quiet:
        print("+ git " + " ".join(args), flush=True)
    return subprocess.run(cmd, cwd=tree, check=check, text=True, env=ENV,
                          stdout=subprocess.PIPE if quiet else None,
                          stderr=subprocess.PIPE if quiet else None)


def read_lock() -> tuple[str, str]:
    try:
        lock = tomllib.loads(LOCK.read_text(encoding="utf-8"))["pokepinballrs"]
        return lock["repository"], lock["commit"]
    except (OSError, KeyError, tomllib.TOMLDecodeError) as e:
        fail("cannot read %s: %s" % (LOCK, e))


def path_list(f: Path) -> list[str]:
    if not f.exists():
        return []
    return [line for line in f.read_text(encoding="utf-8").splitlines()
            if line and not line.startswith("#")]


class Series:
    def __init__(self, patch_dir: Path, commit: str):
        self.patches = sorted(patch_dir.glob("*.patch"))
        if not self.patches:
            fail("no patches in %s" % patch_dir)
        self.eol = path_list(patch_dir / EOL_LIST)
        self.deleted = path_list(patch_dir / DELETED_LIST)
        self.created = created_by(self.patches)
        h = hashlib.sha256()
        h.update(commit.encode() + b"\0")
        h.update("\n".join(self.eol).encode() + b"\0")
        h.update("\n".join(self.deleted).encode() + b"\0")
        for p in self.patches:
            h.update(p.name.encode() + b"\0")
            h.update(p.read_bytes() + b"\0")
        self.digest = h.hexdigest()


def created_by(patches: list[Path]) -> list[str]:
    out = []
    for p in patches:
        lines = p.read_text(encoding="utf-8", errors="replace").splitlines()
        for i, line in enumerate(lines):
            if line == "--- /dev/null" and i + 1 < len(lines) and lines[i + 1].startswith("+++ b/"):
                # git ends the name with a tab when it has a space in it
                out.append(lines[i + 1][6:].removesuffix("\t"))
    return out


def head(tree: Path) -> str:
    if not (tree / ".git").is_dir():
        return ""
    r = git(tree, "rev-parse", "--verify", "-q", "HEAD", check=False, quiet=True)
    return r.stdout.strip() if r.returncode == 0 else ""


def file_state(f: Path) -> str:
    executable = bool(f.stat().st_mode & stat.S_IXUSR)
    return hashlib.sha1(f.read_bytes()).hexdigest() + ("+x" if executable else "")


def manifest(tree: Path, series: Series) -> dict[str, str]:
    """{path: sha1, +x when executable} of the decompilation's files as they are now."""
    tracked = git(tree, "ls-files", "-z", quiet=True).stdout.split("\0")
    out = {}
    for rel in sorted(set(filter(None, tracked)) | set(series.created)):
        f = tree / rel
        if f.is_file() and not f.is_symlink():
            out[rel] = file_state(f)
    return out


def read_marker(tree: Path) -> dict:
    try:
        state = json.loads((tree / ".git" / MARKER).read_text(encoding="utf-8"))
        return state if isinstance(state, dict) else {}
    except (OSError, ValueError):
        return {}


def write_marker(tree: Path, state: dict) -> None:
    (tree / ".git" / MARKER).write_text(json.dumps(state, indent=0, sort_keys=True) + "\n",
                                        encoding="utf-8")


def in_place(tree: Path, commit: str, series: Series) -> bool:
    state = read_marker(tree)
    if head(tree) != commit or state.get("digest") != series.digest:
        return False
    # The series is the same; check that nobody edited the tree since.
    changed = [rel for rel, want in state.get("files", {}).items()
               if not (tree / rel).is_file() or file_state(tree / rel) != want]
    changed += [rel for rel in series.deleted if (tree / rel).exists()]
    if changed:
        print("upstream_bootstrap: %d files were changed after the patches were applied "
              "(%s%s); resetting the tree" % (len(changed), ", ".join(changed[:5]),
                                              ", ..." if len(changed) > 5 else ""), flush=True)
        return False
    return True


def prepare(tree: Path) -> None:
    git_dir = tree / ".git"
    if git_dir.exists() or git_dir.is_symlink():
        if not git_dir.is_dir() or not (git_dir / OWNED).exists():
            fail("%s is a git tree this script did not make; it resets trees, so it will "
                 "not touch that one. Give another --dir." % tree)
    elif tree.exists() and any(tree.iterdir()):
        fail("%s exists and is not empty; give another --dir" % tree)
    else:
        tree.mkdir(parents=True, exist_ok=True)
        git(tree, "init", "-q")
        (git_dir / OWNED).write_text("made by switch_port/scripts/upstream_bootstrap.py\n")


def fetch(tree: Path, repo: str, commit: str) -> None:
    if git(tree, "cat-file", "-e", commit + "^{commit}", check=False, quiet=True).returncode != 0:
        r = git(tree, "fetch", "-q", "--depth", "1", repo, commit, check=False)
        if r.returncode != 0:
            fail("cannot fetch %s from %s" % (commit, repo))
    git(tree, "checkout", "-q", "--force", "--detach", commit)


def stale(name: str, rel: str, why: str) -> None:
    fail("%s lists %s, %s: regenerate the series (switch_port/scripts/upstream_patches.py "
         "write)" % (name, rel, why))


def remove_file(tree: Path, rel: str) -> None:
    f = tree / rel
    f.unlink(missing_ok=True)
    for d in f.parents:  # and the folders it leaves empty
        if d == tree:
            break
        try:
            d.rmdir()
        except OSError:
            break


def overlay_files() -> list[str]:
    """This repository's files under OVERLAY, and NOTICES, but for build outputs and local settings."""
    out = []
    for name in OVERLAY + NOTICES:
        top = ROOT / name
        if top.is_file():
            out.append(name)
        if not top.is_dir():
            continue
        for d, dirs, files in os.walk(top):
            dirs[:] = sorted(x for x in dirs if x not in OVERLAY_SKIP)
            out += [(Path(d) / f).relative_to(ROOT).as_posix() for f in files if f not in OVERLAY_SKIP]
    return sorted(out)


def sync_overlay(tree: Path) -> None:
    files = overlay_files()
    listing = tree / ".git" / OVERLAY_LIST
    try:
        before = json.loads(listing.read_text(encoding="utf-8"))
        before = [p for p in before if isinstance(p, str)] if isinstance(before, list) else []
    except (OSError, ValueError):
        before = []
    keep = set(files)
    for rel in before:
        parts = PurePosixPath(rel).parts
        if rel in keep or not parts or parts[0] not in OVERLAY + NOTICES or ".." in parts:
            continue
        remove_file(tree, rel)
    copied = 0
    for rel in files:
        src, dst = ROOT / rel, tree / rel
        if dst.is_file() and not dst.is_symlink() and dst.stat().st_size == src.stat().st_size \
                and dst.read_bytes() == src.read_bytes():
            continue  # unchanged: its time stays, so make builds nothing again
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.unlink(missing_ok=True)
        shutil.copy2(src, dst)
        copied += 1
    listing.write_text(json.dumps(files, indent=0) + "\n", encoding="utf-8")
    print("upstream_bootstrap: %s and the notices copied into the tree (%d files, %d changed)"
          % (", ".join(n + "/" for n in OVERLAY if (ROOT / n).is_dir()), len(files), copied))


def bootstrap(tree: Path, clean: bool, patch_dir: Path, overlay: bool) -> int:
    repo, commit = read_lock()
    series = Series(patch_dir, commit)
    if not clean and in_place(tree, commit, series):
        print("upstream_bootstrap: pret/pokepinballrs %s with %d patches already in place at %s"
              % (commit[:12], len(series.patches), tree))
        if overlay:
            sync_overlay(tree)
        return 0

    prepare(tree)
    # Files made by the series applied before (or half applied) are untracked after the
    # reset: take them away, with this series' own, so that nothing stale is built and
    # the patches apply. Other untracked files (build outputs) stay.
    made = set(read_marker(tree).get("created", [])) | set(series.created)
    write_marker(tree, {"created": sorted(made)})  # kept if a patch fails below
    fetch(tree, repo, commit)
    git(tree, "reset", "-q", "--hard", commit)
    if clean:
        git(tree, "clean", "-q", "-fdx")
    else:
        for rel in sorted(made):
            if git(tree, "ls-files", "--error-unmatch", "--", rel, check=False,
                   quiet=True).returncode != 0:
                remove_file(tree, rel)

    for rel in series.eol:
        f = tree / rel
        if not f.is_file():
            stale(EOL_LIST, rel, "which the pinned commit does not have")
        data = f.read_bytes()
        if b"\r\n" not in data:
            stale(EOL_LIST, rel, "which has no CRLF line ends at the pinned commit")
        f.write_bytes(data.replace(b"\r\n", b"\n"))
    for rel in series.deleted:
        if not (tree / rel).is_file():
            stale(DELETED_LIST, rel, "which the pinned commit does not have")
        remove_file(tree, rel)
    for p in series.patches:
        r = git(tree, "apply", "--whitespace=nowarn", str(p), check=False)
        if r.returncode != 0:
            fail("%s no longer applies to pret/pokepinballrs %s (git's reason above). The tree "
                 "is left half patched; fix the patch or regenerate the series "
                 "(switch_port/scripts/upstream_patches.py write) and run this again."
                 % (p.name, commit[:12]))
    write_marker(tree, {"digest": series.digest, "created": sorted(series.created),
                        "files": manifest(tree, series)})
    print("upstream_bootstrap: pret/pokepinballrs %s, %d files to LF, %d deleted, %d patches -> %s"
          % (commit[:12], len(series.eol), len(series.deleted), len(series.patches), tree))
    if overlay:
        sync_overlay(tree)
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--dir", type=Path, default=ROOT / "build" / "upstream",
                    help="where the tree goes (default: build/upstream)")
    ap.add_argument("--clean", action="store_true",
                    help="start again from the pinned commit and delete untracked files there")
    ap.add_argument("--overlay", action="store_true", default=None,
                    help="copy switch_port/, android_port/, 3ds_port/ and the notices into the tree (the default "
                         "where this repository has no decompilation of its own, as the public one)")
    ap.add_argument("--no-overlay", dest="overlay", action="store_false", help=argparse.SUPPRESS)
    ap.add_argument("--patches", type=Path, default=PATCHES, help=argparse.SUPPRESS)
    args = ap.parse_args()
    if args.overlay is None:
        args.overlay = not (ROOT / "src").is_dir()
    tree = args.dir.resolve()
    if tree == ROOT or ROOT.is_relative_to(tree):
        fail("refusing to use %s: it holds this repository" % tree)
    return bootstrap(tree, args.clean, args.patches.resolve(), args.overlay)


if __name__ == "__main__":
    sys.exit(main())
