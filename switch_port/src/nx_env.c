/*
 * The classic backgrounds surround the machine, drawn without any
 * texture by shaders/env.glsl: for each pixel, the ray from the eye either
 * meets the floor the machine stands on or goes on to the room or the sky.
 * The table's programs include the same GLSL, so the ball and the glass
 * reflect what is around them.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "nx_env.h"
#include "nx_gfx.h"
#include "nx_settings.h"
#include "village_option.h"

typedef struct
{
    NxEnvUniforms env;
    float invViewProj[16];
    float eye[4];
} EnvBlock;

NxEnvUniforms NxEnv_Uniforms(float floorZ, const float footprint[4], float time)
{
    NxEnvUniforms u;

    memcpy(u.footprint, footprint, sizeof(u.footprint));
    u.env = gNxSettings.background;
    u.time = time, u.floorZ = floorZ, u.pad = 0;
    return u;
}

/* The indoor rooms are made in painter's order. The voxel landscape uses depth. */
typedef struct
{
    float xyz[3], uv[2], tint[3];
} RoomVertex;

#include "rooms.h"
#if NX_HAS_VILLAGE
#include "littleroot.h"
#endif
/* The landscape keeps its own buffer and pictures, apart from the rooms'. */
static NxGfxTexture *sSun, *sSunRange, *sVillageTiles;
static NxGfxBuffer *sVillage, *sVillageIndices;
static bool sKeepVillage; /* kept while other rooms are drawn too */
static int sSunLength;    /* the cabinet whose shadow sSun holds; 0, none */

static NxGfxTexture *sRooms;
static const unsigned char *sRoomPage;
static NxGfxBuffer *sFurniture;
static unsigned sRoomFirst;

bool NxEnv_Static(void)
{
    return gNxSettings.background == NX_BG_NEON || gNxSettings.background == NX_BG_TRAINER
           || gNxSettings.background == NX_BG_LITTLEROOT
           || gNxSettings.background == NX_BG_SAFARI
           || gNxSettings.background == NX_BG_HALL_OF_FAME
           || gNxSettings.background == NX_BG_MANOR;
}

bool NxEnv_GlassStatic(void)
{
    switch (gNxSettings.background)
    {
    case NX_BG_ARCADE:
    case NX_BG_BEACH:
    case NX_BG_NIGHT:
    case NX_BG_NEON:
    case NX_BG_VOLCANO:
        return false;
    default:
        return true;
    }
}

static void FreeVillage(void)
{
    NxGfx_DestroyBuffer(&sVillage);
    NxGfx_DestroyBuffer(&sVillageIndices);
    NxGfx_DestroyTexture(&sVillageTiles);
    NxGfx_DestroyTexture(&sSun);
    NxGfx_DestroyTexture(&sSunRange);
}

void NxEnv_Shutdown(void)
{
    NxGfx_DestroyBuffer(&sFurniture);
    NxGfx_DestroyTexture(&sRooms);
    FreeVillage();
    sRoomPage = NULL;
}

#ifdef VILLAGE_VERTICES
/* The sun map's lowest and highest height in each cell of it and those next to
 * it, for village.frag: where they agree on sun or shade, it reads no more.
 * Its reads reach under 3 texels from where they are asked for. */
enum { SUN_SIZE = 2048, SUN_CELL = 4, SUN_EDGE = 2 * SUN_CELL };
_Static_assert(SUN_PATCH_X % SUN_CELL == 0 && SUN_PATCH_Y % SUN_CELL == 0 && SUN_PATCH_W % SUN_CELL == 0
               && SUN_PATCH_H % SUN_CELL == 0, "the sun map's patch and its cells");
/* The cabinet's part and what is around it, kept: its cells change with it. */
static unsigned char sSunPatch[(SUN_PATCH_H + 2 * SUN_EDGE) * (SUN_PATCH_W + 2 * SUN_EDGE)];

/* The cells of a part of the map: w x h texels from its x, y. All but the
 * outer edge cells, unless they are the map's own. */
static bool UploadSunRange(const unsigned char *texels, int x, int y, int w, int h)
{
    int cw = w / SUN_CELL, ch = h / SUN_CELL, edge = w < SUN_SIZE;
    unsigned char(*own)[2] = malloc((size_t)cw * ch * 2), (*range)[2] = malloc((size_t)cw * ch * 2);

    if (own && range)
    {
        for (int i = 0; i < cw * ch; i++)
            own[i][0] = 255, own[i][1] = 0;
        for (int v = 0; v < h; v++)
            for (int u = 0; u < w; u++)
            {
                unsigned char t = texels[(size_t)v * w + u], *cell = own[v / SUN_CELL * cw + u / SUN_CELL];
                cell[0] = t < cell[0] ? t : cell[0], cell[1] = t > cell[1] ? t : cell[1];
            }
        for (int j = 0; j < ch; j++)
            for (int i = 0; i < cw; i++)
            {
                unsigned char low = 255, high = 0;
                for (int v = j > 0 ? j - 1 : 0; v <= j + 1 && v < ch; v++)
                    for (int u = i > 0 ? i - 1 : 0; u <= i + 1 && u < cw; u++)
                    {
                        const unsigned char *cell = own[v * cw + u];
                        low = cell[0] < low ? cell[0] : low, high = cell[1] > high ? cell[1] : high;
                    }
                range[j * cw + i][0] = low, range[j * cw + i][1] = high;
            }
        NxGfx_Upload(sSunRange, 0, x / SUN_CELL + edge, y / SUN_CELL + edge, cw - 2 * edge, ch - 2 * edge,
                     range[edge * cw + edge], cw * 2);
    }
    bool made = own && range;
    free(own);
    free(range);
    return made;
}

/* The triangles in blocks, each with the box it is in: only those on the screen
 * are drawn. Two lists of all of them (littleroot_pack.py). */
enum { VILLAGE_BLOCK = 3 * 96, VILLAGE_BLOCKS = (2 * VILLAGE_INDICES + VILLAGE_BLOCK - 1) / VILLAGE_BLOCK };
static float sVillageBoxes[VILLAGE_BLOCKS][2][3];

static void BoxVillage(const RoomVertex *vertices, const uint32_t *indices)
{
    for (unsigned b = 0; b < VILLAGE_BLOCKS; b++)
    {
        float(*box)[3] = sVillageBoxes[b];

        for (int k = 0; k < 3; k++)
            box[0][k] = 1e9f, box[1][k] = -1e9f;
        for (unsigned i = b * VILLAGE_BLOCK; i < (b + 1) * VILLAGE_BLOCK && i < 2 * VILLAGE_INDICES; i++)
            for (int k = 0; k < 3; k++)
            {
                float at = vertices[indices[i]].xyz[k];
                box[0][k] = fminf(box[0][k], at), box[1][k] = fmaxf(box[1][k], at);
            }
    }
}

/* Whether some of the block may be on the screen. (offset: village.vert's.) */
static bool BlockSeen(const float box[2][3], const float m[16], const float offset[3])
{
    unsigned out = 15;

    for (unsigned c = 0; c < 8 && out != 0; c++)
    {
        float p[3], clip[4];

        for (unsigned k = 0; k < 3; k++)
            p[k] = box[c >> k & 1][k] * 112.0f + offset[k];
        for (unsigned i = 0; i < 4; i++)
            clip[i] = m[i] * p[0] + m[4 + i] * p[1] + m[8 + i] * p[2] + m[12 + i];
        out &= (clip[0] < -clip[3]) | (clip[0] > clip[3]) << 1 | (clip[1] < -clip[3]) << 2 | (clip[1] > clip[3]) << 3;
    }
    return out == 0;
}

static void DrawVillage(const NxGfxLayout *layout, const float m[16], const float origin[3], unsigned first, unsigned end)
{
    /* (The cabinet's cell, as village.vert's villageCentre.) */
    const float offset[3] = {origin[0] - 10.0f * 112, origin[1] - 6.65f * 112, origin[2]};
    NxGfxData vertices = {sVillage, 0}, indices = {sVillageIndices, 0};
    unsigned from = first;

    for (unsigned at = first; at < end;)
    {
        unsigned block = at / VILLAGE_BLOCK, next = (block + 1) * VILLAGE_BLOCK;

        next = next < end ? next : end;
        if (!BlockSeen(sVillageBoxes[block], m, offset))
        {
            if (at > from)
                NxGfx_DrawIndexed(layout, &vertices, indices, from, at - from);
            from = next;
        }
        at = next;
    }
    if (end > from)
        NxGfx_DrawIndexed(layout, &vertices, indices, from, end - from);
}

static bool LoadVillage(void)
{
    if (sSun)
        return true;
    if (!sKeepVillage)
    {
        /* (One scene's pictures at a time, as in a game.) */
        NxGfx_DestroyBuffer(&sFurniture);
        NxGfx_DestroyTexture(&sRooms);
        sRoomPage = NULL;
    }
    uLongf bytes = VILLAGE_BYTES;
    unsigned char *data = malloc(bytes);
    size_t vertices = VILLAGE_VERTICES * sizeof(RoomVertex), indices = 2 * VILLAGE_INDICES * sizeof(uint32_t);
    if (!data || uncompress(data, &bytes, kVillage, sizeof(kVillage)-1) != Z_OK || bytes != VILLAGE_BYTES)
    {
        free(data);
        return false;
    }
    sVillage = NxGfx_CreateBuffer(data, vertices);
    sVillageIndices = NxGfx_CreateBuffer(data + vertices, indices);
    BoxVillage((const RoomVertex *)data, (const uint32_t *)(data + vertices));
    const unsigned char *tiles = data + vertices + indices, *sun = tiles + 512*512*4;
    sVillageTiles = NxGfx_CreateTexture(512, 512, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, 0);
    sSun = NxGfx_CreateTexture(2048, 2048, NXG_R8, 1, 0, NXG_SAMPLE_LINEAR, 0);
    sSunRange = NxGfx_CreateTexture(SUN_SIZE / SUN_CELL, SUN_SIZE / SUN_CELL, NXG_RG8, 1, 0, NXG_SAMPLE_NEAREST, 0);
    if (!sVillage || !sVillageIndices || !sVillageTiles || !sSun || !sSunRange
        || !UploadSunRange(sun, 0, 0, SUN_SIZE, SUN_SIZE))
    {
        free(data);
        FreeVillage();
        return false;
    }
    NxGfx_Upload(sVillageTiles, 0, 0, 0, 512, 512, tiles, 0);
    NxGfx_Upload(sSun, 0, 0, 0, 2048, 2048, sun, 0);
    for (int j = 0; j < SUN_PATCH_H + 2 * SUN_EDGE; j++)
        memcpy(sSunPatch + j * (SUN_PATCH_W + 2 * SUN_EDGE),
               sun + (size_t)(SUN_PATCH_Y - SUN_EDGE + j) * SUN_SIZE + SUN_PATCH_X - SUN_EDGE, SUN_PATCH_W + 2 * SUN_EDGE);
    sSunLength = 0;
    free(data);
    return true;
}

/* The machine on screen casts its own shadow: its part of the sun map is
 * changed when the cabinet does. */
static void CabinetShadow(float floorZ, const float footprint[4])
{
    /* From MachineFootprint (nx_table.c): how far to the front it reaches. A
     * bonus board's cabinet ends 28 before that; the main tables' is 472. */
    int length = floorZ > -200 ? 0 : footprint[3] >= 530 ? 472 : (int)footprint[3] - 28;
    if (length == sSunLength)
        return;
    sSunLength = length;

    unsigned patch = 0; /* no cabinet, or one that littleroot_pack.py does not know */
    for (unsigned i = 1; i < sizeof(kSunPatches) / sizeof(*kSunPatches); i++)
        if (kSunPatches[i].length == length)
            patch = i;
    unsigned char data[SUN_PATCH_W * SUN_PATCH_H];
    uLongf bytes = sizeof(data);
    if (uncompress(data, &bytes, (const Bytef *)kSunPatches[patch].data, kSunPatches[patch].size) == Z_OK
        && bytes == sizeof(data))
    {
        NxGfx_Upload(sSun, 0, SUN_PATCH_X, SUN_PATCH_Y, SUN_PATCH_W, SUN_PATCH_H, data, 0);
        /* (With the cells next to it, which reach into it.) */
        for (int j = 0; j < SUN_PATCH_H; j++)
            memcpy(sSunPatch + (j + SUN_EDGE) * (SUN_PATCH_W + 2 * SUN_EDGE) + SUN_EDGE, data + j * SUN_PATCH_W, SUN_PATCH_W);
        UploadSunRange(sSunPatch, SUN_PATCH_X - SUN_EDGE, SUN_PATCH_Y - SUN_EDGE, SUN_PATCH_W + 2 * SUN_EDGE,
                       SUN_PATCH_H + 2 * SUN_EDGE);
    }
}
#endif

void NxEnv_ReleaseVillage(void)
{
    if (!sKeepVillage)
        FreeVillage();
}

void NxEnv_KeepVillage(bool keep)
{
    sKeepVillage = keep;
    if (keep)
        return;
    if (gNxSettings.background != NX_BG_LITTLEROOT)
        FreeVillage();
    else if (sSun)
    {
        /* The landscape stays for the game: the rooms' pictures go, as when
         * it is loaded alone. */
        NxGfx_DestroyBuffer(&sFurniture);
        NxGfx_DestroyTexture(&sRooms);
        sRoomPage = NULL;
    }
}

int NxEnv_FlowerFrame(float time)
{
    static const int frames[] = {0, 1, 0, 2};
    return frames[((unsigned)(time * 60 + .5f) / 16) % 4];
}

static void EnsureRoom(unsigned *firstOut, unsigned *endOut)
{
    unsigned first = 0, end = ROOM_SPLIT;
    switch (gNxSettings.background)
    {
    case NX_BG_TRAINER: first = ROOM_SPLIT; end = TRAINER_END; break;
    case NX_BG_SAFARI: first = MANOR_END; end = SAFARI_END; break;
    case NX_BG_HALL_OF_FAME: first = SAFARI_END; end = HALL_END; break;
    case NX_BG_MANOR: first = TRAINER_END; end = FLAME_START; break;
    }

    /* Keep one resident page, even when switching between collections. */
    const unsigned char *page = first >= TRAINER_END ? kCollectionAtlas : kRoomAtlas;
    if (!sRooms)
        sRooms = NxGfx_CreateTexture(ROOM_SIZE, ROOM_SIZE, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, 0);
    if (sRooms && sRoomPage != page)
    {
        NxGfx_Upload(sRooms, 0, 0, 0, ROOM_SIZE, ROOM_SIZE, page, 0);
        sRoomPage = page;
    }
    /* Upload only the selected scene, including the manor's glow pass. */
    if (!sFurniture || sRoomFirst != first)
    {
        unsigned limit = gNxSettings.background == NX_BG_MANOR ? MANOR_END : end;
        size_t bytes = (limit - first) * sizeof(*kRooms);
        RoomVertex *vertices = malloc(bytes);
        NxGfx_DestroyBuffer(&sFurniture);
        if (vertices)
        {
            /* From the last painted to the first (DrawRoom); the glow as it was. */
            for (unsigned i = 0; i < end - first; i += 3)
                memcpy(vertices + (end - first - 3 - i), kRooms + first + i, 3 * sizeof(*kRooms));
            memcpy(vertices + (end - first), kRooms + end, (limit - end) * sizeof(*kRooms));
            sFurniture = NxGfx_CreateBuffer(vertices, bytes);
            free(vertices);
        }
        sRoomFirst = first;
    }
    if (firstOut)
        *firstOut = first;
    if (endOut)
        *endOut = end;
}

void NxEnv_Prepare(void)
{
    if (!NxEnv_Static())
        return;
#ifdef VILLAGE_VERTICES
    if (gNxSettings.background == NX_BG_LITTLEROOT)
    {
        LoadVillage();
        return;
    }
#endif
    NxEnv_ReleaseVillage();
    EnsureRoom(NULL, NULL);
}

static void DrawRoom(const float viewProj[16], float floorZ, const float footprint[4], float time)
{
    static const NxGfxLayout layout = {
        .count = 3,
        .attrs = {{0, 3, NXG_ATTR_FLOAT, 0, offsetof(RoomVertex, xyz)},
                  {1, 2, NXG_ATTR_FLOAT, 0, offsetof(RoomVertex, uv)},
                  {2, 3, NXG_ATTR_FLOAT, 0, offsetof(RoomVertex, tint)}},
        .stride = {sizeof(RoomVertex)}};
    /* Tables without the full cabinet stand closer to the floor. */
    struct
    {
        float matrix[16], origin[4];
    } block = {.origin = {128, 0, floorZ, floorZ > -200 ? 0.60f : 1.0f}};
    memcpy(block.matrix, viewProj, sizeof(block.matrix));
#ifndef VILLAGE_VERTICES
    (void)time;
    (void)footprint;
#else
    if (gNxSettings.background == NX_BG_LITTLEROOT)
    {
        NxGfx_ClearColour(.22f, .39f, .50f, 1);
        if (!LoadVillage())
            return;
        CabinetShadow(floorZ, footprint);
        NxGfxState state = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_LEQUAL);
        block.origin[1] = 220;
        block.origin[3] = NxEnv_FlowerFrame(time);
        /* Its depth first: the program that paints it is a long one. */
        state.colourMask = 0;
        NxGfx_SetState(&state);
        NxGfx_SetProgram(NXG_PROG_VILLAGE_SOLID);
        NxGfx_SetUniforms(&block, sizeof(block));
        DrawVillage(&layout, viewProj, block.origin, VILLAGE_INDICES, VILLAGE_INDICES + VILLAGE_WHOLE);
        NxGfx_SetProgram(NXG_PROG_VILLAGE_DEPTH);
        NxGfx_SetUniforms(&block, sizeof(block));
        NxGfx_BindTexture(0, sVillageTiles);
        DrawVillage(&layout, viewProj, block.origin, VILLAGE_INDICES + VILLAGE_WHOLE, 2 * VILLAGE_INDICES);
        state = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_TEST_ONLY);
        NxGfx_SetState(&state);
        NxGfx_SetProgram(NXG_PROG_VILLAGE);
        NxGfx_SetUniforms(&block, sizeof(block));
        NxGfx_BindTexture(0, sVillageTiles);
        NxGfx_BindTexture(1, sSun);
        NxGfx_BindTexture(2, sSunRange);
        DrawVillage(&layout, viewProj, block.origin, 0, VILLAGE_INDICES);
        return;
    }
#endif
    NxEnv_ReleaseVillage();
    unsigned first, end;
    EnsureRoom(&first, &end);
    NxGfx_ClearColour(0.025f, 0.02f, 0.05f, 1);
    if (!sRooms || !sFurniture)
        return;

    /* The last painted first, the rest only where nothing is yet (their depth
     * is one and the same): each pixel is painted once, not three to five times. */
    NxGfxState state = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_LESS);
    NxGfx_SetState(&state);
    NxGfx_SetProgram(NXG_PROG_ROOM);
    NxGfx_SetUniforms(&block, sizeof(block));
    NxGfx_BindTexture(0, sRooms);
    NxGfx_Draw(&layout, &(NxGfxData){sFurniture, 0}, NXG_TRIANGLES, 0, end - first, 1);
    if (gNxSettings.background == NX_BG_MANOR)
    {
        NxGfxState glow = NXG_STATE(NXG_BLEND_ADD, NXG_DEPTH_OFF);
        NxGfx_SetState(&glow);
        NxGfx_Draw(&layout, &(NxGfxData){sFurniture, 0}, NXG_TRIANGLES, FLAME_START - first, MANOR_END - FLAME_START, 1);
        glow.blend = NXG_BLEND_NONE;
        NxGfx_SetState(&glow);
    }
}

void NxEnv_Draw(const float viewProj[16], const float invViewProj[16], const float eye[3], float floorZ,
                const float footprint[4], float time)
{
    EnvBlock block;
    NxGfxState state = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_OFF);

    if (NxEnv_Static())
    {
        DrawRoom(viewProj, floorZ, footprint, time);
        return;
    }

    block.env = NxEnv_Uniforms(floorZ, footprint, time);
    memcpy(block.invViewProj, invViewProj, sizeof(block.invViewProj));
    block.eye[0] = eye[0], block.eye[1] = eye[1], block.eye[2] = eye[2], block.eye[3] = 1;
    NxGfx_SetProgram(NXG_PROG_ENV);
    NxGfx_SetState(&state);
    NxGfx_SetUniforms(&block, sizeof(block));
    NxGfx_DrawQuad();
}

void NxEnv_DrawUnder(const float invViewProj[16], const float eye[3], float floorZ, const float footprint[4],
                     float time)
{
    EnvBlock block;
    NxGfxState state = NXG_STATE(NXG_BLEND_UNDER, NXG_DEPTH_TEST_ONLY);

    block.env = NxEnv_Uniforms(floorZ, footprint, time);
    memcpy(block.invViewProj, invViewProj, sizeof(block.invViewProj));
    block.eye[0] = eye[0], block.eye[1] = eye[1], block.eye[2] = eye[2], block.eye[3] = 1;
    NxGfx_SetProgram(NXG_PROG_ENV);
    NxGfx_SetState(&state);
    NxGfx_SetUniforms(&block, sizeof(block));
    NxGfx_DrawQuad();
}
