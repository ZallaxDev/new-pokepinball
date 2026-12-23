"""Pack the Littleroot background into a C header.

Usage: littleroot_pack.py ASSET_DIR OUT_HEADER

ASSET_DIR is switch_port/assets/littleroot (its README.md says what each
file holds and where it comes from). The header carries one zlib stream:
the vertices (8 little-endian floats each, none twice), the triangles' indices
(32 bits) in the order they are painted, then the same triangles again, first
those with no hole in their art and then the others, the 512x512 RGBA atlas
and the 2048x2048 sun-height map, as nx_env.c uploads them. Then the part of the sun
map around the machine, once without it and once with each cabinet's shadow:
nx_env.c puts there the one of the cabinet on screen.
"""
import gzip
from pathlib import Path
import struct
import sys
import zlib

from PIL import Image, ImageChops

# The cabinets by their length in machine.py's units, the main tables' first,
# and the part of the sun map their shadows cover (littleroot_cabinets.py).
FULL = 472
CABINETS = (FULL, 216, 280, 288)
PATCH_X, PATCH_Y, PATCH_W, PATCH_H = 952, 1424, 320, 192


def literal(data, out):
    for i in range(0, len(data), 64):
        print('"' + ''.join(f'\\{b:03o}' for b in data[i:i+64]) + '"', file=out)


def indexed(mesh, atlas):
    """The vertices without repeats, the triangles, and how many have no hole
    (they come first in the second list)."""
    numbers, vertices, indices = {}, [], []
    for i in range(0, len(mesh), 32):
        v = mesh[i:i+32]
        if v not in numbers:
            numbers[v] = len(vertices)
            vertices.append(v)
        indices.append(numbers[v])
    alpha = atlas.getchannel('A')
    whole, cut, known = [], [], {}
    for t in range(0, len(indices), 3):
        corners = [struct.unpack('<8f', vertices[i]) for i in indices[t:t+3]]
        us, vs = [c[3] for c in corners], [c[4] for c in corners]
        # (The flowers' picture changes and the far ground's repeats:
        # village.vert, village_depth.frag.)
        solid = all(c[6] == 0 for c in corners) and not (max(vs) >= .5 and min(us) <= .03125)
        if solid:
            # A texel more all around, for the rounding.
            box = (max(0, int(min(us)*512)-1), max(0, int(min(vs)*512)-1),
                   min(512, int(max(us)*512)+2), min(512, int(max(vs)*512)+2))
            if box not in known:
                known[box] = alpha.crop(box).getextrema()[0] >= 128
            solid = known[box]
        (whole if solid else cut).extend(indices[t:t+3])
    return b''.join(vertices), indices + whole + cut, len(whole)


def main(src, header):
    mesh = gzip.decompress((src/'mesh.bin.gz').read_bytes())
    atlas = Image.open(src/'atlas.png')
    sun = Image.open(src/'sun.png')
    cabinets = Image.open(src/'cabinets.png')
    if len(mesh) % (3*8*4) or atlas.mode != 'RGBA' or atlas.size != (512, 512) \
            or sun.mode != 'L' or sun.size != (2048, 2048) \
            or cabinets.mode != 'L' or cabinets.size != (PATCH_W, PATCH_H*len(CABINETS)):
        sys.exit(f'{src}: unexpected Littleroot data')
    vertices, indices, whole = indexed(mesh, atlas)
    payload = vertices + struct.pack(f'<{len(indices)}I', *indices) + atlas.tobytes() + sun.tobytes()
    ground = sun.crop((PATCH_X, PATCH_Y, PATCH_X+PATCH_W, PATCH_Y+PATCH_H))
    patches = [(0, ground)]
    for i, length in enumerate(CABINETS):
        cast = cabinets.crop((0, i*PATCH_H, PATCH_W, (i+1)*PATCH_H))
        patches.append((length, ImageChops.lighter(ground, cast)))
    with open(header, 'w') as out:
        print(f'#define VILLAGE_VERTICES {len(vertices)//32}\n#define VILLAGE_INDICES {len(indices)//2}\n'
              f'#define VILLAGE_WHOLE {whole}\n#define VILLAGE_BYTES {len(payload)}', file=out)
        print('static const unsigned char kVillage[] =', file=out)
        literal(zlib.compress(payload, 6), out)
        print(';', file=out)
        print(f'enum {{ SUN_PATCH_X = {PATCH_X}, SUN_PATCH_Y = {PATCH_Y}, '
              f'SUN_PATCH_W = {PATCH_W}, SUN_PATCH_H = {PATCH_H} }};', file=out)
        print('/* By the cabinet\'s length; 0, no cabinet. */\n'
              'static const struct { int length; unsigned size; const char *data; } kSunPatches[] = {', file=out)
        for length, patch in patches:
            packed = zlib.compress(patch.tobytes(), 9)
            print(f'{{{length}, {len(packed)},', file=out)
            literal(packed, out)
            print('},', file=out)
        print('};', file=out)


if __name__ == '__main__':
    main(Path(sys.argv[1]), sys.argv[2])
