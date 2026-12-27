#!/usr/bin/env python3
"""Refuse to publish anything that must not leave the maintainer's machine: the
game's data, packs made from it, secrets and paths of a computer.

    switch_port/scripts/release_audit.py --repo DIR             # a repository tree
    switch_port/scripts/release_audit.py PACKAGE...             # built packages
    switch_port/scripts/release_audit.py --repo DIR PACKAGE... --rom pokepinballrs.gba --deep --json out.json

DIR is the public repository (a clone or an exported folder); PACKAGE is what a
release hands out: the Windows ZIP, the Linux AppImage, the Android APK, the
Switch NRO (its program and the files of its RomFS), or one of the game's .pack
files. Every file inside a package is checked as a file of its own.

What fails, everywhere:

* a ROM or anything that starts like one (the cartridge's header), its SHA-1;
* a file of a kind that is never public: ROMs and patches to them, saves,
  packs, the 3D models, programs, archives, the GBA build's converted art, keys;
* a pack made from the game: game.pack (the import's output), intro.pack,
  boards.pack (pictures of the game) and room.pack (a moment of a board), dex.pack and models.pack (the models are
  downloaded by the game, never shipped). menu.pack and sfx.pack pass when they
  are, byte for byte, what menu_pack.py and sfx_pack.py make from the pictures
  and sounds git tracks here;
* a path of a computer (home folders, Windows profiles), an address of a local
  network, and what looks like a token or a private key (in a package, the
  paths a toolchain's prebuilt libraries carry are allowed: TOOLCHAIN_PATH);
* a .blend that holds a path of a computer, or a picture, sound or font packed in it;
* with --rom: any file holding a run of the ROM's own bytes (sampled windows,
  a few hundred bytes of chance allowed);
* with --deep (needs --rom, a Linux import build, build/host-import, and the
  models.pack models.lock names, as MODELS_PACK=FILE or from `make models`):
  scripts/audit_rom.sh on every program and pack, which also finds the ROM's
  art unpacked, converted to the port's colours, and what the import makes.

In a repository tree, also:

* media (pictures, sounds, fonts, models, .blend) whose origin PROVENANCE.md
  does not declare: each one must be named there, by its path or a pattern of
  its kind (`dir/*.png`, `dir/{a,b}.png`), in backquotes; a folder is not enough.

In a package, also:

* a program that is not an import build (ROM_DATA=import): such a program
  carries the address the game downloads the models from (models.lock), a build
  with the game's data does not. Every program is judged so but the libraries
  LIBRARIES names and the AppImage's runtime. An embed build's programs and packs are never
  public;
* a program built for tests: it says so (TEST_BUILD).

Where this tree has a module of its own for the official packages
(switch_port/online/, which not every tree has), its audit_rules.py adds what may
not be seen of it, in a tree and in a package. --official: the packages are those
of an official release, and have to have it, whole.

Exit status: 0 clean, 1 findings (or warnings with --strict), 2 a target that
cannot be read or a check that could not run. --json FILE writes every finding
and warning for a release script (with "error" set on status 2).
"""

from __future__ import annotations

import argparse
import dataclasses
import fnmatch
import gzip
import hashlib
import importlib.util
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import zipfile
from pathlib import Path, PurePosixPath

HERE = Path(__file__).resolve().parent
PORT = HERE.parent
ROOT = PORT.parent

# ── Shared with the export's own scan ────────────────────────────────────

# Never public, whatever an allow-list says.
NEVER = [
    "*.gba", "*.agb", "*.xdelta", "*.ips", "*.bps", "*.ups", "*.sav", "*.srm",  # ROMs, saves
    "*.pack", "*.glb", "*.gltf", "*.bin",                              # packs, models, dumps
    "*.nro", "*.nacp", "*.nso", "*.elf", "*.apk", "*.aab", "*.exe", "*.dll", "*.so", "*.a", "*.o",
    "*.zip", "*.7z", "*.tar", "*.gz", "*.AppImage",                    # builds
    "*.nsp", "*.xci", "*.nca", "*.3dsx", "*.cia", "*.jar",             # other consoles' packages
    "*.gbapal", "*.1bpp", "*.4bpp", "*.8bpp", "*.lz", "*.rl",          # the GBA build's converted art
    "*.jks", "*.keystore", "*.p12", "*.pem", "*.key", "*.keys", ".env", "*.env", "local.properties",
    "keystore.properties", "google-services.json", "id_rsa*", "id_ed25519*", ".netrc",
    "**/build/**", "build/**", "**/__pycache__/**", "*.pyc",
]
# Paths of a computer: home folders, Windows profiles, mounted disks.
# (Written with one-letter classes, `hom[e]`, so that this file does not match itself.)
LOCAL_PATH = re.compile(r"/home/[a-z_][a-z0-9_.-]*/|/var/hom[e]/|/roo[t]/|/Users/[A-Za-z][^/\s]*/"
                        r"|[A-Za-z]:[\\/]+Users[\\/]|~/Docume[n]|\$HOME/Docume[n]|/mnt/[a-z]")
# Addresses of a local network.
LAN = re.compile(r"\b(?:192\.168|10\.\d{1,3}|172\.(?:1[6-9]|2\d|3[01]))\.\d{1,3}\.\d{1,3}\b")
# What looks like a secret: private keys and the tokens of the common services.
SECRET = re.compile(r"-----BEGIN [A-Z ]*PRIVATE KEY-----|\bgh[pousr]_[A-Za-z0-9]{30,}|\bgithub_pat_[A-Za-z0-9_]{40,}"
                    r"|\bAKIA[0-9A-Z]{16}\b|\bxox[abprs]-[A-Za-z0-9-]{10,}|\bAIza[0-9A-Za-z_-]{30,}"
                    r"|\bsk-(?:[a-z]{2,8}-)?[A-Za-z0-9_-]{32,}|\bglpat-[A-Za-z0-9_-]{20,}|\bnpm_[A-Za-z0-9]{36}\b"
                    r"|(?i:store_?password|key_?password)\s*[=:]\s*[\"'][^\"'$\s{]{4,}[\"']")


def glob_regex(pattern: str) -> re.Pattern:
    """A path pattern: `*` and `?` within a name, `**` across folders."""
    out, i = "", 0
    while i < len(pattern):
        if pattern.startswith("**/", i):
            out += "(?:.*/)?"
            i += 3
        elif pattern.startswith("**", i):
            out += ".*"
            i += 2
        elif pattern[i] == "*":
            out += "[^/]*"
            i += 1
        elif pattern[i] == "?":
            out += "[^/]"
            i += 1
        else:
            out += re.escape(pattern[i])
            i += 1
    return re.compile(out + r"\Z")


_NEVER = [glob_regex(p) for p in NEVER]

# Files of a never-public kind that are public all the same, by their whole path
# in the repository (a copy elsewhere, or inside a package, is still refused).
# Each one's origin is in PROVENANCE.md.
DECLARED = {
    # The Littleroot background's triangles, from Emerald 3DS (CC BY-NC-SA 4.0):
    # floats, compressed; its README.md says what they hold, littleroot.py makes them.
    "switch_port/assets/littleroot/mesh.bin.gz",
}


def never(path: str) -> bool:
    if path in DECLARED:
        return False
    name = PurePosixPath(path).name
    return any(r.match(path) or r.match(name) for r in _NEVER)


class RomIndex:
    """Sampled 32-byte windows of the ROM, to find its raw bytes copied into a file: every
    8th window is indexed, so a copied run of 40 bytes is found when its indexed window has
    6 distinct bytes or more. Windows with fewer (padding, fills, much of the 4bpp art
    with few colours and of the tilemaps) and counting tables are ignored on both sides: a
    copy made only of those is not seen. Nor is the ROM's data in another form: converted
    into a PNG, compressed, or written out as text (--deep looks for the art converted;
    the allow-lists keep the rest out). Measured over the ROM's data, its padding left
    out: 46 in 48 random 4 KB pieces are found, 100 in 100 of 32 KB."""

    K = 32
    STRIDE = 8
    TOLERANCE = 256  # copied bytes a file may share by chance (a small constant table)

    def __init__(self, rom: bytes):
        self.hashes = {hash(rom[o:o + self.K]) for o in range(0, len(rom) - self.K + 1, self.STRIDE)
                       if self.interesting(rom[o:o + self.K])}

    @staticmethod
    def interesting(window: bytes) -> bool:
        if len(set(window)) < 6:
            return False
        # Counting tables (0, 1, 2... as bytes, 16-bit or 32-bit words, maybe after a few
        # zeros): any program may hold one, a compressor's or a font's, and so does the ROM.
        for size, fmt in ((1, "32B"), (2, "<16H"), (4, "<8I")):
            words = struct.unpack(fmt, window)
            steps = {(b - a) % (1 << (8 * size)) for a, b in zip(words, words[1:])}
            if len(steps) <= (2 if size == 4 else 3):
                return False
        return True

    def copied_bytes(self, data: bytes) -> int:
        hits, last, k, hashes = 0, -self.K, self.K, self.hashes
        for off in range(0, len(data) - k + 1):
            window = data[off:off + k]
            if hash(window) in hashes and self.interesting(window):
                hits += min(k, off - last)
                last = off
        return hits


def blend_bytes(data: bytes) -> bytes | None:
    """A .blend's own bytes (Blender compresses them with zstd), or None if it is not one."""
    if data[:4] == b"\x28\xb5\x2f\xfd":
        try:
            from compression import zstd  # Python 3.14
        except ImportError:
            raise PackageError("needs Python 3.14 (compression.zstd) to read a compressed .blend")
        try:
            data = zstd.decompress(data)
        except zstd.ZstdError:
            return None
    return data if data[:7] == b"BLENDER" else None


# ── This audit's own rules ───────────────────────────────────────────────

# The cartridge: the start of the logo every GBA header carries (at 0x04), and the
# SHA-1 of the ROM the decompilation builds.
GBA_LOGO = bytes.fromhex("24FFAE51699AA2213D84820A84E409AD")
ROM_SHA1 = {"9fec81ce2c5df589e0371a0bf2f92a5fe8db730b"}
# Packs, by their first bytes.
PACK_MAGIC = {
    b"PINBALLR": "game.pack: the game's data, made from the ROM on the player's device",
    b"PINBALLM": "models.pack or models-gb.pack: the 3D Pokémon, downloaded by the game and never shipped",
    b"IPK1": "intro.pack: the intro's pictures, recorded from the ROM",
}
# Packs that hold the game's pictures, by name (boards.pack is a menu-style pack).
GAME_PACKS = {"game.pack", "intro.pack", "boards.pack", "room.pack", "dex.pack", "models.pack", "models-gb.pack"}
OUR_PACKS = {b"FMP1": ("menu.pack", PORT / "art/menu/png", ".png", "menu_pack.py"),
             b"NXS1": ("sfx.pack", PORT / "art/sfx", ".wav", "sfx_pack.py")}
MEDIA = {".png", ".jpg", ".jpeg", ".gif", ".webp", ".bmp", ".tga", ".ico", ".icns", ".svg", ".psd", ".xcf",
         ".kra", ".wav", ".ogg", ".mp3", ".flac", ".opus", ".mid", ".midi", ".aif", ".aiff", ".mp4", ".webm",
         ".ttf", ".otf", ".woff", ".woff2", ".blend", ".glb", ".gltf", ".fbx", ".obj", ".dae", ".tif", ".tiff",
         ".exr", ".hdr", ".dds", ".ktx", ".ktx2", ".pdf", ".m4a", ".aac", ".mod", ".xm", ".s3m", ".it", ".avif",
         ".heic", ".jxl", ".qoi", ".pcx"}
# Media inside a .blend, packed into it: pictures (PNG, JPEG, OpenEXR, WebP, TIFF, Radiance,
# DDS, BMP with its header's sizes), sounds (WAV, Ogg, FLAC) and fonts (OpenType, TrueType).
PACKED_IMAGE = re.compile(rb"\x89PNG\r\n\x1a\n|\xff\xd8\xff[\xc0-\xfe]|\x76\x2f\x31\x01..\x00\x00"
                          rb"|RIFF....(?:WEBPVP8|WAVEfmt )|II\x2a\x00|MM\x00\x2a|#\?RADIANCE|DDS \x7c\x00\x00\x00"
                          rb"|BM....\x00\x00\x00\x00....(?:\x28|\x6c|\x7c)\x00\x00\x00|OggS\x00\x02|fLaC\x00"
                          rb"|OTTO\x00|\x00\x01\x00\x00\x00[\x05-\x20]\x00[\x40-\x80]", re.DOTALL)
PROVENANCE = "PROVENANCE.md"
# Paths of the computers that built the toolchains' own prebuilt libraries (their
# assertions' file names), linked into a program: not ours, and allowed in packages only.
TOOLCHAIN_PATH = re.compile(r"/home/[a-z]+/projects/devkitpro/pacman-packages/")


@dataclasses.dataclass
class Finding:
    target: str  # the repository or package
    path: str    # the file in it
    rule: str
    detail: str = ""


def module_rules():
    """The rules of the official packages' module, or None in a tree without it. The
    repository that has the export's rules has it: there, not finding them is an error."""
    path = PORT / "online/scripts/audit_rules.py"
    if not path.is_file():
        if (ROOT / "public-manifest.toml").exists() or path.parent.parent.is_dir():
            raise PackageError("no %s: the module's rules cannot be applied" % path.relative_to(ROOT))
        return None
    spec = importlib.util.spec_from_file_location("audit_rules", path)
    rules = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(rules)
    return rules


def game_version() -> str:
    return re.search(r"^GAME_VERSION := (\S+)$", (PORT / "product.mk").read_text(encoding="utf-8"), re.M)[1]


class Audit:
    def __init__(self, rom: Path | None, deep: bool, official: bool = False):
        self.rules = module_rules()
        self.official = official
        if official and self.rules is None:
            raise PackageError("--official: this tree does not have the official packages' module")
        self.findings: list[Finding] = []
        self.warnings: list[Finding] = []
        self.checked = 0
        self.rom = rom
        self.index = None
        if rom is not None:
            print("release_audit: indexing the ROM's windows...", flush=True)
            self.index = RomIndex(rom.read_bytes())
        self.deep = deep
        self.deep_files: list[Path] = []
        self.models_url = self._models_url()
        self.made_packs: dict[str, bytes | str] = {}

    @staticmethod
    def _models_url() -> bytes | None:
        lock = PORT / "models.lock"
        if lock.is_file():
            m = re.search(r"^url (\S+)", lock.read_text(encoding="utf-8"), re.M)
            if m:
                return m.group(1).encode("ascii")
        return None

    def add(self, target: str, path: str, rule: str, detail: str = "") -> None:
        self.findings.append(Finding(target, path, rule, detail))

    def warn(self, target: str, path: str, rule: str, detail: str = "") -> None:
        self.warnings.append(Finding(target, path, rule, detail))

    # Checks on one file, wherever it is.
    def file(self, target: str, path: str, data: bytes, package: bool) -> None:
        self.checked += 1
        name = PurePosixPath(path).name
        if len(data) >= 0x14 and data[4:4 + len(GBA_LOGO)] == GBA_LOGO:
            self.add(target, path, "gba-rom", "a cartridge's header")
        elif GBA_LOGO in data:
            self.add(target, path, "gba-rom", "a cartridge's header inside it")
        if len(data) in (4 << 20, 8 << 20, 16 << 20, 32 << 20) and hashlib.sha1(data).hexdigest() in ROM_SHA1:
            self.add(target, path, "gba-rom", "the game's ROM")
        for magic, what in PACK_MAGIC.items():
            if data.startswith(magic):
                self.add(target, path, "game-pack", what)
        if package and name in GAME_PACKS and not any(data.startswith(m) for m in PACK_MAGIC):
            self.add(target, path, "game-pack", "%s holds the game's pictures or models" % name)
        if package and data[:4] in OUR_PACKS and name not in GAME_PACKS:
            self.our_pack(target, path, data)
        if path.endswith(".blend"):
            self.blend(target, path, data)
        else:
            self.text(target, path, data, package)
        if self.index is not None:
            n = self.index.copied_bytes(data)
            if n > RomIndex.TOLERANCE:
                self.add(target, path, "rom-bytes", "%d bytes copied from the ROM" % n)
            elif n:
                self.warn(target, path, "rom-bytes", "%d bytes in common with the ROM (allowed: %d)"
                          % (n, RomIndex.TOLERANCE))

    def text(self, target: str, path: str, data: bytes, package: bool) -> None:
        """Paths, addresses and secrets, in text files and in the strings of binaries."""
        text = data.decode("latin-1")
        for rule, rx in (("local-path", LOCAL_PATH), ("local-address", LAN), ("secret", SECRET)):
            lines: set[int] = set()
            for m in rx.finditer(text):
                if package and rule == "local-path" and TOOLCHAIN_PATH.match(text, m.start()):
                    continue
                line = text.count("\n", 0, m.start()) + 1
                if line in lines:
                    continue
                lines.add(line)
                shown = m.group(0) if rule != "secret" else m.group(0)[:8] + "..."
                self.add(target, "%s:%d" % (path, line), rule, shown)
                if len(lines) == 3:  # enough to show what it is
                    break

    def blend(self, target: str, path: str, data: bytes) -> None:
        raw = blend_bytes(data)
        if raw is None:
            self.add(target, path, "blend", "not a .blend that can be read")
            return
        m = PACKED_IMAGE.search(raw)
        if m:
            self.add(target, path, "blend-packed-media", "a picture, sound or font packed at byte %d" % m.start())
        text = raw.decode("latin-1")
        for rule, rx in (("local-path", LOCAL_PATH), ("local-address", LAN), ("secret", SECRET)):
            m = rx.search(text)
            if m:
                self.add(target, path, rule, repr(text[max(0, m.start() - 20):m.end() + 30]))

    def our_pack(self, target: str, path: str, data: bytes) -> None:
        """menu.pack and sfx.pack: the very bytes their script makes from the files git
        tracks here (another commit's pack fails too: audit what that commit built)."""
        kind, folder, suffix, script = OUR_PACKS[data[:4]]
        made = self.made_packs.get(kind)
        if made is None:
            made = self.made_packs[kind] = make_our_pack(folder, suffix, script)
        if isinstance(made, str):
            self.warn(target, path, "pack", "%s not checked: %s" % (kind, made))
        elif made != data:
            self.add(target, path, "game-pack", "not the %s this repository's %s make (%s): something else "
                     "is in it" % (kind, folder.relative_to(ROOT), script))

    # A repository tree.
    def repo(self, root: Path) -> None:
        target = str(root)
        names = repo_files(root)
        declared = provenance(root)
        if declared is None:
            self.add(target, PROVENANCE, "provenance", "missing: media cannot be checked")
            declared = []
        for name in names:
            data = (root / name).read_bytes()
            if name in DECLARED:
                # Checked for what it holds, not as it is compressed: it must unpack
                # to whole vertices (8 floats each), and those bytes are scanned.
                try:
                    data = gzip.decompress(data)
                except (OSError, EOFError):
                    data = b""
                if not data or len(data) % 32:
                    self.add(target, name, "declared", "not the compressed vertices DECLARED names")
            if never(name):
                self.add(target, name, "never-public", "a kind of file that is never public")
            suffix = PurePosixPath(name).suffix.lower()
            if suffix in MEDIA and not any(match(p, name) for p in declared):
                self.add(target, name, "media-origin", "%s does not declare where it comes from" % PROVENANCE)
            self.file(target, name, data, package=False)
            if self.rules is not None:
                shown = blend_bytes(data) or data if name.endswith(".blend") else data
                for where, rule, what in self.rules.leaks(name, shown):
                    if rule != "module-hook":  # (the export's: a clone may be behind this tree)
                        self.add(target, where, rule, what)

    # A package.
    def package(self, path: Path) -> None:
        target = str(path)
        try:
            with tempfile.TemporaryDirectory(prefix="release_audit.") as work:
                members = open_package(path, Path(work))
                programs = 0
                if self.rules is not None:
                    ours = [n for n, d in members if is_program(d) and is_ours(n, d)]
                    found, says = self.rules.package(target, members, ours, self.official, game_version())
                    for name, rule, what in found:
                        self.add(target, name, rule, what)
                    for line in says:
                        print("release_audit: official: %s: %s" % (path.name, line), flush=True)
                for name, data in members:
                    self.file(target, name, data, package=True)
                    if never_in_package(name):
                        self.add(target, name, "never-public", "never in a package")
                    if is_program(data):
                        programs += 1
                        self.program(target, name, data)
                    if self.deep and (is_program(data) or name.endswith(".pack")):
                        out = Path(work) / "deep" / str(len(self.deep_files)) / PurePosixPath(name).name
                        out.parent.mkdir(parents=True)
                        out.write_bytes(data)
                        self.deep_files.append(out)
                if not members:
                    self.add(target, "", "package", "nothing in it")
                print("release_audit: %s: %d files, %d programs" % (path.name, len(members), programs), flush=True)
                if self.deep_files:
                    self.run_deep(target)
        except PackageError as e:
            raise PackageError("%s: %s" % (path, e)) from e

    def program(self, target: str, name: str, data: bytes) -> None:
        """A program of ours must be an import build; the known libraries beside it are not judged."""
        if not is_ours(name, data):
            return
        if TEST_BUILD in data:
            self.add(target, name, "test-build", "built for tests")
        if self.models_url is None:
            self.warn(target, name, "program", "no models.lock here: import build not checked")
        elif self.models_url not in data:
            self.add(target, name, "embed-build", "not an import build (no models' address in it): it "
                     "carries the game's data")

    def run_deep(self, target: str) -> None:
        if self.rom is None:
            raise PackageError("--deep needs --rom")
        host = PORT / "build/host-import/pinballnx"
        if not host.is_file():
            raise PackageError("--deep needs %s (make -C switch_port PLATFORM=host ROM_DATA=import)"
                               % host.relative_to(ROOT))
        models = os.environ.get("MODELS_PACK") or str(PORT / "build/models/models.pack")
        if not Path(models).is_file():
            raise PackageError("--deep needs the models.pack models.lock names: MODELS_PACK=FILE "
                               "(or `make models`, which needs the models' sources)")
        cmd = [str(HERE / "audit_rom.sh"), *map(str, self.deep_files)]
        print("release_audit: deep: audit_rom.sh on %d files" % len(self.deep_files), flush=True)
        proc = subprocess.run(cmd, env={**os.environ, "ROM": str(self.rom.resolve())},
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        tail = proc.stdout.strip().splitlines()[-12:]
        for line in tail:
            print("  audit_rom: " + line)
        for line in proc.stdout.splitlines():
            if line.startswith("NOT CHECKED"):
                self.warn(target, "", "rom-art", line)
        # What it found starts "GAME DATA"; a failure of its own (no compiler, a crash) does not.
        found = [line for line in proc.stdout.splitlines() if line.startswith("GAME DATA")]
        if proc.returncode and not found:
            raise PackageError("audit_rom.sh failed (status %d): %s"
                               % (proc.returncode, tail[-1] if tail else "no output"))
        for line in found:
            self.add(target, "", "rom-art", line.strip())
        self.deep_files.clear()


def make_our_pack(folder: Path, suffix: str, script: str) -> bytes | str:
    """The pack its script makes from the files git tracks in folder (or all of them,
    outside a clone, or where git tracks none: build/upstream is pret's checkout, with
    this folder copied in by the bootstrap); a reason instead when it cannot be made here."""
    if not folder.is_dir():
        return "no %s here" % folder.relative_to(ROOT)
    names = None
    if (ROOT / ".git").exists():
        out = subprocess.run(["git", "-C", str(ROOT), "-c", "core.quotepath=off", "ls-files", "-z", "--",
                              str(folder.relative_to(ROOT))], stdout=subprocess.PIPE)
        if out.returncode == 0:
            names = [ROOT / n for n in out.stdout.decode("utf-8", "surrogateescape").split("\0") if n]
    if not names:
        names = [p for p in folder.iterdir() if p.is_file()]
    with tempfile.TemporaryDirectory(prefix="release_audit.") as work:
        src = Path(work) / "src"
        src.mkdir()
        for n in names:
            if n.parent == folder and n.is_file():
                shutil.copy(n, src / n.name)
        made = subprocess.run([sys.executable, str(HERE / script), str(Path(work) / "out.pack"), str(src)],
                              stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
        if made.returncode:
            return "%s failed: %s" % (script, made.stdout.strip()[-200:])
        return (Path(work) / "out.pack").read_bytes()


def repo_files(root: Path) -> list[str]:
    """What git tracks in a clone; every file of a plain folder (an export)."""
    if (root / ".git").exists():
        out = subprocess.run(["git", "-C", str(root), "-c", "core.quotepath=off", "ls-files", "-z"],
                             check=True, stdout=subprocess.PIPE).stdout
        return sorted(n for n in out.decode("utf-8", "surrogateescape").split("\0")
                      if n and (root / n).is_file())
    return sorted(p.relative_to(root).as_posix() for p in root.rglob("*")
                  if p.is_file() and ".git" not in p.relative_to(root).parts)


def provenance(root: Path) -> list[str] | None:
    """The paths and patterns PROVENANCE.md names in backquotes, `{a,b}` expanded."""
    doc = root / PROVENANCE
    if not doc.is_file():
        return None
    out = []
    for quoted in re.findall(r"`([^`\s]+)`", doc.read_text(encoding="utf-8")):
        # Only a file or a pattern of files of a media kind: a folder named for its code
        # (`android_port/`) declares no picture in it.
        if PurePosixPath(quoted).suffix.lower() not in MEDIA:
            continue
        out += expand_braces(quoted)
    return out


def expand_braces(pattern: str) -> list[str]:
    m = re.search(r"\{([^{}]*)\}", pattern)
    if not m:
        return [pattern]
    return [x for alt in m.group(1).split(",")
            for x in expand_braces(pattern[:m.start()] + alt + pattern[m.end():])]


def match(pattern: str, path: str) -> bool:
    """A declared pattern: a path from the root, or a bare name (matched on the file's name)."""
    if "/" not in pattern:
        return fnmatch.fnmatchcase(PurePosixPath(path).name, pattern)
    return bool(glob_regex(pattern).match(path))


def never_in_package(name: str) -> bool:
    """What a package may carry that a repository may not: its programs and libraries,
    and our own packs. The rest of the never-list holds."""
    base = PurePosixPath(name).name
    if base in GAME_PACKS:
        return False  # reported as game-pack, with why
    if name == "META-INF/com/android/build/gradle/app-metadata.properties":
        return False  # the Android Gradle plugin's versions, in every APK (not a build/ folder)
    allowed = ("*.exe", "*.dll", "*.so", "*.pack", "*.bin", "*.jar", "*.nacp")
    if any(fnmatch.fnmatchcase(base, p) for p in allowed if "/" not in p):
        return False
    return never(name)


def is_program(data: bytes) -> bool:
    return data[:4] in (b"\x7fELF", b"\xcf\xfa\xed\xfe") or data[:2] == b"MZ" or data[0x10:0x14] == b"NRO0"


# Programs that are not the game, by name: libraries linked beside it, and the AppImage's
# runtime. Every other program in a package must be an import build.
LIBRARIES = {"SDL2.dll", "libSDL2.so", "libhidapi.so", "libc++_shared.so"}


# What a build made for tests has in it, and nothing else: such a build takes orders from files.
TEST_BUILD = b"test build: never released"


def is_ours(name: str, data: bytes) -> bool:
    return PurePosixPath(name).name not in LIBRARIES and not name.endswith(":runtime")


# ── Opening packages ─────────────────────────────────────────────────────

class PackageError(Exception):
    pass


def open_package(path: Path, work: Path) -> list[tuple[str, bytes]]:
    data = path.read_bytes()
    name = path.name
    if data[:4] == b"PK\x03\x04":
        with zipfile.ZipFile(path) as z:
            return [(i.filename, z.read(i)) for i in z.infolist() if not i.is_dir()]
    if data[0x10:0x14] == b"NRO0":
        return open_nro(data, name)
    if data[:4] == b"\x7fELF" and (name.endswith(".AppImage") or data[8:11] == b"AI\x02"):
        return open_appimage(path, data, work)
    return [(name, data)]  # one file: a pack, a program


def open_nro(data: bytes, name: str) -> list[tuple[str, bytes]]:
    """The program (its code and data) and its assets: icon, NACP, and every file of the RomFS."""
    size = struct.unpack_from("<I", data, 0x18)[0]
    out = [(name + ":program", data[:size])]
    if data[size:size + 4] != b"ASET":
        return out
    icon, nacp, romfs = (struct.unpack_from("<QQ", data, size + 8 + 16 * i) for i in range(3))
    for label, (off, n) in (("icon.jpg", icon), ("control.nacp", nacp)):
        if n:
            out.append(("%s:%s" % (name, label), data[size + off:size + off + n]))
    if romfs[1]:
        base = size + romfs[0]
        out += [("%s:romfs:/%s" % (name, p), d) for p, d in read_romfs(data[base:base + romfs[1]])]
    return out


def read_romfs(fs: bytes) -> list[tuple[str, bytes]]:
    head = struct.unpack_from("<10Q", fs, 0)
    if head[0] != 0x50:
        raise PackageError("a RomFS this audit cannot read (header %#x)" % head[0])
    dir_meta, file_meta, file_meta_size, file_data = head[3], head[7], head[8], head[9]

    def dir_path(off: int) -> str:
        parts = []
        while off != 0:  # the root is at 0
            parent, _sib, _cd, _cf, _hash, nlen = struct.unpack_from("<6I", fs, dir_meta + off)
            parts.append(fs[dir_meta + off + 24:dir_meta + off + 24 + nlen].decode("utf-8"))
            off = parent
        return "/".join(reversed(parts))

    files, at = [], 0
    while at < file_meta_size:
        parent, _sib, off, n, _hash, nlen = struct.unpack_from("<IIQQII", fs, file_meta + at)
        fname = fs[file_meta + at + 32:file_meta + at + 32 + nlen].decode("utf-8")
        folder = dir_path(parent)
        files.append(((folder + "/" if folder else "") + fname, fs[file_data + off:file_data + off + n]))
        at += 32 + ((nlen + 3) & ~3)
    return files


def elf_end(data: bytes) -> int:
    """Where an ELF's own bytes end: an AppImage's SquashFS follows."""
    if data[4] == 2:  # 64-bit
        shoff, = struct.unpack_from("<Q", data, 0x28)
        shentsize, shnum = struct.unpack_from("<HH", data, 0x3A)
    else:
        shoff, = struct.unpack_from("<I", data, 0x20)
        shentsize, shnum = struct.unpack_from("<HH", data, 0x2E)
    return shoff + shentsize * shnum


def open_appimage(path: Path, data: bytes, work: Path) -> list[tuple[str, bytes]]:
    """The runtime, then every file of its SquashFS: unpacked by unsquashfs or 7-Zip if
    there is one, else by the AppImage's own runtime (our build's, not a stranger's)."""
    end = elf_end(data)
    if data[end:end + 4] != b"hsqs":
        raise PackageError("no SquashFS after the runtime")
    out = [(path.name + ":runtime", data[:end])]
    root = work / "squashfs-root"
    fs = work / "fs.squashfs"
    fs.write_bytes(data[end:])
    tools = [["unsquashfs", "-q", "-n", "-d", str(root), str(fs)], ["7z", "x", "-y", "-o" + str(root), str(fs)]]
    for cmd in tools:
        if shutil.which(cmd[0]):
            ok = subprocess.run(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0
            if ok and root.is_dir() and any(root.iterdir()):
                break
            shutil.rmtree(root, ignore_errors=True)
    else:
        subprocess.run([str(path.resolve()), "--appimage-extract"], cwd=work, check=True,
                       stdout=subprocess.DEVNULL)
    fs.unlink()
    if not root.is_dir():
        raise PackageError("could not unpack its SquashFS")
    for p in sorted(root.rglob("*")):
        if p.is_file() and not p.is_symlink():
            out.append(("%s:%s" % (path.name, p.relative_to(root).as_posix()), p.read_bytes()))
    return out


# ── Command ──────────────────────────────────────────────────────────────

def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("packages", nargs="*", type=Path, help="ZIP, AppImage, APK, NRO or .pack to audit")
    ap.add_argument("--repo", type=Path, action="append", default=[], help="a repository tree to audit")
    ap.add_argument("--strict", action="store_true", help="fail on warnings too")
    ap.add_argument("--rom", type=Path, help="also fail on any run of this ROM's bytes (local use only)")
    ap.add_argument("--deep", action="store_true", help="also run audit_rom.sh on the packages' programs and packs")
    ap.add_argument("--official", action="store_true",
                    help="the packages are an official release's: its module has to be in each one, whole")
    ap.add_argument("--own", action="store_true",
                    help="the packages have the game's data, for their owner's devices (ROM_DATA=embed): "
                         "having it is not told, all the rest is. Never for one to publish")
    ap.add_argument("--json", type=Path, help="write the findings and warnings here")
    args = ap.parse_args(argv)
    if not args.repo and not args.packages:
        ap.error("give --repo DIR or a package")
    if (args.official or args.own) and args.repo:
        ap.error("--official and --own are for packages")
    if args.own and args.rom:
        ap.error("--own has the ROM's bytes: not with --rom")
    if args.deep and not args.rom:
        ap.error("--deep needs --rom")

    if args.json and args.json.exists():
        args.json.unlink()  # never an earlier run's
    try:
        audit = Audit(args.rom, args.deep, args.official)
        for root in args.repo:
            if not root.is_dir():
                raise PackageError("%s is not a folder" % root)
            audit.repo(root.resolve())
        for package in args.packages:
            if not package.is_file():
                raise PackageError("%s is not a file" % package)
            audit.package(package)
    except Exception as e:  # noqa: BLE001  (any target that cannot be read: status 2, never 1)
        print("release_audit: cannot audit: %s: %s" % (type(e).__name__, e))
        if args.json:
            args.json.write_text(json.dumps({"error": "%s: %s" % (type(e).__name__, e)}, indent=1) + "\n",
                                 encoding="utf-8")
        return 2

    if args.own:
        audit.findings = [f for f in audit.findings if f.rule not in ("game-pack", "embed-build")]
        print("release_audit: --own: with the game's data, never to be published")
    for f in audit.warnings:
        print("release_audit: warning: %-18s %s: %s%s" % (f.rule, f.target, f.path, " - " + f.detail if f.detail else ""))
    for f in audit.findings:
        print("release_audit: %-18s %s: %s%s" % (f.rule, f.target, f.path, " - " + f.detail if f.detail else ""))
    if args.json:
        args.json.write_text(json.dumps({"error": None, "checked": audit.checked, "rom": bool(args.rom), "deep": args.deep,
                                         "findings": [dataclasses.asdict(f) for f in audit.findings],
                                         "warnings": [dataclasses.asdict(f) for f in audit.warnings]},
                                        indent=1) + "\n", encoding="utf-8")
    print("release_audit: %d files checked%s: %d findings, %d warnings"
          % (audit.checked, " (ROM scan%s)" % (", deep" if args.deep else "") if args.rom else "",
             len(audit.findings), len(audit.warnings)))
    if audit.findings or (args.strict and audit.warnings):
        return 1
    print("release_audit: clean")
    return 0


if __name__ == "__main__":
    sys.exit(main())
