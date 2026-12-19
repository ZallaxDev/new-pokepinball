"""The bonus boards' Pokémon as the original draws them, frame by frame, for
posing their models (pose_boss.py): composed from the host build's data
(build/host/pinballnx, linked at fixed addresses)."""
from pathlib import Path
import struct
import subprocess

from PIL import Image

HERE = Path(__file__).resolve().parents[1]
FIELD = dict(dusclops=2, duskull=2, kecleon=3, kyogre=4, groudon=5, rayquaza=6, spheal=7, sealeo=7, whiscash=7, pelipper=7, latios=0, latias=1)
LATI_FRAMES = 4  # the model's own: the original is one still picture
SIZES = [[(8, 8), (16, 16), (32, 32), (64, 64)], [(16, 8), (32, 8), (32, 16), (64, 32)], [(8, 16), (8, 32), (16, 32), (32, 64)]]


class Rom:
    def __init__(self, path=HERE / "build/host/pinballnx"):
        self.raw = raw = path.read_bytes()
        table, count = struct.unpack_from("<Q", raw, 0x20)[0], struct.unpack_from("<H", raw, 0x38)[0]
        self.loads = [struct.unpack_from("<IIQQQQ", raw, table + 56 * i) for i in range(count)]
        self.symbols = {}
        for line in subprocess.run(["nm", str(path)], capture_output=True, text=True, check=True).stdout.splitlines():
            parts = line.split()
            if len(parts) == 3:
                self.symbols.setdefault(parts[2], int(parts[0], 16))

    def at(self, address, size):
        for kind, _, offset, start, _, length in self.loads:
            if kind == 1 and start <= address < start + length:
                return self.raw[offset + address - start:offset + address - start + size]
        raise KeyError(hex(address))

    def data(self, name, offset, size):
        return self.at(self.symbols[name] + offset, size)

    def u16(self, name, offset, count):
        return struct.unpack("<%dH" % count, self.data(name, offset * 2, count * 2))

    def pointer(self, address):
        return struct.unpack("<Q", self.at(address, 8))[0]

    def palette(self, field):
        """The board's 256 OBJ colours, in their normal light."""
        raw = self.at(self.pointer(self.symbols["gFieldBoardConfigs"] + field * 144 + 24), 512)
        return colours(raw)

    def sprite_set(self, field, group):
        """A sprite group's OAM entries."""
        sets = self.pointer(self.symbols["gFieldSpriteSets"] + field * 16)
        address = self.pointer(sets + group * 8)
        count = struct.unpack("<H", self.at(address, 2))[0]
        return [struct.unpack("<3H", self.at(address + 2 + 8 * i, 6)) for i in range(count)]


def colours(raw):
    return [tuple((c >> k & 31) * 255 // 31 for k in (0, 5, 10)) for c in struct.unpack("<%dH" % (len(raw) // 2), raw)]


def tile(a, b, c):
    return (a * 512 + b * 32 + c) * 32


def compose(entries, vram, palette, bank=None, box=(160, 160), origin=(48, 64)):
    """OAM entries, the first on top, round the group's anchor at origin."""
    image = Image.new("RGBA", box, (0, 0, 0, 0))
    px = image.load()
    for a0, a1, a2 in reversed(entries):
        if a0 & 0x300 == 0x200:
            continue
        w, h = SIZES[a0 >> 14][a1 >> 14]
        x, y = a1 & 511, a0 & 255
        x, y = x - 512 * (x >= 256), y - 256 * (y >= 128)
        affine = a0 & 0x100
        for j in range(h):
            for i in range(w):
                u = w - 1 - i if a1 & 0x1000 and not affine else i
                v = h - 1 - j if a1 & 0x2000 and not affine else j
                at = ((a2 & 1023) + v // 8 * (w // 8) + u // 8) * 32 + v % 8 * 4 + u % 8 // 2
                c = vram[at] >> 4 * (u % 2) & 15
                if c and 0 <= x + i + origin[0] < box[0] and 0 <= y + j + origin[1] < box[1]:
                    px[x + i + origin[0], y + j + origin[1]] = palette[(a2 >> 12 if bank is None else bank) * 16 + c] + (255,)
    return image


def frames(name, rom=None):
    """{frame, as the models' JSON numbers them: (picture, its anchor)}, all
    of one size, with a margin round the largest."""
    found = composed(name, rom)
    # Only the group's own frames: Rayquaza's flights are much longer.
    for some in ([k for k in found if name != "rayquaza" or k < 10], [k for k in found if name == "rayquaza" and k > 9]):
        boxes = [(found[k][0].getbbox(), found[k][1]) for k in some]
        boxes = [(b[0] - a[0], b[1] - a[1], b[2] - a[0], b[3] - a[1]) for b, a in boxes if b]
        if not boxes:
            continue
        x0, y0 = min(b[0] for b in boxes) - 12, min(b[1] for b in boxes) - 14
        x1, y1 = max(b[2] for b in boxes) + 12, max(b[3] for b in boxes) + 10
        for k in some:
            image, (ax, ay) = found[k]
            out = Image.new("RGBA", (x1 - x0, y1 - y0), (0, 0, 0, 0))
            out.paste(image, (-x0 - ax, -y0 - ay))
            found[k] = (out, (-x0, -y0))
    return found


def hatchling(name):
    """The fifteen frames of a hatchling: at rest, its cry, three of each way
    (down, right, up, left) and hit; 24 pixels square, from their corner."""
    sheet = Image.open(HERE.parent / f"graphics/mon_hatch_sprites/{name}_hatch.png")
    picture = sheet.convert("RGBA")
    picture.putalpha(sheet.point(lambda c: 255 * (c > 0), "L"))
    return {f: (picture.crop((f % 5 * 24, f // 5 * 24, f % 5 * 24 + 24, f // 5 * 24 + 24)), (0, 0)) for f in range(15)}


def composed(name, rom=None):
    if name.startswith("egg_"):
        return hatchling(name[4:])
    rom = rom or Rom()
    field = FIELD[name]
    palette = rom.palette(field)
    if name in ("latios", "latias"):  # the ball saver's, one picture: the body, the ball, the arm round it
        vram = bytearray(0x8000)
        at = tile(1, 6, 0)
        vram[at:at + 9 * 1024] = rom.data("gMainBoardBallSave_Gfx", 0, 9 * 1024)
        if name == "latios":
            vram[tile(1, 10, 0):tile(1, 12, 0)] = rom.data("gMainBoardBallSaveLatios_Gfx", 0, 2048)
            vram[tile(1, 12, 0):tile(1, 13, 0)] = rom.data("gMainBoardBallSaveLatiosArm_Gfx", 0, 1024)
        palette[224:240] = colours(rom.data("gBallSaver_Ruby_Pal" if name == "latios" else "gBallSaver_Sapphire_Pal", 0, 32))
        arm = [(a0 & ~255 | (a0 & 255) + 32 & 255, a1 & ~511 | (a1 & 511) + 32, a2) for a0, a1, a2 in rom.sprite_set(field, 3)]
        body = rom.sprite_set(field, 4)
        # Drawn at its double size box's middle, 32 from the group's anchor.
        body = [(a0 & ~255 | (a0 & 255) + 32 & 255, a1 & ~511 | (a1 & 511) + 32, a2) for a0, a1, a2 in body]
        picture = compose(arm + body, vram, palette, None, (144, 144), (8, 8)), (8, 8)
        return {f: picture for f in range(LATI_FRAMES)}
    sheets = {2: "gDusclopsIntroSprite_Gfx", 3: "gKecleonIntroSprite_Gfx", 4: "gKyogreIntroSprite_Gfx",
              5: "gGroudonIntroSprite_Gfx", 6: "gRayquazaIntroSprite_Gfx", 7: "gSphealIntroSprites_Gfx"}
    board = rom.data(sheets[field], 0, 0x8000)
    oam = lambda table, frame, count: [rom.u16(table, (frame * count + i) * 3, 3) for i in range(count)]
    def loaded(at, table, frame, tiles, take=None):
        vram = bytearray(board)
        vram[at:at + (take or tiles) * 32] = rom.data(table, frame * tiles * 32, (take or tiles) * 32)
        return vram
    out = {}
    if name == "kecleon":
        for i in range(114):
            f, _, n = rom.u16("gKecleonAnimFramesetTable", i * 3, 3)
            out.setdefault(f, (compose(oam("gKecleonUpperBodyOamData", f, 2), loaded(tile(0, 2, 9), "gKecleonStageKecleon_Gfx", n, 20),
                                       palette, 2, (96, 80), (24, 24)), (24, 24)))
    elif name == "duskull":
        for i in range(27):
            f, _, n = rom.u16("DuskullFramesetData", i * 3, 3)
            out.setdefault(f, (compose(oam("gDuskullSpritesheetOam", f, 2), loaded(tile(0, 2, 9), "gDusclopsBoardDuskull_Gfx", n, 20),
                                       palette, None, (80, 72), (24, 20)), (24, 20)))
    elif name == "dusclops":
        for f in range(16):
            out[f] = (compose([(0, 0xC000, 0)], rom.data("gDusclopsBoardDusclops_Gfx", f * 2048, 2048), palette, 3, (80, 80), (8, 8)), (8, 8))
    elif name == "kyogre":
        for i in range(114):
            f, _, n = rom.u16("gKyogreAnimFramesetTable", i * 3, 3)
            if f > 65 or n > 28 or n in out:
                continue
            top = n < 15
            vram = loaded(tile(0, 3, 29), "gKyogreTopPosition_Gfx" if top else "gKyogreBreach_Gfx", n if top else n - 15, 44 if top else 38)
            dark = list(palette)
            if n >= 3 and top and n in (3, 4, 5, 13, 14):
                dark[240:256] = colours(rom.data("gKyogreWaterAnimFrame_Pals", 0, 32))
            out[n] = (compose(oam("gKyogreMainBodyOamData", f, 10), vram, palette, 15, (136, 112), (20, 32)), (20, 32))
    elif name == "groudon":
        for f in range(83):
            out[f] = (compose(oam("gGroudonMainBodyOamData", f, 19), board, palette, None, (120, 120), (40, 52)), (40, 52))
    elif name == "rayquaza":
        for i in range(148):
            f, _, n = rom.u16("gRayquazaAnimFramesetTable", i * 3, 3)
            if n > 9 or n in out:
                continue
            vram = loaded(tile(0, 5, 17), "gRayquazaBodyVariantTiles", n, 64)
            entry = list(rom.u16("gRayquazaMainBodyOamData", f * 3, 3))
            entry[0] &= ~255  # its bob is the model's height
            out[n] = (compose([entry], vram, palette, 15, (112, 120), (24, 40)), (24, 40))
            if n in (6, 7):
                head = []
                for k, (a0, a1, a2) in enumerate(rom.sprite_set(6, 21)):
                    head.append(((a0 & ~255) | ((a0 & 255) + 18 & 255), a1, (a2 & 0xFC00) | ((n - 6) * 12 + k * 8 + 0x109)))
                out[n][0].alpha_composite(compose(head, board, palette, 15, (112, 120), (24, 40)))
        for n in (8, 9):  # the capture's, small
            vram = loaded(tile(0, 5, 17), "gRayquazaBodyVariantTiles", n, 64)
            entry = list(rom.u16("gRayquazaMainBodyOamData", 0, 3))
            entry[0] &= ~255
            out[n] = (compose([entry], vram, palette, 15, (112, 120), (24, 40)), (24, 40))
        for key, group in ((10, 42), (11, 43), (12, 22), (13, 23)):
            if key < 12:
                vram = loaded(tile(0, 5, 17), "gRayquazaSpriteSheet", 0, 67)
            else:
                vram = loaded(tile(1, 6, 0), "gRayquazaFlyby_Gfx", 0, 224)
            out[key] = (compose(rom.sprite_set(6, group), vram, palette, None, (256, 256), (128, 128)), (128, 128))
    elif name == "spheal":
        for i in range(39):
            f, _, n = rom.u16("gSphealFramesetData", i * 3, 3)
            vram = loaded(tile(0, 7, 5), "gSphealEntitySprites", n, 9)
            entries = oam("gSphealFlyingEnemyOamData", f, 4)
            x, y = entries[0][1] & 511, entries[0][0] & 255
            entries = [((a0 & ~255) | ((a0 & 255) - y & 255), (a1 & ~511) | ((a1 & 511) - x & 511), a2) for a0, a1, a2 in entries]
            out[i] = (compose(entries, vram, palette, None, (40, 40), (8, 8)), (8, 8))
    elif name == "sealeo":
        for f in range(6):
            out[f] = (compose([(0, 0xC000, 0)], rom.data("gSealeoEntitySprites", f * 2048, 2048), palette,
                              rom.sprite_set(7, 21)[0][2] >> 12, (80, 72), (8, 8)), (8, 8))
    elif name in ("whiscash", "pelipper"):
        at, table, group, count = {"whiscash": (tile(0, 8, 9), "gWhiscash_Gfx", 19, 11), "pelipper": (tile(0, 9, 13), "gPelipper_Gfx", 20, 17)}[name]
        for f in range(count):
            if name == "pelipper" and f < 13:
                # Sapphire's unflipped frames, before the takeoff offsets.
                out[f] = (compose(oam("gPelipperPondSpritesheetOam", 0, 4),
                                  loaded(tile(0, 8, 21), table, f, 36), rom.palette(1),
                                  None, (96, 96), (24, 24)), (24, 24))
                continue
            out[f] = (compose(rom.sprite_set(7, group), loaded(at, table, f, 36), palette, None, (96, 96), (24, 24)), (24, 24))
    return out


if __name__ == "__main__":
    import sys
    from PIL import ImageDraw
    items = sorted(frames(sys.argv[1]).items())
    scale = 3 if len(items) < 60 else 2
    cols = 8
    w, h = max(i[0].width for _, i in items) * scale, max(i[0].height for _, i in items) * scale
    sheet = Image.new("RGB", (cols * w, -(-len(items) // cols) * (h + 14)), (120, 150, 120))
    for k, (key, (image, anchor)) in enumerate(items):
        x, y = k % cols * w, k // cols * (h + 14)
        image = image.resize((image.width * scale, image.height * scale), Image.NEAREST)
        sheet.paste(image, (x, y + 14), image)
        ImageDraw.Draw(sheet).text((x + 2, y), str(key), fill="yellow")
    sheet.save(sys.argv[2])
