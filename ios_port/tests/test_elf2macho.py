#!/usr/bin/env python3
"""Test the iOS converter on synthetic ELF64 relocatable objects, not game data."""
import argparse
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

CONVERTER = Path(__file__).resolve().parents[1] / "scripts/elf2macho.py"


def fixture(path, *, bad_reloc=False, code=False):
    # AArch64 ET_REL with a global data label, a target in rodata, and
    # aligned + deliberately unaligned absolute pointers. Construct independently
    # of the converter; no external game, assets, assembler or reference ROM.
    names = b"\0.data\0.rodata\0.rela.data\0.symtab\0.strtab\0.shstrtab\0.text\0"
    strings = b"\0source\0target\0"
    sym = struct.pack("<IBBHQQ", 0, 0, 0, 0, 0, 0)
    sym += struct.pack("<IBBHQQ", 1, 0x11, 0, 1, 0, 24)
    sym += struct.pack("<IBBHQQ", 8, 0x11, 0, 2, 0, 4)
    reloc = struct.pack("<QQq", 0, (2 << 32) | (258 if bad_reloc else 257), 2)
    reloc += struct.pack("<QQq", 9, (2 << 32) | 257, -3)
    sections = [
        (".data", 1, 3, bytes(8) + b"Z" + bytes(15), 0, 0, 8, 0),
        (".rodata", 1, 2, b"ABCD", 0, 0, 4, 0),
        (".rela.data", 4, 0, reloc, 4, 1, 8, 24),
        (".symtab", 2, 0, sym, 5, 1, 8, 24),
        (".strtab", 3, 0, strings, 0, 0, 1, 0),
        (".shstrtab", 3, 0, names, 0, 0, 1, 0),
        (".text", 1, 6, b"\xc0\x03\x5f\xd6" if code else b"", 0, 0, 4, 0),
    ]
    out = bytearray(64)
    headers = [bytes(64)]
    for name, kind, flags, data, link, info, align, entsize in sections:
        out.extend(bytes((-len(out)) % align))
        offset = len(out)
        out.extend(data)
        headers.append(struct.pack("<IIQQQQIIQQ", names.index(name.encode() + b"\0"), kind, flags, 0,
                                   offset, len(data), link, info, align, entsize))
    out.extend(bytes((-len(out)) % 8))
    section_offset = len(out)
    out.extend(b"".join(headers))
    ident = b"\x7fELF" + bytes([2, 1, 1, 0]) + bytes(8)
    out[:64] = struct.pack("<16sHHIQQQIHHHHHH", ident, 1, 183, 1, 0, 0, section_offset, 0,
                           64, 0, 0, 64, len(headers), 6)
    path.write_bytes(out)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--assemble", action="store_true", help="also require Clang to assemble the generated Mach-O")
    args = p.parse_args()
    with tempfile.TemporaryDirectory(prefix="pinball-ios-") as tmp:
        root = Path(tmp)
        elf, output = root / "fixture.o", root / "fixture.s"
        fixture(elf)
        subprocess.run([sys.executable, str(CONVERTER), str(elf), str(output)], check=True)
        text = output.read_text(encoding="utf-8")
        assert ".globl _source" in text and ".globl _target" in text
        assert ".quad _target+2" in text
        assert ".byte 90" in text
        assert "__nxloose" in text and ".quad _nxd_fixture_1+9, _target-3" in text
        assert "__TEXT,__const" in text and "__DATA,__nxdata" in text
        if args.assemble:
            clang = os.environ.get("CLANG") or shutil.which("clang")
            if not clang:
                raise RuntimeError("Clang required for Mach-O assembly test")
            mach = root / "fixture.macho"
            subprocess.run([clang, "--target=arm64-apple-ios17.0", "-c", str(output), "-o", str(mach)], check=True)
            assert mach.read_bytes()[:4] == b"\xcf\xfa\xed\xfe"
        for flags, message in [({"bad_reloc": True}, "relocation 258"), ({"code": True}, "has code")]:
            fixture(elf, **flags)
            result = subprocess.run([sys.executable, str(CONVERTER), str(elf), str(output)],
                                    capture_output=True, text=True)
            assert result.returncode != 0 and message in result.stderr, result.stderr
    print("iOS ELF conversion: relocations, unaligned pointers, sections and invalid objects passed")


if __name__ == "__main__":
    main()
