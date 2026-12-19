#!/usr/bin/env python3
"""Picture of a board's collision layers: one colour per collision type.

usage: collision_png.py ROOT OUT.png PAGE[,PAGE...]   (pages stack downwards)
e.g. collision_png.py data/board_data/collision/ruby out.png boardtop_normal,boardbottom
"""
import struct
import sys
import zlib

from collision import Page, grid

COLOURS = {0: (24, 24, 32), 1: (230, 230, 230), 2: (240, 80, 80), 3: (80, 200, 255),
           4: (255, 200, 40), 5: (160, 255, 120)}


def main():
    root, out, names = sys.argv[1], sys.argv[2], sys.argv[3].split(',')
    rows = grid([Page(root, n) for n in names])
    raw = b''.join(b'\0' + bytes(c for t, _ in row for c in COLOURS.get(t & 15, (255, 0, 255))) for row in rows)

    def chunk(tag, body):
        return struct.pack('>I', len(body)) + tag + body + struct.pack('>I', zlib.crc32(tag + body) & 0xFFFFFFFF)

    with open(out, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n')
        f.write(chunk(b'IHDR', struct.pack('>IIBBBBB', len(rows[0]), len(rows), 8, 2, 0, 0, 0)))
        f.write(chunk(b'IDAT', zlib.compress(raw)))
        f.write(chunk(b'IEND', b''))


main()
