"""Bake both tables' enamel inserts in board order. No system font dependency."""
import math
import struct
from PIL import Image, ImageDraw

S = 4
ink = "#17234d"
letters = {
    "A": "0602204246 0444", "B": "06003041423303 033344453606",
    "C": "4130100105163645",
    "E": "40000646 0333", "H": "0006 4046 0343",
    "I": "0040 2026 0646", "K": "0006 400346", "L": "000646", "N": "06004640",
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
    rows = 448
    sheet = Image.new("RGBA", (512 * S, rows * S))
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

    if board == "Sapphire":
        # The last two cells hold the flat multiplier and its ten digits.
        for scale, colour in ((1, ink), (.87, "#b4eeff"), (.78, "#1365cf")):
            points = [(320+scale*u, 320+scale*v) for u, v in
                      [(-58, 4), (56, -57), (56, 55), (-58, 4)]]
            pen.polygon([(round(a*S), round(b*S)) for a, b in points], colour)
            line(points, colour, 7*scale)
        for i, strokes in enumerate((
            "103041453616050110", "012026 0646", "01103041420646",
            "0040223344453606", "30040444 3036", "4000033344453606",
            "40100105163645443303", "004016", "103041423313020110 1304051636454433",
            "43130201103041453616",
        )):
            x, y = 400 + i % 5 * 24, 288 + i // 5 * 64
            for path in strokes.split():
                line([(x+(int(a)-2)*3.3, y+(int(b)-3)*4.3)
                      for a, b in zip(path[::2], path[1::2])], "white", 5)

    # White rail lettering, read down the left side of both cabinets.
    for i, char in enumerate("POKÉMON PINBALL"):
        if char == " ":
            continue
        cx = 256 + (i - 7) * 33
        for path in letters["E" if char == "É" else char].split():
            line([(cx + (int(a)-2)*5.25, 420 + (int(b)-3)*6)
                  for a, b in zip(path[::2], path[1::2])], "white", 7)
        if char == "É":
            line([(cx-3, 395), (cx+5, 390)], "white", 5)

    pixels = sheet.convert("RGBa").resize((512, rows), Image.Resampling.LANCZOS).tobytes()
    print("static const uint32_t k%sInserts[] = {" % board)
    for row in struct.iter_unpack("<32I", pixels):
        print(",".join(map(str, row)) + ",")
    print("};")
