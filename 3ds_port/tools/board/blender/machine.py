"""Main boards' outer cabinet. All measurements use the playfield's board space."""
import math
import os
from pathlib import Path

import art
import numpy as np


def print_art(atlas, sapphire=False, short=False, palette=None, lettering=True):
    """Use the unused bottom of the 512 x 1024 cabinet sheet, below row 448.
    Without lettering: only what is ours, the light behind the game's logo whole."""
    root = os.path.join(os.path.dirname(__file__), '../../../../graphics/titlescreen')
    src = os.path.join(root, 'titlescreen_bg')
    tiles = np.fromfile(src + '.8bpp', np.uint8).reshape(-1, 8, 8)
    layout = np.fromfile(src + '_tilemap.bin', '<u2').reshape(32, 32)
    title_palette = np.fromfile(src + '.gbapal', '<u2').astype(np.int32)
    rgb = np.array([(title_palette >> n) & 31 for n in (0, 5, 10)]).T * 255 // 31
    title = tiles[layout & 1023].transpose(0, 2, 1, 3).reshape(256, 256)[np.linspace(0, 125, 120).round().astype(int), 20:220]
    # Remove just the connected striped title-screen background, preserving
    # white highlights within the lettering.
    bg = np.isin(title, (129, 116, 239))
    sky = np.zeros_like(bg)
    sky[0] = bg[0]
    sky[:, -1] = bg[:, -1]
    sky[:, 0] = bg[:, 0]
    for _ in range(160):
        sky[1:] |= sky[:-1] & bg[1:]
        sky[:-1] |= sky[1:] & bg[:-1]
        sky[:, 1:] |= sky[:, :-1] & bg[:, 1:]
        sky[:, :-1] |= sky[:, 1:] & bg[:, :-1]
    if not lettering:
        sky[:] = True
    y, x = np.mgrid[:120, :200]
    a = np.arctan2(y-66, x-100)
    rays = (.5 + .5*np.cos(a*26))**4
    glow = np.clip(1 - np.hypot((x-100)*.70, y-66)/92, 0, 1)
    sky_rgb = np.stack((22 + 60*glow + 18*rays, 29 + 138*glow + 37*rays,
                        96 + 135*glow + 44*rays), axis=-1).clip(0, 255)
    atlas[900:1020, :200] = np.where(sky[..., None], sky_rgb, rgb[title])

    # The concentric rubber surround and perforated steel grille fit
    # between the title and the side-panel print.
    y, x = np.mgrid[:96, :96]
    r = np.hypot(x-47.5, y-47.5)
    cone = np.full((96, 96, 3), (13, 16, 33), np.uint8)
    cone[r < 44] = (114, 132, 169)
    cone[r < 41] = (7, 9, 24)
    cone[r < 37] = (52, 65, 93)
    cone[(x % 6 < 4) & (y % 6 < 4) & (r < 37)] = (4, 8, 22)
    cone[r < 19] = (8, 11, 24)
    cone[r < 16] = (253, 183, 41)
    cone[r < 13] = (218, 29, 65)
    cone[(r < 13) & (y > 48)] = (247, 246, 232)
    cone[((abs(y-48) <= 2) & (r < 14)) | (r < 7)] = (23, 24, 45)
    cone[r < 4] = (255, 255, 255)
    atlas[900:996, 203:299] = cone

    # Ten amber seven-segment digits. Each occupies nine columns, with
    # a dark gutter so the texture filter never samples the next glyph.
    segments = ((1,1,7,3), (6,2,8,8), (6,9,8,15), (1,14,7,16),
                (0,9,2,15), (0,2,2,8), (1,7,7,10))
    atlas[998:1017, 203:296] = (12, 12, 23)
    for i, mask in enumerate((63, 6, 91, 79, 102, 109, 125, 7, 127, 111)):
        for j, (l,t,r,b) in enumerate(segments):
            x = 204 + i*9
            atlas[999+t:999+b, x+l:x+r] = (255,190,57) if mask & (1<<j) else (51, 22, 23)

    y, x = np.mgrid[:120, :208]
    dark, base, bright = palette or side_palette(sapphire, short)
    side = np.full((120, 208, 3), dark, np.uint8)
    wave = y - .45*x + 19*np.sin(.035*x)
    side[wave < 34] = base
    side[wave < 21] = bright
    side[wave < 11] = (255, 191, 61)
    side[wave < 7] = (31, 39, 79)
    side[wave < -2] = (14, 19, 47)
    side[(abs(wave-51) < 1.5) | (abs(wave+10) < 1.5)] = (254, 184, 70)
    atlas[900:1020, 302:510] = side
    return sky


INK = (14, 18, 38)
NAVY = (33, 41, 72)
RUBY = (206, 12, 49)
WINE = (94, 6, 32)
RED = (255, 65, 83)
GOLD = (255, 172, 44)
LIGHT = (255, 239, 156)
CHROME = (158, 182, 212)
WHITE = (244, 249, 255)
STEEL = (77, 95, 132)


def side_palette(sapphire, short=False):
    if short:
        return (8, 63, 53), (30, 144, 71), (161, 228, 62)
    if sapphire:
        return (12, 39, 114), (0, 102, 218), (42, 204, 255)
    return (118, 7, 40), (220, 14, 63), (255, 65, 77)


def build(model, Builder, sapphire=False, short=False, palette=None, length=216):
    dark, base, bright = palette or (side_palette(sapphire, short) if sapphire or short else (WINE, RUBY, RED))
    pieces = []

    def face(points, colour, rect=None):
        # Shorten the straight middle of the bonus cabinet, preserving
        # the depths of the backbox, legs, coin door and lockdown bar.
        if short:
            points = [(x, y - (472 - length) * min(1, max(0, (y - 80) / 340)), z) for x, y, z in points]
        verts = [b.vert(*p) for p in points]
        # The bonus panel has its own backlit artwork on sheet two.
        material = 2 if short and rect and rect[0] == .5 else 0
        f = b.face(verts, colour, material=material if rect else 1)
        if rect:
            x, y, w, h = rect
            coords = [(x, y), (x+w, y), (x+w, y+h), (x, y+h)]
            for loop in f.loops:
                u, v = coords[verts.index(loop.vert)]
                loop[b.uv].uv = (u/512, 1-v/1024)
        return f

    def link(a, c, colour):
        for i in range(len(a)):
            face([a[i-1], a[i], c[i], c[i-1]], colour)

    def box(x0, x1, y0, y1, z0, z1, colour, top=None):
        def ring(z):
            return [(x0,y0,z), (x1,y0,z), (x1,y1,z), (x0,y1,z)]
        link(ring(z0), ring(z1), colour)
        face(ring(z1), top or colour)

    def disc(x, y, z, rings, axis='y', count=10):
        last = None
        for radius, offset, colour in rings:
            ring = []
            for j in range(count):
                a = 2*math.pi*j/count
                u, v = radius*math.cos(a), radius*math.sin(a)
                ring.append((x+u, y+offset, z+v) if axis == 'y' else
                            (x+offset, y+u, z+v) if axis == 'x' else (x+u, y+v, z+offset))
            if last:
                link(last, ring, colour)
            last = ring
        face(last, colour)

    def finish():
        pieces.append(b.finish('machine', model))

    b = Builder('machine.body')
    # The playfield itself closes the top. Do not span the live floor
    # with a second full-size plane under it.
    for y in (-63,472):
        face([(-18,y,-81),(274,y,-81),(274,y,-2),(-18,y,-2)],dark)
    rim = [(-19,-64),(275,-64),(275,475),(-19,475)]
    link([(x,y,-91) for x,y in rim],[(x,y,-80) for x,y in rim],NAVY)
    # Vertical wall under the raised rear header.
    box(-18, 274, -65, -20, -8, 70, dark, INK)
    for side in (-1, 1):
        x = 128 + side*147.5
        face([(x,-61,15), (x,471,15), (x,471,-80), (x,-61,-80)], WHITE, (303,901,206,118))
        # Tapered polished legs with black levelling feet and folded flanges.
        for y, outward in ((-31,-1), (441,1)):
            def leg(z, dx, dy, w):
                return [(x+side*dx+u*w,y+dy*outward+v*w,z)
                        for u,v in ((-1,-1),(1,-1),(1,1),(-1,1))]
            shoulder = leg(-32, 0, 0, 10)
            shoe = leg(-280, 20, 17, 5)
            for k, colour in enumerate((CHROME, NAVY, STEEL, WHITE)):
                face([shoulder[k-1],shoulder[k],shoe[k],shoe[k-1]], colour)
            face(shoulder, WHITE)
            box(x+side*20-9,x+side*20+9,y+17*outward-9,y+17*outward+9,-291,-279,INK,STEEL)
        disc(x,339 if short else 374,-14,[(17,0,INK),(17,4*side,INK),(13,6*side,CHROME),
                         (12,11*side,base),(10,13*side,bright)],'x',8)
    finish()

    b = Builder('machine.rails')
    for side in (-1,1):
        # Continuous rolled metal rails follow the rise behind the ramps.
        path = [(-24,75), (57,42), (80,30), (452,28), (474,25)]
        def rail(u, h, station):
            y, z = station
            return (128+side*u, y, z+h)
        cross = [(131,-72,INK),(131,-6,NAVY),(133,-1,STEEL),(135,0,WHITE),
                 (137,0,GOLD),(143,0,base),(145,0,bright),(149,-3,CHROME),(149,-11,STEEL),
                 (147,-13,INK),(147,-66,base)]
        # Upturned end caps close the trim at the player and backbox.
        for end in (path[0], path[-1]):
            face([rail(u,h,end) for u,h,_ in cross],NAVY)
        for p,q in zip(path,path[1:]):
            for (u,h,_),(v,k,col) in zip(cross,cross[1:]):
                face([rail(u,h,p),rail(u,h,q),rail(v,k,q),rail(v,k,p)],col)
        for y in (105,218,331):
            for j in range(3):
                a = y + j*12
                def stripe(u, t):
                    return (128+side*u,t,30.5-(t-80)*2/372)
                face([stripe(137,a),stripe(143,a-4),stripe(143,a+3),stripe(137,a+7)],LIGHT)
    # Recessed display on the inclined apron. The renderer fills the
    # central black window with the live score from the two GBA registers.
    def apron(l,r,a,c,h,col):
        def pt(x,y):
            return (128+x,y,63-.43*y+h)
        face([pt(l,a),pt(r,a),pt(r,c),pt(l,c)],col)
    apron(-93,93,-19,18,3,dark)
    apron(-90,90,-18,16,4,GOLD)
    apron(-88,88,-16,14,5,INK)
    for side in (-1,1):
        for j in range(3):
            x = (97+9*j)*side
            apron(x,x+5*side,-8,6,3,LIGHT if j == 0 else bright)
    # Rolled lockdown bar across the front glass edge.
    lip = [(457,12,INK),(460,23,NAVY),(463,27,WHITE),(469,28,CHROME),
           (473,27,STEEL),(476,24,WHITE),(477,18,STEEL),(477,14,INK)]
    for (y,z,_),(v,w,col) in zip(lip,lip[1:]):
        face([(-21,y,z),(277,y,z),(277,v,w),(-21,v,w)],col)
    for x in (-21,277):
        face([(x,y,z) for y,z,_ in lip],STEEL)
    finish()

    b = Builder('machine.controls')
    box(-19,275,472,476,-80,15,base,bright)
    box(75,181,476,480,-78,-6,INK,STEEL)
    box(80,176,480,481,-74,-10,NAVY)
    for x in (100,156):
        box(x-12,x+12,481,484,-43,-14,STEEL,CHROME)
        box(x-8,x+8,484,485,-37,-17,GOLD)
        box(x-2,x+2,485,486,-33,-20,INK)
    box(101,155,481,484,-65,-46,INK,STEEL)
    disc(14,476,-16,[(17,0,INK),(17,3,INK),(13,6,CHROME),(11,10,GOLD),(9,12,LIGHT)])
    if short:
        # The bonus ball spawns on the field. No spring launcher.
        disc(242,476,-16,[(17,0,INK),(17,3,INK),(13,6,CHROME),(11,10,base),(9,12,bright)])
    else:
        disc(242,476,-20,[(19,0,INK),(19,4,INK),(14,7,CHROME),(6,8,STEEL),
                          (5,23,WHITE),(14,25,dark),(16,34,base),(12,42,bright)])
    finish()

    b = Builder('machine.backbox')
    # Octagonal case and stepped bezel, slightly reclined like a backglass.
    def front(x,z,d=0):
        return (128+x,-27-(z-70)*.13+d,z)
    def frame(w,lo,hi,r,d):
        return [front(x,z,d) for x,z in [(-w+r,lo),(w-r,lo),(w,lo+r),(w,hi-r),
                                       (w-r,hi),(-w+r,hi),(-w,hi-r),(-w,lo+r)]]
    back = frame(190,48,246,15,-52)
    face(back, dark)
    for w,lo,hi,r,d,col in [(195,43,251,18,-46,base),(195,43,251,18,-4,dark),
                              (191,47,247,16,1,bright),(186,52,242,14,3,GOLD),
                              (183,55,239,13,3,LIGHT),(178,60,234,11,0,INK)]:
        near = frame(w,lo,hi,r,d)
        link(back,near,col)
        back = near
    face(back,NAVY)
    def panel(x0,x1,lo,hi,d,col,rect=None):
        face([front(x0,hi,d),front(x1,hi,d),front(x1,lo,d),front(x0,lo,d)],col,rect)
    panel(-119,119,84,230,1,INK)
    panel(-116,116,87,227,2,CHROME)
    panel(-114,114,89,225,3,WHITE,(.5,900.5,199,119))
    for sign in (-1,1):
        x = sign*149
        for z in (125,187):
            def ring(radius,d):
                return [front(x+radius*math.cos(i*math.pi/6),z+radius*math.sin(i*math.pi/6),d)
                        for i in range(12)]
            link(ring(28,1),ring(26,5),STEEL)
            link(ring(26,5),ring(23,5),GOLD)
            panel(x-23,x+23,z-23,z+23,4,WHITE,(204,901,94,94))
        for z in (85,220):
            panel(x-17,x+17,z-3,z+3,2,bright)
            panel(x-13,x+13,z-1,z+1,3,LIGHT)
    # The raised board header hides the lower part of the speaker deck.
    panel(-116,116,67,83,2,INK)
    for i in range(-9,10):
        panel(i*12-4,i*12+4,73,78,3,LIGHT if i%2 else bright)
    finish()
    return pieces


def bonus_backglass(atlas, cabinet, background, species):
    # Keep the game's logo and its 48x32 portrait (six 16x16 metatiles).
    # Without its background: only the light, which is ours.
    panel = atlas[900:1020, :200]
    y, x = np.mgrid[:120, :200]
    glow = np.maximum(0, 1 - np.hypot(x - 149, y - 58) / 86)
    panel[:] = np.stack((9 + 86 * glow, 18 + 147 * glow, 70 + 178 * glow), axis=-1)
    if background is None:
        return
    rows = np.linspace(0, 119, 70).round().astype(int)[:, None]
    cols = np.linspace(0, 199, 116).round().astype(int)
    mask = ~background[rows, cols]
    panel[25:95, :116][mask] = cabinet[900 + rows, cols][mask]
    path = Path(__file__).resolve().parents[4] / f'graphics/mon_portraits/{species}_portrait'
    raw = np.fromfile(path.with_suffix('.4bpp'), np.uint8)
    tiles = np.stack((raw % 16, raw // 16), axis=1).reshape(2, 3, 2, 2, 8, 8)
    sprite = tiles.transpose(0, 2, 4, 1, 3, 5).reshape(32, 48)
    sprite = sprite.repeat(2, axis=0).repeat(2, axis=1)
    rgb = np.array([art.rgb(c) for c in art.palette(path.with_suffix('.gbapal'))])
    mask = sprite != sprite[0, 0]
    panel[28:92, 104:200][mask] = rgb[sprite[mask]]
