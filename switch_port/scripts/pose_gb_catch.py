"""Pose the table's figure of a Game Boy Pokémon by hand against its catch sprite.

    pose_gb_catch.py show NAME... OUT.png    sprite | model at rest, sprite | model hit, then the
                                             model from the front, its side and above, rest and hit
    pose_gb_catch.py pairs NAME... OUT.png   only the first four panels, small, a species each

Run from switch_port after a host build (build/host/read_model), with the
player's ROM in PINBALL_GB_ROM. The poses are assets/gb_catch/NAME.json's
(gb_catch_models.py). pose_card.py's info, pick and sheet tell the parts,
bones and texture of the same model.
"""
from pathlib import Path
import sys

ARGS = sys.argv[1:]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import pose_catch as P  # noqa: E402  (leaves the model reader as the last argument)
import gb_catch_models as G  # noqa: E402
from gb_sprites import moving  # noqa: E402

CELL, Image = P.CELL, P.Image


def sprite(art, box):
    panel = Image.new("RGB", (60, 60), (150, 150, 150))
    panel.paste(art, (round(30 - (box[0] + box[2]) / 2), 54 - box[3]), art)
    return panel.resize((CELL, CELL), Image.NEAREST)


def panels(name):
    made, art = G.build(name), moving(name)
    return made, [P.label(sprite(art[0], made["box"]), f"{name}: sprite rest"), P.label(P.view(made, made["rows"][0])[0], "model rest"),
                  P.label(sprite(art[2], made["box"]), "sprite hit"), P.label(P.view(made, made["rows"][1])[0], "model hit")]


def show(names, out):
    rows = []
    for name in names:
        made, four = panels(name)
        row = Image.new("RGB", (CELL * 4, CELL * 5 // 3), "white")
        for i, p in enumerate(four):
            row.paste(p, (CELL * i, 0))
        for i, (k, text, how) in enumerate((k, t, h) for k, t in ((0, "rest"), (1, "hit")) for h in ("front", "side", "above")):
            p = P.label(P.view(made, made["rows"][k], how)[0], f"{text} {how}").resize((CELL * 2 // 3,) * 2, Image.LANCZOS)
            row.paste(p, (p.width * i, CELL))
        rows.append(row)
    stack(rows, 1).save(out)


def pairs(names, out, side=200):
    rows = []
    for name in names:
        row = Image.new("RGB", (side * 4 + 8, side + 8), "white")
        for i, p in enumerate(panels(name)[1]):
            row.paste(p.resize((side, side), Image.LANCZOS), (side * i, 0))
        rows.append(row)
    stack(rows, 2).save(out)


def stack(rows, columns):
    w, h = rows[0].size
    sheet = Image.new("RGB", (w * min(columns, len(rows)), h * -(-len(rows) // columns)), "white")
    for i, row in enumerate(rows):
        sheet.paste(row, (i % columns * w, i // columns * h))
    return sheet


if __name__ == "__main__":
    if len(ARGS) < 3 or ARGS[0] not in ("show", "pairs"):
        sys.exit(__doc__)
    {"show": show, "pairs": pairs}[ARGS[0]](ARGS[1:-1], ARGS[-1])
