#!/usr/bin/env python3
"""The modelled table against the original art, from straight above.

Rasterises the triangles 3DS draws (build/NAME_model.h: tops sampling their
texture, sides and models their colour; the floor where no triangle is)
orthographically, the highest surface winning, aligned pixel for pixel with
the GBA art (BG3 under the ramp layer under BG1). Both pictures are reduced
to the same classes (ramp, ramp wall, guide, cabinet, hole, floor) and
compared.

usage: model_check.py NAME OUT_DIR [--oblique] [--door 0..3] [--defects N] [REGION...]
--oblique uses the GBA drawing's projection (14 pixels for 32 of height)
and the floor shown by the port, including the raised live indicators.
--door rotates both leaves on the exported track. The default is 3
(open), since the GBA background layers do not contain the door sprite.
The default view remains an overhead check against the unmodified BG3.
Writes OUT_DIR/NAME_check.png (art | model | mismatch, whole table) and
OUT_DIR/NAME_check_REGION.png (the same, enlarged) for each region, and
prints the share of each region's pixels whose class differs. Regions:
the names in REGIONS, or x0,y0,x1,y1 in board pixels. --defects N lists
every separate mismatch (largest first) and draws the first N in
OUT_DIR/NAME_defects.png.
"""
import json
import math
import os
import re
import struct
import sys
import zlib

from art import main_bg1, main_layers

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '../../..'))

# Board pixels: x0, y0, x1, y1.
REGIONS = {
    'ruby': {
        'ramps': (0, 50, 256, 240),
        'left_ramp': (0, 50, 100, 240),
        'right_ramp': (120, 50, 240, 230),
        'shop': (182, 12, 256, 116),
        'mart_arm': (190, 80, 240, 160),
        'kickback_left': (10, 370, 60, 420),
        'kickback_right': (190, 370, 245, 420),
        'launcher': (225, 120, 256, 420),
        'bottom': (0, 320, 256, 448),
    },
}

CLASSES = ['floor', 'ramp', 'ramp wall', 'guide', 'cabinet', 'hole']
CLASS_COLOURS = [(70, 70, 70), (255, 165, 8), (24, 189, 24), (40, 120, 255), (230, 80, 120), (0, 30, 120)]


def classify(c):
    """The class of an art or model colour."""
    if c is None:
        return 0
    r, g, b = c
    if r > 200 and 110 < g < 210 and b < 70:
        return 1
    if g > r + 50 and g > b + 50 and r < 90 and g < 235:
        return 2
    if b > 160 and r < 40 and g < 120:
        return 5
    if b > 150 and r < 140 and b > g:
        return 3
    if r > 180 and g < 150 and 50 < b < 190:
        return 4
    return 0


def read_model(path):
    text = open(path).read()

    def floats(label):
        m = re.search(r'Model%s\[\]\[3\]\[8\] = \{(.*?)\n\};' % label, text, re.S)
        values = [float(v) for v in re.findall(r'-?\d+\.\d+', m.group(1))] if m else []
        return [[values[t * 24 + v * 8: t * 24 + v * 8 + 8] for v in range(3)] for t in range(len(values) // 24)]

    def colours(label):
        m = re.search(r'Model%sColours\[\]\[3\]\[3\] = \{(.*?)\n\};' % label, text, re.S)
        values = [int(v) for v in re.findall(r'\d+', m.group(1))] if m else []
        return [[tuple(values[t * 9 + v * 3: t * 9 + v * 3 + 3]) for v in range(3)] for t in range(len(values) // 9)]

    def texture(label):
        w = int(re.search(r'_MODEL_%s_WIDTH (\d+)' % label.upper(), text).group(1))
        h = int(re.search(r'_MODEL_%s_ROWS (\d+)' % label.upper(), text).group(1))
        m = re.search(r'Model%s\[\d+ \* \d+\] = \{(.*?)\n\};' % label, text, re.S)
        values = [int(v) for v in re.findall(r'\d+', m.group(1))]
        return w, h, values

    track = re.search(r'ModelTrack\[3\] = \{([^}]+)\}', text)
    return {
        'track': tuple(float(c.rstrip('f')) for c in track[1].split(',')) if track else None,
        'DoorLeft': (floats('DoorLeft'), colours('DoorLeft')),
        'DoorRight': (floats('DoorRight'), colours('DoorRight')),
        'live': (floats('LiveTops'), colours('LiveTops')),
        'tops': (floats('Tops'), colours('Tops')),
        'sides': (floats('Sides'), colours('Sides')),
        'ramp_tops': (floats('RampTops'), colours('RampTops')),
        'top_texture': texture('TopTexture'),
        'ramp_texture': texture('RampTopTexture'),
    }


def position_doors(model, frame):
    """Add the two movable meshes to a freshly loaded model, as on 3DS."""
    if not model['track']:
        return
    cx, cy, arc = model['track']
    for label, direction in [('DoorLeft', 1), ('DoorRight', -1)]:
        angle = direction * arc * frame / 3
        c, s = math.cos(angle), math.sin(angle)
        tris, colours = model[label]
        for tri in tris:
            for vertex in tri:
                x, y = vertex[0]-cx, vertex[1]-cy
                vertex[:2] = cx+x*c-y*s, cy+x*s+y*c
        model['sides'][0].extend(tris)
        model['sides'][1].extend(colours)


def rgb565(v):
    return ((v >> 11) & 31) << 3, ((v >> 5) & 63) << 2, (v & 31) << 3


def rasterise(model, width, height, scale, projection=0.):
    """The model from above: colour per pixel (None where only the floor)."""
    w, h = width * scale, height * scale
    zbuf = [-1e9] * (w * h)
    out = [None] * (w * h)
    parts = [('tops', 'top_texture'), ('ramp_tops', 'ramp_texture'), ('sides', None)]
    if 'live_texture' in model:
        parts.append(('live', 'live_texture'))
    for key, tex in parts:
        tris, cols = model[key]
        tw, th, texels = model[tex] if tex else (0, 0, None)
        for tri, col in zip(tris, cols):
            (x0, y0, z0, u0, v0), (x1, y1, z1, u1, v1), (x2, y2, z2, u2, v2) = [t[:5] for t in tri]
            y0 -= projection * z0
            y1 -= projection * z1
            y2 -= projection * z2
            area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
            if abs(area) < 1e-6:
                continue
            xa, xb = max(0, int(min(x0, x1, x2) * scale)), min(w - 1, int(max(x0, x1, x2) * scale) + 1)
            ya, yb = max(0, int(min(y0, y1, y2) * scale)), min(h - 1, int(max(y0, y1, y2) * scale) + 1)
            flat = tuple(sum(c[i] for c in col) // 3 for i in range(3))
            for py in range(ya, yb + 1):
                y = (py + 0.5) / scale
                for px in range(xa, xb + 1):
                    x = (px + 0.5) / scale
                    a = ((x1 - x) * (y2 - y) - (x2 - x) * (y1 - y)) / area
                    b = ((x2 - x) * (y0 - y) - (x0 - x) * (y2 - y)) / area
                    c = 1 - a - b
                    if a < 0 or b < 0 or c < 0:
                        continue
                    z = a * z0 + b * z1 + c * z2
                    i = py * w + px
                    if z < 0 or z <= zbuf[i]:  # below the playfield
                        continue
                    zbuf[i] = z
                    if texels:
                        u, v = a * u0 + b * u1 + c * u2, a * v0 + b * v1 + c * v2
                        tx = min(tw - 1, max(0, int(u * tw)))
                        ty = min(th - 1, max(0, int((1 - v) * th)))
                        pixel = texels[ty * tw + tx]
                        out[i] = pixel if key == 'live' else rgb565(pixel)
                    else:
                        out[i] = flat
    return out


def write_png(path, rows):
    w = len(rows[0])
    raw = b''.join(b'\0' + bytes(v for p in r for v in p) for r in rows)

    def chunk(tag, body):
        return struct.pack('>I', len(body)) + tag + body + struct.pack('>I', zlib.crc32(tag + body) & 0xFFFFFFFF)

    with open(path, 'wb') as f:
        f.write(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, len(rows), 8, 2, 0, 0, 0))
                + chunk(b'IDAT', zlib.compress(raw, 6)) + chunk(b'IEND', b''))


def report_defects(art_class, model_class, panels, path, count):
    """The mismatched pixels as separate defects (8-connected), largest
    first: printed (box, size, what the art has, what the model has) and
    the first count drawn enlarged, one under another, in path."""
    height = len(art_class)
    seen = set()
    found = []
    for y in range(height):
        for x in range(256):
            if (x, y) in seen or art_class[y][x] == model_class[y][x]:
                continue
            seen.add((x, y))
            stack, cells = [(x, y)], []
            while stack:
                cx, cy = stack.pop()
                cells.append((cx, cy))
                for dy in (-1, 0, 1):
                    for dx in (-1, 0, 1):
                        nx, ny = cx + dx, cy + dy
                        if (0 <= nx < 256 and 0 <= ny < height and (nx, ny) not in seen
                                and art_class[ny][nx] != model_class[ny][nx]):
                            seen.add((nx, ny))
                            stack.append((nx, ny))
            if len(cells) >= 6:
                found.append(cells)
    found.sort(key=len, reverse=True)

    def most(values):
        counts = {}
        for v in values:
            counts[v] = counts.get(v, 0) + 1
        return CLASSES[max(counts, key=counts.get)]

    sheet = []
    for n, cells in enumerate(found):
        xs, ys = [c[0] for c in cells], [c[1] for c in cells]
        box = (min(xs), min(ys), max(xs) + 1, max(ys) + 1)
        if n < 60:
            print(f'#{n + 1}: {box} {len(cells)} px, art {most(art_class[y][x] for x, y in cells)}, '
                  f'model {most(model_class[y][x] for x, y in cells)}')
        if n < count:
            m = 6
            crop = (max(0, box[0] - m), max(0, box[1] - m), min(256, box[2] + m), min(height, box[3] + m))
            k = max(2, min(8, 300 // max(crop[2] - crop[0], crop[3] - crop[1])))
            rows, _ = panels(*crop, k)
            width = 3 * 256 * 2 + 8
            sheet += [r + [(30, 30, 30)] * (width - len(r)) for r in rows] + [[(255, 255, 255)] * width] * 3
    print(f'{len(found)} defects of 6 px or more')
    if sheet:
        write_png(path, sheet)


def main():
    name, out_dir = sys.argv[1], sys.argv[2]
    regions = REGIONS.get(name, {})
    args = sys.argv[3:]
    defects = 0
    if '--defects' in args:
        i = args.index('--defects')
        defects = int(args[i + 1])
        del args[i:i + 2]
    door = 3
    if '--door' in args:
        i = args.index('--door')
        door = int(args[i+1])
        if door not in range(4):
            raise ValueError('--door must be in 0..3')
        del args[i:i+2]
    oblique = '--oblique' in args
    if oblique:
        args.remove('--oblique')
    wanted = args or list(regions)
    scale = 2
    model = read_model(os.path.join(ROOT, '3ds_port/build', f'{name}_model.h'))
    position_doors(model, door)
    bg3, bg2 = main_layers(ROOT, name)
    bg1 = main_bg1(ROOT, name)
    height = 448
    art = [[bg1[y][x] or bg2[y][x] or bg3[y][x] for x in range(256)] for y in range(height)]
    if oblique:
        with open(os.path.join(ROOT, '3ds_port/build', f'{name}_scene.json')) as src:
            floor = [tuple(c) for c in json.load(src)['floor_shown']]
        bg3 = [floor[y*256:(y+1)*256] for y in range(height)]
        model['live_texture'] = 256, 512, floor + floor[-256:] * (512 - len(floor)//256)
    picture = rasterise(model, 256, height, scale, 14/32 if oblique else 0.)
    stem = f'{name}_oblique' if oblique else name
    if door != 3:
        stem += f'_door{door}'
    w = 256 * scale

    def model_at(x, y, sub=0):
        c = picture[(y * scale + sub) * w + x * scale + sub]
        return c if c is not None else bg3[y][x]

    art_class = [[classify(art[y][x]) for x in range(256)] for y in range(height)]
    model_class = [[classify(model_at(x, y, scale // 2)) for x in range(256)] for y in range(height)]

    def confusion(x0, y0, x1, y1):
        """Per art class (ramp, ramp wall): the share of its pixels the
        model has in the same class, and where the model puts that class
        but the art has another."""
        parts = []
        for c in (1, 2):
            art_px = [(x, y) for y in range(y0, y1) for x in range(x0, x1) if art_class[y][x] == c]
            hit = sum(1 for x, y in art_px if model_class[y][x] == c)
            extra = sum(1 for y in range(y0, y1) for x in range(x0, x1)
                        if model_class[y][x] == c and art_class[y][x] != c)
            if art_px or extra:
                parts.append(f'{CLASSES[c]} {hit}/{len(art_px)} matched, {extra} extra')
        return '; '.join(parts)

    def panels(x0, y0, x1, y1, k):
        rows = []
        bad = 0
        for y in range(y0, y1):
            a_row, m_row, d_row = [], [], []
            for x in range(x0, x1):
                ac, mc = art_class[y][x], model_class[y][x]
                a_row += [art[y][x] or (0, 0, 0)] * k
                m_row += [model_at(x, y)] * k
                if ac == mc:
                    d = tuple(v // 4 for v in (art[y][x] or (0, 0, 0)))
                else:
                    bad += 1
                    # The art's class where the model misses it, the
                    # model's (darker) where it has something the art hasn't.
                    d = CLASS_COLOURS[ac] if ac else tuple(v // 2 for v in CLASS_COLOURS[mc])
                d_row += [d] * k
            gap = [(255, 255, 255)] * 2
            for _ in range(k):
                rows.append(a_row + gap + m_row + gap + d_row)
        return rows, bad / ((x1 - x0) * (y1 - y0))

    if oblique:
        delta = sum(abs(a-b) for y in range(height) for x in range(256)
                    for a, b in zip(art[y][x], model_at(x, y, scale // 2)))
        print(f'Oblique view: mean absolute RGB error {delta / (256 * height * 3):.2f} / 255')
    rows, share = panels(0, 0, 256, height, 2)
    write_png(os.path.join(out_dir, f'{stem}_check.png'), rows)
    print(f'table: {share * 100:.1f}% of pixels differ in class')
    if defects:
        report_defects(art_class, model_class, panels, os.path.join(out_dir, f'{stem}_defects.png'), defects)
    for region in wanted:
        box = regions.get(region) or tuple(int(v) for v in region.split(','))
        k = max(2, min(8, 600 // max(box[2] - box[0], box[3] - box[1])))
        rows, share = panels(*box, k)
        label = region if region in regions else region.replace(',', '_')
        write_png(os.path.join(out_dir, f'{stem}_check_{label}.png'), rows)
        print(f'{label}: {share * 100:.1f}% differ ({confusion(*box)})')


if __name__ == '__main__':
    main()
