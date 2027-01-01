#!/usr/bin/env python3
"""Exercise actual import rejection and pack recovery without any game ROM."""
import os
from pathlib import Path
import subprocess
import tempfile
import zipfile

PORT = Path(__file__).resolve().parents[1]
ROM_SIZE = 0x800000


def run(*args, cwd=None):
    subprocess.run([str(arg) for arg in args], check=True, cwd=cwd, timeout=30)


def main():
    with tempfile.TemporaryDirectory(prefix="pinball-rom-") as folder:
        work = Path(folder)
        exe = work / "ci_rom"
        (work / "rom_art_version.h").write_text("#define ROM_ART_VERSION 123\n", encoding="utf-8")
        run(os.environ.get("CC", "cc"), "-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror",
            "-DROM_IMPORT", "-I", PORT / "include", "-I", work,
            PORT / "tests/ci_rom.c", PORT / "src/nx_sha1.c", PORT / "src/nx_zip.c",
            "-lz", "-lm", "-o", exe)

        def reject(name, code, size=0, region=None):
            args = [exe, work, "reject", name, code, size]
            if region is not None:
                args.append(region)
            # Name intentionally relative, exercising the data-directory fallback.
            run(*args, cwd=work.parent)

        # Header metadata only; all payload bytes are invented zeros.
        header = bytearray(0xC0)
        header[0xA0:0xAC] = b"POKEPIN R/S\0"
        header[0xAC:0xB0] = b"BPPE"
        (work / "wrong.gba").write_bytes(bytes(0xC0))
        (work / "short.gba").write_bytes(header[:0xB0])
        reject("missing.gba", 8)
        reject("wrong.gba", 2)
        reject("short.gba", 2)
        other = bytearray(header)
        other[0xAC:0xB0] = b"BPPJ"
        (work / "region.gba").write_bytes(other)
        reject("region.gba", 3, region="BPPJ")
        (work / "cut.gba").write_bytes(header)
        reject("cut.gba", 4, len(header))
        for name, size, expected in (("long.gba", ROM_SIZE+1, 5),
                                     ("hash.gba", ROM_SIZE, 6)):
            with (work / name).open("wb") as f:
                f.write(header)
                f.truncate(size)
            reject(name, expected, ROM_SIZE)

        (work / "archive.7z").write_bytes(b"7z\xbc\xafsynthetic")
        (work / "archive.rar").write_bytes(b"Rar!synthetic")
        (work / "broken.zip").write_bytes(b"PK\x03\x04broken")
        for name in ("archive.7z", "archive.rar", "broken.zip"):
            reject(name, 7)

        with zipfile.ZipFile(work / "no-rom.zip", "w") as zip_file:
            zip_file.writestr("notes.txt", b"synthetic")
        reject("no-rom.zip", 2)
        with zipfile.ZipFile(work / "cut.zip", "w", compression=zipfile.ZIP_DEFLATED) as zip_file:
            zip_file.writestr("dummy.gba", header)
        reject("cut.zip", 4, len(header))
        with zipfile.ZipFile(work / "hash.zip", "w", compression=zipfile.ZIP_DEFLATED) as zip_file:
            zip_file.write(work / "hash.gba", "dummy.gba")
        reject("hash.zip", 6, ROM_SIZE)
        with zipfile.ZipFile(work / "bad-crc.zip", "w") as zip_file:
            zip_file.writestr("dummy.gba", header)
        corrupt = bytearray((work / "bad-crc.zip").read_bytes())
        # First stored payload follows the 30-byte local header and filename.
        corrupt[30 + len("dummy.gba")] ^= 1
        (work / "bad-crc.zip").write_bytes(corrupt)
        reject("bad-crc.zip", 7)

        print("ROM import rejection, ZIP validation, cleanup and preservation passed")
        run(exe, work, "pack")


if __name__ == "__main__":
    main()
