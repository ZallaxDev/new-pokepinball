/*
 * GBA graphics decoded on the GPU for the 3D table: the board's playfield
 * layer whole (its 64 tile rows, streamed or not), the GBA screen's overlay
 * (the HUD layer with its per-line scroll and the screen-space sprites) and
 * the actors' sprites into the atlas. The same rules as the CPU decoder in
 * nx_gba_layers.c, which stays as the reference these are checked against
 * (PINBALL_CHECK_GPU=1 on Linux).
 *
 * Per frame the GBA memory goes up once: VRAM (96 KiB as a 1024x96 byte
 * texture), the board rows kept outside VRAM (64 x 1 KiB) and the two
 * palettes. Each target is then one draw: a full-screen quad for a
 * background, instanced quads for sprites.
 *
 * The playfield also has a second picture, BoardPlain: the same layer drawn
 * from the board's own art instead of what the game has copied over it (the
 * lamps, which are tiles written over the art), so every lamp is off in it.
 * What the live layer has brighter than it is a lit lamp (nx_table.c).
 *
 * A target is drawn again only when what it is made from changed since it
 * was last drawn (the callers then skip what they derive from it: the
 * redrawn art is the costliest part of a frame on the Switch's GPU). VRAM
 * changes most frames for reasons a target may not see (the GBA camera
 * streams board rows through it as it scrolls, the ball's sprite turns), so
 * each target is compared by a hash of just what it reads: the tiles its
 * map cells or sprites resolve to, its palette, its registers.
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

/* What the last frame was drawn from, to tell what changed. */
static uint8_t sVramSeen[VRAM_SIZE];
static uint16_t sPaletteSeen[512]; /* BG, then the table's OBJ colours */
static unsigned sStreamedSeen;
static uint16_t sControlSeen[4];
static unsigned sBgGeneration; /* bumped when BG memory or its palette changed */
static bool sSeen, sBgChanged, sObjChanged, sBgPaletteChanged, sObjPaletteChanged;
typedef struct
{
    bool drawn;
    const NxGfxTexture *texture;
    unsigned generation;
    uint64_t hash;
} TargetSeen;
static TargetSeen sBoardSeen[2], sPlainSeen, sOverlaySeen[NX_OVERLAY_ALL], sSpritesSeen; /* BG3, then BG2 or BG1 */
static struct
{
    NxGfxTexture *texture;
    int width, height;
    bool mapping1d;
    int16_t affine[32][4];
} sSprites;

static uint64_t Hash(uint64_t h, const void *data, size_t size)
{
    const uint8_t *p = data;
    uint64_t w;

    for (; size >= 8; size -= 8, p += 8)
    {
        memcpy(&w, p, 8);
        h = (h ^ w) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 29;
    }
    if (size > 0)
    {
        w = 0;
        memcpy(&w, p, size);
        h = (h ^ w) * 0x9E3779B97F4A7C15ull;
        h ^= h >> 29;
    }
    return h;
}

static uint64_t HashInt(uint64_t h, uint64_t value)
{
    return Hash(h, &value, sizeof(value));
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

bool NxGpuGba_Init(void)
{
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

/* Board rows (1 KiB each, NULL: none) packed one per texture row, those
 * that changed; their set goes to mask. True when anything did. */
static bool UploadRows(NxGfxTexture *texture, uint8_t *seen, int seenMask[2], const uint8_t *const rows[64])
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
            if (first < 0)
                first = r;
            last = r;
        }
    changed = first >= 0 || mask[0] != seenMask[0] || mask[1] != seenMask[1];
    seenMask[0] = mask[0], seenMask[1] = mask[1];
    if (first >= 0)
    {
        /* Whole blocks of 8 rows (GPU images are tiled by them): Ryujinx
         * left rows of a copy starting inside one stale. */
        first &= ~7, last |= 7;
        NxGfx_Upload(texture, 0, 0, first, 1024, last - first + 1, seen + first * 0x400, 0);
    }
    return changed;
}

void NxGpuGba_Upload(const NxBoardFrame *frame)
{
    uint32_t palette[512];
    bool rowsChanged = false;

    sFrame = frame;
    sBgChanged = !sSeen || memcmp(sVramSeen, frame->vram, 0x10000) != 0;
    sObjChanged = !sSeen || memcmp(sVramSeen + 0x10000, frame->vram + 0x10000, VRAM_SIZE - 0x10000) != 0;
    sBgPaletteChanged = !sSeen || memcmp(sPaletteSeen, frame->palette, 256 * sizeof(uint16_t)) != 0;
    sObjPaletteChanged = !sSeen || memcmp(sPaletteSeen + 256, frame->objPalette, 256 * sizeof(uint16_t)) != 0;
    if (sBgPaletteChanged || sObjPaletteChanged)
    {
        memcpy(sPaletteSeen, frame->palette, 256 * sizeof(uint16_t));
        memcpy(sPaletteSeen + 256, frame->objPalette, 256 * sizeof(uint16_t));
        for (unsigned i = 0; i < 512; i++)
            palette[i] = Rgba(sPaletteSeen[i]);
        NxGfx_Upload(sPaletteTex, 0, 0, 0, 256, 2, palette, 0);
    }
    if (sBgChanged)
    {
        memcpy(sVramSeen, frame->vram, 0x10000);
        NxGfx_Upload(sVramTex, 0, 0, 0, 1024, 0x10000 / 1024, sVramSeen, 0);
    }
    if (sObjChanged)
    {
        memcpy(sVramSeen + 0x10000, frame->vram + 0x10000, VRAM_SIZE - 0x10000);
        NxGfx_Upload(sVramTex, 0, 0, 0x10000 / 1024, 1024, (VRAM_SIZE - 0x10000) / 1024, sVramSeen + 0x10000, 0);
    }
    /* The rows outside VRAM and the board's own art, as they changed. */
    rowsChanged = UploadRows(sRowsTex, sRows, sRowMask, frame->rowTiles);
    rowsChanged = UploadRows(sPlainTex, sPlain, sPlainMask, frame->plainRows) || rowsChanged;
    /* Rows moving between VRAM and the board's buffers count as BG memory
     * changing: the board layers then compare what their tiles resolve to. */
    sBgChanged = sBgChanged || rowsChanged || frame->streamedTiles != sStreamedSeen;
    sStreamedSeen = frame->streamedTiles;
    /* So does a background's control: another map or tile block of the
     * same memory is another picture. */
    sBgChanged = sBgChanged || memcmp(sControlSeen, frame->bgControl, sizeof(sControlSeen)) != 0;
    memcpy(sControlSeen, frame->bgControl, sizeof(sControlSeen));
    if (sBgChanged || sBgPaletteChanged)
        sBgGeneration++;
    sSeen = true;
}

/* A text background's map as the shaders resolve it: per cell, the entry
 * and its tile's bytes, from the board's row buffers (rowTiles) where the
 * board shader reads them (rows: 64 for a board layer, with its streamed
 * tiles). */
static uint64_t MapHash(uint64_t h, unsigned bg, unsigned columns, unsigned rows, unsigned streamed,
                        const uint8_t *const rowTiles[64])
{
    const NxBoardFrame *frame = sFrame;
    uint16_t control = frame->bgControl[bg & 3];
    unsigned size = control >> 14, map = ((control >> 8) & 31) * 0x800, chars = ((control >> 2) & 3) * 0x4000;
    unsigned bytes = control & 128 ? 64 : 32;

    h = HashInt(h, control);
    for (unsigned ty = 0; ty < rows; ty++)
        for (unsigned tx = 0; tx < columns; tx++)
        {
            unsigned block = size == 1 ? (tx >> 5) & 1 : size == 2 ? (ty >> 5) & 1
                           : size == 3 ? ((tx >> 5) & 1) + ((ty >> 5) & 1) * 2 : 0;
            unsigned a = map + block * 0x800 + (ty & 31) * 64 + (tx & 31) * 2;
            unsigned entry = frame->vram[a] | frame->vram[a + 1] << 8, tile = entry & 1023;

            if (tile < streamed && ty < 64 && rowTiles[ty] != NULL)
                h = Hash(HashInt(h, entry), rowTiles[ty] + (tile & 31) * 32, 32);
            else if (chars + tile * bytes < 0x10000)
                h = Hash(HashInt(h, entry), frame->vram + chars + tile * bytes, bytes);
            else
                h = HashInt(h, entry);
        }
    return h;
}

/* The tiles a sprite shows, as the sprite shader finds them. */
static uint64_t SpriteHash(uint64_t h, uint16_t attr0, uint16_t attr1, uint16_t attr2, bool mapping1d)
{
    static const uint8_t sizes[3][4][2] = {
        {{8, 8}, {16, 16}, {32, 32}, {64, 64}},
        {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
        {{8, 16}, {8, 32}, {16, 32}, {32, 64}},
    };
    unsigned shape = attr0 >> 14, bytes = attr0 & 0x2000 ? 64 : 32, step = bytes / 32;

    if (shape == 3)
        return h;
    unsigned w = sizes[shape][attr1 >> 14][0] / 8, rows = sizes[shape][attr1 >> 14][1] / 8;
    unsigned rowTiles = mapping1d ? w * step : 32;
    for (unsigned ty = 0; ty < rows; ty++)
        for (unsigned tx = 0; tx < w; tx++)
        {
            unsigned address = 0x10000 + (((attr2 & 1023) + ty * rowTiles + tx * step) & 1023) * 32;
            if (address + bytes <= VRAM_SIZE)
                h = Hash(h, sFrame->vram + address, bytes);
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
                       MapHash(Hash(bg, sPaletteSeen, 256 * sizeof(uint16_t)), bg, 32, 64,
                               bg == 3 ? sFrame->streamedTiles : 0, sFrame->rowTiles)))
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

    if (seen->drawn && seen->texture == texture && seen->generation == sBgGeneration)
        return false;
    seen->generation = sBgGeneration;
    if (!TargetChanged(seen, texture,
                       MapHash(Hash(3, sPaletteSeen, 256 * sizeof(uint16_t)), 3, 32, 64, sFrame->streamedTiles,
                               sFrame->plainRows)))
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

bool NxGpuGba_Overlay(NxGfxTexture *texture, unsigned parts)
{
    const NxBoardFrame *frame = sFrame;
    bool mapping1d = (frame->dispControl & 0x40) != 0;
    uint16_t dispControl = frame->dispControl & ~((parts & NX_OVERLAY_BG0 ? 0 : 0x100) | (parts & NX_OVERLAY_SPRITES ? 0 : 0x1000));
    uint64_t h = Hash(dispControl, sPaletteSeen, sizeof(sPaletteSeen));

    /* The HUD layer's map whole (the per-line scroll shows any of it), and
     * the screen's sprites with the matrices any of them may use. */
    if (dispControl & 0x100)
    {
        unsigned size = frame->bgControl[0] >> 14;
        h = Hash(h, frame->bg0Scroll, sizeof(frame->bg0Scroll));
        h = Hash(h, frame->bg0Alpha, sizeof(frame->bg0Alpha));
        h = Hash(h, frame->bg0Fade, sizeof(frame->bg0Fade));
        h = MapHash(h, 0, size & 1 ? 64 : 32, size & 2 ? 64 : 32, 0, frame->rowTiles);
    }
    if (dispControl & 0x1000)
        for (unsigned i = 0; i < 128; i++)
        {
            h = HashInt(h, frame->oam[i * 4 + 3]);
            if (frame->screenSprite[i])
            {
                h = HashInt(h, i | (uint64_t)frame->oam[i * 4] << 16 | (uint64_t)frame->oam[i * 4 + 1] << 32
                                   | (uint64_t)frame->oam[i * 4 + 2] << 48);
                h = SpriteHash(h, frame->oam[i * 4], frame->oam[i * 4 + 1], frame->oam[i * 4 + 2], mapping1d);
            }
        }
    if (!TargetChanged(&sOverlaySeen[parts - 1], texture, h))
        return false;
    NxGfxState state = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_LEQUAL);

    NxGfx_SetTarget(texture, sOverlayDepth);
    NxGfx_ClearColour(0, 0, 0, 0);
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
    if (dispControl & 0x1000)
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
    }
    NxGfx_Discard(false, true); /* the next overlay clears it */
    return true;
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
    uint64_t h = Hash(sSprites.mapping1d, sPaletteSeen + 256, 256 * sizeof(uint16_t));

    h = HashInt(h, (uint64_t)sSprites.width << 32 | (unsigned)sSprites.height);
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
    NxGfx_Viewport(0, 0, sSprites.width, sSprites.height);
    NxGfx_Scissor(true, 0, 0, sSprites.width, sSprites.height);
    NxGfx_ClearColour(0, 0, 0, 0);
    NxGfx_Scissor(false, 0, 0, 0, 0);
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
