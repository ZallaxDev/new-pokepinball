#!/usr/bin/env python3
"""Compare classic mode's picture of the GBA's window with the original ROM's
frames (compare_classic.sh): REF_DIR/ref_N.ppm and PORT_DIR/classic_N.bmp.
Prints the frames that differ: pixels, and the box they are in. The GBA
picture of the port (frame_N.bmp) is counted too: what differs there the
same is the emulated hardware's, not the classic mode's."""
import glob
import os
import re
import sys

from PIL import Image, ImageChops


def differ(a, b):
    """Pixels more than a level of 5 bits away."""
    mask = ImageChops.difference(a, b).convert("L").point(lambda v: 255 if v > 6 else 0)
    return mask.histogram()[255], mask.getbbox()


ref_dir, port_dir = sys.argv[1:]
frames = same_as_gba = 0
bad = []
for path in sorted(glob.glob(ref_dir + "/ref_*.ppm")):
    number = int(re.findall(r"\d+", path)[-1])
    ref, classic, gba = (Image.open(p).convert("RGB") for p in (
        path, f"{port_dir}/classic_{number:05d}.bmp", f"{port_dir}/frame_{number:05d}.bmp"))
    frames += 1
    count, box = differ(ref, classic)
    if count:
        bad.append((number, count, box, differ(ref, gba)[0]))
print(f"{frames} frames, {frames - len(bad)} the same as the original's")
for number, count, box, gba in bad:
    print(f"  frame {number}: {count} pixels in {box} (the port's GBA picture: {gba})")
sys.exit(not frames)
