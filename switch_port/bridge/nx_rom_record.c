/*
 * What an import takes from the game by playing it (ROM_DATA=import): the
 * intro's pictures (the pack's intro.pack, for fe_intro.c) and the two
 * boards, as the port draws them and as a classic game has them (boards.pack,
 * for fe_menu.c's field select).
 * The other builds carry both, made by tools/intro_pack (the same, in
 * libmgba) and scripts/menu_boards.sh; these are to be the same bytes.
 *
 * NxGame_Run calls NxRomRecord_Run before the game itself. The game plays
 * unseen, with its own intro and menus and nobody at the keys but a script
 * (NxPlatform_RecordStart); its memory is put back as it was at the start
 * after each recording, so that the game that follows is a first one.
 */
#include <stdlib.h>
#include <string.h>

#include "global.h"
#include "main.h"
#include "fe_smooth.h"
#include "nx_models.h"
#include "nx_platform.h"
#include "nx_settings.h"
#include "nx_rom.h"
#include "rom_assets.h"
#include "rom_intro_names.h"

extern bool8 gNxFrontendOriginal;
extern bool8 NxBoard_ClassicTable(u32 *out); // nx_board_bridge.c
extern void NxBoard_ShowGb(u8 table); // nx_red_table_bridge.h
extern u8 SRAM_[NX_SRAM_SIZE];

/* ── The game's memory ────────────────────────────────────────────────── */

/* Every writable section of the game's own objects (scripts/game_ram.py). */
extern const struct
{
    u8 *start;
    uint64_t size;
} gRomGameRam[];
extern const uint64_t gRomGameRamCount;

static u8 *SaveGame(void)
{
    size_t size = 0, at = 0;
    u8 *copy;

    for (uint64_t i = 0; i < gRomGameRamCount; i++)
        size += gRomGameRam[i].size;
    if ((copy = malloc(size)) == NULL)
        return NULL;
    for (uint64_t i = 0; i < gRomGameRamCount; at += gRomGameRam[i++].size)
        memcpy(copy + at, gRomGameRam[i].start, gRomGameRam[i].size);
    return copy;
}

static void RestoreGame(const u8 *copy)
{
    for (uint64_t i = 0; i < gRomGameRamCount; copy += gRomGameRam[i++].size)
        memcpy(gRomGameRam[i].start, copy, gRomGameRam[i].size);
    memset(SRAM_, 0xFF, NX_SRAM_SIZE); /* no save */
}

/* ── The intro's pictures ─────────────────────────────────────────────── */

#define INTRO_FACTOR 4
#define INTRO_LAST 6000
#define MAX_PICTURES 1024

typedef struct
{
    u32 key, bright;
    int w, h, ox, oy;
    u16 *pixels; /* GBA colours, 0x8000 clear */
} Picture;

static Picture *sPictures;
static int sPictureCount;
static u16 *sImage; /* 512 x 512 */
static bool8 sRecordingIntro, sIntroSeen, sNoMemory;

/* The sprite groups the frame's last LoadSpriteSets made active. */
#define MAX_GROUPS 64
static struct
{
    const struct SpriteSet *const *table;
    const struct SpriteGroup *groups;
    u16 index[MAX_GROUPS];
    u16 count;
} sLoaded;

/* Called by the wrapped LoadSpriteSets (nx_intro_ref.c). */
void NxRomRecord_SpriteSets(const struct SpriteSet *const *sets, u16 count, const struct SpriteGroup *groups)
{
    sLoaded.table = sets, sLoaded.groups = groups, sLoaded.count = 0;
    for (u16 i = 0; i < count && sLoaded.count < MAX_GROUPS; i++)
        if (groups[i].active)
            sLoaded.index[sLoaded.count++] = i;
}

static u32 Hash(const void *data, size_t size, u32 h)
{
    const u8 *p = data;

    for (size_t i = 0; i < size; i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

static u32 Brightness(const u16 *palette)
{
    u32 sum = 0;

    for (int i = 0; i < 256; i++)
        sum += (palette[i] & 31) + ((palette[i] >> 5) & 31) + ((palette[i] >> 10) & 31);
    return sum;
}

static bool8 Named(u32 key)
{
    for (unsigned i = 0; i < ARRAY_COUNT(kRomIntroNames); i++)
        if (kRomIntroNames[i].key == key)
            return TRUE;
    return FALSE;
}

/* The picture for key if it should be (re)taken at this brightness, the
 * brightest being the one kept (the intro fades everything in and out). */
static Picture *Want(u32 key, u32 bright)
{
    if (!Named(key))
        return NULL;
    for (int i = 0; i < sPictureCount; i++)
        if (sPictures[i].key == key)
        {
            if (bright <= sPictures[i].bright)
                return NULL;
            sPictures[i].bright = bright;
            return &sPictures[i];
        }
    if (sPictureCount == MAX_PICTURES)
        return NULL;
    sPictures[sPictureCount] = (Picture){key, bright, 0, 0, 0, 0, NULL};
    return &sPictures[sPictureCount++];
}

static void Store(Picture *p, int w, int h, int ox, int oy)
{
    free(p->pixels);
    if ((p->pixels = malloc((size_t)w * h * 2)) == NULL)
    {
        sNoMemory = TRUE;
        return;
    }
    memcpy(p->pixels, sImage, (size_t)w * h * 2);
    p->w = w, p->h = h, p->ox = ox, p->oy = oy;
}

static u16 BgPixel(u16 cnt, int x, int y, int mapW)
{
    const u8 *chars = VRAM_ + ((cnt >> 2) & 3) * 0x4000;
    const u16 *screen = (const u16 *)(VRAM_ + ((cnt >> 8) & 31) * 0x800), *palette = (const u16 *)PLTT;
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
        return index ? palette[index] & 0x7FFF : 0x8000;
    }
    index = chars[tile * 32 + py * 4 + px / 2];
    index = px & 1 ? index >> 4 : index & 15;
    return index ? palette[(entry >> 12) * 16 + index] & 0x7FFF : 0x8000;
}

/* A background's whole map, known by its map, tiles and BGCNT. */
static void RecordBg(int bg)
{
    static const int kW[4] = {256, 512, 256, 512}, kH[4] = {256, 256, 512, 512};
    u16 cnt = (&REG_BG0CNT)[bg];
    int w = kW[cnt >> 14], h = kH[cnt >> 14];
    const u8 *chars = VRAM_ + ((cnt >> 2) & 3) * 0x4000, *screen = VRAM_ + ((cnt >> 8) & 31) * 0x800;
    u32 key = Hash(screen, (size_t)(w / 8) * (h / 8) * 2, 2166136261u);
    Picture *p;

    key = Hash(chars, 0x8000 < VRAM_SIZE - (size_t)(chars - VRAM_) ? 0x8000 : 0x4000, key);
    key = Hash(&cnt, 2, key);
    if ((p = Want(key, Brightness((const u16 *)PLTT))) == NULL)
        return;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            sImage[y * w + x] = BgPixel(cnt, x, y, w);
    Store(p, w, h, 0, 0);
}

extern const struct SpriteSet *const gIntroScene1Torchic_SpriteSets[], *const gIntroScene3Treecko_SpriteSets[],
    *const gIntroScene5Mudkip_SpriteSets[], *const gIntroScene6Chinchou_SpriteSets[],
    *const gIntroScene7Parade_SpriteSets[], *const gIntroScene8WailmerLaunch_SpriteSets[],
    *const gIntroScene9BallFlight_SpriteSets[];

/* Where a set of one of the intro's tables is in the ROM: what its pictures
 * are known by (tools/intro_pack reads the GBA's pointers). 0: not one. */
static u32 SetAddress(const struct SpriteSet *const *table, int index)
{
    static const struct
    {
        const struct SpriteSet *const *table;
        u32 rom;
    } kTables[] = {
        {gIntroScene1Torchic_SpriteSets, ROM_GINTROSCENE1TORCHIC_SPRITESETS},
        {gIntroScene3Treecko_SpriteSets, ROM_GINTROSCENE3TREECKO_SPRITESETS},
        {gIntroScene5Mudkip_SpriteSets, ROM_GINTROSCENE5MUDKIP_SPRITESETS},
        {gIntroScene6Chinchou_SpriteSets, ROM_GINTROSCENE6CHINCHOU_SPRITESETS},
        {gIntroScene7Parade_SpriteSets, ROM_GINTROSCENE7PARADE_SPRITESETS},
        {gIntroScene8WailmerLaunch_SpriteSets, ROM_GINTROSCENE8WAILMERLAUNCH_SPRITESETS},
        {gIntroScene9BallFlight_SpriteSets, ROM_GINTROSCENE9BALLFLIGHT_SPRITESETS},
    };
    u32 address = 0;

    for (unsigned i = 0; i < ARRAY_COUNT(kTables); i++)
        if (kTables[i].table == table)
            memcpy(&address, NxRom_Data() + kTables[i].rom + 4 * index, 4);
    return address;
}

static const u8 kObjW[3][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}};
static const u8 kObjH[3][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}};

/* A sprite set, its pieces placed by their offsets, known by its place in
 * the ROM, its pieces' attributes and the sprites' tiles. */
static void RecordGroup(int setIndex)
{
    const struct SpriteGroup *group = &sLoaded.groups[setIndex];
    const struct SpriteSet *set = sLoaded.table[setIndex];
    const u16 *palette = (const u16 *)(PLTT + 0x200);
    const u8 *tiles = VRAM_ + 0x10000;
    int minX = 1 << 20, minY = 1 << 20, maxX = -(1 << 20), maxY = -(1 << 20), w, h;
    u32 address = SetAddress(sLoaded.table, setIndex), key = Hash(&address, 4, 2166136261u);
    Picture *p;

    if (address == 0)
        return;
    for (int j = 0; j < set->count; j++)
    {
        const struct OamData *o = &gOamBuffer[group->oam[j].oamId];
        int ox = (s16)(group->oam[j].xOffset << 7) >> 7, oy = (s8)group->oam[j].yOffset;

        minX = min(minX, ox), maxX = max(maxX, ox + kObjW[o->shape][o->size]);
        minY = min(minY, oy), maxY = max(maxY, oy + kObjH[o->shape][o->size]);
    }
    w = maxX - minX, h = maxY - minY;
    if (set->count == 0 || w <= 0 || h <= 0 || w * h > 512 * 512)
        return;
    for (int i = 0; i < w * h; i++)
        sImage[i] = 0x8000;
    for (int j = 0; j < set->count; j++)
    {
        const struct OamData *o = &gOamBuffer[group->oam[j].oamId];
        int ox = ((s16)(group->oam[j].xOffset << 7) >> 7) - minX, oy = (s8)group->oam[j].yOffset - minY;
        int ow = kObjW[o->shape][o->size], oh = kObjH[o->shape][o->size];
        int stride = REG_DISPCNT & DISPCNT_OBJ_1D_MAP ? (ow >> 3) << o->bpp : 32;
        bool8 hFlip = o->hFlip && !o->affineMode, vFlip = o->vFlip && !o->affineMode;
        u16 attributes[6] = {o->shape, o->size, o->tileNum, o->paletteNum, o->bpp, (u16)(hFlip | vFlip << 1)};

        key = Hash(attributes, sizeof(attributes), key);
        for (int y = 0; y < oh; y++)
            for (int x = 0; x < ow; x++)
            {
                int sx = hFlip ? ow - 1 - x : x, sy = vFlip ? oh - 1 - y : y, index;
                int tile = o->tileNum + (sy >> 3) * stride + ((sx >> 3) << o->bpp);

                if (o->bpp)
                    index = tiles[(tile * 32 + (sy & 7) * 8 + (sx & 7)) & 0x7FFF];
                else
                {
                    index = tiles[(tile * 32 + (sy & 7) * 4 + (sx & 7) / 2) & 0x7FFF];
                    index = sx & 1 ? index >> 4 : index & 15;
                }
                if (index)
                    sImage[(oy + y) * w + ox + x] = palette[(o->bpp ? 0 : o->paletteNum * 16) + index] & 0x7FFF;
            }
    }
    key = Hash(tiles, 0x8000, key);
    if ((p = Want(key, Brightness(palette))) != NULL)
        Store(p, w, h, minX, minY);
}

/* Each frame the game has just made, before it is shown. */
bool8 NxRomRecord_Frame(void)
{
    if (!sRecordingIntro)
        return TRUE;
    if (gMain.mainState != STATE_INTRO)
    {
        sLoaded.count = 0;
        return !(sIntroSeen && gMain.mainState == STATE_TITLE); /* the intro is over */
    }
    sIntroSeen = TRUE;
    if (REG_DISPCNT & DISPCNT_FORCED_BLANK)
        return TRUE;
    for (int bg = 0; bg < 4; bg++)
        if (REG_DISPCNT & (DISPCNT_BG0_ON << bg))
            RecordBg(bg);
    if (REG_DISPCNT & DISPCNT_OBJ_ON)
        for (int i = 0; i < sLoaded.count; i++)
            RecordGroup(sLoaded.index[i]);
    return !sNoMemory;
}

static bool8 Put16(int v)
{
    return NxRom_Write(&(u16){v}, 2);
}

static bool8 Put32(u32 v)
{
    return NxRom_Write(&v, 4);
}

/* One picture of the pack: its place, the part of it that is not clear,
 * smoothed, as palette indices. */
static bool8 WritePicture(const Picture *p)
{
    int x0 = p->w, y0 = p->h, x1 = -1, y1 = -1, cw, ch, colours;
    u32 palette[256] = {0};
    u8 *cut, *big = NULL;
    bool8 good, whole;

    for (int i = 0; i < p->w * p->h; i++)
        if (!(p->pixels[i] & 0x8000))
        {
            int x = i % p->w, y = i / p->w;

            x0 = min(x0, x), x1 = max(x1, x), y0 = min(y0, y), y1 = max(y1, y);
        }
    /* Two clear pixels around for the smoothing; a picture that fills its
     * box stays whole and repeats, as the original's layer does. */
    x0 = max(x0 - 2, 0), y0 = max(y0 - 2, 0);
    x1 = min(x1 + 2, p->w - 1), y1 = min(y1 + 2, p->h - 1);
    whole = x0 == 0 && y0 == 0 && x1 == p->w - 1 && y1 == p->h - 1;
    cw = x1 - x0 + 1, ch = y1 - y0 + 1;
    if ((cut = calloc((size_t)cw * ch, 4)) == NULL)
        return FALSE;
    for (int i = 0; i < cw * ch; i++)
    {
        u16 c = p->pixels[(y0 + i / cw) * p->w + x0 + i % cw];

        if (c & 0x8000)
            continue;
        for (int k = 0; k < 3; k++)
            cut[i * 4 + k] = ((c >> (5 * k)) & 31) << 3 | ((c >> (5 * k)) & 31) >> 2;
        cut[i * 4 + 3] = 255;
    }
    big = FeSmooth_Upscale(cut, cw, ch, INTRO_FACTOR, whole, palette, &colours);
    good = big != NULL && Put16(p->ox) && Put16(p->oy) && Put16(p->w) && Put16(p->h) && Put16(x0) && Put16(y0)
        && Put16(cw) && Put16(ch) && NxRom_Write(palette, sizeof(palette))
        && NxRom_Write(big, (size_t)cw * INTRO_FACTOR * ch * INTRO_FACTOR);
    free(cut);
    free(big);
    return good;
}

/* tools/intro_pack's FORMAT. */
static bool8 WriteIntro(void)
{
    static int pictureOf[ARRAY_COUNT(kRomIntroNames)], used[ARRAY_COUNT(kRomIntroNames)];
    int usedCount = 0, nameCount = 0;
    bool8 good;

    for (unsigned n = 0; n < ARRAY_COUNT(kRomIntroNames); n++)
    {
        int i = 0, u = 0, pixels;

        while (i < sPictureCount && (sPictures[i].key != kRomIntroNames[n].key || sPictures[i].pixels == NULL))
            i++;
        pictureOf[n] = -1;
        if (i == sPictureCount)
        {
            NxLog_Write(NX_LOG_ERROR, "rom: the intro's picture %s (%08x) was not seen", kRomIntroNames[n].name,
                        (unsigned)kRomIntroNames[n].key);
            return FALSE;
        }
        pixels = sPictures[i].w * sPictures[i].h;
        while (u < pixels && (sPictures[i].pixels[u] & 0x8000))
            u++;
        if (u == pixels) /* shows nothing: the port draws its own */
            continue;
        for (u = 0; u < usedCount && used[u] != i; u++)
            ;
        if (u == usedCount)
            used[usedCount++] = i;
        pictureOf[n] = u;
        nameCount++;
    }
    good = NxRom_Begin("intro.pack") && NxRom_Write("IPK1", 4) && Put32(INTRO_FACTOR) && Put32(usedCount)
        && Put32(nameCount);
    for (unsigned n = 0; good && n < ARRAY_COUNT(kRomIntroNames); n++)
        if (pictureOf[n] >= 0)
            good = NxRom_Write(kRomIntroNames[n].name, 24) && Put32(pictureOf[n]);
    for (int u = 0; good && u < usedCount; u++)
        good = WritePicture(&sPictures[used[u]]);
    return good && NxRom_End();
}

static bool8 RecordIntro(void (*play)(void))
{
    bool8 good = FALSE;

    sPictures = calloc(MAX_PICTURES, sizeof(Picture));
    sImage = malloc(512 * 512 * 2);
    sPictureCount = 0, sNoMemory = sIntroSeen = FALSE;
    if (sPictures != NULL && sImage != NULL)
    {
        sRecordingIntro = TRUE;
        NxPlatform_RecordPart(0, .6f);
        NxPlatform_RecordStart("", INTRO_LAST, 1920, 1080, NULL);
        play();
        NxPlatform_RecordStop();
        sRecordingIntro = FALSE;
        good = gMain.mainState == STATE_TITLE && !sNoMemory && WriteIntro();
    }
    for (int i = 0; i < sPictureCount; i++)
        free(sPictures[i].pixels);
    free(sPictures);
    free(sImage);
    return good;
}

/* ── The boards' pictures ─────────────────────────────────────────────── */

enum
{
    SCREEN_W = 1920,
    SCREEN_H = 1080,
    BOARD_X = 580, /* the part of the screen the board is in */
    BOARD_W = 760,
    BOARD_FRAME = 2300, /* it has settled */
    CLASSIC_W = 256,    /* the original's table, its pixels enlarged */
    CLASSIC_H = 448,
    CLASSIC_FACTOR = 3,
};

/* START at the title, the field select, (the other board,) A, A for normal
 * speed: the same as scripts/menu_boards.sh. */
#define TO_BOARD(MOVE) \
    "1420 START\n1421 -\n1600 START\n1601 -\n" MOVE "1800 A\n1801 -\n1900 A\n1901 -\n"

static int Shrunk(int size)
{
    return size > 1 ? size / 2 : 1;
}

/* One row or column of a picture (from and to are STEP bytes apart) to its
 * next mipmap's size: Pillow's BOX filter in fixed point, so that the levels
 * are what scripts/menu_pack.py makes. */
static void ShrinkLine(const u8 *from, int size, int fromStep, u8 *to, int toSize, int toStep)
{
    const double scale = (double)size / toSize;

    for (int i = 0; i < toSize; i++)
    {
        double centre = (i + .5) * scale;
        int first = max((int)(centre - .5 * scale + .5), 0), last = min((int)(centre + .5 * scale + .5), size);
        int weights[4], count = 0;
        double sum = 0;

        for (int x = first; x < last; x++)
        {
            double at = (x - centre + .5) / scale;

            sum += at > -.5 && at <= .5;
        }
        for (int x = first; x < last && count < 4; x++)
        {
            double at = (x - centre + .5) / scale;

            weights[count++] = at > -.5 && at <= .5 ? (int)(.5 + 1 / sum * (1 << 22)) : 0;
        }
        for (int c = 0; c < 4; c++)
        {
            int total = 1 << 21;

            for (int k = 0; k < count; k++)
                total += from[(first + k) * fromStep + c] * weights[k];
            to[i * toStep + c] = min(total >> 22, 255);
        }
    }
}

static bool8 Shrink(u8 **pixels, int w, int h)
{
    int toW = Shrunk(w), toH = Shrunk(h);
    u8 *across = malloc((size_t)toW * h * 4), *both = malloc((size_t)toW * toH * 4);
    bool8 good = across != NULL && both != NULL;

    if (good)
    {
        for (int y = 0; y < h; y++)
            ShrinkLine(*pixels + y * w * 4, w, 4, across + y * toW * 4, toW, 4);
        for (int x = 0; x < toW; x++)
            ShrinkLine(across + x * 4, h, toW * 4, both + x * 4, toH, toW * 4);
        free(*pixels);
        *pixels = both, both = NULL;
    }
    free(across);
    free(both);
    return good;
}

/* scripts/menu_pack.py's format: the name, the size, where it goes, and the
 * picture at every size down to a pixel. It frees the pixels. */
static bool8 WriteBoard(const char *name, u8 *pixels, const int width, const int height)
{
    char padded[32] = {0};
    int w = width, h = height, levels = 1;
    bool8 good = pixels != NULL;

    while (good && (w > 1 || h > 1))
        w = Shrunk(w), h = Shrunk(h), levels++;
    strcpy(padded, name);
    good = good && NxRom_Write(padded, sizeof(padded)) && Put32(width) && Put32(height) && Put32(0) && Put32(0)
        && Put32(levels);
    w = width, h = height;
    for (int i = 0; good && i < w * h; i++)
        pixels[i * 4 + 3] = 255;
    for (int level = 0; good && level < levels; level++)
    {
        if (level > 0)
        {
            good = Shrink(&pixels, w, h);
            w = Shrunk(w), h = Shrunk(h);
        }
        good = good && NxRom_Write(pixels, (size_t)w * h * 4);
    }
    free(pixels);
    return good;
}

/* The board in the screen, whose rows go upwards. */
static u8 *NewBoard(const u32 *screen)
{
    u32 *pixels = malloc((size_t)BOARD_W * SCREEN_H * 4);

    for (int y = 0; pixels != NULL && y < SCREEN_H; y++)
        memcpy(pixels + y * BOARD_W, screen + (SCREEN_H - 1 - y) * SCREEN_W + BOARD_X, (size_t)BOARD_W * 4);
    return (u8 *)pixels;
}

static u8 *ClassicBoard(const u32 *table)
{
    const int w = CLASSIC_W * CLASSIC_FACTOR, h = CLASSIC_H * CLASSIC_FACTOR;
    u32 *pixels = malloc((size_t)w * h * 4);

    for (int i = 0; pixels != NULL && i < w * h; i++)
        pixels[i] = table[i / w / CLASSIC_FACTOR * CLASSIC_W + i % w / CLASSIC_FACTOR];
    return (u8 *)pixels;
}

static bool8 RecordBoards(void (*play)(void), const u8 *game)
{
    static const struct
    {
        const char *name, *script;
        u8 field;
        bool8 classic;
        u8 gb; // GB_TABLE_...
    } kBoards[] = {
        // (The Game Boy's, which need nothing of their ROM to be drawn: Ruby's game on their tables. They
        // do need their Pokémon: without them they are left out, and all are made again once they come.)
        {"board_red", TO_BOARD(""), FIELD_RUBY, FALSE, 1},
        {"board_blue", TO_BOARD(""), FIELD_RUBY, FALSE, 2},
        {"board_ruby", TO_BOARD(""), FIELD_RUBY, FALSE, 0},
        {"board_sapphire", TO_BOARD("1750 RIGHT\n1751 -\n"), FIELD_SAPPHIRE, FALSE, 0},
        {"classic_ruby", TO_BOARD(""), FIELD_RUBY, TRUE, 0},
        {"classic_sapphire", TO_BOARD("1750 RIGHT\n1751 -\n"), FIELD_SAPPHIRE, TRUE, 0},
    };
    u32 *screen = malloc((size_t)SCREEN_W * SCREEN_H * 4);
    uint8_t *room = NULL;
    size_t roomSize = 0;
    u32 count = 0;
    bool8 good;

    for (unsigned i = 0; i < ARRAY_COUNT(kBoards); i++)
        count += !kBoards[i].gb || NxModels_HasGameBoy();
    good = screen != NULL && NxRom_Begin("boards.pack") && NxRom_Write("FMP1", 4) && Put32(count);

    for (unsigned i = 0; good && i < ARRAY_COUNT(kBoards); i++)
    {
        if (kBoards[i].gb && !NxModels_HasGameBoy())
            continue;
        RestoreGame(game);
        NxPlatform_RecordPart(.6f + .4f * i / ARRAY_COUNT(kBoards), .6f + .4f * (i + 1) / ARRAY_COUNT(kBoards));
        NxPlatform_RecordStart(kBoards[i].script, BOARD_FRAME, SCREEN_W, SCREEN_H,
                               kBoards[i].classic ? NULL : screen);
        gNxSettings.classic = kBoards[i].classic;
        NxBoard_ShowGb(kBoards[i].gb);
        play();
        NxBoard_ShowGb(0);
        good = NxPlatform_RecordStop() && gMain.mainState == STATE_GAME_MAIN && gMain.selectedField == kBoards[i].field;
        if (good && i == 2) /* Ruby's: the collection's rooms (nx_room.h) */
            good = (room = NxPlatform_RecordedRoom(&roomSize)) != NULL;
        if (good && !kBoards[i].classic)
            good = WriteBoard(kBoards[i].name, NewBoard(screen), BOARD_W, SCREEN_H);
        else if (good)
            good = NxBoard_ClassicTable(screen)
                && WriteBoard(kBoards[i].name, ClassicBoard(screen), CLASSIC_W * CLASSIC_FACTOR, CLASSIC_H * CLASSIC_FACTOR);
    }
    free(screen);
    good = good && NxRom_End() && NxRom_Add("room.pack", room, roomSize);
    free(room);
    return good;
}

/* Whether game.pack has its pictures now (no: the player left). */
bool8 NxRomRecord_Run(void (*play)(void))
{
    u8 *game = SaveGame();
    bool8 done = FALSE;

    while (!done && !NxPlatform_RecordQuit())
    {
        uint64_t start = NxPlatform_Micros();
        bool8 good;

        if (game == NULL)
            game = SaveGame();
        good = NxRom_AddPictures() && game != NULL;

        if (good)
        {
            gNxFrontendOriginal = TRUE;
            RestoreGame(game);
            good = RecordIntro(play) && RecordBoards(play, game);
            RestoreGame(game);
            gNxFrontendOriginal = FALSE;
        }
        if (NxPlatform_RecordQuit())
            break;
        done = good && NxRom_Finish();
        if (done)
            NxLog_Write(NX_LOG_INFO, "rom: pictures recorded in %.1f s", (NxPlatform_Micros() - start) / 1e6);
        else
        {
            NxRom_DropPictures();
            if (!NxPlatform_RecordProblem())
                break;
        }
    }
    NxPlatform_RecordsEnd();
    free(game);
    return done;
}
