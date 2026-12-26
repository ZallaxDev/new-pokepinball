"""The Game Boy's catch sprites as the engine shows them, for the tools that pose
the figures: from the player's ROM (PINBALL_GB_ROM), read by the game's own code
(src/nx_gb_mons.c)."""
import ctypes
import os
from pathlib import Path
import subprocess

from PIL import Image

HERE = Path(__file__).resolve().parents[1]


def moving(name):
    """Its three frames, 48 x 48: rest, its second one, hit."""
    from dex_models import GB_NAMES
    library = HERE / "build/host/gb_mons.so"
    if not library.exists() or library.stat().st_mtime < (HERE / "src/nx_gb_mons.c").stat().st_mtime:
        made = library.with_suffix(".%d" % os.getpid())
        subprocess.run(["cc", "-shared", "-fPIC", "-O1", "-Iinclude", "-o", made, "src/nx_gb_mons.c"], cwd=HERE, check=True)
        made.replace(library)
    rom = Path(os.environ["PINBALL_GB_ROM"]).read_bytes()
    tiles, palette = (ctypes.c_uint8 * (3 * 0x480))(), (ctypes.c_uint16 * 16)()
    read = ctypes.CDLL(str(library)).GbMons_Moving
    read.restype = ctypes.c_bool
    if not read(rom, GB_NAMES.index(name) + 1, tiles, palette):
        raise ValueError("%s has no catch sprite" % name)
    colour = [tuple(((c >> s & 31) * 255 + 15) // 31 for s in (0, 5, 10)) + (255,) for c in palette]
    out = []
    for f in range(3):
        art = Image.new("RGBA", (48, 48))
        for y in range(48):
            for x in range(48):
                wide, first = 4 if x < 32 else 2, (0 if x < 32 else 16) if y < 32 else 24 if x < 32 else 32
                tile = first + ((y & 31) >> 3) * wide + ((x & 31) >> 3)
                b = tiles[f * 0x480 + tile * 32 + (y & 7) * 4 + (x & 7) // 2]
                c = b >> 4 if x & 1 else b & 15
                if c:
                    art.putpixel((x, y), colour[c])
        out.append(art)
    return out
