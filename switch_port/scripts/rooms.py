"""Bake the two rooms into one mesh and atlas. Coordinates are table pixels."""
import math
import random
import sys
from pathlib import Path
from PIL import Image, ImageChops, ImageColor, ImageDraw, ImageFilter

rng = random.Random(37)
SIZE = 1024
atlas = Image.new("RGB", (SIZE, SIZE), "white")
tiles = {None: (1022, 1022, 1022, 1022)}
vertices = []


def tile(name, x, y, image):
    atlas.paste(image, (x, y))
    tiles[name] = (x + .5, y + .5, x + image.width - .5, y + image.height - .5)


def blend(a, b, t):
    return tuple(round(x+(y-x)*t) for x, y in zip(a, b))


def gradient(w, h, stops):
    im = Image.new("RGB", (w, h))
    draw = ImageDraw.Draw(im)
    for (lo, a), (hi, b) in zip(stops, stops[1:]):
        for j in range(lo, hi):
            c = blend(ImageColor.getrgb("#"+a), ImageColor.getrgb("#"+b), (j-lo)/(hi-lo))
            draw.line((0, j, w, j), c)
    return im


def grain(im, amount):
    noise = Image.frombytes("L", im.size, rng.randbytes(im.width*im.height))
    noise = noise.point(lambda n: 128 + (n-128)*amount/128)
    return ImageChops.add(im, noise.convert("RGB"), offset=-128)


def ball(d, x, y, r, upper, lower, ink):
    rect = (x-r, y-r, x+r, y+r)
    d.ellipse(rect, lower)
    d.pieslice(rect, 180, 360, upper)
    d.ellipse(rect, outline=ink, width=max(1, r//10))
    d.line((x-r, y, x+r, y), ink, max(1, r//6))
    for radius, colour in [(r//3, ink), (r//5, lower), (r//7, ink), (r//8, lower)]:
        d.ellipse((x-radius, y-radius, x+radius, y+radius), colour)


def wood(w, h, plank):
    im = Image.new("RGB", (w, h), "#694133")
    d = ImageDraw.Draw(im, "RGBA")
    for j in range(0, h, plank):
        for i in range(-154 + rng.randrange(154), w, 154):
            c = rng.choice(["#bc794a", "#c48452", "#d29056", "#b57347", "#cb8957"])
            d.rectangle((i, j, i+152, j+plank-2), c)
            d.line((i, j, i+152, j), "#ffdead66")
            for _ in range(plank*3):
                x = i+rng.randrange(140)
                y = j+rng.randrange(plank-1)
                d.line((x, y, min(i+152, x+rng.randrange(10, 78)), y+rng.choice([0, 0, 1])),
                       rng.choice(["#ffeda421", "#4b221321"]))
    return grain(im, 5)


def arcade_floor():
    im = Image.new("RGB", (512, 512), "#101128")
    d = ImageDraw.Draw(im, "RGBA")
    for y in range(0, 512, 46):
        for x in range(0, 512, 32):
            d.rectangle((x, y, x+31, y+45), outline="#050614")
            d.line((x+1, y+1, x+30, y+1), "#42456180")
            d.line((x+1, y+1, x+1, y+44), "#29274b77")
    # Reflected cabinet light broken up at the seams of the polished tiles.
    for i, rgb in enumerate([(250, 49, 118), (74, 109, 255), (26, 203, 255),
                             (255, 37, 118), (156, 53, 255), (34, 196, 255)]):
        cx = 256 + (-1 if i < 3 else 1)*(99+abs(i-2.5)*64-32)
        glow = Image.new("L", im.size)
        g = ImageDraw.Draw(glow)
        for y in range(68, 410):
            w = rng.randrange(13, 30)
            x = cx + rng.randrange(-8, 8)
            power = 188*math.exp(-(y-68)/104)
            g.line((x-w, y, x+w, y), int(power*rng.uniform(.25, 1)))
        blur = glow.filter(ImageFilter.GaussianBlur(12))
        glow = Image.blend(glow.filter(ImageFilter.GaussianBlur(1)), blur, .86)
        im = ImageChops.add(im, ImageChops.multiply(Image.new("RGB", im.size, rgb), glow.convert("RGB")))
    return grain(im, 3)


def bedroom_floor():
    im = wood(512, 512, 17)
    # A single woven runner under the pinball.
    d = ImageDraw.Draw(im)
    for pad, colour in [(0, "#673b2a"), (2, "#123847"), (5, "#bb8b52"), (7, "#154559"),
                        (15, "#dab77a"), (16, "#174c5c")]:
        d.rounded_rectangle((167+pad, 31+pad, 345-pad, 397-pad), 12, colour)
    for x in (178, 334):
        for y in range(48, 390, 14):
            d.polygon([(x-3, y), (x, y-4), (x+3, y), (x, y+4)], "#e2b566")
    for y in range(48, 381, 2):
        d.line((184, y, 328, y), "#194956")
    # Light through the right-hand window, with a soft penumbra.
    light = Image.new("L", im.size, 0)
    for x in (332, 386, 440):
        for y in (0, 82):
            a = x-y*.46
            ImageDraw.Draw(light).polygon([(a, y+75), (a+49, y+75), (a+13, y+151), (a-36, y+151)], 172)
    light = light.filter(ImageFilter.GaussianBlur(4)).convert("RGB")
    tint = Image.new("RGB", im.size, (85, 67, 39))
    return ImageChops.add(im, ImageChops.multiply(tint, light))


# Both floors cover 2048 by 1408 world units, starting at the back wall.
WALL = -152
floors = [arcade_floor(), bedroom_floor()]
shadows = [Image.new("L", im.size, 255) for im in floors]


def shadow(x, y, width, depth):
    left, top = (x-width/2+1024)/4, (y-WALL)/2.75
    ImageDraw.Draw(shadows[room]).rectangle((left, top, left+width/4, top+depth/2.75), 32)


def screens():
    # Two attract modes: a synthwave highway and a star field.
    im = gradient(256, 192, [(0, "0b1957"), (64, "782889"), (106, "fb5577"), (192, "141341")])
    d = ImageDraw.Draw(im)
    for y in range(21, 107):
        if y > 63 and y % 8 < 3:
            continue
        w = int(math.sqrt(43**2-(y-64)**2))
        d.line((128-w, y, 128+w, y), blend((255, 247, 132), (255, 62, 92), (y-21)/86))
    for y, shade in [(100, "#562183"), (110, "#221655")]:
        for x in range(-20, 280, 16):
            h = rng.randrange(7, 29) + abs(128-x)//6
            d.polygon([(x-30, y), (x, y-h), (x+42, y)], shade)
            d.line((x, y-h, x+42, y), "#df5192")
    d.rectangle((0, 110, 255, 191), "#1b1756")
    for x in range(-440, 780, 40):
        d.line((128, 110, x, 192), "#6550cf", 1)
    for y in (113, 118, 126, 138, 155, 179):
        d.line((0, y, 256, y), "#8860ef")
    d.polygon([(117, 110), (139, 110), (225, 192), (31, 192)], "#130e30")
    for sign in (-1, 1):
        d.line((128+sign*11, 110, 128+sign*97, 192), "#fa3584", 3)
        for y in (118, 132, 161):
            d.line((128+sign*(y-110)//2, y, 128+sign*(y-110)*.75, y+(y-110)//2), "#ffdfb4", 3)
    space = gradient(256, 192, [(0, "071631"), (94, "13466e"), (192, "070d28")])
    d = ImageDraw.Draw(space)
    for _ in range(165):
        x, y = rng.randrange(256), rng.randrange(192)
        d.line((x, y, x, y+rng.randrange(3)), "#85eafa")
    for row, c in enumerate(("#ff6486", "#feb54c", "#47e7db")):
        for x in range(32, 235, 32):
            y = 31+row*27
            d.polygon([(x-11, y+7), (x-7, y-5), (x, y), (x+7, y-5), (x+11, y+7),
                       (x+5, y+3), (x, y+8), (x-5, y+3)], c)
            d.rectangle((x-2, y+1, x+2, y+3), "#102446")
    d.polygon([(98, 171), (110, 143), (122, 171), (110, 166)], "#fff19e")
    for y in (106, 127):
        d.line((110, y, 110, y+7), "#fff496", 3)
    for i, screen in enumerate((im, space)):
        d = ImageDraw.Draw(screen, "RGBA")
        d.polygon([(0, 0), (135, 0), (50, 192), (0, 192)], "#aeecff1c")
        for y in range(0, 192, 3):
            d.line((0, y, 255, y), "#11073644")
        d.rounded_rectangle((0, 0, 255, 191), 23, outline="#111225", width=9)
        tile("crt"+str(i), i*256, 512, screen)


screens()

def cabinet_art():
    # Backlit marquee with an outlined mountain skyline.
    im = gradient(256, 64, [(0, "0b1336"), (38, "6474a6"), (64, "0d1033")])
    d = ImageDraw.Draw(im)
    d.ellipse((101, 6, 155, 60), "#fcffff")
    for x in range(-10, 290, 28):
        y = rng.randrange(19, 51)
        d.polygon([(x-46, 64), (x, y), (x+50, 64)], "#131733")
        d.line((x-46, 64, x, y, x+50, 64), "#d8faff", 2)
    for x in range(9, 250, 13):
        d.point((x, rng.randrange(3, 25)), "white")
    tile("marquee", 0, 704, im)
    im = gradient(256, 56, [(0, "0b1336"), (29, "495085"), (56, "0d1033")])
    d = ImageDraw.Draw(im)
    for _ in range(110):
        x, y = rng.randrange(256), rng.randrange(56)
        d.line((x, y, x+1, y), "#abbcef")
    for x in (24, 54, 84):
        for a in (x, 255-x):
            d.line((a-14, 26, a, 17, a+14, 26), "#95c6fb", 3)
            d.line((a-14, 36, a, 27, a+14, 36), "#566abb", 2)
    d.ellipse((106, 6, 150, 50), "#eefcff")
    d.ellipse((110, 9, 144, 43), "#8084bc")
    d.polygon([(90, 43), (165, 12), (138, 30)], "#ffffff")
    tile("orbit", 768, 704, im)

    im = gradient(256, 64, [(0, "151329"), (38, "393957"), (64, "101020")])
    d = ImageDraw.Draw(im)
    for y in (4, 58):
        d.line((4, y, 252, y), "#8789aa")
    for x, y, r, c in [(61, 33, 24, "#13142a"), (134, 36, 14, "#f23768"),
                       (172, 25, 14, "#ffc438"), (209, 32, 14, "#28def2")]:
        d.ellipse((x-r-3, y-r, x+r+3, y+r+4), "#050815", "#828aa5", 2)
        d.ellipse((x-r, y-r, x+r, y+r), c, "#283451", 2)
        d.arc((x-r+3, y-r+2, x+r-3, y+r-4), 206, 310, "#fffad8", 2)
    tile("deck", 256, 704, im)

    im = gradient(256, 256, [(0, "050518"), (155, "292642"), (256, "0a0a15")])
    d = ImageDraw.Draw(im)
    for x in (4, 247):
        d.rectangle((x, 0, x+4, 255), "#66728b")
    for x in (19, 235):
        for y in (10, 235):
            d.ellipse((x-2, y-2, x+2, y+2), "#b0b3cc")
    for i, colour in enumerate(("#454a78", "#727fad", "#262b54")):
        d.line((0, 45+i*13, 69, 124+i*13, 185, 124+i*13, 255, 45+i*13), colour, 5)
    d.rounded_rectangle((70, 18, 186, 168), 10, "#0b0b19", "#545775", 3)
    d.rounded_rectangle((77, 24, 179, 161), 6, "#212031", "#05060c", 2)
    for x in (88, 137):
        d.rectangle((x, 39, x+30, 83), "#0b0a15", "#596173", 2)
        d.rectangle((x+4, 43, x+26, 78), "#ff374e", "#ffa573", 3)
        d.rectangle((x+13, 48, x+17, 72), "#530e36")
        d.rectangle((x, 114, x+30, 147), "#07070e", "#3a3b4e", 2)
    # The projecting control deck hides the upper part of the coin door.
    im.paste(im.crop((70, 18, 187, 169)).resize((117, 124)), (70, 82))
    d.rectangle((69, 17, 187, 81), "#101024")
    for x in range(49, 206, 9):
        d.rounded_rectangle((x, 218, x+4, 242), 2, "#050413", "#343650")
    tile("coin", 0, 768, im)


def bedroom_art():
    # Woven quilt with piping, quilting seams and a stitched crest.
    im = Image.new("RGB", (256, 256), "#154467")
    d = ImageDraw.Draw(im)
    for x in range(-256, 512, 38):
        d.line((x, 0, x+256, 256), "#265675", 2)
        d.line((x, 0, x-256, 256), "#113756", 2)
    for y in (11, 235):
        d.rectangle((0, y, 255, y+6), "#dd9851")
        d.line((0, y+10, 255, y+10), "#ffe49b", 2)
    for r, c in [(91, "#102e4c"), (87, "#ebbc75"), (83, "#183750")]:
        d.ellipse((128-r, 128-r, 128+r, 128+r), c)
    for a in range(0, 360, 6):
        d.arc((49, 49, 207, 207), a, a+3, "#e5ad61", 2)
    ball(d, 128, 128, 70, "#d94b40", "#ffedc9", "#142a44")
    for x in (23, 233):
        for y in (44, 128, 212):
            d.polygon([(x-7, y), (x-2, y-2), (x, y-10), (x+2, y-2), (x+7, y),
                       (x+2, y+2), (x, y+10), (x-2, y+2)], "#ffc764")
    tile("quilt", 256, 768, grain(im, 7))

    im = wood(256, 192, 32)
    d = ImageDraw.Draw(im, "RGBA")
    d.rectangle((0, 0, 255, 191), "#3c1f1455")
    d.rounded_rectangle((36, 38, 216, 174), 6, "#432318ab")
    d.rounded_rectangle((32, 32, 212, 168), 5, "#37655f", "#233940", 3)
    for x in (61, 129):
        d.rectangle((x+2, 61, x+66, 146), "#123235")
        d.rectangle((x, 58, x+65, 143), "#ffe9bd", "#af9065", 2)
        for y in range(73, 136, 8):
            d.line((x+6, y, x+59, y), "#7798a3")
    d.line((70, 60, 70, 141), "#cf7255")
    d.line((120, 60, 120, 123), "#ce4a49", 3)
    d.line((153, 111, 198, 155), "#1b3827", 6)
    d.line((152, 108, 197, 152), "#ffb727", 5)
    d.line((192, 147, 197, 152), "#eb5366", 5)
    tile("desk", 512, 512, im)

    im = gradient(256, 192, [(0, "539bd0"), (98, "ffe5ae"), (192, "f3b974")])
    d = ImageDraw.Draw(im)
    for y, col in [(117, "#779db3"), (144, "#537d82"), (168, "#355b57")]:
        for x in range(-32, 300, 24):
            h = rng.randrange(12, 42)
            d.polygon([(x-65, y), (x, y-h), (x+64, y)], col)
        d.rectangle((0, y, 256, 192), col)
    for _ in range(210):
        x = rng.randrange(256)
        y = rng.randrange(146, 200)
        d.ellipse((x-8, y-8, x+8, y+8), rng.choice(["#326859", "#4c8f73", "#81a358"]))
    tile("view", 768, 512, im.filter(ImageFilter.GaussianBlur(2)))
    oak = wood(256, 128, 128)
    tile("oak", 512, 704, oak)
    pool = Image.new("RGB", (192, 112))
    for j in range(112):
        for i in range(192):
            t = math.exp(-((i-96)/77)**2 - ((j-52)/48)**2)
            pool.putpixel((i, j), blend((0, 0, 0), (89, 73, 31), t))
    tile("lamplight", 896, 910, ImageChops.add(oak.resize(pool.size), pool).resize((124, 112)))

    im = gradient(256, 180, [(0, "673b2b"), (180, "8c4d2e")])
    d = ImageDraw.Draw(im)
    for j in range(3):
        y = j*60
        d.rectangle((4, y+3, 251, y+55), "#cb8852", "#e7aa65", 2)
        d.rectangle((15, y+10, 240, y+49), "#b87647", "#a8653a", 2)
        for x in (65, 191):
            d.ellipse((x-8, y+22, x+8, y+40), "#623d2a")
            d.ellipse((x-7, y+20, x+7, y+34), "#e8b568", "#714937", 2)
    tile("drawers", 512, 832, grain(im, 5))

    # Framed coastal print above the headboard.
    im = gradient(248, 146, [(0, "174066"), (67, "d27b64"), (104, "ffc06b"), (146, "206580")])
    d = ImageDraw.Draw(im)
    d.ellipse((133, 34, 196, 97), "#ffdf94")
    for y, shade in [(96, "#825369"), (105, "#433652"), (120, "#21364d")]:
        d.polygon([(0, y-29), (28, y-21), (58, y-33), (100, y-12), (130, y),
                   (200, y-5), (248, y-31), (248, 146), (0, 146)], shade)
    for y in range(108, 146, 3):
        w = rng.randrange(3, 24)
        d.line((163-w, y, 163+w, y), "#eea269")
    d.rectangle((0, 0, 247, 145), outline="#f8e6be", width=9)
    tile("coast", 768, 762, grain(im, 4))
    # Warm lamplight on the wall behind the nightstand.
    im = Image.new("RGB", (192, 112))
    for j in range(112):
        for i in range(192):
            t = math.exp(-((i-96)/45)**2 - ((j-75)/33)**2)
            im.putpixel((i, j), blend((126, 145, 132), (255, 202, 117), t))
    tile("wall", 768, 910, im.resize((126, 112)))


cabinet_art()
bedroom_art()


def quad(points, colour, texture=None, levels=(1, 1, 1, 1)):
    u, v, r, b = tiles[texture]
    uv = [(u, v), (r, v), (r, b), (u, b)]
    rgb = ImageColor.getrgb("#" + colour)
    for i in (0, 1, 2, 0, 2, 3):
        vertices.append((points[i], tuple(a/SIZE for a in uv[i]), tuple(round(c*levels[i]) for c in rgb)))


def top(x, y, z, w, depth, colour, texture=None, levels=(1, 1, 1, 1)):
    l, r = x-w/2, x+w/2
    quad([(l,y,z), (r,y,z), (r,y+depth,z), (l,y+depth,z)], colour, texture, levels)


def front(x, y, z, w, h, colour, texture=None, lean=0, levels=(1, 1, 1, 1)):
    l, r = x-w/2, x+w/2
    quad([(l,y-lean,z+h), (r,y-lean,z+h), (r,y,z), (l,y,z)], colour, texture, levels)


def box(x, y, z, w, depth, h, lid, face, side, texture=None, surface=None):
    a = x - math.copysign(w/2, x)
    b = y+depth
    quad([(a,y,z+h), (a,b,z+h), (a,b,z), (a,y,z)], side, levels=(.72, 1, .7, .52))
    front(x, b, z, w, h, face, texture, levels=(.87, 1, .76, .68))
    top(x, y, z+h, w, depth, lid, surface, (.78, .82, 1, .94))


def lathe(x, y, z, profile, segments=10):
    # Paint the far half first, then the rim facing the camera.
    for (r, h, colour), (r2, h2, _) in zip(profile, profile[1:]):
        for i in range(-segments//2, segments//2):
            a, b = i*math.tau/segments, (i+1)*math.tau/segments
            def point(angle, radius, height):
                return (round(x+math.cos(angle)*radius, 2), round(y+math.sin(angle)*radius, 2), z+height)
            def light(angle):
                return .84 + .16*math.cos(angle-.92) if room else .66 + .33*math.cos(angle-.92)
            brightness = (light(a), light(b), .84*light(b), .84*light(a))
            if r2 == 0:
                brightness = (1.1, 1.1, light(b), light(a))
            quad([point(a, r2, h2), point(b, r2, h2), point(b, r, h), point(a, r, h)],
                 colour, levels=brightness)


def shell(neon):
    name = "grid" if neon else "wood"
    tile(name, room*512, 0, floors[room])
    top(0, -1800, 0, 4800, 4000, "101024" if neon else "745039")
    top(0, WALL, 0, 2048, 1408, "ffffff", name)
    # The widest camera setting sees beyond the outer cabinets. Continue
    # the floor by reflecting only its unoccupied outer strips.
    u, v, r, b = tiles[name]
    for sign, edge in [(-1, u), (1, r)]:
        strip = "edge" + str(sign)
        tiles[strip] = (u+128, v, edge, b) if sign < 0 else (edge, v, r-128, b)
        top(sign*1280, WALL, 0, 512, 1408, "ffffff", strip)
    if neon:
        front(0, WALL, 0, 4800, 1500, "131432", levels=(.46,.65,1,.65))
        for z, c in ((23, "3851c2"), (488, "b138c5"), (504, "3489d5")):
            front(0, WALL+1, z, 3200, 6, c)
    else:
        front(0, WALL, 0, 4800, 1500, "7e9184")
        front(-288, WALL+1, 0, 615, 691, "ffffff", "wall")
        front(0, WALL+1, 0, 3200, 91, "674332")
        for x in range(-900, 920, 46):
            front(x, WALL+2, 5, 43, 82, "916047")
        box(0, WALL, 89, 3100, 10, 8, "ebc38d", "c08b5f", "724735")


def cabinet(x, game, trim):
    y = WALL+3
    shadow(x, y, 262, 258)
    box(x, y, 0, 226, 226, 18, "212437", "0a0a17", "101329")
    box(x, y, 18, 242, 237, 190, "272840", "ffffff", "242241", "coin")
    front(x, y+238, 22, 234, 4, trim)
    for dx in (-117, 117):
        front(x+dx, y+238, 18, 4, 190, trim, levels=(.84,.84,.29,.29))
    # Recessed monitor with raked side panels and a bevel around the glass.
    a = x - math.copysign(121, x)
    quad([(a,y,353), (a,y+114,353), (a,y+199,208), (a,y,208)], "252540", levels=(.5,.9,1,.6))
    for width, h, z, col in [(242,145,208,trim), (234,145,208,"0c0b1c"),
                              (213,134,212,"404055"), (209,130,214,"080915")]:
        front(x, y+199-(z-208)*.59, z, width, h, col, lean=h*.59)
    front(x, y+193, 218, 202, 121, "ffffff", game, 71)
    box(x, y, 353, 242, 142, 56, "292843", "121120", "202039")
    sign = "marquee" if game == "crt0" else "orbit"
    front(x, y+142, 358, 230, 46, trim, sign, levels=(1, 1.3, 1.15, .95))
    front(x, y+142, 353, 239, 3, trim)
    for dy in range(32, 99, 9):
        top(x, y+dy, 409, 143, 4, "0b0b1e")
    for dx in (-118, 118):
        top(x+dx, y, 409, 5, 142, trim)
    box(x, y+191, 184, 246, 78, 26, trim, "191424", "1a1b32")
    front(x, y+269, 196, 246, 6, trim)
    top(x, y+194, 211, 238, 72, "ffffff", "deck")
    box(x-62, y+226, 211, 7, 7, 24, "eeeeff", "b6afce", "76648e")
    lathe(x-62, y+230, 229, [(6,0,"b12848"), (13,8,"ff395d"), (12,18,"ff7a83"),
                             (7,24,"ffb3bb"), (0,25,None)], 8)


room = 0
shell(True)
# One bank against the back wall. Cabinets are spaced 256 apart with
# a wider central bay for the pinball. The entire aisle stays clear.
for sign, palette in [(-1, ("36dffa", "846bff", "ff527a")), (1, ("ff4787", "a463ff", "23dbe7"))]:
    for i in (2, 1, 0):
        cabinet(sign*(362+256*i), "crt"+str((i+(sign>0)) % 2), palette[i])
split = len(vertices)


def bed(x, y):
    box(x, y, 297, 286, 12, 183, "925838", "623b30", "5a3b2c")
    front(x, y+13, 305, 269, 167, "ffffff", "coast")
    shadow(x, y, 351, 673)
    box(x, y, 0, 349, 28, 228, "fac485", "ffffff", "784029", "oak")
    box(x, y, 221, 358, 36, 15, "efb978", "b7784a", "95553b")
    box(x, y+28, 0, 315, 626, 47, "926046", "754331", "61372a")
    box(x, y+28, 47, 343, 634, 31, "cd8550", "b6744a", "a26947", "oak")
    box(x, y+29, 78, 332, 625, 48, "fff4da", "cbb69f", "b99f89")
    # Tapered seams and a domed cotton pillow. Trace longitudinal strips
    # from the headboard towards the foot of the bed.
    def pillow(u, v):
        puff = (max(0, 1-u*u)*max(0, 1-v*v))**.45
        return (round(x+129*u*(1-.07*v*v), 2), round(y+100+60*v*(1-.07*u*u), 2),
                round(127+38*puff, 2)), .77+.23*puff+.09*u-.11*v
    for j in range(6):
        for i in range(8):
            patches = [pillow((i+a)/4-1, (j+b)/3-1) for a, b in ((0,0), (1,0), (1,1), (0,1))]
            points, levels = zip(*patches)
            quad(points, "fff4da", levels=levels)
    box(x, y+167, 94, 346, 489, 48, "1e415e", "142c4d", "142c4d")
    top(x, y+213, 143, 346, 424, "ffffff", "quilt", (.65, .9, 1, .71))
    box(x, y+167, 139, 350, 52, 13, "50889a", "255675", "143348")
    top(x, y+209, 153, 350, 4, "f8c577")
    front(x, y+656, 106, 346, 4, "df9956")
    box(x, y+658, 34, 352, 19, 62, "efba77", "ffffff", "774330", "oak")


def nightstand(x, y):
    shadow(x, y, 141, 160)
    box(x, y, 0, 134, 139, 126, "c7814b", "ffffff", "9e6142", "drawers")
    box(x, y, 126, 145, 147, 12, "ffffff", "c88851", "915135", surface="lamplight")
    lathe(x, y+69, 138, [(35,0,"493432"), (35,6,"dda75d"), (8,11,"c78e4f"),
                         (6,74,"ffe5ab"), (53,74,"ffd28a"), (34,139,"ffdc8d"), (30,139,"fff4cc"), (0,135,None)], 16)


def study(x, y):
    # Window aligned with the desk, a chair tucked under its front rail.
    box(x, y, 263, 446, 16, 300, "ffdfa4", "754632", "7c5034")
    front(x, y+16, 277, 418, 272, "ffffff", "view")
    for dx in (-72, 72):
        front(x+dx, y+17, 277, 11, 272, "fff1bc")
    front(x, y+17, 412, 418, 10, "ffe9b2")
    box(x, y, 251, 467, 43, 16, "ffe6ac", "bd834e", "764533")
    shadow(x, y, 445, 222)
    box(x-192, y+12, 0, 24, 187, 184, "c88e55", "ad6e45", "905337")
    box(x+141, y+9, 0, 134, 190, 184, "9e5839", "ffffff", "8f4e32", "drawers")
    front(x, y+194, 156, 398, 28, "865435")
    box(x, y, 184, 443, 218, 18, "ffe6ba", "d09254", "845034", surface="oak")
    top(x-46, y+6, 203, 260, 204, "fff5de", "desk", (.79,.93,1,.92))
    for i, c in enumerate(("305780", "a54538", "377964")):
        box(x+143-i*4, y+53, 202+i*18, 99, 120, 17, c, "ffdc9b", c)
        top(x+143-i*4, y+66, 219+i*18, 84, 3, "fbd88c")
    x -= 46
    y += 180
    shadow(x, y, 158, 158)
    for dx in (-69, 69):
        box(x+dx, y, 0, 19, 18, 110, "efad69", "b3754c", "855032")
    box(x, y, 103, 164, 146, 19, "b57a48", "97603f", "613a2a")
    box(x, y, 122, 159, 134, 21, "397478", "204e5a", "203f48")
    for dx in (-69, 69):
        box(x+dx, y+137, 0, 19, 18, 235, "efad69", "b3754c", "855032")
    box(x, y+136, 179, 166, 19, 50, "eeb670", "ffffff", "885634", "oak")
    front(x, y+155, 188, 140, 3, "80502c")


room = 1
shell(False)
bed(-545, WALL+4)
nightstand(-288, WALL+7)
study(502, WALL+4)

for i, surface in enumerate(floors):
    # Local contact shadows and softer indirect occlusion, baked once.
    room = i
    shadow(0, -95, 363, 640)
    hard = shadows[i].filter(ImageFilter.GaussianBlur(3))
    soft = shadows[i].filter(ImageFilter.GaussianBlur(15))
    mask = Image.blend(hard, soft, .68)
    if i == 1:
        # Keep the chair legs grounded inside the broader shadow.
        feet = Image.new("L", mask.size, 255)
        for x in (387, 525):
            for y in (41, 178):
                cx, cy = (x+1024)/4, (y-WALL)/2.75
                ImageDraw.Draw(feet).ellipse((cx-4, cy-5, cx+4, cy+5), 28)
        mask = ImageChops.multiply(mask, feet.filter(ImageFilter.GaussianBlur(2)))
    mask = mask.convert("RGB")
    atlas.paste(ImageChops.multiply(surface, mask), (i*512, 0))

with Path(sys.argv[1]).open("w") as out:
    print(f"#define ROOM_SIZE {SIZE}\n#define ROOM_SPLIT {split}\nstatic const RoomVertex kRooms[] = {{", file=out)
    for vertex in vertices:
        print("{" + ",".join("{" + ",".join(map(str, field)) + "}" for field in vertex) + "},", file=out)
    print("};\nstatic const unsigned char kRoomAtlas[] =", file=out)
    data = atlas.convert("RGBA").tobytes()
    escapes = [f'\\{b:03o}' for b in range(256)]
    for i in range(0, len(data), 64):
        print('"' + ''.join(escapes[b] for b in data[i:i+64]) + '"', file=out)
    print(";", file=out)
print(f"Room triangles: neon {split//3}, trainer {(len(vertices)-split)//3}")
