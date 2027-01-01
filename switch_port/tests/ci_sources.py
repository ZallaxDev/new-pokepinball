#!/usr/bin/env python3
"""Syntax-check first-party tracked Python and shell scripts without running them."""
import argparse
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[2]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--sparse", action="store_true", help="local partial checkout only; not used by CI")
    args = parser.parse_args()
    names = subprocess.check_output(["git", "ls-files", "-z"], cwd=ROOT).decode().split("\0")
    count = {"Python": 0, "Shell": 0}
    for name in names:
        path = ROOT / name
        if "third_party" in path.parts or path.suffix not in (".py", ".sh"):
            continue
        if args.sparse and not path.is_file():
            continue
        if path.suffix == ".py":
            compile(path.read_bytes(), name, "exec")
            count["Python"] += 1
        else:
            subprocess.run(["bash", "-n", str(path)], check=True)
            count["Shell"] += 1
    if not all(count.values()):
        raise RuntimeError("Expected both Python and shell source")
    print(f"Syntax checked {count['Python']} Python and {count['Shell']} shell scripts")


if __name__ == "__main__":
    main()
