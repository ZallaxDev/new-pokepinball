#!/usr/bin/env python3
"""Test actual settings code using public generated headers and isolated data."""
from pathlib import Path
import subprocess
import sys
import tempfile
import re

PORT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PORT / "scripts"))
import texts  # noqa: E402


def main():
    version = re.search(r"^GAME_VERSION := (\d+)\.(\d+)\.(\d+)$",
                        (PORT / "product.mk").read_text(encoding="utf-8"), re.M)
    if version is None:
        raise ValueError("Invalid product version")
    with tempfile.TemporaryDirectory(prefix="pinball-settings-") as tmp:
        work = Path(tmp)
        texts.header(str(work / "fe_text_ids.h"), public_only=True)
        (work / "nx_version.h").write_text("#define NX_GAME_VERSION_NUMBERS "
                                           + ", ".join(version.groups()) + "\n", encoding="utf-8")
        (work / "village_option.h").write_text("#define NX_HAS_VILLAGE 1\n", encoding="utf-8")
        for name, defs in [("desktop", []), ("switch", ["-D__SWITCH__"]),
                           ("android", ["-DNX_PHONE"]), ("ios", ["-DNX_PHONE", "-DNX_IOS"])]:
            data = work / name
            data.mkdir()
            exe = work / (name + "_test")
            subprocess.run(["cc", "-std=gnu11", "-Wall", "-Wextra", "-Werror", *defs,
                            "-I", str(PORT / "include"), "-I", str(work),
                            str(PORT / "tests/ci_settings.c"), str(PORT / "src/nx_settings.c"),
                            "-lm", "-o", str(exe)], check=True)
            print(f"Settings: {name}", flush=True)
            subprocess.run([str(exe), str(data)], check=True)


if __name__ == "__main__":
    main()
