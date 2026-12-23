#!/usr/bin/env python3
"""Scene 1's yellow band (switch_port/art/intro/s1_bg1.svg) as vectors: its
recorded picture holds the colour it had before its palette came up, so it
is drawn from the original's lines (slopes 1:2 and 1:4) instead.

    scene1_art.py
"""
from pathlib import Path


OUT = Path(__file__).resolve().parents[1] / "art" / "intro" / "s1_bg1.svg"


def main():
    # The left edge follows x = 256 - y/2. The upper edge rises one pixel
    # per four pixels to the left from the right boundary.
    left = 256 - 51 / 2
    right = 496
    top_right = 51 + (right - left) / 4
    points = [(left, 51), (right, top_right), (right, 256), (256 - 256 / 2, 256)]
    path = "M" + " L".join(f"{x:.3f},{y:.3f}" for x, y in points) + " Z"
    OUT.parent.mkdir(parents=True, exist_ok=True)
    OUT.write_text(
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 256">\n'
        f'  <path d="{path}" fill="#ffde73"/>\n'
        '</svg>\n',
        encoding="utf-8",
    )


if __name__ == "__main__":
    main()
