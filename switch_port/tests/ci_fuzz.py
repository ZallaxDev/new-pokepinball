#!/usr/bin/env python3
"""Build and run short coverage-guided fuzz checks; no game data or network."""
import argparse
import hashlib
import io
from pathlib import Path
import os
import subprocess
import tempfile
import zipfile

PORT = Path(__file__).resolve().parents[1]


def seeds(target, folder):
    if target == "zip":
        for method in (zipfile.ZIP_STORED, zipfile.ZIP_DEFLATED):
            out = io.BytesIO()
            with zipfile.ZipFile(out, "w", compression=method) as z:
                z.writestr("__MACOSX/._metadata", b"junk")
                z.writestr("synthetic.GBA", bytes(range(256)))
            data = out.getvalue()
            (folder / f"valid-{method}").write_bytes(data)
            (folder / f"truncated-{method}").write_bytes(data[:-12])
            altered = bytearray(data)
            at = altered.index(b"PK\1\2")
            altered[at + 28:at + 30] = b"\xff\xff"
            (folder / f"bad-central-{method}").write_bytes(altered)
        (folder / "not-zip").write_bytes(b"not an archive")
    else:
        sha = hashlib.sha256(b"synthetic payload").hexdigest()
        valid = (f"new-pokepinball update 1\nversion 2.0.3\ncode 6\ntag v2.0.3\n"
                 f"linux 17 {sha} synthetic.AppImage\n").encode()
        cases = [valid, valid[:-1], valid.replace(b"tag v2.0.3", b"tag ../escape"),
                 valid.replace(b"code 6", b"code -1000000"), valid.replace(b"linux 17", b"linux 9223372036854775808"),
                 valid.replace(b"version", b"vers\0ion"), b"new-pokepinball update 1\n",
                 valid + b"signature " + b"0" * 128 + b"\n"]
        for i, data in enumerate(cases):
            (folder / str(i)).write_bytes(data)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("target", choices=["zip", "manifest"])
    p.add_argument("--seconds", type=int, default=10)
    p.add_argument("--artifacts", type=Path)
    p.add_argument("--standalone", action="store_true", help="use GCC with deterministic mutations for local testing")
    a = p.parse_args()
    if not 1 <= a.seconds <= 60:
        p.error("seconds must be in 1..60")
    with tempfile.TemporaryDirectory(prefix="pinball-fuzz-") as tmp:
        work = Path(tmp)
        corpus = work / "corpus"
        corpus.mkdir()
        seeds(a.target, corpus)
        exe = work / "fuzzer"
        (work / "nx_version.h").write_text('#define NX_GAME_VERSION_CODE 5\n#define NX_GAME_REPOSITORY "https://invalid.example"\n'
                                           '#define NX_GAME_UPDATE_KEY "none"\n', encoding="utf-8")
        modules = ["nx_zip"] if a.target == "zip" else ["nx_ed25519", "nx_sha256"]
        flags = ["-std=gnu11", "-g", "-O1", "-Wall", "-Wextra", "-Werror", "-fno-omit-frame-pointer",
                 "-ffunction-sections", "-fdata-sections", "-fno-sanitize-recover=all", "-Wl,--gc-sections",
                 "-DCI_FUZZ_" + a.target.upper(), "-DROM_IMPORT"]
        if a.standalone:
            flags += ["-DCI_FUZZ_STANDALONE", "-fsanitize=address,undefined", "-no-pie"]
        else:
            flags += ["-fsanitize=fuzzer,address,undefined"]
        subprocess.run(["gcc" if a.standalone else "clang", *flags,
                        "-I", str(PORT / "include"), "-I", str(PORT / "tests/shim"), "-I", str(work),
                        str(PORT / "tests/ci_fuzz.c"), *(str(PORT / "src" / (m + ".c")) for m in modules),
                        "-lz", "-o", str(exe)], check=True, timeout=60)
        if a.standalone:
            subprocess.run([str(exe), *map(str, sorted(corpus.iterdir()))], check=True, timeout=60)
        else:
            artifacts = a.artifacts or work / "artifacts"
            artifacts.mkdir(parents=True, exist_ok=True)
            length = 65536 if a.target == "zip" else 8191
            subprocess.run([str(exe), str(corpus), "-seed=42", f"-max_total_time={a.seconds}",
                            f"-max_len={length}", "-timeout=3", "-rss_limit_mb=512",
                            "-print_final_stats=1", f"-artifact_prefix={artifacts.resolve()}/"],
                           check=True, timeout=a.seconds + 30)


if __name__ == "__main__":
    main()
