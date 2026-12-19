"""Bake both tables' enamel inserts in board order. No system font dependency."""
import math
import struct
from PIL import Image, ImageDraw

S = 4
ink = "#17234d"
letters = {
    "A": "0602204246 0444", "B": "06003041423003 033344453606",
    "C": "4130100105163645",
    "E": "40000646 0333", "H": "0006 4046 0343",
    "M": "0600234046", "O": "103041453616050110",
    "P": "06003041423303", "R": "06003041423303 2346",
    "T": "0040 2026",
    "U": "000516364540", "V": "002640",
}


def line(points, colour, width):
    pts = [(round(x*S), round(y*S)) for x, y in points]
    pen.line(pts, colour, round(width*S), joint="curve")
    r = round(width*S/2)
    for x, y in (pts[0], pts[-1]):
        pen.ellipse((x-r, y-r, x+r, y+r), colour)


def label(text, x, y, pitch, height, paint):
    for width, colour in ((3.1, ink), (1.35, paint)):
        for i, char in enumerate(text):
            cx = x + (i-(len(text)-1)/2)*pitch
            for path in letters[char].split():
                line([(cx+(int(a)-2)*pitch/6.6, y+(int(b)-3)*height/6)
                      for a, b in zip(path[::2], path[1::2])], colour, width*height/6)


# Keep the lettering upright as the arrow turns to point along each lane.
for board, angles in (("Ruby", (-17, 18, 27, 27, 30)), ("Sapphire", (25, 0, -23, -23, 27))):
    sheet = Image.new("RGBA", (512 * S, 384 * S))
    pen = ImageDraw.Draw(sheet)
    for i, word in enumerate(("HATCH", "BUMPER", "MART", "EVO", "CATCH")):
        for lit in range(2):
            x, y = 64 + 128*(i % 2*2 + lit), 64 + 128*(i//2)
            angle = math.radians(angles[i])
            for scale, colour in ((1, ink), (.88, "#ffeead"), (.79, "#b54917"),
                                  (.71, "#ffff77" if lit else "#f68b2a")):
                points = [(x+scale*(a*math.cos(angle)-b*math.sin(angle)),
                           y+scale*(a*math.sin(angle)+b*math.cos(angle)))
                          for a, b in [(0,-55), (33,40), (-33,40), (0,-55)]]
                pen.polygon([(round(a*S), round(b*S)) for a,b in points], colour)
                line(points, colour, 8*scale)
            label(word, x, y+5, min(22, 111/len(word)), 21, "#fffde6" if lit else "#cdddf9")

    pixels = sheet.convert("RGBa").resize((512, 384), Image.Resampling.LANCZOS).tobytes()
    print("static const uint32_t k%sInserts[] = {" % board)
    for row in struct.iter_unpack("<32I", pixels):
        print(",".join(map(str, row)) + ",")
    print("};")
