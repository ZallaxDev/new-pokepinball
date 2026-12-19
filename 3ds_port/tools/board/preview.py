#!/usr/bin/env python3
"""Top view of a generated table header: playfield texture, ramps shaded by
height, walls in their colour.  preview.py TABLE.h NAME OUT.png"""
import re
import struct
import sys
import zlib


def array(src, name):
    block = src[src.index(name):]
    block = block[block.index('{') + 1:block.index('};')]
    return [int(v) for v in re.findall(r'-?\d+', block)]


def main():
    path, name, out = sys.argv[1:4]
    src = open(path).read()
    prefix = 'k' + name.capitalize()
    texture = array(src, prefix + 'FloorTexture')
    length = int(re.search(r'_LENGTH (\d+)', src).group(1))
    cell = int(re.search(r'_RAMP_CELL (\d+)', src).group(1))
    heights = array(src, prefix + 'RampHeight')
    ramp = array(src, prefix + 'RampTexture')
    walls = array(src, prefix + 'Walls[][11]')
    img = [[(((texture[y * 256 + x] >> 11) & 31) << 3, ((texture[y * 256 + x] >> 6) & 31) << 3,
             ((texture[y * 256 + x] >> 1) & 31) << 3) for x in range(256)] for y in range(length)]
    columns = 256 // cell
    for i, h in enumerate(heights):
        if h:
            cy, cx = divmod(i, columns)
            s = 0.55 + 0.45 * h / 22
            for y in range(cell):
                for x in range(cell):
                    t = ramp[(cy * cell + y) * 256 + cx * cell + x] if (cy * cell + y) * 256 < len(ramp) else 0
                    if cy * cell + y < length and t & 1:
                        c = ((t >> 11) << 3, ((t >> 6) & 31) << 3, ((t >> 1) & 31) << 3)
                        img[cy * cell + y][cx * cell + x] = tuple(int(v * s) for v in c)
    for i in range(0, len(walls), 11):
        x0, y0, x1, y1 = [v / 2 for v in walls[i:i + 4]]
        c = tuple(max(0, v - 70) for v in walls[i + 8:i + 11])
        n = int(max(abs(x1 - x0), abs(y1 - y0))) + 1
        for t in range(n + 1):
            x, y = int(x0 + (x1 - x0) * t / n), int(y0 + (y1 - y0) * t / n)
            if 0 <= x < 256 and 0 <= y < length:
                img[y][x] = c
    raw = b''.join(b'\0' + bytes(v for p in r for v in p) for r in img)

    def chunk(tag, body):
        return struct.pack('>I', len(body)) + tag + body + struct.pack('>I', zlib.crc32(tag + body) & 0xFFFFFFFF)

    with open(out, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', 256, length, 8, 2, 0, 0, 0))
                + chunk(b'IDAT', zlib.compress(raw)) + chunk(b'IEND', b''))


main()
