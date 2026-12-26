#!/usr/bin/env python3
"""Checks the Pokédex's second collection against the game's sources.

    check_dex_gb.py ROM DISASSEMBLY

ROM is the Game Boy's Pokémon Pinball, DISASSEMBLY a checkout of
pret/pokepinball. src/fe_dex_gb.c itself is built with a small program that
prints its 151 entries, and they are compared with the sources' text/ and
data/: number, name, category, height, weight and description (these last by
their letters alone, since the lines are joined). And: something that is not
that ROM is refused, and the bits of a save's flags are told apart.
"""
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

PORT = Path(__file__).resolve().parents[1]
MAIN = r"""
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fe_dex.h"
#include "fe_dex_gb.h"
#include "nx_platform.h"
void NxLog_Write(int channel, const char *fmt, ...) { (void)channel, (void)fmt; }
static void Text(const char *s)
{
    putchar('"');
    for (; *s; s++) *s == '"' || *s == '\\' ? printf("\\%c", *s) : putchar(*s);
    putchar('"');
}
int main(int argc, char **argv)
{
    static unsigned char rom[0x100001], rgba[48 * 32 * 4];
    unsigned char flags[FE_DEX_GB_COUNT] = {0};
    FILE *file = fopen(argv[argc - 1], "rb");
    size_t size = fread(rom, 1, sizeof(rom), file);
    int bad = 0;
    bad |= FeDexGb_SetRom(NULL, 0) || FeDexGb_Available();
    bad |= FeDexGb_SetRom(rom, size - 1) || FeDexGb_Available();
    rom[0x0a * 0x4000 + 0x285d] ^= 1;
    bad |= FeDexGb_SetRom(rom, size) || FeDexGb_Available();
    rom[0x0a * 0x4000 + 0x285d] ^= 1;
    bad |= !FeDexGb_SetRom(rom, size) || !FeDexGb_Available();
    bad |= FeDexGb_Count() != 150;
    flags[150] = 1;
    FeDexGb_SetFlags(flags);
    bad |= FeDexGb_Count() != 151;
    /* Seen is not enough to read its entry; caught is. */
    bad |= !FeDexGb_Select(150) || FeDexGb_Keys(NX_KEY_A, NX_KEY_A) != FE_DEX_GB_REFUSED;
    flags[150] = 3;
    FeDexGb_SetFlags(flags);
    bad |= FeDexGb_Keys(NX_KEY_A, NX_KEY_A) != FE_DEX_GB_OPENED || !FeDexGb_Reading();
    /* Erased while it is read: it closes, and the list is one shorter. */
    flags[150] = 0;
    FeDexGb_SetFlags(flags);
    bad |= FeDexGb_Reading() || FeDexGb_Selected() != 149;
    flags[0] = 3;
    FeDexGb_SetFlags(flags);
    FeDexGb_SetFlags(NULL);
    bad |= FeDexGb_Flags(0) != 0;
    printf("[%d", bad);
    for (int i = 0; i < FE_DEX_GB_COUNT; i++)
    {
        const FeDexEntry *e = FeDexGb_Entry(i);
        unsigned colours = 0, shape = 0;
        FeDexGb_Portrait(i, false, rgba);
        for (int k = 4; k < 48 * 32 * 4; k++) colours += k % 4 != 3 && rgba[k] != rgba[k % 4];
        FeDexGb_Portrait(i, true, rgba);
        for (int k = 0; k < 48 * 32; k++) shape += rgba[k * 4 + 3] != 0;
        printf(",\n[");
        Text(e->number), putchar(','), Text(e->name), putchar(','), Text(e->category), putchar(','), Text(e->text);
        printf(",%d,%d,%d,%u,%u]", e->feet, e->inches, e->pounds10, colours, shape);
    }
    puts("]");
    return 0;
}
"""


def ours(rom):
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        (work / "main.c").write_text(MAIN)
        subprocess.run(["cc", "-std=gnu11", "-g", "-fsanitize=address,undefined", "-DPLATFORM_HOST", f"-I{PORT}/include",
                        work / "main.c", PORT / "src/fe_dex_gb.c", "-o", work / "dex"], check=True)
        return json.loads(subprocess.run([work / "dex", rom], check=True, stdout=subprocess.PIPE).stdout)


def source(path, name):
    return (Path(path) / name).read_text(encoding="utf-8")


def letters(text):
    return re.sub(r"[^a-z0-9♂♀é]", "", text.lower())


def theirs(where):
    # (Its charmap.asm calls $24 ♂ and $5C ♀; the font, gfx/pokedex/characters, has them the other way round.)
    names = [n.rstrip("@").rstrip().translate({ord("♂"): "♀", ord("♀"): "♂"})
             for n in re.findall(r'^\s*db "([^"]*)"', source(where, "text/pokedex_mon_names.asm"), re.M)]
    facts = re.findall(r"dex_number (\d+)\s+dex_height (\d+), (\d+)\s+dex_weight(_decimal)? (\d+)(?:, (\d+))?",
                       source(where, "text/pokedex_mon_attributes.asm"))
    kinds = {c: n.strip() for n, c in re.findall(r'dex_species "([^"]*)"\s*; (\w+)', source(where, "text/pokedex_species.asm"))}
    kind = re.findall(r"^\s*db (SPECIES_\w+)", source(where, "data/mon_species.asm"), re.M)
    text = source(where, "text/pokedex_descriptions.asm")
    order = re.findall(r"^\s*dw (\w+)", text, re.M)
    bodies = {label: " ".join(re.findall(r'"([^"]*)"', body))
              for label, body in re.findall(r"^(\w+):[^\n]*\n(\s*dex_text.*?)dex_end", text, re.M | re.S)}
    assert len(names) == len(facts) == len(kind) == len(order) == 151, (len(names), len(facts), len(kind), len(order))
    return [(int(n), name, kinds[k], bodies[o], int(ft), int(inch), int(w) * 10 + int(tenth or 0))
            for name, (n, ft, inch, _, w, tenth), k, o in zip(names, facts, kind, order)]


def main():
    rom, where = sys.argv[1:]
    bad, *mine = ours(rom)
    wrong = ["the ROM or the flags are not taken as they should"] if bad else []
    longest = 0
    for i, (a, b) in enumerate(zip(mine, theirs(where), strict=True)):
        number, name, category, text, feet, inches, pounds10, colours, shape = a
        longest = max(longest, len(text.encode()))
        for what, x, y in (("order", i + 1, b[0]), ("number", number, f"{b[0]:03d}"), ("name", letters(name), letters(b[1])),
                           ("category", letters(category).replace("newspecies", "newspecie"), letters(b[2])),
                           ("description", letters(text), letters(b[3])), ("height", (feet, inches), b[4:6]),
                           ("weight", pounds10, b[6])):
            if x != y:
                wrong.append(f"{number} {name}: {what} {x!r}, the game's {y!r}")
        if colours < 100 or not 60 < shape < 48 * 32:
            wrong.append(f"{number} {name}: its picture or its shape is blank")
    print("\n".join(wrong) or f"all right: {len(mine)} entries (the longest description, {longest} bytes)")
    sys.exit(bool(wrong))


if __name__ == "__main__":
    main()
