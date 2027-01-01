#!/usr/bin/env python3
"""Compile and exercise portable production C without any game files."""
import argparse
import io
import os
from pathlib import Path
import shlex
import subprocess
import tempfile
import zipfile

PORT = Path(__file__).resolve().parents[1]


def run(*args):
    subprocess.run([str(arg) for arg in args], check=True)


def compile_test(options, folder, name, modules, libraries=()):
    exe = folder / (name + (".exe" if os.name == "nt" else ""))
    flags = ["-std=gnu11", "-O2", "-Wall", "-Wextra", "-Werror"]
    if options.sanitize:
        flags += ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"]
    run(*shlex.split(options.cc), *flags, "-I", PORT / "include", PORT / "tests" / (name + ".c"),
        *(PORT / "src" / (module + ".c") for module in modules), *libraries, "-lm", "-o", exe)
    return exe


def zip_checks(options, folder):
    exe = compile_test(options, folder, "ci_archive", ["nx_zip"], ["-lz"])
    payload = bytes(range(256))  # intentionally not ROM data

    class NonSeekable(io.BytesIO):
        def seek(self, *args):
            raise OSError("stream has no seek")

    def make(entries, method=zipfile.ZIP_STORED, stream=False):
        f = NonSeekable() if stream else io.BytesIO()
        with zipfile.ZipFile(f, "w", compression=method) as z:
            for name, data in entries:
                z.writestr(name, data)
        return f.getvalue()

    def check(name, data, status=0, cap=256, size=256, more=False):
        path = folder / (name + ".zip")
        path.write_bytes(data)
        run(exe, path, status, cap, size, int(more))

    for method in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
        for stream in (False, True):
            tag = f"{method}-{stream}"
            data = make([("__MACOSX/._junk", b"x"), ("folder/game.GBA", payload),
                         ("README.txt", b"not selected")], method, stream)
            check("good-" + tag, data)
            check("bounded-" + tag, data, cap=17, size=17, more=True)
    data = make([("single.dat", payload)])
    check("single-file-fallback", data)
    check("unmatched", make([("a.txt", b"a"), ("b.txt", b"b")]), status=3, size=0)
    check("not-zip", b"not a zip", status=1, size=0)
    check("truncated", data[:-10], status=2, size=0)
    corrupt = bytearray(data)
    corrupt[30 + len("single.dat")] ^= 1
    check("crc", corrupt, status=2, size=0)
    encrypted = bytearray(data)
    cd = encrypted.index(b"PK\x01\x02")
    encrypted[cd + 8] |= 1
    check("encrypted", encrypted, status=2, size=0)
    check("unsupported-compression", make([("game.gba", payload)], zipfile.ZIP_BZIP2), status=2, size=0)
    print("ZIP store/deflate, stream descriptors, selection, size bounds, CRC and malformed-input checks passed")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cc", default=os.environ.get("CC", "cc"))
    p.add_argument("--sanitize", action="store_true")
    p.add_argument("--without-zip", action="store_true", help="portable core only where zlib headers are unavailable")
    args = p.parse_args()
    with tempfile.TemporaryDirectory(prefix="pinball-ci-") as tmp:
        folder = Path(tmp)
        exe = compile_test(args, folder, "ci_native",
                           ["nx_sha1", "nx_sha256", "nx_ed25519", "nx_orient", "nx_fold", "fe_smooth"])
        run(exe)
        if not args.without_zip:
            zip_checks(args, folder)


if __name__ == "__main__":
    main()
