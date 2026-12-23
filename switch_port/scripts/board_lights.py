#!/usr/bin/env python3
"""A board's redrawn lights as the table's data: vector art over the
playfield for the remastered board backgrounds (Ruby's:
switch_port/assets/ruby_lights.svg, from ruby_lights_art.py).

    board_lights.py OUT.h NAME ART.svg
        the header nx_table.c draws them from (NAME: the arrays' prefix)
    board_lights.py --preview SCALE LAYER.png OUT.png ART.svg [STATE...]
        the pieces over a dump of the live layer (PINBALL_DUMP_TEX), each
        in its last state (unlit) or in the states named

The art is in board pixels (the 256x512 live layer's), its viewBox the box
the lights take. Two kinds of drawing:

- Pieces, <g data-piece>, one <g data-state> per look, in their own colours.
  The table shows a piece's first state whose data-when holds: conditions
  on the game's live layer, by palette index (so a palette fade changes
  nothing), separated by ';': "lit X,Y" (the pixel's index differs from
  the board's own art, every lamp off), "index X,Y N" (the pixel's index,
  16 * bank + colour, is N); none: always. data-glow: how much the lit look
  shines (as the table's lamps do).
- Bands, data-ref="out", under the pieces: there the table shows, per
  point, the colour of the nearest playfield pixel outside every band, so
  that no pixel of the original light's edge is left around the drawing.
  A map at REF_SCALE x the board's resolution holds, per texel, that pixel
  (x, y) or nothing; rows run-length coded, words of (length << 18 | code),
  code 0 for nothing, else 1 + x + 256 * y.

Triangles come from vector_art.py (the frontend's SVG subset).
"""
import io
import os
import re
import sys
import xml.etree.ElementTree as ET

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import vector_art  # noqa: E402

SCALE = 2
BAND = 1
ET.register_namespace('', 'http://www.w3.org/2000/svg')
ET.register_namespace('xlink', 'http://www.w3.org/1999/xlink')
CONDITIONS = {'lit': 0, 'index': 1}


def art_of(root, keep):
    """Triangles of the elements keep() accepts (and what they hold)."""
    tree = ET.ElementTree(root)
    hidden = []

    def holds(el):
        return keep(el) or any(holds(c) for c in el)

    def visit(el):
        for child in el:
            if keep(child):
                continue
            if holds(child):
                visit(child)
            else:
                hidden.append(child)

    visit(root)
    saved = [(el, el.get('display')) for el in hidden]
    for el in hidden:
        el.set('display', 'none')
    buf = io.BytesIO()
    tree.write(buf)
    for el, d in saved:
        if d is None:
            del el.attrib['display']
        else:
            el.set('display', d)
    buf.seek(0)
    return vector_art.Art(buf).build()


def view_of(root):
    x0, y0, w, h = (float(v) for v in re.split(r'[ ,]+', root.get('viewBox').strip()))
    return int(round(x0)), int(round(y0)), int(round(w)), int(round(h))


def band_map(root):
    """The bands' reference pixels over the box, SCALE x: an 'I' image (0
    nothing, else 1 + x + 256 * y)."""
    from PIL import Image, ImageDraw
    x0, y0, w, h = view_of(root)
    art = art_of(root, lambda el: el.get('data-ref') == 'out')
    im = Image.new('I', (w * SCALE, h * SCALE), 0)
    draw = ImageDraw.Draw(im)
    for p, q, r, _, _ in art.tris:
        # PIL fills over pixel centres at integer coordinates.
        draw.polygon([((v[0] - x0) * SCALE - 0.5, (v[1] - y0) * SCALE - 0.5) for v in (p, q, r)], fill=BAND)
    px = im.load()
    W, H = im.size
    # Board pixels whose centre is in a band, and for each the nearest not.
    inside = [[px[x * SCALE + SCALE // 2, y * SCALE + SCALE // 2] == BAND for x in range(w)] for y in range(h)]
    near = [[None if inside[y][x] else (x, y) for x in range(w)] for y in range(h)]
    # The nearest by distance between centres, searched in growing squares.
    for y in range(h):
        for x in range(w):
            if near[y][x] is not None:
                continue
            best, dist, r = None, None, 1
            while best is None or (r - 1) ** 2 < dist:
                for dy in range(-r, r + 1):
                    for dx in range(-r, r + 1):
                        if max(abs(dx), abs(dy)) != r:
                            continue
                        nx, ny = x + dx, y + dy
                        if 0 <= nx < w and 0 <= ny < h and not inside[ny][nx]:
                            d = dx * dx + dy * dy
                            if dist is None or d < dist:
                                best, dist = (nx, ny), d
                r += 1
            near[y][x] = best
    for Y in range(H):
        for X in range(W):
            if px[X, Y] != BAND:
                continue
            bx, by = X // SCALE, Y // SCALE
            fx, fy = (X + 0.5) / SCALE, (Y + 0.5) / SCALE
            best, dist = None, None
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    nx, ny = bx + dx, by + dy
                    if 0 <= nx < w and 0 <= ny < h:
                        c = near[ny][nx]
                        d = (c[0] + 0.5 - fx) ** 2 + (c[1] + 0.5 - fy) ** 2
                        if dist is None or d < dist:
                            best, dist = c, d
            px[X, Y] = 1 + (best[0] + x0) + 256 * (best[1] + y0)
    return im


def runs(im):
    px = im.load()
    W, H = im.size
    out = []
    for Y in range(H):
        run, code = 0, px[0, Y]
        for X in range(W):
            c = px[X, Y]
            if c != code or run == (1 << 14) - 1:
                out.append(run << 18 | code)
                run, code = 0, c
            run += 1
        out.append(run << 18 | code)
    return out


def parse_when(text):
    conds = []
    for part in (text or '').split(';'):
        words = part.split()
        if not words:
            continue
        kind = CONDITIONS[words[0]]
        x, y = (int(v) for v in words[1].split(','))
        conds.append((kind, x, y, int(words[2]) if kind == 1 else 0))
    return conds


def pieces(root):
    """[(name, [(state, conditions, glow, triangles)])] in the file's order."""
    out = []
    for piece in root.iter():
        if piece.get('data-piece') is None:
            continue
        states = []
        for st in piece:
            if st.get('data-state') is None:
                continue
            art = art_of(root, lambda el, st=st: el is st)
            states.append((st.get('data-state'), parse_when(st.get('data-when')), float(st.get('data-glow', 0)),
                           art.tris))
        out.append((piece.get('data-piece'), states))
    return out


def header(out, name, path):
    import struct
    root = ET.parse(path).getroot()
    box = view_of(root)
    im = band_map(root)
    upper = re.sub(r'(?<=[a-z])(?=[A-Z])', '_', name).upper()
    lines = ['/* Generated by switch_port/scripts/board_lights.py from %s: do not edit. */' % os.path.relpath(path),
             '/* The box in board pixels and the bands\' map scale; the map\'s runs, (length << 18 | code). */',
             '#define %s_BOX %d, %d, %d, %d' % (upper, *box),
             '#define %s_REF_SCALE %d' % (upper, SCALE)]
    words = runs(im)
    lines.append('static const uint32_t k%sRuns[%d] = {' % (name, len(words)))
    for i in range(0, len(words), 8):
        lines.append('    ' + ', '.join('0x%08x' % v for v in words[i:i + 8]) + ',')
    lines.append('};')
    verts = bytearray()
    conds, states, piece_list = [], [], []
    for pname, sts in pieces(root):
        if pname == 'saver':
            lines.append('#define %s_SAVER %d' % (upper, len(piece_list)))
        first = len(states)
        for sname, cs, glow, tris in sts:
            v0 = len(verts) // 12
            for p, q, r, rgba, _ in tris:
                for v, c in zip((p, q, r), vector_art.corners(rgba)):
                    verts.extend(struct.pack('<ff4B', v[0], v[1], *c))
            states.append((len(conds), len(cs), v0, len(verts) // 12 - v0, glow, sname))
            conds.extend(cs)
        piece_list.append((first, len(states) - first, pname))
    lines.append('/* Each state\'s triangles: x, y (board pixels) as floats, then R, G, B, A. */')
    lines.append('static const unsigned char k%sVertices[] __attribute__((aligned(4))) = {' % name)
    for i in range(0, len(verts), 12):
        lines.append('    ' + ','.join(str(b) for b in verts[i:i + 12]) + ',')
    lines.append('};')
    lines.append('/* kind (0 lit X,Y; 1 index X,Y N), X, Y, N */')
    lines.append('static const BoardLightCondition k%sConditions[] = {' % name)
    for c in conds or [(0, 0, 0, 0)]:
        lines.append('    {%d, %d, %d, %d},' % c)
    lines.append('};')
    lines.append('/* first condition, conditions, first vertex, vertices, glow */')
    lines.append('static const BoardLightState k%sStates[] = {' % name)
    for c0, cn, v0, vn, glow, sname in states:
        lines.append('    {%d, %d, %d, %d, %.3ff}, /* %s */' % (c0, cn, v0, vn, glow, sname))
    lines.append('};')
    lines.append('/* first state, states */')
    lines.append('static const BoardLightPiece k%sPieces[] = {' % name)
    for s0, sn, pname in piece_list:
        lines.append('    {%d, %d}, /* %s */' % (s0, sn, pname))
    lines.append('};')
    open(out, 'w').write('\n'.join(lines) + '\n')


def preview(scale, layer, out, path, chosen):
    """The lights as the table shows them, flat, over the layer dump."""
    from PIL import Image, ImageDraw
    root = ET.parse(path).getroot()
    x0, y0, w, h = view_of(root)
    S = scale * 4
    live = Image.open(layer).convert('RGB')
    lp = live.load()
    base = live.crop((x0, y0, x0 + w, y0 + h)).resize((w * S, h * S), Image.NEAREST).convert('RGBA')
    bands = band_map(root)
    bp = bands.load()
    hd = Image.new('RGBA', (w * S, h * S))
    hp = hd.load()
    for Y in range(h * S):
        for X in range(w * S):
            c = bp[X * SCALE // S, Y * SCALE // S]
            if c:
                c -= 1
                hp[X, Y] = lp[c % 256, c // 256] + (255,)
    draw = ImageDraw.Draw(hd)
    for pname, states in pieces(root):
        pick = [s for s in states if s[0] in chosen] or states[-1:]
        for _, _, _, tris in pick:
            for p, q, r, rgba, _ in tris:
                c = vector_art.corners(rgba)[0]
                draw.polygon([((v[0] - x0) * S, (v[1] - y0) * S) for v in (p, q, r)], fill=tuple(c))
    small = hd.resize((w * scale, h * scale), Image.BOX)
    base = base.resize((w * scale, h * scale), Image.NEAREST)
    Image.alpha_composite(base, small).convert('RGB').save(out)


if __name__ == '__main__':
    if sys.argv[1] == '--preview':
        preview(int(sys.argv[2]), sys.argv[3], sys.argv[4], sys.argv[5], set(sys.argv[6:]))
    else:
        header(sys.argv[1], sys.argv[2], sys.argv[3])
