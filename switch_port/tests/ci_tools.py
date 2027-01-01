#!/usr/bin/env python3
"""Regression tests of update packaging and the release-audit gate."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile

PORT = Path(__file__).resolve().parents[1]
SCRIPTS = PORT / "scripts"


def command(*args, expected=0):
    r = subprocess.run([str(a) for a in args], capture_output=True, text=True)
    if r.returncode != expected:
        raise AssertionError(f"{args[0]} returned {r.returncode}, expected {expected}\n{r.stdout}\n{r.stderr}")
    return r.stdout.strip()


def manifest(work):
    script = SCRIPTS / "update_manifest.py"
    key = work / "ephemeral.pem"
    command("openssl", "genpkey", "-algorithm", "ED25519", "-out", key)
    public = command(sys.executable, script, "--public", key)
    slug = next(line.split(" := ", 1)[1] for line in (PORT / "product.mk").read_text(encoding="utf-8").splitlines()
                if line.startswith("GAME_SLUG := "))
    files = [work / (slug + suffix) for suffix in ("-windows.zip", "-linux-x86_64.AppImage", "-android.apk",
                                                   "-import.nro")]
    for i, f in enumerate(files):
        f.write_bytes(b"synthetic package " + bytes([i]))
    out = work / "update.txt"
    args = (sys.executable, script, "--public-key", public, "--version", "123.4.5", "--code", "123405", out, *files)
    command(*args, "--key", key)
    command(*args, "--check")
    saved = out.read_bytes()
    files[0].write_bytes(b"changed")
    command(*args, "--check", expected=1)
    files[0].write_bytes(b"synthetic package " + bytes([0]))
    tampered = bytearray(saved)
    i = saved.index(b"signature ") + len(b"signature ")
    tampered[i] = ord("1") if tampered[i] == ord("0") else ord("0")
    out.write_bytes(tampered)
    command(*args, "--check", expected=1)
    command(*args)  # unsigned output must not pass release verification
    command(*args, "--check", expected=1)
    command(*args, files[0], "--key", key, expected=1)  # duplicate platform
    command(*args, "--key", key, "--public-key", "00" * 32, expected=1)
    print("Update manifest: signed packages, changed payload, bad signature, unsigned, duplicate and wrong key passed")


def audit(work):
    script = SCRIPTS / "release_audit.py"
    source = work / "fixture"
    source.mkdir()
    (source / "PROVENANCE.md").write_text("# Synthetic test provenance\n", encoding="utf-8")
    (source / "example.txt").write_text("This is a harmless fixture.\n", encoding="utf-8")
    report = work / "audit.json"
    command(sys.executable, script, "--repo", source, "--strict", "--json", report)
    (source / "forbidden.gba").write_bytes(b"not actual game data")
    command(sys.executable, script, "--repo", source, "--strict", "--json", report, expected=1)
    results = json.loads(report.read_text(encoding="utf-8"))
    assert any("forbidden.gba" in str(finding) and "never-public" in str(finding)
               for finding in results["findings"])
    print("Release audit: clean tree accepted, forbidden file rejected")


def main():
    with tempfile.TemporaryDirectory(prefix="pinball-tools-") as tmp:
        work = Path(tmp)
        manifest(work)
        audit(work)


if __name__ == "__main__":
    main()
