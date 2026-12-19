#!/usr/bin/env python3
"""Packs the title menu's pictures (art/menu/png/*.png) into one file the
build carries (fe_menu.c reads it): premultiplied RGBA with every mipmap
level made here, so the game only uploads them.

  python3 scripts/menu_pack.py OUT PNG_DIR

Format, little endian: "FMP1", u32 count; per picture: name (32 bytes, NUL
padded), i32 width, height, x, y (offsets.txt), i32 levels; then each
level's pixels, width >> l by height >> l (at least 1), 4 bytes each.
"""
import os
import struct
import sys

from PIL import Image


def main():
    out, src = sys.argv[1], sys.argv[2]
    offsets = {}
    for line in open(os.path.join(src, 'offsets.txt')):
        if line.strip() and not line.startswith('#'):
            n, x, y = line.split()
            offsets[n] = (int(x), int(y))
    names = sorted(f[:-4] for f in os.listdir(src) if f.endswith('.png'))
    blob = [b'FMP1', struct.pack('<I', len(names))]
    for n in names:
        im = Image.open(os.path.join(src, n + '.png')).convert('RGBA').convert('RGBa')
        width, height = w, h = im.size
        levels = []
        while True:
            levels.append(im.tobytes())
            if w == 1 and h == 1:
                break
            w, h = max(w // 2, 1), max(h // 2, 1)
            im = im.resize((w, h), Image.BOX)
        x, y = offsets.get(n, (0, 0))
        blob.append(struct.pack('<32s5i', n.encode(), width, height, x, y, len(levels)))
        blob.extend(levels)
    os.makedirs(os.path.dirname(out) or '.', exist_ok=True)
    with open(out, 'wb') as f:
        f.write(b''.join(blob))


if __name__ == '__main__':
    main()
