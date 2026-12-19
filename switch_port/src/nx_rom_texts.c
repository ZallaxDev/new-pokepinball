/*
 * The Pokédex's entries and some pieces of sprites, from the ROM:
 * nx_rom_texts.h. Ports of scripts/fe_dex.py and of the end of
 * scripts/ruby_models.py (change both sides together); tools/rom_check/
 * check_texts.c compares them with what those bake.
 */
#include "nx_rom_texts.h"

#include <stdlib.h>
#include <string.h>

#include "rom_assets.h"

static unsigned U16(const uint8_t *p)
{
    return p[0] | (unsigned)p[1] << 8;
}

/* ----------------------------------------------------------------- the Pokédex */

/* The game's struct PokedexEntry (src/pokedex.c), all of 16 bits: digits, where
 * 0xA is a blank, and glyphs. */
enum
{
    NUMBER = 3,
    FEET = 2,
    INCHES = 2,
    POUNDS = 5,
    NAME = 10,
    CATEGORY = 11,
    LINES = 6,
    LINE = 42,
    ENTRY_BYTES = 2 * (NUMBER + FEET + INCHES + POUNDS + NAME + CATEGORY + LINES * LINE) + 2, /* (padded to 4) */
    BLANK = 0xA,
    /* The most an entry can take: three bytes per letter, and the zeros. */
    STRINGS_MAX = 3 * (NAME + CATEGORY + LINES * (LINE + 1)) + 5 * NUMBER + 4,
};

/* A glyph is its place in the font's tiles and, in the low four bits, its
 * width. The font has three pages (tools/preproc's table for .dexText). */
static const char *Glyph(unsigned code)
{
    static const char *const kPage1[] = {"-", "♀", "♂", "0", "1", "2", "3", "4", "5", "6", "7", "8", "9", "—", "A", "B",
                                         "C", "D", "E", "F", "G", "H", "I", "J", "K", "L", "M", "N", "O", "P", "Q"};
    static const char *const kPage2[] = {"R", "S", "T", "U", "V", "W", "X", "Y", "Z", "a", "b", "c", "d", "e", "f", "g",
                                         "h", "i", "j", "k", "l", "m", "n", "o", "p", "q", "r", "s", "t", "u", "v", "w"};
    /* (the game's ` is an apostrophe, and shown as one) */
    static const char *const kPage3[] = {"x", "y", "z", "ˎ", "˳", "╔", "╝", "×", "”", "“", "!", "?", ":",
                                         ";", ",", ".", "•", "(", ")", "~", "▼", "é", "’", "´", "#"};
    if (!code)
        return " ";
    if (code & 0x10)
        return NULL;
    code >>= 5;
#define PAGE(first, page)                                                   \
    if (code >= (first) >> 5 && code - ((first) >> 5) < sizeof(page) / sizeof((page)[0])) \
    return (page)[code - ((first) >> 5)]
    PAGE(0x2820u, kPage1);
    PAGE(0x3000u, kPage2);
    PAGE(0x3800u, kPage3);
#undef PAGE
    return NULL;
}

static bool Upper(char c)
{
    return c >= 'A' && c <= 'Z';
}

static char *Put(char *to, const char *from)
{
    size_t n = strlen(from);
    memcpy(to, from, n);
    return to + n;
}

/* count glyphs without the blanks around them; NULL: not the font's. */
static char *PutGlyphs(char *to, const uint8_t *src, int count)
{
    while (count && !U16(src + 2 * (count - 1)))
        count--;
    for (; count && !U16(src); count--)
        src += 2;
    for (int i = 0; i < count; i++)
    {
        const char *glyph = Glyph(U16(src + 2 * i));
        if (!glyph)
            return NULL;
        to = Put(to, glyph);
    }
    return to;
}

/* Title case, in place: every word of a name or a category, also after a
 * hyphen. */
static void Title(char *s)
{
    for (bool first = true; *s; s++)
    {
        if (!first && Upper(*s))
            *s += 'a' - 'A';
        first = *s == ' ' || *s == '-';
    }
}

/* In the description only the words in capitals, é among them, of three letters
 * or more ("POKéMON", species, "TRAINER"): two stay (IQ). */
static void Prose(char *s)
{
    while (*s)
    {
        int letters = 0;
        char *end = s;
        for (;; letters++)
        {
            if (Upper(*end))
                end++;
            else if (!strncmp(end, "é", 2))
                end += 2;
            else
                break;
        }
        if (!letters)
        {
            s++;
            continue;
        }
        if (letters >= 3)
            for (char *c = s + 1; c < end; c++)
                if (Upper(*c))
                    *c += 'a' - 'A';
        s = end;
    }
}

/* Digits as text, the blanks left out; false: not digits. */
static bool Digits(char *to, const uint8_t *src, int count)
{
    for (; count; count--, src += 2)
    {
        unsigned v = U16(src);
        if (v > BLANK)
            return false;
        if (v != BLANK)
            *to++ = (char)('0' + v);
    }
    *to = 0;
    return true;
}

NxRomDex *NxRomDex_Make(const uint8_t *rom)
{
    NxRomDex *dex = rom ? malloc(sizeof(*dex) + (size_t)NX_ROM_DEX_COUNT * STRINGS_MAX) : NULL;
    if (!dex)
        return NULL;
    char *base = (char *)dex, *at = (char *)(dex + 1);
    const uint8_t *src = rom + ROM_GPOKEDEXENTRIES;
    for (int i = 0; i < NX_ROM_DEX_COUNT; i++, src += ENTRY_BYTES)
    {
        NxRomDexEntry *e = &dex->entries[i];
        const uint8_t *p = src;
        char feet[FEET + 1], inches[INCHES + 1], pounds[POUNDS + 1];

        e->number = (uint32_t)(at - base);
        if (!Digits(at, p, NUMBER) || !Digits(feet, p + 2 * NUMBER, FEET) ||
            !Digits(inches, p + 2 * (NUMBER + FEET), INCHES) ||
            !Digits(pounds, p + 2 * (NUMBER + FEET + INCHES), POUNDS))
            goto wrong;
        at += strlen(at) + 1;
        e->feet = atoi(feet);
        e->inches = atoi(inches);
        e->pounds10 = atoi(pounds);
        p += 2 * (NUMBER + FEET + INCHES + POUNDS);

        char *start = at;
        e->name = (uint32_t)(at - base);
        if (!(at = PutGlyphs(at, p, NAME)) || at == start)
            goto wrong;
        *at++ = 0;
        Title(start);
        p += 2 * NAME;

        start = at;
        e->category = (uint32_t)(at - base);
        if (!(at = PutGlyphs(at, p, CATEGORY)))
            goto wrong;
        *at++ = 0;
        Title(start);
        p += 2 * CATEGORY;

        /* Two pages of three lines as one paragraph: a sentence often runs
         * across them. */
        start = at;
        e->text = (uint32_t)(at - base);
        for (int line = 0; line < LINES; line++, p += 2 * LINE)
        {
            char *from = at;
            if (at > start)
                *at++ = ' ';
            char *words = at;
            if (!(at = PutGlyphs(at, p, LINE)))
                goto wrong;
            if (at == words)
                at = from;
        }
        *at++ = 0;
        Prose(start);
    }
    dex->count = NX_ROM_DEX_COUNT;
    dex->size = (uint32_t)(at - base);
    NxRomDex *fitted = realloc(dex, dex->size);
    return fitted ? fitted : dex;
wrong:
    free(dex);
    return NULL;
}

bool NxRomDex_Valid(const void *block, size_t size)
{
    const NxRomDex *dex = block;
    if (!block || size <= sizeof(*dex) || dex->size != size || dex->count != NX_ROM_DEX_COUNT ||
        ((const char *)block)[size - 1])
        return false;
    for (int i = 0; i < NX_ROM_DEX_COUNT; i++)
    {
        const NxRomDexEntry *e = &dex->entries[i];
        const uint32_t strings[] = {e->name, e->category, e->number, e->text};
        for (int k = 0; k < 4; k++)
            if (strings[k] < sizeof(*dex) || strings[k] >= size)
                return false;
    }
    return true;
}

/* ---------------------------------------------------------------- the sprites */

static unsigned Pixel4(const uint8_t *tiles, int tile, int x, int y)
{
    return tiles[tile * 32 + y * 4 + x / 2] >> (x & 1) * 4 & 15;
}

/* A pixel of a sheet whose tiles follow each other row by row. */
static unsigned SheetPixel(const uint8_t *tiles, int width, int x, int y)
{
    return Pixel4(tiles, y / 8 * (width / 8) + x / 8, x % 8, y % 8);
}

void NxRomRubySprites_Make(const uint8_t *rom, NxRomRubySprites *out)
{
    /* The paddle's first frame: 12 x 15 pixels of its face, stretched, in the
     * board's palette 3. Its tiles are not in rows: the table says which is
     * where. */
    static const uint8_t kPaddle[3][3] = {{0, 1, 4}, {2, 3, 5}, {6, 7, 8}};
    const uint8_t *tiles = rom + ROM_STAGE_MAIN_PIKA_SPINNER_4BPP;
    const uint8_t *palettes = rom + ROM_STAGE_RUBY_RUBY_BOARD_PALSET_0_GBAPAL;
    for (int y = 0; y < NX_ROM_BADGE_SIZE; y++)
        for (int x = 0; x < NX_ROM_BADGE_SIZE; x++)
        {
            int px = 7 + (2 * x + 1) * 12 / 128, py = 7 + (2 * y + 1) * 15 / 128;
            unsigned c = U16(palettes + (3 * 16 + Pixel4(tiles, kPaddle[py / 8][px / 8], px % 8, py % 8)) * 2);
            out->badge[y * NX_ROM_BADGE_SIZE + x] = (uint16_t)((c & 31) << 11 | (c >> 5 & 31) << 6 | (c >> 10 & 31));
        }

    /* Lotad's spray and ripple, without the leaf: half of it, and its mirror. */
    uint32_t *to = out->fx;
    tiles = rom + ROM_STAGE_MAIN_LOTAD_BUMPER_4BPP;
    for (int y = 0; y < 160; y++)
        for (int x = 0; x < NX_ROM_FX_WIDTH; x++)
        {
            int row = y / 5, col = x / 5 <= 15 ? x / 5 : 30 - x / 5;
            unsigned i = col >= 0 && (row < 8 || row >= 16) ? SheetPixel(tiles, 16, col, 8 * 32 + row) : 0;
            *to++ = i == 1 ? 0xffffd594 : i == 4 ? 0xffd56241 : i == 9 ? 0xffff8b62 : 0;
        }

    /* Gulpin's gas, four puffs: only two of its colours are gas (the board's
     * palette 7). */
    tiles = rom + ROM_STAGE_RUBY_GULPIN_4BPP;
    for (int y = 0; y < 60; y++)
        for (int x = 0; x < NX_ROM_FX_WIDTH; x++)
        {
            unsigned i = SheetPixel(tiles, 32, 16 + x % 40 * 16 / 40, (2 + x / 40) * 24 + y * 24 / 60);
            uint32_t c = U16(palettes + (7 * 16 + i) * 2);
            *to++ = i == 11 || i == 12
                        ? 0xff000000u | (c >> 10 & 31) << 19 | (c >> 5 & 31) << 11 | (c & 31) << 3
                        : 0;
        }

    /* Nuzleaf's sweat drops, four too. Its nose has a highlight of the same
     * white. */
    tiles = rom + ROM_STAGE_RUBY_NUZLEAF_4BPP;
    for (int y = 0; y < 40; y++)
        for (int x = 0; x < NX_ROM_FX_WIDTH; x++)
        {
            static const uint8_t kFrames[4] = {8, 12, 13, 17};
            int frame = kFrames[x / 40], col = x % 40 * 16 / 40 + (frame == 17 ? 12 : 0);
            unsigned i = SheetPixel(tiles, 32, col, frame * 40 + y * 16 / 40);
            *to++ = i == 14 && (frame == 17 || col < 9) ? 0xfff0f0f8 : 0;
        }
}
