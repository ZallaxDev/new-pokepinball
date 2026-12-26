#!/usr/bin/env python3
"""Distance field fonts for the frontend's run-time text (fe_draw.c's
FeDraw_Text): Noto Sans Black and Bold, the weights the frontend's pictures
use (scripts/menu_art.py), rendered large and turned into small distance
atlases, written as one C header. Run by hand when the character set
changes (the build says so: scripts/texts.py checks every letter of the
tables against this header); the header is kept in git, so builds need
neither the fonts nor this script.

    python3 scripts/fe_font.py [FONT_DIR [CJK_DIR]] > src/fe_font.h

The letters: those of every language the game is in or will be (English,
Spanish, French, German, Italian, Portuguese, Japanese's kana and
punctuation), and any other the text tables (texts/*.txt, texts/dex*/*.txt, texts/news/*.txt) use, such as the
Japanese texts' kanji; and those of a second set (scripts/texts.py's
TEXTS_SET) when TEXTS_MORE names its folder. Noto Sans has no Japanese: what it lacks comes from
Noto Sans CJK JP, same weights and licence (CJK_DIR/NotoSansCJK-WEIGHT.ttc,
its first face, the Japanese one).

Each texel is the distance to the glyph's outline, 128 on it, more inside,
SPREAD render pixels to the 0..255 range: wide enough for the frontend's
outlined text. The atlases go into the header deflated (zlib), a sixth of
their size; fe_draw.c inflates them once. Noto Sans and Noto Sans CJK: SIL
Open Font License 1.1 (embedding allowed; the notice goes with it, see the
header this writes).
"""
import glob
import os
import sys
import zlib

import numpy as np
from PIL import Image, ImageDraw, ImageFont

HERE = os.path.dirname(os.path.abspath(__file__))
TEXTS = os.path.join(HERE, '..', 'texts')


def chars(*ranges):
    return [chr(c) for a, b in ranges for c in range(a, b + 1)]


# No ♥ in Noto Sans: drawn as a shape where needed (FeUi_Heart).
LATIN = (chars((0x20, 0x7e), (0xa0, 0xff))   # ASCII, Latin-1: á ç ñ ß ü ã ¿ « ° and a soft hyphen
         + list('ŒœŸẞ‑–—‘’‚“”„…‹›€™•·×'))       # œ for French, ẞ, German and French quotes
JAPANESE = (chars((0x3000, 0x3003), (0x3005, 0x3007), (0x3008, 0x3011), (0x3014, 0x301f),  # 、。「」『』【】〜
                  (0x3041, 0x3096), (0x309b, 0x309e),   # hiragana
                  (0x30a1, 0x30fe),                     # katakana, ・ and ー
                  (0xff01, 0xff5e))                     # full-width ！？（）：０-９Ａ-Ｚ
            + list('日本語♂♀★☆○●◎◇◆□■△▲▽▼※→←↑↓'))
# No ink, whatever the font has: spaces, and the soft hyphen (a place where a
# long word may be broken, with a hyphen; nothing elsewhere).
BLANK = {' ': None, ' ': None, ' ': None, '　': None, '­': 0.0}
BIG = 192          # render size (pixels per em)
SCALE = 4          # atlas texels are SCALE render pixels
SPREAD = 40        # render pixels of distance mapped to the 0..255 range
ATLAS_W = 2048
MAX_ATLAS_H = 4096  # what every GPU the game runs on takes


def table_chars():
    """The letters the text tables use."""
    used = set()
    paths = glob.glob(os.path.join(TEXTS, '*.txt')) + glob.glob(os.path.join(TEXTS, 'dex*', '*.txt'))
    paths += glob.glob(os.path.join(TEXTS, 'news', '*.txt'))
    if os.environ.get('TEXTS_MORE'):
        paths += glob.glob(os.path.join(os.environ['TEXTS_MORE'], '*.txt'))
    for path in paths:
        with open(path, encoding='utf-8') as file:
            used |= {c for c in file.read() if ord(c) >= 32 and c != '﻿'}
    return used


def sdf(mask):
    """Signed distance (render pixels) of a boolean mask, positive inside."""
    h, w = mask.shape
    edge = mask ^ np.roll(mask, 1, 0) | mask ^ np.roll(mask, 1, 1)
    ey, ex = np.nonzero(edge)
    ys = np.arange(SCALE // 2, h, SCALE)
    xs = np.arange(SCALE // 2, w, SCALE)
    gy, gx = np.meshgrid(ys, xs, indexing='ij')
    if len(ey) == 0:
        return np.full(gy.shape, -SPREAD, np.float32)
    best = np.full(gy.shape, 1e9, np.float32)
    for i in range(0, len(ey), 256):
        dy = gy[..., None] - ey[None, None, i:i + 256]
        dx = gx[..., None] - ex[None, None, i:i + 256]
        best = np.minimum(best, np.sqrt((dy * dy + dx * dx).min(-1)))
    inside = mask[gy, gx]
    return np.where(inside, best, -best)


def has(face, ch):
    """Whether face has a glyph of its own for ch (not its empty box)."""
    mask = face.getmask(ch)
    return mask.getbbox() is not None and bytes(mask) != bytes(face.getmask('￿'))


def letters():
    """Every letter, ASCII first and in order (fe_draw.c finds those by
    their code), then the rest by code (found by halves)."""
    every = set(LATIN) | set(JAPANESE) | table_chars()
    ascii_ = [chr(c) for c in range(32, 127)]
    return ascii_ + sorted(every - set(ascii_))


def build(path, cjk_path, wanted):
    font = ImageFont.truetype(path, BIG)
    cjk = ImageFont.truetype(cjk_path, BIG, index=0)
    ascent, descent = font.getmetrics()
    pad = SPREAD
    cell_h = (ascent + descent + 2 * pad) // SCALE
    glyphs, missing = [], []
    for ch in wanted:
        if ch in BLANK:
            face = font if font.getlength(ch) > 0 or ch == '­' else cjk
            advance = BLANK[ch] if BLANK[ch] is not None else face.getlength(ch)
            glyphs.append((ch, np.zeros((cell_h, 1), np.uint8), 0.0, advance / SCALE))
            continue
        face = font if has(font, ch) else cjk if has(cjk, ch) else None
        if face is None:
            missing.append(ch)
            continue
        left, _, right, _ = face.getbbox(ch)
        advance = face.getlength(ch)
        w = max(1, right - left) + 2 * pad
        w += (-w) % SCALE
        img = Image.new('L', (w, cell_h * SCALE), 0)
        # (On the Latin font's baseline.)
        ImageDraw.Draw(img).text((pad - left, pad + ascent), ch, font=face, fill=255, anchor='ls')
        d = sdf(np.array(img) > 127)
        tex = np.clip(128 + d * (127 / SPREAD), 0, 255).astype(np.uint8)
        glyphs.append((ch, tex, (left - pad) / SCALE, advance / SCALE))
    if missing:
        sys.exit(f'{os.path.basename(path)}: no glyph in it nor in {os.path.basename(cjk_path)} for '
                 + ' '.join(f'{c} (U+{ord(c):04X})' for c in missing))
    x = y = 0
    places = []
    for ch, tex, _, _ in glyphs:
        if x + tex.shape[1] > ATLAS_W:
            x, y = 0, y + cell_h + 1
        places.append((x, y))
        x += tex.shape[1] + 1
    atlas_h = y + cell_h
    if atlas_h > MAX_ATLAS_H:
        sys.exit(f'the atlas is {ATLAS_W}x{atlas_h}, more than {MAX_ATLAS_H} high: too many letters')
    atlas = np.zeros((atlas_h, ATLAS_W), np.uint8)
    for (_, tex, _, _), (px, py) in zip(glyphs, places):
        atlas[py:py + tex.shape[0], px:px + tex.shape[1]] = tex
    return dict(glyphs=glyphs, places=places, atlas=atlas, cell_h=cell_h,
                ascent=(ascent + pad) / SCALE, line=(ascent + descent) / SCALE,
                cap=(font.getbbox('H')[3] - font.getbbox('H')[1]) / SCALE)


def main():
    fonts = sys.argv[1] if len(sys.argv) > 1 else '/usr/share/fonts/noto'
    cjk = sys.argv[2] if len(sys.argv) > 2 else '/usr/share/fonts/noto-cjk'
    wanted = letters()
    out = sys.stdout
    out.write('/* Generated by switch_port/scripts/fe_font.py from Noto Sans Black and Bold.\n'
              ' * Noto Sans: Copyright 2022 The Noto Project Authors\n'
              ' * (https://github.com/notofonts/latin-greek-cyrillic), licensed under the\n'
              ' * SIL Open Font License, Version 1.1 (https://openfontlicense.org).\n'
              ' * The Japanese letters, from Noto Sans CJK JP (https://github.com/notofonts/noto-cjk):\n'
              ' * Copyright 2014-2021 Adobe (http://www.adobe.com/), with Reserved Font Name\n'
              ' * \'Source\', under the same licence. */\n')
    out.write(f'#define FE_FONT_EM {BIG / SCALE:.2f}f /* atlas texels per em */\n')
    out.write('typedef struct { unsigned code; short x, y, w; float bearing, advance; } FeGlyph;\n')
    out.write('/* atlas: atlasW x atlasH bytes, deflated (zlib) into packed bytes. */\n')
    out.write('typedef struct { const FeGlyph *glyphs; int count, atlasW, atlasH, cellH;\n'
              '                 float ascent, line, cap, spread; const unsigned char *atlas; unsigned packed; } FeFontData;\n')
    for name, weight in (('Black', 'Black'), ('Bold', 'Bold')):
        f = build(os.path.join(fonts, f'NotoSans-{weight}.ttf'), os.path.join(cjk, f'NotoSansCJK-{weight}.ttc'), wanted)
        out.write(f'static const FeGlyph kFe{name}Glyphs[{len(f["glyphs"])}] = {{\n')
        for (ch, tex, bearing, advance), (px, py) in zip(f['glyphs'], f['places']):
            out.write(f'    {{{ord(ch)}, {px}, {py}, {tex.shape[1]}, {bearing:.2f}f, {advance:.2f}f}},\n')
        out.write('};\n')
        packed = zlib.compress(f['atlas'].tobytes(), 9)
        out.write(f'static const unsigned char kFe{name}Atlas[{len(packed)}] = {{\n')
        for i in range(0, len(packed), 40):
            out.write(','.join(str(v) for v in packed[i:i + 40]) + ',\n')
        out.write('};\n')
        out.write(f'static const FeFontData kFe{name} = {{kFe{name}Glyphs, {len(f["glyphs"])}, {ATLAS_W}, '
                  f'{f["atlas"].shape[0]}, {f["cell_h"]}, {f["ascent"]:.2f}f, {f["line"]:.2f}f, {f["cap"]:.2f}f, '
                  f'{SPREAD / SCALE:.2f}f, kFe{name}Atlas, {len(packed)}}};\n')
        print(f'{name}: {len(f["glyphs"])} letters, atlas {ATLAS_W}x{f["atlas"].shape[0]}, '
              f'{len(packed)} bytes deflated', file=sys.stderr)


main()
