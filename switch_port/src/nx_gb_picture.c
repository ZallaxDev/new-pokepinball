/* The Game Boy tables' own scenery from the player's ROM (nx_gb_walls.h). */
#include "nx_gb_mons.h"
#include "nx_gb_walls.h"

#include <math.h>
#include <string.h>

/* The walls' rows are the sprites', 16 under the scenery's. The two halves meet
 * where the upper one's score line begins; the lower one's hides the foot. */
enum { MAP_W = 256, HALF_H = 256, SPRITE_Y = 16, SEAM = 152, LOWER = 136, FOOT = 288 };

enum { DRAWN_STATE = 0, WHITE = 0xFFFFFF, RED = 0x0000F8, BLUE = 0xF86000 };

typedef struct
{
    uint8_t vram[2][0x2000];
    uint8_t palettes[128]; /* the backgrounds', and the sprites' */
} Screen;

/* A list of the game's stage_base_gfx.asm: from, bank, to, size and what. */
static void Load(const uint8_t *rom, int list, Screen *s)
{
    memset(s, 0, sizeof(*s));
    for (const uint8_t *e = rom + 3 * 0x4000 + (list & 0x3FFF); e[0] != 0xFF || e[1] != 0xFF; e += 7)
    {
        const uint8_t *from = rom + e[2] * 0x4000 + ((e[0] | e[1] << 8) & 0x3FFF);
        int to = e[3] | e[4] << 8, size = e[5] | e[6] << 8;

        if (size & 1)
        {
            memcpy(s->palettes, from, sizeof(s->palettes));
            continue;
        }
        if (to >= 0x8000 && to + (size >> 2) <= 0xA000)
            memcpy(s->vram[size >> 1 & 1] + (to - 0x8000), from, (size_t)(size >> 2));
    }
}

static void Draw(const Screen *s, uint32_t out[HALF_H][MAP_W])
{
    for (int y = 0; y < HALF_H; y++)
        for (int x = 0; x < MAP_W; x++)
        {
            int cell = 0x1800 + (y >> 3) * 32 + (x >> 3), tile = s->vram[0][cell], kind = s->vram[1][cell];
            int row = kind & 0x40 ? 7 - (y & 7) : y & 7, column = kind & 0x20 ? x & 7 : 7 - (x & 7);
            const uint8_t *data = s->vram[kind >> 3 & 1] + (tile < 128 ? 0x1000 : 0) + tile * 16 + row * 2;
            int index = (data[0] >> column & 1) | (data[1] >> column & 1) << 1;
            const uint8_t *p = s->palettes + (kind & 7) * 8 + index * 2;
            uint32_t c = p[0] | (uint32_t)p[1] << 8, r = c & 31, g = c >> 5 & 31, b = c >> 10 & 31;

            out[y][x] = 0xFF000000u | (b << 3 | b >> 2) << 16 | (g << 3 | g >> 2) << 8 | (r << 3 | r >> 2);
        }
}

/* The old table's dot at a quarter of the new picture's. */
static void Sample(int x, int y, int k, int *gx, int *gy)
{
    float px = (float)(2 * x) + (k & 1 ? 1.5f : .5f), py = (float)(2 * y) + (k & 2 ? 1.5f : .5f);

    *gx = (int)floorf(80 + (px - GB_AXIS_X10 / 10.f) * 10 / GB_SCALE_10);
    *gy = (int)floorf(276.5f + (py - GB_PIVOT_Y) * 10 / GB_SCALE_10);
}

void GbPicture_Table(const uint8_t *rom, bool blue, int state, uint16_t *out)
{
    static uint32_t half[2][HALF_H][MAP_W];
    static Screen screen;
    static uint8_t changed[SEAM][192]; /* 1: now a wall, 2: no longer */

    memset(changed, 0, sizeof(changed));
    for (int now = 0; now < 2; now++) /* (a state at a time: they are read whole) */
        for (int y = 0; y < SEAM; y++)
            for (int x = 0; x < 192; x++)
                if (GbWalls_TableSolid(rom, blue, now ? state : DRAWN_STATE, x, y))
                    changed[y][x] ^= now ? 1 : 2;
    for (int y = 0; y < SEAM; y++)
        for (int x = 0; x < 192; x++)
            changed[y][x] = changed[y][x] == 3 ? 0 : changed[y][x];
    /* Of a new wall, only its edge. */
    for (int y = 1; y < SEAM - 1; y++)
        for (int x = 1; x < 191; x++)
            if (changed[y][x] == 1 && GbWalls_TableSolid(rom, blue, state, x - 1, y) && GbWalls_TableSolid(rom, blue, state, x + 1, y)
                && GbWalls_TableSolid(rom, blue, state, x, y - 1) && GbWalls_TableSolid(rom, blue, state, x, y + 1))
                changed[y][x] = 0;
    Load(rom, blue ? 0x692C : 0x6771, &screen), Draw(&screen, half[0]);
    Load(rom, blue ? 0x69BC : 0x6824, &screen), Draw(&screen, half[1]);
    for (int y = 0; y < 512; y++)
        for (int x = 0; x < 256; x++)
        {
            uint32_t sum[3] = {0};

            /* (Four samples: its pixels do not fit in the new ones.) */
            for (int k = 0; k < 4; k++)
            {
                int gx, gy;
                uint32_t c = 0;

                Sample(x, y, k, &gx, &gy);
                if (gx >= 0 && gx < 192 && gy >= SPRITE_Y && gy < FOOT)
                    c = gy < SEAM ? half[0][gy - SPRITE_Y][gx] : half[1][gy - SPRITE_Y - LOWER][gx];
                else if (gx >= 0 && gx < 192 && gy >= FOOT && 2 * y < GB_WALLS_H)
                    c = GbWalls_TableSolid(rom, blue, 0, gx, gy) ? RED : WHITE;
                /* (The scenery is that of DRAWN_STATE.) */
                if (gy >= SPRITE_Y && gy < SEAM && changed[gy][gx < 0 ? 0 : gx > 191 ? 191 : gx])
                    c = changed[gy][gx] == 1 ? BLUE : WHITE;
                /* (Its billboard gives way to the engine's.) */
                if (x >= 84 && x < 156 && y >= 270 && y < 328)
                    c = WHITE;
                for (int i = 0; i < 3; i++)
                    sum[i] += c >> (8 * i) & 255;
            }
            out[y * 256 + x] = (uint16_t)(0x8000 | sum[2] / 32 << 10 | sum[1] / 32 << 5 | sum[0] / 32);
        }
}

/* One of the table's sprites, at the console's place for it. */
static void DrawSprite(const uint8_t *rom, const Screen *screen, int sprite, int atX, int atY, uint16_t *out)
{
    static uint8_t canvas[GB_CANVAS][GB_CANVAS];
    int left = (GB_TO_X(atX - 8 - GB_CANVAS_X)) / 2, top = (GB_TO_Y(atY - GB_CANVAS_Y)) / 2;
    int size = GB_CANVAS * GB_SCALE_10 / 20 + 2;

    memset(canvas, 0, sizeof(canvas));
    GbMons_Sprite(rom, sprite, screen->vram, canvas);
    for (int y = top < 0 ? 0 : top; y < top + size && y < 512; y++)
        for (int x = left < 0 ? 0 : left; x < left + size && x < 256; x++)
        {
            uint16_t *to = &out[y * 256 + x];
            unsigned sum[3] = {0}, under = *to;

            for (int k = 0; k < 4; k++)
            {
                int gx, gy, c;
                unsigned colour = under;

                Sample(x, y, k, &gx, &gy);
                gx += 8 - atX + GB_CANVAS_X, gy += GB_CANVAS_Y - atY;
                c = gx >= 0 && gx < GB_CANVAS && gy >= 0 && gy < GB_CANVAS ? canvas[gy][gx] : 0;
                if (c != 0)
                    colour = screen->palettes[64 + (c - 1) * 2] | screen->palettes[65 + (c - 1) * 2] << 8;
                for (int i = 0; i < 3; i++)
                    sum[i] += colour >> (5 * i) & 31;
            }
            *to = (uint16_t)(0x8000 | sum[2] / 4 << 10 | sum[1] / 4 << 5 | sum[0] / 4);
        }
}

void GbPicture_RedPokemon(const uint8_t *rom, const GbRedLook *look, uint16_t *out)
{
    /* (engine/pinball_game/draw_sprites/draw_red_field_sprites.asm) */
    static const struct { uint8_t x, y, sprite[3]; } voltorb[3] = {
        {0x3A, 0x4E, {0xBD, 0xBC, 0xCE}}, {0x53, 0x44, {0xBD, 0xBC, 0xCD}}, {0x4D, 0x60, {0xBD, 0xBC, 0xCF}}};
    static const uint8_t ditto[3] = {0xCA, 0xC9, 0xC8}, staryu[2] = {0xCB, 0xD0};
    static Screen screen;
    static const uint8_t *loaded;

    if (loaded != rom)
        Load(rom, 0x6771, &screen), loaded = rom;
    DrawSprite(rom, &screen, staryu[look->staryu & 1], 0x2B, 0x69, out);
    DrawSprite(rom, &screen, 0xCC, 0x67, 0x54, out); /* Bellsprout's body */
    DrawSprite(rom, &screen, 0xBE + (look->bellsprout & 3), 0x74, 0x52, out);
    DrawSprite(rom, &screen, ditto[look->ditto], 0, 0x10, out);
    for (int i = 2; i >= 0; i--)
        DrawSprite(rom, &screen, voltorb[i].sprite[look->voltorb[i]], voltorb[i].x, voltorb[i].y, out);
}

void GbPicture_BluePokemon(const uint8_t *rom, const GbBlueLook *look, uint16_t *out)
{
    /* (engine/pinball_game/draw_sprites/draw_blue_field_sprites.asm) */
    static const uint8_t shellder[3][2] = {{0x33, 0x3E}, {0x48, 0x2D}, {0x5D, 0x3E}};
    static Screen screen;
    static const uint8_t *loaded;

    if (loaded != rom)
        Load(rom, 0x692C, &screen), loaded = rom;
    for (int i = 0; i < 3; i++)
        DrawSprite(rom, &screen, 0xE0 + (look->shellder >> i & 1), shellder[i][0], shellder[i][1], out);
    DrawSprite(rom, &screen, 0xE2 + look->slowpoke % 3, 0x18, 0x5F, out);
    DrawSprite(rom, &screen, 0xE5 + look->cloyster % 3, 0x70, 0x59, out);
}
