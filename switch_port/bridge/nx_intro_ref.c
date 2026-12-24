/*
 * Development tool for the remastered intro (src/fe_intro.c): with
 * PINBALL_INTRO_REF=DIR set (Linux build), the original intro's state is
 * recorded while it runs, as references to draw the vector art from and to
 * check the new timeline against:
 *
 *   DIR/introref.txt   one line per frame of STATE_INTRO: the scene step,
 *                      the frame counter, each BG's scroll and the sprite
 *                      groups drawn (set index, base position, first
 *                      piece, priority and modes)
 *   DIR/bg_*.ppm       each BG layer's whole map as first seen (and again
 *                      whenever its palette gets brighter), magenta where
 *                      transparent
 *   DIR/obj_*.ppm      each sprite set as composed from its OAM pieces,
 *                      with the base position at the offset in the log
 *
 * Nothing here runs otherwise; it only reads the game's state.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "global.h"
#include "main.h"

extern s8 gIntroSceneIndex;
extern s16 gIntroFrameCounter;

s16 __real_LoadSpriteSets(const struct SpriteSet *const *spriteSets, u16 numSpriteSets, struct SpriteGroup *spriteGroups);

/* The sprite groups the last LoadSpriteSets of the frame made active. */
#define MAX_GROUPS 64
static struct
{
    const struct SpriteSet *const *table;
    struct SpriteGroup *groups;
    u16 index[MAX_GROUPS];
    u16 count;
} sLoaded;

static const char *sDir;
static int sInit;

static const char *Dir(void)
{
    if (!sInit)
    {
        sInit = 1;
        sDir = getenv("PINBALL_INTRO_REF");
    }
    return sDir;
}

#ifdef ROM_IMPORT
void NxRomRecord_SpriteSets(const struct SpriteSet *const *sets, u16 count, const struct SpriteGroup *groups);
#endif

s16 __wrap_LoadSpriteSets(const struct SpriteSet *const *spriteSets, u16 numSpriteSets, struct SpriteGroup *spriteGroups)
{
#ifdef ROM_IMPORT
    NxRomRecord_SpriteSets(spriteSets, numSpriteSets, spriteGroups);
#endif
    if (Dir() != NULL)
    {
        sLoaded.table = spriteSets;
        sLoaded.groups = spriteGroups;
        sLoaded.count = 0;
        for (u16 i = 0; i < numSpriteSets && sLoaded.count < MAX_GROUPS; i++)
            if (spriteGroups[i].active)
                sLoaded.index[sLoaded.count++] = i;
    }
    return __real_LoadSpriteSets(spriteSets, numSpriteSets, spriteGroups);
}

static u32 Hash(const void *data, size_t size, u32 h)
{
    const u8 *p = data;
    for (size_t i = 0; i < size; i++)
        h = (h ^ p[i]) * 16777619u;
    return h;
}

static void WritePpm(const char *name, const u16 *pixels, int w, int h)
{
    char path[512];
    FILE *f;

    snprintf(path, sizeof(path), "%s/%s", sDir, name);
    if ((f = fopen(path, "wb")) == NULL)
        return;
    fprintf(f, "P6\n%d %d\n255\n", w, h);
    for (int i = 0; i < w * h; i++)
    {
        u16 c = pixels[i];
        u8 rgb[3] = {255, 0, 255};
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

/* Keys seen, with their palette's brightness when dumped. */
#define MAX_KEYS 1024
static u32 sKeys[MAX_KEYS], sBright[MAX_KEYS];
static int sKeyCount;

/* True when the image of key should be (re)written at this brightness. */
static int Want(u32 key, u32 bright)
{
    for (int i = 0; i < sKeyCount; i++)
        if (sKeys[i] == key)
        {
            if (bright <= sBright[i])
                return 0;
            sBright[i] = bright;
            return 1;
        }
    if (sKeyCount == MAX_KEYS)
        return 0;
    sKeys[sKeyCount] = key, sBright[sKeyCount++] = bright;
    return 1;
}

static u32 Brightness(const u16 *pal, int count)
{
    u32 sum = 0;
    for (int i = 0; i < count; i++)
        sum += (pal[i] & 31) + ((pal[i] >> 5) & 31) + ((pal[i] >> 10) & 31);
    return sum;
}

static u16 sImage[1024 * 1024];

static u16 BgPixel(u16 cnt, int x, int y, int mapW, int mapH)
{
    const u8 *chars = VRAM_ + ((cnt >> 2) & 3) * 0x4000;
    const u16 *screen = (const u16 *)(VRAM_ + ((cnt >> 8) & 31) * 0x800);
    const u16 *pal = (const u16 *)PLTT;
    int tx = x >> 3, ty = y >> 3, block = 0, entry, tile, px = x & 7, py = y & 7, index;

    (void)mapH;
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
        return index ? pal[index] & 0x7FFF : 0x8000;
    }
    index = chars[tile * 32 + py * 4 + px / 2];
    index = px & 1 ? index >> 4 : index & 15;
    return index ? pal[(entry >> 12) * 16 + index] & 0x7FFF : 0x8000;
}

static void RecordBg(FILE *log, int bg, u32 frame)
{
    static const int kW[4] = {256, 512, 256, 512}, kH[4] = {256, 256, 512, 512};
    u16 cnt = (&REG_BG0CNT)[bg];
    int size = cnt >> 14, w = kW[size], h = kH[size];
    const u8 *chars = VRAM_ + ((cnt >> 2) & 3) * 0x4000;
    const u8 *screen = VRAM_ + ((cnt >> 8) & 31) * 0x800;
    u32 key, bright = Brightness((const u16 *)PLTT, 256);
    char name[64];

    key = Hash(screen, (size_t)(w / 8) * (h / 8) * 2, 2166136261u);
    key = Hash(chars, 0x8000 < VRAM_SIZE - (size_t)(chars - VRAM_) ? 0x8000 : 0x4000, key);
    key = Hash(&cnt, 2, key);
    u16 palettes = 0; /* the palettes the map's tiles use */
    for (int i = 0; i < (w / 8) * (h / 8); i++)
        palettes |= 1 << (((const u16 *)screen)[i] >> 12);
    fprintf(log, " bg%d=%d,%d,%d,%08x,%04x", bg, cnt & 3, gMain.bgOffsets[bg].xOffset, gMain.bgOffsets[bg].yOffset, key,
            palettes);
    if (!Want(key, bright))
        return;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            sImage[y * w + x] = BgPixel(cnt, x, y, w, h);
    snprintf(name, sizeof(name), "bg_%08x.ppm", key);
    WritePpm(name, sImage, w, h);
    (void)frame;
}

static const u8 kObjW[3][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}};
static const u8 kObjH[3][4] = {{8, 16, 32, 64}, {8, 8, 16, 32}, {16, 32, 32, 64}};

static void RecordGroup(FILE *log, u16 setIndex)
{
    struct SpriteGroup *group = &sLoaded.groups[setIndex];
    const struct SpriteSet *set = sLoaded.table[setIndex];
    const u16 *pal = (const u16 *)(PLTT + 0x200);
    int minX = 1 << 20, minY = 1 << 20, maxX = -(1 << 20), maxY = -(1 << 20), w, h;
    u32 key = Hash(&set, sizeof(set), 2166136261u), bright = Brightness(pal, 256);
    char name[64];
    const struct OamData *first = &gOamBuffer[group->oam[0].oamId];

    for (int j = 0; j < set->count; j++)
    {
        const struct OamData *o = &gOamBuffer[group->oam[j].oamId];
        int ox = (s16)(group->oam[j].xOffset << 7) >> 7, oy = (s8)group->oam[j].yOffset;
        int ow = kObjW[o->shape][o->size], oh = kObjH[o->shape][o->size];
        if (ox < minX) minX = ox;
        if (oy < minY) minY = oy;
        if (ox + ow > maxX) maxX = ox + ow;
        if (oy + oh > maxY) maxY = oy + oh;
    }
    w = maxX - minX, h = maxY - minY;
    if (set->count == 0 || w <= 0 || h <= 0 || w * h > (int)(sizeof(sImage) / 2))
        return;
    /* x, y of the first piece on screen against its offset: the base the
     * game placed the group at (scaled groups place pieces by their own
     * tables, so the log also has the first piece's modes). */
    fprintf(log, " obj%u=%d,%d,%d,%d,%d,%d,%d,%08x", setIndex, group->baseX, group->baseY, minX, minY, first->priority,
            first->objMode, first->affineMode, 0u);
    for (int i = 0; i < w * h; i++)
        sImage[i] = 0x8000;
    for (int j = 0; j < set->count; j++)
    {
        const struct OamData *o = &gOamBuffer[group->oam[j].oamId];
        int ox = ((s16)(group->oam[j].xOffset << 7) >> 7) - minX, oy = (s8)group->oam[j].yOffset - minY;
        int ow = kObjW[o->shape][o->size], oh = kObjH[o->shape][o->size];
        {
            u16 attrs[6] = {o->shape, o->size, o->tileNum, o->paletteNum, o->bpp,
                            (u16)(o->affineMode ? 0 : o->hFlip | o->vFlip << 1)};
            key = Hash(attrs, sizeof(attrs), key);
        }
        for (int y = 0; y < oh; y++)
            for (int x = 0; x < ow; x++)
            {
                int sx = o->hFlip && !o->affineMode ? ow - 1 - x : x, sy = o->vFlip && !o->affineMode ? oh - 1 - y : y;
                int t, index, stride = REG_DISPCNT & DISPCNT_OBJ_1D_MAP ? (ow >> 3) << o->bpp : 32;
                if (o->bpp)
                {
                    t = o->tileNum + (sy >> 3) * stride + (sx >> 3) * 2;
                    index = VRAM_[0x10000 + t * 32 + (sy & 7) * 8 + (sx & 7)];
                    if (index)
                        sImage[(oy + y) * w + ox + x] = pal[index] & 0x7FFF;
                }
                else
                {
                    t = o->tileNum + (sy >> 3) * stride + (sx >> 3);
                    index = VRAM_[0x10000 + t * 32 + (sy & 7) * 4 + (sx & 7) / 2];
                    index = sx & 1 ? index >> 4 : index & 15;
                    if (index)
                        sImage[(oy + y) * w + ox + x] = pal[o->paletteNum * 16 + index] & 0x7FFF;
                }
            }
    }
    key = Hash(VRAM_ + 0x10000, 0x8000, key);
    fprintf(log, ",%08x", key);
    if (!Want(key, bright))
        return;
    snprintf(name, sizeof(name), "obj_%08x.ppm", key);
    WritePpm(name, sImage, w, h);
}

/* Called at each VBlankIntrWait: the frame the game has just computed. */
bool8 NxFrontend_IntroRemastered(void);

void NxIntroRef_Frame(void)
{
    static FILE *log;
    static u32 frame;
    char path[512];

    if (Dir() == NULL || NxFrontend_IntroRemastered()) /* the remaster reads it */
        return;
    if (gMain.mainState != STATE_INTRO)
    {
        sLoaded.count = 0;
        return;
    }
    if (log == NULL)
    {
        snprintf(path, sizeof(path), "%s/introref.txt", sDir);
        if ((log = fopen(path, "w")) == NULL)
            return;
    }
    fprintf(log, "f=%u sub=%d scene=%d fc=%d dispcnt=%04x bldcnt=%04x bldalpha=%04x bldy=%d", frame, gMain.subState,
            gIntroSceneIndex, gIntroFrameCounter, REG_DISPCNT, REG_BLDCNT, REG_BLDALPHA, REG_BLDY);
    fprintf(log, " bd=%04x", ((const u16 *)PLTT)[0]); /* the backdrop */
    for (int bg = 0; bg < 4; bg++)
        if (REG_DISPCNT & (0x100 << bg) && !(REG_DISPCNT & 0x80))
            RecordBg(log, bg, frame);
    if (REG_DISPCNT & 0x1000)
        for (u16 i = 0; i < sLoaded.count; i++)
            RecordGroup(log, sLoaded.index[i]);
    fprintf(log, " pal=%08x\n", Hash(PLTT, PLTT_SIZE, 2166136261u));
    fflush(log);
    frame++;
}
