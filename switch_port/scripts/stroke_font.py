"""A small monoline font for the frontend's text, drawn by hand as strokes.

Each glyph is SVG path data in a box where the capitals' top is y=0 and the
baseline y=10 (lower case x-height at y=3), with its width. Drawn with
square caps and mitred joins (acute ones cut flat: STYLE), a crisp
geometric line at any weight, it gives the art's text one look:
scripts/intro_art.py lays it out into the intro's SVG files.
"""

# The stroke attributes every use of the font draws with.
STYLE = 'stroke-linecap="square" stroke-linejoin="miter" stroke-miterlimit="1.6"'

# glyph: (width, path data)
GLYPHS = {
    ' ': (3.0, ''),
    '.': (0.0, 'M0,9.99 V10'),
    '-': (3.6, 'M0.2,6 H3.4'),
    '©': (10.0, 'M0,5 A5,5 0 1 0 10,5 A5,5 0 1 0 0,5 Z M6.9,3.6 A2.3,2.3 0 1 0 6.9,6.4'),
    '0': (5.4, 'M0,5 A2.7,5 0 1 0 5.4,5 A2.7,5 0 1 0 0,5 Z'),
    '1': (2.6, 'M0,2.2 L2.6,0 V10'),
    '2': (5.4, 'M0.2,2.6 A2.6,2.6 0 1 1 4.5,4.8 L0,10 H5.4'),
    '3': (5.2, 'M0.3,1.4 A2.5,2.4 0 1 1 2.5,5 A2.7,2.5 0 1 1 0.1,8.7'),
    '5': (5.4, 'M5,0 H1.1 L0.6,4.5 A2.9,2.85 0 1 1 0.2,9'),
    '9': (5.4, 'M5.4,3 A2.7,3 0 1 0 5.4,3.2 V6.2 A3.4,3.8 0 0 1 0.4,9.6'),
    'A': (7.0, 'M0,10 L3.5,0 L7,10 M1.3,6.6 H5.7'),
    'C': (7.4, 'M7.2,1.8 A4.6,5 0 1 0 7.2,8.2'),
    'E': (5.4, 'M5.4,0 H0 V10 H5.4 M0,5 H4.6'),
    'F': (5.2, 'M5.2,0 H0 V10 M0,5 H4.4'),
    'G': (8.0, 'M7.2,1.8 A4.6,5 0 1 0 8,5.4 H4.6'),
    'I': (0.0, 'M0,0 V10'),
    'K': (6.0, 'M0,0 V10 M6,0 L0.4,6 M2.2,4.1 L6.2,10'),
    'M': (8.0, 'M0,10 V0 L4,7 L8,0 V10'),
    'N': (6.4, 'M0,10 V0 L6.4,10 V0'),
    'P': (6.2, 'M0,10 V0 H3.4 A2.8,2.8 0 0 1 3.4,5.6 H0'),
    'S': (5.6, 'M5.3,1.7 C4.7,0.5 3.7,0 2.7,0 C1.2,0 0.2,1 0.2,2.5 C0.2,5.7 5.6,4.4 5.6,7.5 C5.6,9 4.4,10 2.8,10 C1.6,10 0.6,9.4 0,8.3'),
    'T': (6.0, 'M0,0 H6 M3,0 V10'),
    'R': (6.4, 'M0,10 V0 H3.4 A2.75,2.75 0 0 1 3.4,5.5 H0 M3.2,5.5 L6.4,10'),
    'a': (5.4, 'M5.4,3 V10 M5.4,6.5 A2.7,3.5 0 1 0 5.4,6.6'),
    'b': (5.8, 'M0,0 V10 M0,6.5 A2.9,3.5 0 1 1 0,6.6'),
    'c': (5.4, 'M5.4,4.2 A2.9,3.5 0 1 0 5.4,8.8'),
    'd': (5.8, 'M5.8,0 V10 M5.8,6.5 A2.9,3.5 0 1 0 5.8,6.6'),
    'e': (5.8, 'M0.2,6.6 H5.8 A2.9,3.4 0 1 0 5.1,9.2'),
    'é': (5.8, 'M0.2,6.6 H5.8 A2.9,3.4 0 1 0 5.1,9.2 M2.3,1.7 L4.2,-0.4'),
    'i': (0.0, 'M0,3.4 V10 M0,0.69 V0.7'),
    'k': (5.2, 'M0,0 V10 M5,3.2 L0.3,7.6 M1.9,6.1 L5.4,10'),
    'l': (0.0, 'M0,0 V10'),
    'm': (8.4, 'M0,3.2 V10 M0,5.7 A2.1,2.6 0 0 1 4.2,5.7 V10 M4.2,5.7 A2.1,2.6 0 0 1 8.4,5.7 V10'),
    'n': (5.4, 'M0,3.2 V10 M0,6 A2.7,3 0 0 1 5.4,6 V10'),
    'o': (5.8, 'M0,6.5 A2.9,3.5 0 1 0 5.8,6.5 A2.9,3.5 0 1 0 0,6.5 Z'),
    'r': (4.0, 'M0,3.2 V10 M0,6.6 A3.2,3.6 0 0 1 4,3.4'),
    's': (5.0, 'M4.7,4.1 C4,3 0.4,2.7 0.4,4.8 C0.4,7 5,6 5,8.2 C5,10.6 0.9,10.4 0,9'),
    't': (3.8, 'M1.4,0.6 V8.4 A1.6,1.6 0 0 0 3,10 H3.8 M0,3.2 H3.6'),
    'u': (5.4, 'M0,3.2 V6.9 A2.7,3.1 0 0 0 5.4,6.9 M5.4,3.2 V10'),
}


def width(text, gap=2.4):
    """Advance of text in glyph units (cap height 10)."""
    return sum(GLYPHS[c][0] + gap for c in text) - gap


def path(text, gap=2.4):
    """Path data of text from x=0 (cap top y=0, baseline y=10)."""
    import re
    out, x = [], 0.0
    for c in text:
        w, d = GLYPHS[c]
        if d:
            # Offset every absolute x of the glyph (all its commands are
            # absolute: M L H V C A with x, y pairs).
            out.append(shift(d, x))
        x += w + gap
    return ' '.join(out)


def shift(d, dx):
    import re
    tokens = re.findall(r'[MLHVCAZ]|-?\d*\.?\d+', d)
    out, cmd, args = [], None, []

    def flush():
        if cmd is None:
            return
        if cmd == 'Z':
            out.append('Z')
            return
        a = [float(v) for v in args]
        if cmd in 'MLC':
            a = [v + dx if i % 2 == 0 else v for i, v in enumerate(a)]
        elif cmd == 'H':
            a = [v + dx for v in a]
        elif cmd == 'A':
            a = [v + dx if i % 7 == 5 else v for i, v in enumerate(a)]
        out.append(cmd + ','.join('%g' % round(v, 3) for v in a))

    for t in tokens:
        if t.isalpha():
            flush()
            cmd, args = t, []
        else:
            args.append(t)
    flush()
    return ' '.join(out)
