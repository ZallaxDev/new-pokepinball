#!/usr/bin/env python3
"""Side-by-side sheet of reference (GBA, libmgba) and port frames.

usage: compare_sheet.py REF_DIR PORT_DIR OUT.png
REF_DIR holds ref_NNNNN.ppm (tools/gba_ref.c); PORT_DIR frame_NNNNN.bmp
(the port's dumps). Prints, per frame, the share of pixels that differ.
"""
import os
import struct
import sys
import zlib

W, H = 240, 160


def read_ppm(path):
    data = open(path, 'rb').read()
    header_end = data.index(b'255\n') + 4
    px = data[header_end:]
    return [tuple(px[i:i + 3]) for i in range(0, W * H * 3, 3)]


def read_bmp(path):
    data = open(path, 'rb').read()
    offset = struct.unpack_from('<I', data, 10)[0]
    height = struct.unpack_from('<i', data, 22)[0]
    rows = []
    for y in range(H):
        start = offset + y * W * 3
        rows.append([(data[start + x * 3 + 2], data[start + x * 3 + 1], data[start + x * 3]) for x in range(W)])
    if height > 0:
        rows.reverse()
    return [p for row in rows for p in row]


def main():
    ref_dir, port_dir, out = sys.argv[1:4]
    frames = sorted(f[4:9] for f in os.listdir(ref_dir) if f.startswith('ref_') and f.endswith('.ppm'))
    sheet_w = W * 2 + 8
    sheet = [[(40, 40, 40)] * sheet_w for _ in range((H + 4) * len(frames))]
    for k, frame in enumerate(frames):
        ref = read_ppm(f'{ref_dir}/ref_{frame}.ppm')
        port_path = f'{port_dir}/frame_{frame}.bmp'
        port = read_bmp(port_path) if os.path.exists(port_path) else None
        for y in range(H):
            sheet[k * (H + 4) + y][0:W] = ref[y * W:(y + 1) * W]
            if port:
                sheet[k * (H + 4) + y][W + 8:] = port[y * W:(y + 1) * W]
        if port:
            # BGR555 loses the low 3 bits; compare at that precision.
            diff = sum(1 for a, b in zip(ref, port) if any(abs(p - q) > 8 for p, q in zip(a, b)))
            print(f'frame {frame}: {100.0 * diff / (W * H):5.1f}% pixels differ')
        else:
            print(f'frame {frame}: no port frame')
    raw = b''.join(b'\0' + bytes(c for px in row for c in px) for row in sheet)

    def chunk(tag, body):
        return struct.pack('>I', len(body)) + tag + body + struct.pack('>I', zlib.crc32(tag + body) & 0xFFFFFFFF)

    with open(out, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n')
        f.write(chunk(b'IHDR', struct.pack('>IIBBBBB', sheet_w, len(sheet), 8, 2, 0, 0, 0)))
        f.write(chunk(b'IDAT', zlib.compress(raw)))
        f.write(chunk(b'IEND', b''))


main()
