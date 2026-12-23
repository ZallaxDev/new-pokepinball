#!/usr/bin/env python3
"""The paintable sheet of Ruby's shop: assets/shop/shop.png.

  shop_art.py header SHEET.json PAINTED.png OUT.h
      the game's texture from the painted sheet (or from the shop's own
      colours, where there is none: a PNG that does not exist)
  shop_art.py start SHEET.json FOLDER
      the sheet as the game shows the shop today, to paint over: shop.png and
      its guide, shop_guide.png (never over an existing shop.png: --force)

SHEET.json (build/tables/ruby_shop.json) is written with the table's model by
3ds_port/tools/board/blender/shop_sheet.py: the parts' places and the shop's
triangles with their colours.

The sign's two faces are the original's pictures until they are painted. Those
pixels do not go into the header: it has KEY there, and the game puts in the
ones of its cabinet sheet, which an import build reads from the player's ROM
(nx_table.c's ShopTexture).
"""
import json
import os
import sys

try:
    import numpy as np
except ImportError:
    sys.exit('shop_art.py: no NumPy here (the Docker images have none): run the host build first, '
             'make -C switch_port PLATFORM=host')
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, '../..')
sys.path.insert(0, os.path.join(ROOT, '3ds_port/tools/board/blender'))
from hd import redraw, scale2x  # noqa: E402

GAME = 1024    # the game's texture, a side
BLEED = 16     # pixels each part's edges run on, for the smaller mipmaps
EMPTY = (58, 58, 66)
KEY = 0xF81F   # RGB565 magenta: the original's sign goes here
SAME = 4       # a channel this close is not painted over


def raster(sheet):
    """The shop's own colours on the sheet, and where there is any."""
    size = sheet['size']
    rgb = np.zeros((size, size, 3), np.float32)
    drawn = np.zeros((size, size), bool)
    for _, spots, colours in sheet['triangles']:
        p, c = np.array(spots), np.array(colours, np.float32)
        e, f = p[1] - p[0], p[2] - p[0]
        area = e[0] * f[1] - e[1] * f[0]
        if abs(area) < 1e-6:
            continue
        x0, y0 = np.maximum(np.floor(p.min(0)).astype(int), 0)
        x1, y1 = np.minimum(np.ceil(p.max(0)).astype(int) + 1, size)
        yy, xx = np.mgrid[y0:y1, x0:x1] + .5
        s = ((xx - p[0, 0]) * f[1] - (yy - p[0, 1]) * f[0]) / area
        t = ((yy - p[0, 1]) * e[0] - (xx - p[0, 0]) * e[1]) / area
        # (a hair over: no gaps along the edges triangles share)
        inside = (s > -1e-3) & (t > -1e-3) & (s + t < 1.001)
        s, t = s[inside, None], t[inside, None]
        rgb[y0:y1, x0:x1][inside] = np.clip(c[0] + s * (c[1] - c[0]) + t * (c[2] - c[0]), 0, 255)
        drawn[y0:y1, x0:x1] |= inside
    for part, (x, y) in sheet['squares'].items():
        colour = next(c[0] for name, _, c in sheet['triangles'] if name == part) if part != 'sign edge' \
            else (74, 82, 99)
        a = sheet['square']
        rgb[y:y + a, x:x + a] = colour
        drawn[y:y + a, x:x + a] = True
    return rgb, drawn


def sign_masks(sheet, size):
    """For each sign face, at a sheet of this size: its box, where its
    picture goes (the face's oval) and its bevel around it."""
    out = []
    x0, y0, w, h = sheet['sign_crop']
    rim = sheet['sign'][10]
    for x, y, bw, bh in sheet['signs']:
        k = size / sheet['size']
        box = [round(v * k) for v in (x, y, bw, bh)]
        yy, xx = np.mgrid[:box[3], :box[2]] + .5
        u = (x0 + xx * w / box[2] - 36) / 25
        v = (y0 + yy * h / box[3] - 21 - 4 * u) / 14.7
        r = u * u + v * v
        out.append((box, r <= 1, (r > 1) & (r <= rim * rim)))
    return out


def rom_signs():
    """The original's two sign pictures, 64 x 40, as in the cabinet's sheet
    (build_model.py's cabinet_art)."""
    stage = os.path.join(ROOT, 'graphics/stage/ruby')
    raw = np.fromfile(os.path.join(stage, 'shopsign.gbapal'), '<u2')[:16]
    pal = np.stack([raw & 31, raw >> 5 & 31, raw >> 10 & 31], 1)
    pal = (pal << 3 | pal >> 2).astype(np.uint8)
    yy, xx = np.mgrid[:40, :64]
    u = (xx + .5 - 36) / 25
    v = (yy + .5 - 21 - 4 * u) / 14.7
    rim = u * u + v * v
    out = []
    for name, first in (('intro_sprite_intro_sprite_shop_roof.4bpp', 0), ('shop.4bpp', 6 * 1280)):
        tiles = np.fromfile(os.path.join(stage, name), np.uint8)[first:first + 1280]
        pixels = np.stack((tiles & 15, tiles >> 4), 1).reshape(5, 8, 8, 8).transpose(0, 2, 1, 3).reshape(40, 64)
        picture = pal[pixels]
        picture[(rim > .91) | ((v < -.7) & (rim > .76))] = 255
        out.append(picture)
    return out


def bleed(rgb, drawn, steps):
    """Each part's edge carried on outwards."""
    rgb, drawn = rgb.copy(), drawn.copy()
    for _ in range(steps):
        total, count = np.zeros_like(rgb), np.zeros(drawn.shape, np.float32)
        for axis, step in ((0, 1), (0, -1), (1, 1), (1, -1)):
            near = np.roll(drawn, step, axis)
            near[(slice(None),) * axis + (0 if step > 0 else -1,)] = False  # (not around the sheet)
            total += np.roll(rgb, step, axis) * near[..., None]
            count += near
        new = ~drawn & (count > 0)
        rgb[new] = total[new] / count[new][:, None]
        drawn |= new
    return rgb, drawn


def own_sheet(sheet, signs):
    """The sheet with the shop's own colours. signs: the pictures for the
    sign's faces, or None (white)."""
    rgb, drawn = raster(sheet)
    for i, ((x, y, w, h), face, bevel) in enumerate(sign_masks(sheet, sheet['size'])):
        rgb[y:y + h, x:x + w][bevel] = (214, 222, 255)
        rgb[y:y + h, x:x + w][face] = 255
        if signs:
            big = scale2x(scale2x(scale2x(redraw(signs[i]))))
            k, (cx, cy) = sheet['sign_scale'], sheet['sign_crop'][:2]
            rgb[y:y + h, x:x + w][face] = big[cy * k:cy * k + h, cx * k:cx * k + w][face]
        drawn[y:y + h, x:x + w] |= face | bevel
    rgb, drawn = bleed(rgb, drawn, BLEED)
    rgb[~drawn] = EMPTY
    return np.clip(rgb + .5, 0, 255).astype(np.uint8), drawn


def painted_sheet(sheet, path):
    """The painted picture and, for each sign face, where it is not painted:
    transparent, or still the original's picture."""
    size = sheet['size']
    image = Image.open(path)
    if image.width != image.height or image.width < GAME:
        sys.exit(f'{path}: {image.width} x {image.height}; the sheet is {size} x {size}')
    image = image.convert('RGBA')
    if image.width != size:
        image = image.resize((size, size), Image.LANCZOS)
    under, _ = own_sheet(sheet, None)
    rgb = np.array(Image.alpha_composite(Image.fromarray(under).convert('RGBA'), image).convert('RGB'))
    clear = np.array(image)[..., 3] < 128
    kept = []
    for i, ((x, y, w, h), face, _) in enumerate(sign_masks(sheet, size)):
        original = scale2x(scale2x(scale2x(redraw(rom_signs()[i]))))
        k, (cx, cy) = sheet['sign_scale'], sheet['sign_crop'][:2]
        original = original[cy * k:cy * k + h, cx * k:cx * k + w].astype(int)
        same = (abs(rgb[y:y + h, x:x + w].astype(int) - original) <= SAME).all(-1)
        same |= clear[y:y + h, x:x + w]
        print(f'shop_art.py: the sign\'s {("SHOP", "EVO")[i]} face: {1 - same[face].mean():.0%} painted')
        kept.append(same | ~face)  # (its edge's texels are partly outside)
    return rgb, kept


def rgb565(rgb):
    """RGB565 with an ordered dither: painted gradients without bands. A
    colour RGB565 has keeps its value."""
    levels = np.array((31, 63, 31), np.float32)
    bayer = np.array([[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]], np.float32)
    h, w, _ = rgb.shape
    offset = (np.tile(bayer, (h // 4, w // 4)) + .5) / 16
    # (a colour within a tenth of a step of one is that one)
    value = rgb.astype(np.float32) * levels / 255
    near = np.round(value)
    value = np.where(abs(value - near) < .1, near, np.floor(value + offset[..., None]))
    r, g, b = np.clip(value, 0, levels).astype(np.uint16).transpose(2, 0, 1)
    out = r << 11 | g << 5 | b
    out[out == KEY] = KEY - 1
    return out


def header(sheet, png, out):
    masks = sign_masks(sheet, sheet['size'])
    if os.path.exists(png):
        rgb, kept = painted_sheet(sheet, png)
    else:
        rgb, kept = own_sheet(sheet, None)[0], [np.ones_like(face) for _, face, _ in masks]
    step = sheet['size'] // GAME
    small = rgb.reshape(GAME, step, GAME, step, 3).astype(np.float32).mean((1, 3))
    texels = rgb565(small)
    for (box, face, _), left in zip(sign_masks(sheet, GAME), kept):
        # (a texel half painted is the painting's)
        x, y, w, h = box
        left = left.reshape(h, step, w, step).all((1, 3))
        texels[y:y + h, x:x + w][face & left] = KEY
    painted = not (texels == KEY).any()
    signs = [box for box, _, _ in sign_masks(sheet, GAME)]
    x, y, w, h = signs[0]
    edge = sheet['squares']['sign edge']
    lines = ['/* Generated by scripts/shop_art.py: the sheet of Ruby\'s shop, RGB565, rows top to bottom.',
             f' * SHOP_KEY: the original\'s sign goes there ({"none left" if painted else "where it is not painted"}). */',
             f'enum {{ SHOP_SHEET = {GAME}, SHOP_KEY = 0x{KEY:04X}, SHOP_SIGN_W = {w}, SHOP_SIGN_H = {h},',
             f'       SHOP_SIGN_CROP_X = {sheet["sign_crop"][0]}, SHOP_SIGN_CROP_Y = {sheet["sign_crop"][1]},',
             f'       SHOP_SIGN_SCALE = {sheet["sign_scale"] // step} }};',
             '/* The two faces\' places, and the middle of the square its edge samples. */',
             'static const short kShopSignAt[2][2] = {' + ', '.join(f'{{{b[0]}, {b[1]}}}' for b in signs) + '};',
             f'static const float kShopSignEdge[2] = {{{(edge[0] + sheet["square"] / 2) / sheet["size"]:.6f}f, '
             f'{(edge[1] + sheet["square"] / 2) / sheet["size"]:.6f}f}};',
             'static const unsigned short kShopSheet[SHOP_SHEET * SHOP_SHEET] = {']
    lines += ['    ' + ','.join(map(str, row)) + ',' for row in texels.tolist()]
    lines.append('};')
    open(out, 'w').write('\n'.join(lines) + '\n')


def guide(sheet):
    """A transparent layer to put over the painting: the parts' boxes and
    names, and the edges of the model's faces."""
    size = sheet['size']
    image = Image.new('RGBA', (size, size), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    try:
        font = ImageFont.load_default(22)
    except TypeError:  # an older Pillow
        font = ImageFont.load_default()
    for part, spots, _ in sheet['triangles']:
        if part in sheet['parts']:
            draw.polygon([tuple(p) for p in spots], outline=(0, 160, 200, 90))
    for i, ((x, y, w, h), face, _) in enumerate(sign_masks(sheet, size)):
        edge = face ^ (np.roll(face, 2, 0) & np.roll(face, -2, 0) & np.roll(face, 2, 1) & np.roll(face, -2, 1) & face)
        layer = np.zeros((h, w, 4), np.uint8)
        layer[edge] = (0, 160, 200, 255)
        image.alpha_composite(Image.fromarray(layer), (x, y))

    def label(x, y, text):
        left, top, right, bottom = draw.textbbox((x, y), text, font=font)
        draw.rectangle((left - 5, top - 4, right + 5, bottom + 4), fill=(20, 24, 40, 215))
        draw.text((x, y), text, font=font, fill=(255, 235, 120, 255))
    for name, part in sheet['parts'].items():
        x, y, w, h = part['box']
        draw.rectangle((x, y, x + w - 1, y + h - 1), outline=(230, 0, 120, 255), width=2)
    a = sheet['square']
    for name, (x, y) in sheet['squares'].items():
        draw.rectangle((x, y, x + a - 1, y + a - 1), outline=(230, 0, 120, 255), width=2)
    for name, part in sheet['parts'].items():
        x, y, w, h = part['box']
        words, line, lines = part['text'].split(), '', []
        for word in words:
            if line and draw.textlength(f'{line} {word}', font=font) > w - 24:
                lines.append(line)
                line = word
            else:
                line = f'{line} {word}'.strip()
        for i, text in enumerate(lines + [line]):
            label(x + 10, y + 8 + 30 * i, text)
    for name, (x, y) in sheet['squares'].items():
        for i, word in enumerate(name.split()):
            label(x + 6, y + 6 + 30 * i, word)
    x, y, w, h = sheet['parts']['wall']['box']
    for text, at in (('BACK', 0), ('LEFT', .25), ('FRONT: the door', .5), ('RIGHT', .75), ('BACK', 1)):
        width = draw.textlength(text, font=font)
        label(min(max(x + w * at - width / 2, x + 8), x + w - width - 8), y + h - 40, text)
    return image


def start(sheet, folder, force):
    os.makedirs(folder, exist_ok=True)
    path = os.path.join(folder, 'shop.png')
    if os.path.exists(path) and not force:
        print(f'{path} is there already: left as it is (--force makes it again)')
    else:
        Image.fromarray(own_sheet(sheet, rom_signs())[0]).save(path, optimize=True)
    guide(sheet).save(os.path.join(folder, 'shop_guide.png'), optimize=True)


def main():
    args = [a for a in sys.argv[1:] if a != '--force']
    if len(args) == 4 and args[0] == 'header':
        header(json.load(open(args[1])), args[2], args[3])
    elif len(args) == 3 and args[0] == 'start':
        start(json.load(open(args[1])), args[2], '--force' in sys.argv)
    else:
        sys.exit(__doc__)


main()
