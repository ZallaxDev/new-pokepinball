/*
 * The intro's pictures from a GBA ROM, for the port's frontend (fe_intro.c):
 * runs the original intro in libmgba with no input, records every BG layer
 * (its whole map) and sprite set (composed from its OAM pieces) it shows,
 * keeps each at its brightest palette, then writes the named ones, smoothed
 * (fe_smooth.c), into one file.
 *
 *   intro_pack ROM NAMES OUT.pack       the pack (see FORMAT below)
 *   intro_pack ROM - DIR                survey: DIR/KEY.ppm for every picture
 *                                       and DIR/keys.txt "KEY originX originY"
 *
 * NAMES lines: "name KEY" (switch_port/tools/intro_pack/names.txt). A key
 * is a hash of what makes the picture: for a BG its map, tiles and BGCNT;
 * for a sprite set its ROM address, its pieces' attributes and the sprite
 * tiles. The ROM must be the official one (the decomp builds it bit for
 * bit): the addresses below and the keys in NAMES are that ROM's.
 *
 * FORMAT (little endian): "IPK1", u32 factor, u32 pictures, u32 names;
 * names: char name[24], u32 picture; pictures: s16 originX, originY,
 * u16 width, height (the whole picture: a map's repeat), u16 cropX, cropY,
 * cropW, cropH (the part kept), u32 palette[256] (RGBA8, 0 clear), then
 * cropW * factor x cropH * factor palette indices.
 *
 * This is the converted art of the user's ROM: written under build/ only.
 */
#include <mgba/core/core.h>
#include <mgba/core/interface.h>
#include <mgba/core/log.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fe_smooth.h"

/* The official ROM's symbols (pokepinballrs.map). */
#define ADDR_MAIN 0x0200b0c0u       /* gMain */
#define ADDR_OAM_BUFFER 0x03005000u /* gOamBuffer */
#define MAIN_STATE 0x02             /* gMain.mainState */
#define MAIN_SPRITE_GROUPS 0x2F8    /* gMain.spriteGroups, 0xB8 each */
#define GROUP_SIZE 0xB8
#define NUM_GROUPS 100
#define STATE_INTRO 0
#define STATE_TITLE 1

/* The intro's sprite set tables and their sizes (src/intro.c). */
static const struct
{
    uint32_t address;
    int count;
} kTables[] = {
    {0x086a769c, 0x31}, /* gIntroScene1Torchic_SpriteSets */
    {0x086a795c, 0x01}, /* gIntroScene3Treecko_SpriteSets */
    {0x086a79ec, 0x03}, /* gIntroScene5Mudkip_SpriteSets */
    {0x086a7a78, 0x12}, /* gIntroScene6Chinchou_SpriteSets */
    {0x086a7b74, 0x01}, /* gIntroScene7Parade_SpriteSets */
    {0x086a7c24, 0x11}, /* gIntroScene8WailmerLaunch_SpriteSets */
    {0x086a7d20, 0x0B}, /* gIntroScene9BallFlight_SpriteSets */
};
#define NUM_TABLES (int)(sizeof(kTables) / sizeof(kTables[0]))

#define FACTOR 4
#define MAX_FRAMES 6000
#define MAX_PICTURES 1024

static struct mCore *sCore;
static uint8_t sVram[0x18000];
static uint16_t sPal[512];
static uint8_t sGroups[NUM_GROUPS * GROUP_SIZE];
static uint8_t sOam[1024];

typedef struct
{
    uint32_t key, bright;
    int w, h, ox, oy;
    uint16_t *pixels; /* GBA colours, 0x8000 clear */
} Picture;

static Picture sPics[MAX_PICTURES];
static int sPicCount;

static void Copy(uint8_t *dst, uint32_t address, size_t size)
{
    for (size_t i = 0; i < size; i += 4)
    {
        uint32_t v = sCore->busRead32(sCore, address + (uint32_t)i);
        memcpy(dst + i, &v, size - i < 4 ? size - i : 4);
    }
}

static uint32_t Hash(const void *data, size_t size, uint32_t h)
{
    const uint8_t *p = data;
    for (size_t i = 0; i < size; i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

static uint32_t Brightness(const uint16_t *pal, int count)
{
    uint32_t sum = 0;
    for (int i = 0; i < count; i++)
        sum += (pal[i] & 31) + ((pal[i] >> 5) & 31) + ((pal[i] >> 10) & 31);
    return sum;
}

/* The picture for key, if it should be (re)taken at this brightness. */
static Picture *Want(uint32_t key, uint32_t bright)
{
    for (int i = 0; i < sPicCount; i++)
        if (sPics[i].key == key)
        {
            if (bright <= sPics[i].bright)
                return NULL;
            sPics[i].bright = bright;
            return &sPics[i];
        }
    if (sPicCount == MAX_PICTURES)
        return NULL;
    sPics[sPicCount] = (Picture){key, bright, 0, 0, 0, 0, NULL};
    return &sPics[sPicCount++];
}

static void Store(Picture *p, const uint16_t *pixels, int w, int h, int ox, int oy)
{
    free(p->pixels);
    p->pixels = malloc((size_t)w * h * 2);
    memcpy(p->pixels, pixels, (size_t)w * h * 2);
    p->w = w, p->h = h, p->ox = ox, p->oy = oy;
}

static uint16_t sImage[1024 * 1024];

static uint16_t BgPixel(uint16_t cnt, int x, int y, int mapW)
{
    const uint8_t *chars = sVram + ((cnt >> 2) & 3) * 0x4000;
    const uint16_t *screen = (const uint16_t *)(sVram + ((cnt >> 8) & 31) * 0x800);
    int tx = x >> 3, ty = y >> 3, block = 0, entry, tile, px = x & 7, py = y & 7, index;

    if (mapW == 512 && tx >= 32)
        block += 1, tx -= 32;
    if (ty >= 32)
        block += mapW == 512 ? 2 : 1, ty -= 32;
    entry = screen[block * 1024 + ty * 32 + tx];
    tile = entry & 0x3FF;
    if (entry & 0x400)
        px = 7 - px;
    if (entry & 0x800)
        py = 7 - py;
    if (cnt & 0x80) /* 256 colours */
    {
        index = chars[tile * 64 + py * 8 + px];
        return index ? sPal[index] & 0x7FFF : 0x8000;
    }
    index = chars[tile * 32 + py * 4 + px / 2];
    index = px & 1 ? index >> 4 : index & 15;
    return index ? sPal[(entry >> 12) * 16 + index] & 0x7FFF : 0x8000;
}

/* As bridge/nx_intro_ref.c's RecordBg (same key). */
static void RecordBg(int bg)
{
    static const int kW[4] = {256, 512, 256, 512}, kH[4] = {256, 256, 512, 512};
    uint16_t cnt = sCore->busRead16(sCore, 0x04000008 + 2 * bg);
    int size = cnt >> 14, w = kW[size], h = kH[size];
    const uint8_t *chars = sVram + ((cnt >> 2) & 3) * 0x4000;
    const uint8_t *screen = sVram + ((cnt >> 8) & 31) * 0x800;
    uint32_t key = Hash(screen, (size_t)(w / 8) * (h / 8) * 2, 2166136261u);
    Picture *p;

    key = Hash(chars, 0x8000 < sizeof(sVram) - (size_t)(chars - sVram) ? 0x8000 : 0x4000, key);
    key = Hash(&cnt, 2, key);
    if ((p = Want(key, Brightness(sPal, 256))) == NULL)
        return;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            sImage[y * w + x] = BgPixel(cnt, x, y, w);
    Store(p, sImage, w, h, 0, 0);
}

static const uint8_t kObjW[3][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}};
static const uint8_t kObjH[3][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}};

typedef struct
{
    int shape, size, tileNum, paletteNum, bpp, affine, hFlip, vFlip;
} Piece;

static Piece ReadPiece(int oamId)
{
    const uint8_t *o = sOam + oamId * 8;
    uint16_t a0 = o[0] | o[1] << 8, a1 = o[2] | o[3] << 8, a2 = o[4] | o[5] << 8;
    Piece p;
    p.affine = (a0 >> 8) & 3;
    p.bpp = (a0 >> 13) & 1;
    p.shape = (a0 >> 14) & 3;
    p.hFlip = (a1 >> 12) & 1;
    p.vFlip = (a1 >> 13) & 1;
    p.size = (a1 >> 14) & 3;
    p.tileNum = a2 & 0x3FF;
    p.paletteNum = (a2 >> 12) & 15;
    if (p.shape > 2)
        p.shape = 0;
    return p;
}

static uint16_t GroupWord(int group, int offset)
{
    const uint8_t *g = sGroups + group * GROUP_SIZE + offset;
    return (uint16_t)(g[0] | g[1] << 8);
}

/* As RecordGroup: the set's pieces placed by their offsets. */
static void RecordGroup(uint32_t setAddress, int group, int count, uint16_t dispcnt)
{
    const uint16_t *pal = sPal + 256;
    int minX = 1 << 20, minY = 1 << 20, maxX = -(1 << 20), maxY = -(1 << 20), w, h;
    uint32_t key = Hash(&setAddress, 4, 2166136261u);
    Picture *p;

    for (int j = 0; j < count; j++)
    {
        Piece o = ReadPiece(GroupWord(group, 8 + j * 8));
        int ox = (int16_t)(GroupWord(group, 8 + j * 8 + 2) << 7) >> 7, oy = (int8_t)GroupWord(group, 8 + j * 8 + 4);
        int ow = kObjW[o.shape][o.size], oh = kObjH[o.shape][o.size];
        if (ox < minX) minX = ox;
        if (oy < minY) minY = oy;
        if (ox + ow > maxX) maxX = ox + ow;
        if (oy + oh > maxY) maxY = oy + oh;
    }
    w = maxX - minX, h = maxY - minY;
    if (count == 0 || w <= 0 || h <= 0 || w * h > (int)(sizeof(sImage) / 2))
        return;
    for (int i = 0; i < w * h; i++)
        sImage[i] = 0x8000;
    for (int j = 0; j < count; j++)
    {
        Piece o = ReadPiece(GroupWord(group, 8 + j * 8));
        int ox = ((int16_t)(GroupWord(group, 8 + j * 8 + 2) << 7) >> 7) - minX;
        int oy = (int8_t)GroupWord(group, 8 + j * 8 + 4) - minY;
        int ow = kObjW[o.shape][o.size], oh = kObjH[o.shape][o.size];
        uint16_t attrs[6] = {(uint16_t)o.shape, (uint16_t)o.size, (uint16_t)o.tileNum, (uint16_t)o.paletteNum,
                             (uint16_t)o.bpp, (uint16_t)(o.affine ? 0 : o.hFlip | o.vFlip << 1)};
        key = Hash(attrs, sizeof(attrs), key);
        for (int y = 0; y < oh; y++)
            for (int x = 0; x < ow; x++)
            {
                int sx = o.hFlip && !o.affine ? ow - 1 - x : x, sy = o.vFlip && !o.affine ? oh - 1 - y : y;
                int t, index, stride = dispcnt & 0x40 ? (ow >> 3) << o.bpp : 32;
                if (o.bpp)
                {
                    t = o.tileNum + (sy >> 3) * stride + (sx >> 3) * 2;
                    index = sVram[(0x10000 + t * 32 + (sy & 7) * 8 + (sx & 7)) % sizeof(sVram)];
                    if (index)
                        sImage[(oy + y) * w + ox + x] = pal[index] & 0x7FFF;
                }
                else
                {
                    t = o.tileNum + (sy >> 3) * stride + (sx >> 3);
                    index = sVram[(0x10000 + t * 32 + (sy & 7) * 4 + (sx & 7) / 2) % sizeof(sVram)];
                    index = sx & 1 ? index >> 4 : index & 15;
                    if (index)
                        sImage[(oy + y) * w + ox + x] = pal[o.paletteNum * 16 + index] & 0x7FFF;
                }
            }
    }
    key = Hash(sVram + 0x10000, 0x8000, key);
    if ((p = Want(key, Brightness(pal, 256))) != NULL)
        Store(p, sImage, w, h, minX, minY);
}

/* Which groups the game's last LoadSpriteSets made active, and from which
 * table (bridge/nx_intro_ref.c wraps the call for this). The game clears
 * a group's active flag again right after some loads, so the call is read
 * back from what it leaves: each active group's pieces get consecutive
 * OAM entries, a copy of its set's pieces (shape, size, colours, tile), and
 * the pieces' offsets from the set. Groups loaded by an earlier call keep
 * their old numbers; when two groups claim the same OAM entries, the one
 * the game placed there this frame (base + offset) wins, then the bigger
 * (the title's sets grow a letter at a time, each the last one plus one). */
static bool PieceMatches(uint32_t set, int group, int j, int oamId, bool *placed)
{
    const uint8_t *o = sOam + oamId * 8;
    uint16_t a0 = sCore->busRead16(sCore, set + 2 + j * 8), a1 = sCore->busRead16(sCore, set + 4 + j * 8);
    uint16_t a2 = sCore->busRead16(sCore, set + 6 + j * 8);
    uint16_t b0 = o[0] | o[1] << 8, b1 = o[2] | o[3] << 8, b2 = o[4] | o[5] << 8;
    int xOffset = GroupWord(group, 8 + j * 8 + 2), yOffset = GroupWord(group, 8 + j * 8 + 4);

    if ((a0 & 0xE000) != (b0 & 0xE000) || (a1 & 0xC000) != (b1 & 0xC000) || (a2 & 0x3FF) != (b2 & 0x3FF))
        return false;
    if (xOffset != (a1 & 0x1FF) || yOffset != (a0 & 0xFF))
        return false;
    if (((GroupWord(group, 2) + xOffset) & 0x1FF) != (b1 & 0x1FF) ||
        ((GroupWord(group, 4) + yOffset) & 0xFF) != (b0 & 0xFF))
        *placed = false;
    return true;
}

static int FindTable(int *counts, bool *loaded)
{
    int best = -1, bestPieces = 0, c[NUM_GROUPS];
    bool l[NUM_GROUPS], placed[NUM_GROUPS];
    for (int t = 0; t < NUM_TABLES; t++)
    {
        int owner[128], pieces = 0;
        for (int k = 0; k < 128; k++)
            owner[k] = -1;
        for (int i = 0; i < kTables[t].count; i++)
        {
            uint32_t set = sCore->busRead32(sCore, kTables[t].address + 4 * i);
            int count = sCore->busRead16(sCore, set), first = GroupWord(i, 8), j;
            l[i] = false, placed[i] = true, c[i] = count;
            if (count == 0 || count > 22 || first + count > 128)
                continue;
            for (j = 0; j < count; j++)
                if (GroupWord(i, 8 + j * 8) != first + j || !PieceMatches(set, i, j, first + j, &placed[i]))
                    break;
            if (j < count)
                continue;
            l[i] = true;
            for (j = 0; j < count; j++)
            {
                int other = owner[first + j];
                if (other < 0 || !l[other])
                    continue;
                if (placed[i] > placed[other] || (placed[i] == placed[other] && c[i] > c[other]))
                    l[other] = false;
                else
                {
                    l[i] = false;
                    break;
                }
            }
            if (l[i])
                for (j = 0; j < count; j++)
                    owner[first + j] = i;
        }
        for (int i = 0; i < kTables[t].count; i++)
            if (l[i])
                pieces += c[i];
        if (pieces > bestPieces)
        {
            best = t, bestPieces = pieces;
            memcpy(counts, c, sizeof(c));
            memcpy(loaded, l, sizeof(l));
        }
    }
    return best;
}

static void Frame(void)
{
    uint16_t dispcnt = sCore->busRead16(sCore, 0x04000000);
    int counts[NUM_GROUPS], t;
    bool loaded[NUM_GROUPS];

    Copy(sVram, 0x06000000, sizeof(sVram));
    Copy((uint8_t *)sPal, 0x05000000, sizeof(sPal));
    Copy(sGroups, ADDR_MAIN + MAIN_SPRITE_GROUPS, sizeof(sGroups));
    Copy(sOam, ADDR_OAM_BUFFER, sizeof(sOam));
    if (dispcnt & 0x80) /* forced blank */
        return;
    for (int bg = 0; bg < 4; bg++)
        if (dispcnt & (0x100 << bg))
            RecordBg(bg);
    if ((dispcnt & 0x1000) && (t = FindTable(counts, loaded)) >= 0)
        for (int i = 0; i < kTables[t].count; i++)
            if (loaded[i])
                RecordGroup(sCore->busRead32(sCore, kTables[t].address + 4 * i), i, counts[i], dispcnt);
}

static void Rgba(const Picture *p, uint8_t *out)
{
    for (int i = 0; i < p->w * p->h; i++)
    {
        uint16_t c = p->pixels[i];
        if (c & 0x8000)
            memset(out + i * 4, 0, 4);
        else
        {
            out[i * 4] = (c & 31) << 3 | (c & 31) >> 2;
            out[i * 4 + 1] = ((c >> 5) & 31) << 3 | ((c >> 5) & 31) >> 2;
            out[i * 4 + 2] = ((c >> 10) & 31) << 3 | ((c >> 10) & 31) >> 2;
            out[i * 4 + 3] = 255;
        }
    }
}

static int Survey(const char *dir)
{
    char path[1024];
    FILE *list;

    snprintf(path, sizeof(path), "%s/keys.txt", dir);
    if ((list = fopen(path, "w")) == NULL)
        return 1;
    for (int i = 0; i < sPicCount; i++)
    {
        const Picture *p = &sPics[i];
        FILE *f;
        if (p->pixels == NULL)
            continue;
        fprintf(list, "%08x %d %d\n", p->key, p->ox, p->oy);
        snprintf(path, sizeof(path), "%s/%08x.ppm", dir, p->key);
        if ((f = fopen(path, "wb")) == NULL)
            return 1;
        fprintf(f, "P6\n%d %d\n255\n", p->w, p->h);
        for (int k = 0; k < p->w * p->h; k++)
        {
            uint16_t c = p->pixels[k];
            uint8_t rgb[3] = {255, 0, 255};
            if (!(c & 0x8000))
            {
                rgb[0] = (c & 31) << 3 | (c & 31) >> 2;
                rgb[1] = ((c >> 5) & 31) << 3 | ((c >> 5) & 31) >> 2;
                rgb[2] = ((c >> 10) & 31) << 3 | ((c >> 10) & 31) >> 2;
            }
            fwrite(rgb, 1, 3, f);
        }
        fclose(f);
    }
    fclose(list);
    return 0;
}

static void Put16(FILE *f, int v)
{
    uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)};
    fwrite(b, 1, 2, f);
}

static void Put32(FILE *f, uint32_t v)
{
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    fwrite(b, 1, 4, f);
}

static int Pack(const char *namesPath, const char *outPath)
{
    char names[MAX_PICTURES][24];
    int picOf[MAX_PICTURES], used[MAX_PICTURES], nameCount = 0, usedCount = 0;
    char line[256], tmp[1024];
    FILE *in = fopen(namesPath, "r"), *out;

    if (in == NULL)
    {
        perror(namesPath);
        return 1;
    }
    while (fgets(line, sizeof(line), in) && nameCount < MAX_PICTURES)
    {
        char name[24];
        unsigned key;
        int i, u;
        if (line[0] == '#' || sscanf(line, "%23s %x", name, &key) != 2)
            continue;
        for (i = 0; i < sPicCount && (sPics[i].key != key || sPics[i].pixels == NULL); i++)
            ;
        if (i == sPicCount)
        {
            fprintf(stderr, "intro_pack: %s (%08x) not seen: not the official ROM?\n", name, key);
            fclose(in);
            return 1;
        }
        for (u = 0; u < sPics[i].w * sPics[i].h && (sPics[i].pixels[u] & 0x8000); u++)
            ;
        if (u == sPics[i].w * sPics[i].h) /* shows nothing: the port draws its own */
            continue;
        for (u = 0; u < usedCount && used[u] != i; u++)
            ;
        if (u == usedCount)
            used[usedCount++] = i;
        snprintf(names[nameCount], sizeof(names[nameCount]), "%s", name);
        picOf[nameCount++] = u;
    }
    fclose(in);
    snprintf(tmp, sizeof(tmp), "%s.tmp", outPath);
    if ((out = fopen(tmp, "wb")) == NULL)
    {
        perror(tmp);
        return 1;
    }
    fwrite("IPK1", 1, 4, out);
    Put32(out, FACTOR);
    Put32(out, (uint32_t)usedCount);
    Put32(out, (uint32_t)nameCount);
    for (int n = 0; n < nameCount; n++)
    {
        char padded[24] = {0};
        memcpy(padded, names[n], strlen(names[n]));
        fwrite(padded, 1, 24, out);
        Put32(out, (uint32_t)picOf[n]);
    }
    for (int u = 0; u < usedCount; u++)
    {
        const Picture *p = &sPics[used[u]];
        uint8_t *rgba = malloc((size_t)p->w * p->h * 4), *cut, *big;
        int x0 = p->w, y0 = p->h, x1 = -1, y1 = -1, cw, ch, colours;
        uint32_t palette[256] = {0};
        bool whole;

        Rgba(p, rgba);
        for (int i = 0; i < p->w * p->h; i++)
            if (rgba[i * 4 + 3])
            {
                int x = i % p->w, y = i / p->w;
                x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1;
                y0 = y < y0 ? y : y0, y1 = y > y1 ? y : y1;
            }
        /* Two clear pixels around for the smoothing; a picture that fills
         * its box stays whole and repeats, as the original's layer does. */
        x0 = x0 > 2 ? x0 - 2 : 0, y0 = y0 > 2 ? y0 - 2 : 0;
        x1 = x1 < p->w - 3 ? x1 + 2 : p->w - 1, y1 = y1 < p->h - 3 ? y1 + 2 : p->h - 1;
        whole = x0 == 0 && y0 == 0 && x1 == p->w - 1 && y1 == p->h - 1;
        cw = x1 - x0 + 1, ch = y1 - y0 + 1;
        cut = malloc((size_t)cw * ch * 4);
        for (int y = 0; y < ch; y++)
            memcpy(cut + (size_t)y * cw * 4, rgba + ((size_t)(y0 + y) * p->w + x0) * 4, (size_t)cw * 4);
        big = FeSmooth_Upscale(cut, cw, ch, FACTOR, whole, palette, &colours);
        if (big == NULL)
        {
            fprintf(stderr, "intro_pack: picture %08x: out of memory or over 256 colours\n", p->key);
            fclose(out);
            return 1;
        }
        Put16(out, p->ox), Put16(out, p->oy), Put16(out, p->w), Put16(out, p->h);
        Put16(out, x0), Put16(out, y0), Put16(out, cw), Put16(out, ch);
        for (int i = 0; i < 256; i++)
            fwrite(&palette[i], 4, 1, out); /* bytes R G B A */
        fwrite(big, 1, (size_t)cw * FACTOR * ch * FACTOR, out);
        free(rgba), free(cut), free(big);
    }
    fclose(out);
    if (rename(tmp, outPath) != 0)
    {
        perror(outPath);
        return 1;
    }
    printf("intro_pack: %d names, %d pictures -> %s\n", nameCount, usedCount, outPath);
    return 0;
}

static void Quiet(struct mLogger *logger, int category, enum mLogLevel level, const char *format, va_list args)
{
    (void)logger, (void)category, (void)format, (void)args;
    (void)level;
}

int main(int argc, char **argv)
{
    static struct mLogger quiet = {Quiet, NULL};
    static color_t video[240 * 160];
    bool seenIntro = false;

    if (argc != 4)
    {
        fprintf(stderr, "usage: %s ROM NAMES OUT.pack | %s ROM - SURVEY_DIR\n", argv[0], argv[0]);
        return 1;
    }
    mLogSetDefaultLogger(&quiet);
    sCore = mCoreFind(argv[1]);
    if (sCore == NULL || !sCore->init(sCore))
        return 1;
    mCoreInitConfig(sCore, NULL);
    sCore->setVideoBuffer(sCore, video, 240);
    if (!mCoreLoadFile(sCore, argv[1]))
    {
        fprintf(stderr, "intro_pack: cannot load %s\n", argv[1]);
        return 1;
    }
    sCore->reset(sCore);
    for (int frame = 0; frame < MAX_FRAMES; frame++)
    {
        int state;
        sCore->setKeys(sCore, 0);
        sCore->runFrame(sCore);
        state = sCore->busRead8(sCore, ADDR_MAIN + MAIN_STATE);
        if (state == STATE_INTRO)
        {
            seenIntro = true;
            Frame();
        }
        else if (seenIntro && state == STATE_TITLE)
            break;
    }
    sCore->deinit(sCore);
    if (!seenIntro)
    {
        fprintf(stderr, "intro_pack: the intro never ran: not the official ROM?\n");
        return 1;
    }
    return strcmp(argv[2], "-") == 0 ? Survey(argv[3]) : Pack(argv[2], argv[3]);
}
