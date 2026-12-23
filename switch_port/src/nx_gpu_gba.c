/*
 * GBA graphics decoded on the GPU for the 3D table: the board's playfield
 * layer whole (its 64 tile rows, streamed or not), the GBA screen's overlay
 * (the HUD layer with its per-line scroll and the screen-space sprites) and
 * the actors' sprites into the atlas. The same rules as the CPU decoder in
 * nx_gba_layers.c, which stays as the reference these are checked against
 * (PINBALL_CHECK_GPU=1 on Linux).
 *
 * Per frame only the changed 8-row blocks of GBA VRAM/rows and palettes are
 * uploaded, and per-tile 64-bit hashes are maintained incrementally so map and
 * sprite change detection avoids re-hashing unchanged tile bytes.
 */
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "nx_gfx.h"
#include "nx_platform.h"
#include "nx_table.h"

#define VRAM_SIZE 0x18000
#define MAX_INSTANCES 512

/* Shaders: shaders/gba_*.  */
typedef struct
{
    int16_t x, y;
    uint16_t attr0, attr1, attr2, pad;
} Instance;

static NxGfxTexture *sVramTex, *sRowsTex, *sPlainTex, *sPaletteTex, *sOverlayDepth;
static const NxGfxLayout kSpriteLayout = {
    2, {{0, 4, NXG_ATTR_SINT16, 0, 0}, {1, 1, NXG_ATTR_UINT16, 0, offsetof(Instance, attr2)}}, {sizeof(Instance), 0},
    {true, false}};
static Instance sInstances[MAX_INSTANCES];
static unsigned sInstanceCount;
static int sRowMask[2], sPlainMask[2];
static const NxBoardFrame *sFrame;
static uint8_t sRows[64 * 0x400], sPlain[64 * 0x400];
static const uint8_t *sPlainPtrSeen[64];

/* What the last frame was drawn from, to tell what changed. */
static uint8_t sVramSeen[VRAM_SIZE];
static uint64_t sBgTileHash[2048];      /* 64 KiB BG VRAM: 2048 x 32-byte tiles */
static uint64_t sObjTileHash[1024];     /* 32 KiB OBJ VRAM: 1024 x 32-byte tiles */
static uint64_t sRowTileHash[64][32];   /* 64 streamed rows x 32 tiles */
static uint64_t sPlainTileHash[64][32]; /* 64 plain rows x 32 tiles */
static uint16_t sPaletteSeen[512];      /* BG, then the table's OBJ colours */
static uint64_t sBgPaletteHash, sObjPaletteHash;
static unsigned sStreamedSeen;
static uint16_t sControlSeen[4];
static unsigned sBgGeneration;    /* bumped when BG memory or its palette changed */
static unsigned sPlainGeneration; /* bumped when plainRows, BG3 map/ctrl or BG palette changed */
static bool sSeen, sBgChanged, sObjChanged, sBgPaletteChanged, sObjPaletteChanged;
static bool sFullOverlay;

typedef struct
{
    bool drawn;
    const NxGfxTexture *texture;
    unsigned generation;
    uint64_t hash;
} TargetSeen;
static TargetSeen sBoardSeen[2], sPlainSeen, sSpritesSeen; /* BG3, then BG2 or BG1 */
static TargetSeen sBannerHudSeen, sBannerSprSeen, sBarHudSeen, sBarSprSeen;
static const NxGfxTexture *sCombinedOverlay;
static struct
{
    NxGfxTexture *texture;
    int width, height;
    bool mapping1d;
    int16_t affine[32][4];
} sSprites;

static inline uint64_t Mix64(uint64_t h, uint64_t v)
{
    h = (h ^ v) * 0x9E3779B97F4A7C15ull;
    return h ^ (h >> 29);
}

static uint64_t Hash(uint64_t h, const void *data, size_t size)
{
    const uint8_t *p = data;
    uint64_t w;

    for (; size >= 8; size -= 8, p += 8)
    {
        memcpy(&w, p, 8);
        h = Mix64(h, w);
    }
    if (size > 0)
    {
        w = 0;
        memcpy(&w, p, size);
        h = Mix64(h, w);
    }
    return h;
}

static inline uint64_t HashTile32(const uint8_t *p)
{
    uint64_t w0, w1, w2, w3;

    memcpy(&w0, p, 8);
    memcpy(&w1, p + 8, 8);
    memcpy(&w2, p + 16, 8);
    memcpy(&w3, p + 24, 8);
    return Mix64(Mix64(Mix64(Mix64(0x243F6A8885A308D3ull, w0), w1), w2), w3);
}

/* False when the target holds this hash's picture already. */
static bool TargetChanged(TargetSeen *seen, const NxGfxTexture *texture, uint64_t hash)
{
    if (seen->drawn && seen->texture == texture && seen->hash == hash)
        return false;
    seen->drawn = true;
    seen->texture = texture;
    seen->hash = hash;
    return true;
}

void NxGpuGba_SetFullOverlay(bool full)
{
    if (sFullOverlay != full)
    {
        sFullOverlay = full;
        sCombinedOverlay = NULL;
        sBannerHudSeen = sBannerSprSeen = (TargetSeen){0};
    }
}

bool NxGpuGba_Init(void)
{
    sCombinedOverlay = NULL;
    sBannerHudSeen = sBannerSprSeen = sBarHudSeen = sBarSprSeen = (TargetSeen){0};
    sBoardSeen[0] = sBoardSeen[1] = sPlainSeen = sSpritesSeen = (TargetSeen){0};
    sSeen = false;
    memset(sPlainPtrSeen, 0, sizeof(sPlainPtrSeen));
    sVramTex = NxGfx_CreateTexture(1024, VRAM_SIZE / 1024, NXG_R8UI, 1, 0, NXG_SAMPLE_NEAREST, 0);
    sRowsTex = NxGfx_CreateTexture(1024, 64, NXG_R8UI, 1, 0, NXG_SAMPLE_NEAREST, 0);
    sPlainTex = NxGfx_CreateTexture(1024, 64, NXG_R8UI, 1, 0, NXG_SAMPLE_NEAREST, 0);
    sPaletteTex = NxGfx_CreateTexture(256, 2, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, 0);
    sOverlayDepth = NxGfx_CreateTexture(240, 160, NXG_DEPTH24, 1, 0, NXG_SAMPLE_NEAREST, NXG_TEX_RENDER);
    return sVramTex && sRowsTex && sPlainTex && sPaletteTex && sOverlayDepth;
}

static inline uint32_t Rgba(uint16_t bgr555)
{
    uint32_t r = bgr555 & 31, g = (bgr555 >> 5) & 31, b = (bgr555 >> 10) & 31;

    r = (r << 3) | (r >> 2);
    g = (g << 3) | (g >> 2);
    b = (b << 3) | (b >> 2);
    return r | g << 8 | b << 16 | 0xFF000000u;
}

/* Diff a VRAM bank (rowStart..rowStart+rowCount, 1024 bytes/row), update
 * per-tile hashes only for modified 32-byte tiles, and upload only the changed
 * 8-row-aligned span (Ryujinx tiling requirement). */
static bool UploadVramBank(unsigned rowStart, unsigned rowCount, const uint8_t *src, uint8_t *seen,
                           uint64_t *tileHash, uint64_t *changedRowMask)
{
    int first = -1, last = -1;
    uint64_t mask = 0;

    for (unsigned r = 0; r < rowCount; r++)
    {
        const uint8_t *srow = src + r * 1024;
        uint8_t *drow = seen + r * 1024;

        if (sSeen && memcmp(drow, srow, 1024) == 0)
            continue;
        if (first < 0)
            first = (int)r;
        last = (int)r;
        mask |= 1ull << r;
        for (unsigned t = 0; t < 32; t++)
        {
            const uint8_t *st = srow + t * 32;
            uint8_t *dt = drow + t * 32;

            if (sSeen && memcmp(dt, st, 32) == 0)
                continue;
            memcpy(dt, st, 32);
            tileHash[r * 32 + t] = HashTile32(dt);
        }
    }
    if (changedRowMask != NULL)
        *changedRowMask = mask;
    if (first < 0)
        return false;
    first &= ~7;
    last |= 7;
    if ((unsigned)last >= rowCount)
        last = (int)rowCount - 1;
    NxGfx_Upload(sVramTex, 0, 0, (int)rowStart + first, 1024, last - first + 1, seen + (unsigned)first * 1024, 0);
    return true;
}

/* Board rows (1 KiB each, NULL: none) packed one per texture row, those
 * that changed; their set goes to mask. True when anything did. */
static bool UploadRows(NxGfxTexture *texture, uint8_t *seen, uint64_t tileHash[64][32], int seenMask[2],
                       const uint8_t *const rows[64])
{
    int mask[2] = {0, 0};
    int first = -1, last = -1;
    bool changed;

    for (unsigned r = 0; r < 64; r++)
        if (rows[r] != NULL)
        {
            mask[r >> 5] |= 1 << (r & 31);
            if (sSeen && memcmp(seen + r * 0x400, rows[r], 0x400) == 0)
                continue;
            memcpy(seen + r * 0x400, rows[r], 0x400);
            for (unsigned t = 0; t < 32; t++)
                tileHash[r][t] = HashTile32(seen + r * 0x400 + t * 32);
            if (first < 0)
                first = (int)r;
            last = (int)r;
        }
    changed = first >= 0 || mask[0] != seenMask[0] || mask[1] != seenMask[1];
    seenMask[0] = mask[0], seenMask[1] = mask[1];
    if (first >= 0)
    {
        /* Whole blocks of 8 rows (GPU images are tiled by them): Ryujinx
         * left rows of a copy starting inside one stale. */
        first &= ~7, last |= 7;
        NxGfx_Upload(texture, 0, 0, first, 1024, last - first + 1, seen + (unsigned)first * 0x400, 0);
    }
    return changed;
}

void NxGpuGba_Upload(const NxBoardFrame *frame)
{
    uint32_t palette[512];
    bool rowsChanged = false, plainChanged = false;
    uint64_t bgRowMask = 0;

    sFrame = frame;
    sBgPaletteChanged = !sSeen || memcmp(sPaletteSeen, frame->palette, 256 * sizeof(uint16_t)) != 0;
    sObjPaletteChanged = !sSeen || memcmp(sPaletteSeen + 256, frame->objPalette, 256 * sizeof(uint16_t)) != 0;
    if (sBgPaletteChanged || sObjPaletteChanged)
    {
        if (sBgPaletteChanged)
        {
            memcpy(sPaletteSeen, frame->palette, 256 * sizeof(uint16_t));
            sBgPaletteHash = Hash(0x1111u, sPaletteSeen, 256 * sizeof(uint16_t));
        }
        if (sObjPaletteChanged)
        {
            memcpy(sPaletteSeen + 256, frame->objPalette, 256 * sizeof(uint16_t));
            sObjPaletteHash = Hash(0x2222u, sPaletteSeen + 256, 256 * sizeof(uint16_t));
        }
        for (unsigned i = 0; i < 512; i++)
            palette[i] = Rgba(sPaletteSeen[i]);
        NxGfx_Upload(sPaletteTex, 0, 0, 0, 256, 2, palette, 0);
    }
    sBgChanged = UploadVramBank(0, 64, frame->vram, sVramSeen, sBgTileHash, &bgRowMask);
    sObjChanged = UploadVramBank(64, 32, frame->vram + 0x10000, sVramSeen + 0x10000, sObjTileHash, NULL);

    /* Streamed rows outside VRAM. */
    rowsChanged = UploadRows(sRowsTex, sRows, sRowTileHash, sRowMask, frame->rowTiles);

    /* plainRows only changes when entering a board or when pointers change. */
    bool checkPlain = !sSeen || frame->entered
                      || memcmp(sPlainPtrSeen, frame->plainRows, sizeof(sPlainPtrSeen)) != 0;
    if (checkPlain)
    {
        memcpy(sPlainPtrSeen, frame->plainRows, sizeof(sPlainPtrSeen));
        plainChanged = UploadRows(sPlainTex, sPlain, sPlainTileHash, sPlainMask, frame->plainRows);
    }

    bool streamedChanged = frame->streamedTiles != sStreamedSeen;
    sStreamedSeen = frame->streamedTiles;
    bool bg3CtrlChanged = !sSeen || frame->bgControl[3] != sControlSeen[3];
    bool ctrlChanged = !sSeen || memcmp(sControlSeen, frame->bgControl, sizeof(sControlSeen)) != 0;
    memcpy(sControlSeen, frame->bgControl, sizeof(sControlSeen));

    sBgChanged = sBgChanged || rowsChanged || plainChanged || streamedChanged || ctrlChanged;
    if (sBgChanged || sBgPaletteChanged)
        sBgGeneration++;
    /* Plain BG3 only depends on plainRows, BG3 control/map/non-streamed chars,
     * streamedTiles and BG palette (not rowTiles or other BG layers). */
    if (plainChanged || sBgPaletteChanged || streamedChanged || bg3CtrlChanged || bgRowMask != 0)
        sPlainGeneration++;
    sSeen = true;
}

/* A text background's map as the shaders resolve it, using incremental per-tile
 * hashes instead of re-hashing every 32/64-byte tile from VRAM. */
static uint64_t MapHashRows(uint64_t h, unsigned bg, unsigned columns, unsigned rows, unsigned streamed,
                            const uint8_t *const rowTiles[64], const uint64_t rowTileHash[64][32], uint64_t rowMask)
{
    const NxBoardFrame *frame = sFrame;
    uint16_t control = frame->bgControl[bg & 3];
    unsigned size = control >> 14, map = ((control >> 8) & 31) * 0x800, chars = ((control >> 2) & 3) * 0x4000;
    bool bpp8 = (control & 128) != 0;
    unsigned charTileBase = chars >> 5;

    h = Mix64(h, control);
    for (unsigned ty = 0; ty < rows; ty++)
    {
        if (!(rowMask & (1ull << ty)))
            continue;
        unsigned rowBase = (ty & 31) * 64;
        unsigned blockY = (size == 2) ? ((ty >> 5) & 1) : (size == 3) ? (((ty >> 5) & 1) * 2) : 0;
        const bool hasStreamRow = (ty < 64 && rowTiles != NULL && rowTiles[ty] != NULL);

        for (unsigned tx = 0; tx < columns; tx++)
        {
            unsigned block = (size == 1 || size == 3) ? (blockY + ((tx >> 5) & 1)) : blockY;
            unsigned a = map + block * 0x800 + rowBase + (tx & 31) * 2;
            unsigned entry = frame->vram[a] | (unsigned)frame->vram[a + 1] << 8;
            unsigned tile = entry & 1023;

            h = Mix64(h, entry);
            if (tile < streamed && hasStreamRow)
                h = Mix64(h, rowTileHash[ty][tile & 31]);
            else if (!bpp8)
            {
                unsigned idx = charTileBase + tile;
                if (idx < 2048)
                    h = Mix64(h, sBgTileHash[idx]);
            }
            else
            {
                unsigned idx = charTileBase + tile * 2;
                if (idx + 1 < 2048)
                    h = Mix64(Mix64(h, sBgTileHash[idx]), sBgTileHash[idx + 1]);
            }
        }
    }
    return h;
}

/* The tiles a sprite shows, using cached per-tile OBJ hashes. */
static uint64_t SpriteHash(uint64_t h, uint16_t attr0, uint16_t attr1, uint16_t attr2, bool mapping1d)
{
    static const uint8_t sizes[3][4][2] = {
        {{8, 8}, {16, 16}, {32, 32}, {64, 64}},
        {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
        {{8, 16}, {8, 32}, {16, 32}, {32, 64}},
    };
    unsigned shape = attr0 >> 14;
    bool bpp8 = (attr0 & 0x2000) != 0;
    unsigned step = bpp8 ? 2 : 1;

    if (shape == 3)
        return h;
    unsigned w = sizes[shape][attr1 >> 14][0] >> 3, rows = sizes[shape][attr1 >> 14][1] >> 3;
    unsigned rowTiles = mapping1d ? w * step : 32;
    unsigned base = attr2 & 1023;
    for (unsigned ty = 0; ty < rows; ty++)
        for (unsigned tx = 0; tx < w; tx++)
        {
            unsigned tile = (base + ty * rowTiles + tx * step) & 1023;
            if (!bpp8)
                h = Mix64(h, sObjTileHash[tile]);
            else if (tile + 1 < 1024)
                h = Mix64(Mix64(h, sObjTileHash[tile]), sObjTileHash[tile + 1]);
        }
    return h;
}

static void BindInputs(void)
{
    NxGfx_BindTexture(0, sVramTex);
    NxGfx_BindTexture(1, sPaletteTex);
    NxGfx_BindTexture(2, sRowsTex);
}

bool NxGpuGba_BoardLayer(unsigned bg, NxGfxTexture *texture)
{
    static unsigned secondary;
    TargetSeen *seen = &sBoardSeen[bg == 3 ? 0 : 1];
    if (bg != 3 && secondary != bg)
    {
        secondary = bg;
        seen->drawn = false;
    }
    uint16_t control = sFrame->bgControl[bg & 3];

    /* Its hash holds as long as BG memory and its palette do. */
    if (seen->drawn && seen->texture == texture && seen->generation == sBgGeneration)
        return false;
    seen->generation = sBgGeneration;
    if (!TargetChanged(seen, texture,
                       MapHashRows(Mix64(bg, sBgPaletteHash), bg, 32, 64, bg == 3 ? sFrame->streamedTiles : 0,
                                   sFrame->rowTiles, sRowTileHash, ~0ull)))
        return false;
    struct
    {
        int rowMask[2], control, streamed, opaque, pad[3];
    } block = {{sRowMask[0], sRowMask[1]}, control, bg == 3 ? (int)sFrame->streamedTiles : 0, bg == 3, {0}};
    NxGfxState state = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_OFF);

    NxGfx_SetTarget(texture, NULL);
    NxGfx_Discard(true, false); /* drawn whole */
    NxGfx_SetProgram(NXG_PROG_GBA_BOARD);
    NxGfx_SetState(&state);
    BindInputs();
    NxGfx_SetUniforms(&block, sizeof(block));
    NxGfx_DrawQuad();
    return true;
}

bool NxGpuGba_BoardPlain(NxGfxTexture *texture)
{
    TargetSeen *seen = &sPlainSeen;
    uint16_t control = sFrame->bgControl[3];

    if (seen->drawn && seen->texture == texture && seen->generation == sPlainGeneration)
        return false;
    seen->generation = sPlainGeneration;
    if (!TargetChanged(seen, texture,
                       MapHashRows(Mix64(3, sBgPaletteHash), 3, 32, 64, sFrame->streamedTiles, sFrame->plainRows,
                                   sPlainTileHash, ~0ull)))
        return false;
    struct
    {
        int rowMask[2], control, streamed, opaque, pad[3];
    } block = {{sPlainMask[0], sPlainMask[1]}, control, (int)sFrame->streamedTiles, 1, {0}};
    NxGfxState state = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_OFF);

    NxGfx_SetTarget(texture, NULL);
    NxGfx_Discard(true, false); /* drawn whole */
    NxGfx_SetProgram(NXG_PROG_GBA_BOARD);
    NxGfx_SetState(&state);
    BindInputs();
    NxGfx_BindTexture(2, sPlainTex);
    NxGfx_SetUniforms(&block, sizeof(block));
    NxGfx_DrawQuad();
    return true;
}

/* The sprite program's uniform block (shaders/gba_sprite_block.glsl). */
typedef struct
{
    int affine[32][4];
    float target[2];
    int mapping1d, depth;
} SpriteBlock;

static void DrawInstances(void)
{
    NxGfxData stream;

    if (sInstanceCount == 0)
        return;
    stream = NxGfx_Transient(sInstances, sInstanceCount * sizeof(Instance), NULL);
    NxGfx_Draw(&kSpriteLayout, &stream, NXG_TRIANGLE_STRIP, 0, 4, sInstanceCount);
    sInstanceCount = 0;
}

static void AddInstance(int x, int y, uint16_t attr0, uint16_t attr1, uint16_t attr2)
{
    Instance *i;

    if (sInstanceCount >= MAX_INSTANCES)
        return;
    i = &sInstances[sInstanceCount++];
    i->x = (int16_t)x, i->y = (int16_t)y;
    /* Without the screen position the game keeps in them (the shaders take
     * it from x, y): a sprite moving on the screen is the same sprite. */
    i->attr0 = attr0 & 0xFF00, i->attr1 = attr1 & 0xFE00, i->attr2 = attr2;
}

/* Hash BG0 only over the map rows actually visible in scanlines [y0, y1). */
static uint64_t HudHashRange(uint16_t dispControl, unsigned y0, unsigned y1)
{
    const NxBoardFrame *frame = sFrame;
    uint64_t h = Mix64(dispControl, sBgPaletteHash);

    if (dispControl & 0x100)
    {
        unsigned size = frame->bgControl[0] >> 14;
        unsigned cols = (size & 1) ? 64 : 32, rows = (size & 2) ? 64 : 32;
        unsigned rowBits = rows - 1;
        uint64_t rowMask = 0;

        h = Hash(h, &frame->bg0Scroll[y0][0], (y1 - y0) * sizeof(frame->bg0Scroll[0]));
        h = Hash(h, &frame->bg0Alpha[y0], (y1 - y0) * sizeof(frame->bg0Alpha[0]));
        h = Hash(h, &frame->bg0Fade[y0], (y1 - y0) * sizeof(frame->bg0Fade[0]));
        for (unsigned y = y0; y < y1; y++)
            rowMask |= 1ull << (((y + (unsigned)frame->bg0Scroll[y][1]) >> 3) & rowBits);
        h = MapHashRows(h, 0, cols, rows, 0, NULL, NULL, rowMask);
    }
    return h;
}

/* Hash screen sprites whose vertical extent overlaps [y0, y1). */
static uint64_t ScreenSpritesHashRange(uint16_t dispControl, int y0, int y1)
{
    static const uint8_t heights[3][4] = {
        {8, 16, 32, 64},
        {8, 8, 16, 32},
        {16, 32, 32, 64},
    };
    const NxBoardFrame *frame = sFrame;
    bool mapping1d = (dispControl & 0x40) != 0;
    uint64_t h = Mix64(dispControl, sObjPaletteHash);
    bool anyAffine = false;

    if (dispControl & 0x1000)
    {
        for (unsigned i = 0; i < 128; i++)
        {
            if (!frame->screenSprite[i])
                continue;
            uint16_t a0 = frame->oam[i * 4], a1 = frame->oam[i * 4 + 1], a2 = frame->oam[i * 4 + 2];
            unsigned shape = a0 >> 14;
            if (shape == 3)
                continue;
            int y = a0 & 0xFF;
            if (y >= 160)
                y -= 256;
            int sh = heights[shape][a1 >> 14];
            if ((a0 & 0x300) == 0x300)
                sh *= 2;
            if (y + sh <= y0 || y >= y1)
                continue;
            if (a0 & 0x100)
                anyAffine = true;
            h = Mix64(h, i | (uint64_t)a0 << 16 | (uint64_t)a1 << 32 | (uint64_t)a2 << 48);
            h = SpriteHash(h, a0, a1, a2, mapping1d);
        }
        if (anyAffine)
        {
            for (unsigned i = 0; i < 128; i++)
                h = Mix64(h, frame->oam[i * 4 + 3]);
        }
    }
    return h;
}

static void DrawOverlay(NxGfxTexture *texture, uint16_t dispControl)
{
    const NxBoardFrame *frame = sFrame;
    bool hasSprites = (dispControl & 0x1000) != 0;
    NxGfxState state = NXG_STATE(NXG_BLEND_NONE, hasSprites ? NXG_DEPTH_LEQUAL : NXG_DEPTH_OFF);

    NxGfx_SetTarget(texture, hasSprites ? sOverlayDepth : NULL);
    NxGfx_ClearColour(0, 0, 0, 0);
    if (hasSprites)
        NxGfx_ClearDepth(1);
    NxGfx_SetState(&state);
    BindInputs();
    if (dispControl & 0x100)
    {
        struct
        {
            int scroll[80][4];
            int alpha[40][4];
            int control, pad[3];
        } block;

        memset(&block, 0, sizeof(block));
        for (unsigned y = 0; y < 160; y++)
        {
            block.scroll[y / 2][(y & 1) * 2] = frame->bg0Scroll[y][0],
            block.scroll[y / 2][(y & 1) * 2 + 1] = frame->bg0Scroll[y][1];
            block.alpha[y / 4][y & 3] = frame->bg0Alpha[y] | (frame->bg0Fade[y] + 16) << 8;
        }
        block.control = frame->bgControl[0];
        NxGfx_SetProgram(NXG_PROG_GBA_OVERLAY);
        NxGfx_SetUniforms(&block, sizeof(block));
        NxGfx_DrawQuad();
    }
    if (hasSprites)
    {
        SpriteBlock block;

        for (unsigned m = 0; m < 32; m++)
            for (unsigned k = 0; k < 4; k++)
                block.affine[m][k] = (int16_t)frame->oam[(m * 4 + k) * 4 + 3];
        block.target[0] = 240, block.target[1] = 160;
        block.mapping1d = (frame->dispControl & 0x40) != 0;
        block.depth = 1;
        NxGfx_SetProgram(NXG_PROG_GBA_SPRITE);
        NxGfx_SetUniforms(&block, sizeof(block));
        /* Last to first: the earlier sprites end on top. */
        for (int i = 127; i >= 0; i--)
        {
            uint16_t a0 = frame->oam[i * 4], a1 = frame->oam[i * 4 + 1], a2 = frame->oam[i * 4 + 2];
            int x = a1 & 0x1FF, y = a0 & 0xFF;
            if (!frame->screenSprite[i])
                continue;
            if (x >= 240)
                x -= 512;
            if (y >= 160)
                y -= 256;
            AddInstance(x, y, a0, a1, a2);
        }
        DrawInstances();
        NxGfx_Discard(false, true); /* the next overlay clears it */
    }
}

/* The combined overlay is only sampled in rows 0..143 (banners); the separate
 * HUD and low-sprite overlays are only sampled in rows 144..159. Splitting the
 * checks keeps score ticks in rows 144..159 from triggering a combined redraw
 * and a 2-pass HQ Scale2x upscale. */
bool NxGpuGba_Overlays(NxGfxTexture *combined, NxGfxTexture *hud, NxGfxTexture *sprites)
{
    uint16_t control = sFrame->dispControl;
    uint16_t hudControl = control & ~0x1000, spriteControl = control & ~0x100;
    unsigned bannerEnd = sFullOverlay ? 160 : 144;
    bool bannerHudChanged = TargetChanged(&sBannerHudSeen, combined, HudHashRange(hudControl, 0, bannerEnd));
    bool bannerSprChanged = TargetChanged(&sBannerSprSeen, combined, ScreenSpritesHashRange(spriteControl, 0, (int)bannerEnd));
    bool barHudChanged = TargetChanged(&sBarHudSeen, hud, HudHashRange(hudControl, 144, 160));
    bool barSprChanged = TargetChanged(&sBarSprSeen, sprites, ScreenSpritesHashRange(spriteControl, 144, 160));
    bool changed = bannerHudChanged || bannerSprChanged || combined != sCombinedOverlay;

    if (changed)
    {
        DrawOverlay(combined, control);
        sCombinedOverlay = combined;
    }
    if (barHudChanged)
        DrawOverlay(hud, hudControl);
    if (barSprChanged)
        DrawOverlay(sprites, spriteControl);
    return changed;
}

void NxGpuGba_BeginSprites(NxGfxTexture *texture, int width, int height, const int16_t (*affine)[4])
{
    sSprites.texture = texture;
    sSprites.width = width, sSprites.height = height;
    sSprites.mapping1d = (sFrame->dispControl & 0x40) != 0;
    memcpy(sSprites.affine, affine, sizeof(sSprites.affine));
    sInstanceCount = 0;
}

void NxGpuGba_AddSprites(const NxTableSprite *sprites, unsigned count, int originX, int originY)
{
    /* Lower priorities first, and within one the earlier sprites on top. */
    for (int priority = 3; priority >= 0; priority--)
        for (int i = (int)count - 1; i >= 0; i--)
            if ((int)((sprites[i].attr2 >> 10) & 3) == priority)
                AddInstance(sprites[i].x - originX, sprites[i].y - originY, sprites[i].attr0, sprites[i].attr1,
                            sprites[i].attr2);
}

bool NxGpuGba_EndSprites(void)
{
    uint64_t h = Mix64(sSprites.mapping1d, sObjPaletteHash);

    h = Mix64(h, (uint64_t)sSprites.width << 32 | (unsigned)sSprites.height);
    h = Hash(h, sSprites.affine, sizeof(sSprites.affine));
    h = Hash(h, sInstances, sInstanceCount * sizeof(Instance));
    for (unsigned i = 0; i < sInstanceCount; i++)
        h = SpriteHash(h, sInstances[i].attr0, sInstances[i].attr1, sInstances[i].attr2, sSprites.mapping1d);
    if (!TargetChanged(&sSpritesSeen, sSprites.texture, h))
    {
        sInstanceCount = 0;
        return false;
    }
    SpriteBlock block;
    NxGfxState state = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_OFF);

    NxGfx_SetTarget(sSprites.texture, NULL);
    /* Whole-target clear (no scissor) avoids a tile-GPU DRAM load of the atlas. */
    NxGfx_ClearColour(0, 0, 0, 0);
    NxGfx_Viewport(0, 0, sSprites.width, sSprites.height);
    NxGfx_SetProgram(NXG_PROG_GBA_SPRITE);
    NxGfx_SetState(&state);
    BindInputs();
    for (unsigned m = 0; m < 32; m++)
        for (unsigned k = 0; k < 4; k++)
            block.affine[m][k] = sSprites.affine[m][k];
    block.target[0] = (float)sSprites.width, block.target[1] = (float)sSprites.height;
    block.mapping1d = sSprites.mapping1d;
    block.depth = 0;
    NxGfx_SetUniforms(&block, sizeof(block));
    DrawInstances();
    return true;
}

void NxGpuGba_ReadTarget(NxGfxTexture *texture, int width, int height, uint32_t *out)
{
    NxGfx_ReadPixels(texture, 0, 0, width, height, out);
}

void NxGpuGba_Shutdown(void)
{
    NxGfx_DestroyTexture(&sVramTex);
    NxGfx_DestroyTexture(&sRowsTex);
    NxGfx_DestroyTexture(&sPlainTex);
    NxGfx_DestroyTexture(&sPaletteTex);
    NxGfx_DestroyTexture(&sOverlayDepth);
}
