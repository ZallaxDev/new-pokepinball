/*
 * The board as a 3D table on one screen (PLAN_SWITCH.md, phase 3), drawn
 * through nx_gfx.h (deko3d on the Switch, OpenGL on Linux).
 *
 * A port of the 3DS port's table renderer (3ds_port/src/3ds_table.c): one
 * perspective camera looks at the table from the player's side; what is drawn
 * comes from the game's state each frame (NxTableState, filled by the bridge):
 * the ball where the physics put it, the flippers at their position, the
 * Pokémon as their own sprites. The table is the Blender model when there is
 * one (switch_port/scripts/model.sh: Ruby, Sapphire, Dusclops, Kecleon, Kyogre, Groudon, Rayquaza, Spheal), else the geometry the 3DS port's
 * generators build from the collision maps (3ds_port/tools/board/gen_table.py,
 * gen_walls.py), both as data headers in build/tables.
 *
 * Unlike the 3DS, the whole table is on one screen: the camera is solved so
 * the table runs from the top of the screen to the bottom; the GBA screen's
 * overlay (HUD, banners) is drawn over it.
 */
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nx_gfx.h"
#include "nx_platform.h"
#include "nx_env.h"
#include "nx_post.h"
#include "nx_settings.h"
#include "nx_table.h"
#include "nx_touch.h"

#include "nx_rom_texts.h" /* (where the sprites go on the models' sheets) */
#include "terrain.h"
#ifdef ROM_IMPORT
/* The floors, ramps and flippers and the cabinets' art are made from the
 * player's ROM (NxTable_Import): only the models are linked. */
#include "nx_rom.h"
#include "nx_rom_cabinets.h"
#include "nx_rom_tables.h"
#else
#include "ruby_geometry.h"
/* The floor's painted shadows too (gen_table.py's floor_shadows). */
#define TABLE_FLOOR_SHADOWS 1
#include "ruby_table.h"
#include "sapphire_table.h"
#include "dusclops_table.h"
#include "kecleon_table.h"
#include "kyogre_table.h"
#include "groudon_table.h"
#include "rayquaza_table.h"
#include "spheal_table.h"
#endif
/* Modelled tables (made on the host by switch_port/scripts/model.sh): drawn
 * instead of the relief and ramps made here. */
#if __has_include("ruby_model.h")
#include "ruby_model.h"
#define HAVE_RUBY_MODEL 1
#endif

#if __has_include("sapphire_model.h")
#include "sapphire_model.h"
#endif
#if __has_include("dusclops_model.h")
#include "dusclops_model.h"
#endif
#if __has_include("kyogre_model.h")
#include "kyogre_model.h"
#endif
#if __has_include("groudon_model.h")
#include "groudon_model.h"
#endif
#if __has_include("rayquaza_model.h")
#include "rayquaza_model.h"
#endif
#if __has_include("spheal_model.h")
#include "spheal_model.h"
#endif
#if __has_include("kecleon_model.h")
#include "kecleon_model.h"
#endif

#define BOARD_WIDTH 256.0f
/* Room kept beside the playable area (board pixels). */
#define PLAY_MARGIN 14.0f

typedef struct
{
    const unsigned short *floor;
    unsigned floorRows;
    bool liveArt;
    unsigned backdrop; /* 0xRRGGBB, the cabinet around the table */
    const unsigned short *rampTexture;
    unsigned rampTextureRows;
    const unsigned char *rampMask;
    const short (*rampFaces)[14];
    unsigned rampFaceCount;
    const unsigned char *rampHeight;
    const unsigned char (*shape)[3];
    const unsigned char *floorCover; /* without shape: where the floor is laid (COVER_FLOOR) */
    int shapeRows;
    const short (*faces)[13];
    unsigned faceCount;
    float wallHeight, cabinetHeight;
    int rampColumns, rampRows, rampCell;
    const short (*walls)[11];
    unsigned wallCount;
    const unsigned char (*playExtent)[2];
    unsigned playBands, playBand;
    float length;
    /* The floor's painted shadows: per pixel 1 + its (dark, lit) pair, 0
     * none (none at all without the model). */
    const unsigned char *floorShadows;
    const unsigned char (*floorShadowPairs)[6];
    unsigned floorShadowPairCount;
} TableData;

#define TABLE_COUNT 8 /* by the game's field order */
#ifdef ROM_IMPORT
static TableData sTables[TABLE_COUNT]; /* LoadImported */
#else
#define TABLE(Name, NAME)                                                                                        \
    {k##Name##FloorTexture, NAME##_TEXTURE_ROWS, NAME##_LIVE_ART, NAME##_BACKDROP, k##Name##RampTexture, NAME##_RAMP_TEXTURE_ROWS, \
     k##Name##RampMask, k##Name##RampFaces, sizeof(k##Name##RampFaces) / sizeof(k##Name##RampFaces[0]),               \
     &k##Name##RampHeight[0][0],                                                                                 \
     k##Name##Shape, NULL, NAME##_LENGTH, k##Name##Faces, sizeof(k##Name##Faces) / sizeof(k##Name##Faces[0]),          \
     NAME##_WALL_HEIGHT, NAME##_CABINET_HEIGHT,                                                                  \
     sizeof(k##Name##RampHeight[0]), sizeof(k##Name##RampHeight) / sizeof(k##Name##RampHeight[0]),              \
     NAME##_RAMP_CELL, k##Name##Walls, sizeof(k##Name##Walls) / sizeof(k##Name##Walls[0]), k##Name##PlayExtent,    \
     sizeof(k##Name##PlayExtent) / sizeof(k##Name##PlayExtent[0]), NAME##_PLAY_BAND, NAME##_LENGTH - 6,           \
     k##Name##FloorShadows, k##Name##FloorShadowPairs, NAME##_FLOOR_SHADOW_PAIRS}

static const TableData sTables[TABLE_COUNT] = {
    TABLE(Ruby, RUBY),         TABLE(Sapphire, SAPPHIRE), TABLE(Dusclops, DUSCLOPS), TABLE(Kecleon, KECLEON),
    TABLE(Kyogre, KYOGRE),     TABLE(Groudon, GROUDON),   TABLE(Rayquaza, RAYQUAZA), TABLE(Spheal, SPHEAL),
};
#endif
static const TableData *sData = &sTables[0];

typedef struct
{
    const float *door; /* the shop's doorway (scene.py), NULL: none */
    const float (*tops)[3][8], (*sides)[3][8], (*rampTops)[3][8], (*liveTops)[3][8];
    const unsigned char (*topColours)[3][3], (*sideColours)[3][3], (*rampTopColours)[3][3], (*liveTopColours)[3][3];
    unsigned topCount, sideCount, rampTopCount, liveTopCount;
    const unsigned short *topTexture, *rampTopTexture;
    unsigned textureWidth, textureRows, rampTextureWidth, rampTextureRows;
    const unsigned char *heights; /* the relief's top per pixel, heightRows rows */
    unsigned heightRows;
} ModelData;

#define MODEL(Name, NAME, Door)                                                                                \
    {Door, k##Name##ModelTops, k##Name##ModelSides, k##Name##ModelRampTops, k##Name##ModelLiveTops,          \
     k##Name##ModelTopsColours, k##Name##ModelSidesColours, k##Name##ModelRampTopsColours,                     \
     k##Name##ModelLiveTopsColours, NAME##_MODEL_TOPS, NAME##_MODEL_SIDES, NAME##_MODEL_RAMPTOPS,             \
     NAME##_MODEL_LIVETOPS, k##Name##ModelTopTexture, k##Name##ModelRampTopTexture,                            \
     NAME##_MODEL_TOPTEXTURE_WIDTH, NAME##_MODEL_TOPTEXTURE_ROWS, NAME##_MODEL_RAMPTOPTEXTURE_WIDTH,          \
     NAME##_MODEL_RAMPTOPTEXTURE_ROWS, k##Name##ModelHeights, NAME##_MODEL_HEIGHT_ROWS}

static const ModelData sModels[TABLE_COUNT] = {
#ifdef HAVE_RUBY_MODEL
    [0] = MODEL(Ruby, RUBY, kRubyModelDoor),
#endif
#ifdef SAPPHIRE_MODEL_MACHINE
    [1] = MODEL(Sapphire, SAPPHIRE, NULL),
#endif
#ifdef DUSCLOPS_MODEL_MACHINE
    [2] = MODEL(Dusclops, DUSCLOPS, NULL),
#endif
#ifdef KYOGRE_MODEL_MACHINE
    [4] = MODEL(Kyogre, KYOGRE, NULL),
#endif
#ifdef GROUDON_MODEL_MACHINE
    [5] = MODEL(Groudon, GROUDON, NULL),
#endif
#ifdef RAYQUAZA_MODEL_MACHINE
    [6] = MODEL(Rayquaza, RAYQUAZA, NULL),
#endif
#ifdef SPHEAL_MODEL_MACHINE
    [7] = MODEL(Spheal, SPHEAL, NULL),
#endif
#ifdef KECLEON_MODEL_MACHINE
    [3] = MODEL(Kecleon, KECLEON, NULL),
#endif
};
#if defined(ROM_IMPORT) && !(defined(HAVE_RUBY_MODEL) && defined(SAPPHIRE_MODEL_MACHINE) && defined(DUSCLOPS_MODEL_MACHINE) \
                             && defined(KECLEON_MODEL_MACHINE) && defined(KYOGRE_MODEL_MACHINE)                          \
                             && defined(GROUDON_MODEL_MACHINE) && defined(RAYQUAZA_MODEL_MACHINE)                        \
                             && defined(SPHEAL_MODEL_MACHINE))
#error "ROM_DATA=import needs every table's model: what a table without one is made of is not imported"
#endif
static const ModelData *sTableModel;
static int sTable = -1;

static bool PoolBoard(void)
{
    return sTable == 4 || sTable == 5 || sTable == 7;
}

static bool SkyPillar(void)
{
    return sTable == 6 && sTableModel;
}

static bool BonusCabinet(void)
{
    return sTable == 2 || sTable == 3 || PoolBoard() || SkyPillar();
}

static bool OnBonusBoard(void)
{
    return sTable >= 2;
}

/* The drain below the pool continues under the front bar. */
static float BonusLength(void)
{
    return sData->length + (PoolBoard() ? 24 : SkyPillar() ? 32 : 0);
}

/* Camera: pitch from looking straight down (degrees; kept in pitch.txt),
 * focal length in image pixels. The image is 480 pixels high (v -240 at the
 * top of the screen, 240 at the bottom) and as wide as the screen's aspect. */
#define DEFAULT_PITCH 42.0f
#define IMAGE_HALF_HEIGHT 240.0f
static float sPitchDegrees = DEFAULT_PITCH, sPitchTarget = DEFAULT_PITCH;
#define CAMERA_PITCH (sPitchDegrees * (float)M_PI / 180.0f)
#define CAMERA_FOCAL 700.0f
#define MIN_ZOOM (NX_ZOOM_MIN / 100.0f)
#define MAX_ZOOM (NX_ZOOM_MAX / 100.0f)
#define ZOOM_ANCHOR_V 240.0f
static float sZoom = 1, sZoomTarget = 1;
static bool sZoomBonus; /* sZoom is the bonus boards' */
/* Looking up or down (the right stick, kept in the settings): the image's
 * window shifted by up to LOOK_RANGE of its half height. */
#define LOOK_RANGE 0.6f
static float sLook, sLookTarget;
static int sView; /* the settings' view the camera was solved for */
static float sImageHalfWidth = 427;
#define NEAR_PLANE 20.0f
#define FAR_PLANE 3000.0f

#define BALL_RADIUS 7.5f
#define WALL_THICKNESS 3.0f
#define FLIPPER_HEIGHT 7.0f
#define RAMP_PLATE 4.0f
#define RAMP_RAIL 4.0f

typedef struct
{
    float x, y, z, u, v, nx, ny, nz;
    uint8_t r, g, b, a;
} Vertex;

static uint8_t sColour[4] = {255, 255, 255, 255};

static void Colour(unsigned r, unsigned g, unsigned b)
{
    sColour[0] = r > 255 ? 255 : r;
    sColour[1] = g > 255 ? 255 : g;
    sColour[2] = b > 255 ? 255 : b;
}

/* A mesh built on the CPU, then kept in GPU buffers (Upload); dynamic ones
 * are rebuilt every frame and go to the frame's transient memory. */
typedef struct
{
    Vertex *vertices;
    uint32_t *indices;
    unsigned vertexCount, indexCount, vertexMax, indexMax;
    NxGfxBuffer *vbo, *ibo;
    NxGfxData vertexData, indexData;
    bool dynamic;
    unsigned uploadedVertices, uploadedIndices, uploadedFrame;
} Mesh;

static const NxGfxLayout kMeshLayout = {4,
                                        {{0, 3, NXG_ATTR_FLOAT, 0, offsetof(Vertex, x)},
                                         {1, 2, NXG_ATTR_FLOAT, 0, offsetof(Vertex, u)},
                                         {2, 3, NXG_ATTR_FLOAT, 0, offsetof(Vertex, nx)},
                                         {3, 4, NXG_ATTR_UNORM8, 0, offsetof(Vertex, r)}},
                                        {sizeof(Vertex), 0},
                                        {false, false}};

/* The uniform block of the table's programs (shaders/table_block.glsl). */
typedef struct
{
    NxEnvUniforms env;
    float mvp[16], model[16], lightMvp[16];
    float material[4], lightDir[4], lightColour[4], ambient[4], lightsBox[4], lightsUv[4], eye[4], aoBox[4], display[4];
    float shadowTexel[2], board[2], shake[2], invScene[2];
    int mode, cut, live, art, lit, shadows, ao, reflect;
    float alphaRef, specular, glow, emission;
    float rubyLight[4], contact[4], pond[3][4];
} TableUniforms;

/* The depth program's (shaders/depth_block.glsl). */
typedef struct
{
    float mvp[16], model[16];
    float alphaRef, pad[3];
} DepthUniforms;

static TableUniforms sU;
static DepthUniforms sDepthU;
/* The block DrawMesh sends with each draw (the current program's), and the
 * pipeline state it draws with. */
static const void *sBlock = &sU;
static size_t sBlockSize = sizeof(sU);
static NxGfxState sState;

static NxGfxProgram sProgram;
static bool sTex0Opaque; /* unit 0 holds a texture without alpha (Bind, Textured) */
static NxGfxProgram sVariant; /* the program in use: the table's may be one of its variants (DrawMesh) */

static void UseProgram(NxGfxProgram program)
{
    NxGfx_SetProgram(program);
    sProgram = program;
    sVariant = program;
    sTex0Opaque = false;
    if (program == NXG_PROG_DEPTH)
        sBlock = &sDepthU, sBlockSize = sizeof(sDepthU);
    else
        sBlock = &sU, sBlockSize = sizeof(sU);
}

/* ── Meshes ─────────────────────────────────────────────────────────────── */

static bool MeshAlloc(Mesh *mesh, unsigned vertices, unsigned indices)
{
    mesh->vertices = malloc((vertices ? vertices : 1) * sizeof(Vertex));
    mesh->indices = malloc((indices ? indices : 1) * sizeof(uint32_t));
    mesh->vertexMax = vertices;
    mesh->indexMax = indices;
    mesh->vertexCount = mesh->indexCount = 0;
    return mesh->vertices != NULL && mesh->indices != NULL;
}

static void MeshFree(Mesh *mesh)
{
    free(mesh->vertices);
    free(mesh->indices);
    NxGfx_DestroyBuffer(&mesh->vbo);
    NxGfx_DestroyBuffer(&mesh->ibo);
    memset(mesh, 0, sizeof(*mesh));
}

static unsigned Vert(Mesh *mesh, float x, float y, float z, float u, float v, float nx, float ny, float nz)
{
    if (mesh->vertexCount >= mesh->vertexMax)
        return mesh->vertexCount ? mesh->vertexCount - 1 : 0;
    mesh->vertices[mesh->vertexCount] =
        (Vertex){x, y, z, u, v, nx, ny, nz, sColour[0], sColour[1], sColour[2], sColour[3]};
    return mesh->vertexCount++;
}

static void Tri(Mesh *mesh, unsigned a, unsigned b, unsigned c)
{
    if (mesh->indexCount + 3 > mesh->indexMax)
        return;
    mesh->indices[mesh->indexCount++] = a;
    mesh->indices[mesh->indexCount++] = b;
    mesh->indices[mesh->indexCount++] = c;
}

static void Quad(Mesh *mesh, const float p[4][3], float nx, float ny, float nz)
{
    unsigned a = Vert(mesh, p[0][0], p[0][1], p[0][2], 0, 0, nx, ny, nz);
    unsigned b = Vert(mesh, p[1][0], p[1][1], p[1][2], 0, 0, nx, ny, nz);
    unsigned c = Vert(mesh, p[2][0], p[2][1], p[2][2], 0, 0, nx, ny, nz);
    unsigned d = Vert(mesh, p[3][0], p[3][1], p[3][2], 0, 0, nx, ny, nz);
    Tri(mesh, a, b, c);
    Tri(mesh, a, c, d);
}

/* The mesh's vertices and indices into GPU memory: buffers of its own, or
 * the frame's transient memory when dynamic. */
static void UploadTransient(Mesh *mesh)
{
    mesh->vertexData = NxGfx_Transient(mesh->vertices, mesh->uploadedVertices * sizeof(Vertex), NULL);
    mesh->indexData = NxGfx_Transient(mesh->indices, mesh->uploadedIndices * sizeof(uint32_t), NULL);
    mesh->uploadedFrame = NxGfx_Frame();
}

static void Upload(Mesh *mesh, bool dynamic)
{
    mesh->dynamic = dynamic;
    mesh->uploadedVertices = mesh->vertexCount;
    mesh->uploadedIndices = mesh->indexCount;
    if (dynamic)
    {
        UploadTransient(mesh);
        return;
    }
    NxGfx_DestroyBuffer(&mesh->vbo);
    NxGfx_DestroyBuffer(&mesh->ibo);
    mesh->vbo = NxGfx_CreateBuffer(mesh->vertices, mesh->vertexCount * sizeof(Vertex));
    mesh->ibo = NxGfx_CreateBuffer(mesh->indices, mesh->indexCount * sizeof(uint32_t));
    mesh->vertexData = (NxGfxData){mesh->vbo, 0};
    mesh->indexData = (NxGfxData){mesh->ibo, 0};
}

static bool Uploaded(const Mesh *mesh)
{
    return mesh->uploadedIndices != 0;
}

/* probe=N's switches (NxTable_Option "tabledebug"): parts of the frame left
 * out, to measure them on hardware. Not for playing. */
enum
{
    DEBUG_NO_BLUR = 1,       /* the glow map's blur */
    DEBUG_NO_GLOW = 2,       /* the glow map (the last one stays) */
    DEBUG_NO_LAMP_BASE = 4,  /* the lamps' base */
    DEBUG_NO_SHADOW_MAP = 8, /* the shadow map's redraw (the last one stays) */
    DEBUG_NO_FLOOR = 16,     /* the floor's mesh */
    DEBUG_FLOOR_ONLY = 32,   /* every mesh but the floor's */
    DEBUG_BLEND_ALL = 64,    /* opaque draws blended too, as before OpaqueDraw */
    DEBUG_ONE_PROGRAM = 128, /* the general table program for every combiner */
    DEBUG_NO_FLOOR_VARIANT = 256, /* the general table program for the playfield */
    DEBUG_DEPTH_SHADER = 512, /* the shadow map's casters all with depth.frag */
    DEBUG_NO_FLOOR_SHADOWS = 1024, /* the floor's painted shadows as painted */
    DEBUG_NO_LIGHTS = 2048,  /* Ruby's redrawn lights (the board's own) */
};
static int sDebug;
static int sSceneSamples; /* the scene target's (NxTable_Draw) */
static const void *sDebugFloor;

/* The table program for the draw about to be made: the combiners most of
 * the picture is drawn with have a program of their own (table_plain.frag,
 * table_floor*.frag: table.frag with the mode fixed). */
static NxGfxProgram TableVariant(void)
{
    if (sU.cut != 0 || sU.reflect != 0 || (sDebug & DEBUG_ONE_PROGRAM))
        return NXG_PROG_TABLE;
    if (sU.mode == 0)
        return NXG_PROG_TABLE_PLAIN;
    if (sDebug & DEBUG_NO_FLOOR_VARIANT)
        return NXG_PROG_TABLE;
    switch (sU.mode)
    {
    case 1:
        return NXG_PROG_TABLE_FLOOR;
    case 10:
        return NXG_PROG_TABLE_FLOOR_RUBY;
    case 11:
        return NXG_PROG_TABLE_FLOOR_SAPPHIRE;
    default:
        return NXG_PROG_TABLE;
    }
}

/* Whether the table program's draw about to be made writes alpha 1 on every
 * pixel it keeps (table.frag): no cut-out, an opaque material, and a
 * combiner whose alpha is the material's (the playfield's, the sky's) or
 * that of a texture without alpha: plain white, and the models' sheets
 * (RGB565; their redraws at 2x and 4x and their mipmaps keep alpha 1). */
static bool OpaqueDraw(void)
{
    /* Not into a multisampled scene: there a few edge pixels came out up to
     * 3 levels apart (NVIDIA, GL), for a reason not found. */
    if (sProgram != NXG_PROG_TABLE || sSceneSamples != 0 || (sDebug & DEBUG_BLEND_ALL))
        return false;
    if (sU.cut != 0 || sU.material[3] < 1)
        return false;
    return sU.mode == 1 || sU.mode == 7 || sU.mode == 10 || sU.mode == 11 || (sU.mode != 2 && sTex0Opaque);
}

bool NxTable_Option(const char *key, int value)
{
    if (strcmp(key, "tabledebug") != 0)
        return false;
    sDebug = value;
    return true;
}

static void DrawMesh(const Mesh *mesh)
{
    if (!Uploaded(mesh))
        return;
    if (sDebug & (DEBUG_NO_FLOOR | DEBUG_FLOOR_ONLY))
        if (((sDebug & DEBUG_NO_FLOOR) != 0) == ((const void *)mesh == sDebugFloor))
            return;
    if (mesh->dynamic && mesh->uploadedFrame != NxGfx_Frame())
        UploadTransient((Mesh *)mesh); /* uploaded in an earlier frame: its memory is gone */
    if (sProgram == NXG_PROG_TABLE)
    {
        NxGfxProgram variant = TableVariant();

        if (variant != sVariant)
        {
            NxGfx_SetProgram(variant);
            sVariant = variant;
        }
    }
    else if (sProgram == NXG_PROG_DEPTH)
    {
        /* Into the shadow map (no colour written) and without a cut-out:
         * the fragments have nothing to do (depth_only.frag). */
        NxGfxProgram variant = sState.colourMask == 0 && sDepthU.alphaRef == 0 && !(sDebug & DEBUG_DEPTH_SHADER)
                                   ? NXG_PROG_DEPTH_ONLY
                                   : NXG_PROG_DEPTH;

        if (variant != sVariant)
        {
            NxGfx_SetProgram(variant);
            sVariant = variant;
        }
    }
    if (sState.blend == NXG_BLEND_ALPHA && OpaqueDraw())
    {
        /* Alpha 1 all over: the same picture without reading what is
         * under it (the scene pass is bound by memory on the Switch). */
        NxGfxState state = sState;

        state.blend = NXG_BLEND_NONE;
        NxGfx_SetState(&state);
    }
    else
        NxGfx_SetState(&sState);
    NxGfx_SetUniforms(sBlock, sBlockSize);
    NxGfx_DrawIndexed(&kMeshLayout, &mesh->vertexData, mesh->indexData, 0, mesh->uploadedIndices);
}

static const short (*sSortWalls)[11];

static int CompareWalls(const void *a, const void *b)
{
    const short *p = sSortWalls[*(const uint16_t *)a], *q = sSortWalls[*(const uint16_t *)b];
    int pa = p[1] < p[3] ? p[1] : p[3], qa = q[1] < q[3] ? q[1] : q[3];

    return pa - qa;
}

/* Walls (gen_table.py): from each collision segment (half-pixels, normal
 * towards the ball) a face towards the ball, the top and the back, in the
 * wall's colour, standing on its base (the ramp, for rails). */
static bool BuildWalls(Mesh *mesh, const short (*walls)[11], unsigned count)
{
    uint16_t *order = malloc((count + 1) * sizeof(uint16_t));

    if (order == NULL || !MeshAlloc(mesh, count * 12, count * 18))
    {
        free(order);
        return false;
    }
    for (unsigned i = 0; i < count; i++)
        order[i] = i;
    sSortWalls = walls;
    qsort(order, count, sizeof(order[0]), CompareWalls);
    for (unsigned k = 0; k < count; k++)
    {
        unsigned i = order[k];
        float x0 = walls[i][0] / 2.0f, y0 = walls[i][1] / 2.0f;
        float x1 = walls[i][2] / 2.0f, y1 = walls[i][3] / 2.0f;
        float nx = walls[i][4] / 127.0f, ny = walls[i][5] / 127.0f;
        float bx = -nx * WALL_THICKNESS, by = -ny * WALL_THICKNESS;
        float base = walls[i][6], top = base + walls[i][7];
        const float face[4][3] = {{x0, y0, base}, {x1, y1, base}, {x1, y1, top}, {x0, y0, top}};
        const float cap[4][3] = {{x0, y0, top}, {x1, y1, top}, {x1 + bx, y1 + by, top}, {x0 + bx, y0 + by, top}};
        const float back[4][3] = {{x0 + bx, y0 + by, top}, {x1 + bx, y1 + by, top}, {x1 + bx, y1 + by, base},
                                  {x0 + bx, y0 + by, base}};

        Colour(walls[i][8], walls[i][9], walls[i][10]);
        Quad(mesh, face, nx, ny, 0);
        Colour(walls[i][8] + (255 - walls[i][8]) / 3, walls[i][9] + (255 - walls[i][9]) / 3,
               walls[i][10] + (255 - walls[i][10]) / 3);
        Quad(mesh, cap, 0, 0, 1);
        Colour(walls[i][8], walls[i][9], walls[i][10]);
        Quad(mesh, back, -nx, -ny, 0);
    }
    free(order);
    Colour(255, 255, 255);
    return true;
}

/* One part of a modelled table: its triangles with their colours. */
static bool BuildModelPart(Mesh *mesh, const float (*tris)[3][8], const unsigned char (*colours)[3][3],
                           unsigned count)
{
    if (!MeshAlloc(mesh, count * 3 + 3, count * 3 + 3))
        return false;
    for (unsigned t = 0; t < count; t++)
    {
        unsigned i[3];
        for (unsigned k = 0; k < 3; k++)
        {
            const float *v = tris[t][k];
            Colour(colours[t][k][0], colours[t][k][1], colours[t][k][2]);
            i[k] = Vert(mesh, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
        }
        Tri(mesh, i[0], i[1], i[2]);
    }
    Colour(255, 255, 255);
    return true;
}

/* Ramp height at a ramp cell, 0 off the ramps. */
static int RampCell(int cx, int cy)
{
    if (cx < 0 || cy < 0 || cx >= sData->rampColumns || cy >= sData->rampRows)
        return 0;
    return sData->rampHeight[cy * sData->rampColumns + cx];
}

/* Height of a ramp cell corner: the highest of the ramp cells around it. */
static float RampCorner(int x, int y)
{
    int h = RampCell(x - 1, y - 1);
    if (RampCell(x, y - 1) > h) h = RampCell(x, y - 1);
    if (RampCell(x - 1, y) > h) h = RampCell(x - 1, y);
    if (RampCell(x, y) > h) h = RampCell(x, y);
    return h;
}

float NxTable_RampHeightAt(float x, float y)
{
    int cx = (int)x / sData->rampCell, cy = (int)y / sData->rampCell, h = 0;

    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (RampCell(cx + dx, cy + dy) > h)
                h = RampCell(cx + dx, cy + dy);
    return h;
}

/* A ramp cell or one beside it: on solid ramps the surface reaches a cell
 * past the ramp, for the alpha test to cut it along the smooth outline. */
static bool RampSurfaceCell(int x, int y, bool solid)
{
    if (RampCell(x, y))
        return true;
    if (!solid)
        return false;
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++)
            if (RampCell(x + dx, y + dy))
                return true;
    return false;
}

static void RampSide(Mesh *mesh, const short *f, float below, float above)
{
    float x0 = f[0] / 16.0f, y0 = f[1] / 16.0f, x1 = f[2] / 16.0f, y1 = f[3] / 16.0f;
    float nx = f[4] / 127.0f, ny = f[5] / 127.0f, z0 = f[6], z1 = f[7];
    unsigned a = Vert(mesh, x0, y0, fmaxf(0, z0 - below), 0, 0, nx, ny, 0);
    unsigned b = Vert(mesh, x1, y1, fmaxf(0, z1 - below), 0, 0, nx, ny, 0);
    unsigned d = Vert(mesh, x1, y1, z1 + above, 0, 0, nx, ny, 0);
    unsigned e = Vert(mesh, x0, y0, z0 + above, 0, 0, nx, ny, 0);

    Tri(mesh, a, b, d);
    Tri(mesh, a, d, e);
}

/* The ramps: a surface over the ramp cells at their corners' heights (a
 * cell beyond them on solid ramps, cut along the smooth outline by the ramp
 * mask); solid ramps get sides and rails along the outline, wire ramps have
 * rails instead (BuildWalls). */
static bool BuildRamps(Mesh *mesh, Mesh *sides)
{
    int columns = sData->rampColumns, rows = sData->rampRows;
    const float c = sData->rampCell;
    bool solid = sData->wallCount <= 1;
    unsigned n = solid ? sData->rampFaceCount : 0, cells = 0;

    for (int y = 0; y < rows; y++)
        for (int x = 0; x < columns; x++)
            cells += RampSurfaceCell(x, y, solid);
    if (!MeshAlloc(mesh, 4 * cells + 4, 6 * cells + 6) || !MeshAlloc(sides, 8 * n + 8, 12 * n + 12))
        return false;
    for (int y = 0; y < rows; y++)
        for (int x = 0; x < columns; x++)
        {
            float h00, h10, h01, h11, gx, gy, len;

            if (!RampSurfaceCell(x, y, solid))
                continue;
            h00 = RampCorner(x, y), h10 = RampCorner(x + 1, y);
            h01 = RampCorner(x, y + 1), h11 = RampCorner(x + 1, y + 1);
            gx = (h10 + h11 - h00 - h01) / (2 * c);
            gy = (h01 + h11 - h00 - h10) / (2 * c);
            len = sqrtf(gx * gx + gy * gy + 1);
            float u0 = x * c / BOARD_WIDTH, u1 = (x + 1) * c / BOARD_WIDTH;
            float v0 = 1 - y * c / sData->rampTextureRows, v1 = 1 - (y + 1) * c / sData->rampTextureRows;
            unsigned a = Vert(mesh, x * c, y * c, h00, u0, v0, -gx / len, -gy / len, 1 / len);
            unsigned b = Vert(mesh, (x + 1) * c, y * c, h10, u1, v0, -gx / len, -gy / len, 1 / len);
            unsigned d = Vert(mesh, (x + 1) * c, (y + 1) * c, h11, u1, v1, -gx / len, -gy / len, 1 / len);
            unsigned e = Vert(mesh, x * c, (y + 1) * c, h01, u0, v1, -gx / len, -gy / len, 1 / len);
            Tri(mesh, a, b, d);
            Tri(mesh, a, d, e);
        }
    for (unsigned i = 0; i < n; i++)
    {
        const short *f = sData->rampFaces[i];
        Colour(f[8], f[9], f[10]);
        RampSide(sides, f, RAMP_PLATE, 0);
        Colour(f[11], f[12], f[13]);
        RampSide(sides, f, 0, RAMP_RAIL);
    }
    Colour(255, 255, 255);
    return true;
}

/* The relief (gen_table.py): per pixel, distance codes to the outlines of
 * its two levels (128 on the outline, inside above) and which surfaces cover
 * the pixel. Outside the board's rows: the cabinet. */
enum
{
    COVER_FLOOR = 1,
    COVER_WALLS = 2,
    COVER_CABINET = 4,
};

static const unsigned char *ShapeAt(int x, int y)
{
    static const unsigned char cabinet[3] = {255, 255, COVER_CABINET};

    if (y < 0 || y >= sData->shapeRows)
        return cabinet;
    x = x < 0 ? 0 : x > 255 ? 255 : x;
    return sData->shape[y * 256 + x];
}

static float ReliefAt(int x, int y)
{
    const unsigned char *p;

    if (sTableModel != NULL)
        return x < 0 || x >= 256 || y < 0 || y >= (int)sTableModel->heightRows ? 0
                                                                              : sTableModel->heights[y * 256 + x];
    p = ShapeAt(x, y);
    return p[1] > 128 ? sData->cabinetHeight : p[0] > 128 ? sData->wallHeight : 0;
}

static bool Covered(int x, int y, unsigned bit)
{
    if (sData->shape == NULL)
        return bit == COVER_FLOOR && sData->floorCover[y * 256 + x];
    return ShapeAt(x, y)[2] & bit;
}

/* One level of the relief's tops (or the floor): rectangles over the pixels
 * the cover bit marks, at height h, textured like the floor (runs along a
 * row grow down while the rows below repeat them). Counted first (a mesh
 * without storage), then made. */
static unsigned ReliefTops(Mesh *mesh, unsigned bit, float h)
{
    const float tv = 1.0f / sData->floorRows, tu = 1.0f / BOARD_WIDTH;
    enum { MAX_RUNS = 128 };
    static struct
    {
        int x0, x1, y0;
        bool open;
    } runs[MAX_RUNS], next[MAX_RUNS];
    int count = 0, rows = sData->shapeRows;
    unsigned quads = 0;

    for (int y = 0; y <= rows; y++)
    {
        int nextCount = 0;

        for (int x = 0; y < rows && x < 256 && nextCount < MAX_RUNS;)
        {
            int end = x + 1, y0 = y;
            if (!Covered(x, y, bit))
            {
                x++;
                continue;
            }
            while (end < 256 && Covered(end, y, bit))
                end++;
            for (int i = 0; i < count; i++)
                if (runs[i].open && runs[i].x0 == x && runs[i].x1 == end)
                {
                    y0 = runs[i].y0;
                    runs[i].open = false;
                    break;
                }
            next[nextCount].x0 = x, next[nextCount].x1 = end, next[nextCount].y0 = y0, next[nextCount].open = true;
            nextCount++;
            x = end;
        }
        for (int i = 0; i < count; i++)
        {
            if (!runs[i].open)
                continue;
            quads++;
            if (mesh->vertices == NULL)
                continue;
            float x0 = runs[i].x0, x1 = runs[i].x1, y0 = runs[i].y0, y1 = y;
            unsigned a = Vert(mesh, x0, y0, h, x0 * tu, 1 - y0 * tv, 0, 0, 1);
            unsigned b = Vert(mesh, x1, y0, h, x1 * tu, 1 - y0 * tv, 0, 0, 1);
            unsigned d = Vert(mesh, x1, y1, h, x1 * tu, 1 - y1 * tv, 0, 0, 1);
            unsigned e = Vert(mesh, x0, y1, h, x0 * tu, 1 - y1 * tv, 0, 0, 1);
            Tri(mesh, a, b, d);
            Tri(mesh, a, d, e);
        }
        memcpy(runs, next, nextCount * sizeof(next[0]));
        count = nextCount;
    }
    return quads;
}

static bool BuildTops(Mesh *mesh, unsigned bit, float h)
{
    unsigned quads;

    memset(mesh, 0, sizeof(*mesh));
    if (BonusCabinet() && sTableModel && bit == COVER_FLOOR)
        return true; /* Bonus cabinets include their own floor. */
    if (sTable == 1 && sTableModel && bit == COVER_FLOOR)
    {
        /* Wire rails leave the sand visible even under the ramp mask. */
        if (!MeshAlloc(mesh, 4, 6))
            return false;
        float y = sData->length, v = 1 - y / sData->floorRows;
        Vert(mesh, 0, 0, h, 0, 1, 0, 0, 1);
        Vert(mesh, BOARD_WIDTH, 0, h, 1, 1, 0, 0, 1);
        Vert(mesh, BOARD_WIDTH, y, h, 1, v, 0, 0, 1);
        Vert(mesh, 0, y, h, 0, v, 0, 0, 1);
        Tri(mesh, 0, 1, 2);
        Tri(mesh, 0, 2, 3);
        return true;
    }
    quads = ReliefTops(mesh, bit, h);
    if (!MeshAlloc(mesh, quads * 4 + 4, quads * 6 + 6))
        return false;
    ReliefTops(mesh, bit, h);
    return true;
}

/* The relief's vertical faces along its outlines (gen_table.py), plain in
 * the colour of the art behind them. */
static bool BuildFaces(Mesh *mesh)
{
    unsigned n = sData->faceCount;

    if (!MeshAlloc(mesh, n * 4, n * 6))
        return false;
    for (unsigned i = 0; i < n; i++)
    {
        const short *f = sData->faces[i];
        float x0 = f[0] / 16.0f, y0 = f[1] / 16.0f, x1 = f[2] / 16.0f, y1 = f[3] / 16.0f;
        float nx0 = f[4] / 127.0f, ny0 = f[5] / 127.0f, nx1 = f[6] / 127.0f, ny1 = f[7] / 127.0f;
        float lo = f[8], hi = f[9];

        if (hi <= lo)
            continue;
        Colour(f[10], f[11], f[12]);
        unsigned a = Vert(mesh, x0, y0, lo, 0, 0, nx0, ny0, 0);
        unsigned b = Vert(mesh, x1, y1, lo, 0, 0, nx1, ny1, 0);
        unsigned d = Vert(mesh, x1, y1, hi, 0, 0, nx1, ny1, 0);
        unsigned e = Vert(mesh, x0, y0, hi, 0, 0, nx0, ny0, 0);
        Tri(mesh, a, b, d);
        Tri(mesh, a, d, e);
    }
    Colour(255, 255, 255);
    return true;
}

#ifdef ROM_IMPORT
static NxRomFlippers sFlippers;
#define kFlipperFrames sFlippers.frames
#endif

/* Keep each collision outline. Inset the white face along the angle
 * bisectors, leaving the blue rim and the darker rubber edge of the sprite. */
static bool BuildFlipper(Mesh *mesh, unsigned frame)
{
    const int16_t (*p)[2] = (const int16_t (*)[2])kFlipperFrames[frame].points;
    unsigned n = kFlipperFrames[frame].count;
    enum
    {
        SEG = 12
    };
    const float h = FLIPPER_HEIGHT;

    if (!MeshAlloc(mesh, n * 9 + 2 * SEG + 1, n * 15 + SEG * 9))
        return false;
    for (unsigned i = 0; i < n; i++)
    {
        unsigned a = (i + n - 1) % n, b = (i + 1) % n;
        float ax = p[i][0] - p[a][0], ay = p[i][1] - p[a][1];
        float bx = p[b][0] - p[i][0], by = p[b][1] - p[i][1];
        float la = hypotf(ax, ay), lb = hypotf(bx, by);
        ax /= la, ay /= la, bx /= lb, by /= lb;
        float k = 0.85f / fmaxf(0.65f, 1 + ax * bx + ay * by);
        Vert(mesh, p[i][0] * 0.5f - k * (ay + by), p[i][1] * 0.5f + k * (ax + bx), h, 0, 0, 0, 0, 1);
    }
    for (unsigned t = 0; t < kFlipperFrames[frame].triangleCount; t++)
    {
        const unsigned char *tri = kFlipperFrames[frame].triangles[t];
        Tri(mesh, tri[0], tri[1], tri[2]);
    }
    for (unsigned i = 0; i < n; i++)
    {
        unsigned j = (i + 1) % n;
        float x = p[i][0] * .5f, y = p[i][1] * .5f, u = p[j][0] * .5f, v = p[j][1] * .5f;
        float len = hypotf(u - x, v - y), nx = (v - y) / len, ny = (x - u) / len;
        const Vertex *a = &mesh->vertices[i], *b = &mesh->vertices[j];
        const float side[4][3] = {{x, y, 0}, {u, v, 0}, {u, v, h - 1}, {x, y, h - 1}};
        const float rim[4][3] = {{x, y, h - 1}, {u, v, h - 1}, {b->x, b->y, h}, {a->x, a->y, h}};
        Colour(60, 110, 190);
        Quad(mesh, side, nx, ny, 0);
        Colour(132, 190, 255);
        Quad(mesh, rim, nx * .7f, ny * .7f, .714f);
    }

    /* The round blue pivot stays put as the tip sweeps up. */
    Colour(52, 94, 178);
    unsigned start = mesh->vertexCount;
    for (unsigned ring = 0; ring < 2; ring++)
    {
        float radius = ring ? 1.08f : 2.03f;
        for (unsigned i = 0; i < SEG; i++)
        {
            float a = 2 * (float)M_PI * i / SEG;
            Vert(mesh, 13 + radius * cosf(a), 24.5f + radius * sinf(a), h + .14f, 0, 0, 0, 0, 1);
        }
    }
    Colour(245, 251, 255);
    unsigned centre = Vert(mesh, 13, 24.5f, h + .34f, 0, 0, 0, 0, 1);
    for (unsigned i = 0; i < SEG; i++)
    {
        unsigned a = start + i, b = start + (i + 1) % SEG;
        Tri(mesh, a, b, a + SEG);
        Tri(mesh, b, b + SEG, a + SEG);
        Tri(mesh, a + SEG, b + SEG, centre);
    }
    return true;
}

/* A flat disc of the ball's radius (its shadow), centred on the origin. */
static bool BuildDisc(Mesh *mesh)
{
    enum { SEGMENTS = 24 };

    if (!MeshAlloc(mesh, SEGMENTS + 1, SEGMENTS * 3))
        return false;
    Vert(mesh, 0, 0, 0, 0, 0, 0, 0, 1);
    for (unsigned s = 0; s < SEGMENTS; s++)
    {
        float a = 2 * (float)M_PI * s / SEGMENTS;
        Vert(mesh, cosf(a) * BALL_RADIUS, sinf(a) * BALL_RADIUS, 0, 0, 0, 0, 0, 1);
        Tri(mesh, 0, 1 + s, 1 + (s + 1) % SEGMENTS);
    }
    return true;
}

/* Join consecutive circular sections of the shell or the front latch. */
static void JoinRings(Mesh *mesh, unsigned segments)
{
    unsigned first = mesh->vertexCount - 2 * segments;
    for (unsigned i = 0; i < segments; i++)
    {
        unsigned a = first + i, b = first + (i + 1) % segments;
        Tri(mesh, a, b, a + segments);
        Tri(mesh, b, b + segments, a + segments);
    }
}

/* The shells meet along local Y. The trail uses a plain, coarser sphere
 * so overlapping additive copies do not accumulate extra button layers. */
enum BallPart { BALL_WHOLE, BALL_TRAIL, BALL_LID, BALL_CUP };
static bool BuildBall(Mesh *mesh, enum BallPart part)
{
    bool trail = part == BALL_TRAIL;
    /* Radial profile of the raised latch, from the black bezel through
     * the pale inset ring and its groove to the convex push button.
     * Lengths are fractions of BALL_RADIUS. */
    static const struct
    {
        float radius, z, normalRadius;
        unsigned colour;
    } latch[] = {
        {0.37f, 0.905f, 0.95f, 0x080910},
        {0.36f, 0.968f, 0.60f, 0x181A25},
        {0.33f, 0.994f, 0.18f, 0x0B0B12},
        {0.25f, 0.999f, 0.00f, 0x080912},
        {0.23f, 1.012f, 0.28f, 0xE2E9F3},
        {0.17f, 1.012f, 0.00f, 0xFFFFFF},
        {0.16f, 1.006f, 0.00f, 0x34394B},
        {0.13f, 1.006f, 0.00f, 0x34394B},
        {0.12f, 1.032f, 0.45f, 0xFAFCFF},
    };
    const unsigned segments = trail ? 12 : 24, steps = trail ? 4 : 8;
    const unsigned latchRings = sizeof(latch) / sizeof(latch[0]);
    const unsigned shellRings = trail ? 2 * steps + 1 : 2 * (steps + 2);
    bool half = part == BALL_LID || part == BALL_CUP;
    const unsigned rings = (half ? shellRings / 2 + 1 : shellRings) + (trail || part == BALL_CUP ? 0 : latchRings);

    if (!MeshAlloc(mesh, rings * segments + 2, rings * segments * 6))
        return false;
    Colour(255, 255, 255);
    unsigned start = part == BALL_CUP ? shellRings / 2 : 0;
    unsigned end = part == BALL_LID ? shellRings / 2 : shellRings;
    for (unsigned row = start; row < end; row++)
    {
        float angle, size = BALL_RADIUS;
        if (trail)
            angle = (float)M_PI * (row / (2.0f * steps) - 0.5f);
        else
        {
            /* The lip of each shell rolls inward to meet a recessed band. */
            bool red = row < shellRings / 2;
            unsigned r = red ? steps + 1 - row : row - (steps + 2);
            if (r == 0)
            {
                angle = 0.09f;
                size *= 0.98f;
                Colour(9, 10, 17);
            }
            else
            {
                angle = 0.12f + ((float)M_PI / 2 - 0.12f) * (r - 1) / steps;
                if (red)
                    Colour(245, 12, 24);
                else
                    Colour(249, 250, 255);
            }
            if (red)
                angle = -angle;
        }
        float y = sinf(angle), radius = cosf(angle);
        for (unsigned i = 0; i < segments; i++)
        {
            float a = 2 * (float)M_PI * i / segments;
            float nx = cosf(a) * radius, nz = sinf(a) * radius;
            Vert(mesh, size * nx, size * y, size * nz, nx, 1 + y, nx, y, nz);
        }
        if (row > start)
            JoinRings(mesh, segments);
    }
    if (trail)
        return true;
    if (half)
    {
        // Close the equator with a luminous interior. The push button
        // remains attached to the lid and follows it around the hinge.
        unsigned rim = part == BALL_LID ? mesh->vertexCount - segments : 0;
        float dir = part == BALL_LID ? 1 : -1;
        Colour(255, 164, 196);
        for (unsigned i = 0; i < segments; i++)
        {
            Vertex v = mesh->vertices[rim + i];
            Vert(mesh, v.x, v.y, v.z, 2, 0, 0, dir, 0);
        }
        Colour(255, 255, 255);
        unsigned centre = Vert(mesh, 0, 0, 0, 3, 0, 0, dir, 0);
        for (unsigned i = 0; i < segments; i++)
        {
            unsigned a = centre - segments + i, b = centre - segments + (i + 1) % segments;
            Tri(mesh, centre, dir > 0 ? b : a, dir > 0 ? a : b);
        }
        if (part == BALL_CUP)
            return true;
    }

    for (unsigned r = 0; r < latchRings; r++)
    {
        unsigned rgb = latch[r].colour;
        float radius = latch[r].radius * BALL_RADIUS, nr = latch[r].normalRadius;
        Colour(rgb >> 16, (rgb >> 8) & 255, rgb & 255);
        for (unsigned i = 0; i < segments; i++)
        {
            float a = 2 * (float)M_PI * i / segments, x = cosf(a), y = sinf(a);
            Vert(mesh, radius * x, radius * y, latch[r].z * BALL_RADIUS, 0, 0,
                 nr * x, nr * y, sqrtf(1 - nr * nr));
        }
        if (r)
            JoinRings(mesh, segments);
    }
    Colour(255, 255, 255);
    unsigned centre = Vert(mesh, 0, 0, 1.048f * BALL_RADIUS, 0, 0, 0, 0, 1);
    for (unsigned i = 0; i < segments; i++)
        Tri(mesh, centre, centre - segments + i, centre - segments + (i + 1) % segments);
    return true;
}

/* ── Textures ───────────────────────────────────────────────────────────── */

static NxGfxTexture *Texture(unsigned width, unsigned height, NxGfxFormat format, const void *pixels,
                             NxGfxSampler sampler)
{
    NxGfxTexture *tex = NxGfx_CreateTexture(width, height, format, sampler == NXG_SAMPLE_MIPMAPS ? 0 : 1, 0, sampler,
                                            0);

    if (tex != NULL && pixels != NULL)
    {
        NxGfx_Upload(tex, 0, 0, 0, width, height, pixels, 0);
        if (sampler == NXG_SAMPLE_MIPMAPS)
            NxGfx_GenerateMipmaps(tex);
    }
    return tex;
}

/* 16-bit art (RGB5A1 as GL's UNSIGNED_SHORT_5_5_5_1, or RGB565) as RGBA8. */
static NxGfxTexture *ArtTexture(unsigned width, unsigned height, const unsigned short *pixels, bool rgb565,
                                NxGfxSampler sampler)
{
    uint32_t *rgba = malloc((size_t)width * height * 4);
    NxGfxTexture *tex;

    if (rgba == NULL)
        NxPlatform_Fatal("no memory for a texture");
    for (size_t i = 0; i < (size_t)width * height; i++)
    {
        unsigned p = pixels[i], r = p >> 11, g, b, a;
        if (rgb565)
            g = (p >> 5) & 63, g = g << 2 | g >> 4, b = p & 31, a = 255;
        else
            g = (p >> 6) & 31, g = g << 3 | g >> 2, b = (p >> 1) & 31, a = p & 1 ? 255 : 0;
        r = r << 3 | r >> 2, b = b << 3 | b >> 2;
        rgba[i] = r | g << 8 | b << 16 | a << 24;
    }
    tex = Texture(width, height, NXG_RGBA8, rgba, sampler);
    free(rgba);
    return tex;
}

static void DeleteTexture(NxGfxTexture **tex)
{
    NxGfx_DestroyTexture(tex);
}

/* ── Programs ───────────────────────────────────────────────────────────── */

/* The shaders are in switch_port/shaders: table.vert/table.frag (the
 * table's surfaces, lit per pixel), glass.frag, glass_copy.frag and
 * display.frag (sharing table_block.glsl), depth.*, flat.*, and the passes
 * building the effects' maps (scale2x, glow, lamp_base, blur). */

static const NxGfxState kOpaque = {NXG_BLEND_NONE, NXG_DEPTH_OFF, NXG_CULL_NONE, 15, 0, 0};

/* ── State ──────────────────────────────────────────────────────────────── */

#include "ruby_inserts.h"

static NxGfxTexture *sWhite, *sFloorTex, *sRampTex, *sRampMaskTex, *sShapeTex, *sModelTopTex, *sModelRampTex;
static NxGfxTexture *sFloorDetails, *sFieldInserts;
static NxGfxTexture *sLayerTex[2], *sOverlayTex, *sAtlasTex;
enum { GRIP_STEPS = 6 };
/* The overlay's BG0 alone (the HUD row and the machine's display: no screen
 * sprite runs into them) and its sprites alone (their rows below the
 * picture: panels rising from the GBA screen's bottom). */
static NxGfxTexture *sOverlayHudTex, *sOverlayLowTex;
static Mesh sBoulders[3];
static Mesh sCanopy, sNet, sCrystals, sIndicator, sMultiplier, sPlunger, sHand, sFingers[GRIP_STEPS + 1], sSocket;
static Mesh sModelTops, sModelSides, sModelRampTops, sModelLiveTops, sRamps, sRampSides, sFloorTops, sWallTops,
    sCabinetTops, sFaces, sWalls, sBall, sLid, sCup, sTrailBall, sShadow;
static Mesh sFlipper[11], sShopLeaves[2], sSling[5];
static bool sReady;

static bool HasMachine(void)
{
#ifdef RUBY_MODEL_MACHINE
    if (sTable == 0 && sTableModel)
        return true;
#endif
#ifdef SAPPHIRE_MODEL_MACHINE
    if (sTable == 1 && sTableModel)
        return true;
#endif
#ifdef DUSCLOPS_MODEL_MACHINE
    if (sTable == 2 && sTableModel)
        return true;
#endif
#ifdef KYOGRE_MODEL_MACHINE
    if (sTable == 4 && sTableModel)
        return true;
#endif
#ifdef GROUDON_MODEL_MACHINE
    if (sTable == 5 && sTableModel)
        return true;
#endif
#ifdef RAYQUAZA_MODEL_MACHINE
    if (sTable == 6 && sTableModel)
        return true;
#endif
#ifdef SPHEAL_MODEL_MACHINE
    if (sTable == 7 && sTableModel)
        return true;
#endif
#ifdef KECLEON_MODEL_MACHINE
    if (sTable == 3 && sTableModel)
        return true;
#endif
    return false;
}

/* The diagonal band between the two posts kicks out towards the ball
 * and settles back. This is purely visual: the GBA already gave the
 * ball its impulse. Mirror the same local mesh for the right side. */
static bool BuildSling(Mesh *mesh, unsigned remaining)
{
    static const float kick[] = {0, 0.6f, 2.4f, 4.1f, 1.7f};
    const float h = HasMachine() ? 7.5f : sData->wallHeight;
    const bool ruby = sTable == 0;
    enum
    {
        SPANS = 8,
        SIDES = 6
    };

    if (!MeshAlloc(mesh, (SPANS + 1) * SIDES + 16, SPANS * SIDES * 6 + 60))
        return false;
    if (remaining)
    {
        /* Same lit colours as the wedge tiles. Keep the bevel visible. */
        static const float cap[][2] = {{67.6f, 344.4f}, {68.2f, 343.7f}, {85.8f, 370.4f},
                                       {85.2f, 373.0f}, {69.5f, 362.4f}, {67.6f, 362.4f}};
        Colour(255, ruby ? 218 : 255, ruby ? 153 : 255);
        for (unsigned i = 0; i < 6; i++)
            Vert(mesh, cap[i][0], cap[i][1], h + .18f, 0, 0, 0, 0, 1);
        for (unsigned i = 1; i < 5; i++)
            Tri(mesh, 0, i, i + 1);
    }
    if (remaining)
        Colour(ruby ? 255 : 96, ruby ? 147 : 255, ruby ? 12 : 168);
    else if (ruby)
        Colour(201, 12, 57);
    else
        Colour(5, 159, 60);
    for (unsigned i = 0; i <= SPANS; i++)
    {
        float t = (float)i / SPANS, bow = kick[remaining] * 4 * t * (1 - t);
        float x = 68.7f + 18.6f * t + .835f * bow, y = 343 + 28 * t - .55f * bow;
        for (unsigned j = 0; j < SIDES; j++)
        {
            float a = 2 * (float)M_PI * j / SIDES;
            float nx = .835f * cosf(a), ny = -.55f * cosf(a), nz = sinf(a);
            Vert(mesh, x + nx, y + ny, h - 1.65f + nz * 1.4f, 0, 0, nx, ny, nz);
        }
        if (i)
            JoinRings(mesh, SIDES);
    }
    Colour(255, 255, 255);
    return true;
}

/* The model already includes the launcher's bezel and shaft. Separate
 * its red grip at the joint (machine.py, machine.controls) so it can
 * travel without stretching the cabinet or requiring a new model file. */
static void RemoveFixedGrip(Mesh *mesh)
{
    unsigned out = 0;
    for (unsigned i = 0; i < mesh->indexCount; i += 3)
    {
        bool grip = true;
        for (unsigned j = 0; j < 3; j++)
        {
            const Vertex *v = &mesh->vertices[mesh->indices[i + j]];
            if (v->y < 499 || v->x < 225 || v->x > 259 || v->z < -37 || v->z > -3)
                grip = false;
        }
        if (!grip)
            for (unsigned j = 0; j < 3; j++)
                mesh->indices[out++] = mesh->indices[i + j];
    }
    mesh->indexCount = out;
}

/* Oval cross sections swept down a curved centre line. The Y axis
 * points towards the player, with the origin at the grip's centre. */
typedef struct
{
    float x, y, z, width, height;
} Section;

static void Sweep(Mesh *mesh, const Section *p, unsigned count, unsigned sides, unsigned rgb, bool finger)
{
    Colour(rgb >> 16, (rgb >> 8) & 255, rgb & 255);
    for (unsigned i = 0; i < count; i++)
    {
        const Section *a = &p[i ? i - 1 : i], *b = &p[i + 1 < count ? i + 1 : i];
        /* Fingers curl around the knob in YZ. The thumb and wrist
         * sweep across the grip in XY. */
        float dx = finger ? b->z - a->z : b->x - a->x, dy = b->y - a->y;
        float length = hypotf(dx, dy);
        dx /= length, dy /= length;
        float slope = (a->width - b->width) / length;
        float inv = 1 / sqrtf(1 + slope * slope);
        for (unsigned j = 0; j < sides; j++)
        {
            float angle = 2 * (float)M_PI * j / sides;
            float u = cosf(angle), v = sinf(angle);
            float nx = (dy * u + dx * slope) * inv, ny = (-dx * u + dy * slope) * inv;
            float x = dy * u * p[i].width, z = v * p[i].height;
            Vert(mesh, p[i].x + (finger ? z : x), p[i].y - dx * u * p[i].width, p[i].z + (finger ? x : z), 0, 0,
                 finger ? v * inv : nx, ny, finger ? nx : v * inv);
        }
        if (i)
            JoinRings(mesh, sides);
    }
}

#define SWEEP(mesh, path, sides, colour) Sweep(mesh, path, sizeof(path) / sizeof(path[0]), sides, colour, false)

static bool BuildLauncher(void)
{
    static const Section stem[] = {{0, -61, 0, 4.6f, 4.6f}, {0, -8, 0, 4.6f, 4.6f}};
    static const Section knob[] = {{0, -11, 0, 5, 5}, {0, -9, 0, 14, 14}, {0, -5, 0, 16, 16},
                                   {0, 4, 0, 16, 16}, {0, 9, 0, 12, 12},  {0, 10, 0, 0, 0}};
    static const Section mount[] = {{0, -36, 0, 20, 20}, {0, -32, 0, 20, 20}, {0, -27, 0, 14, 14}, {0, -26, 0, 5, 5}};
    static const Section sleeve[] = {{3, 34, 0, 14, 11}, {4, 44, 0, 17, 13}, {16, 142, -22, 23, 19}};
    static const Section cuff[] = {{3, 24, 1, 15, 11}, {3, 26, 1, 17, 13}, {3, 35, 0, 17, 13}, {4, 37, 0, 15, 11}};
    static const Section stripe[] = {{3, 31, .5f, 17.4f, 13.4f}, {3, 34, .2f, 17.4f, 13.4f}};
    static const Section palm[] = {{1, -6, 12, 14, 3}, {1, -2, 13, 19, 5}, {1, 5, 11, 20, 8},
                                   {2, 12, 5, 20, 13}, {3, 21, 2, 16, 11}, {3, 28, 1, 14, 10}};
    static const Section thenar[] = {
        {0, 21, 1, 5, 5}, {-9, 15, 2, 9, 10}, {-16, 9, 3, 8, 9}, {-20, 3, 5, 7, 7}, {-20, 1, 5, 6, 6}};
    static const Section panel[] = {
        {1, 1, 16, 9, 1}, {1, 5, 16, 14, 4}, {2, 13, 14, 13, 5}, {3, 20, 11, 9, 3}, {3, 22, 10, 6, 1}};

    if (!MeshAlloc(&sPlunger, 128, 768) || !MeshAlloc(&sSocket, 64, 384) || !MeshAlloc(&sHand, 608, 3648))
        return false;
    SWEEP(&sSocket, mount, 16, 0x8899BA);
    SWEEP(&sPlunger, stem, 10, 0xC6D9EE);
    SWEEP(&sPlunger, knob, 16, 0xE50D32);
    SWEEP(&sHand, sleeve, 12, 0x254493);
    SWEEP(&sHand, cuff, 16, 0xB51935);
    SWEEP(&sHand, stripe, 16, 0xFFC64A);
    SWEEP(&sHand, palm, 16, 0x192442);
    SWEEP(&sHand, panel, 12, 0x344D86);
    /* Embroidered chevron follows the slope of the back of the glove. */
    Colour(255, 209, 71);
    for (int side = -1; side <= 1; side += 2)
    {
        float patch[4][3] = {{2, 8, 21.3f}, {2 + side * 9, 11, 19.9f}, {2 + side * 9, 15, 18.3f}, {2, 12, 20.5f}};
        Quad(&sHand, patch, 0, .32f, .95f);
    }
    SWEEP(&sHand, thenar, 12, 0x243254);
    /* Precompute the grip once. Each joint turns progressively around
     * the knob so the fingertips travel in arcs instead of cutting through it. */
    for (unsigned pose = 0; pose <= GRIP_STEPS; pose++)
    {
        Mesh *mesh = &sFingers[pose];
        if (!MeshAlloc(mesh, 432, 2592))
            return false;
        float close = (float)pose / GRIP_STEPS, open = 1 - close;
        Section thumb[] = {{-19, 5, 5, 5, 5},
                           {-21, 1, 5, 6, 6},
                           {-22 - 4 * open, -5, 4, 5, 5},
                           {-21 - 10 * open, -10 + 2 * open, 2, 4.7f, 4.7f},
                           {-19 - 15 * open, -13 + 4 * open, 1, 3.5f, 3.5f},
                           {-17 - 19 * open, -15 + 5 * open, 1, 0, 0}};
        SWEEP(mesh, thumb, 10, 0xEE9E70);
        /* Base x, height, radius, length scale, lateral spread and closed offset.
         * Leave clearance for the shaft between the middle and ring fingers. */
        static const float digits[][6] = {{-13, 11, 4.6f, .94f, -7, -2},
                                          {-3, 13, 4.8f, 1, -2, -3},
                                          {7, 12, 4.5f, .97f, 4, 6},
                                          {16, 9, 3.9f, .78f, 9, 5}};
        for (unsigned i = 0; i < 4; i++)
        {
            float x = digits[i][0], h = digits[i][1], r = digits[i][2], length = digits[i][3];
            float spread = digits[i][4] * open + digits[i][5] * close;
            Section glove[] = {{x * .8f, 10, 9, 5, 5},
                               {x, 4, h - 1, r + 1, r + .6f},
                               {x, -2, h + 1, r + 1, r + .7f},
                               {x, -8, h + 1, r + .6f, r + .6f},
                               {x, -9, h + 1, r, r}};
            if (!pose)
                Sweep(&sHand, glove, 5, 10, 0x263660, true);
            Section finger[9] = {{x, -6, h + 1, r - .5f, r - .5f}};
            static const float joints[][3] = {{5, .14f, 1},     {5, .42f, 1},    {4, .88f, .95f},  {5, 1.43f, .9f},
                                              {5, 1.65f, .85f}, {4, 2.14f, .8f}, {3, 2.52f, .65f}, {2, 2.7f, 0}};
            float y = -6, z = h + 1;
            for (unsigned j = 0; j < 8; j++)
            {
                float angle = joints[j][1] * close + (.10f + .025f * j) * open;
                float step = joints[j][0] * length;
                y -= step * cosf(angle);
                z -= step * sinf(angle);
                float radius = r * joints[j][2];
                finger[j + 1] = (Section){x + spread * fminf(1, j * (.14f + .11f * close)), y, z, radius, radius};
            }
            Sweep(mesh, finger, 9, 10, 0xF5A97B, true);
        }
        Upload(mesh, false);
    }
    Colour(255, 255, 255);
    Upload(&sSocket, false);
    Upload(&sPlunger, false);
    Upload(&sHand, false);
    return true;
}
#undef SWEEP

/* Actors' sprites, composed per frame into an atlas, and the quads showing
 * them (rebuilt per frame). */
#define ATLAS_SIZE 512
#define ACTOR_MAX_SIZE 256 /* the ball saver's banner: two 128-pixel double-size sprites */
static uint32_t sAtlas[ATLAS_SIZE * ATLAS_SIZE];
static Mesh sBillboards, sDecals, sFront;
/* The standing sprites' shadow casters: each one upright at its foot line
 * (the drawn card leans back to face the camera, and its shadow fell
 * squashed behind it, apart from its feet). */
static Mesh sShadowCards;
typedef struct
{
    int16_t minX, minY, maxX, maxY; /* sprites' box from the anchor */
    int16_t cellX, cellY;           /* where it is in the atlas, -1: nowhere */
} ActorCell;
static ActorCell sCells[NX_TABLE_MAX_ACTORS];
static uint32_t sLayerPixels[256 * 512], sOverlayPixels[240 * 160];
static bool sCheckGpu;
#if !defined(__SWITCH__) && !defined(__ANDROID__)
static bool sDumpTextures;
#endif
/* Camera position solved per table, and where the table's top edge is in
 * the image. */
static float sEyeY, sEyeZ, sTopV, sPlayEnd;

/* ── Matrices (column-major, as GL takes them) ──────────────────────────── */

typedef struct
{
    float m[16];
} Mat4;

static Mat4 Identity(void)
{
    Mat4 r = {{0}};
    r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1;
    return r;
}

static Mat4 Multiply(const Mat4 *a, const Mat4 *b)
{
    Mat4 r;
    for (int c = 0; c < 4; c++)
        for (int row = 0; row < 4; row++)
        {
            float s = 0;
            for (int k = 0; k < 4; k++)
                s += a->m[k * 4 + row] * b->m[c * 4 + k];
            r.m[c * 4 + row] = s;
        }
    return r;
}

static Mat4 Translation(float x, float y, float z)
{
    Mat4 r = Identity();
    r.m[12] = x, r.m[13] = y, r.m[14] = z;
    return r;
}

static Mat4 Scaling(float x, float y, float z)
{
    Mat4 r = Identity();
    r.m[0] = x, r.m[5] = y, r.m[10] = z;
    return r;
}

static Mat4 RotationZ(float a)
{
    Mat4 r = Identity();
    r.m[0] = cosf(a), r.m[1] = sinf(a), r.m[4] = -sinf(a), r.m[5] = cosf(a);
    return r;
}

static Mat4 LookAt(const float eye[3], const float target[3], const float up[3])
{
    float f[3] = {target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]};
    float l = sqrtf(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    f[0] /= l, f[1] /= l, f[2] /= l;
    float s[3] = {f[1] * up[2] - f[2] * up[1], f[2] * up[0] - f[0] * up[2], f[0] * up[1] - f[1] * up[0]};
    l = sqrtf(s[0] * s[0] + s[1] * s[1] + s[2] * s[2]);
    s[0] /= l, s[1] /= l, s[2] /= l;
    float u[3] = {s[1] * f[2] - s[2] * f[1], s[2] * f[0] - s[0] * f[2], s[0] * f[1] - s[1] * f[0]};
    Mat4 r = Identity();
    r.m[0] = s[0], r.m[4] = s[1], r.m[8] = s[2];
    r.m[1] = u[0], r.m[5] = u[1], r.m[9] = u[2];
    r.m[2] = -f[0], r.m[6] = -f[1], r.m[10] = -f[2];
    r.m[12] = -(s[0] * eye[0] + s[1] * eye[1] + s[2] * eye[2]);
    r.m[13] = -(u[0] * eye[0] + u[1] * eye[1] + u[2] * eye[2]);
    r.m[14] = f[0] * eye[0] + f[1] * eye[1] + f[2] * eye[2];
    return r;
}

/* Off-axis frustum for the image-plane window [u0, u1] x [v0, v1] (pixels
 * from the image centre, v down). The board's axes (x right, y towards the
 * player, z up) are left-handed: x is mirrored here so the table is seen
 * the right way round. */
static Mat4 WindowProjection(float u0, float u1, float v0, float v1)
{
    float n = NEAR_PLANE, f = FAR_PLANE;
    float l = u0 * n / CAMERA_FOCAL, r = u1 * n / CAMERA_FOCAL;
    float t = -v0 * n / CAMERA_FOCAL, b = -v1 * n / CAMERA_FOCAL;
    Mat4 p = {{0}};

    p.m[0] = -2 * n / (r - l);
    p.m[8] = -(r + l) / (r - l);
    p.m[5] = 2 * n / (t - b);
    p.m[9] = (t + b) / (t - b);
    p.m[10] = -(f + n) / (f - n);
    p.m[11] = -1;
    p.m[14] = -2 * f * n / (f - n);
    return p;
}

static Mat4 sViewProjection;
static float sEye[3];

static Mat4 sLightViewProjection;

static void Model(const Mat4 *model)
{
    Mat4 mvp = Multiply(&sViewProjection, model), light = Multiply(&sLightViewProjection, model);
    memcpy(sU.mvp, mvp.m, sizeof(sU.mvp));
    memcpy(sU.model, model->m, sizeof(sU.model));
    memcpy(sU.lightMvp, light.m, sizeof(sU.lightMvp));
}

static Mat4 Ortho(float l, float r, float b, float t, float n, float f)
{
    Mat4 p = Identity();

    p.m[0] = 2 / (r - l), p.m[5] = 2 / (t - b), p.m[10] = -2 / (f - n);
    p.m[12] = -(r + l) / (r - l), p.m[13] = -(t + b) / (t - b), p.m[14] = -(f + n) / (f - n);
    return p;
}

static void Transform(const Mat4 *m, const float p[3], float out[4])
{
    for (int i = 0; i < 4; i++)
        out[i] = m->m[i] * p[0] + m->m[4 + i] * p[1] + m->m[8 + i] * p[2] + m->m[12 + i];
}

/* General 4x4 inverse (the background unprojects screen pixels). */
static Mat4 Inverse(const Mat4 *a)
{
    const float *m = a->m;
    Mat4 r;
    float *inv = r.m, det;

    inv[0] = m[5] * m[10] * m[15] - m[5] * m[11] * m[14] - m[9] * m[6] * m[15] + m[9] * m[7] * m[14] + m[13] * m[6] * m[11] - m[13] * m[7] * m[10];
    inv[4] = -m[4] * m[10] * m[15] + m[4] * m[11] * m[14] + m[8] * m[6] * m[15] - m[8] * m[7] * m[14] - m[12] * m[6] * m[11] + m[12] * m[7] * m[10];
    inv[8] = m[4] * m[9] * m[15] - m[4] * m[11] * m[13] - m[8] * m[5] * m[15] + m[8] * m[7] * m[13] + m[12] * m[5] * m[11] - m[12] * m[7] * m[9];
    inv[12] = -m[4] * m[9] * m[14] + m[4] * m[10] * m[13] + m[8] * m[5] * m[14] - m[8] * m[6] * m[13] - m[12] * m[5] * m[10] + m[12] * m[6] * m[9];
    inv[1] = -m[1] * m[10] * m[15] + m[1] * m[11] * m[14] + m[9] * m[2] * m[15] - m[9] * m[3] * m[14] - m[13] * m[2] * m[11] + m[13] * m[3] * m[10];
    inv[5] = m[0] * m[10] * m[15] - m[0] * m[11] * m[14] - m[8] * m[2] * m[15] + m[8] * m[3] * m[14] + m[12] * m[2] * m[11] - m[12] * m[3] * m[10];
    inv[9] = -m[0] * m[9] * m[15] + m[0] * m[11] * m[13] + m[8] * m[1] * m[15] - m[8] * m[3] * m[13] - m[12] * m[1] * m[11] + m[12] * m[3] * m[9];
    inv[13] = m[0] * m[9] * m[14] - m[0] * m[10] * m[13] - m[8] * m[1] * m[14] + m[8] * m[2] * m[13] + m[12] * m[1] * m[10] - m[12] * m[2] * m[9];
    inv[2] = m[1] * m[6] * m[15] - m[1] * m[7] * m[14] - m[5] * m[2] * m[15] + m[5] * m[3] * m[14] + m[13] * m[2] * m[7] - m[13] * m[3] * m[6];
    inv[6] = -m[0] * m[6] * m[15] + m[0] * m[7] * m[14] + m[4] * m[2] * m[15] - m[4] * m[3] * m[14] - m[12] * m[2] * m[7] + m[12] * m[3] * m[6];
    inv[10] = m[0] * m[5] * m[15] - m[0] * m[7] * m[13] - m[4] * m[1] * m[15] + m[4] * m[3] * m[13] + m[12] * m[1] * m[7] - m[12] * m[3] * m[5];
    inv[14] = -m[0] * m[5] * m[14] + m[0] * m[6] * m[13] + m[4] * m[1] * m[14] - m[4] * m[2] * m[13] - m[12] * m[1] * m[6] + m[12] * m[2] * m[5];
    inv[3] = -m[1] * m[6] * m[11] + m[1] * m[7] * m[10] + m[5] * m[2] * m[11] - m[5] * m[3] * m[10] - m[9] * m[2] * m[7] + m[9] * m[3] * m[6];
    inv[7] = m[0] * m[6] * m[11] - m[0] * m[7] * m[10] - m[4] * m[2] * m[11] + m[4] * m[3] * m[10] + m[8] * m[2] * m[7] - m[8] * m[3] * m[6];
    inv[11] = -m[0] * m[5] * m[11] + m[0] * m[7] * m[9] + m[4] * m[1] * m[11] - m[4] * m[3] * m[9] - m[8] * m[1] * m[7] + m[8] * m[3] * m[5];
    inv[15] = m[0] * m[5] * m[10] - m[0] * m[6] * m[9] - m[4] * m[1] * m[10] + m[4] * m[2] * m[9] + m[8] * m[1] * m[6] - m[8] * m[2] * m[5];
    det = m[0] * inv[0] + m[1] * inv[4] + m[2] * inv[8] + m[3] * inv[12];
    det = det != 0 ? 1 / det : 0;
    for (int i = 0; i < 16; i++)
        inv[i] *= det;
    return r;
}

static void Material(float r, float g, float b, float a)
{
    sU.material[0] = r, sU.material[1] = g, sU.material[2] = b, sU.material[3] = a;
}

static void Vec3(float out[4], float x, float y, float z)
{
    out[0] = x, out[1] = y, out[2] = z, out[3] = 0;
}

/* ── Camera ─────────────────────────────────────────────────────────────── */

/* Image row of a point (y, z) on the table's middle line seen from an eye at
 * (eyeY, eyeZ); false when it is behind the eye. */
static bool ProjectPoint(float eyeY, float eyeZ, float y, float z, float *v)
{
    float s = sinf(CAMERA_PITCH), c = cosf(CAMERA_PITCH);
    float qy = y - eyeY, qz = z - eyeZ;
    float cz = qy * -s + qz * -c, cy = qy * -c + qz * s;

    if (cz <= 1)
        return false;
    *v = -CAMERA_FOCAL * cy / cz;
    return true;
}

/*
 * The camera for a table: the eye placed so that the far point (top) shows
 * at the screen's top edge and the near one (bottom) at its bottom edge, a
 * margin kept. The modelled machine: from its backbox's crown to the
 * lockdown bar; otherwise from the table's top row to its last one. Solved
 * by bisection: for a distance along the view, the eye's row that puts the
 * top point at the top; then the distance that puts the bottom one at the
 * bottom (further away, the image of the table gets shorter).
 */
static void SolveCamera(float length, float playEnd)
{
    float topY = 0, topZ = sData->cabinetHeight, bottomY = length, bottomZ = 0;
    float s = sinf(CAMERA_PITCH), c = cosf(CAMERA_PITCH), v;
    float targetTop = -IMAGE_HALF_HEIGHT + 6, targetBottom = IMAGE_HALF_HEIGHT - 4;
    float near = 50, far = 5000;

    (void)playEnd;
    if (HasMachine())
    {
        /* The playfield from the backbox's foot, or the whole machine
         * from its crown. */
        topY = -24, topZ = 24, bottomY = BonusCabinet() ? BonusLength() + 8 : 518, bottomZ = 30;
        if (BonusCabinet())
            topY = -22, topZ = 86;
        if (gNxSettings.view == NX_VIEW_MACHINE)
            topY = -102, topZ = 251;
    }
    for (int i = 0; i < 40; i++)
    {
        float distance = (near + far) / 2, lo = -2000, hi = 3000, vBottom = 1e9f;
        /* The eye at this distance's height, moved along the table. */
        for (int k = 0; k < 40; k++)
        {
            float mid = (lo + hi) / 2;
            float eyeY = bottomY + s * distance + mid, eyeZ = bottomZ + c * distance;
            if (ProjectPoint(eyeY, eyeZ, topY, topZ, &v) && v < targetTop)
                hi = mid; /* the top is past the screen's edge: come forward */
            else
                lo = mid;
        }
        sEyeY = bottomY + s * distance + (lo + hi) / 2;
        sEyeZ = bottomZ + c * distance;
        if (!ProjectPoint(sEyeY, sEyeZ, bottomY, bottomZ, &vBottom) || vBottom > targetBottom)
            near = distance; /* the bottom is below the edge: go back */
        else
            far = distance;
    }
    ProjectPoint(sEyeY, sEyeZ, 0, 0, &sTopV);
}

/* The bonus boards are small and their play reaches their sides: their zoom
 * counts from the one that shows the whole width, which on a portrait
 * screen is further out than the height asks for. 1 elsewhere. */
#define BONUS_HALF_WIDTH (BOARD_WIDTH / 2 + 6)
static float BaseZoom(void)
{
    float s = sinf(CAMERA_PITCH), c = cosf(CAMERA_PITCH), distance;

    if (!OnBonusBoard())
        return 1;
    /* The near end is the widest on the screen. */
    distance = (sEyeY - BonusLength()) * s + sEyeZ * c;
    return fminf(1, sImageHalfWidth * distance / (CAMERA_FOCAL * BONUS_HALF_WIDTH));
}

static void SetCamera(const NxTableState *state)
{
    float s = sinf(CAMERA_PITCH), c = cosf(CAMERA_PITCH);
    float eye[3] = {BOARD_WIDTH / 2, sEyeY, sEyeZ};
    float target[3] = {BOARD_WIDTH / 2, sEyeY - s * 100, sEyeZ - c * 100};
    float up[3] = {0, -c, s};
    Mat4 view = LookAt(eye, target, up);
    float h = IMAGE_HALF_HEIGHT, w = sImageHalfWidth;
    /* The zoomed image's window, scaled about (0, ZOOM_ANCHOR_V). */
    float zoom = sZoom * BaseZoom(), shift = 0;
    if (state->grip > 0)
    {
        /* Reveal the front panel while charging, without changing the
         * player's saved zoom or tilt. Leave room for the wrist. */
        float approach = fminf(1, state->grip * 2);
        float f = approach * approach * (3 - 2 * approach);
        float bottom = HasMachine() ? 574 : 563, v;
        float z = HasMachine() ? -20 : 2;
        float distance = (sEyeY - bottom) * s + (sEyeZ - z) * c;
        float fit = w * distance / (CAMERA_FOCAL * 163);
        if (ProjectPoint(sEyeY, sEyeZ, bottom, z, &v))
        {
            shift = f * fmaxf(0, v - h);
            fit = fminf(fit, 2 * h / (2 * h + .75f * fmaxf(0, v - h)));
            zoom += f * (fminf(sZoom, fmaxf(.4f, fit)) - sZoom);
        }
    }
    shift += sLook * LOOK_RANGE * h / zoom;
    Mat4 projection = WindowProjection(-w / zoom, w / zoom, shift + ZOOM_ANCHOR_V + (-h - ZOOM_ANCHOR_V) / zoom,
                                       shift + ZOOM_ANCHOR_V + (h - ZOOM_ANCHOR_V) / zoom);

    sViewProjection = Multiply(&projection, &view);
    memcpy(sEye, eye, sizeof(sEye));
}

static void Bind(unsigned unit, NxGfxTexture *texture);
static bool BuildGlass(float z, float y0, float y1);

/* ── Effects' targets ───────────────────────────────────────────────────── */

/* A texture to render into (linear, optionally mipmapped: levels 0 is all
 * of them). */
static NxGfxTexture *RenderTexture(int width, int height, NxGfxFormat format, int levels)
{
    return NxGfx_CreateTexture(width, height, format, levels, 0, levels == 1 ? NXG_SAMPLE_LINEAR : NXG_SAMPLE_MIPMAPS,
                               NXG_TEX_RENDER);
}

/* One full-target pass of the current program into texture (scissor: the
 * rows to draw, 0 all). */
static void Pass(NxGfxTexture *texture, int rows)
{
    NxGfx_SetTarget(texture, NULL);
    if (rows > 0 && rows < NxGfx_TextureHeight(texture))
        NxGfx_Scissor(true, 0, 0, NxGfx_TextureWidth(texture), rows);
    else
        NxGfx_Discard(true, false); /* all of it drawn over */
    NxGfx_SetState(&kOpaque);
    NxGfx_DrawQuad();
}

/* Art redrawn at 2x or 4x (Scale2x, twice through mid for 4x), mipmapped
 * when the target is: its first rows only (all of them: rows = height). */
static void Upscale(NxGfxTexture *source, int rows, NxGfxTexture *mid, NxGfxTexture *target, bool twice,
                    bool mipmaps)
{
    NxGfx_SetProgram(NXG_PROG_SCALE2X);
    NxGfx_BindTexture(0, source);
    if (twice)
    {
        Pass(mid, rows * 2);
        NxGfx_BindTexture(0, mid);
        Pass(target, rows * 4);
    }
    else
        Pass(target, rows * 2);
    NxGfx_Scissor(false, 0, 0, 0, 0);
    if (mipmaps)
        NxGfx_GenerateMipmaps(target);
}

/* Static art at 2x (the model's) or 4x (the playfield's), made when the
 * table loads or the setting changes. */
typedef struct
{
    NxGfxTexture **base;
    int width, height, scale;
    NxGfxTexture *hq;
} HqArt;
static HqArt sHqArt[4];
static unsigned sHqArtCount;
static int sHqArtFor = -1; /* the art setting they were made for */

static void FreeHqArt(void)
{
    for (unsigned i = 0; i < sHqArtCount; i++)
        DeleteTexture(&sHqArt[i].hq);
    sHqArtCount = 0;
    sHqArtFor = -1;
}

static void AddHqArt(NxGfxTexture **base, int width, int height, int scale)
{
    if (*base == NULL || sHqArtCount >= 4)
        return;
    sHqArt[sHqArtCount++] = (HqArt){base, width, height, scale, NULL};
}

static void MakeHqArt(void)
{
    if (sHqArtFor == NxSettings_Art())
        return;
    for (unsigned i = 0; i < sHqArtCount; i++)
    {
        HqArt *a = &sHqArt[i];
        DeleteTexture(&a->hq);
        if (NxSettings_Art() != NX_ART_HQ)
            continue;
        a->hq = RenderTexture(a->width * a->scale, a->height * a->scale, NXG_RGBA8, 0);
        NxGfxTexture *mid = a->scale == 4 ? RenderTexture(a->width * 2, a->height * 2, NXG_RGBA8, 1) : NULL;
        Upscale(*a->base, a->height, mid, a->hq, a->scale == 4, true);
        DeleteTexture(&mid);
    }
    sHqArtFor = NxSettings_Art();
}

/* The texture to sample for some art: its 4x/2x redraw in HQ mode. */
static NxGfxTexture *ArtOf(NxGfxTexture *base)
{
    for (unsigned i = 0; i < sHqArtCount; i++)
        if (*sHqArt[i].base == base && sHqArt[i].hq != NULL)
            return sHqArt[i].hq;
    return base;
}

/* The per-frame art (live layer, atlas, overlay) and their redraws: at 4x,
 * or at 2x for a scene up to DETAIL_LINES, where a board pixel takes about two
 * on the screen and the 4x art would only be sampled through its mipmaps.
 * Each is redrawn only when its source was (NxGpuGba_*), the atlas only
 * over the rows its sprites take. This was most of a frame's GPU time on
 * the Switch when done whole, at 4x, every frame. */
/* Scenes taller than this get the frame art at 4x and a 2048 shadow map.
 * The Switch keeps 2x and 1024 up to its docked 1080p: about 2 ms a frame
 * there (PLAN_SWITCH.md), hardly seen from a TV's distance. */
#ifndef DETAIL_LINES
#ifdef __SWITCH__
#define DETAIL_LINES 1080
#else
#define DETAIL_LINES 720
#endif
#endif
static NxGfxTexture *sLayerHq, *sLayerMid, *sAtlasHq, *sAtlasMid, *sOverlayHq, *sOverlayMid;
/* The floor's painted shadows (MakeFloorShadows) and the live layer with
 * them lit (LightFloorShadows). */
static NxGfxTexture *sShadowDark, *sShadowLit, *sFloorLayer;
static bool sFloorLayerOn; /* sFloorLayer holds the current layer, lit */
static int sFrameArtScale;                /* what the redraws were made at: 0 none, 2, 4 */
static bool sFrameArtValid;               /* they hold their sources' current pictures */
static int sAtlasRows, sAtlasHqRows;      /* atlas rows in use: now, and in its redraw */

static void UpscaleFrameArt(int scale, bool layer, bool atlas, bool overlay)
{
    bool twice = scale == 4;

    if (NxSettings_Art() != NX_ART_HQ)
    {
        sFrameArtValid = false;
        return;
    }
    if (sFrameArtScale != scale)
    {
        NxGfxTexture **textures[] = {&sLayerHq, &sLayerMid, &sAtlasHq, &sAtlasMid, &sOverlayHq, &sOverlayMid};

        for (unsigned i = 0; i < sizeof(textures) / sizeof(textures[0]); i++)
            DeleteTexture(textures[i]);
        if (twice)
        {
            sLayerMid = RenderTexture(512, 1024, NXG_RGBA8, 1);
            sAtlasMid = RenderTexture(ATLAS_SIZE * 2, ATLAS_SIZE * 2, NXG_RGBA8, 1);
            sOverlayMid = RenderTexture(480, 320, NXG_RGBA8, 1);
        }
        /* Remade often: only the mipmap levels the table can be seen at. */
        sLayerHq = RenderTexture(256 * scale, 512 * scale, NXG_RGBA8, 4);
        sAtlasHq = RenderTexture(ATLAS_SIZE * scale, ATLAS_SIZE * scale, NXG_RGBA8, 4);
        sOverlayHq = RenderTexture(240 * scale, 160 * scale, NXG_RGBA8, 1);
        sFrameArtScale = scale;
        sFrameArtValid = false;
    }
    if (!sFrameArtValid)
    {
        layer = atlas = overlay = true;
        sAtlasHqRows = ATLAS_SIZE;
    }
    if (layer)
        Upscale(sFloorLayerOn ? sFloorLayer : sLayerTex[0], 512, sLayerMid, sLayerHq, twice, true);
    if (atlas)
    {
        /* The rows in use now, and those that were (to clear them); two
         * more, clear in the atlas, keep what is past them out of the
         * sprites' filtering. */
        int rows = (sAtlasRows > sAtlasHqRows ? sAtlasRows : sAtlasHqRows) + 2;
        Upscale(sAtlasTex, rows < ATLAS_SIZE ? rows : ATLAS_SIZE, sAtlasMid, sAtlasHq, twice, true);
        sAtlasHqRows = sAtlasRows;
    }
    if (overlay)
        Upscale(sOverlayTex, 160, sOverlayMid, sOverlayHq, twice, false);
    sFrameArtValid = true;
}

static NxGfxTexture *FrameArt(NxGfxTexture *base)
{
    if (NxSettings_Art() != NX_ART_HQ || sLayerHq == NULL)
        return base;
    return base == sLayerTex[0] ? sLayerHq : base == sAtlasTex ? sAtlasHq : base == sOverlayTex ? sOverlayHq : base;
}

/* ── The floor's painted shadows ────────────────────────────────────────────
 * The GBA paints each piece's shadow on the floor beside it; the model
 * casts its own. While the shadows are on, the floor shows the live layer
 * with those shades lit (floor_shadow.frag): sFloorLayer, remade when the
 * layer is, and what the HQ art redraws (so its edges are the lit floor's).
 * The lamps' maps keep the layer as the game draws it. */

/* At the table's load: the painted shadows' colours per pixel (dark, alpha
 * set where one is; lit). */
static void MakeFloorShadows(void)
{
    uint32_t *dark, *lit;

    if (!sData->liveArt || sData->floorShadowPairCount == 0)
        return;
    dark = calloc(256 * 512, 4);
    lit = calloc(256 * 512, 4);
    if (dark == NULL || lit == NULL)
        NxPlatform_Fatal("no memory for the floor's shadows");
    for (int i = 0; i < 256 * sData->shapeRows && i < 256 * 512; i++)
    {
        unsigned k = sData->floorShadows[i];
        if (k == 0 || k > sData->floorShadowPairCount)
            continue;
        const unsigned char *pair = sData->floorShadowPairs[k - 1];
        dark[i] = pair[0] | pair[1] << 8 | pair[2] << 16 | 255u << 24;
        lit[i] = pair[3] | pair[4] << 8 | pair[5] << 16 | 255u << 24;
    }
    sShadowDark = Texture(256, 512, NXG_RGBA8, dark, NXG_SAMPLE_NEAREST);
    sShadowLit = Texture(256, 512, NXG_RGBA8, lit, NXG_SAMPLE_NEAREST);
    free(dark);
    free(lit);
}

/* Each frame, before the HQ art: sFloorLayer made when it is wanted and the
 * layer changed (or it was not in use). Whether what the floor shows
 * changed. */
static bool LightFloorShadows(bool layerDrawn)
{
    bool on = sShadowDark != NULL && NxSettings_Shadows() && !(sDebug & DEBUG_NO_FLOOR_SHADOWS);

    if (!on)
    {
        bool changed = sFloorLayerOn;
        sFloorLayerOn = false;
        return changed;
    }
    if (sFloorLayer == NULL && (sFloorLayer = RenderTexture(256, 512, NXG_RGBA8, 1)) == NULL)
        return false;
    if (sFloorLayerOn && !layerDrawn)
        return false;
    NxGfx_SetProgram(NXG_PROG_FLOOR_SHADOW);
    NxGfx_BindTexture(0, sLayerTex[0]);
    NxGfx_BindTexture(1, sShadowDark);
    NxGfx_BindTexture(2, sShadowLit);
    Pass(sFloorLayer, 0);
    sFloorLayerOn = true;
    return true;
}

/* The live layer the floor shows (sharp or redrawn). */
static NxGfxTexture *FloorLive(void)
{
    NxGfxTexture *t = FrameArt(sLayerTex[0]);
    return t == sLayerTex[0] && sFloorLayerOn ? sFloorLayer : t;
}

/* ── The lamps' light on the floor ──────────────────────────────────────── */

#define GLOW_WIDTH 128
#define GLOW_HEIGHT 256
/* The lamps: the playfield drawn from the board's own art, where every lamp
 * is off (sPlainTex), and how much brighter the live one is than it
 * (sLampBase's alpha: the lit amount). Both follow the live layer: they are
 * drawn again only when it or the plain picture was. */
static NxGfxTexture *sGlowTex[2], *sLampBase, *sPlainTex;
static unsigned sLayerDraws, sLampDraws; /* the live layer's redraws, and the one the lamps are from */

/* Two blur passes each way between a map's two textures. */
static void Blur(NxGfxTexture *tex[2], float radius)
{
    float dir[2][4] = {{radius, 0, 0, 0}, {0, radius, 0, 0}};

    NxGfx_SetProgram(NXG_PROG_BLUR);
    for (int i = 0; i < 2; i++)
    {
        NxGfx_SetUniforms(dir[0], sizeof(dir[0]));
        NxGfx_BindTexture(0, tex[0]);
        Pass(tex[1], 0);
        NxGfx_SetUniforms(dir[1], sizeof(dir[1]));
        NxGfx_BindTexture(0, tex[1]);
        Pass(tex[0], 0);
    }
}

static void CheckTarget(const char *name, NxGfxTexture *texture, int width, int height, const uint32_t *expected);

static void BuildGlowMap(const NxBoardFrame *frame)
{
    bool plainDrawn = false;

    if (!sData->liveArt)
        return;
    if (sGlowTex[0] == NULL)
    {
        for (int i = 0; i < 2; i++)
            sGlowTex[i] = RenderTexture(GLOW_WIDTH, GLOW_HEIGHT, NXG_RGBA16F, 1);
        sLampBase = RenderTexture(256, 512, NXG_RGBA8, 1);
        sPlainTex = NxGfx_CreateTexture(256, 512, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, NXG_TEX_RENDER);
    }
    /* A board that keeps no art of its own has no lamps: the live layer
     * stands for it (nothing is brighter than itself). */
    if (frame->plainRows[0] != NULL)
    {
        plainDrawn = NxGpuGba_BoardPlain(sPlainTex);
        if (sCheckGpu)
        {
            static NxBoardFrame plain;

            plain = *frame;
            memcpy(plain.rowTiles, frame->plainRows, sizeof(plain.rowTiles));
            NxGba_DecodeBoardLayer(&plain, 3, 64, sLayerPixels);
            CheckTarget("BG3 plain", sPlainTex, 256, 512, sLayerPixels);
        }
    }
    if (!plainDrawn && sLampDraws == sLayerDraws)
        return;
    sLampDraws = sLayerDraws;
    if (!(sDebug & DEBUG_NO_LAMP_BASE))
    {
        NxGfx_SetProgram(NXG_PROG_LAMP_BASE);
        NxGfx_BindTexture(1, frame->plainRows[0] != NULL ? sPlainTex : sLayerTex[0]);
        NxGfx_BindTexture(0, sLayerTex[0]);
        Pass(sLampBase, 0);
    }
    if (sDebug & DEBUG_NO_GLOW)
        return;
    NxGfx_SetProgram(NXG_PROG_GLOW);
    NxGfx_BindTexture(2, sLampBase);
    NxGfx_BindTexture(1, sFloorTex);
    NxGfx_BindTexture(0, sLayerTex[0]);
    Pass(sGlowTex[0], 0);
    if (!(sDebug & DEBUG_NO_BLUR))
        Blur(sGlowTex, 2.5f);
}

/* ── Ruby's lights redrawn as vectors ───────────────────────────────────── */

/* With the remastered board backgrounds, the main tables' smaller lights (E-V-O,
 * G-E-T, the lane, ball upgrade and saver lights, the capsules) are drawn
 * from vector art (scripts/ruby_lights_art.py, scripts/board_lights.py):
 * each piece shows the first of its looks whose conditions hold on the
 * live layer (palette indices: a fade changes nothing), drawn into a
 * board-space target that the floor (modes 10 and 11) lays over its art, redrawn
 * only when a piece changes look. Over the pieces' bands the floor shows the
 * playfield pixel each point names (uLightsRef), so that no pixel of the
 * original light is left round the drawing. */
typedef struct
{
    uint8_t kind, x; /* kind 0: lit (unlike the board's own art), 1: index */
    uint16_t y, value;
} BoardLightCondition;

typedef struct
{
    uint16_t firstCondition, conditions;
    uint32_t firstVertex, vertices;
    float glow; /* how much the look shines, as the lamps do */
} BoardLightState;

typedef struct
{
    uint8_t firstState, states;
} BoardLightPiece;

#include "ruby_lights.h"

#include "sapphire_lights.h"

typedef struct
{
    const uint32_t *runs;
    unsigned runCount;
    const unsigned char *vertices;
    size_t bytes;
    const BoardLightCondition *conditions;
    const BoardLightState *states;
    const BoardLightPiece *pieces;
    unsigned pieceCount;
} BoardLights;

#define BOARD_LIGHTS(name) {k##name##Runs, sizeof(k##name##Runs) / sizeof(uint32_t), \
    k##name##Vertices, sizeof(k##name##Vertices), k##name##Conditions, k##name##States, \
    k##name##Pieces, sizeof(k##name##Pieces) / sizeof(BoardLightPiece)}
static const BoardLights kLights[] = {BOARD_LIGHTS(RubyLights), BOARD_LIGHTS(SapphireLights)};
#undef BOARD_LIGHTS
static const BoardLights *sLights;
enum { LIGHTS_SCALE = 6 }; /* the art's texels per board pixel (the shine's: half) */
static const int kLightsBox[4] = {RUBY_LIGHTS_BOX};
static const NxGfxLayout kLightsLayout = {2,
                                          {{0, 2, NXG_ATTR_FLOAT, 0, 0}, {1, 4, NXG_ATTR_UNORM8, 0, 8}},
                                          {12, 0},
                                          {false, false}};
static NxGfxTexture *sLightsRef, *sLightsArt, *sLightsLit;
static NxGfxBuffer *sLightsVertices;
enum { MAX_LIGHTS = 64 };
_Static_assert(sizeof(kRubyLightsPieces) <= MAX_LIGHTS * sizeof(BoardLightPiece) &&
               sizeof(kSapphireLightsPieces) <= MAX_LIGHTS * sizeof(BoardLightPiece), "too many lamps");
static uint8_t sLightsShown[MAX_LIGHTS]; /* each piece's look in the targets */
static bool sLightsDrawn, sLightsOn;

static void FreeLights(void)
{
    DeleteTexture(&sLightsRef);
    DeleteTexture(&sLightsArt);
    DeleteTexture(&sLightsLit);
    NxGfx_DestroyBuffer(&sLightsVertices);
    sLightsDrawn = sLightsOn = false;
}

/* The bands' map (runs of (length << 18 | code), code 1 + x + 256 * y) into
 * a texture: R x, G y's low byte, B its high byte, A 255 over a band. */
static void LoadLights(void)
{
    sLights = &kLights[sTable];
    int width = kLightsBox[2] * RUBY_LIGHTS_REF_SCALE, height = kLightsBox[3] * RUBY_LIGHTS_REF_SCALE;
    size_t at = 0, count = (size_t)width * height;
    uint32_t *pixels = calloc(count, sizeof(*pixels));

    if (pixels == NULL)
        return;
    for (unsigned i = 0; i < sLights->runCount; i++)
    {
        uint32_t length = sLights->runs[i] >> 18, code = sLights->runs[i] & 0x3FFFF, value = 0;

        if (code != 0)
        {
            code--;
            value = (code & 255) | ((code >> 8) & 255) << 8 | (code >> 16) << 16 | 0xFF000000u;
        }
        for (uint32_t j = 0; j < length && at < count; j++)
            pixels[at++] = value;
    }
    sLightsRef = NxGfx_CreateTexture(width, height, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, 0);
    if (sLightsRef != NULL)
        NxGfx_Upload(sLightsRef, 0, 0, 0, width, height, pixels, 0);
    free(pixels);
    sLightsVertices = NxGfx_CreateBuffer(sLights->vertices, sLights->bytes);
    sLightsDrawn = false;
}

static bool LightLookHolds(const NxBoardFrame *frame, const BoardLightState *look)
{
    for (unsigned i = 0; i < look->conditions; i++)
    {
        const BoardLightCondition *c = &sLights->conditions[look->firstCondition + i];
        unsigned index = NxGba_BoardIndex(frame, false, c->x, c->y);

        if (c->kind == 0 ? frame->plainRows[0] == NULL || index == NxGba_BoardIndex(frame, true, c->x, c->y)
                         : index != c->value)
            return false;
    }
    return true;
}

/* The pieces' looks into target (board space over the box): their colours,
 * or (shine) how much of each shines. */
static void DrawLightsInto(NxGfxTexture *target, bool shine)
{
    struct
    {
        float row0[4], row1[4], tint[4], extra[4], sheen[4];
    } u = {{2.0f / kLightsBox[2], 0, -1 - 2.0f * kLightsBox[0] / kLightsBox[2], 0},
           {0, 2.0f / kLightsBox[3], -1 - 2.0f * kLightsBox[1] / kLightsBox[3], 0},
           {1, 1, 1, 0},
           {1, 0, 0, 0},
           {0, 0, 0, 0}};
    NxGfxState state = NXG_STATE(NXG_BLEND_ALPHA, NXG_DEPTH_OFF);
    NxGfxData stream = {sLightsVertices, 0};

    NxGfx_SetTarget(target, NULL);
    NxGfx_ClearColour(0, 0, 0, 0);
    NxGfx_SetProgram(NXG_PROG_FE_VECTOR);
    NxGfx_SetState(&state);
    for (unsigned i = 0; i < sLights->pieceCount; i++)
    {
        const BoardLightState *look = &sLights->states[sLights->pieces[i].firstState + sLightsShown[i]];

        if (shine && look->glow <= 0)
            continue;
        /* Shine: the look's own shapes, grey as bright as it shines. */
        if (shine)
            u.tint[0] = u.tint[1] = u.tint[2] = 0, u.tint[3] = look->glow;
        NxGfx_SetUniforms(&u, sizeof(u));
        NxGfx_Draw(&kLightsLayout, &stream, NXG_TRIANGLES, look->firstVertex, look->vertices, 1);
    }
    NxGfx_GenerateMipmaps(target);
}

/* Read the swept BG3 layer, including rows outside the GBA camera. The
 * game's last animation call may have skipped the shop or catch arrow. */
static unsigned sSapphireInserts, sTrapOpening;

static unsigned TrapOpening(const NxBoardFrame *frame)
{
    // At the seam the well is always visible. Its colour reaches two
    // rows farther up as the shutters part, then four when fully open.
    unsigned well = NxGba_BoardIndex(frame, false, 120, 279);
    if (NxGba_BoardIndex(frame, false, 120, 276) == well)
        return 2;
    return NxGba_BoardIndex(frame, false, 120, 278) == well;
}

static unsigned SapphireInserts(const NxBoardFrame *frame)
{
    return (NxGba_BoardIndex(frame, false, 172, 265) == 180 ? 1 : 0)  /* HATCH */
           | (NxGba_BoardIndex(frame, false, 120, 201) == 180 ? 2 : 0) /* BUMPER */
           | (NxGba_BoardIndex(frame, false, 88, 232) == 180 ? 4 : 0)  /* MART */
           | (NxGba_BoardIndex(frame, false, 161, 238) == 180 ? 8 : 0) /* CATCH */
           | (NxGba_BoardIndex(frame, false, 84, 230) == 187 ? 16 : 0); /* EVO */
}

static void UpdateLights(const NxBoardFrame *frame)
{
    bool changed = !sLightsDrawn;
    int width = kLightsBox[2] * LIGHTS_SCALE, height = kLightsBox[3] * LIGHTS_SCALE;

    sTrapOpening = sTable <= 1 ? TrapOpening(frame) : 0;
    sLightsOn = (sTable == 0 || (sTable == 1 && gNxSettings.pokemon3d && sFieldInserts))
                && sFloorDetails != NULL && gNxSettings.remastered && sData->liveArt
                && sLightsRef != NULL && sLightsVertices != NULL && !(sDebug & DEBUG_NO_LIGHTS);
    if (!sLightsOn)
        return;
    if (sTable == 1)
        sSapphireInserts = SapphireInserts(frame);
    for (unsigned i = 0; i < sLights->pieceCount; i++)
    {
        const BoardLightPiece *piece = &sLights->pieces[i];
        unsigned look = piece->states - 1; /* the last: no conditions */

        for (unsigned j = 0; j + 1 < piece->states; j++)
            if (LightLookHolds(frame, &sLights->states[piece->firstState + j]))
            {
                look = j;
                break;
            }
        changed |= look != sLightsShown[i];
        sLightsShown[i] = look;
    }
    if (sLightsArt == NULL)
    {
        sLightsArt = RenderTexture(width, height, NXG_RGBA8, 0);
        sLightsLit = RenderTexture(width / 2, height / 2, NXG_RGBA8, 0);
        changed = true;
    }
    if (sLightsArt == NULL || sLightsLit == NULL)
    {
        sLightsOn = false;
        return;
    }
    if (!changed)
        return;
    DrawLightsInto(sLightsArt, false);
    DrawLightsInto(sLightsLit, true);
    sLightsDrawn = true;
}

/* ── Ambient occlusion: the table's heights from above, blurred ─────────── */

#define AO_WIDTH 256
#define AO_HEIGHT 512
static NxGfxTexture *sAoTex[2], *sAoDepth;
static float sAoBox[4]; /* min x, min y, max x, max y (board pixels) */
static bool sAoReady;

/* The box the machine (or table) takes, from above. */
static void TableBox(float box[4])
{
    if (HasMachine())
        box[0] = -70, box[1] = -110, box[2] = 330, box[3] = BonusCabinet() ? BonusLength() + 34 : 530;
    else
        box[0] = -16, box[1] = -16, box[2] = BOARD_WIDTH + 16, box[3] = sData->length + 24;
}

static void DrawHeightCasters(const Mat4 *viewProjection, const Mat4 *model)
{
    Mat4 mvp = Multiply(viewProjection, model);
    const Mesh *meshes[] = {&sFloorTops, &sCrystals, &sModelTops, &sModelSides, &sModelRampTops, &sModelLiveTops, &sWalls,
                            &sWallTops, &sCabinetTops, &sFaces, &sRamps, &sRampSides};

    memcpy(sDepthU.mvp, mvp.m, sizeof(sDepthU.mvp));
    memcpy(sDepthU.model, model->m, sizeof(sDepthU.model));
    for (unsigned i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++)
        DrawMesh(meshes[i]);
}

static void BuildAoMap(void)
{
    Mat4 model = Identity(), view;

    if (sAoTex[0] == NULL)
    {
        for (int i = 0; i < 2; i++)
            sAoTex[i] = RenderTexture(AO_WIDTH, AO_HEIGHT, NXG_R16F, 1);
        sAoDepth = NxGfx_CreateTexture(AO_WIDTH, AO_HEIGHT, NXG_DEPTH24, 1, 0, NXG_SAMPLE_NEAREST,
                                       NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
    }
    TableBox(sAoBox);
    /* Straight down: board x across, y down the rows (row 0 at the box's
     * top), the highest surface nearest. */
    view = Ortho(sAoBox[0], sAoBox[2], sAoBox[1], sAoBox[3], -400, 400);
    view.m[10] = -1.0f / 400; /* depth = -z: higher is nearer */
    view.m[14] = 0;
    NxGfx_SetTarget(sAoTex[0], sAoDepth);
    NxGfx_ClearColour(0, 0, 0, 0);
    NxGfx_ClearDepth(1);
    sState = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_LESS);
    UseProgram(NXG_PROG_DEPTH);
    sDepthU.alphaRef = 0;
    DrawHeightCasters(&view, &model);
    Blur(sAoTex, 3.0f);
    sAoReady = true;
}

/* ── Shadows: depth from the light ──────────────────────────────────────── */

/* The shadow map's size follows the scene's: 1024 up to DETAIL_LINES (a
 * quarter of the pixels to fill each frame), 2048 above. */
static NxGfxTexture *sShadowTex;
static int sShadowSize;

static void LightDirection(float l[3])
{
    /* A steeper key keeps the short cabinet out of the backbox shadow. */
    float lx = -0.35f, ly = BonusCabinet() && sTableModel ? -0.15f : -0.45f, lz = 0.82f;
    float n = sqrtf(lx * lx + ly * ly + lz * lz);
    l[0] = lx / n, l[1] = ly / n, l[2] = lz / n;
}

/* The light's view of the table's box, fitted around it. */
static void SetLightCamera(void)
{
    float l[3], box[4], centre[3], eye[3], up[3] = {0, 1, 0}, minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f,
                                               minZ = 1e9f, maxZ = -1e9f;
    Mat4 view;

    LightDirection(l);
    TableBox(box);
    centre[0] = (box[0] + box[2]) / 2, centre[1] = (box[1] + box[3]) / 2, centre[2] = 40;
    for (int i = 0; i < 3; i++)
        eye[i] = centre[i] + l[i] * 1500;
    view = LookAt(eye, centre, up);
    for (int k = 0; k < 8; k++)
    {
        float p[3] = {box[k & 1 ? 2 : 0], box[k & 2 ? 3 : 1], k & 4 ? 260.0f : -20.0f}, q[4];
        Transform(&view, p, q);
        minX = fminf(minX, q[0]), maxX = fmaxf(maxX, q[0]);
        minY = fminf(minY, q[1]), maxY = fmaxf(maxY, q[1]);
        minZ = fminf(minZ, -q[2]), maxZ = fmaxf(maxZ, -q[2]);
    }
    Mat4 projection = Ortho(minX, maxX, minY, maxY, minZ - 10, maxZ + 10);
    sLightViewProjection = Multiply(&projection, &view);
}

static void DrawShadowMap(const NxTableState *state, int size);
static NxGfxTexture *sShadowDummy; /* a 1x1 shadow map, when shadows are off */

#ifdef ROM_IMPORT
/* ── What is made from the player's ROM ─────────────────────────────────── */

/* game.pack's entries: "tables", every NxRomTable in order; "flippers";
 * "ruby_sprites"; "cabinet_N", a model's two textures one after the other. */
static size_t CabinetPixels(int table, bool second)
{
    const ModelData *model = &sModels[table];

    return second ? model->rampTextureWidth * model->rampTextureRows : model->textureWidth * model->textureRows;
}

bool NxTable_Import(const uint8_t *rom)
{
    NxRomTable *table = malloc(sizeof(*table));
    NxRomRubySprites *sprites = malloc(sizeof(*sprites));
    NxRomFlippers flippers;
    bool good = table != NULL && sprites != NULL && NxRom_Begin("tables");

    for (int i = 0; good && i < TABLE_COUNT; i++)
        good = NxRomTables_Make(rom, i, sModels[i].heights, sModels[i].heightRows, table)
            && NxRom_Write(table, sizeof(*table));
    good = good && NxRom_End() && NxRomTables_Flippers(rom, &flippers)
        && NxRom_Add("flippers", &flippers, sizeof(flippers));
    if (good)
    {
        NxRomRubySprites_Make(rom, sprites);
        good = NxRom_Add("ruby_sprites", sprites, sizeof(*sprites));
    }
    free(table);
    free(sprites);
    for (int i = 0; good && i < TABLE_COUNT; i++)
    {
        size_t top = CabinetPixels(i, false), second = CabinetPixels(i, true);
        uint16_t *art = malloc((top + second) * 2);
        char name[24];

        snprintf(name, sizeof(name), "cabinet_%d", i);
        good = art != NULL
            && NxRomCabinets_Make(rom, i, &(NxCabinetArt){sModels[i].topTexture, sModels[i].rampTopTexture}, art, art + top)
            && NxRom_Add(name, art, (top + second) * 2);
        free(art);
    }
    return good;
}

static void *LoadEntry(const char *name, size_t size)
{
    size_t got = 0;
    void *data = NxRom_Load(name, &got);

    if (data == NULL || got != size)
        NxRom_LoadFailed();
    return data;
}

static unsigned short *LoadCabinet(int table)
{
    char name[24];

    snprintf(name, sizeof(name), "cabinet_%d", table);
    return LoadEntry(name, (CabinetPixels(table, false) + CabinetPixels(table, true)) * 2);
}

/* At the start: every table's small data, kept (the game asks for ramps'
 * heights on whatever table was last shown). */
static void LoadImported(void)
{
    static NxRomTable *tables;
    NxRomFlippers *flippers;

    if (tables != NULL)
        return;
    tables = LoadEntry("tables", TABLE_COUNT * sizeof(*tables));
    for (int i = 0; i < TABLE_COUNT; i++)
    {
        const NxRomTable *t = &tables[i];

        sTables[i] = (TableData){
            .floor = t->floor, .floorRows = NX_ROM_TABLE_TEXTURE_ROWS, .liveArt = t->liveArt, .backdrop = t->backdrop,
            .rampTextureRows = NX_ROM_TABLE_TEXTURE_ROWS, .rampHeight = &t->rampHeight[0][0],
            .floorCover = t->floorCover, .shapeRows = t->rows, .wallHeight = 16, .cabinetHeight = 24,
            .rampColumns = NX_ROM_TABLE_RAMP_COLUMNS, .rampRows = t->rows / NX_ROM_TABLE_RAMP_CELL,
            .rampCell = NX_ROM_TABLE_RAMP_CELL, .length = t->rows - 6, .floorShadows = t->floorShadows,
            .floorShadowPairs = t->floorShadowPairs, .floorShadowPairCount = t->floorShadowPairCount};
    }
    flippers = LoadEntry("flippers", sizeof(*flippers));
    sFlippers = *flippers;
    free(flippers);
}
#endif

/* ── Loading a table ────────────────────────────────────────────────────── */

#ifdef RUBY_MODEL_MULTIPLIER
// The original BG1 sign has two independent 8x8 tiles. The outer two
// columns on each side belong to the scenery behind the sign.
static void DrawRubyMultiplier(unsigned value)
{
    static unsigned previous;
    Mesh *mesh = &sMultiplier;
    if (value > 99)
        value = 99;
    if (!mesh->vertices || previous != value)
    {
        if (!mesh->vertices && !MeshAlloc(mesh, 8, 12))
            NxPlatform_Fatal("no memory for the multiplier sign");
        mesh->vertexCount = mesh->indexCount = 0;
        Colour(255, 255, 255);
        for (int i = 0; i < 2; i++)
        {
            unsigned digit = i ? value % 10 : value / 10;
            float x = 151 + i * 7, u = (65 + digit * 10 + (i ? 0 : 2)) / 256.0f;
            float v = 1 - (261 + i * 10) / 512.0f;
            unsigned a = Vert(mesh, x, 211, 27, u, v, 0, 0, 1);
            unsigned b = Vert(mesh, x + 7, 211, 27, u + 6.f / 256, v, 0, 0, 1);
            unsigned c = Vert(mesh, x + 7, 215, 19, u + 6.f / 256, v - 8.f / 512, 0, 0, 1);
            unsigned d = Vert(mesh, x, 215, 19, u, v - 8.f / 512, 0, 0, 1);
            Tri(mesh, a, b, c);
            Tri(mesh, a, c, d);
        }
        Upload(mesh, true);
        previous = value;
    }
    DrawMesh(mesh);
}
#endif

static void LoadTable(int table, float playEnd)
{
    Mesh *meshes[] = {&sSling[0], &sSling[1], &sSling[2], &sSling[3], &sSling[4],
                      &sBoulders[0], &sBoulders[1], &sBoulders[2],
                      &sCanopy, &sNet, &sCrystals, &sIndicator, &sMultiplier, &sWalls, &sRamps, &sRampSides, &sModelTops, &sModelSides, &sModelRampTops, &sModelLiveTops,
                      &sShopLeaves[0], &sShopLeaves[1], &sFloorTops, &sWallTops, &sCabinetTops, &sFaces};

    if (table == sTable)
        return;
    for (unsigned i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++)
        MeshFree(meshes[i]);
    DeleteTexture(&sModelTopTex);
    DeleteTexture(&sModelRampTex);
    DeleteTexture(&sShapeTex);
    DeleteTexture(&sFloorDetails);
    FreeLights();
    DeleteTexture(&sFieldInserts);
    DeleteTexture(&sRampMaskTex);
    DeleteTexture(&sFloorTex);
    DeleteTexture(&sShadowDark);
    DeleteTexture(&sShadowLit);
    sFloorLayerOn = false;
    DeleteTexture(&sRampTex);
    FreeHqArt();
    sAoReady = false;
    sLampDraws = sLayerDraws - 1; /* the floor's art changes: the glow again */
    sTable = table >= 0 && table < (int)TABLE_COUNT ? table : 0;
    sData = &sTables[sTable];
    sTableModel = sModels[sTable].tops != NULL ? &sModels[sTable] : NULL;

    if (sTable == 0 || sTable == 1)
        for (unsigned i = 0; i < 5; i++)
            if (!BuildSling(&sSling[i], i))
                NxPlatform_Fatal("no memory for slingshots");
    sFloorTex = ArtTexture(256, sData->floorRows, sData->floor, false, NXG_SAMPLE_LINEAR);
    MakeFloorShadows();
    if ((sTable == 0 || sTable == 1) && sTableModel)
    {
        sFloorDetails = Texture(512, 1024, NXG_RGBA8, sTable == 0 ? kRubyDetails : kSapphireDetails, NXG_SAMPLE_MIPMAPS);
        LoadLights();
        sFieldInserts = Texture(512, 384, NXG_RGBA8, sTable == 0 ? kRubyInserts : kSapphireInserts, NXG_SAMPLE_MIPMAPS);
    }
    if ((!sTableModel && !BuildWalls(&sWalls, sData->walls, sData->wallCount))
        || !BuildTops(&sFloorTops, COVER_FLOOR, 0))
        NxPlatform_Fatal("no memory for the table");
    if (sTableModel != NULL)
    {
        const unsigned short *topTexture = sTableModel->topTexture, *rampTopTexture = sTableModel->rampTopTexture;
#ifdef ROM_IMPORT
        unsigned short *cabinet = LoadCabinet(sTable);

        topTexture = cabinet, rampTopTexture = cabinet + sTableModel->textureWidth * sTableModel->textureRows;
#endif
        sModelTopTex = ArtTexture(sTableModel->textureWidth, sTableModel->textureRows, topTexture, true,
                                  NXG_SAMPLE_MIPMAPS);
        if (sTableModel->rampTopCount > 0)
            sModelRampTex = ArtTexture(sTableModel->rampTextureWidth, sTableModel->rampTextureRows,
                                       rampTopTexture, true, NXG_SAMPLE_MIPMAPS);
#ifdef ROM_IMPORT
        free(cabinet);
#endif
        if (!BuildModelPart(&sModelTops, sTableModel->tops, sTableModel->topColours, sTableModel->topCount)
            || !BuildModelPart(&sModelSides, sTableModel->sides, sTableModel->sideColours, sTableModel->sideCount)
            || !BuildModelPart(&sModelRampTops, sTableModel->rampTops, sTableModel->rampTopColours,
                               sTableModel->rampTopCount)
            || !BuildModelPart(&sModelLiveTops, sTableModel->liveTops, sTableModel->liveTopColours,
                               sTableModel->liveTopCount))
            NxPlatform_Fatal("no memory for the table model");
#ifdef KECLEON_MODEL_CANOPY
        if (sTable == 3 && !BuildModelPart(&sCanopy, kKecleonModelCanopy, kKecleonModelCanopyColours,
                                          KECLEON_MODEL_CANOPY))
            NxPlatform_Fatal("no memory for Kecleon's canopy");
#endif
#ifdef SPHEAL_MODEL_MACHINE
        if (sTable == 7
            && (!BuildModelPart(&sFloorTops, kSphealModelIndicator, kSphealModelIndicatorColours, SPHEAL_MODEL_INDICATOR)
                || !BuildModelPart(&sNet, kSphealModelNet, kSphealModelNetColours, SPHEAL_MODEL_NET)))
            NxPlatform_Fatal("no memory for Spheal pool");
#endif
#ifdef RAYQUAZA_MODEL_MACHINE
        if (SkyPillar() && !BuildModelPart(&sFloorTops, kRayquazaModelIndicator, kRayquazaModelIndicatorColours,
                                           RAYQUAZA_MODEL_INDICATOR))
            NxPlatform_Fatal("no memory for Rayquaza sky");
#endif
#ifdef KYOGRE_MODEL_MACHINE
        if (sTable == 4
            && (!BuildModelPart(&sFloorTops, kKyogreModelIndicator, kKyogreModelIndicatorColours, KYOGRE_MODEL_INDICATOR)
                || !BuildModelPart(&sCrystals, kKyogreModelCrystals, kKyogreModelCrystalsColours, KYOGRE_MODEL_CRYSTALS)))
            NxPlatform_Fatal("no memory for Kyogre's basin");
#endif
#ifdef GROUDON_MODEL_MACHINE
        if (sTable == 5
            && (!BuildModelPart(&sFloorTops, kGroudonModelIndicator, kGroudonModelIndicatorColours, GROUDON_MODEL_INDICATOR)
                || !BuildModelPart(&sCrystals, kGroudonModelCrystals, kGroudonModelCrystalsColours, GROUDON_MODEL_CRYSTALS)
                || !BuildModelPart(&sBoulders[0], kGroudonModelBoulder0, kGroudonModelBoulder0Colours, GROUDON_MODEL_BOULDER0)
                || !BuildModelPart(&sBoulders[1], kGroudonModelBoulder1, kGroudonModelBoulder1Colours, GROUDON_MODEL_BOULDER1)
                || !BuildModelPart(&sBoulders[2], kGroudonModelBoulder2, kGroudonModelBoulder2Colours, GROUDON_MODEL_BOULDER2)))
            NxPlatform_Fatal("no memory for Groudon's basin");
#endif
#ifdef SAPPHIRE_MODEL_NET
        if (sTable == 1 && !BuildModelPart(&sNet, kSapphireModelNet, kSapphireModelNetColours, SAPPHIRE_MODEL_NET))
            NxPlatform_Fatal("no memory for the Seedot basket");
#endif
#ifdef SAPPHIRE_MODEL_INDICATOR
        if (sTable == 1 && !BuildModelPart(&sIndicator, kSapphireModelIndicator,
                                           kSapphireModelIndicatorColours, SAPPHIRE_MODEL_INDICATOR))
            NxPlatform_Fatal("no memory for the Pelipper indicator");
#endif
        if (HasMachine() && !BonusCabinet())
            RemoveFixedGrip(&sModelSides);
#ifdef RUBY_MODEL_DOORLEFT
        if (table == 0
            && (!BuildModelPart(&sShopLeaves[0], kRubyModelDoorLeft, kRubyModelDoorLeftColours, RUBY_MODEL_DOORLEFT)
                || !BuildModelPart(&sShopLeaves[1], kRubyModelDoorRight, kRubyModelDoorRightColours,
                                   RUBY_MODEL_DOORRIGHT)))
            NxPlatform_Fatal("no memory for the shop doors");
#endif
    }
    else
    {
        static uint8_t shape[512 * 256][2];

        sRampTex = ArtTexture(256, sData->rampTextureRows, sData->rampTexture, false, NXG_SAMPLE_LINEAR);
        sRampMaskTex = Texture(256, sData->rampTextureRows, NXG_R8, sData->rampMask, NXG_SAMPLE_LINEAR);
        for (unsigned y = 0; y < sData->floorRows && y < 512; y++)
            for (unsigned x = 0; x < 256; x++)
            {
                const unsigned char *p = ShapeAt(x, y);
                shape[y * 256 + x][0] = p[0];
                shape[y * 256 + x][1] = p[1];
            }
        sShapeTex = Texture(256, sData->floorRows, NXG_RG8, shape, NXG_SAMPLE_LINEAR);
        if (!BuildRamps(&sRamps, &sRampSides) || !BuildTops(&sWallTops, COVER_WALLS, sData->wallHeight)
            || !BuildTops(&sCabinetTops, COVER_CABINET, sData->cabinetHeight) || !BuildFaces(&sFaces))
            NxPlatform_Fatal("no memory for the table");
    }
    for (unsigned i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++)
        if (meshes[i]->vertices != NULL)
            Upload(meshes[i], false);
    AddHqArt(&sFloorTex, 256, sData->floorRows, 4);
    AddHqArt(&sRampTex, 256, sData->rampTextureRows, 4);
    if (sTableModel != NULL)
    {
        AddHqArt(&sModelTopTex, sTableModel->textureWidth, sTableModel->textureRows, 2);
        AddHqArt(&sModelRampTex, sTableModel->rampTextureWidth, sTableModel->rampTextureRows, 2);
    }
    /* The glass: over the walls, from the top of the playfield to the
     * lockdown bar. */
    if (HasMachine())
        BuildGlass(46, -20, BonusCabinet() ? BonusLength() + 4 : 512);
    else
        BuildGlass(sData->cabinetHeight + 6, 0, sData->length);
    sPlayEnd = playEnd;
    SolveCamera(sData->length, playEnd);
    NxLog_Write(NX_LOG_VIDEO, "table %d: %s, %u model triangles; eye at y %.0f z %.0f, top at %.0f", table,
                sTableModel ? "model" : "generated",
                (sModelTops.indexCount + sModelSides.indexCount + sModelRampTops.indexCount + sModelLiveTops.indexCount
                 + sShopLeaves[0].indexCount + sShopLeaves[1].indexCount + sCanopy.indexCount + sNet.indexCount + sCrystals.indexCount + sIndicator.indexCount
                 + (PoolBoard() && sTableModel ? sFloorTops.indexCount : 0)) / 3,
                sEyeY, sEyeZ, sTopV);
}

/* ── Actors ─────────────────────────────────────────────────────────────── */

static const uint8_t sObjSizes[3][4][2] = {
    {{8, 8}, {16, 16}, {32, 32}, {64, 64}},
    {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
    {{8, 16}, {8, 32}, {16, 32}, {32, 64}},
};

static void SpriteBox(const NxTableSprite *sprite, int *w, int *h)
{
    unsigned shape = sprite->attr0 >> 14, size = sprite->attr1 >> 14;

    if (shape == 3)
        shape = 0;
    *w = sObjSizes[shape][size][0];
    *h = sObjSizes[shape][size][1];
    if ((sprite->attr0 & 0x300) == 0x300)
    {
        *w *= 2;
        *h *= 2;
    }
}

/* The actors' sprites composed into the atlas, packed in shelves; false
 * when the atlas already held just that. */
static bool PrepareSprites(const NxBoardFrame *frame, const NxTableState *state)
{
    int shelfX = 0, shelfY = 0, shelfHeight = 0;

    NxGpuGba_BeginSprites(sAtlasTex, ATLAS_SIZE, ATLAS_SIZE, state->affine);
    if (sCheckGpu)
        memset(sAtlas, 0, sizeof(sAtlas));
    for (unsigned a = 0; a < state->actorCount; a++)
    {
        const NxTableActor *actor = &state->actors[a];
        ActorCell *cell = &sCells[a];
        int minX = 9999, minY = 9999, maxX = -9999, maxY = -9999, w = 0, h = 0;

        cell->cellX = cell->cellY = -1;
        if (actor->kind == NX_ACTOR_CANOPY && Uploaded(&sCanopy))
            continue;
        if (sTableModel && (actor->kind == NX_ACTOR_CRYSTAL || actor->kind == NX_ACTOR_BOULDER
                            || (actor->kind == NX_ACTOR_NET && Uploaded(&sNet))))
            continue;
#ifdef RUBY_MODEL_DOORLEFT
        if (sTable == 0 && sTableModel != NULL && actor->kind == NX_ACTOR_DOOR)
            continue; /* the two meshes replace this OAM group */
#endif
        for (unsigned s = 0; s < actor->count; s++)
        {
            const NxTableSprite *sprite = &state->sprites[actor->first + s];
            SpriteBox(sprite, &w, &h);
            if (sprite->x < minX) minX = sprite->x;
            if (sprite->y < minY) minY = sprite->y;
            if (sprite->x + w > maxX) maxX = sprite->x + w;
            if (sprite->y + h > maxY) maxY = sprite->y + h;
        }
        w = maxX - minX;
        h = maxY - minY;
        if (w <= 0 || h <= 0 || w > ACTOR_MAX_SIZE || h > ACTOR_MAX_SIZE)
            continue;
        if (shelfX + w > ATLAS_SIZE)
        {
            shelfX = 0;
            shelfY += shelfHeight + 1;
            shelfHeight = 0;
        }
        if (shelfY + h > ATLAS_SIZE)
            continue;
        cell->minX = minX, cell->minY = minY, cell->maxX = maxX, cell->maxY = maxY;
        cell->cellX = shelfX, cell->cellY = shelfY;
        NxGpuGba_AddSprites(&state->sprites[actor->first], actor->count, minX - shelfX, minY - shelfY);
        if (sCheckGpu)
            NxGba_DrawSprites(frame->vram, frame->objPalette, frame->dispControl & 0x40,
                              &state->sprites[actor->first], actor->count, state->affine, minX - shelfX,
                              minY - shelfY, sAtlas, ATLAS_SIZE, ATLAS_SIZE, ATLAS_SIZE);
        shelfX += w + 1;
        if (h > shelfHeight)
            shelfHeight = h;
    }
    sAtlasRows = shelfY + shelfHeight;
    return NxGpuGba_EndSprites();
}

/* PINBALL_CHECK_GPU=1: the GPU's decoding read back and compared with the
 * CPU's (nx_gba_layers.c), differing pixels logged. */
static void CheckTarget(const char *name, NxGfxTexture *texture, int width, int height, const uint32_t *cpu)
{
    static uint32_t gpu[ATLAS_SIZE * ATLAS_SIZE]; /* the largest target */
    static unsigned logged;
    unsigned differ = 0, first = 0;

    NxGpuGba_ReadTarget(texture, width, height, gpu);
    for (int i = 0; i < width * height; i++)
    {
        /* Transparent is transparent whatever its colour. */
        uint32_t a = cpu[i] >> 24 ? cpu[i] : 0, b = gpu[i] >> 24 ? gpu[i] : 0;
        if (a != b && differ++ == 0)
            first = (unsigned)i;
    }
    if ((differ != 0 || logged < 4) && logged < 40)
    {
        logged++;
        NxLog_Write(NX_LOG_VIDEO, "check %s: %u pixels differ (first at %u,%u: cpu %08x gpu %08x)", name, differ,
                    first % width, first / width, cpu[first], gpu[first]);
    }
}

/* The relief under the middle half of a sprite's foot line. */
static float ReliefUnder(float x0, float x1, float y)
{
    float h = 0;
    int q = (int)((x1 - x0) / 4);

    for (int x = (int)x0 + q; x <= (int)x1 - q; x++)
        if (ReliefAt(x, (int)y) > h)
            h = ReliefAt(x, (int)y);
    return h;
}

static bool RubyActor(const NxTableActor *actor)
{
    return sTable == 0 && sTableModel != NULL && actor->support != NX_SUPPORT_DEFAULT;
}

/* Ruby's mirrored bumper. Both GLB parts use Z up, with the face at -Y.
 * Bake the fin and antenna poses once, sharing them across the three actors. */
#include "ruby_models.h"
#include "nx_catch_models.h"
#include "nx_boss_models.h"
#include "nx_models.h"
#include "nx_table_models.h"
/* Their models, in memory only while BuildRubyMons poses them, and where
 * their parts start (MARKS in scripts/ruby_models.py). */
static NxSetModel sSet[NX_SET_COUNT];
#define RUBY_MON_ATLAS_HEIGHT 1024
#define POND_BODY sSet[NX_SET_POND].marks[0]
#define POND_STEMS sSet[NX_SET_POND].marks[1]
#define NUZLEAF_EYES sSet[NX_SET_NUZLEAF].marks[0]
#define NUZLEAF_IRIS sSet[NX_SET_NUZLEAF].marks[1]
#define PIKACHU_MOUTH sSet[NX_SET_PIKACHU].marks[0]
#define PIKACHU_EYES sSet[NX_SET_PIKACHU].marks[1]
#define CYNDAQUIL_FLAME_START sSet[NX_SET_CYNDAQUIL].marks[0]
#define CYNDAQUIL_BODY_INDICES sSet[NX_SET_CYNDAQUIL].marks[1]
#define TORCHIC_EYES sSet[NX_SET_TORCHIC].marks[0]
#define TORCHIC_BEAK sSet[NX_SET_TORCHIC].marks[1]
#define TORCHIC_BODY_INDICES sSet[NX_SET_TORCHIC].marks[2]
#define TORCHIC_CLOSED_START sSet[NX_SET_TORCHIC].marks[3]
#define TREECKO_EYES sSet[NX_SET_TREECKO].marks[0]
#define WAILMER_EYES sSet[NX_SET_WAILMER].marks[0]
#define SILCOON_EYES sSet[NX_SET_SILCOON].marks[0]
enum { MON_CHINCHOU, MON_CHINCHOU_BOB, MON_LOTAD, MON_GULPIN, MON_SHARPEDO, MON_SHARPEDO_BITE,
       MON_CHIKORITA, MON_MAKUHITA = MON_CHIKORITA + 8, MON_NUZLEAF = MON_MAKUHITA + 10,
       MON_PIKACHU = MON_NUZLEAF + 13, MON_PICHU = MON_PIKACHU + 4,
       MON_PICHU_WALK = MON_PICHU + 3, MON_SPOINK = MON_PICHU_WALK + 8,
       MON_CYNDAQUIL = MON_SPOINK + 7, MON_CYNDAQUIL_LOW = MON_CYNDAQUIL + 5, MON_ZIGZAGOON = MON_CYNDAQUIL_LOW + 5,
       MON_CATCH_ZIGZAGOON = MON_ZIGZAGOON + 2, MON_CATCH_NUZLEAF = MON_CATCH_ZIGZAGOON + 3,
       MON_CATCH_PIKACHU = MON_CATCH_NUZLEAF + 3, MON_CATCH_TORCHIC = MON_CATCH_PIKACHU + 3,
       MON_CATCH_TREECKO = MON_CATCH_TORCHIC + 3, MON_CATCH_WAILMER = MON_CATCH_TREECKO + 3,
       MON_SAPPHIRE_WAILMER = MON_CATCH_WAILMER + 3, MON_CATCH_POOCHYENA = MON_SAPPHIRE_WAILMER + 5, MON_CATCH_SILCOON = MON_CATCH_POOCHYENA + 3,
       MON_CATCH_CASCOON = MON_CATCH_SILCOON + 3, MON_CATCH_ANY = MON_CATCH_CASCOON + 3,
       MON_CAVE = MON_CATCH_ANY + 3,
       MON_SHELL_LEFT, MON_SHELL_RIGHT, MON_PRIZE, MON_LIFE, MON_SPINNER, MON_ROPE, MON_MESH_COUNT = MON_ROPE + NX_ROPE_COUNT };
enum { MON_LIMIT = 1 + 3 + 3 + 1 + 3 + 2 + 2 + 3 + 1 + 1 + 2 + 1 + NX_TABLE_MAX_BOSSES }; // delivery rope, pond, Gulpin stack, Sharpedo, Chikorita, Makuhita, Nuzleaf, both savers, Spoink, Cyndaquil, cave, shell halves, ramp prize, spinner, both Zigzagoon, catch target, the bonus boards' Pokémon
enum { MON_FX_HEIGHT = 3 * 160 + 60 + 40 };
// Keep Pichu smaller than Pikachu in both stances and during discharge.
static const float sPichuScale = .80f;
static Mesh sMonMeshes[MON_MESH_COUNT], sMonFx;
static NxGfxTexture *sMonTexture, *sMonFxTex;
static struct
{
    Mat4 model;
    unsigned pose;
    float fade, footZ;
    float emission;
    unsigned beamTick; // Only used by the catch target.
} sMons[MON_LIMIT];
static unsigned sMonCount;

// Rotate a position and its normal together when baking the sprite poses.
static void Bend(float *a, float *b, float *na, float *nb, float pa, float pb, float angle)
{
    float s = sinf(angle), c = cosf(angle);
    float da = *a - pa, db = *b - pb, normal = *na;
    *a = pa + c * da - s * db;
    *b = pb + s * da + c * db;
    *na = c * normal - s * *nb;
    *nb = s * normal + c * *nb;
}

// Blend the original skin groups into a low four-paw gait. Local +Z points
// along the path and +Y is height above the playfield. Opposite diagonal
// pairs swing together, with the supporting paws kept on the ground.
static void PichuStride(unsigned phase, const float *weights, float *x, float *y, float *z,
                        float *nx, float *ny, float *nz)
{
    float angle = phase * (float)M_PI / 4;
    float side = *x < 0 ? -1 : 1;
    float stride = side * sinf(angle), swing = side * cosf(angle);
    float bob = .004f * cosf(2 * angle);
    float head = weights[0], arm = weights[1], tail = weights[2], foot = weights[3];
    float body = fmaxf(0, 1 - head - arm - tail - foot);
    float ear = fminf(1, fmaxf(0, (*y - .21f) / .062f));
    float reach = fminf(1, fmaxf(0, (fabsf(*x) - .033f) / .035f));
    float toe = fminf(1, fmaxf(0, (.038f - *y) / .023f));

    // Level the spine and keep the muzzle up, ears trailing behind it.
    float hx = *x, hy = *y, hz = *z, hny = *ny, hnz = *nz;
    Bend(&hy, &hz, &hny, &hnz, .218f, 0, -ear * (1.05f + .08f * sinf(angle)));
    Bend(&hy, &hz, &hny, &hnz, .17f, .01f, -.15f);
    float by = *y, bz = *z, bny = *ny, bnz = *nz;
    Bend(&by, &bz, &bny, &bnz, .07f, .012f, 1.26f);
    float ay = *y, ax = *x, anx = *nx, any = *ny;
    Bend(&ax, &ay, &anx, &any, side * .04f, .087f, -side * 1.78f);
    float ty = *y, tz = *z, tny = *ny, tnz = *nz;
    Bend(&ty, &tz, &tny, &tnz, .05f, -.035f, .88f + .12f * sinf(angle));

    *x = hx * head + ax * arm + *x * (body + foot + tail);
    *y = (hy - .049f + bob) * head + (by + bob) * body
       + (ay - .026f + .029f * reach * fmaxf(0, swing)) * arm
       + (*y + .021f * toe * fmaxf(0, -swing)) * foot + (ty + .02f) * tail;
    *z = (hz + .088f) * head + (bz - .046f) * body
       + (*z - .006f + .049f * stride * reach) * arm
       + (*z - .093f - .034f * stride * toe) * foot + (tz - .044f) * tail;
    *nx = *nx * (1 - arm) + anx * arm;
    *ny = hny * head + bny * body + any * arm + *ny * foot + tny * tail;
    *nz = hnz * head + bnz * body + *nz * (arm + foot) + tnz * tail;
}

// All poses are static GPU meshes shared by the shadow and colour passes.
static bool BuildSideMon(unsigned pose, const float vertices[][8], unsigned count,
                         const uint32_t *indices, unsigned indexCount)
{
    Mesh *mesh = &sMonMeshes[pose];
    if (!MeshAlloc(mesh, count, indexCount))
        return false;
    bool gulpin = pose == MON_GULPIN;
    float scale = gulpin ? 43 : .207f;
    float pitch = gulpin ? .46f : pose == MON_SHARPEDO_BITE ? .36f : .22f;
    if (pose >= MON_CATCH_SILCOON)
    {
        scale = pose >= MON_CATCH_CASCOON ? 47 : 53;
        pitch = 0;
    }
    else if (pose >= MON_CATCH_POOCHYENA)
    {
        scale = .66f;
        pitch = 0;
    }
    else if (pose >= MON_CATCH_WAILMER)
    {
        scale = 13;
        pitch = 0;
    }
    else if (pose >= MON_CATCH_TREECKO)
    {
        scale = 8.6f;
        pitch = 0;
    }
    else if (pose >= MON_CATCH_TORCHIC)
    {
        scale = 94;
        pitch = 0;
    }
    else if (pose >= MON_CATCH_PIKACHU)
    {
        scale = 86;
        pitch = 0;
    }
    else if (pose >= MON_CATCH_NUZLEAF)
    {
        scale = 43;
        pitch = 0;
    }
    else if (pose >= MON_ZIGZAGOON)
    {
        scale = pose >= MON_CATCH_ZIGZAGOON ? 49 : 33;
        pitch = 0;
    }
    else if (pose >= MON_CYNDAQUIL)
    {
        scale = 38;
        pitch = -.20f;
    }
    else if (pose >= MON_SPOINK)
    {
        scale = 61;
        pitch = .68f;
    }
    else if (pose >= MON_PICHU)
    {
        scale = (pose >= MON_PICHU_WALK ? 60 : 65) * sPichuScale;
        pitch = pose >= MON_PICHU_WALK ? 0 : .89f;
    }
    else if (pose >= MON_PIKACHU)
    {
        scale = 55;
        pitch = 0;
    }
    else if (pose >= MON_NUZLEAF)
    {
        scale = pose >= MON_NUZLEAF + 10 ? 41 : 34;
        pitch = .38f;
    }
    else if (pose >= MON_MAKUHITA)
    {
        scale = 7.9f;
        pitch = pose < MON_MAKUHITA + 2 ? .40f : -.25f;
    }
    else if (pose >= MON_CHIKORITA)
    {
        scale = 56;
        pitch = .36f;
    }
    float c = cosf(pitch), s = sinf(pitch);
    // Use warm bounce light for both Zigzagoon roles and wild Nuzleaf.
    Colour(0, 0, pose >= MON_ZIGZAGOON ? 216 : 128);
    for (unsigned i = 0; i < count; i++)
    {
        const float *p = vertices[i];
        float x = p[0], y = p[1], z = p[2];
        float nx = p[5], ny = p[6], nz = p[7];
        float u = p[3], v = p[4];
        if (pose >= MON_CATCH_SILCOON)
        {
            // Turn the face up to the table camera. The hit rocks the shell,
            // as on the third tile: Silcoon shuts its eyes and Cascoon glares.
            bool cascoon = pose >= MON_CATCH_CASCOON;
            bool hit = (pose - MON_CATCH_SILCOON) % 3 == 2;
            Bend(&y, &z, &ny, &nz, 0, 0, hit && cascoon ? -.45f : -.6f);
            if (hit)
            {
                Bend(&x, &y, &nx, &ny, 0, .3f, .2f);
                if (!cascoon && i >= SILCOON_EYES)
                    u += 32.f / 1024;
            }
        }
        else if (pose >= MON_CATCH_POOCHYENA)
        {
            // The packer baked both poses from the rig, eyes included.
        }
        else if (pose >= MON_CATCH_WAILMER)
        {
            unsigned frame = pose - MON_CATCH_WAILMER;
            bool hit = frame == 2;
            const float *weights = sSet[NX_SET_WAILMER].weights + 4 * i;
            float side = x < 0 ? -1 : 1;
            // Fold the flippers at the two pivots from the GLB's bind matrices.
            Bend(&x, &y, &nx, &ny, side * 1.35f, 1.27f, side * weights[3] * (hit ? .26f : -.22f));
            static const float flap[] = {-.74f, -.47f, .29f, -.66f, -.5f, -.31f, -.1f, -.43f};
            Bend(&x, &y, &nx, &ny, side * .895f, 1.33f, side * (weights[2] + weights[3]) * flap[frame]);
            if (hit)
            {
                Bend(&y, &z, &ny, &nz, 1.175f, .125f, -.23f * weights[0]);
                Bend(&y, &z, &ny, &nz, 1.025f, .073f, .38f * weights[1]);
                if (i >= WAILMER_EYES)
                    v -= 96.f / RUBY_MON_ATLAS_HEIGHT;
            }
            if (pose >= MON_SAPPHIRE_WAILMER)
            {
                // Sapphire opens in stages and purses its mouth on release.
                static const float gape[] = {0, .28f, .68f, 1, .4f};
                float open = gape[pose - MON_SAPPHIRE_WAILMER];
                Bend(&y, &z, &ny, &nz, 1.175f, .125f, -.42f * weights[0] * open);
                Bend(&y, &z, &ny, &nz, 1.025f, .073f, .61f * weights[1] * open);
            }
            // Tilt the smile towards the player.
            Bend(&y, &z, &ny, &nz, 1, 0, hit ? -.62f : -.43f);
            Colour(0, 0, 210);
        }
        else if (pose >= MON_CATCH_TREECKO)
        {
            unsigned frame = pose - MON_CATCH_TREECKO;
            bool hit = frame == 2;
            float side = x < 0 ? -1 : 1;
            float tail = fminf(1, fmaxf(0, (-z - .35f) / .58f));
            float torso = fminf(1, fmaxf(0, (y - 1.08f) / .92f));
            float arm = y > 2.15f && y < 2.8f ? fminf(1, fmaxf(0, (fabsf(x) - .34f) / .32f)) : 0;
            float hand = arm * fminf(1, fmaxf(0, (fabsf(x) - 1.06f) / .34f));
            float head = fminf(1, fmaxf(0, (y - 2.66f) / .27f)) * (1 - arm);
            // Fold at the elbow before lowering the arm, so the fingers stay together.
            Bend(&y, &z, &ny, &nz, 2.55f, .13f, hand * (hit ? -.35f : -1.05f));
            Bend(&x, &z, &nx, &nz, side * 1.24f, .13f, side * hand * (hit ? 1.48f : .76f));
            Bend(&x, &y, &nx, &ny, side * .43f, 2.55f, -side * arm * (hit ? .92f : 1.19f));
            Bend(&y, &z, &ny, &nz, 2.55f, .13f, -arm * (hit ? 1.03f : .45f));
            // Swing the tail clear of the legs and turn the eye patches with the skull.
            Bend(&x, &z, &nx, &nz, 0, -.38f, tail * (hit ? .83f : 1.17f));
            static const float nod[] = {-.78f, -.86f, -.46f};
            Bend(&y, &z, &ny, &nz, 2.78f, .18f, head * nod[frame]);
            if (hit)
                Bend(&x, &z, &nx, &nz, 0, .13f, torso * (.65f - .41f * head));
            if (hit && i >= TREECKO_EYES)
            {
                u += 32.f / 1024;
                v += 64.f / RUBY_MON_ATLAS_HEIGHT;
            }
            Colour(0, 0, 102);
        }
        else if (pose >= MON_CATCH_TORCHIC)
        {
            unsigned frame = pose - MON_CATCH_TORCHIC;
            float head = i < TORCHIC_EYES ? sSet[NX_SET_TORCHIC].weights[i] : 1;
            // Keep the eye patches and both beak meshes on the head pivot.
            static const float nod[] = {-.79f, -1.03f, -.46f};
            Bend(&y, &z, &ny, &nz, .16f, 0, head * nod[frame]);
            y += .004f;
            if (frame == 2 && i >= TORCHIC_EYES && i < TORCHIC_BEAK)
                v -= 96.f / RUBY_MON_ATLAS_HEIGHT;
            Colour(0, 0, 210);
        }
        else if (pose >= MON_CATCH_PIKACHU || (pose >= MON_PIKACHU && pose < MON_PICHU))
        {
            // Facial expressions use the same head joint as the body.
            bool wild = pose >= MON_CATCH_PIKACHU;
            unsigned frame = pose - (wild ? MON_CATCH_PIKACHU : MON_PIKACHU);
            if (i < PIKACHU_MOUTH && (wild ? frame == 0 : frame == 2))
                v -= 32.f / RUBY_MON_ATLAS_HEIGHT;
            if (i >= PIKACHU_EYES && (wild ? frame == 2 : frame == 3))
                v -= 32.f / RUBY_MON_ATLAS_HEIGHT;
            Colour(0, 0, 116);
        }
        else if (pose >= MON_CATCH_NUZLEAF)
        {
            // Fold the forearms up beside the cheeks. The hit tile pulls
            // the elbows out and bows the head while both feet stay planted.
            unsigned frame = pose - MON_CATCH_NUZLEAF;
            bool hit = frame == 2;
            float side = x < 0 ? -1 : 1;
            float arm = y < .49f ? fminf(1, fmaxf(0, (fabsf(x) - .18f) / .09f)) : 0;
            float leg = fminf(1, fmaxf(0, (.24f - y) / .15f));
            float blade = fminf(1, fmaxf(0, (y - .76f) / .12f));
            float head = fminf(1, fmaxf(0, (y - .40f) / .11f)) * (1 - arm);
            x += side * leg * .055f;
            float elbow = arm * fminf(1, fmaxf(0, (fabsf(x) - .27f) / .07f));
            // Turn the broad face of each hand towards the player.
            Bend(&y, &z, &ny, &nz, .405f, 0, -.87f * elbow);
            Bend(&x, &y, &nx, &ny, side * .30f, .405f, side * elbow * (hit ? 2.05f : 2.46f));
            Bend(&x, &y, &nx, &ny, side * .17f, .42f, side * arm * (hit ? -.64f : -.86f));
            z += arm * .11f;
            y -= fmaxf(0, y - .78f) * .32f;
            Bend(&x, &y, &nx, &ny, 0, .78f, blade * (hit ? -.67f : -1.03f));
            Bend(&y, &z, &ny, &nz, .42f, 0, head * (hit ? .07f : -.48f));
            if (hit)
                y -= .09f * (1 - leg);
        }
        else if (pose >= MON_ZIGZAGOON)
        {
            float neck = fminf(1, fmaxf(0, (z - .09f) / .12f));
            float tail = fminf(1, fmaxf(0, (-z - .19f) / .16f));
            if (pose >= MON_CATCH_ZIGZAGOON)
            {
                // In the open, keep the brush upright and bow on impact.
                static const float nod[] = {-.78f, -.88f, -.24f};
                Bend(&y, &z, &ny, &nz, .25f, -.19f, -.32f * tail);
                Bend(&y, &z, &ny, &nz, .23f, .14f, neck * nod[pose - MON_CATCH_ZIGZAGOON]);
            }
            else
            {
                Bend(&y, &z, &ny, &nz, .23f, .14f, neck * (pose == MON_ZIGZAGOON ? -.42f : -.68f));
                // Tuck the brush under the rail as the bumper slides home.
                Bend(&y, &z, &ny, &nz, .25f, -.19f, -.48f * tail);
                float tuck = 1 - .50f * tail;
                y = .10f + (y - .10f) * tuck;
                ny /= tuck;
            }
            y = fmaxf(0, y + .025f);
        }
        else if (pose >= MON_CYNDAQUIL)
        {
            unsigned k = (pose - MON_CYNDAQUIL) % 5;
            bool flame = i >= CYNDAQUIL_FLAME_START;
            Colour(0, 0, flame ? 246 : 216);
            if (flame)
            {
                // Leave the roots on the back and fan the tips in the
                // original 0,4,0,2,3,2 cycle. Tile 1 hides the fire.
                static const float sway[] = {0, 0, -.10f, -.21f, .14f};
                float tip = fminf(1, fmaxf(0, (-z - .19f) / .43f));
                Bend(&y, &z, &ny, &nz, .24f, -.15f, .16f + tip * sway[k]);
                x += tip * sway[k] * .36f;
                // Draw the fire down to its roots as the back passes
                // under the arch. The shadow pass shares this mesh.
                if (pose >= MON_CYNDAQUIL_LOW)
                {
                    x *= .52f;
                    y = .23f + .52f * (y - .23f);
                    z = -.15f + .52f * (z + .15f);
                }
            }
        }
        else if (pose >= MON_SPOINK)
        {
            // Compress only the spring. Above its last coil the body and
            // pearl travel together by the vertical offset of the source tile.
            static const float travel[] = {0, 2, 3, 5, 5, 5, 5};
            unsigned k = pose - MON_SPOINK;
            float drop = travel[k] / scale;
            float coil = fminf(1, fmaxf(0, (y - .03f) / .18f));
            Colour(0, 0, y > .48f ? 52 : k >= 4 ? 34 : 128);
            x *= .90f;
            nx /= .90f;
            y -= .03f + coil * drop;
            if (coil < 1)
                ny /= 1 - drop / .18f;
            if (k >= 4)
                x += coil * ((int)k - 5) * .012f;
        }
        else if (pose >= MON_PICHU_WALK)
        {
            Colour(0, 0, 116);
            PichuStride(pose - MON_PICHU_WALK, sSet[NX_SET_PICHU].weights + 4 * i, &x, &y, &z, &nx, &ny, &nz);
        }
        else if (pose >= MON_PICHU)
        {
            unsigned k = pose - MON_PICHU;
            Colour(0, 0, 116);
            float side = x < 0 ? -1 : 1;
            float ear = fminf(1, fmaxf(0, (y - .218f) / .092f));
            Bend(&x, &y, &nx, &ny, side * .07f, .22f, side * ear * (k == 2 ? -.19f : k == 1 ? .07f : 0));
            float arm = y < .12f ? fminf(1, fmaxf(0, (fabsf(x) - .049f) / .028f)) : 0;
            Bend(&x, &y, &nx, &ny, side * .04f, .094f, -side * arm * (k == 2 ? .18f : .89f));
        }
        else if (pose >= MON_NUZLEAF)
        {
            // Tiles 2..7 are unused walking frames. The remaining poses
            // follow the two hits, balancing on one foot, then the bridge.
            unsigned k = pose - MON_NUZLEAF;
            Colour(0, 0, 210);
            static const float arms[] = {-.74f, -.80f, .38f, .51f, .69f, -.93f, .52f, -.40f,
                                         .69f, .82f, 1.30f, 1.24f, 1.30f};
            static const float leaf[] = {.92f, .99f, .51f, -.55f, .39f, -.64f, .7f, -.57f, .68f, .57f};
            float side = x < 0 ? -1 : 1;
            float arm = y < .49f ? fminf(1, fmaxf(0, (fabsf(x) - .16f) / .12f)) : 0;
            float leg = fminf(1, fmaxf(0, (.24f - y) / .15f));
            float blade = fminf(1, fmaxf(0, (y - .76f) / .12f));
            // Shorten the outstretched bind pose to the sprite's proportions.
            x -= side * arm * fmaxf(0, fabsf(x) - .18f) * .34f;
            if (k < 2)
                x += side * leg * .055f;
            Bend(&x, &y, &nx, &ny, side * .17f, .42f, side * arm * arms[k]);
            if (k >= 2 && k <= 5)
                Bend(&y, &z, &ny, &nz, .23f, 0, -leg * (k == 5 ? 1.50f : .89f));
            if (k >= 6 && k <= 8 && side < 0)
                Bend(&x, &y, &nx, &ny, -.11f, .23f, -leg * .91f);
            y -= fmaxf(0, y - .78f) * .44f;
            if (k >= 10)
            {
                // Point the toes back along the ramp, blending at the ankles.
                float foot = fminf(1, fmaxf(0, (.093f - y) / .04f));
                Bend(&y, &z, &ny, &nz, .044f, 0, 1.48f * foot);
                // Lie across the gap with the hands out and leaf arcing up.
                Bend(&y, &z, &ny, &nz, .78f, 0, blade * (k == 11 ? -.76f : -.58f));
                if (y > .47f && !arm)
                    z *= .65f;
                y += arm * .16f;
                Vert(mesh, scale * y, -scale * x, -scale * z, p[3], v, ny, -nx, -nz);
                continue;
            }
            Bend(&x, &y, &nx, &ny, 0, .78f, blade * leaf[k]);
            if (k == 9)
                Bend(&x, &y, &nx, &ny, 0, .09f, -.81f);
            if (k >= 2 && k <= 8)
            {
                // Closed eyes on the third row of the expression sheet.
                if (i >= NUZLEAF_IRIS)
                    z -= .03f;
                else if (i >= NUZLEAF_EYES)
                    v -= 64.0f / RUBY_MON_ATLAS_HEIGHT;
            }
        }
        else if (pose >= MON_MAKUHITA)
        {
            unsigned frame = pose - MON_MAKUHITA;
            float side = x < 0 ? -1 : 1;
            float arm = fminf(1, fmaxf(0, (fabsf(x) - .93f) / .48f));
            // Fold both arms in from the bind pose. Each punch spans three poses.
            bool strike = frame >= 4 && (frame < 7 ? side > 0 : side < 0);
            static const float extension[] = {.55f, 1, .25f};
            float reach = strike ? extension[(frame - 4) % 3] : 0;
            float lift = frame < 2 ? -.55f : .17f + reach * .58f;
            Bend(&x, &y, &nx, &ny, side * 1.05f, 1.7f, side * arm * lift);
            Bend(&x, &z, &nx, &nz, side * 1.05f, 0, side * arm * (1.42f + (side < 0 ? .62f * reach : 0)));
            z += arm * reach * 1.05f;
            y += arm * reach * (side > 0 ? 1.10f : .58f);
            // Tag only the striking glove for the blue-white punch flash.
            Colour(0, 0, strike && reach >= .55f && fabsf(p[0]) > 1.66f ? 172 : 128);
        }
        else if (pose >= MON_CHIKORITA)
        {
            unsigned frame = pose - MON_CHIKORITA;
            // The blade swings through the foreground just before release.
            static const float sweep[] = {-.52f, -.42f, -1.00f, -1.46f, -1.09f, 1.50f, 1.15f, .41f};
            static const float bow[] = {0, .04f, -.22f, .08f, .40f, .65f, .37f, .12f};
            float blade = fminf(1, fmaxf(0, (y - .385f) / .08f));
            // Bend along the blade, preserving its thickness at each cross section.
            if (blade > 0)
            {
                float t = fmaxf(0, (y - .39f) / .52f);
                float curl = frame == 5 || frame == 6 ? -.16f : .066f;
                y -= .13f * t;
                z += curl * sinf(t * (float)M_PI);
                float slope = curl * (float)M_PI * cosf(t * (float)M_PI) / .52f;
                ny = (ny - slope * nz) / .75f;
                float length = sqrtf(nx * nx + ny * ny + nz * nz);
                if (length > 0)
                    nx /= length, ny /= length, nz /= length;
                Bend(&y, &z, &ny, &nz, .39f, .13f, sweep[frame] * blade);
            }
            // The sprite leans into the playfield. Keep the feet planted
            // and carry the stem with the crown without rolling the entire leaf.
            float lean = -.26f * fminf(1, fmaxf(0, (p[1] - .07f) / .16f));
            float stem = fmaxf(0, y - .39f) * blade;
            Bend(&x, &y, &nx, &ny, 0, .08f + stem, lean);
            // Pitch the head and leaf, keeping all four soles level.
            float tilt = pitch * fminf(1, fmaxf(0, (p[1] - .025f) / .16f));
            c = cosf(tilt);
            s = sinf(tilt);
            Colour(0, 0, 92);
            Bend(&y, &z, &ny, &nz, .14f, 0, bow[frame] * fminf(1, fmaxf(0, (p[1] - .11f) / .12f)));
        }
        else if (pose == MON_SHARPEDO_BITE)
        {
            float jaw = fminf(1, fmaxf(0, (-y - 6) / 14)) * fminf(1, fmaxf(0, z / 45));
            y -= jaw * 31;
            z -= jaw * 5;
        }
        // Lift the face into view under the pitched camera.
        Vert(mesh, scale * x, scale * (c * z - s * y), scale * (s * z + c * y),
             u, v, nx, c * nz - s * ny, s * nz + c * ny);
    }
    Colour(255, 255, 255);
    memcpy(mesh->indices, indices, indexCount * sizeof(*indices));
    mesh->indexCount = pose == MON_CYNDAQUIL + 1 ? CYNDAQUIL_BODY_INDICES : indexCount;
    if ((pose >= MON_CATCH_WAILMER && pose < MON_CATCH_POOCHYENA) || pose >= MON_CATCH_SILCOON)
    {
        // The lowest point moves as Wailmer's jaw opens and its flippers
        // lift, and as the cocoons' spikes turn.
        float bottom = mesh->vertices[0].z;
        for (unsigned i = 1; i < count; i++)
            bottom = fminf(bottom, mesh->vertices[i].z);
        for (unsigned i = 0; i < count; i++)
            mesh->vertices[i].z -= bottom;
    }
    if (pose >= MON_CATCH_TORCHIC && pose < MON_CATCH_TREECKO)
    {
        // The GLB contains overlapping open and closed versions of the beak.
        mesh->indexCount = TORCHIC_CLOSED_START;
        if (pose != MON_CATCH_TORCHIC + 2)
        {
            unsigned closed = indexCount - TORCHIC_CLOSED_START;
            memcpy(mesh->indices + TORCHIC_BODY_INDICES, indices + TORCHIC_CLOSED_START, closed * sizeof(*indices));
            mesh->indexCount = TORCHIC_BODY_INDICES + closed;
        }
    }
    Upload(mesh, false);
    return mesh->vbo && mesh->ibo;
}

// The cave's local axes are across the arch, out of its mouth and up to
// the nest. Vertex alpha selects stone/straw (0) or eggshell (128).
static void CaveStone(Mesh *mesh, float x, float depth, float z, float w, float d, float h,
                      float angle, unsigned rgb, bool smooth)
{
    const unsigned sides = 7;
    float c = cosf(angle), s = sinf(angle);
    Colour(rgb >> 16, rgb >> 8 & 255, rgb & 255);
    unsigned start = mesh->vertexCount;
    for (unsigned j = 0; j <= 4; j++)
    {
        float t = ((float)j - 2) * .785398f;
        for (unsigned i = 0; i < sides; i++)
        {
            float a = i * (2 * (float)M_PI / sides) + j * .34f + x;
            // Broad, uneven shoulders give the arch chipped facets.
            float r = smooth ? cosf(t) : (j == 0 || j == 4 ? 0 : j == 2 ? 1 : .86f)
                                         * (1 + .16f * sinf(3 * a + z));
            float u = w * r * cosf(a), v = h * sinf(t);
            float nx = cosf(a) * cosf(t) / w, ny = sinf(a) * cosf(t) / d, nz = sinf(t) / h;
            unsigned k = Vert(mesh, x + c * u - s * v, depth + d * r * sinf(a), z + s * u + c * v,
                              smooth ? 0 : cosf(t), 1 - sinf(t), c * nx - s * nz, ny, s * nx + c * nz);
            mesh->vertices[k].a = 0;
            if (j)
            {
                unsigned next = start + j * sides + (i + 1) % sides;
                Tri(mesh, k - sides, next - sides, k);
                Tri(mesh, k, next - sides, next);
            }
        }
    }
}

static bool BuildCave(void)
{
    Mesh *mesh = &sMonMeshes[MON_CAVE];
    // Two piers, a recessed interior, a keystone and a woven lip.
    // Each piece has five seven-sided rings and four bands of quads.
    enum { PIECES = 1 + 2 * 8 + 3 + 2 + 9 + 20 };
    if (!MeshAlloc(mesh, PIECES * 5 * 7, PIECES * 4 * 7 * 6))
        return false;
    CaveStone(mesh, 0, -4, 18, 12, 4, 15, 0, 0x24233a, true);
    for (int side = -1; side <= 1; side += 2)
    {
        CaveStone(mesh, side * 13, 3, 5, 6, 7, 7, -.09f * side, 0x818b88, false);
        CaveStone(mesh, side * 13, 6, 12, 6, 8, 10, -.16f * side, 0x777e84, false);
        CaveStone(mesh, side * 16, 5, 20, 5, 8, 8, .26f * side, 0x9ca6a0, false);
        CaveStone(mesh, side * 12, 6, 27, 7, 9, 8, .44f * side, 0xc3c7b5, false);
        CaveStone(mesh, side * 11, 12, 19, 5, 5, 7, .35f * side, 0xb6b8a2, false);
        CaveStone(mesh, side * 12, 12, 11, 4, 4, 5, -.28f * side, 0x9ea28f, false);
        CaveStone(mesh, side * 15, 11, 24, 4, 4, 4, .11f * side, 0xdcdcbd, false);
        CaveStone(mesh, side * 6, 9, 26, 6, 8, 7, .32f * side, 0xb9baa0, false);
    }
    CaveStone(mesh, -11, 14, 29, 4, 3, 1.8f, .34f, 0x739c54, true);
    CaveStone(mesh, -15, 11, 27, 2.8f, 3, 1.5f, .7f, 0x99b955, true);
    CaveStone(mesh, 13, 15, 24, 3.2f, 2, 1.6f, -.34f, 0x689550, true);
    CaveStone(mesh, 0, 13, 24, 5, 6, 6, -.1f, 0xe5ddb4, false);
    CaveStone(mesh, 0, 6, 32, 13, 10, 4, 0, 0x905023, true);
    for (int i = 0; i < 9; i++)
        CaveStone(mesh, 2.5f * (i - 4), 15 - .29f * (i - 4) * (i - 4), 33, 5, .82f, .8f,
                  i % 2 ? .78f : -.78f, i % 2 ? 0xf6b846 : 0xbc6929, true);
    for (int i = 0; i < 20; i++)
    {
        float a = i * (float)M_PI / 10;
        CaveStone(mesh, 9 * cosf(a), 6 + 8 * sinf(a), 34 + (i % 3), 6, 1, .84f,
                  .46f * sinf(i * 4), i % 2 ? 0xe59a33 : 0xffcc66, true);
    }
    Colour(255, 255, 255);
    Upload(mesh, false);
    return mesh->vbo && mesh->ibo;
}

// The halves share a zig-zag meridian until the original shell sprites split.
static bool BuildShell(int side)
{
    enum { ROWS = 16, COLS = 12 };
    Mesh *mesh = &sMonMeshes[side < 0 ? MON_SHELL_LEFT : MON_SHELL_RIGHT];
    if (!MeshAlloc(mesh, (ROWS + 1) * (COLS + 1), ROWS * COLS * 6))
        return false;
    for (int j = 0; j <= ROWS; j++)
    {
        float t = (float)M_PI * (j / (float)ROWS - .5f);
        float z = sinf(t), r = cosf(t) * (1 - .16f * z);
        float seam = .19f * sinf(j * 2.4f);
        for (int i = 0; i <= COLS; i++)
        {
            float a = (float)M_PI * i / COLS;
            float x = side * sinf(a) * cosf(seam) + cosf(a) * sinf(seam);
            float y = cosf(a) * cosf(seam) - side * sinf(a) * sinf(seam);
            unsigned k = Vert(mesh, 7.6f * r * x, 7.6f * r * y, 9.6f * z, r * x, 1 - z,
                              x * cosf(t), y * cosf(t), .79f * (z + .16f * (1 - 2 * z * z)));
            mesh->vertices[k].a = 128;
            if (i && j)
            {
                unsigned b = k - COLS - 1;
                Tri(mesh, b - 1, side > 0 ? k - 1 : b, side > 0 ? b : k - 1);
                Tri(mesh, k, side > 0 ? b : k - 1, side > 0 ? k - 1 : b);
            }
        }
    }
    Upload(mesh, false);
    return mesh->vbo && mesh->ibo;
}

// A plaited rope in the cave plane. Both shapes start at the upper
// right end. The loop unrolls into a line with a loose tip.
static bool BuildRope(int shape)
{
    enum { ROWS = 72, SIDES = 10 };
    Mesh *mesh = &sMonMeshes[MON_ROPE + shape];
    bool loop = shape == NX_ROPE_LOOP;
    float bend = shape == NX_ROPE_RIGHT ? -1 : shape == NX_ROPE_LEFT ? 1 : 0;
    if (!MeshAlloc(mesh, (ROWS + 1) * SIDES, ROWS * SIDES * 6))
        return false;
    for (int j = 0; j <= ROWS; j++)
    {
        float t = j / (float)ROWS, a = t * (float)M_PI;
        float tip = fmaxf(0, (t - .78f) / .22f);
        float x = loop ? 13 * (cosf(a) - 1) : -3 * bend * tip * tip;
        float z = loop ? -20 * sinf(a) : -55 * t;
        float angle = loop ? atan2f(13 * sinf(a), 20 * cosf(a)) : atanf(.5f * bend * tip);
        for (int i = 0; i < SIDES; i++)
        {
            float b = 2 * (float)M_PI * i / SIDES;
            float nx = cosf(b) * cosf(angle), ny = sinf(b), nz = -cosf(b) * sinf(angle);
            float strand = .5f + .5f * cosf(2 * b + 24 * a);
            float r = 1.15f + .25f * strand;
            unsigned k = Vert(mesh, x + r * nx, r * ny, z + r * nz, 0, 0, nx, ny, nz);
            Vertex *v = &mesh->vertices[k];
            v->r = 170 + 83 * strand;
            v->g = 73 + 93 * strand;
            v->b = 22 + 37 * strand;
            v->a = 0;
            if (j)
            {
                unsigned next = i + 1 == SIDES ? k + 1 - SIDES : k + 1;
                Tri(mesh, k - SIDES, k, next);
                Tri(mesh, k - SIDES, next, next - SIDES);
            }
        }
    }
    Upload(mesh, false);
    return mesh->vbo && mesh->ibo;
}

// The charge paddle rotates about local X. Three bevel bands surround
// the original face decal and a solid red back, with a steel pin at each end.
static bool BuildSpinner(void)
{
    Mesh *mesh = &sMonMeshes[MON_SPINNER];
    enum { SIDES = 8, RINGS = 4 };
    if (!MeshAlloc(mesh, SIDES * (RINGS + 2 + 4), 6 * (SIDES * 5 + SIDES - 2)))
        return false;
    static const float outline[SIDES][2] = {
        {-6, -8}, {6, -8}, {7, -7}, {7, 7}, {6, 8}, {-6, 8}, {-7, 7}, {-7, -7}
    };
    static const float depth[RINGS] = {1.5f, .8f, -.8f, -1.5f};
    for (unsigned j = 0; j < RINGS; j++)
    {
        bool lip = j == 0 || j == RINGS - 1;
        Colour(239, lip ? 83 : 44, lip ? 56 : 32);
        for (unsigned i = 0; i < SIDES; i++)
        {
            float x = outline[i][0], z = outline[i][1];
            unsigned k = Vert(mesh, x * (lip ? .89f : 1), depth[j], z * (lip ? .90f : 1),
                              0, 0, x / 7, depth[j], z / 8);
            mesh->vertices[k].a = 0;
            if (j)
            {
                unsigned next = j * SIDES + (i + 1) % SIDES;
                Tri(mesh, k - SIDES, k, next);
                Tri(mesh, k - SIDES, next, next - SIDES);
            }
        }
    }
    for (int side = 1; side >= -1; side -= 2)
    {
        if (side > 0)
            Colour(0, 0, 128);
        else
            Colour(184, 43, 25);
        unsigned first = mesh->vertexCount;
        for (unsigned i = 0; i < SIDES; i++)
        {
            float x = outline[i][0], z = outline[i][1];
            unsigned k = Vert(mesh, x * .89f, side * 1.5f, z * .90f,
                              side > 0 ? (416 + 4.25f*x) / 1024 : 0, 1 - (736 - 3.75f*z) / RUBY_MON_ATLAS_HEIGHT, 0, side, 0);
            if (side < 0)
                mesh->vertices[k].a = 0;
            if (i >= 2)
                Tri(mesh, first, k - (side > 0), k - (side < 0));
        }
        Colour(175, 206, 235);
        for (unsigned j = 0; j < 2; j++)
            for (unsigned i = 0; i < SIDES; i++)
            {
                float a = i * (2 * (float)M_PI / SIDES);
                unsigned k = Vert(mesh, side * (j ? 10 : 6), cosf(a), sinf(a), 0, 0, 0, cosf(a), sinf(a));
                mesh->vertices[k].a = 0;
                if (j)
                {
                    unsigned next = k - i + (i + 1) % SIDES;
                    Tri(mesh, k - SIDES, next - SIDES, k);
                    Tri(mesh, k, next - SIDES, next);
                }
            }
    }
    Colour(255, 255, 255);
    Upload(mesh, false);
    return mesh->vbo && mesh->ibo;
}

static bool BuildPrize(unsigned pose)
{
    enum { ROWS = 12, COLS = 10 };
    Mesh *mesh = &sMonMeshes[pose];
    if (!MeshAlloc(mesh, 2 * (ROWS + 1) * (COLS + 1), 2 * ROWS * COLS * 6))
        return false;
    Colour(0, 0, 128);
    for (int back = 0; back < 2; back++)
    {
        int badge = pose == MON_LIFE ? 1 + back : 0;
        for (int j = 0; j <= ROWS; j++)
        {
            float t = (float)M_PI * (j / (float)ROWS - .5f);
            for (int i = 0; i <= COLS; i++)
            {
                float a = (float)M_PI * (back + i / (float)COLS);
                float x = cosf(t) * cosf(a), y = cosf(t) * sinf(a), z = sinf(t);
                unsigned k = Vert(mesh, 7.6f*x, 7.6f*y, 7.6f*z,
                                  (224 + 64 * badge + 30*x) / 1024, 1 - (736 - 30*z) / RUBY_MON_ATLAS_HEIGHT, x, y, z);
                if (i && j)
                {
                    unsigned b = k - COLS - 1;
                    Tri(mesh, b - 1, b, k - 1);
                    Tri(mesh, k, k - 1, b);
                }
            }
        }
    }
    Colour(255, 255, 255);
    Upload(mesh, false);
    return mesh->vbo && mesh->ibo;
}

static bool BuildPikachu(unsigned pose, unsigned sample)
{
    const NxSetModel *m = &sSet[NX_SET_PIKACHU];
    return BuildSideMon(pose, m->vertices + sample * m->vertexCount, m->vertexCount, m->indices, m->indexCount);
}

/* The models' two sheets, the game's few sprites put in the room left. */
static bool LoadRubySheets(void)
{
    uint16_t *pixels = NxSetModels_Sheet(RUBY_MON_ATLAS_HEIGHT);
    const uint32_t *fx = kRubyMonFx;
    if (pixels == NULL)
        return false;
#ifdef ROM_IMPORT
    NxRomRubySprites *sprites = LoadEntry("ruby_sprites", sizeof(*sprites));
    const uint16_t *badge = sprites->badge;
    uint32_t *painted = malloc(sizeof(kRubyMonFx));
    if (painted == NULL)
        NxPlatform_Fatal("no memory for the models");
    memcpy(painted, kRubyMonFx, sizeof(kRubyMonFx));
    memcpy(painted + NX_ROM_FX_FIRST_ROW * NX_ROM_FX_WIDTH, sprites->fx, sizeof(sprites->fx));
    fx = painted;
#else
    const uint16_t *badge = kRubyMonBadge;
#endif
    for (int y = 0; y < NX_ROM_BADGE_SIZE; y++)
        memcpy(pixels + (NX_ROM_BADGE_Y + y) * 1024 + NX_ROM_BADGE_X, badge + y * NX_ROM_BADGE_SIZE,
               NX_ROM_BADGE_SIZE * sizeof(*pixels));
    sMonTexture = ArtTexture(1024, RUBY_MON_ATLAS_HEIGHT, pixels, true, NXG_SAMPLE_MIPMAPS);
    sMonFxTex = Texture(160, MON_FX_HEIGHT, NXG_RGBA8, fx, NXG_SAMPLE_LINEAR);
    free(pixels);
#ifdef ROM_IMPORT
    free(painted);
    free(sprites);
#endif
    return true;
}

static bool PoseRubyMons(void)
{
    const NxSetModel *pond = &sSet[NX_SET_POND];
    const unsigned count = pond->vertexCount, indices = pond->indexCount;
    const float tilt = 22 * (float)M_PI / 180, c = cosf(tilt), s = sinf(tilt);
    if (!sMonTexture || !sMonFxTex || !MeshAlloc(&sMonFx, 36, 54))
        return false;
    Colour(255, 255, 255);
    for (unsigned pose = 0; pose < 2; pose++)
    {
        Mesh *mesh = &sMonMeshes[pose];
        if (!MeshAlloc(mesh, count, indices))
            return false;
        for (unsigned i = 0; i < count; i++)
        {
            const float *p = pond->vertices[i];
            float x = p[0], y = p[1], z = p[2], nx = p[5], ny = p[6], nz = p[7];
            // Bend progressively away from the attachment points.
            float side = x < 0 ? -1 : 1;
            float weight = i >= POND_BODY ? 0 : fmaxf(0, (fabsf(x) - 4.7f) / 2.8f);
            float angle = side * weight * (pose ? .22f : -.14f);
            float ca = cosf(angle), sa = sinf(angle);
            float pivot = side * 4.7f;
            float dx = x - pivot, dz = z - 3;
            x = pivot + ca * dx - sa * dz;
            z = 3 + sa * dx + ca * dz;
            float normalX = ca * nx - sa * nz;
            nz = sa * nx + ca * nz;
            // Per-vertex character material masks, independent of atlas UVs.
            Colour(i >= POND_BODY && i < POND_STEMS ? 255 : 0, i >= POND_STEMS ? 255 : 0, 0);
            const float scale = 1.8f;
            Vert(mesh, scale * x, scale * (-c * y - s * z), scale * (c * z - s * y),
                 p[3], p[4], normalX, -c * ny - s * nz, c * nz - s * ny);
        }
        Colour(255, 255, 255);
        memcpy(mesh->indices, pond->indices, indices * sizeof(*mesh->indices));
        mesh->indexCount = indices;
        Upload(mesh, false);
        if (!mesh->vbo || !mesh->ibo)
            return false;
    }
    // Lotad faces +X with -Y up. Pitch the leaf towards the camera.
    Mesh *lotad = &sMonMeshes[MON_LOTAD];
    const NxSetModel *leaf = &sSet[NX_SET_LOTAD];
    unsigned vertices = leaf->vertexCount;
    if (!MeshAlloc(lotad, vertices, leaf->indexCount))
        return false;
    Colour(0, 0, 255);
    for (unsigned i = 0; i < vertices; i++)
    {
        const float *p = leaf->vertices[i];
        float scale = 2.4f;
        Vert(lotad, scale * p[2], scale * p[0], -scale * p[1],
             p[3], p[4], p[7], p[5], -p[6]);
    }
    Colour(255, 255, 255);
    memcpy(lotad->indices, leaf->indices, leaf->indexCount * sizeof(*lotad->indices));
    lotad->indexCount = leaf->indexCount;
    Upload(lotad, false);
    if (!lotad->vbo || !lotad->ibo)
        return false;
#define BUILD_SIDE(pose, kind) BuildSideMon(pose, sSet[NX_SET_##kind].vertices, sSet[NX_SET_##kind].vertexCount, \
                                            sSet[NX_SET_##kind].indices, sSet[NX_SET_##kind].indexCount)
    for (unsigned pose = MON_CHIKORITA; pose < MON_MAKUHITA; pose++)
        if (!BUILD_SIDE(pose, CHIKORITA))
            return false;
    for (unsigned pose = MON_MAKUHITA; pose < MON_NUZLEAF; pose++)
        if (!BUILD_SIDE(pose, MAKUHITA))
            return false;
    for (unsigned pose = MON_NUZLEAF; pose < MON_PIKACHU; pose++)
        if (!BUILD_SIDE(pose, NUZLEAF))
            return false;
    for (unsigned pose = MON_PIKACHU; pose < MON_PICHU; pose++)
        if (!BuildPikachu(pose, pose - MON_PIKACHU))
            return false;
    for (unsigned pose = MON_PICHU; pose < MON_SPOINK; pose++)
        if (!BUILD_SIDE(pose, PICHU))
            return false;
    for (unsigned pose = MON_SPOINK; pose < MON_CYNDAQUIL; pose++)
        if (!BUILD_SIDE(pose, SPOINK))
            return false;
    for (unsigned pose = MON_CYNDAQUIL; pose < MON_ZIGZAGOON; pose++)
        if (!BUILD_SIDE(pose, CYNDAQUIL))
            return false;
    for (unsigned pose = MON_ZIGZAGOON; pose < MON_CATCH_NUZLEAF; pose++)
        if (!BUILD_SIDE(pose, ZIGZAGOON))
            return false;
    for (unsigned pose = MON_CATCH_NUZLEAF; pose < MON_CATCH_PIKACHU; pose++)
        if (!BUILD_SIDE(pose, NUZLEAF))
            return false;
    for (unsigned pose = MON_CATCH_PIKACHU; pose < MON_CATCH_TORCHIC; pose++)
        if (!BuildPikachu(pose, pose == MON_CATCH_PIKACHU + 2 ? 3 : 0))
            return false;
    for (unsigned pose = MON_CATCH_TORCHIC; pose < MON_CATCH_TREECKO; pose++)
        if (!BUILD_SIDE(pose, TORCHIC))
            return false;
    for (unsigned pose = MON_CATCH_TREECKO; pose < MON_CATCH_WAILMER; pose++)
        if (!BUILD_SIDE(pose, TREECKO))
            return false;
    for (unsigned pose = MON_CATCH_WAILMER; pose < MON_CATCH_POOCHYENA; pose++)
        if (!BUILD_SIDE(pose, WAILMER))
            return false;
    // The second idle frame repeats the first. The third tile is the hit.
    for (unsigned pose = MON_CATCH_POOCHYENA; pose < MON_CATCH_SILCOON; pose++)
    {
        const NxSetModel *m = &sSet[NX_SET_POOCHYENA];
        if (!BuildSideMon(pose, m->vertices + (pose == MON_CATCH_POOCHYENA + 2 ? m->vertexCount : 0), m->vertexCount,
                          m->indices, m->indexCount))
            return false;
    }
    for (unsigned pose = MON_CATCH_SILCOON; pose < MON_CATCH_CASCOON; pose++)
        if (!BUILD_SIDE(pose, SILCOON))
            return false;
    for (unsigned pose = MON_CATCH_CASCOON; pose < MON_CAVE; pose++)
        if (!BUILD_SIDE(pose, CASCOON))
            return false;
    for (int shape = 0; shape < NX_ROPE_COUNT; shape++)
        if (!BuildRope(shape))
            return false;
    return BuildSpinner() && BuildPrize(MON_PRIZE) && BuildPrize(MON_LIFE) && BuildCave() && BuildShell(-1) && BuildShell(1)
        && BUILD_SIDE(MON_GULPIN, GULPIN) && BUILD_SIDE(MON_SHARPEDO, SHARPEDO)
        && BUILD_SIDE(MON_SHARPEDO_BITE, SHARPEDO);
#undef BUILD_SIDE
}

static bool BuildRubyMons(void)
{
    uint64_t start = NxPlatform_Micros();
    bool good = LoadRubySheets();
    for (unsigned kind = 0; kind < NX_SET_COUNT; kind++)
        good = good && NxSetModel_Load(kind, &sSet[kind]);
    if (!good)
#ifdef ROM_IMPORT
        NxPlatform_Fatal("the 3D models (models.pack) are damaged: start the game again to get them again");
#else
        NxPlatform_Fatal("the 3D models (models.pack) are missing or damaged");
#endif
    good = PoseRubyMons();
    for (unsigned kind = 0; kind < NX_SET_COUNT; kind++)
        NxSetModel_Free(&sSet[kind]);
    NxLog_Write(NX_LOG_VIDEO, "the boards' models read and posed in %.0f ms", (NxPlatform_Micros() - start) / 1e3);
    return good;
}

static void PlaceMon(unsigned pose, float x, float y, float z, float s, float c,
                     float up, float depth, float angle, float stretch)
{
    Mat4 t = Translation(x, y - c * up + s * depth, z + s * up + c * depth);
    Mat4 rot = RotationZ(angle), size = Scaling(1, 1, stretch);
    Mat4 local = Multiply(&rot, &size);
    if ((pose >= MON_PICHU_WALK && pose < MON_SPOINK) || pose >= MON_PRIZE)
    {
        // Align the stride or the prize emblem with the screen plane.
        Mat4 tilt = Identity();
        tilt.m[5] = tilt.m[10] = c;
        tilt.m[6] = s;
        tilt.m[9] = -s;
        local = Multiply(&tilt, &local);
    }
    sMons[sMonCount].model = Multiply(&t, &local);
    sMons[sMonCount].pose = pose;
    sMons[sMonCount].footZ = z;
    sMons[sMonCount].fade = 1;
    sMons[sMonCount++].emission = 0;
}

// A quarter-width cell on the effects sheet, aligned with the sprite plane.
static void SideEffect(float x, float y, float z, float s, float c, float up, float height,
                       unsigned column, unsigned top, unsigned rows)
{
    unsigned start = sMonFx.vertexCount;
    for (int row = 0; row <= 1; row++)
        for (int col = 0; col <= 1; col++)
        {
            float dy = up - height * row;
            Vert(&sMonFx, x + 16 * col, y - c * dy + 6 * s, z + s * dy + 6 * c,
                 (column + col) * .25f, 1 - (float)(top + row * rows) / MON_FX_HEIGHT, 0, s, c);
        }
    Tri(&sMonFx, start, start + 1, start + 3);
    Tri(&sMonFx, start, start + 3, start + 2);
}

static bool BallPosition(const NxTableState *state, float p[3], float *base);

static bool CatchPose(unsigned pose)
{
    return pose >= MON_CATCH_ZIGZAGOON && pose < MON_CAVE
        && (pose < MON_SAPPHIRE_WAILMER || pose >= MON_CATCH_POOCHYENA);
}

/* The catch target's shown pose (BlendCatchMon). */
static Mesh sCatchBlend;
static unsigned sCatchBlendTarget = MON_MESH_COUNT, sCatchBlendTick;
static bool sCatchBlendShown;
static float sCatchMix; // a packed model's way from rest (0) to the hit (1)
static float sCatchShade; // 1 in the shaded palette the capture starts with

/* The wild encounter whose model is loaded: its three poses (idle, the
 * second idle frame repeating it, the hit) and its own texture. Only one target is on
 * the board at a time, so a new species replaces the previous one. */
static const NxCatchModel *sCatchModel;
static NxGfxTexture *sCatchTexture;
static int sCatchSpecies = -1;

static bool LoadCatchModel(unsigned species)
{
    if ((int)species == sCatchSpecies)
        return sCatchModel != NULL;
    sCatchSpecies = species;
    sCatchBlendTarget = MON_MESH_COUNT;
    for (unsigned pose = MON_CATCH_ANY; pose < MON_CAVE; pose++)
        MeshFree(&sMonMeshes[pose]);
    DeleteTexture(&sCatchTexture);
    sCatchModel = NxCatchModelFor(species);
    if (sCatchModel == NULL)
        return false;
    const NxCatchModel *m = sCatchModel;
    sCatchTexture = ArtTexture(m->width, m->height, m->pixels, true, NXG_SAMPLE_MIPMAPS);
    for (unsigned pose = 0; pose < 3 && sCatchTexture; pose++)
    {
        Mesh *mesh = &sMonMeshes[MON_CATCH_ANY + pose];
        const float (*v)[8] = m->vertices + (pose == 2 ? m->vertexCount : 0);
        if (!MeshAlloc(mesh, m->vertexCount, m->indexCount))
            break;
        // Textured actor: warm bounce light, as for the other wild encounters.
        Colour(0, 0, 216);
        for (unsigned i = 0; i < m->vertexCount; i++)
            Vert(mesh, v[i][0], v[i][2], v[i][1], v[i][3], v[i][4], v[i][5], v[i][7], v[i][6]);
        Colour(255, 255, 255);
        memcpy(mesh->indices, m->indices, m->indexCount * sizeof(*m->indices));
        mesh->indexCount = m->indexCount;
        Upload(mesh, false);
    }
    if (!sCatchTexture || !Uploaded(&sMonMeshes[MON_CAVE - 1]))
    {
        NxLog_Write(NX_LOG_VIDEO, "catch model %u not loaded", species);
        sCatchModel = NULL;
    }
    else
        NxLog_Write(NX_LOG_VIDEO, "catch model %u: %u vertices, %ux%u texture", species, m->vertexCount,
                    m->width, m->height);
    return sCatchModel != NULL;
}

static unsigned CatchMesh(const NxTableActor *actor)
{
    switch (actor->rubyMon)
    {
    case NX_MON_CATCH_ZIGZAGOON: return MON_CATCH_ZIGZAGOON + actor->tilePose[0];
    case NX_MON_CATCH_NUZLEAF: return MON_CATCH_NUZLEAF + actor->tilePose[0];
    case NX_MON_CATCH_PIKACHU: return MON_CATCH_PIKACHU + actor->tilePose[0];
    case NX_MON_CATCH_TORCHIC: return MON_CATCH_TORCHIC + actor->tilePose[0];
    case NX_MON_CATCH_TREECKO: return MON_CATCH_TREECKO + actor->tilePose[0];
    case NX_MON_CATCH_WAILMER: return MON_CATCH_WAILMER + actor->tilePose[0];
    case NX_MON_CATCH_POOCHYENA: return MON_CATCH_POOCHYENA + actor->tilePose[0];
    case NX_MON_CATCH_SILCOON: return MON_CATCH_SILCOON + actor->tilePose[0];
    case NX_MON_CATCH_CASCOON: return MON_CATCH_CASCOON + actor->tilePose[0];
    case NX_MON_CATCH_ANY:
        return LoadCatchModel(actor->catchSpecies) ? MON_CATCH_ANY + actor->tilePose[0] : MON_MESH_COUNT;
    default: return MON_MESH_COUNT;
    }
}

/* The catch target moves between its poses instead of swapping meshes:
 * a copy of the shown pose eases towards the tile's pose every game frame,
 * quickly into a hit and slowly back. The packed models go by the pose halfway,
 * so that a limb that swings round keeps its length. */

static void MixCatchModel(void)
{
    const NxCatchModel *m = sCatchModel;
    const float t = sCatchMix;
    const float a = 2 * (t - .5f) * (t - 1), b = 2 * t * (t - .5f), c = 4 * t * (1 - t);
    for (unsigned i = 0; i < m->vertexCount; i++)
    {
        const float *rest = m->vertices[i], *hit = m->vertices[m->vertexCount + i];
        const float *half = m->vertices[2 * m->vertexCount + i];
        float p[8];
        for (unsigned k = 0; k < 8; k++)
            p[k] = a * rest[k] + b * hit[k] + c * half[k];
        // The model's y is up, the mesh's is down the board (LoadCatchModel).
        Vertex *v = &sCatchBlend.vertices[i];
        v->x = p[0], v->y = p[2], v->z = p[1];
        v->nx = p[5], v->ny = p[7], v->nz = p[6];
    }
}

static void BlendCatchMon(const NxTableActor *actor, unsigned pose)
{
    const Mesh *target = &sMonMeshes[pose];
    sCatchBlendShown = false;
    if (!target->vertices || !target->vertexCount)
        return;
    unsigned base = pose - actor->tilePose[0];
    bool fresh = sCatchBlendTarget == MON_MESH_COUNT || sCatchBlendTarget < base || sCatchBlendTarget > base + 2
                 || sCatchBlend.vertexCount != target->vertexCount;
    if (fresh)
    {
        // A new encounter (or a new species): start from its pose.
        if (sCatchBlend.vertexMax < target->vertexCount || sCatchBlend.indexMax < target->indexMax)
        {
            MeshFree(&sCatchBlend);
            if (!MeshAlloc(&sCatchBlend, target->vertexCount, target->indexMax))
                return;
        }
        memcpy(sCatchBlend.vertices, target->vertices, target->vertexCount * sizeof(Vertex));
        sCatchBlend.vertexCount = target->vertexCount;
        sCatchBlendTick = actor->tilePose[1];
        sCatchMix = actor->tilePose[0] == 2;
        sCatchShade = actor->catchDim;
    }
    if (fresh || pose != sCatchBlendTarget)
    {
        // Faces, texture coordinates and colours follow the tile at once
        // (Silcoon's eyes shut, Torchic's beak closes).
        memcpy(sCatchBlend.indices, target->indices, target->indexCount * sizeof(uint32_t));
        sCatchBlend.indexCount = target->indexCount;
        for (unsigned i = 0; i < target->vertexCount; i++)
        {
            Vertex *v = &sCatchBlend.vertices[i];
            const Vertex *t = &target->vertices[i];
            v->u = t->u, v->v = t->v;
            v->r = t->r, v->g = t->g, v->b = t->b, v->a = t->a;
        }
        sCatchBlendTarget = pose;
    }
    unsigned steps = (actor->tilePose[1] + 50 - sCatchBlendTick) % 50;
    sCatchBlendTick = actor->tilePose[1];
    if (steps > 4)
        steps = 4;
    float rate = actor->tilePose[0] ? .42f : .16f;
    float keep = powf(1 - rate, (float)steps);
    // The capture's shaded palette eases in and out.
    float shade = actor->catchDim;
    sCatchShade = shade + (sCatchShade - shade) * powf(1 - .42f, (float)steps);
    if (steps && base == MON_CATCH_ANY)
    {
        float mix = actor->tilePose[0] == 2;
        sCatchMix = mix + (sCatchMix - mix) * keep;
        if (fabsf(sCatchMix - mix) < .002f)
            sCatchMix = mix;
        MixCatchModel();
    }
    else if (steps)
    {
        for (unsigned i = 0; i < target->vertexCount; i++)
        {
            Vertex *v = &sCatchBlend.vertices[i];
            const Vertex *t = &target->vertices[i];
            v->x = t->x + (v->x - t->x) * keep, v->y = t->y + (v->y - t->y) * keep;
            v->z = t->z + (v->z - t->z) * keep;
            v->nx = t->nx + (v->nx - t->nx) * keep, v->ny = t->ny + (v->ny - t->ny) * keep;
            v->nz = t->nz + (v->nz - t->nz) * keep;
        }
    }
    if (fresh || steps)
    {
        sCatchBlend.dynamic = true;
        sCatchBlend.uploadedVertices = sCatchBlend.vertexCount;
        sCatchBlend.uploadedIndices = sCatchBlend.indexCount;
        sCatchBlend.uploadedFrame = ~0u; // upload again before the next draw
    }
    sCatchBlendShown = true;
}

// The basket and its occupants rock together about the foot ring.
// Shake is applied after rotation, in board space.
static Mat4 BasketRock(const NxTableState *state)
{
    float angle = state->netFrame == 1 ? -.18f : state->netFrame == 2 ? .18f : 0;
    float c = cosf(angle), s = sinf(angle);
    Mat4 m = Identity();
    m.m[0] = c, m.m[2] = s, m.m[8] = -s, m.m[10] = c;
    m.m[12] = 26 * (1 - c) + 13 * s;
    m.m[14] = 13 * (1 - c) - 26 * s + 10 * fabsf(s);
    return m;
}

// Centre of the lift in sapphire.incubator, one pixel right of the OAM anchor.
enum { INCUBATOR_Y = 83, INCUBATOR_TOP = 82 };
#include "nx_boss.h"

/* The mesh a placed Pokémon is drawn with: the catch target's blend, a
 * boss's own. */
static const Mesh *MonMesh(unsigned i)
{
    if (sMons[i].pose >= MON_MESH_COUNT)
        return &sBosses[sMons[i].pose - MON_MESH_COUNT].mesh;
    return sCatchBlendShown && CatchPose(sMons[i].pose) ? &sCatchBlend : &sMonMeshes[sMons[i].pose];
}

static void PlaceCatchMon(const NxTableState *state, const NxTableActor *actor, unsigned pose)
{
    BlendCatchMon(actor, pose);
    // Centre on the 48x48 target even when the visible tile bounds change.
    float x = actor->x + 24 + state->shakeX;
    bool upright = actor->rubyMon != NX_MON_CATCH_ZIGZAGOON;
    bool low = actor->rubyMon == NX_MON_CATCH_WAILMER || actor->rubyMon == NX_MON_CATCH_POOCHYENA;
    float foot = actor->rubyMon == NX_MON_CATCH_ANY ? sCatchModel->foot : low ? 32 : upright ? 37 : 28;
    float y = actor->y + foot + state->shakeY;
    float z = .5f;
    float breath = .025f * sinf(actor->tilePose[1] * .125664f);
    float t = actor->tilePose[2] / 30.f;
    float ball[3], base;
    if (t > 0 && BallPosition(state, ball, &base))
    {
        t = t * t * (3 - 2 * t);
        x += (ball[0] - x) * t;
        y += (ball[1] - y) * t;
        z += (ball[2] - z) * t;
    }
    float size = fmaxf(.01f, 1 - t);
    Mat4 origin = Translation(x, y, z);
    Mat4 scale = Scaling(size, upright ? size : .90f * size, size * (1 + breath));
    sMons[sMonCount].model = Multiply(&origin, &scale);
    sMons[sMonCount].pose = pose;
    sMons[sMonCount].beamTick = actor->tilePose[2];
    sMons[sMonCount].footZ = .5f;
    sMons[sMonCount].fade = 1;
    sMons[sMonCount++].emission = 0;
}

// The Gulpin stack is one actor, with two OAM entries per individual.
// Use the top half of each visible pair and retain the original gas puff.
static bool PlaceSideMons(const NxTableState *state, const NxTableActor *actor, const ActorCell *cell,
                          float y, float z, float s, float c, float caveFoot)
{
    if (sMonCount >= MON_LIMIT || actor->rubyMon == NX_MON_ZIGZAGOON || CatchMesh(actor) != MON_MESH_COUNT)
        return false;
    if (actor->rubyMon == NX_MON_SAPPHIRE_WAILMER)
    {
        const NxTableSprite *part = &state->sprites[actor->first];
        float x = actor->x + part->x + 24 + state->shakeX;
        float foot = actor->y + part->y + 19 + state->shakeY;
        unsigned f = actor->tilePose[0];
        PlaceMon(MON_SAPPHIRE_WAILMER + f, x, foot, .5f, s, c, 0, 0, f == 4 ? .35f : .63f, 1);
        return true;
    }
    if (actor->rubyMon == NX_MON_SAPPHIRE_ZIGZAGOON)
    {
        // The group stays by the right rail. Its first piece crosses the
        // display, turns and jumps back along the roulette trajectory.
        const NxTableSprite *part = &state->sprites[actor->first];
        static const float yaw[] = {1.03f, .9f, 1.95f, 1.95f, 1.26f, 2.98f, -2.35f, -2.03f, -1.84f, .98f};
        static const float tall[] = {1, .93f, .76f, .69f, .91f, .82f, .68f, .77f, 1, .97f};
        unsigned f = actor->tilePose[0], key = actor->tilePose[1];
        if (f >= sizeof(yaw) / sizeof(*yaw))
            return false;
        float x = actor->x + part->x + (f < 2 || f == 4 || f == 9 ? 21 : 24) + state->shakeX;
        float foot = actor->y + part->y + 23 + state->shakeY;
        float jump = key >= 15 && key <= 19 ? -part->y : 0;
        float base = .5f + ReliefAt(x - state->shakeX, foot - state->shakeY);
        PlaceMon(MON_ZIGZAGOON + (f == 1 || f == 3 || f == 7), x, foot + jump, base + jump,
                 s, c, 0, 0, yaw[f], tall[f]);
        Mat4 scale = Scaling(1.13f, 1.27f, 1.14f);
        Mat4 *model = &sMons[sMonCount - 1].model;
        *model = Multiply(model, &scale);
        sMons[sMonCount - 1].footZ = base;
        return true;
    }
    if (actor->rubyMon == NX_MON_SPINNER)
    {
        float angle = (90 - DEFAULT_PITCH) * (float)M_PI / 180
                    + 2 * (float)M_PI * actor->tilePose[0] / actor->tilePose[1];
        float x = actor->x + (cell->minX + cell->maxX) * .5f + state->shakeX;
        Mat4 *m = &sMons[sMonCount].model;
        *m = Translation(x, y - 4, z + 9);
        m->m[5] = m->m[10] = cosf(angle);
        m->m[6] = sinf(angle);
        m->m[9] = -m->m[6];
        sMons[sMonCount].pose = MON_SPINNER;
        sMons[sMonCount].footZ = z;
        sMons[sMonCount].fade = 1;
        sMons[sMonCount++].emission = 0;
        return true;
    }
    if (actor->rubyMon == NX_MON_PRIZE)
    {
        unsigned frame = actor->tilePose[0];
        static const float turns[] = {0, -.62f, -1.48f, .62f, 0, -2.32f, -3.14f, .62f};
        PlaceMon(frame >= 4 ? MON_LIFE : MON_PRIZE, actor->x + 8 + state->shakeX,
                 y, z, s, c, 8, 4, turns[frame], 1);
        return true;
    }
    if (actor->rubyMon == NX_MON_CYNDAQUIL)
    {
        unsigned frame = actor->tilePose[0];
        bool entrance = frame == 1;
        float x = actor->x + cell->minX + (entrance ? 17 : 20) + state->shakeX;
        // The guard advances in eleven-pixel steps. Once the roots
        // are inside, use the same unlit body as the entrance tile.
        float distance = y - state->shakeY - caveFoot;
        unsigned pose = MON_CYNDAQUIL + frame;
        if (!entrance && caveFoot >= 0 && distance < 31)
            pose = distance < 20 ? MON_CYNDAQUIL + 1 : MON_CYNDAQUIL_LOW + frame;
        PlaceMon(pose, x, y, z, s, c, entrance ? 2 : 7, 0,
                 entrance ? -.29f : -.48f, frame == 4 ? .96f : 1);
        return true;
    }
    if (actor->rubyMon == NX_MON_SPOINK)
    {
        float x = actor->x + cell->minX + 11 + state->shakeX;
        PlaceMon(MON_SPOINK + actor->tilePose[0], x, y, z, s, c, 2, 3, -.01f, 1);
        return true;
    }
    if (actor->rubyMon == NX_MON_PICHU_WALK)
    {
        static const float facing[] = {0, -1.26f, 3.14f, 1.26f};
        float x = actor->x + (cell->minX + cell->maxX) * .5f + state->shakeX;
        // The route starts outside the cabinet. Clear its raised front rail
        // along the view axis until the walker reaches the playfield.
        float rail = fminf(1, fmaxf(0, (actor->y - 426) / 15.f));
        PlaceMon(MON_PICHU_WALK + actor->tilePose[1], x, y, z, s, c, 5,
                 6 + 45 * rail, facing[actor->tilePose[0]], 1);
        return true;
    }
    if (actor->rubyMon == NX_MON_PIKACHU || actor->rubyMon == NX_MON_PICHU)
    {
        unsigned frame = actor->tilePose[0];
        bool pichu = actor->rubyMon == NX_MON_PICHU;
        bool flash = frame >= (pichu ? 3 : 5);
        unsigned k = flash || frame == 2 ? 2 : frame == 1 || frame == 4;
        if (actor->tilePose[1])
        {
            // Brace, release the bolt, then relax before the lane reopens.
            unsigned phase = actor->tilePose[1] - 1;
            k = phase < 17 ? (pichu ? 1 : 3) : phase < 25 ? 2 : 0;
            flash = phase > 0 && phase < 25;
            frame = phase;
        }
        float x = actor->x + cell->minX + 16 + state->shakeX;
        PlaceMon((pichu ? MON_PICHU : MON_PIKACHU) + k, x, y, z, s, c, 4, 4,
                 pichu ? -.12f : .07f, pichu && k == 1 ? .94f : 1);
        if (flash)
        {
            // Scale the arc around the same foot position as the model.
            float size = pichu ? sPichuScale : 1;
            unsigned start = sMonFx.vertexCount;
            sMons[sMonCount - 1].emission = 1;
            for (int row = 0; row < 2; row++)
                for (int col = 0; col < 2; col++)
                {
                    float up = 4 + (row ? -8 : 23) * size;
                    float v = 1 - ((frame & 1) + row) * (160.f / MON_FX_HEIGHT);
                    Vert(&sMonFx, x + (col * 30 - 15) * size, y - c * up + 12 * s, z + s * up + 12 * c,
                         col, v, 0, s, c);
                }
            Tri(&sMonFx, start, start + 1, start + 3);
            Tri(&sMonFx, start, start + 3, start + 2);
        }
        return true;
    }
    if (actor->rubyMon == NX_MON_NUZLEAF)
    {
        unsigned frame = actor->tilePose[0];
        unsigned k = frame < 8 ? frame % 2 : frame - 6;
        float x = actor->x + cell->minX + state->shakeX;
        if (frame == 8 || frame == 12 || frame == 13 || frame == 17)
        {
            unsigned column = frame == 8 ? 0 : frame == 17 ? 3 : frame - 11;
            SideEffect(x + (frame == 17 ? 12 : 0), y, z, s, c, cell->maxY - cell->minY,
                       16, column, 540, 40);
        }
        if (k >= 10)
            PlaceMon(MON_NUZLEAF + k, x, y, z, s, c, 19, 3, 0, 1);
        else
            PlaceMon(MON_NUZLEAF + k, x + (k == 9 ? 7 : 16), y, z, s, c,
                     k == 5 ? 2 : 4, 5, k == 9 ? -.92f : -.35f, k == 1 ? .94f : 1);
        return true;
    }
    if (actor->rubyMon == NX_MON_CHIKORITA || actor->rubyMon == NX_MON_MAKUHITA)
    {
        unsigned frame = actor->tilePose[0];
        float x = actor->x + cell->minX + state->shakeX;
        if (actor->rubyMon == NX_MON_CHIKORITA)
            // Centre the stance on the diagonal guide in world space.
            PlaceMon(MON_CHIKORITA + frame, x + 8, y - 7, z - .5f, s, c, 0, 0, -.54f, frame == 1 ? .94f : 1);
        else
            PlaceMon(MON_MAKUHITA + frame, x + 24, y, z, s, c, 6, 6,
                     frame < 2 ? .48f : frame >= 7 ? 1.74f : frame >= 4 ? 2.41f : 2.13f, frame == 1 || frame == 3 ? .94f : 1);
        return true;
    }
    unsigned first = sMonCount;
    for (unsigned i = 0; i < actor->count && sMonCount < MON_LIMIT; i++)
    {
        const NxTableSprite *part = &state->sprites[actor->first + i];
        int w, h;
        SpriteBox(part, &w, &h);
        if (w != 32)
            continue;
        float x = actor->x + part->x + state->shakeX;
        float up = cell->maxY - part->y;
        float angle, depth, stretch = 1;
        unsigned pose;
        if (actor->rubyMon == NX_MON_GULPIN)
        {
            if (h != 16)
                continue;
            unsigned tile = part->attr2 & 1023;
            if (tile < 0x1c4 || tile > 0x1dc || (tile - 0x1c4) % 12)
                continue;
            unsigned slot = (tile - 0x1c4) / 12;
            unsigned frame = actor->tilePose[slot];
            pose = MON_GULPIN;
            angle = -.75f;
            depth = 1 + 1.5f * slot;
            stretch = frame >= 2 && frame <= 4 ? .74f : frame == 1 ? 1.06f : 1;
            if (frame >= 2)
                SideEffect(x + 16, y, z, s, c, up, 24, frame - 2, 480, 60);
            x += 12;
            up -= 20;
        }
        else
        {
            if (h != 32)
                continue;
            unsigned catchFrame = actor->tilePose[1];
            bool bite = actor->tilePose[0] == 2 || catchFrame == 6 || catchFrame == 7
                        || (catchFrame >= 17 && catchFrame <= 22);
            pose = bite ? MON_SHARPEDO_BITE : MON_SHARPEDO;
            stretch = actor->tilePose[0] == 1 ? .95f : 1;
            angle = .83f + part->x * .035f;
            depth = 5;
            x += 17;
            up -= 13;
        }
        PlaceMon(pose, x, y, z, s, c, up, depth, angle, stretch);
    }
    return sMonCount != first;
}

static void PlaceHatchMesh(unsigned pose, Mat4 base, float roll, float width, float height, float glow)
{
    Mat4 local = Scaling(width, 1, height);
    local.m[0] *= cosf(roll);
    local.m[2] = width * sinf(roll);
    local.m[8] = -height * sinf(roll);
    local.m[10] *= cosf(roll);
    sMons[sMonCount].model = Multiply(&base, &local);
    sMons[sMonCount].pose = pose;
    sMons[sMonCount].fade = 1;
    sMons[sMonCount].footZ = 0;
    sMons[sMonCount++].emission = glow;
}

// Fixed inclination in table space, shared by the nest and both shells.
static void PlaceHatchPart(unsigned pose, float x, float foot, float up, float depth,
                           float roll, float width, float height, float glow)
{
    float angle = (90 - DEFAULT_PITCH) * (float)M_PI / 180;
    float c = cosf(angle), s = sinf(angle);
    Mat4 base = Translation(x, foot - s * up + c * depth, .5f + c * up + s * depth);
    base.m[5] = base.m[10] = c;
    base.m[6] = s;
    base.m[9] = -s;
    PlaceHatchMesh(pose, base, roll, width, height, glow);
}

static bool PlaceHatch(const NxTableActor *actor, const ActorCell *cell, float x, float foot, float offset)
{
    unsigned tile = actor->tilePose[0];
    if (actor->support == NX_SUPPORT_CAVE && sMonCount < MON_LIMIT)
    {
        static const float height[] = {1, 1.16f, .90f, 1, 1, 1.12f};
        static const float width[] = {1, .94f, 1.10f, 1, 1, .98f};
        static const float glow[] = {0, 0, 0, .56f, 1, .96f};
        PlaceHatchPart(MON_CAVE, x, foot, 0, 0, 0, width[tile], height[tile], glow[tile]);
        return true;
    }
    if (actor->support != NX_SUPPORT_EGG || sMonCount + 2 > MON_LIMIT)
        return false;
    // Sapphire's resting OAM starts 40 pixels above the anchor. Its
    // motion relative to that point is vertical on the machine.
    float up = sTable == 1 ? -40 - cell->minY : offset - cell->minY - 13;
    float dx = cell->minX + 16;
    float roll = tile == 1 ? .24f : tile == 2 ? -.24f : -.09f * dx;
    float split = 0;
    if (tile >= 5)
    {
        // The two shell OAM entries change from tall to wide as they fall.
        dx = 0;
        float halfWidth = (cell->maxX - cell->minX) * .5f;
        split = halfWidth - (tile == 5 ? 13 : 16);
        roll = tile == 5 ? -.12f * (split - 2) : -1.58f;
        if (sTable == 1)
        {
            // Clear the emerging hatchling. The fallen halves rest on
            // the two side jaws at z=80, just in front of the disc.
            if (tile == 5)
                split += 2 * (split - 2);
            else
            {
                split = halfWidth - 7;
                foot += 10;
                up = -4;
            }
        }
        else if (tile == 6)
            up += 5;
    }
    for (int side = -1; side <= 1; side += 2)
    {
        unsigned pose = side < 0 ? MON_SHELL_LEFT : MON_SHELL_RIGHT;
        float centre = x + dx + side * split;
        float tilt = tile < 5 ? roll : side * roll;
        float glow = tile == 3 ? .5f : tile == 4 ? 1 : 0;
        if (sTable == 1)
            PlaceHatchMesh(pose, Translation(centre, foot, offset + up), tilt, 1, 1, glow);
        else
            PlaceHatchPart(pose, centre, foot, up, tile == 6 ? 14 : 7, tilt, 1, 1, glow);
    }
    return true;
}

/* Billboard and decal quads for this frame's actors (3ds_table.c). */
static void BuildActorQuads(const NxBoardFrame *frame, const NxTableState *state)
{
    float s = sinf(CAMERA_PITCH), c = cosf(CAMERA_PITCH);

    sMonCount = 0;
    sCatchBlendShown = false;
    unsigned wakes = 0;
    memset(sU.pond, 0, sizeof(sU.pond));
    sMonFx.vertexCount = sMonFx.indexCount = 0;
    sBillboards.vertexCount = sBillboards.indexCount = 0;
    sFront.vertexCount = sFront.indexCount = 0;
    sDecals.vertexCount = sDecals.indexCount = 0;
    sShadowCards.vertexCount = sShadowCards.indexCount = 0;
    /* The egg cave's foot line, when it is shown: the egg sits on its nest,
     * in the plane of the cave's picture as on the GBA. */
    float caveFoot = -1;
    for (unsigned a = 0; a < state->actorCount; a++)
        if (state->actors[a].support == NX_SUPPORT_CAVE && sCells[a].cellX >= 0)
            caveFoot = state->actors[a].y + sCells[a].maxY;
    PlaceBosses(state, caveFoot);
    if (caveFoot >= 0 && state->delivery.length > 0 && sMonCount < MON_LIMIT)
    {
        float length = state->delivery.ropeShape == NX_ROPE_LOOP ? 20 : 55;
        PlaceHatchPart(MON_ROPE + state->delivery.ropeShape, state->delivery.ropeX + state->shakeX,
                       caveFoot + state->shakeY, caveFoot - state->delivery.ropeY, 15, 0,
                       1, state->delivery.length / length, 0);
        sMons[sMonCount - 1].footZ = -1000;
    }
    if (caveFoot >= 0 && state->delivery.eggX && sMonCount + 2 <= MON_LIMIT)
        for (int side = 0; side < 2; side++)
            PlaceHatchPart(MON_SHELL_LEFT + side, state->delivery.eggX + state->shakeX, caveFoot + state->shakeY,
                           caveFoot - state->delivery.eggY, 7, 0, 1, 1, 0);
    for (unsigned a = 0; a < state->actorCount; a++)
    {
        const NxTableActor *actor = &state->actors[a];
        const ActorCell *cell = &sCells[a];
        float u0, u1, v0, v1, x0, x1;
        Mesh *mesh;
        unsigned i0, i1, i2, i3;

        if (cell->cellX < 0)
            continue;
        u0 = cell->cellX / (float)ATLAS_SIZE;
        u1 = (cell->cellX + cell->maxX - cell->minX) / (float)ATLAS_SIZE;
        v0 = 1.0f - cell->cellY / (float)ATLAS_SIZE;
        v1 = 1.0f - (cell->cellY + cell->maxY - cell->minY) / (float)ATLAS_SIZE;
        x0 = actor->x + cell->minX + state->shakeX;
        x1 = actor->x + cell->maxX + state->shakeX;
        unsigned catchMesh = CatchMesh(actor);
        if (catchMesh != MON_MESH_COUNT && gNxSettings.pokemon3d && sTableModel
            && sMonCount < MON_LIMIT && Uploaded(&sMonMeshes[catchMesh]))
        {
            PlaceCatchMon(state, actor, catchMesh);
            continue;
        }
        // The Sapphire rail crosses the paddle on screen. Its priority
        // would flatten the paddle onto the floor before PlaceSideMons.
        if (sTable == 1 && sTableModel && gNxSettings.pokemon3d && actor->rubyMon == NX_MON_SPINNER
            && PlaceSideMons(state, actor, cell, actor->y + cell->maxY + state->shakeY, .5f, s, c, caveFoot))
            continue;
        // A retracted bumper straddles the wall. Let depth hide its back
        // instead of switching to the flattened sprite halfway through travel.
        if (actor->rubyMon == NX_MON_ZIGZAGOON && gNxSettings.pokemon3d && RubyActor(actor)
            && sMonCount < MON_LIMIT && Uploaded(&sMonMeshes[MON_ZIGZAGOON + actor->tilePose[0]]))
        {
            float facing = actor->tilePose[1] ? -1 : 1;
            float x = (x0 + x1) * .5f - 4 * facing;
            float y = actor->y + cell->maxY + state->shakeY - 9;
            // The game extends each bumper from 3 to 14 board pixels.
            float stretch = .78f + .02f * (actor->tilePose[2] - 3);
            PlaceMon(MON_ZIGZAGOON + actor->tilePose[0], x, y, .5f, s, c, 0, 0, -1.14f * facing, stretch);
            continue;
        }
        if (actor->kind == NX_ACTOR_SIGN && HasMachine())
        {
            mesh = &sDecals;
            float x = state->shakeX, y = state->shakeY;
            /* Match the inclined glass in sapphire.shop, including the
             * lower eight rows of the second sprite. */
            i0 = Vert(mesh, x + 19, y + 136, 82, u0, v0, 0, 0.6f, 0.8f);
            i1 = Vert(mesh, x + 83, y + 136, 82, u1, v0, 0, 0.6f, 0.8f);
            i2 = Vert(mesh, x + 83, y + 168, 58, u1, v1, 0, 0.6f, 0.8f);
            i3 = Vert(mesh, x + 19, y + 168, 58, u0, v1, 0, 0.6f, 0.8f);
        }
        else if (actor->kind == NX_ACTOR_GATE)
        {
            /* The diagonal and the two independent half-gates are in
             * the original animated tile. Span the inside of both posts. */
            float x = state->shakeX, y = state->shakeY;
            mesh = &sDecals;
            i0 = Vert(mesh, x + 58, y + 181, 13, u0, v0, 0, 0, 1);
            i1 = Vert(mesh, x + 82, y + 181, 13, u1, v0, 0, 0, 1);
            i2 = Vert(mesh, x + 82, y + 201, 7, u1, v1, 0, 0, 1);
            i3 = Vert(mesh, x + 58, y + 201, 7, u0, v1, 0, 0, 1);
        }
        else if (actor->kind == NX_ACTOR_DOOR && sTableModel != NULL && sTableModel->door != NULL)
        {
            /* In the modelled doorway: on the wall's plane, its bottom on
             * the sill, as wide as the doorway (proportions kept). */
            const float *d = sTableModel->door;
            float w = d[5], h = w * (cell->maxY - cell->minY) / (float)(cell->maxX - cell->minX);
            float tx = d[4], ty = -d[3];
            float bx = d[0] + state->shakeX, by = d[1] + state->shakeY, z0 = d[2], z1 = d[2] + fminf(h, d[6] + 2);
            mesh = &sBillboards;
            i0 = Vert(mesh, bx - tx * w / 2, by - ty * w / 2, z1, u0, v0, d[3], d[4], 0);
            i1 = Vert(mesh, bx + tx * w / 2, by + ty * w / 2, z1, u1, v0, d[3], d[4], 0);
            i2 = Vert(mesh, bx + tx * w / 2, by + ty * w / 2, z0, u1, v1, d[3], d[4], 0);
            i3 = Vert(mesh, bx - tx * w / 2, by - ty * w / 2, z0, u0, v1, d[3], d[4], 0);
        }
        else if (actor->kind == NX_ACTOR_FLAT || actor->kind == NX_ACTOR_WATER
                 || (actor->behind && (!RubyActor(actor) || actor->support == NX_SUPPORT_FIELD)
                     && ReliefUnder(x0, x1, actor->y + cell->maxY + state->shakeY - 2) > 0))
        {
            /* Behind a wall on the GBA: flat on the floor, the model's walls
             * covering it as the GBA's top layer did. */
            float y0 = actor->y + cell->minY + state->shakeY, y1 = actor->y + cell->maxY + state->shakeY;
            if (actor->clipX1 > actor->clipX0)
            {
                float cx0 = actor->clipX0 + state->shakeX, cx1 = actor->clipX1 + state->shakeX;
                float cy0 = actor->clipY0 + state->shakeY, cy1 = actor->clipY1 + state->shakeY;
                float nx0 = fmaxf(x0, cx0), nx1 = fminf(x1, cx1), ny0 = fmaxf(y0, cy0), ny1 = fminf(y1, cy1);
                if (nx1 <= nx0 || ny1 <= ny0)
                    continue;
                float du = (u1 - u0) / (x1 - x0), dv = (v1 - v0) / (y1 - y0);
                u0 += (nx0 - x0) * du, u1 -= (x1 - nx1) * du;
                v0 += (ny0 - y0) * dv, v1 -= (y1 - ny1) * dv;
                x0 = nx0, x1 = nx1, y0 = ny0, y1 = ny1;
            }
            float z = (actor->kind == NX_ACTOR_FLAT ? fmaxf(actor->z, ReliefUnder(x0, x1, (y0 + y1) / 2)) : 0) + 0.5f;
            if (actor->kind == NX_ACTOR_WATER)
            {
                if (!sTableModel)
                    continue;
                z = -0.5f; /* dry land occludes the parts outside the water */
            }
            mesh = &sDecals;
            i0 = Vert(mesh, x0, y0, z, u0, v0, 0, 0, 1);
            i1 = Vert(mesh, x1, y0, z, u1, v0, 0, 0, 1);
            i2 = Vert(mesh, x1, y1, z, u1, v1, 0, 0, 1);
            i3 = Vert(mesh, x0, y1, z, u0, v1, 0, 0, 1);
        }
        else
        {
            /* Standing on the table at the box's bottom edge, facing the
             * camera: its height runs along the camera's up vector. */
            float h = cell->maxY - cell->minY;
            float y = actor->y + cell->maxY + state->shakeY, z = fmaxf(actor->z, ReliefUnder(x0, x1, y - 2));
            bool front = actor->front;
            bool upperGrass = sTable == 3 && actor->support == NX_SUPPORT_FIELD;
            if (upperGrass)
            {
                // The roots sit on the meadow. Keep the wide outer blades
                // inside the two curved corners of the raised border.
                float centre = (x0 + x1) * .5f - state->shakeX;
                float inset = fminf(204, fmaxf(36, centre)) - centre;
                x0 += inset;
                x1 += inset;
                z = 0;
            }
            else if (actor->support == NX_SUPPORT_BASKET && Uploaded(&sNet))
            {
                /* The first sprite sits in front of the two outer ones. */
                int row = actor->planeLayer;
                y = 317 + state->shakeY - (row ? 2 + row : 0);
                z = 12 + 292 - actor->y - cell->minY + (row ? 4 : 0);
                front = false;
            }
            else if (sTable == 1 && sTableModel && actor->support == NX_SUPPORT_EGG)
            {
                /* The resting anchor is (208,70). Keep the egg on the
                 * elevator, including its 26-pixel rise after a hatch. */
                y = 108 + state->shakeY; /* ten transparent rows at the foot */
                z = 83 + 70 - actor->y;
                // sapphire.incubator centres the disc at (209,83,82).
                // The shell stands 9.6 units above its base.
                if (gNxSettings.pokemon3d && PlaceHatch(actor, cell, actor->x + 1 + state->shakeX,
                                                      INCUBATOR_Y + state->shakeY, INCUBATOR_TOP + 9.6f + 70 - actor->y))
                    continue;
                front = false;
            }
            else if (RubyActor(actor))
            {
                float x = actor->x + (cell->minX + cell->maxX) * .5f;
                float foot = actor->y + cell->maxY;
                float centre = foot - h * .5f;
                front = false;
                z = 0;
                switch (actor->support)
                {
                case NX_SUPPORT_RAMP:
                    /* Its middle can be past the ramp's map where the ramp
                     * ends (Nuzleaf at its upper place): its feet too. */
                    z = fmaxf(NxTable_RampHeightAt(x, centre), NxTable_RampHeightAt(x, foot - 2));
                    // As Nuzleaf falls, both samples enter the gap. The group's
                    // anchor stays at the lip, even for the horizontal OAM.
                    if (actor->rubyMon == NX_MON_NUZLEAF)
                        z = fmaxf(z, NxTable_RampHeightAt(actor->x + 16, actor->y + 38));
                    break;
                case NX_SUPPORT_RELIEF:
                    z = fmaxf(ReliefAt(x, foot - 2), ReliefAt(x, centre));
                    break;
                case NX_SUPPORT_WELL:
                    z = ReliefAt(x, foot - 2);
                    break;
                case NX_SUPPORT_POND:
                    foot += h * .5f * (1 - c);
                    break;
                case NX_SUPPORT_EGG:
                    foot = actor->y + 16;
                    z = ReliefAt(actor->x, actor->y - 8);
                    break;
                }
                y = foot + state->shakeY;
#ifdef RUBY_MODEL_LANE_PROJECTION
                y += z * RUBY_MODEL_LANE_PROJECTION;
#endif
                if (actor->support == NX_SUPPORT_EGG && caveFoot >= 0)
                {
                    /* Up the cave's picture from its foot, a little in front. */
                    float d = caveFoot - (actor->y + cell->maxY);
                    y = caveFoot - c * d + state->shakeY + s;
                    z = s * d + c;
                }
                else if (actor->support == NX_SUPPORT_EGG)
                {
                    float lift = 16 - cell->maxY;
                    y += s - lift * c;
                    z += c + lift * s;
                }
                z += .5f;
            }
            if (actor->planeFoot > 0)
            {
                /* Up the shared picture from its foot line, a layer a
                 * little towards the camera. */
                float d = actor->planeFoot - (actor->y + cell->maxY), k = 0.5f + actor->planeLayer;
                y = actor->planeFoot - c * d + state->shakeY + s * k;
                z = s * d + c * k;
            }
            if (gNxSettings.pokemon3d && caveFoot >= 0 && RubyActor(actor)
                && PlaceHatch(actor, cell, actor->x + state->shakeX, caveFoot + state->shakeY, caveFoot - actor->y))
                continue;
            if (gNxSettings.pokemon3d && actor->rubyMon && PlaceSideMons(state, actor, cell, y, z, s, c, caveFoot))
                continue;
            bool changing = actor->support == NX_SUPPORT_POND && actor->pondChange;
            // Mirror the game's 144-tick dive about the submerged interval.
            // The floor depth clips both the mesh and the expanded outline.
            float elapsed = changing ? fminf(actor->pondChange - 1, 144 - actor->pondChange) : 0;
            float dive = fminf(1, elapsed / 40);
            dive = dive * dive * (3 - 2 * dive);
            if (actor->support == NX_SUPPORT_POND && wakes < 3)
            {
                float *wake = sU.pond[wakes++];
                wake[0] = (x0 + x1) * .5f - state->shakeX;
                wake[1] = y - state->shakeY - c * (actor->lotad ? 13 : 10) - 3 * s;
                wake[2] = fminf(1, fmaxf(0, (55 - elapsed) / 18));
                wake[3] = actor->pondPose >= 9 ? 1 : dive;
            }
            // The mirrored halves share their centre column (16 + 16 - 1).
            if (gNxSettings.pokemon3d && (actor->pondPose || changing) && actor->count == 2
                && h == 32 && cell->maxX - cell->minX == 31 && sMonCount < MON_LIMIT)
            {
                if (dive >= 1)
                    continue;
                unsigned pose = changing ? 0 : actor->pondPose - 1;
                float up = pose == 0 ? 10 : pose == 1 ? 7 : pose == 8 ? 4 : 6;
                if (actor->lotad)
                    up = pose == 0 ? 13 : pose == 1 ? 11 : 10;
                unsigned bank = state->sprites[actor->first].attr2 >> 12;
                float fade = (frame->objPalette[16 * bank + 6] & 31) / 31.0f;
                float depth = dive * (actor->lotad ? 22 : 32);
                Mat4 model = Translation((x0 + x1) * .5f, y - c * up - 3 * s, z + s * up - 3 * c - depth);
                if (dive > 0)
                {
                    // Let the near side break the surface first, especially
                    // on Lotad's broad leaf, then settle back to level.
                    float roll = (actor->lotad ? .32f : .14f) * sinf(dive * (float)M_PI);
                    model.m[5] = model.m[10] = cosf(roll);
                    model.m[6] = sinf(roll);
                    model.m[9] = -model.m[6];
                }
                sMons[sMonCount].model = model;
                sMons[sMonCount].pose = actor->lotad ? MON_LOTAD : (pose & 1);
                sMons[sMonCount].footZ = z - depth;
                sMons[sMonCount].fade = fade;
                sMons[sMonCount++].emission = pose >= 8;
                bool spray = actor->lotad;
                spray = spray && !gNxSettings.remastered;
                if (pose >= 8 && (!actor->lotad || spray))
                {
                    // The atlas holds two arcs and the original Lotad spray.
                    // Align the latter with the 31-pixel mirrored sprite.
                    float baseY = y - c * up + 6 * s, baseZ = z + s * up + 6 * c;
                    float left = (x0 + x1) * .5f - 20, width = 40;
                    float v = 1 - (actor->lotad ? 2 : pose == 8 ? 0 : 1) * (160.f / MON_FX_HEIGHT);
                    if (actor->lotad)
                    {
                        left = x0;
                        width = 32;
                        baseY = y + 6 * s;
                        baseZ = z + 6 * c;
                    }
                    unsigned start = sMonFx.vertexCount;
                    Colour(255 * fade, 255 * fade, 255 * fade);
                    for (int row = 0; row < 2; row++)
                    {
                        float dy = actor->lotad ? (row ? 0 : 32) : (row ? -8 : 30);
                        for (int col = 0; col < 2; col++)
                            Vert(&sMonFx, left + width * col, baseY - c * dy, baseZ + s * dy,
                                 col, v - row * (160.f / MON_FX_HEIGHT), 0, s, c);
                    }
                    Colour(255, 255, 255);
                    Tri(&sMonFx, start, start + 1, start + 3);
                    Tri(&sMonFx, start, start + 3, start + 2);
                }
                continue;
            }
            float ty = y - c * h, tz = z + s * h;
            if (actor->support == NX_SUPPORT_BASKET && Uploaded(&sNet))
            {
                /* Stand inside the opening instead of leaning through the back. */
                ty = y - fminf(c * h, 11);
                tz = z + sqrtf(h * h - (y - ty) * (y - ty));
            }
            if (upperGrass)
            {
                // A camera-facing quad would lean through the rear wall.
                // Both rows lean together, keeping the rear row (40)
                // two pixels clear of the lip at board row 32.
                float lean = fminf(c * h, 6);
                ty = y - lean;
                tz = z + sqrtf(h * h - lean * lean);
            }
            {
                /* On the ground its feet are seen on: a sprite standing on
                 * the relief by its middle (Makuhita over the lane's wall)
                 * hangs in the air past the wall, and its shadow fell far
                 * from its feet. Down the camera's line of sight from its
                 * feet to the first relief it meets. */
                float g = z, gy = y;
                if (RubyActor(actor) && actor->support == NX_SUPPORT_RELIEF && actor->planeFoot <= 0 && c > 0.1f)
                {
                    float fx = actor->x + (cell->minX + cell->maxX) * .5f;
                    for (float zz = z; zz > 0; zz -= .5f)
                    {
                        float yy = y - (z - zz) * s / c, ry = yy - state->shakeY;
#ifdef RUBY_MODEL_LANE_PROJECTION
                        ry -= zz * RUBY_MODEL_LANE_PROJECTION; /* the relief map's rows */
#endif
                        g = zz, gy = yy;
                        if (ReliefAt((int)fx, (int)ry) + .5f >= zz)
                            break;
                    }
                }
                /* Up the board a little: the sprites' boxes run a few
                 * empty rows past their feet, and their shadows started
                 * that far from them. */
                if (!upperGrass)
                    gy -= 6;
                if (RubyActor(actor) && actor->support == NX_SUPPORT_RELIEF)
                    gy -= 12; /* raised by the relief, further still (Chikorita, Makuhita) */
                unsigned a0 = Vert(&sShadowCards, x0, gy, g + h, u0, v0, 0, 1, 0);
                unsigned a1 = Vert(&sShadowCards, x1, gy, g + h, u1, v0, 0, 1, 0);
                unsigned a2 = Vert(&sShadowCards, x1, gy, g, u1, v1, 0, 1, 0);
                unsigned a3 = Vert(&sShadowCards, x0, gy, g, u0, v1, 0, 1, 0);
                Tri(&sShadowCards, a0, a1, a2);
                Tri(&sShadowCards, a0, a2, a3);
            }
            mesh = front ? &sFront : &sBillboards;
            i0 = Vert(mesh, x0, ty, tz, u0, v0, 0, s, c);
            i1 = Vert(mesh, x1, ty, tz, u1, v0, 0, s, c);
            i2 = Vert(mesh, x1, y, z, u1, v1, 0, s, c);
            i3 = Vert(mesh, x0, y, z, u0, v1, 0, s, c);
        }
        Tri(mesh, i0, i1, i2);
        Tri(mesh, i0, i2, i3);
    }
    Upload(&sMonFx, true);
    Upload(&sBillboards, true);
    Upload(&sDecals, true);
    Upload(&sFront, true);
    Upload(&sShadowCards, true);
}

/* ── Drawing ────────────────────────────────────────────────────────────── */

static void Bind(unsigned unit, NxGfxTexture *texture)
{
    if (unit == 0)
        sTex0Opaque = texture != NULL && texture == sWhite;
    NxGfx_BindTexture(unit, texture);
}

/* Texture units of the table's program. */
enum
{
    UNIT_TEX0,
    UNIT_TEX1,
    UNIT_SHAPE,
    UNIT_SHADOW,
    UNIT_GLOW,
    UNIT_AO,
    UNIT_FLOOR_LIVE,
    UNIT_FLOOR_ART,
    UNIT_LAMP_BASE,
    UNIT_LIGHTS_REF,
    UNIT_LIGHTS_ART,
    UNIT_LIGHTS_LIT,
};

static void Textured(NxGfxTexture *texture)
{
    sU.mode = 0;
    Bind(UNIT_TEX0, ArtOf(FrameArt(texture)));
    sTex0Opaque = texture != NULL && (texture == sWhite || texture == sModelTopTex || texture == sModelRampTex);
}

/* The playfield's combiner (and the model's raised lights): the game's live
 * layer on unit 0, the table texture on unit 1. */
static void FloorTextured(void)
{
    sU.mode = 1;
    sU.live = sData->liveArt;
    Bind(UNIT_TEX0, FloorLive());
    Bind(UNIT_TEX1, ArtOf(sFloorTex));
}

static void SetLight(bool lit)
{
    float l[3];

    LightDirection(l);
    Vec3(sU.lightDir, l[0], l[1], l[2]);
    sU.lit = lit;
    if (lit)
    {
        Vec3(sU.lightColour, 0.45f, 0.45f, 0.45f);
        Vec3(sU.ambient, 0.62f, 0.62f, 0.66f);
    }
    else
    {
        Vec3(sU.lightColour, 0, 0, 0);
        Vec3(sU.ambient, 1, 1, 1);
    }
}

static Mat4 FlipperModel(const NxTableState *state, unsigned side)
{
    /* Mirror at half-pixel 95, as in the collision map.
     * The original sprite overlaps the rail at its pivot. Let the
     * moving face clear the top of the guide on either type of board. */
    float height = sTable <= 1 ? (HasMachine() ? 8.5f : sData->wallHeight + 1) : FLIPPER_HEIGHT;
    Mat4 model = Scaling(side ? -1 : 1, 1, height / FLIPPER_HEIGHT);
    model.m[12] = state->flipperOriginX[side] + state->shakeX + (side ? 47.5f : 0);
    model.m[13] = state->flipperOriginY + state->shakeY;
    return model;
}

static const Mesh *FlipperMesh(const NxTableState *state, unsigned side)
{
    return &sFlipper[state->flipper[side] > 10 ? 10 : state->flipper[side]];
}

// Reuse the actors' expanded silhouette before the opaque surfaces.
// Depth test against the board, but let the real geometry own the depth.
static void BoardOutline(const Mesh *mesh, float width)
{
    if (!sU.eye[3] || !Uploaded(mesh))
        return;
    TableUniforms saved = sU;
    NxGfxState state = sState;
    bool opaque = sTex0Opaque;
    UseProgram(NXG_PROG_POKEMON);
    sU.mode = 1;
    sState.depth = NXG_DEPTH_TEST_ONLY;
    Material(1, 1, 1, width);
    DrawMesh(mesh);
    UseProgram(NXG_PROG_TABLE);
    sTex0Opaque = opaque;
    sState = state;
    sU = saved;
}

static void DrawFlipper(const NxTableState *state, unsigned side)
{
    Mat4 model = FlipperModel(state, side);
    Model(&model);
    BoardOutline(FlipperMesh(state, side), .46f);
    DrawMesh(FlipperMesh(state, side));
}

static void DrawLauncher(const NxTableState *state)
{
    float x = 242 + state->shakeX, y = (HasMachine() ? 509 : 498) + state->shakeY;
    float z = HasMachine() ? -20 : 2;
    Mat4 m = Translation(x, y, z);
    Material(1, 1, 1, 1);
    sU.specular = .45f;
    if (!HasMachine())
    {
        Model(&m);
        DrawMesh(&sSocket);
    }
    m.m[13] += 33 * state->pull;
    Model(&m);
    DrawMesh(&sPlunger);
    if (state->grip > 0)
    {
        /* First reach above the knob with the hand open, then wrap
         * around it. The bridge advances grip in sixteenths. */
        float reach = fmaxf(0, 1 - state->grip * 1.6f);
        unsigned pose = (unsigned)fmaxf(0, state->grip * 16 - 10);
        m.m[12] += 42 * reach;
        float open = 1 - (float)pose / GRIP_STEPS;
        m.m[13] += 5 + 19 * open * open + (46 + 72 * reach) * reach;
        m.m[14] += 9 + 11 * open + 19 * reach;
        Mat4 wrist = RotationZ(-.22f - .35f * reach);
        m = Multiply(&m, &wrist);
        Model(&m);
        sU.specular = .08f;
        DrawMesh(&sHand);
        DrawMesh(&sFingers[pose]);
    }
    sU.specular = 0;
}

#ifdef SAPPHIRE_MODEL_MACHINE
/* Each elevated collision page has its own centreline at the crossing.
 * Project onto the nearest segment before applying the camera offset. */
static float SapphireHeight(float x, float y, unsigned layer)
{
    unsigned first = 0, end = SAPPHIRE_UPPER_START;
    if (layer < 2)
    {
        if (x < 232 || y >= 255)
            return 0;
        first = SAPPHIRE_LAUNCH_START;
        end = sizeof(kSapphireRails) / sizeof(kSapphireRails[0]);
    }
    else if (layer == 3)
    {
        first = SAPPHIRE_UPPER_START;
        end = SAPPHIRE_LAUNCH_START;
    }
    float best = 1e9f, z = 0;
    for (unsigned i = first; i < end; i++)
    {
        const float *a = kSapphireRails[i][0], *b = kSapphireRails[i][1];
        float dx = b[0] - a[0], dy = b[1] - a[1];
        float u = ((x - a[0]) * dx + (y - a[1]) * dy) / (dx * dx + dy * dy);
        u = fminf(1, fmaxf(0, u));
        float ex = x - a[0] - u * dx, ey = y - a[1] - u * dy;
        float d = ex * ex + ey * ey;
        if (d < best)
        {
            best = d;
            z = a[2] + u * (b[2] - a[2]);
        }
    }
    return z;
}
#endif

/* The ice height map is quantised at pixel centres. A tent filter over
 * the contact patch keeps the sphere off the steps between samples. */
static float IceHeight(float x, float y)
{
    int ix = (int)floorf(x - .5f), iy = (int)floorf(y - .5f);
    float h = 0;
    for (int j = iy - 2; j <= iy + 3; j++)
    {
        float row = 0;
        for (int i = ix - 2; i <= ix + 3; i++)
            row += (3 - fabsf(x - (i + .5f))) * ReliefAt(i, j);
        h += (3 - fabsf(y - (j + .5f))) * row;
    }
    return h / 81; /* Each axis sums to 1 + 2 + 3 + 2 + 1. */
}

/* Where the ball's centre is drawn, and the height of what it rolls on. */
static bool BallPosition(const NxTableState *state, float p[3], float *base)
{
    const NxTableBall *ball = &state->ball;

    /* On the ramp layers the ball rolls on the ramp's surface. */
    *base = ball->layer >= 2 ? NxTable_RampHeightAt(ball->x, ball->y) : ball->z;
    p[0] = ball->x + state->shakeX;
    p[1] = ball->y + state->shakeY;
#ifdef RUBY_MODEL_LANE_PROJECTION
    if (sTable == 0 && sTableModel != NULL && ball->layer >= 2)
        p[1] += *base * RUBY_MODEL_LANE_PROJECTION;
#endif
#ifdef SAPPHIRE_MODEL_MACHINE
    if (sTable == 1 && sTableModel)
    {
        *base = SapphireHeight(ball->x, ball->y, ball->layer);
        p[1] += *base * SAPPHIRE_MODEL_LANE_PROJECTION;
        *base += ball->z; /* in Latias' hands */
    }
#endif
    if (sTable == 7 && sTableModel)
        *base = IceHeight(ball->x, ball->y) + ball->z;
    p[2] = *base + BALL_RADIUS * ball->scale;
    // The open-ball tiles sit at the head of the upright beam. Lift
    // both halves together, keeping the contact shadow on the floor.
    p[0] += 4 * ball->opening;
    p[2] += 20 * ball->opening;
    return !ball->hidden;
}

// Integrate once per frame in board space, before both shadow and colour passes.
// Camera shake and the projected ramp offset are not ball travel.
static Mat4 sBallRotation;

static void UpdateBallRotation(const NxTableBall *ball, bool entered)
{
    static float x, y, z, w, lastX, lastY;
    static bool tracking;
    float dx = ball->x - lastX, dy = ball->y - lastY;
    float distance = hypotf(dx, dy);
    if (entered || !tracking || ball->scriptedSpin || ball->hidden || ball->scale <= 0 || distance > 30)
    {
        // Start with the latch facing the player. Keep scripted spins during capture.
        float tilt = -.375f * CAMERA_PITCH, spin = .5f * ball->spin;
        x = sinf(tilt) * cosf(spin);
        y = -sinf(tilt) * sinf(spin);
        z = cosf(tilt) * sinf(spin);
        w = cosf(tilt) * cosf(spin);
    }
    else if (distance > 0)
    {
        // Premultiply by the rotation around (-dy, dx, 0), with arc length r * angle.
        float halfAngle = distance / (2 * BALL_RADIUS * ball->scale);
        float k = sinf(halfAngle) / distance, a = -dy * k, b = dx * k, c = cosf(halfAngle);
        float nx = c*x + a*w + b*z, ny = c*y + b*w - a*z;
        float nz = c*z + a*y - b*x, nw = c*w - a*x - b*y;
        float inv = 1 / sqrtf(nx*nx + ny*ny + nz*nz + nw*nw);
        x = nx * inv;
        y = ny * inv;
        z = nz * inv;
        w = nw * inv;
    }
    tracking = !ball->hidden && ball->scale > 0;
    lastX = ball->x;
    lastY = ball->y;
    sBallRotation = (Mat4){{
        1 - 2*(y*y + z*z), 2*(x*y + w*z), 2*(x*z - w*y), 0,
        2*(x*y - w*z), 1 - 2*(x*x + z*z), 2*(y*z + w*x), 0,
        2*(x*z + w*y), 2*(y*z - w*x), 1 - 2*(x*x + y*y), 0,
        0, 0, 0, 1
    }};
}

static Mat4 BallModel(const float p[3], float scale)
{
    Mat4 t = Translation(p[0], p[1], p[2]), m, model = sBallRotation;
    model = Multiply(&t, &model);
    m = Scaling(scale, scale, scale);
    return Multiply(&model, &m);
}

/* The ball's last positions, for its trail. */
#define TRAIL_LENGTH 6
#define TRAIL_HISTORY 10
static float sTrail[TRAIL_HISTORY][3];
static unsigned sTrailCount;

static void RecordTrail(const NxTableState *state)
{
    float p[3], base;

    if (!gNxSettings.trail || !BallPosition(state, p, &base))
    {
        sTrailCount = 0;
        return;
    }
    memmove(sTrail[1], sTrail[0], sizeof(sTrail) - sizeof(sTrail[0]));
    memcpy(sTrail[0], p, sizeof(p));
    if (sTrailCount < TRAIL_HISTORY)
        sTrailCount++;
}

/* A single tapered strip following the actual path. Stop at discontinuities
 * (e.g. entering a hole) instead of drawing a line across the playfield. */
static Mesh sRibbon;

static void DrawRibbon(float scale)
{
    unsigned count = 1;
    float strength = 0;
    for (; count < sTrailCount; count++)
    {
        const float *a = sTrail[count - 1], *b = sTrail[count];
        float speed = hypotf(b[0] - a[0], b[1] - a[1]);
        if (speed < 2.0f || speed > 30 || fabsf(b[2] - a[2]) > 15)
            break;
        if (count == 1)
            strength = fminf(1, (speed - 2.0f) / 3);
    }
    if (count < 2)
        return;

    sRibbon.vertexCount = sRibbon.indexCount = 0;
    for (unsigned i = 0; i < count; i++)
    {
        const float *p = sTrail[i], *a = sTrail[i ? i - 1 : i], *b = sTrail[i + 1 < count ? i + 1 : i];
        float dx = b[0] - a[0], dy = b[1] - a[1];
        float age = i / (float)(count - 1);
        float width = BALL_RADIUS * scale * (1.05f - age) / fmaxf(1, hypotf(dx, dy));
        for (int side = -1; side <= 1; side += 2)
            Vert(&sRibbon, p[0] - dy * side * width, p[1] + dx * side * width, p[2], side, age, 0, 0, 1);
        if (i)
        {
            unsigned k = 2 * i;
            Tri(&sRibbon, k - 2, k - 1, k);
            Tri(&sRibbon, k, k - 1, k + 1);
        }
    }
    Upload(&sRibbon, true);
    Mat4 model = Identity();
    Model(&model);
    Material(1, 1, 1, strength);
    UseProgram(NXG_PROG_TRAIL);
    DrawMesh(&sRibbon);
    UseProgram(NXG_PROG_TABLE);
}

static void DrawBallParts(const Mat4 *ball, float opening, bool shadow)
{
    for (int i = 0; i < (opening > 0 ? 2 : 1); i++)
    {
        const Mesh *mesh = &sBall;
        Mat4 model = *ball;
        if (opening > 0)
        {
            mesh = i ? &sCup : &sLid;
            // Pivot just inside the rolled lips so the recessed edges
            // meet at the back even when the beam is fully extended.
            float pivot = BALL_RADIUS * .80f;
            float a = opening * (i ? -.86f : .30f);
            Mat4 hinge = Identity();
            hinge.m[5] = hinge.m[10] = cosf(a);
            hinge.m[6] = sinf(a);
            hinge.m[9] = -sinf(a);
            hinge.m[13] = -pivot * sinf(a);
            hinge.m[14] = pivot * (cosf(a) - 1);
            model = Multiply(ball, &hinge);
        }
        if (shadow)
        {
            Mat4 mvp = Multiply(&sLightViewProjection, &model);
            memcpy(sDepthU.mvp, mvp.m, sizeof(sDepthU.mvp));
        }
        else
        {
            Model(&model);
            BoardOutline(mesh, .42f);
        }
        DrawMesh(mesh);
    }
}

static void DrawBall(const NxTableState *state)
{
    float p[3], base;
    Mat4 model, t, m;

    if (!BallPosition(state, p, &base))
        return;
    /* Its shadow on what it rolls on, away from the light, drawn without
     * writing depth: soft at the edge, lighter where the shadow map has
     * one too. */
    float over = p[2] - base, scale = state->ball.scale;
    t = Translation(p[0] + 0.6f * over, p[1] + 0.75f * over, base + 0.4f);
    m = Scaling(scale * 0.9f, scale * 0.9f, 1);
    model = Multiply(&t, &m);
    Model(&model);
    Material(0, 0, 0, NxSettings_Shadows() ? 0.3f : 0.45f);
    sU.alphaRef = 0;
    sState.depth = NXG_DEPTH_TEST_ONLY;
    DrawMesh(&sShadow);
    if (sTable == 0 && gNxSettings.trail && sTrailCount >= 2)
    {
        sState.blend = NXG_BLEND_ADD_ALPHA;
        DrawRibbon(scale);
        sState.blend = NXG_BLEND_ALPHA;
    }
    sState.depth = NXG_DEPTH_LEQUAL;
    sU.alphaRef = 0.25f;

    model = BallModel(p, scale);
    sU.specular = 0.8f;
    sU.mode = 3;
    sU.reflect = gNxSettings.reflections;
    Material(1, 1, 1, 1);
    sU.emission = state->ball.upgrade;
    DrawBallParts(&model, state->ball.opening, false);
    sU.emission = 0;
    sU.specular = 0;
    sU.mode = 0;
}

/* Fading copies of the ball where it was, when it moves fast. */
static void DrawTrail(const NxTableState *state)
{
    /* Ruby draws its ribbon over the contact shadow in DrawBall. */
    if (sTable == 0 || !gNxSettings.trail || sTrailCount < 2)
        return;
    sState.depth = NXG_DEPTH_TEST_ONLY;
    sState.blend = NXG_BLEND_ADD_ALPHA;
    Textured(sWhite);
    SetLight(false);
    for (unsigned i = 1; i < sTrailCount && i < TRAIL_LENGTH; i++)
    {
        float dx = sTrail[i][0] - sTrail[i - 1][0], dy = sTrail[i][1] - sTrail[i - 1][1],
              dz = sTrail[i][2] - sTrail[i - 1][2];
        float speed = sqrtf(dx * dx + dy * dy + dz * dz);
        if (speed < 2.5f)
            break;
        float a = fminf(1, (speed - 2.5f) / 6) * 0.22f * (1 - i / (float)TRAIL_LENGTH);
        Mat4 model = BallModel(sTrail[i], state->ball.scale * (1 - 0.08f * i));
        Model(&model);
        Material(1.0f, 0.85f, 0.7f, a);
        DrawMesh(&sTrailBall);
    }
    SetLight(true);
    sState.blend = NXG_BLEND_ALPHA;
    sState.depth = NXG_DEPTH_LEQUAL;
}

static float sTime;

/* The floor the machine stands on (the model's feet), or under the table. */
static float FloorZ(void)
{
    return HasMachine() ? -280.0f : -120.0f;
}

/* The machine's score display: the dark window on the apron below the
 * backbox (machine.py's apron INK window), x 40..216, y -16..14, on the
 * apron's slope z = 68 - 0.43 y. */
#define DISPLAY_X0 40.0f
#define DISPLAY_X1 216.0f
#define DISPLAY_Y0 -16.0f
#define DISPLAY_Y1 14.0f
#define DISPLAY_Z(y) (68.3f - 0.43f * (y))

static Mesh sDisplay;

static bool BuildDisplay(void)
{
    float nz = 1 / sqrtf(1 + 0.43f * 0.43f), ny = 0.43f * nz;

    if (!MeshAlloc(&sDisplay, 4, 6))
        return false;
    unsigned a = Vert(&sDisplay, DISPLAY_X0, DISPLAY_Y0, DISPLAY_Z(DISPLAY_Y0), 0, 1, 0, ny, nz);
    unsigned b = Vert(&sDisplay, DISPLAY_X1, DISPLAY_Y0, DISPLAY_Z(DISPLAY_Y0), 1, 1, 0, ny, nz);
    unsigned c = Vert(&sDisplay, DISPLAY_X1, DISPLAY_Y1, DISPLAY_Z(DISPLAY_Y1), 1, 0, 0, ny, nz);
    unsigned d = Vert(&sDisplay, DISPLAY_X0, DISPLAY_Y1, DISPLAY_Z(DISPLAY_Y1), 0, 0, 0, ny, nz);
    Tri(&sDisplay, a, b, c);
    Tri(&sDisplay, a, c, d);
    Upload(&sDisplay, false);
    return true;
}

static bool DisplayShown(void)
{
    return gNxSettings.backbox && HasMachine();
}

/* Whether the whole display is on the screen (then the HUD is not drawn
 * in the corners). */
static bool DisplayOnScreen(void)
{
    const float corners[4][3] = {{DISPLAY_X0, DISPLAY_Y0, DISPLAY_Z(DISPLAY_Y0)},
                                 {DISPLAY_X1, DISPLAY_Y0, DISPLAY_Z(DISPLAY_Y0)},
                                 {DISPLAY_X1, DISPLAY_Y1, DISPLAY_Z(DISPLAY_Y1)},
                                 {DISPLAY_X0, DISPLAY_Y1, DISPLAY_Z(DISPLAY_Y1)}};

    if (!DisplayShown())
        return false;
    for (int i = 0; i < 4; i++)
    {
        float q[4];
        Transform(&sViewProjection, corners[i], q);
        if (q[3] <= 0 || fabsf(q[0] / q[3]) > 0.98f || fabsf(q[1] / q[3]) > 0.98f)
            return false;
    }
    return true;
}

static void DrawDisplay(const NxTableState *state)
{
    Mat4 model = Translation(state->shakeX, state->shakeY, 0.3f);
    TableUniforms saved = sU;
    NxGfxState savedState = sState;

    if (!DisplayShown())
        return;
    Mat4 mvp = Multiply(&sViewProjection, &model);
    UseProgram(NXG_PROG_DISPLAY);
    memcpy(sU.mvp, mvp.m, sizeof(sU.mvp));
    memcpy(sU.model, model.m, sizeof(sU.model));
    /* The HUD's two halves (120 x 16 each) stacked: 120 x 32 in a 176 x 30
     * window. */
    sU.display[0] = (30.0f * 120 / 32) / (DISPLAY_X1 - DISPLAY_X0);
    Bind(UNIT_TEX0, sOverlayHudTex);
    sState.depthSlope = -1, sState.depthBias = -4;
    DrawMesh(&sDisplay);
    sU = saved;
    sState = savedState;
    UseProgram(NXG_PROG_TABLE);
}

/* The glass over the playfield: the room reflected, added over the scene. */
static Mesh sGlass;

static bool BuildGlass(float z, float y0, float y1)
{
    MeshFree(&sGlass);
    if (!MeshAlloc(&sGlass, 4, 6))
        return false;
    unsigned a = Vert(&sGlass, 0, y0, z, 0, 1, 0, 0, 1), b = Vert(&sGlass, BOARD_WIDTH, y0, z, 1, 1, 0, 0, 1);
    unsigned c = Vert(&sGlass, BOARD_WIDTH, y1, z, 1, 0, 0, 0, 1), d = Vert(&sGlass, 0, y1, z, 0, 0, 0, 0, 1);
    Tri(&sGlass, a, b, c);
    Tri(&sGlass, a, c, d);
    Upload(&sGlass, false);
    return true;
}

/* ── Pictures kept between frames ───────────────────────────────────────── */

/* Procedural backgrounds and glass reflections change slowly. Refresh
 * one band per frame, at half resolution on the Switch (at the scene's on
 * a PC). Static rooms keep their fine detail at scene resolution and need
 * no updates until the view changes. In low memory mode both passes draw
 * straight into the scene. */
#ifdef __SWITCH__
#define CACHE_FULL_SIZE false
#else
#define CACHE_FULL_SIZE true
#endif
#define CACHE_BANDS 4
#define CACHE_KEY 26
typedef struct
{
    NxGfxTexture *texture;
    int width, height;             /* full size for static rooms, half otherwise */
    int sceneWidth, sceneHeight;
    bool mipmapped;
    float key[CACHE_KEY];
    unsigned band;
} ScreenCache;
static ScreenCache sEnvCache, sGlassCache;

static bool KeepPictures(void)
{
    return !gNxLowMemory;
}

static void MachineFootprint(float footprint[4])
{
    static const float kFootprintMachine[4] = {-60, -100, 316, 530};
    float table[4] = {-16, -16, BOARD_WIDTH + 16, sData->length + 24};

    memcpy(footprint, HasMachine() ? kFootprintMachine : table, sizeof(table));
    if (HasMachine() && BonusCabinet())
        footprint[3] = BonusLength() + 34;
}

/* What the kept pictures depend on, besides the time. */
static void CacheKey(float key[CACHE_KEY])
{
    memcpy(key, sViewProjection.m, 16 * sizeof(float));
    memcpy(key + 16, sEye, 3 * sizeof(float));
    key[19] = (float)gNxSettings.background;
    key[20] = (float)sTable;
    key[21] = FloorZ();
    MachineFootprint(key + 22);
}

/* Binds the picture as the target, the scissor on the part to redraw. */
static bool CacheBegin(ScreenCache *cache, int sceneWidth, int sceneHeight, const float key[CACHE_KEY])
{
    bool room = cache == &sEnvCache && NxEnv_Static();
    bool blur = room && gNxSettings.roomBlur != NX_BLUR_OFF;
    int width = room || CACHE_FULL_SIZE ? sceneWidth : (sceneWidth + 1) / 2;
    int height = room || CACHE_FULL_SIZE ? sceneHeight : (sceneHeight + 1) / 2;
    bool whole = false;

    if (cache->texture == NULL || cache->width != width || cache->height != height || cache->mipmapped != blur)
    {
        DeleteTexture(&cache->texture);
        cache->mipmapped = blur;
        cache->texture = blur ? RenderTexture(width, height, NXG_RGBA8, 5)
                              : NxGfx_CreateTexture(width, height, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR,
                                                    NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
        cache->width = width, cache->height = height;
        whole = true;
    }
    if (cache->sceneWidth != sceneWidth || cache->sceneHeight != sceneHeight)
    {
        cache->sceneWidth = sceneWidth, cache->sceneHeight = sceneHeight;
        whole = true;
    }
    if (memcmp(cache->key, key, sizeof(cache->key)) != 0)
    {
        memcpy(cache->key, key, sizeof(cache->key));
        whole = true;
    }
    if (!whole && room)
        return false;
    NxGfx_SetTarget(cache->texture, NULL);
    if (whole)
        NxGfx_Scissor(true, 0, 0, width, height);
    else
    {
        int y0 = (int)(cache->band * height / CACHE_BANDS), y1 = (int)((cache->band + 1) * height / CACHE_BANDS);
        NxGfx_Scissor(true, 0, y0, width, y1 - y0);
        cache->band = (cache->band + 1) % CACHE_BANDS;
    }
    return true;
}

static void CacheEnd(void)
{
    NxGfx_Scissor(false, 0, 0, 0, 0);
}

/* The glass's own program, on the current target: shakeX/Y move it. */
static void DrawGlassReflection(float shakeX, float shakeY)
{
    Mat4 model = Translation(shakeX, shakeY, 0);
    float footprint[4];
    Mat4 mvp = Multiply(&sViewProjection, &model);
    TableUniforms saved = sU;

    MachineFootprint(footprint);
    UseProgram(NXG_PROG_GLASS);
    memcpy(sU.mvp, mvp.m, sizeof(sU.mvp));
    memcpy(sU.model, model.m, sizeof(sU.model));
    Vec3(sU.eye, sEye[0], sEye[1], sEye[2]);
    sU.shake[0] = shakeX, sU.shake[1] = shakeY;
    sU.env = NxEnv_Uniforms(FloorZ(), footprint, sTime);
    DrawMesh(&sGlass);
    sU = saved;
}

static void DrawEnvironment(void)
{
    Mat4 inverse = NxEnv_Static() ? Identity() : Inverse(&sViewProjection);
    float footprint[4];

    MachineFootprint(footprint);
    NxEnv_Draw(sViewProjection.m, inverse.m, sEye, FloorZ(), footprint, sTime);
}

/* The rooms' edge blur: the strongest level, in mip levels of the kept
 * picture (room_focus.frag). */
static float RoomBlurLod(int sceneHeight)
{
    return (gNxSettings.roomBlur == NX_BLUR_STRONG ? 3.4f : 2.45f) + log2f(sceneHeight / 720.0f);
}

#ifndef __SWITCH__
/* PC: two Gaussian-blurred copies of a static room at a quarter size, half
 * and all of the edge blur, made when the room is redrawn (the view moved);
 * room_focus.frag blends the sharp picture into them. */
static NxGfxTexture *sRoomBlur[3]; /* half, whole, scratch */
static float sRoomBlurMade = -1;

/* src blurred into dst (both through tmp) by a Gaussian of sigma dst
 * texels: 9-tap passes no wider than 2 texels each, so no ghosts. */
static void GaussianInto(NxGfxTexture *src, NxGfxTexture *dst, NxGfxTexture *tmp, float sigma, float srcScale)
{
    int passes = (int)ceilf(sigma * sigma / (3.26f * 3.26f));
    float r = sigma / (1.63f * sqrtf((float)(passes < 1 ? 1 : passes)));

    NxGfx_SetProgram(NXG_PROG_BLUR);
    for (int i = 0; i < (passes < 1 ? 1 : passes); i++)
    {
        float h[4] = {r * (i == 0 ? srcScale : 1), 0, 0, 0}, v[4] = {0, r, 0, 0};
        NxGfx_SetUniforms(h, sizeof(h));
        NxGfx_BindTexture(0, i == 0 ? src : dst);
        Pass(tmp, 0);
        NxGfx_SetUniforms(v, sizeof(v));
        NxGfx_BindTexture(0, tmp);
        Pass(dst, 0);
    }
}

static void MakeRoomBlur(int width, int height, float lod, bool redrawn)
{
    int w = (width + 3) / 4, h = (height + 3) / 4;

    if (sRoomBlur[0] == NULL || NxGfx_TextureWidth(sRoomBlur[0]) != w || NxGfx_TextureHeight(sRoomBlur[0]) != h)
    {
        for (int i = 0; i < 3; i++)
        {
            DeleteTexture(&sRoomBlur[i]);
            sRoomBlur[i] = RenderTexture(w, h, NXG_RGBA8, 1);
        }
        redrawn = true;
    }
    if (!redrawn && lod == sRoomBlurMade)
        return;
    if (sRoomBlur[0] == NULL || sRoomBlur[1] == NULL || sRoomBlur[2] == NULL)
        return;
    /* As soft as the mip level L it replaces looked: sigma about all of
     * 2^L pixels, in the copies' quarter-size texels (the first pass reads
     * the room's mip levels, so it does not alias). */
    float whole = exp2f(lod) / 4, half = whole * 0.5f;
    GaussianInto(sEnvCache.texture, sRoomBlur[0], sRoomBlur[2], half, 4);
    GaussianInto(sRoomBlur[0], sRoomBlur[1], sRoomBlur[2], sqrtf(whole * whole - half * half), 1);
    sRoomBlurMade = lod;
}
#endif

/* The kept pictures brought up to date, for a scene width x height. */
static void UpdateCaches(int width, int height)
{
    float key[CACHE_KEY];

    if (!KeepPictures())
        return;
    CacheKey(key);
    if (gNxSettings.background != NX_BG_BLACK)
    {
        bool redrawn = CacheBegin(&sEnvCache, width, height, key);
        if (redrawn)
        {
            DrawEnvironment();
            CacheEnd();
            if (sEnvCache.mipmapped)
                NxGfx_GenerateMipmaps(sEnvCache.texture);
        }
#ifndef __SWITCH__
        if (sEnvCache.mipmapped && sEnvCache.texture != NULL)
            MakeRoomBlur(sEnvCache.width, sEnvCache.height, RoomBlurLod(height), redrawn);
#endif
    }
    if (gNxSettings.glass && Uploaded(&sGlass) && CacheBegin(&sGlassCache, width, height, key))
    {
        NxGfx_ClearColour(0, 0, 0, 0);
        sState = kOpaque;
        DrawGlassReflection(0, 0);
        CacheEnd();
    }
}

static void DrawGlass(const NxTableState *state)
{
    if (!gNxSettings.glass || !Uploaded(&sGlass))
        return;
    sState.depth = NXG_DEPTH_TEST_ONLY;
    sState.blend = NXG_BLEND_ADD;
    if (KeepPictures() && sGlassCache.texture != NULL)
    {
        /* The kept reflection, where the glass is now (it stays put under a
         * shake: it is faint, and smooth). */
        Mat4 model = Translation(state->shakeX, state->shakeY, 0);
        Mat4 mvp = Multiply(&sViewProjection, &model);
        TableUniforms saved = sU;

        UseProgram(NXG_PROG_GLASS_COPY);
        memcpy(sU.mvp, mvp.m, sizeof(sU.mvp));
        memcpy(sU.model, model.m, sizeof(sU.model));
        sU.invScene[0] = 1.0f / sGlassCache.sceneWidth, sU.invScene[1] = 1.0f / sGlassCache.sceneHeight;
        Bind(UNIT_TEX0, sGlassCache.texture);
        DrawMesh(&sGlass);
        sU = saved;
    }
    else
        DrawGlassReflection(state->shakeX, state->shakeY);
    sState.blend = NXG_BLEND_ALPHA;
    sState.depth = NXG_DEPTH_LEQUAL;
    UseProgram(NXG_PROG_TABLE);
}

static Mat4 CanopyModel(const NxTableState *state)
{
    return Translation(state->shakeX + state->canopyX, state->shakeY, 0);
}

static void DrawNet(const NxTableState *state, bool depth)
{
    if (!Uploaded(&sNet))
        return;
    Mat4 m;
    if (sTable == 1)
    {
        if (state->netFrame == 255)
            return;
        m = BasketRock(state);
        m.m[12] += state->shakeX;
        m.m[13] += state->shakeY;
    }
    else
    {
        float stretch = state->netFrame == 1 ? 1.24f : state->netFrame == 2 ? .86f : 1;
        m = Scaling(1, 1, stretch);
        m.m[12] = state->shakeX;
        m.m[13] = state->shakeY;
        m.m[14] = 35 * (1 - stretch);
    }
    if (depth)
    {
        Mat4 mvp = Multiply(&sLightViewProjection, &m);
        memcpy(sDepthU.mvp, mvp.m, sizeof(sDepthU.mvp));
    }
    else
        Model(&m);
    DrawMesh(&sNet);
}

static void DrawBoulders(const NxTableState *state, bool depth)
{
    if (sTable != 5 || !sTableModel)
        return;
    for (int i = 0; i < 3; i++)
    {
        int stage = state->boulders[i].stage;
        if (stage < 0)
            continue;
        Mat4 m = RotationZ(i * 2.1f);
        m.m[10] = state->boulders[i].scale;
        m.m[12] = state->boulders[i].x + state->shakeX;
        m.m[13] = state->boulders[i].y + state->shakeY;
        m.m[14] = state->boulders[i].z;
        if (depth)
        {
            Mat4 mvp = Multiply(&sLightViewProjection, &m);
            memcpy(sDepthU.mvp, mvp.m, sizeof(sDepthU.mvp));
        }
        else
            Model(&m);
        DrawMesh(&sBoulders[stage]);
    }
}

/* The table's static parts (everything but the flippers, ball and sprites),
 * in the current program: used by the scene and the shadow map. */
static void DrawShadowCasters(const NxTableState *state)
{
    Mat4 model = Translation(state->shakeX, state->shakeY, 0), mvp;
    const Mesh *meshes[] = {&sFloorTops, &sCrystals, &sModelTops, &sModelSides, &sModelRampTops, &sModelLiveTops, &sWalls,
                            &sWallTops, &sCabinetTops, &sFaces, &sRamps, &sRampSides,
                            &sShopLeaves[0], &sShopLeaves[1]};

    mvp = Multiply(&sLightViewProjection, &model);
    memcpy(sDepthU.mvp, mvp.m, sizeof(sDepthU.mvp));
    memcpy(sDepthU.model, model.m, sizeof(sDepthU.model));
    sDepthU.alphaRef = 0;
    for (unsigned i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++)
    {
        if (SkyPillar() && state->towerShift && meshes[i] == &sModelLiveTops)
        {
            Mat4 tower = Translation(state->shakeX, state->shakeY + state->towerShift, 0);
            Mat4 shifted = Multiply(&sLightViewProjection, &tower);
            memcpy(sDepthU.mvp, shifted.m, sizeof(sDepthU.mvp));
            DrawMesh(meshes[i]);
            memcpy(sDepthU.mvp, mvp.m, sizeof(sDepthU.mvp));
        }
        else
            DrawMesh(meshes[i]);
    }
    for (unsigned side = 0; side < 2 && !(SkyPillar() && state->towerShift); side++)
    {
        Mat4 m = FlipperModel(state, side);
        mvp = Multiply(&sLightViewProjection, &m);
        memcpy(sDepthU.mvp, mvp.m, sizeof(sDepthU.mvp));
        DrawMesh(FlipperMesh(state, side));
    }
    if (Uploaded(&sCanopy))
    {
        Mat4 canopy = CanopyModel(state);
        mvp = Multiply(&sLightViewProjection, &canopy);
        memcpy(sDepthU.mvp, mvp.m, sizeof(sDepthU.mvp));
        DrawMesh(&sCanopy);
    }
    DrawNet(state, true);
    DrawBoulders(state, true);
    float p[3], base;
    if (BallPosition(state, p, &base))
    {
        Mat4 m = BallModel(p, state->ball.scale);
        DrawBallParts(&m, state->ball.opening, true);
    }
    /* The standing sprites, cut out by their alpha, upright at their feet. */
    sDepthU.alphaRef = 0;
    for (unsigned i = 0; i < sMonCount; i++)
    {
        if (sMons[i].pose >= MON_MESH_COUNT && sMons[i].fade < .5f)
            continue;
        mvp = Multiply(&sLightViewProjection, &sMons[i].model);
        memcpy(sDepthU.mvp, mvp.m, sizeof(sDepthU.mvp));
        DrawMesh(MonMesh(i));
    }
    memcpy(sDepthU.mvp, sLightViewProjection.m, sizeof(sDepthU.mvp));
    sDepthU.alphaRef = 0.25f;
    Bind(0, sAtlasTex);
    DrawMesh(&sShadowCards);
}

static void DrawShadowMap(const NxTableState *state, int size)
{
    if (sShadowTex == NULL || sShadowSize != size)
    {
        DeleteTexture(&sShadowTex);
        sShadowSize = size;
        sShadowTex = NxGfx_CreateTexture(size, size, NXG_DEPTH24, 1, 0, NXG_SAMPLE_SHADOW,
                                         NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
    }
    NxGfx_SetTarget(NULL, sShadowTex);
    NxGfx_ClearDepth(1);
    sState = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_LESS);
    sState.colourMask = 0;
    sState.depthSlope = 1.5f, sState.depthBias = 3;
    UseProgram(NXG_PROG_DEPTH);
    DrawShadowCasters(state);
}


/* The table's program's per-frame state: the effects' maps and switches. */
/* The floor's uniforms and maps for the lights (modes 10 and 11), or none. */
static void UseLights(bool on)
{
    on = on && sLightsOn && sLightsDrawn;
    sU.lightsBox[0] = kLightsBox[0];
    sU.lightsBox[1] = kLightsBox[1];
    sU.lightsBox[2] = on ? 1.0f / kLightsBox[2] : 0;
    sU.lightsBox[3] = 1.0f / kLightsBox[3];
    /* The floor's texture coordinates of a board point: its art's rows
     * from the top (seen: the other way the bands showed far pixels). */
    sU.lightsUv[0] = 1.0f / BOARD_WIDTH;
    sU.lightsUv[1] = 1.0f / sData->floorRows;
    sU.lightsUv[2] = 0;
    sU.lightsUv[3] = 0;
    if (!on)
        return;
    Bind(UNIT_LIGHTS_REF, sLightsRef);
    Bind(UNIT_LIGHTS_ART, sLightsArt);
    Bind(UNIT_LIGHTS_LIT, sLightsLit);
}

static void SetEffects(const NxTableState *state)
{
    float footprint[4];

    MachineFootprint(footprint);
    sU.art = NxSettings_Art() == NX_ART_SMOOTH ? 1 : NxSettings_Art() == NX_ART_HQ ? 2 : 0;
    sU.shadows = NxSettings_Shadows();
    sU.shadowTexel[0] = sU.shadowTexel[1] = 1.0f / (sShadowSize ? sShadowSize : 1);
    sU.glow = gNxSettings.lights && sData->liveArt ? 2.0f : 0;
    sU.emission = gNxSettings.lights && sData->liveArt ? 1.8f : 0;
    sU.board[0] = BOARD_WIDTH, sU.board[1] = (float)sData->floorRows;
    sU.ao = gNxSettings.occlusion && sAoReady && !(SkyPillar() && state->towerShift);
    sU.aoBox[0] = sAoBox[0], sU.aoBox[1] = sAoBox[1];
    sU.aoBox[2] = 1 / (sAoBox[2] - sAoBox[0]), sU.aoBox[3] = 1 / (sAoBox[3] - sAoBox[1]);
    sU.shake[0] = state->shakeX, sU.shake[1] = state->shakeY;
    sU.reflect = 0;
    sU.alphaRef = 0.25f;
    sU.env = NxEnv_Uniforms(FloorZ(), footprint, sTime);
    /* The impact lights on the two machines track the
     * existing four frames, fading as each rubber band settles. */
    float base;
    sU.rubyLight[0] = (sTable == 0 || HasMachine()) && gNxSettings.lights;
    sU.rubyLight[1] = state->sling[0] * .25f;
    sU.rubyLight[2] = state->sling[1] * .25f;
    sU.rubyLight[3] = gNxSettings.reflections;
    sU.contact[3] = BallPosition(state, sU.contact, &base) ? BALL_RADIUS * state->ball.scale : 0;
    /* Maps an effect turned off never made: something valid in their
     * place (the shaders do not sample them then). */
    Bind(UNIT_SHADOW, sShadowTex ? sShadowTex : sShadowDummy);
    Bind(UNIT_GLOW, sGlowTex[0] ? sGlowTex[0] : sWhite);
    Bind(UNIT_AO, sAoTex[0] ? sAoTex[0] : sWhite);
    Bind(UNIT_FLOOR_LIVE, sFloorLayerOn ? sFloorLayer : sLayerTex[0]);
    Bind(UNIT_FLOOR_ART, sFloorTex);
    Bind(UNIT_LAMP_BASE, sLampBase ? sLampBase : sWhite);
    Bind(UNIT_SHAPE, sShapeTex ? sShapeTex : sWhite);
    Bind(UNIT_TEX1, sWhite);
    Bind(UNIT_LIGHTS_REF, sWhite);
    Bind(UNIT_LIGHTS_ART, sWhite);
    Bind(UNIT_LIGHTS_LIT, sWhite);
}

static void DrawScene(const NxTableState *state)
{
    Mat4 model = Translation(state->shakeX, state->shakeY, 0);

    sDebugFloor = &sFloorTops;
    UseProgram(NXG_PROG_TABLE);
    SetLight(true);
    SetEffects(state);
    Vec3(sU.eye, sEye[0], sEye[1], sEye[2]);
    // Only Ruby replaces the shop geometry. Sapphire uses its atlas in mode 11.
    bool rubyFinish = sTable == 0 && sTableModel && gNxSettings.pokemon3d;
    sU.eye[3] = rubyFinish ? 2 : (sTable == 1 && sLightsOn ? 3 : gNxSettings.pokemon3d);
    bool fieldFinish = rubyFinish || (sTable == 1 && sLightsOn);
    sU.display[1] = (sTable == 1 ? sSapphireInserts : state->rubyInserts) | (sTrapOpening << 5);
    sU.display[2] = 4 + state->rubyTarget; /* guide_lights UV tag */
    sU.display[3] = state->rubyTargetTimer / 45.f;
    /* Borrow the ball reflection sampler for the playfield. */
    if (fieldFinish && sFieldInserts)
        Bind(UNIT_FLOOR_ART, sFieldInserts);
    sU.specular = 0;
    sU.cut = 0;
    sState = NXG_STATE(NXG_BLEND_ALPHA, NXG_DEPTH_LEQUAL);
    Model(&model);

    Material(1, 1, 1, 1);
    if (SkyPillar())
    {
        SetLight(false);
        Textured(sLayerTex[0]);
        Bind(UNIT_TEX1, sLayerTex[1]);
        sU.mode = 7;
        sU.emission = state->skyScroll;
        Material(1, 1, 1, (256 - state->towerShift) / 512.0f);
    }
    else if (sTable == 5 && sTableModel && gNxSettings.remastered)
    {
        Textured(sModelRampTex);
        sU.mode = 6;
        sU.emission = state->lavaLight[0];
    }
    else if (PoolBoard() && sTableModel)
        Textured(sLayerTex[0]);
    else
        FloorTextured();
    /* The floor has no cutout. Reuse its shape sampler for remastered detail. */
    if (sFloorDetails && gNxSettings.remastered)
    {
        Bind(UNIT_SHAPE, sFloorDetails);
        sU.mode = sTable == 0 ? 10 : 11;
        UseLights(true);
    }
    DrawMesh(&sFloorTops);
    UseLights(false);
    if (fieldFinish && sFieldInserts)
        Bind(UNIT_FLOOR_ART, sFloorTex);
    if (sFloorDetails && gNxSettings.remastered)
        Bind(UNIT_SHAPE, sShapeTex ? sShapeTex : sWhite);
    if (SkyPillar())
    {
        SetLight(true);
        Material(1, 1, 1, 1);
    }
    sU.emission = 0;
    if (sTableModel != NULL)
    {
        BoardOutline(&sModelSides, .38f);
        Textured(sModelTopTex);
        if (Uploaded(&sCanopy) && !gNxSettings.remastered)
            sU.mode = 9;
        DrawMesh(&sModelTops);
#ifdef RUBY_MODEL_MULTIPLIER
        if (sTable == 0)
        {
#ifdef RUBY_MULTIPLIER_X
            /* The live digits move with the exported sign, including shake. */
            Mat4 sign = Translation(state->shakeX + RUBY_MULTIPLIER_X, state->shakeY + RUBY_MULTIPLIER_Y,
                                    RUBY_MULTIPLIER_Z);
#ifdef RUBY_MULTIPLIER_YAW
            Mat4 pivot = Translation(158, 215, 0), origin = Translation(-158, -215, 0);
            Mat4 yaw = RotationZ(RUBY_MULTIPLIER_YAW);
            sign = Multiply(&sign, &pivot);
            sign = Multiply(&sign, &yaw);
            sign = Multiply(&sign, &origin);
#endif
            Model(&sign);
#endif
            DrawRubyMultiplier(state->bonusMultiplier);
            Model(&model);
        }
#endif
        Textured(sModelRampTex);
        if (sU.rubyLight[0])
            sU.mode = 5;
        /* Bonus cabinets use the spare ramp sheet for backlit artwork. */
        if (BonusCabinet())
            SetLight(false);
        DrawMesh(&sModelRampTops);
        if (Uploaded(&sCanopy))
        {
            Mat4 canopy = CanopyModel(state);
            Model(&canopy);
            DrawMesh(&sCanopy);
            Model(&model);
        }
        if (BonusCabinet())
            SetLight(true);
        Textured(sWhite);
        DrawMesh(&sModelSides);
#ifdef RUBY_MODEL_DOORLEFT
        if (sTable == 0)
        {
            /* The doors' leaves turn about the drum's inner track as the
             * GBA's door frames go. */
            const float *track = kRubyModelTrack;
            float angle = track[2] * fminf(state->shopDoorFrame, 3) / 3;
            for (unsigned i = 0; i < 2; ++i)
            {
                Mat4 a = Translation(track[0], track[1], 0), r = RotationZ(i == 0 ? angle : -angle),
                     b = Translation(-track[0], -track[1], 0);
                Mat4 leaf = Multiply(&model, &a);
                leaf = Multiply(&leaf, &r);
                leaf = Multiply(&leaf, &b);
                Model(&leaf);
                DrawMesh(&sShopLeaves[i]);
            }
            Model(&model);
        }
#endif
        /* Sapphire maps the live BG1 elevator onto the moving lights.
         * Ruby's raised indicators use the live BG3 playfield. */
        if (sTable == 1)
        {
            Textured(sLayerTex[0]); /* Pelipper's P animates on BG3. */
            DrawMesh(&sIndicator);
            Textured(sLayerTex[1]);
        }
        else if (sTable == 7)
            Textured(!gNxSettings.remastered ? sLayerTex[1] : sModelTopTex);
        else if (PoolBoard())
        {
            float light = state->crystalLight;
            Material(light, light, light, 1);
            sU.specular = light * .38f;
            Textured(sWhite);
            DrawMesh(&sCrystals);
            sU.specular = 0;
            Material(1, 1, 1, 1);
            // The original palette drives the intro. Keep the unmodified
            // layer for original backgrounds and fade in the painted shore otherwise.
            Textured(sLayerTex[1]);
            if (sTable == 5 && gNxSettings.remastered)
            {
                Textured(sModelTopTex);
                sU.mode = 6;
                sU.emission = state->lavaLight[1];
            }
            else if (sTable == 4 && state->shoreStep && gNxSettings.remastered)
            {
                if (state->shoreStep < 5)
                    DrawMesh(&sModelLiveTops);
                float t = state->shoreStep / 5.0f;
                Material(t, t, t, t);
                Textured(sModelTopTex);
            }
        }
        else if (SkyPillar())
        {
            Mat4 tower = Translation(state->shakeX, state->shakeY + state->towerShift, 0);
            Model(&tower);
            Textured(!gNxSettings.remastered ? sModelRampTex : sModelTopTex);
            sU.mode = 8;
        }
        else if (sTable == 2)
            Textured(sLayerTex[0]); /* Dusclops: live moonlight palettes on the relief. */
        else if (sTable == 3)
        {
            // The clouds repeat every 128 pixels. Keep the whole pool
            // inside a single repeat pair so the UVs never cross a seam.
            float shift = ((state->cloudScroll + 64) & 127) - 64;
            for (unsigned i = 0; i < sModelLiveTops.vertexCount; ++i)
            {
                Vertex *v = &sModelLiveTops.vertices[i];
                v->u = (v->x + shift) / 256;
            }
            Upload(&sModelLiveTops, true);
            Textured(sLayerTex[0]);
        }
        else
        {
            sU.emission = gNxSettings.lights && sData->liveArt ? 1.8f : 0;
            FloorTextured();
        }
        DrawMesh(&sModelLiveTops);
        if (SkyPillar())
            Model(&model);
        Material(1, 1, 1, 1);
        sU.emission = 0;
    }
    else
    {
        /* The tops, cut along the outlines by the shape texture. */
        Bind(UNIT_SHAPE, sShapeTex);
        sU.alphaRef = 0.5f;
        sU.cut = 1;
        DrawMesh(&sWallTops);
        sU.cut = 2;
        DrawMesh(&sCabinetTops);
        sU.cut = 0;
        sU.alphaRef = 0.25f;
        Textured(sWhite);
        DrawMesh(&sFaces);
        if (sData->liveArt)
        {
            sU.mode = 2;
            Bind(UNIT_TEX0, sLayerTex[1]);
            Bind(UNIT_TEX1, sRampMaskTex);
            sU.alphaRef = 0.5f;
        }
        else
            Textured(sRampTex);
        DrawMesh(&sRamps);
        sU.alphaRef = 0.25f;
        Textured(sWhite);
        DrawMesh(&sRampSides);
        DrawMesh(&sWalls);
    }
    DrawDisplay(state);

    Textured(sWhite);
    DrawNet(state, false);
    DrawBoulders(state, false);
    if (sTable == 0 || sTable == 1)
    {
        DrawLauncher(state);
        for (unsigned side = 0; side < 2; side++)
        {
            Mat4 local = Scaling(side ? -1 : 1, 1, 1);
            local.m[12] = side ? 240 : 0;
            Mat4 sling = Multiply(&model, &local);
            Model(&sling);
            float light = state->sling[side] ? 1.1f : 1;
            Material(light, light, light, 1);
            BoardOutline(&sSling[state->sling[side]], .44f);
            DrawMesh(&sSling[state->sling[side]]);
        }
    }
    Material(0.98f, 0.98f, 1.0f, 1);
    sU.specular = 0.25f;
    if (!SkyPillar() || !state->towerShift)
    {
        DrawFlipper(state, 0);
        DrawFlipper(state, 1);
    }
    sU.specular = 0;
    DrawTrail(state);
    DrawBall(state);

    /* The game's own sprites: flat ones on the table, then standing ones. */
    model = Identity();
    Model(&model);
    Textured(sAtlasTex);
    Material(1, 1, 1, 1);
    SetLight(false);
    sState.depthSlope = -1, sState.depthBias = -2;
    DrawMesh(&sDecals);
    /* Standing sprites are flat cut-outs of things with volume: a little
     * depth towards the camera keeps them out of the walls they touch. */
    if (sTable == 0 && sTableModel)
        sState.depthSlope = -1, sState.depthBias = -4;
    else
        sState.depthSlope = -2, sState.depthBias = -64;
    DrawMesh(&sBillboards);
    sState.depthSlope = sState.depthBias = 0;
    /* Over the ramps on the GBA: over everything here (not depth tested). */
    sState.depth = NXG_DEPTH_OFF;
    DrawMesh(&sFront);
    sState.depth = NXG_DEPTH_LEQUAL;
    SetLight(true);
    if (sMonCount)
    {
        UseProgram(NXG_PROG_POKEMON);
        Textured(sMonTexture);
        sState.depth = NXG_DEPTH_TEST_ONLY;
        if (sU.ao)
        {
            sU.mode = 2;
            Material(1, 1, 1, 1 / BALL_RADIUS);
            for (unsigned i = 0; i < sMonCount; i++)
            {
                const Mat4 *m = &sMons[i].model;
                if ((sMons[i].pose >= MON_SHELL_LEFT && sMons[i].pose <= MON_SHELL_RIGHT) || (sMons[i].pose == MON_GULPIN && i && sMons[i - 1].pose == MON_GULPIN))
                    continue;
                if ((CatchPose(sMons[i].pose) && sMons[i].beamTick) || sMons[i].footZ < 0)
                    continue;
                if (sMons[i].pose >= MON_MESH_COUNT)
                {
                    const NxBossModel *boss = BossModel(sBosses[sMons[i].pose - MON_MESH_COUNT].boss);
                    float k = sMons[i].fade / BALL_RADIUS;
                    if (sMons[i].footZ > 0)
                        k *= hypotf(m->m[0], m->m[1]);
                    Mat4 t = Translation(m->m[12], m->m[13] - .3f * boss->shadow[1], sMons[i].footZ + .45f);
                    Mat4 scale = Scaling(boss->shadow[0] * k, boss->shadow[1] * k, 1);
                    Mat4 contact = Multiply(&t, &scale);
                    Model(&contact);
                    DrawMesh(&sShadow);
                    continue;
                }
                Mat4 t = Translation(m->m[12], m->m[13] - 3, sMons[i].footZ + .45f);
                Mat4 scale = sMons[i].pose == MON_CAVE ? Scaling(3.2f, 1.85f, 1) : Scaling(1.52f, 1.14f, 1);
                Mat4 contact = Multiply(&t, &scale);
                Model(&contact);
                DrawMesh(&sShadow);
            }
        }
        // Draw the expanded silhouettes first. The opaque bodies cover
        // their interiors and retain the original depth for the ball.
        sState.blend = NXG_BLEND_NONE;
        float alphaRef = sU.alphaRef, glow = sU.glow;
        // What of a bonus board's Pokémon is under the water: its picture,
        // dark, on the surface, below what sticks out of it.
        for (unsigned i = 0; i < sMonCount; i++)
        {
            unsigned k = sMons[i].pose - MON_MESH_COUNT;
            if (sMons[i].pose < MON_MESH_COUNT || sBosses[k].drowned < .04f)
                continue;
            Mat4 flat = Translation(0, 0, 1.2f), press = Scaling(1, 1, .008f);
            flat = Multiply(&flat, &press);
            flat = Multiply(&flat, &sMons[i].model);
            Material(.34f, .34f, .5f, .48f);
            sU.mode = 0, sU.glow = 0;
            sU.alphaRef = 1 - sBosses[k].drowned * sMons[i].fade;
            sState.depth = NXG_DEPTH_LEQUAL;
            Model(&flat);
            Bind(UNIT_TEX0, ArtOf(FrameArt(sBossTexture[sBosses[k].boss])));
            DrawMesh(MonMesh(i));
            Bind(UNIT_TEX0, ArtOf(FrameArt(sMonTexture)));
        }
        for (int outline = 1; outline >= 0; outline--)
        {
            sU.mode = outline;
            sState.depth = outline ? NXG_DEPTH_TEST_ONLY : NXG_DEPTH_LEQUAL;
            for (unsigned i = 0; i < sMonCount; i++)
            {
                float fade = sMons[i].fade;
                NxGfxTexture *own = sMons[i].pose >= MON_CATCH_ANY && sMons[i].pose < MON_CAVE ? sCatchTexture : NULL;
                sU.alphaRef = sU.glow = 0;
                if (sMons[i].pose >= MON_MESH_COUNT)
                {
                    unsigned k = sMons[i].pose - MON_MESH_COUNT;
                    const float *tint = BossModel(sBosses[k].boss)->tint, *now = sBosses[k].tint;
                    Material(tint[0] * now[0], tint[1] * now[1], tint[2] * now[2], .48f);
                    own = sBossTexture[sBosses[k].boss];
                    sU.alphaRef = 1 - fade;        /* dissolves (pokemon.frag) */
                    /* Towards white, and of one colour (pokemon.frag takes them apart). */
                    sU.glow = fminf(sBosses[k].flash, 1) + 2 * roundf(100 * sBosses[k].wash);
                }
                else if (sMons[i].pose >= MON_ZIGZAGOON && sMons[i].pose < MON_CAVE)
                {
                    // The red palette is the beam's alone, with a pale one in
                    // phases 19 and 22. Pose 1 is the second idle frame, not a
                    // flash: in 1 in 25 games it alternates with the first.
                    unsigned tick = CatchPose(sMons[i].pose) ? sMons[i].beamTick : 0;
                    if ((tick > 6 && tick <= 12) || tick > 24)
                        Material(1.9f, 1.95f, 2.1f, .48f);
                    else if (tick)
                        Material(1.8f, .49f, .55f, .48f);
                    else if (sMons[i].pose >= MON_CATCH_TORCHIC && sMons[i].pose < MON_CATCH_TREECKO)
                        Material(1.05f, .86f, .86f, .48f);
                    else if (sMons[i].pose >= MON_CATCH_ANY && sCatchModel)
                    {
                        const float *tint = sCatchModel->tint, *dim = sCatchModel->dimTint;
                        float k = sCatchShade;
                        Material(tint[0] * (1 + (dim[0] - 1) * k), tint[1] * (1 + (dim[1] - 1) * k),
                                 tint[2] * (1 + (dim[2] - 1) * k), .48f);
                    }
                    else if (sMons[i].pose >= MON_CATCH_CASCOON)
                        // Keep the lilac of Cascoon's sprite.
                        Material(1.13f, 1.07f, 1.15f, .48f);
                    else if (sMons[i].pose >= MON_CATCH_SILCOON)
                        // Lift the grey-green silk towards the sprite's white.
                        Material(1.18f, 1.16f, 1.22f, .48f);
                    else if (sMons[i].pose >= MON_CATCH_POOCHYENA && sMons[i].pose < MON_CATCH_SILCOON)
                        // Darken the pale fur towards the sprite's violet grey.
                        Material(.82f, .82f, .9f, .48f);
                    else if (sMons[i].pose >= MON_CATCH_NUZLEAF)
                        Material(1, 1, 1, .48f);
                    else
                        Material(1.12f, 1, .91f, .48f);
                }
                else
                    Material(fade, fade, fade, .48f);
                sU.emission = sMons[i].emission;
                Model(&sMons[i].model);
                // The wild encounters loaded on demand carry their own
                // texture. Bind it without Textured, which would reset the
                // outline pass's mode.
                if (own)
                    Bind(UNIT_TEX0, ArtOf(FrameArt(own)));
                DrawMesh(MonMesh(i));
                if (own)
                    Bind(UNIT_TEX0, ArtOf(FrameArt(sMonTexture)));
            }
        }
        sU.emission = 0;
        sU.alphaRef = alphaRef, sU.glow = glow;
        sState.blend = NXG_BLEND_ALPHA;
        UseProgram(NXG_PROG_TABLE);
        Material(1, 1, 1, 1);
        Model(&model);
    }
    if (Uploaded(&sMonFx))
    {
        int art = sU.art;
        sU.art = 1;
        sU.alphaRef = 0;
        sState.depth = NXG_DEPTH_TEST_ONLY;
        sState.blend = NXG_BLEND_PREMUL;
        SetLight(false);
        Textured(sMonFxTex);
        DrawMesh(&sMonFx);
        SetLight(true);
        sState.blend = NXG_BLEND_ALPHA;
        sState.depth = NXG_DEPTH_LEQUAL;
        sU.alphaRef = 0.25f;
        sU.art = art;
    }
    DrawGlass(state);
}

#if !defined(__SWITCH__) && !defined(__ANDROID__)
/* PINBALL_DUMP_TEX=1 (Linux): on the frames dumped, the pictures the table
 * is drawn from, as raw RGBA files (rows bottom-up) in the data folder:
 * tex_FRAME_NAME_WxH.rgba (PINBALL_DUMP_TEX=layer,glow: only those). */
static const char *sDumpTextureNames = "1";

static bool DumpNamed(const char *name)
{
    size_t length = strlen(name);

    for (const char *p = sDumpTextureNames; (p = strstr(p, name)) != NULL; p += length)
        if ((p == sDumpTextureNames || p[-1] == ',') && (p[length] == 0 || p[length] == ','))
            return true;
    return false;
}

static void DumpTexture(const char *name, NxGfxTexture *texture)
{
    char path[600];
    int width, height;
    uint32_t *pixels;
    FILE *file;

    /* PINBALL_DUMP_TEX=name,name: only those. */
    if (texture == NULL || (strcmp(sDumpTextureNames, "1") != 0 && !DumpNamed(name)))
        return;
    width = NxGfx_TextureWidth(texture), height = NxGfx_TextureHeight(texture);
    pixels = malloc((size_t)width * height * 4);
    if (pixels == NULL)
        return;
    NxGfx_ReadPixels(texture, 0, 0, width, height, pixels);
    snprintf(path, sizeof(path), "%s/tex_%05u_%s_%dx%d.rgba", NxPlatform_DataDir(), (unsigned)NxPlatform_FrameCount(),
             name, width, height);
    if ((file = fopen(path, "wb")) != NULL)
    {
        fwrite(pixels, 4, (size_t)width * height, file);
        fclose(file);
    }
    free(pixels);
}

/* The GBA palette the frame is drawn with (BG then OBJ), as a 256x2
 * picture: tex_FRAME_palette_256x2.rgba. */
static void DumpPalette(const NxBoardFrame *frame)
{
    char path[600];
    uint32_t pixels[512];
    FILE *file;

    if (strcmp(sDumpTextureNames, "1") != 0 && !DumpNamed("palette"))
        return;
    for (unsigned i = 0; i < 512; i++)
    {
        unsigned c = frame->palette[i], r = c & 31, g = (c >> 5) & 31, b = (c >> 10) & 31;
        pixels[i] = (r << 3 | r >> 2) | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2) << 16 | 0xFF000000u;
    }
    snprintf(path, sizeof(path), "%s/tex_%05u_palette_256x2.rgba", NxPlatform_DataDir(),
             (unsigned)NxPlatform_FrameCount());
    if ((file = fopen(path, "wb")) != NULL)
    {
        fwrite(pixels, 4, 512, file);
        fclose(file);
    }
}

static void DumpTextures(void)
{
    DumpTexture("layer", sLayerTex[0]);
    if (sFloorLayerOn)
        DumpTexture("floorlayer", sFloorLayer);
    DumpTexture("layer1", sLayerTex[1]);
    DumpTexture("layerhq", sLayerHq);
    DumpTexture("floor", sFloorTex);
    DumpTexture("floorhq", ArtOf(sFloorTex));
    DumpTexture("atlas", sAtlasTex);
    DumpTexture("atlashq", sAtlasHq);
    DumpTexture("glow", sGlowTex[0]);
    DumpTexture("lampbase", sLampBase);
    DumpTexture("plain", sPlainTex);
    DumpTexture("ao", sAoTex[0]);
    DumpTexture("overlay", sOverlayTex);
    DumpTexture("modeltop", sModelTopTex);
    DumpTexture("details", sFloorDetails);
}
#endif

/* A flat image on the screen: rect in pixels from the top-left. */
static void DrawFlat(NxGfxTexture *texture, NxGfxBlend blend, float x, float y, float w, float h, int width,
                     int height, float u0, float v0, float u1, float v1, float r, float g, float b, float a)
{
    struct
    {
        float rect[4], uvRect[4], colour[4];
        int textured, pad[3];
    } block = {{-1 + 2 * x / width, 1 - 2 * y / height, 2 * w / width, -2 * h / height},
               {u0, v0, u1 - u0, v1 - v0},
               {r, g, b, a},
               texture != NULL,
               {0}};
    NxGfxState state = NXG_STATE(blend, NXG_DEPTH_OFF);

    NxGfx_SetProgram(NXG_PROG_FLAT);
    NxGfx_SetState(&state);
    NxGfx_SetUniforms(&block, sizeof(block));
    Bind(0, texture ? texture : sWhite);
    NxGfx_DrawQuad();
}

void NxTable_DrawImage(NxGfxTexture *texture, float x, float y, float w, float h, int width, int height)
{
    DrawFlat(texture, NXG_BLEND_NONE, x, y, w, h, width, height, 0, 0, 1, 1, 1, 1, 1, 1);
}

void NxTable_DrawImagePart(NxGfxTexture *texture, const float uv[4], float x, float y, float w, float h,
                           int width, int height)
{
    DrawFlat(texture, NXG_BLEND_NONE, x, y, w, h, width, height, uv[0], uv[1], uv[2], uv[3], 1, 1, 1, 1);
}

/* Where the settings have it, at once. */
static void StartCamera(void)
{
    sPitchDegrees = sPitchTarget = (float)gNxSettings.pitch;
    sZoom = sZoomTarget = gNxSettings.zoom / 100.0f;
    sLook = sLookTarget = gNxSettings.look / 100.0f;
    sView = gNxSettings.view;
}

#ifdef ROM_IMPORT
void NxTable_Restart(void)
{
    sTime = 0;
    sTable = -1;
    sZoomBonus = false;
    StartCamera();
}
#endif

/* Where the frame's time goes, logged every 600 frames: CPU microseconds
 * per stage, and the GPU's time per phase of a frame. */
/* GPU time per phase of a frame, from timestamps read back four frames
 * later (no stall): where a slow GPU spends its time. */
enum
{
    GPU_START,
    GPU_LAYERS,  /* the game's layers decoded, sprites, overlay */
    GPU_MAPS,    /* HQ art, frame art upscale, glow, AO */
    GPU_SHADOW,  /* shadow map */
    GPU_ENV,     /* background */
    GPU_SCENE,   /* the table */
    GPU_POST,    /* resolve, bloom, compose */
    GPU_OVERLAY, /* banners, HUD */
    GPU_MARKS
};
static const char *const kGpuMarkNames[GPU_MARKS] = {"", "layers", "maps", "shadow", "env", "scene", "post", "overlay"};
static struct
{
    uint64_t layers, sprites, overlay, total;
    uint64_t gpu[GPU_MARKS];
    unsigned frames, gpuFrames;
    unsigned layerDrawn, atlasDrawn, overlayDrawn; /* frames each was redrawn in */
} sProfile;

static void GpuMark(int mark)
{
    NxGfx_Mark((unsigned)mark);
}

static void ProfileGpuBegin(void)
{
    uint64_t t[GPU_MARKS];
    int m;

    for (m = 0; m < GPU_MARKS && NxGfx_MarkStamp((unsigned)m, &t[m]); m++)
        ;
    if (m == GPU_MARKS)
    {
        for (m = 1; m < GPU_MARKS; m++)
            sProfile.gpu[m] += t[m] > t[m - 1] ? t[m] - t[m - 1] : 0;
        sProfile.gpu[0] += t[GPU_MARKS - 1] - t[0];
        sProfile.gpuFrames++;
    }
    GpuMark(GPU_START);
}

static void ProfileGpuEnd(void)
{
    GpuMark(GPU_OVERLAY);
}

static void ProfileFrame(void)
{
    static unsigned generation;
    char gpu[256];
    int at = 0;

    if (generation != NxSettings_Generation())
    {
        /* A window for each state of the settings (sweep=N measures them
         * one after another). */
        generation = NxSettings_Generation();
        memset(&sProfile, 0, sizeof(sProfile));
    }
    if (++sProfile.frames < 600)
        return;
    for (int m = 1; m < GPU_MARKS && sProfile.gpuFrames; m++)
        at += snprintf(gpu + at, sizeof(gpu) - at, " %s %llu", kGpuMarkNames[m],
                       (unsigned long long)(sProfile.gpu[m] / sProfile.gpuFrames));
    gpu[at] = 0;
    NxLog_Write(NX_LOG_VIDEO, "table us/frame: layers %llu sprites %llu overlay %llu cpu %llu gpu %llu:%s",
                (unsigned long long)(sProfile.layers / sProfile.frames),
                (unsigned long long)(sProfile.sprites / sProfile.frames),
                (unsigned long long)(sProfile.overlay / sProfile.frames),
                (unsigned long long)(sProfile.total / sProfile.frames),
                (unsigned long long)(sProfile.gpuFrames ? sProfile.gpu[0] / sProfile.gpuFrames : 0), gpu);
    NxLog_Write(NX_LOG_VIDEO, "table art redrawn in %u frames: layer %u atlas %u (%d rows) overlay %u", sProfile.frames,
                sProfile.layerDrawn, sProfile.atlasDrawn, sAtlasRows, sProfile.overlayDrawn);
    sProfile.layerDrawn = sProfile.atlasDrawn = sProfile.overlayDrawn = 0;
    sProfile.layers = sProfile.sprites = sProfile.overlay = sProfile.total = 0;
    memset(sProfile.gpu, 0, sizeof(sProfile.gpu));
    sProfile.frames = sProfile.gpuFrames = 0;
}

static int *ZoomSetting(void)
{
    return OnBonusBoard() ? &gNxSettings.bonusZoom : &gNxSettings.zoom;
}

/* The camera eases towards its targets, which the buttons move freely (a
 * little per frame while held) and the menu sets; the settings keep them
 * rounded (degrees, percent). */
static void FollowCameraSettings(void)
{
    bool moved = false;

    if (gNxSettings.view != sView)
    {
        sView = gNxSettings.view;
        moved = true;
    }
    if (gNxSettings.pitch != (int)lroundf(sPitchTarget))
        sPitchTarget = (float)gNxSettings.pitch;
    if (*ZoomSetting() != (int)lroundf(sZoomTarget * 100))
        sZoomTarget = *ZoomSetting() / 100.0f;
    if (sZoomBonus != OnBonusBoard())
    {
        /* Another kind of board: its own zoom, at once. */
        sZoomBonus = OnBonusBoard();
        sZoom = sZoomTarget;
        moved = true;
    }
    if (gNxSettings.look != (int)lroundf(sLookTarget * 100))
        sLookTarget = gNxSettings.look / 100.0f;
    float dp = sPitchTarget - sPitchDegrees, dz = sZoomTarget - sZoom;
    if (fabsf(dp) > 0.01f || fabsf(dz) > 0.0005f)
    {
        sPitchDegrees += fabsf(dp) > 0.01f ? dp * 0.2f : dp;
        sZoom += fabsf(dz) > 0.0005f ? dz * 0.2f : dz;
        moved = true;
    }
    if (moved)
        SolveCamera(sData->length, sPlayEnd);
    /* SetCamera applies it each frame. */
    sLook += fabsf(sLookTarget - sLook) > 0.001f ? (sLookTarget - sLook) * 0.15f : sLookTarget - sLook;
}

void NxTable_AdjustPitch(float degrees)
{
    /* Past 55 degrees the camera cannot frame the table. */
    sPitchTarget = fminf(55, fmaxf(5, sPitchTarget + degrees));
    if (gNxSettings.pitch != (int)lroundf(sPitchTarget))
    {
        gNxSettings.pitch = (int)lroundf(sPitchTarget);
        NxSettings_MarkChanged();
    }
}

void NxTable_AdjustLook(float amount)
{
    sLookTarget = fminf(1, fmaxf(-1, sLookTarget + amount));
    if (gNxSettings.look != (int)lroundf(sLookTarget * 100))
    {
        gNxSettings.look = (int)lroundf(sLookTarget * 100);
        NxSettings_MarkChanged();
    }
}

void NxTable_AdjustZoom(float factor)
{
    sZoomTarget = fminf(MAX_ZOOM, fmaxf(MIN_ZOOM, sZoomTarget * factor));
    if (*ZoomSetting() != (int)lroundf(sZoomTarget * 100))
    {
        *ZoomSetting() = (int)lroundf(sZoomTarget * 100);
        NxSettings_MarkChanged();
    }
}

/* The GBA's brightness effect (state->fade) over what is drawn so far. */
static void DrawFade(const NxTableState *state, float width, float height)
{
    if (state->fade != 0)
    {
        float level = state->fade > 0 ? 1 : 0;
        DrawFlat(NULL, NXG_BLEND_ALPHA, 0, 0, width, height, width, height, 0, 0, 1, 1, level, level, level,
                 fminf(1, fabsf(state->fade)));
    }
}

void NxTable_Draw(const NxBoardFrame *frame, const NxTableState *state, NxGfxTexture *target)
{
    uint64_t t0 = NxPlatform_Micros(), t1, t2, t3;
    int width = NxGfx_TextureWidth(target), height = NxGfx_TextureHeight(target);
    int sceneWidth, sceneHeight, samples;
    bool layerDrawn, atlasDrawn, overlayDrawn;

    if (!sReady)
        return;
    ProfileGpuBegin();
    sTime += 1 / 60.0f;
    sImageHalfWidth = IMAGE_HALF_HEIGHT * width / (float)height;
    if (frame->entered)
        sTable = -1;
    LoadTable(state->table, state->flipperOriginY + 16);
    FollowCameraSettings();

    /* The game's live layers the table samples: the playfield (BG3), and
     * the ramps (BG2) unless a model draws them. */
    NxPost_SceneSize(width, height, &sceneWidth, &sceneHeight, &samples);
#ifndef __SWITCH__
    /* Four fully shaded samples also smooth alpha-tested sprites, reflections
     * and lamps. The linear resolve at pixel centres averages each 2x2 block.
     * Keep manual resolutions, low-memory mode and native high-DPI output. */
    if (sTable == 0 && gNxSettings.resolution == NX_RES_AUTO && samples == 4 &&
        NxSettings_Art() == NX_ART_HQ && width <= 1920 && height <= 1080)
    {
        sceneWidth = width * 2;
        sceneHeight = height * 2;
        samples = 0;
    }
#endif
    NxGpuGba_Upload(frame);
    layerDrawn = NxGpuGba_BoardLayer(3, sLayerTex[0]);
    sLayerDraws += layerDrawn;
    if (sCheckGpu)
    {
        NxGba_DecodeBoardLayer(frame, 3, 64, sLayerPixels);
        CheckTarget("BG3", sLayerTex[0], 256, 512, sLayerPixels);
    }
    if ((sData->liveArt && (!sTableModel || sTable == 1)) || (PoolBoard() && sTableModel) || SkyPillar())
    {
        unsigned bg = (sTableModel && sTable == 1) || SkyPillar() ? 1 : 2;
        NxGpuGba_BoardLayer(bg, sLayerTex[1]);
        if (sCheckGpu)
        {
            NxGba_DecodeBoardLayer(frame, bg, 64, sLayerPixels);
            CheckTarget(bg == 1 ? "BG1" : "BG2", sLayerTex[1], 256, 512, sLayerPixels);
        }
    }
    t1 = NxPlatform_Micros();
    atlasDrawn = PrepareSprites(frame, state);
    if (sCheckGpu)
        CheckTarget("atlas", sAtlasTex, ATLAS_SIZE, ATLAS_SIZE, sAtlas);
    BuildActorQuads(frame, state);
    overlayDrawn = NxGpuGba_Overlay(sOverlayTex, NX_OVERLAY_ALL);
    NxGpuGba_Overlay(sOverlayHudTex, NX_OVERLAY_BG0);
    NxGpuGba_Overlay(sOverlayLowTex, NX_OVERLAY_SPRITES);
    if (sCheckGpu)
    {
        NxGba_DecodeOverlay(frame, NX_OVERLAY_ALL, sOverlayPixels);
        CheckTarget("overlay", sOverlayTex, 240, 160, sOverlayPixels);
        NxGba_DecodeOverlay(frame, NX_OVERLAY_BG0, sOverlayPixels);
        CheckTarget("overlay BG0", sOverlayHudTex, 240, 160, sOverlayPixels);
        NxGba_DecodeOverlay(frame, NX_OVERLAY_SPRITES, sOverlayPixels);
        CheckTarget("overlay sprites", sOverlayLowTex, 240, 160, sOverlayPixels);
    }
    GpuMark(GPU_LAYERS);

    /* The effects' maps. */
    MakeHqArt();
    if (LightFloorShadows(layerDrawn))
        layerDrawn = true;
    UpscaleFrameArt(sceneHeight > DETAIL_LINES ? 4 : 2, layerDrawn, atlasDrawn, overlayDrawn);
    if (gNxSettings.lights)
        BuildGlowMap(frame);
    UpdateLights(frame);
    if (gNxSettings.occlusion && !sAoReady)
        BuildAoMap();
    SetCamera(state);
    SetLightCamera();
    GpuMark(GPU_MAPS);
#if !defined(__SWITCH__) && !defined(__ANDROID__)
    if (sDumpTextures && NxPlatform_FrameDumpDue())
    {
        DumpTextures();
        DumpPalette(frame);
    }
#endif
    UpdateBallRotation(&state->ball, frame->entered);
    if (NxSettings_Shadows() && !((sDebug & DEBUG_NO_SHADOW_MAP) && sShadowTex != NULL))
#ifdef __SWITCH__
        DrawShadowMap(state, sceneHeight > DETAIL_LINES ? 2048 : 1024);
#else
        /* A PC's: sharper, for the sprites' and the ball's shadows. */
        DrawShadowMap(state, sceneHeight > DETAIL_LINES ? 4096 : 2048);
#endif
    GpuMark(GPU_SHADOW);
    if (frame->entered)
        sTrailCount = 0;
    RecordTrail(state);
    t2 = NxPlatform_Micros();
    UpdateCaches(sceneWidth, sceneHeight);

    /* The scene, at the settings' resolution, then onto the screen. */
    NxPost_BeginScene(sceneWidth, sceneHeight, samples);
    sSceneSamples = samples;
    /* Every background below covers the whole scene. */
    NxGfx_Discard(true, false);
    NxGfx_ClearDepth(1);
    if (gNxSettings.background == NX_BG_BLACK)
    {
        /* The cabinet around the table: its colour, darker (in the scene's
         * scale). */
        unsigned backdrop = HasMachine() ? 0x10142B : sData->backdrop;
        float k = 0.6f / 255 * NX_SCENE_SCALE;
        NxGfx_ClearColour((backdrop >> 16) * k, ((backdrop >> 8) & 255) * k, (backdrop & 255) * k, 1);
    }
    else if (!KeepPictures())
        DrawEnvironment();
    else if (sEnvCache.mipmapped)
    {
        /* Scale the outermost blur footprint with resolution. The room
         * alone is sampled here, before the table and HUD are drawn. */
        /* uMaxLod, then whether the Gaussian copies are there (a PC's:
         * MakeRoomBlur; the Switch samples the mip levels). */
        float focus[4] = {RoomBlurLod(sceneHeight), 0, 0, 0};
        NxGfxState state = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_OFF);
        NxGfxTexture *blurHalf = sEnvCache.texture, *blurWhole = sEnvCache.texture;
#ifndef __SWITCH__
        if (sRoomBlur[0] != NULL && sRoomBlur[1] != NULL && sRoomBlurMade >= 0)
            focus[1] = 1, blurHalf = sRoomBlur[0], blurWhole = sRoomBlur[1];
#endif

        NxGfx_SetProgram(NXG_PROG_ROOM_FOCUS);
        NxGfx_SetState(&state);
        NxGfx_SetUniforms(focus, sizeof(focus));
        Bind(0, sEnvCache.texture);
        Bind(1, blurHalf);
        Bind(2, blurWhole);
        NxGfx_DrawQuad();
    }
    else
        DrawFlat(sEnvCache.texture, NXG_BLEND_NONE, 0, 0, sceneWidth, sceneHeight, sceneWidth, sceneHeight,
                 0, 1, 1, 0, 1, 1, 1, 1);
    GpuMark(GPU_ENV);
    DrawScene(state);
    GpuMark(GPU_SCENE);
    NxPost_EndScene(target);
    GpuMark(GPU_POST);

    /* The GBA screen's overlay: the picture's banners over the table's
     * middle; the HUD row split in two, the score in the top-left corner
     * and the counters in the top-right one, beside the table (unless the
     * machine's display shows it). */
    t3 = NxPlatform_Micros();
    if (!state->fadeOverlay)
        DrawFade(state, width, height);
    {
        NxGfxTexture *overlay = FrameArt(sOverlayTex);
        float unit = height / 160.0f; /* GBA pixels to screen pixels: the picture as tall as the screen */
        /* The GBA screen's bottom (row 160) on the screen's: panels rising
         * from it come up from the screen's bottom, whole. */
        /* Sized by the screen's shorter side, and never wider than it: on
         * a portrait screen the height alone would make them overflow. */
        float minSide = fminf((float)width, (float)height);
        float pictureScale = fminf(unit * 0.8f, width / 240.0f), hudScale = minSide / 160.0f * 0.6f;
        float margin = minSide * 0.04f;
        float pw = 240 * pictureScale, ph = 144 * pictureScale, split = 120;
        float pictureTop = height - 160 * pictureScale;
        if (sTable == 7 && state->resultsTop > -80 && !state->hideScreen)
        {
            // The score sprites sit over a sliding 28 by 10 tile BG1 panel.
            float top = fmaxf(0, state->resultsTop);
            DrawFlat(NULL, NXG_BLEND_ALPHA, (width - pw) / 2 + 8 * pictureScale, pictureTop + top * pictureScale,
                     224 * pictureScale, (state->resultsTop + 80 - top) * pictureScale, width, height,
                     0, 0, 1, 1, 0, 0, 0, .25f);
        }
        if (!state->hideScreen)
            DrawFlat(overlay, NXG_BLEND_ALPHA, (width - pw) / 2, pictureTop, pw, ph, width, height, 0, 0, 1, 144 / 160.0f,
                     1, 1, 1, 1);
        /* A see-through band of the picture (the "was caught" one) runs the
         * screen's width: its edge columns drawn out to the screen's sides. */
        for (int top = 0, bottom; top < 144; top = bottom)
        {
            bool band = frame->bg0Alpha[top] < 16 && !state->hideScreen;
            for (bottom = top + 1; bottom < 144 && (frame->bg0Alpha[bottom] < 16) == band; bottom++)
                ;
            if (!band)
                continue;
            float y = pictureTop + top * pictureScale, h = (bottom - top) * pictureScale, side = (width - pw) / 2;
            DrawFlat(overlay, NXG_BLEND_ALPHA, 0, y, side, h, width, height, 0, top / 160.0f, 0.5f / 240, bottom / 160.0f, 1,
                     1, 1, 1);
            DrawFlat(overlay, NXG_BLEND_ALPHA, width - side, y, side, h, width, height, 239.5f / 240, top / 160.0f, 1,
                     bottom / 160.0f, 1, 1, 1, 1);
        }
        /* The screen sprites in the HUD's rows go on below the picture, to
         * the screen's bottom (a panel rising from the GBA screen's). */
        if (!state->hideScreen)
            DrawFlat(sOverlayLowTex, NXG_BLEND_ALPHA, (width - pw) / 2, pictureTop + ph, pw, 16 * pictureScale, width,
                     height, 0, 144 / 160.0f, 1, 1, 1, 1, 1, 1);
        if (!DisplayOnScreen())
        {
            /* The counters (right half) in the top right corner, left of the
             * touch buttons; stacked under the score when the screen is too
             * narrow for both side by side (portrait). */
            float cornerW, cornerH, leftW = split * hudScale, rightW = (240 - split) * hudScale;
            float rightX, rightY = margin;
            NxTouch_CornerSize(&cornerW, &cornerH);
            rightX = width - fmaxf(margin, cornerW * width) - rightW;
            if (rightX < margin + leftW + margin)
                rightX = margin, rightY = margin + 16 * hudScale + margin * 0.25f;
            DrawFlat(sOverlayHudTex, NXG_BLEND_ALPHA, margin, margin, leftW, 16 * hudScale, width, height, 0, 144 / 160.0f,
                     split / 240.0f, 1, 1, 1, 1, 1);
            DrawFlat(sOverlayHudTex, NXG_BLEND_ALPHA, rightX, rightY, rightW, 16 * hudScale, width, height, split / 240.0f,
                     144 / 160.0f, 1, 1, 1, 1, 1, 1);
        }
    }
    if (state->fadeOverlay)
        DrawFade(state, width, height);
    sProfile.overlay += NxPlatform_Micros() - t3;
    ProfileGpuEnd();
    sProfile.layerDrawn += layerDrawn, sProfile.atlasDrawn += atlasDrawn, sProfile.overlayDrawn += overlayDrawn;
    sProfile.layers += t1 - t0;
    sProfile.sprites += t2 - t1;
    sProfile.total += NxPlatform_Micros() - t0;
    ProfileFrame();
}

/* ── Set-up ─────────────────────────────────────────────────────────────── */

bool NxTable_Init(void)
{
    static const uint32_t white[4] = {~0u, ~0u, ~0u, ~0u};

    /* PINBALL_CHECK_GPU=1, or check_gpu.txt in the data folder (no
     * environment on the Switch). */
    sCheckGpu = getenv("PINBALL_CHECK_GPU") != NULL;
#if !defined(__SWITCH__) && !defined(__ANDROID__)
    sDumpTextures = getenv("PINBALL_DUMP_TEX") != NULL;
    if (sDumpTextures)
        sDumpTextureNames = getenv("PINBALL_DUMP_TEX");
#endif
    {
        char path[640];
        FILE *f;
        snprintf(path, sizeof(path), "%s/check_gpu.txt", NxPlatform_DataDir());
        f = fopen(path, "r");
        if (f != NULL)
            sCheckGpu = true, fclose(f);
    }
#ifdef ROM_IMPORT
    LoadImported();
#endif
    if (!NxGpuGba_Init() || !NxPost_Init())
        return false;
    StartCamera();
    sWhite = Texture(2, 2, NXG_RGBA8, white, NXG_SAMPLE_NEAREST);
    sShadowDummy = NxGfx_CreateTexture(1, 1, NXG_DEPTH24, 1, 0, NXG_SAMPLE_SHADOW, NXG_TEX_RENDER);
    sAtlasTex = NxGfx_CreateTexture(ATLAS_SIZE, ATLAS_SIZE, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, NXG_TEX_RENDER);
    sLayerTex[0] = NxGfx_CreateTexture(256, 512, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
    sLayerTex[1] = NxGfx_CreateTexture(256, 512, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
    sOverlayTex = NxGfx_CreateTexture(240, 160, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, NXG_TEX_RENDER);
    sOverlayHudTex = NxGfx_CreateTexture(240, 160, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, NXG_TEX_RENDER);
    sOverlayLowTex = NxGfx_CreateTexture(240, 160, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, NXG_TEX_RENDER);
    if (sWhite == NULL || sShadowDummy == NULL || sAtlasTex == NULL || sLayerTex[0] == NULL || sLayerTex[1] == NULL
        || sOverlayTex == NULL || sOverlayHudTex == NULL || sOverlayLowTex == NULL)
        return false;
    /* The dummy shadow map: cleared to the far plane (nothing in shadow). */
    NxGfx_SetTarget(NULL, sShadowDummy);
    NxGfx_ClearDepth(1);
    if (!MeshAlloc(&sRibbon, 2 * TRAIL_HISTORY, 6 * (TRAIL_HISTORY - 1))
        || !BuildRubyMons()
        || !MeshAlloc(&sFront, NX_TABLE_MAX_ACTORS * 4, NX_TABLE_MAX_ACTORS * 6)
        || !MeshAlloc(&sShadowCards, NX_TABLE_MAX_ACTORS * 4, NX_TABLE_MAX_ACTORS * 6)
        || !MeshAlloc(&sBillboards, NX_TABLE_MAX_ACTORS * 4, NX_TABLE_MAX_ACTORS * 6)
        || !MeshAlloc(&sDecals, NX_TABLE_MAX_ACTORS * 4, NX_TABLE_MAX_ACTORS * 6))
        return false;
    if (!BuildLauncher() || !BuildBall(&sBall, BALL_WHOLE) || !BuildBall(&sLid, BALL_LID)
        || !BuildBall(&sCup, BALL_CUP) || !BuildBall(&sTrailBall, BALL_TRAIL) || !BuildDisc(&sShadow)
        || !BuildDisplay())
        return false;
    Upload(&sBall, false);
    Upload(&sLid, false);
    Upload(&sCup, false);
    Upload(&sTrailBall, false);
    Upload(&sShadow, false);
    for (unsigned f = 0; f < 11; f++)
    {
        if (!BuildFlipper(&sFlipper[f], f))
            return false;
        Upload(&sFlipper[f], false);
    }
    sReady = true;
    return true;
}

void NxTable_Shutdown(void)
{
    Mesh *meshes[] = {&sSling[0], &sSling[1], &sSling[2], &sSling[3], &sSling[4],
                      &sBoulders[0], &sBoulders[1], &sBoulders[2],
                      &sCanopy, &sNet, &sCrystals, &sIndicator, &sMultiplier, &sModelTops, &sModelSides, &sModelRampTops, &sModelLiveTops, &sRamps, &sRampSides,
                      &sFloorTops, &sWallTops, &sCabinetTops, &sFaces, &sWalls, &sBall, &sLid, &sCup, &sTrailBall, &sShadow,
                      &sMonFx, &sBillboards, &sDecals, &sFront, &sShadowCards, &sShopLeaves[0], &sShopLeaves[1], &sDisplay, &sGlass};

    if (!sReady)
        return;
    for (unsigned i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++)
        MeshFree(meshes[i]);
    for (unsigned f = 0; f < 11; f++)
        MeshFree(&sFlipper[f]);
    for (unsigned i = 0; i < MON_MESH_COUNT; i++)
        MeshFree(&sMonMeshes[i]);
    DeleteTexture(&sCatchTexture);
    FreeBosses();
    sCatchModel = NULL;
    sCatchSpecies = -1;
    MeshFree(&sCatchBlend);
    sCatchBlendTarget = MON_MESH_COUNT;
    MeshFree(&sRibbon);
    MeshFree(&sPlunger);
    MeshFree(&sSocket);
    MeshFree(&sHand);
    for (unsigned i = 0; i <= GRIP_STEPS; i++)
        MeshFree(&sFingers[i]);
    FreeHqArt();
    FreeLights();
    NxGfxTexture **textures[] = {&sWhite, &sMonTexture, &sMonFxTex, &sFloorDetails, &sFieldInserts, &sShadowDark, &sShadowLit, &sFloorLayer, &sShadowDummy, &sFloorTex, &sRampTex, &sRampMaskTex, &sShapeTex, &sModelTopTex, &sModelRampTex,
                          &sLayerTex[0], &sLayerTex[1], &sOverlayTex, &sOverlayHudTex, &sOverlayLowTex, &sAtlasTex, &sLayerHq, &sLayerMid, &sAtlasHq,
                          &sAtlasMid, &sOverlayHq, &sOverlayMid, &sGlowTex[0], &sGlowTex[1], &sLampBase, &sPlainTex, &sAoTex[0], &sAoTex[1],
                          &sShadowTex, &sEnvCache.texture, &sGlassCache.texture};
    for (unsigned i = 0; i < sizeof(textures) / sizeof(textures[0]); i++)
        DeleteTexture(textures[i]);
    DeleteTexture(&sAoDepth);
#ifndef __SWITCH__
    for (unsigned i = 0; i < 3; i++)
        DeleteTexture(&sRoomBlur[i]);
    sRoomBlurMade = -1;
#endif
    NxEnv_Shutdown();
    NxPost_Shutdown();
    NxGpuGba_Shutdown();
    sReady = false;
}
