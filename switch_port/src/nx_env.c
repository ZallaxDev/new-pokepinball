/*
 * The classic backgrounds surround the machine, drawn without any
 * texture by shaders/env.glsl: for each pixel, the ray from the eye either
 * meets the floor the machine stands on or goes on to the room or the sky.
 * The table's programs include the same GLSL, so the ball and the glass
 * reflect what is around them.
 */
#include <string.h>

#include "nx_env.h"
#include "nx_gfx.h"
#include "nx_settings.h"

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

/* The two furnished rooms are opaque meshes in painter's order. The
 * camera stays on the centre line, so even the cache needs no depth. */
typedef struct
{
    float xyz[3], uv[2], tint[3];
} RoomVertex;

#include "rooms.h"

static NxGfxTexture *sRooms;
static NxGfxBuffer *sFurniture;

bool NxEnv_Static(void)
{
    return gNxSettings.background == NX_BG_NEON || gNxSettings.background == NX_BG_TRAINER;
}

void NxEnv_Shutdown(void)
{
    NxGfx_DestroyBuffer(&sFurniture);
    NxGfx_DestroyTexture(&sRooms);
}

static void DrawRoom(const float viewProj[16], float floorZ)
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
    unsigned split = ROOM_SPLIT, total = sizeof(kRooms) / sizeof(kRooms[0]);
    bool neon = gNxSettings.background == NX_BG_NEON;

    if (!sRooms)
    {
        sRooms = NxGfx_CreateTexture(ROOM_SIZE, ROOM_SIZE, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, 0);
        if (sRooms)
            NxGfx_Upload(sRooms, 0, 0, 0, ROOM_SIZE, ROOM_SIZE, kRoomAtlas, 0);
    }
    if (!sFurniture)
        sFurniture = NxGfx_CreateBuffer(kRooms, sizeof(kRooms));
    NxGfx_ClearColour(0.025f, 0.02f, 0.05f, 1);
    if (!sRooms || !sFurniture)
        return;

    memcpy(block.matrix, viewProj, sizeof(block.matrix));
    NxGfx_SetProgram(NXG_PROG_ROOM);
    NxGfx_SetUniforms(&block, sizeof(block));
    NxGfx_BindTexture(0, sRooms);
    NxGfx_Draw(&layout, &(NxGfxData){sFurniture, 0}, NXG_TRIANGLES, neon ? 0 : split, neon ? split : total - split, 1);
}

void NxEnv_Draw(const float viewProj[16], const float invViewProj[16], const float eye[3], float floorZ,
                const float footprint[4], float time)
{
    EnvBlock block;
    NxGfxState state = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_OFF);

    if (NxEnv_Static())
    {
        NxGfx_SetState(&state);
        DrawRoom(viewProj, floorZ);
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
