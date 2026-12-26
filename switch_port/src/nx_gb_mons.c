/* The Game Boy game's Pokémon and areas from the player's ROM (nx_gb_mons.h). */
#include "nx_gb_mons.h"

#include <string.h>

#define AT(bank, address) ((bank) * 0x4000 + ((address) & 0x3FFF))

/* Where each table is (pret/pokepinball's symbols, for its revision of the ROM). */
enum
{
    SPRITES = AT(0x01, 0x4000),
    BILLBOARDS = AT(0x03, 0x71B8), /* pointers: the areas' from the 41st */
    FIRST_AREA = 41,
    RED_WILD_OFFSETS = AT(0x04, 0x5278),
    BLUE_WILD_OFFSETS = AT(0x04, 0x529C),
    RED_WILD = AT(0x04, 0x52CC),
    BLUE_WILD = AT(0x04, 0x544D),
    EVOLUTIONS = AT(0x04, 0x56B4),
    NAMES = AT(0x04, 0x5A3E),
    PORTRAITS = AT(0x04, 0x6B50),
    PORTRAIT_MAPS = AT(0x04, 0x6D15),
    PORTRAIT_PALETTES = AT(0x04, 0x6EDA),
    MOVING_PALETTES = AT(0x04, 0x709F),
    MOVING = AT(0x04, 0x7264),
    MOVING_KINDS = AT(0x04, 0x7429),
    AREA_COLOURS = AT(0x0C, 0x4DA8), /* 37 bytes each: the palettes' load and the map's */
    SPRITE_MOVING = 0x26,
};

static unsigned Word(const uint8_t *p) { return p[0] | p[1] << 8; }

static const uint8_t *Far(const uint8_t *rom, const uint8_t *pointer)
{
    return rom + AT(pointer[2], Word(pointer));
}

static uint16_t Colour(const uint8_t *p) { return Word(p) & 0x7FFF; }

/* A dot in the engine's tiles for a sprite of 16 x 16 blocks, or of one part. */
static void Put(uint8_t *tiles, int tile, int x, int y, int colour)
{
    uint8_t *b = &tiles[tile * 32 + (y & 7) * 4 + (x & 7) / 2];

    *b |= (uint8_t)(x & 1 ? colour << 4 : colour);
}

void GbMons_Name(const uint8_t *rom, int mon, uint8_t name[10])
{
    /* (Its first letter is a mark for the last of a line.) */
    const uint8_t *from = rom + NAMES + (mon - 1) * 16 + 1;
    int n = 0;

    memset(name, ' ', 10);
    for (int i = 0; i < 14 && from[i] != 0 && n < 10; i++)
        if (from[i] >= 'A' && from[i] <= 'Z')
            name[n++] = from[i];
        else if (from[i] == ' ' || from[i] == '.')
            n++;
    if (mon == 29 || mon == 32) /* (the engine's letters have no signs) */
        name[8] = mon == 29 ? 'F' : 'M';
}

int GbMons_Evolution(const uint8_t *rom, int mon, int way, int *how)
{
    const uint8_t *e = rom + EVOLUTIONS + ((mon - 1) * 3 + way) * 2;

    *how = e[0] != 0 ? e[1] : GB_EVOLVES_NOT;
    return e[0];
}

/* The billboard's dot, 0 to 3, of a picture of 6 x 4 tiles. */
static int Dot(const uint8_t *picture, int x, int y)
{
    const uint8_t *row = picture + ((y >> 3) * 6 + (x >> 3)) * 16 + (y & 7) * 2;
    int column = 7 - (x & 7);

    return (row[0] >> column & 1) | (row[1] >> column & 1) << 1;
}

static void PutBillboard(uint8_t *tiles, int x, int y, int colour)
{
    Put(tiles, ((y >> 4) * 3 + (x >> 4)) * 4 + (y >> 3 & 1) * 2 + (x >> 3 & 1), x, y, colour);
}

static void Billboard(const uint8_t *picture, const uint8_t *map, const uint8_t *colours, uint8_t *tiles, uint16_t *palette)
{
    memset(tiles, 0, GB_PORTRAIT_SIZE);
    memset(palette, 0, 16 * sizeof(*palette));
    for (int i = 0; i < 8; i++) /* the table's palettes 6 and 7 */
        palette[1 + i] = Colour(colours + i * 2);
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 48; x++)
            PutBillboard(tiles, x, y, 1 + (map[(y >> 3) * 6 + (x >> 3)] & 1) * 4 + Dot(picture, x, y));
}

/* What is not uncovered yet shows the Pokémon's silhouette, on the old game
 * another picture, after the portrait. Here one picture has both, for a palette
 * each: a colour for each two that go together (11 at most). */
void GbMons_Portrait(const uint8_t *rom, int mon, uint8_t tiles[GB_PORTRAIT_SIZE], uint16_t palette[16], uint16_t shadow[16])
{
    enum { SILHOUETTE = 6 * 4 * 16 };
    static const uint16_t kShadow[4] = {0x7FFF, 0x5294, 0x2108, 0}; /* the tables' palette 5 */
    int at = (mon - 1) * 3, count = 0;
    const uint8_t *picture = Far(rom, rom + PORTRAITS + at), *map = Far(rom, rom + PORTRAIT_MAPS + at);
    const uint8_t *colours = Far(rom, rom + PORTRAIT_PALETTES + at);
    uint8_t place[8][4] = {0};

    memset(tiles, 0, GB_PORTRAIT_SIZE);
    memset(palette, 0, 16 * sizeof(*palette)), memset(shadow, 0, 16 * sizeof(*shadow));
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 48; x++)
        {
            int c = (map[(y >> 3) * 6 + (x >> 3)] & 1) * 4 + Dot(picture, x, y), s = Dot(picture + SILHOUETTE, x, y);

            if (place[c][s] == 0 && count < 15)
                place[c][s] = ++count, palette[count] = Colour(colours + c * 2), shadow[count] = kShadow[s];
            PutBillboard(tiles, x, y, place[c][s]);
        }
}

void GbMons_Area(const uint8_t *rom, int area, uint8_t tiles[GB_PORTRAIT_SIZE], uint16_t palette[16])
{
    const uint8_t *load = rom + AREA_COLOURS + area * 37;

    Billboard(Far(rom, rom + BILLBOARDS + (FIRST_AREA + area) * 3), Far(rom, load + 9 + 6), Far(rom, load + 5), tiles, palette);
}

void GbMons_Sprite(const uint8_t *rom, int sprite, const uint8_t vram[2][0x2000], uint8_t canvas[GB_CANVAS][GB_CANVAS])
{
    const uint8_t *part = rom + AT(1, Word(rom + SPRITES + sprite * 2)), *end = part;

    while (*end != 0x80)
        end += 4;
    /* (The first of its parts is over the others, as in the console.) */
    for (const uint8_t *p = end - 4; p >= part; p -= 4)
        for (int y = 0; y < 16; y++)
            for (int x = 0; x < 8; x++)
            {
                int row = p[3] & 0x40 ? 15 - y : y, column = p[3] & 0x20 ? x : 7 - x;
                const uint8_t *data = vram[p[3] >> 3 & 1] + (p[2] & 0xFE) * 16 + row * 2;
                int c = (data[0] >> column & 1) | (data[1] >> column & 1) << 1;
                int cx = GB_CANVAS_X + (int8_t)p[1] + x, cy = GB_CANVAS_Y + (int8_t)p[0] + y;

                if (c != 0 && cx >= 0 && cx < GB_CANVAS && cy >= 0 && cy < GB_CANVAS)
                    canvas[cy][cx] = (uint8_t)(1 + (p[3] & 7) * 4 + c);
            }
}

/* A dot of the canvas drawn three times larger with its stairs smoothed
 * (Scale3x, by Andrea Mazzoleni: the rules, not his code). */
static uint8_t Three(const uint8_t c[GB_CANVAS][GB_CANVAS], int x3, int y3)
{
    int x = x3 / 3, y = y3 / 3, i = x3 % 3, j = y3 % 3;

    if (x < 1 || y < 1 || x > GB_CANVAS - 2 || y > GB_CANVAS - 2)
        return 0;
    uint8_t e = c[y][x], up = c[y - 1][x], down = c[y + 1][x], left = c[y][x - 1], right = c[y][x + 1];
    if (up == down || left == right || (i == 1 && j == 1))
        return e;
    uint8_t v = j == 0 ? up : down, h = i == 0 ? left : right;
    if (i != 1 && j != 1)
        return v == h ? v : e;
    if (j != 1) /* the middle of the upper or lower side */
        return (left == v && e != c[y + (j == 0 ? -1 : 1)][x + 1]) || (right == v && e != c[y + (j == 0 ? -1 : 1)][x - 1]) ? v : e;
    return (up == h && e != c[y + 1][x + (i == 0 ? -1 : 1)]) || (down == h && e != c[y - 1][x + (i == 0 ? -1 : 1)]) ? h : e;
}

bool GbMons_Moving(const uint8_t *rom, int mon, uint8_t tiles[3][GB_CATCH_SIZE], uint16_t palette[16])
{
    static uint8_t vram[2][0x2000], frame[3][GB_CANVAS][GB_CANVAS];
    const uint8_t *data = Far(rom, rom + MOVING + (mon - 1) * 3), *colours = Far(rom, rom + MOVING_PALETTES + (mon - 1) * 3);
    int kind = rom[MOVING_KINDS + mon - 1], left = GB_CANVAS, top = GB_CANVAS, right = -1, bottom = -1, step;

    if (kind > 9)
        return false;
    memcpy(vram[0] + 0x900, data, 0x1A0); /* where the old game's loader puts them (Data_103c6) */
    memcpy(vram[0] + 0x1A0, data + 0x1A0, 0x160);
    memset(frame, 0, sizeof(frame));
    for (int f = 0; f < 3; f++)
    {
        GbMons_Sprite(rom, SPRITE_MOVING + kind + f, (const uint8_t (*)[0x2000])vram, frame[f]);
        for (int y = 0; y < GB_CANVAS; y++)
            for (int x = 0; x < GB_CANVAS; x++)
                if (frame[f][y][x] != 0)
                {
                    left = x < left ? x : left, right = x > right ? x : right;
                    top = y < top ? y : top, bottom = y > bottom ? y : bottom;
                }
    }
    memset(palette, 0, 16 * sizeof(*palette));
    for (int i = 0; i < 8; i++) /* the sprites' palettes 3 and 5 */
        palette[1 + i] = Colour(colours + i * 2);
    if (right < 0)
        return false;
    /* One and a half times its size, as the table; less if it does not fit. */
    int size = right - left > bottom - top ? right - left + 1 : bottom - top + 1;

    step = size <= 32 ? 200 : size * 300 / 48 + 1; /* hundredths of a third of its dot */
    memset(tiles, 0, 3 * GB_CATCH_SIZE);
    for (int f = 0; f < 3; f++)
        for (int y = 0; y < 48; y++)
            for (int x = 0; x < 48; x++)
            {
                int x3 = (left + right + 1) * 3 / 2 + (2 * x - 47) * step / 200, y3 = (bottom + 1) * 3 - 1 - (47 - y) * step / 100;
                int c = x3 < 0 || y3 < 0 ? 0 : Three((const uint8_t (*)[GB_CANVAS])frame[f], x3, y3);
                int px = x & 31, py = y & 31, wide = x < 32 ? 4 : 2, first = y < 32 ? x < 32 ? 0 : 16 : x < 32 ? 24 : 32;

                if (c != 0) /* (0x13 and 0x15: palettes 3 and 5) */
                    Put(tiles[f], first + (py >> 3) * wide + (px >> 3), px, py, 1 + ((c - 1) >> 2 == 5 ? 4 : 0) + ((c - 1) & 3));
            }
    return true;
}

const uint8_t *GbMons_Wild(const uint8_t *rom, bool blue, int area, bool rare)
{
    const uint8_t *offsets = rom + (blue ? BLUE_WILD_OFFSETS : RED_WILD_OFFSETS);

    return rom + (blue ? BLUE_WILD : RED_WILD) + Word(offsets + area * 2) + (rare ? GB_WILD : 0);
}
