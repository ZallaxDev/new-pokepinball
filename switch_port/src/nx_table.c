/*
 * The board as a 3D table on one screen, drawn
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
#include "nx_fold.h"
#include "nx_platform.h"
#include "nx_env.h"
#include "nx_post.h"
#include "nx_settings.h"
#include "nx_table.h"
#include "nx_profile.h"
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
#ifdef RUBY_MODEL_SHOP
#include "ruby_shop.h"
#endif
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

#if __has_include("gbred_model.h")
#include "gbred_model.h"
#endif
#if __has_include("gbblue_model.h")
#include "gbblue_model.h"
#endif
#if __has_include("gbdiglett_model.h") && __has_include("gbgengar_model.h") && __has_include("gbmewtwo_model.h") \
    && __has_include("gbmeowth_model.h") && __has_include("gbseel_model.h")
#include "gbdiglett_model.h"
#include "gbgengar_model.h"
#include "gbmewtwo_model.h"
#include "gbmeowth_model.h"
#include "gbseel_model.h"
#define HAVE_GB_BONUS
#endif

#define BOARD_WIDTH 256.0f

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

#define GBA_TABLES 8  /* by the game's field order */
#define TABLE_COUNT NX_TABLE_COUNT /* and the Game Boy's (nx_red_table.h) */
/* Their models have all there is of them. */
#define GB_RED_DATA(colour) {.floorRows = 512, .backdrop = colour, .wallHeight = 16, .cabinetHeight = 24, .length = 466}
#define GB_BONUS_DATA(colour) {.floorRows = 384, .backdrop = colour, .wallHeight = 16, .cabinetHeight = 14, .length = 304}
#define GB_TABLES_DATA                                                                                           \
    [NX_TABLE_GB_RED] = GB_RED_DATA(0x5A0A20), [NX_TABLE_GB_BLUE] = GB_RED_DATA(0x061A5C), [NX_TABLE_GB_DIGLETT] = GB_BONUS_DATA(0x2A1408),                              \
    [NX_TABLE_GB_GENGAR] = GB_BONUS_DATA(0x0C1030), [NX_TABLE_GB_MEWTWO] = GB_BONUS_DATA(0x08181E), \
    [NX_TABLE_GB_MEOWTH] = GB_BONUS_DATA(0x3A1606), [NX_TABLE_GB_SEEL] = GB_BONUS_DATA(0x06284E)
#ifdef ROM_IMPORT
static TableData sTables[TABLE_COUNT] = {GB_TABLES_DATA}; /* the rest: LoadImported */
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
    GB_TABLES_DATA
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
    const unsigned char *backglassLogo; /* (nx_rom_cabinets.h) */
} ModelData;

#define MODEL(Name, NAME, Door)                                                                                \
    {Door, k##Name##ModelTops, k##Name##ModelSides, k##Name##ModelRampTops, k##Name##ModelLiveTops,          \
     k##Name##ModelTopsColours, k##Name##ModelSidesColours, k##Name##ModelRampTopsColours,                     \
     k##Name##ModelLiveTopsColours, NAME##_MODEL_TOPS, NAME##_MODEL_SIDES, NAME##_MODEL_RAMPTOPS,             \
     NAME##_MODEL_LIVETOPS, k##Name##ModelTopTexture, k##Name##ModelRampTopTexture,                            \
     NAME##_MODEL_TOPTEXTURE_WIDTH, NAME##_MODEL_TOPTEXTURE_ROWS, NAME##_MODEL_RAMPTOPTEXTURE_WIDTH,          \
     NAME##_MODEL_RAMPTOPTEXTURE_ROWS, k##Name##ModelHeights, NAME##_MODEL_HEIGHT_ROWS, k##Name##ModelBackglassLogo}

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
#ifdef GBRED_MODEL_MACHINE
    [NX_TABLE_GB_RED] = MODEL(GbRed, GBRED, NULL),
#endif
#ifdef GBBLUE_MODEL_MACHINE
    [NX_TABLE_GB_BLUE] = MODEL(GbBlue, GBBLUE, NULL),
#endif
#ifdef HAVE_GB_BONUS
    [NX_TABLE_GB_DIGLETT] = MODEL(GbDiglett, GBDIGLETT, NULL),
    [NX_TABLE_GB_GENGAR] = MODEL(GbGengar, GBGENGAR, NULL),
    [NX_TABLE_GB_MEWTWO] = MODEL(GbMewtwo, GBMEWTWO, NULL),
    [NX_TABLE_GB_MEOWTH] = MODEL(GbMeowth, GBMEOWTH, NULL),
    [NX_TABLE_GB_SEEL] = MODEL(GbSeel, GBSEEL, NULL),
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

bool NxTable_HasModel(int table)
{
    return table >= 0 && table < TABLE_COUNT && sModels[table].tops != NULL;
}

/* The Game Boy's Red and Blue. */
static bool GbTable(void)
{
    return sTable == NX_TABLE_GB_RED || sTable == NX_TABLE_GB_BLUE;
}

static bool GbBlueTable(void)
{
    return sTable == NX_TABLE_GB_BLUE;
}

static bool GbBonusTable(void)
{
    return sTable > NX_TABLE_GB_BLUE;
}

static bool BonusCabinet(void)
{
    return sTable == 2 || sTable == 3 || PoolBoard() || SkyPillar() || GbBonusTable();
}

static bool OnBonusBoard(void)
{
    return sTable >= 2 && !GbTable();
}

/* The drain below the pool continues under the front bar. */
static float BonusLength(void)
{
    return sData->length + (PoolBoard() ? 24 : SkyPillar() ? 32 : 0);
}

/* Camera: pitch from looking straight down (degrees; kept in the settings),
 * focal length in image pixels. The image is 480 pixels high (v -240 at the
 * top of the screen, 240 at the bottom) and as wide as the screen's aspect. */
#define DEFAULT_PITCH 42.0f
#define IMAGE_HALF_HEIGHT 240.0f
static float sPitchDegrees = DEFAULT_PITCH, sPitchTarget = DEFAULT_PITCH;
#define CAMERA_PITCH (sPitchDegrees * (float)M_PI / 180.0f)
#define CAMERA_FOCAL 700.0f
#define MIN_ZOOM (NX_ZOOM_MIN / 100.0f)
#define MAX_ZOOM (NX_ZOOM_MAX / 100.0f)
static float sZoom = 1, sZoomTarget = 1;
static bool sBonusCamera; /* the tilt, zoom and look are the bonus boards' */
/* Looking up or down (the right stick, kept in the settings): the image's
 * window shifted by up to LOOK_RANGE of its half height. */
#define LOOK_RANGE 0.6f
static float sLook, sLookTarget;
/* The view going with the ball, where the zoom leaves part of the board out
 * (UpdateFollow). */
static struct
{
    float on;        /* 0 off .. 1 on (the option), on its way when it changes */
    float held;      /* the image row it goes to, still while the ball stays near */
    float at, speed; /* between the board's ends: 0 its top .. 1 its front */
    float side, sideSpeed; /* off the middle, in image pixels, on a narrow screen */
    float ballX, ballSpeed; /* the ball's last place across, and its speed */
    float glance, glanceTarget; /* the stick's, meanwhile: -1 up .. 1 down */
    unsigned glanceFrames;      /* before it comes back to the ball */
} sFollow = {.on = 1, .at = 1};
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
static bool sTex0White;  /* unit 0 holds sWhite (1x1 opaque white: skip uTex0 fetch) */
static NxGfxProgram sVariant; /* the program in use: the table's may be one of its variants (DrawMesh) */

static void UseProgram(NxGfxProgram program)
{
    NxGfx_SetProgram(program);
    sProgram = program;
    sVariant = program;
    sTex0Opaque = false;
    sTex0White = false;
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
    if (mesh->ibo != NULL)
        mesh->indexData = (NxGfxData){mesh->ibo, 0};
    else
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
    DEBUG_NO_PREPARE = 4096, /* each table made on its first frame (NxTable_Prepare does nothing) */
    DEBUG_HANDHELD = 8192,   /* the scene's size as a handheld Switch has it, on a PC */
    DEBUG_NO_CAMERA_PART = 16384, /* that size whatever the camera (CameraPart) */
};
static int sDebug;
/* The table made ahead by NxTable_Prepare and not shown yet (-1: none), and
 * the one being made (its next step). */
static int sPrepared = -1, sPreparing = -1, sPrepareStep;
static const void *sDebugFloor;

/* The table program for the draw about to be made: the combiners most of
 * the picture is drawn with have a program of their own (table_plain.frag,
 * table_floor*.frag: table.frag with the mode fixed). */
static NxGfxProgram TableVariant(void)
{
    bool opaque = sU.cut == 0 && sU.material[3] >= 1.0f && sU.alphaRef < 1.0f
                  && (sU.mode == 1 || sU.mode == 10 || sU.mode == 11 || (sU.mode != 2 && sTex0Opaque));
    bool fastShadow = sU.shadows == 2;

    if (sDebug & DEBUG_ONE_PROGRAM)
        return NXG_PROG_TABLE;
    if (sU.mode == 3 && sU.cut == 0)
        return NXG_PROG_TABLE_BALL;
    if (sU.cut != 0 || sU.reflect != 0)
        return NXG_PROG_TABLE;
    if (sU.mode == 0)
    {
        if (sU.lit == 0 && !sTex0Opaque && sU.specular == 0.0f)
            return NXG_PROG_TABLE_UNLIT;
        if (opaque)
        {
            if (fastShadow)
            {
                if (sU.lit != 0 && sU.rubyLight[0] > 0.0f && sU.specular == 0.0f)
                {
                    if (sU.eye[3] == 2.0f)
                        return sTex0White ? NXG_PROG_TABLE_SOLID_RUBY_FAST
                             : (sU.art == 1 ? NXG_PROG_TABLE_PLAIN_RUBY_SMOOTH_FAST : NXG_PROG_TABLE_PLAIN_OPAQUE_FAST);
                    if (sU.eye[3] == 3.0f)
                        return sTex0White ? NXG_PROG_TABLE_SOLID_SAPPHIRE_FAST
                             : (sU.art == 1 ? NXG_PROG_TABLE_PLAIN_SAPPHIRE_SMOOTH_FAST : NXG_PROG_TABLE_PLAIN_OPAQUE_FAST);
                }
                return NXG_PROG_TABLE_PLAIN_OPAQUE_FAST;
            }
            if (sU.lit != 0 && sU.shadows == 1 && sU.rubyLight[0] > 0.0f && sU.specular == 0.0f)
            {
                if (sU.eye[3] == 2.0f)
                    return sTex0White ? NXG_PROG_TABLE_SOLID_RUBY
                         : (sU.art == 1 ? NXG_PROG_TABLE_PLAIN_RUBY_SMOOTH : NXG_PROG_TABLE_PLAIN_RUBY);
                if (sU.eye[3] == 3.0f)
                    return sTex0White ? NXG_PROG_TABLE_SOLID_SAPPHIRE
                         : (sU.art == 1 ? NXG_PROG_TABLE_PLAIN_SAPPHIRE_SMOOTH : NXG_PROG_TABLE_PLAIN_SAPPHIRE);
            }
            return NXG_PROG_TABLE_PLAIN_OPAQUE;
        }
        return NXG_PROG_TABLE_PLAIN;
    }
    if (sU.mode == 5 && opaque)
        return NXG_PROG_TABLE_RAMP;
    if (sDebug & DEBUG_NO_FLOOR_VARIANT)
        return NXG_PROG_TABLE;
    if (!opaque)
        return NXG_PROG_TABLE;
    bool smoothLit = sU.art == 1 && sU.lit != 0 && sU.rubyLight[0] > 0.0f && sU.specular == 0.0f
                     && sU.eye[3] > 0.5f;
    switch (sU.mode)
    {
    case 1:
        return NXG_PROG_TABLE_FLOOR;
    case 10:
        if (fastShadow)
            return smoothLit ? NXG_PROG_TABLE_FLOOR_RUBY_SMOOTH_FAST : NXG_PROG_TABLE_FLOOR_RUBY_FAST;
        return smoothLit && sU.shadows == 1 ? NXG_PROG_TABLE_FLOOR_RUBY_SMOOTH : NXG_PROG_TABLE_FLOOR_RUBY;
    case 11:
        if (fastShadow)
            return smoothLit ? NXG_PROG_TABLE_FLOOR_SAPPHIRE_SMOOTH_FAST : NXG_PROG_TABLE_FLOOR_SAPPHIRE_FAST;
        return smoothLit && sU.shadows == 1 ? NXG_PROG_TABLE_FLOOR_SAPPHIRE_SMOOTH : NXG_PROG_TABLE_FLOOR_SAPPHIRE;
    default:
        return NXG_PROG_TABLE;
    }
}

static NxGfxProgram PokemonVariant(void)
{
    if (sU.mode == 2)
        return NXG_PROG_POKEMON_SHADOW;
    if (sU.alphaRef <= 0.0f)
        return sU.mode == 1 ? NXG_PROG_POKEMON_OUTLINE : NXG_PROG_POKEMON_OPAQUE;
    return NXG_PROG_POKEMON;
}

/* Whether the table program's draw about to be made writes alpha 1 on every
 * pixel it keeps (table.frag): no cut-out, an opaque material, and a
 * combiner whose alpha is the material's (the playfield's, the sky's) or
 * that of a texture without alpha: plain white, and the models' sheets
 * (RGB565; their redraws at 2x and 4x and their mipmaps keep alpha 1). */
static bool OpaqueDraw(void)
{
    if (sProgram != NXG_PROG_TABLE || (sDebug & DEBUG_BLEND_ALL))
        return false;
    if (sU.cut != 0 || sU.material[3] < 1)
        return false;
    return sU.mode == 1 || sU.mode == 7 || sU.mode == 10 || sU.mode == 11 || (sU.mode != 2 && sTex0Opaque);
}

/* The scene is left out where a menu's panel hides it (HideCovered). Its
 * lamps' glow is missed around the panel, hardly to be seen: for the Switch,
 * whose GPU has no time for both (tablecover=1 to try it elsewhere). */
#ifdef __SWITCH__
static bool sCoverOn = true;
#else
static bool sCoverOn;
#endif

/* A room is left out of its kept picture where the machine hides it, while the
 * camera moves (HideBehindMachine): for the Switch too (tablebehind=1). 2, a
 * test: nor painted when it stops, so that all that shows of it is a fault. */
#ifdef __SWITCH__
static int sBehind = 1;
#else
static int sBehind;
#endif

/* Littleroot at half the size while the camera moves, and painted whole in
 * parts once it stops: its light is too long a sum for the Switch's GPU to
 * make for every pixel of every picture (roomhalf=1 to try it elsewhere). */
#ifdef __SWITCH__
static bool sRoomHalf = true;
#else
static bool sRoomHalf;
#endif

/* profile=N: where the time goes, every N frames whatever changes in them
 * (ProfileFrame); 0: every 600 with the same settings. */
static unsigned sProfileWindow;

bool NxTable_Option(const char *key, int value)
{
    if (strcmp(key, "profile") == 0)
    {
        sProfileWindow = value > 0 ? (unsigned)value : 0;
        return true;
    }
    if (strcmp(key, "tablecover") == 0)
    {
        sCoverOn = value != 0;
        return true;
    }
    if (strcmp(key, "tablebehind") == 0)
    {
        sBehind = value;
        return true;
    }
    if (strcmp(key, "roomhalf") == 0)
    {
        sRoomHalf = value != 0;
        return true;
    }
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
    else if (sProgram == NXG_PROG_POKEMON)
    {
        NxGfxProgram variant = PokemonVariant();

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
    /* Deduplicate identical vertices via open-addressing hash so GPU post-transform
     * vertex caches get 3-4x reuse on dense board/cabinet meshes. */
    unsigned cap = 64;
    while (cap < count * 6)
        cap <<= 1;
    uint32_t *ht = malloc(cap * sizeof(*ht));
    if (ht != NULL)
        memset(ht, 0xFF, cap * sizeof(*ht));
    unsigned mask = cap - 1;
    for (unsigned t = 0; t < count; t++)
    {
        /* Drop degenerate zero-area triangles (never cover any pixel). */
        const float *p0 = tris[t][0], *p1 = tris[t][1], *p2 = tris[t][2];
        float e1x = p1[0] - p0[0], e1y = p1[1] - p0[1], e1z = p1[2] - p0[2];
        float e2x = p2[0] - p0[0], e2y = p2[1] - p0[1], e2z = p2[2] - p0[2];
        float cx = e1y * e2z - e1z * e2y, cy = e1z * e2x - e1x * e2z, cz = e1x * e2y - e1y * e2x;
        if (cx * cx + cy * cy + cz * cz == 0.0f)
            continue;
        unsigned i[3];
        for (unsigned k = 0; k < 3; k++)
        {
            const float *v = tris[t][k];
            Colour(colours[t][k][0], colours[t][k][1], colours[t][k][2]);
            if (ht != NULL)
            {
                Vertex vert = {v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7],
                               sColour[0], sColour[1], sColour[2], sColour[3]};
                _Static_assert(sizeof(Vertex) % 4 == 0, "Vertex size must be a multiple of 4");
                uint32_t w[sizeof(Vertex) / 4];
                memcpy(w, &vert, sizeof(vert));
                uint32_t h = 2166136261u;
                for (unsigned j = 0; j < sizeof(Vertex) / 4; j++)
                    h = (h ^ w[j]) * 16777619u;
                unsigned slot = h & mask;
                for (;;)
                {
                    uint32_t idx = ht[slot];
                    if (idx == 0xFFFFFFFFu)
                    {
                        idx = Vert(mesh, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
                        ht[slot] = idx;
                        i[k] = idx;
                        break;
                    }
                    if (memcmp(&mesh->vertices[idx], &vert, sizeof(Vertex)) == 0)
                    {
                        i[k] = idx;
                        break;
                    }
                    slot = (slot + 1) & mask;
                }
            }
            else
                i[k] = Vert(mesh, v[0], v[1], v[2], v[3], v[4], v[5], v[6], v[7]);
        }
        Tri(mesh, i[0], i[1], i[2]);
    }
    free(ht);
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
    if (sData->rampCell == 0) /* (a table without ramps) */
        return 0;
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
    if ((BonusCabinet() || GbTable()) && sTableModel && bit == COVER_FLOOR)
        return true; /* Bonus cabinets include their own floor, and so does the Game Boy's. */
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

/* The shells meet along local Y. */
enum BallPart { BALL_WHOLE, BALL_LID, BALL_CUP };
static bool BuildBall(Mesh *mesh, enum BallPart part)
{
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
    const unsigned segments = 24, steps = 8;
    const unsigned latchRings = sizeof(latch) / sizeof(latch[0]);
    const unsigned shellRings = 2 * (steps + 2);
    bool half = part == BALL_LID || part == BALL_CUP;
    const unsigned rings = (half ? shellRings / 2 + 1 : shellRings) + (part == BALL_CUP ? 0 : latchRings);

    if (!MeshAlloc(mesh, rings * segments + 2, rings * segments * 6))
        return false;
    Colour(255, 255, 255);
    unsigned start = part == BALL_CUP ? shellRings / 2 : 0;
    unsigned end = part == BALL_LID ? shellRings / 2 : shellRings;
    for (unsigned row = start; row < end; row++)
    {
        float angle, size = BALL_RADIUS;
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

static NxGfxTexture *sWhite, *sFloorTex, *sRampTex, *sRampMaskTex, *sShapeTex, *sModelTopTex, *sModelRampTex, *sShopTex;
static NxGfxTexture *sFloorDetails, *sFieldInserts;
static NxGfxTexture *sLayerTex[2], *sOverlayTex, *sAtlasTex;
enum { GRIP_STEPS = 6 };
/* The overlay's BG0 alone (the HUD row and the machine's display: no screen
 * sprite runs into them) and its sprites alone (their rows below the
 * picture: panels rising from the GBA screen's bottom). */
static NxGfxTexture *sOverlayHudTex, *sOverlayLowTex, *sLensTex;
// The same six pieces form a cup, close around the ball, then fly apart.
// Each sector shares its jagged edges with its neighbours until the first hit.
static Mesh sIceTrap[9];

// Kyogre's intro lights four 32x24 pieces of rock, one under each crystal
// (gKyogreIntroCrystalGroundSpriteSet). Their centres, in board pixels.
static const float kGroundLights[4][2] = {{228, 72}, {8, 88}, {236, 192}, {22, 224}};
static Mesh sGroundGlow;

// 1 at the middle of a lit piece .. 0 where its light ends.
static float GroundFall(const Vertex *v)
{
    float light = 0;
    for (unsigned i = 0; i < 4; i++)
    {
        float dx = (v->x - kGroundLights[i][0]) / 24, dy = (v->y - kGroundLights[i][1]) / 19;
        light = fmaxf(light, 1 - (dx * dx + dy * dy));
    }
    return light * light * (3 - 2 * light);
}

// The shore's own triangles around the crystals, black away from them: drawn
// over the shore they add its painting where the light falls.
static bool BuildGroundGlow(Mesh *mesh, const Mesh *shore)
{
    unsigned count = 0;
    for (unsigned pass = 0; pass < 2; pass++)
    {
        if (pass == 1 && !MeshAlloc(mesh, count, count))
            return false;
        for (unsigned t = 0; t < shore->indexCount; t += 3)
        {
            const Vertex *v[3];
            float light[3];
            for (unsigned k = 0; k < 3; k++)
            {
                v[k] = &shore->vertices[shore->indices[t + k]];
                light[k] = GroundFall(v[k]);
            }
            if (light[0] + light[1] + light[2] <= 0)
                continue;
            if (pass == 0)
            {
                count += 3;
                continue;
            }
            unsigned first = mesh->vertexCount;
            for (unsigned k = 0; k < 3; k++)
            {
                unsigned c = 255 * light[k];
                Colour(c, c, c);
                Vert(mesh, v[k]->x, v[k]->y, v[k]->z, v[k]->u, v[k]->v, v[k]->nx, v[k]->ny, v[k]->nz);
            }
            Tri(mesh, first, first + 1, first + 2);
        }
    }
    Colour(255, 255, 255);
    return true;
}

// The centre well pulses inwards in five seven-tick steps. The raised lip
// falls towards the shutters, leaving just the radial streaks on the last.
static Mesh sGravity[5], sCapture;
static Mesh sFxLight, sFxSolid;
static void ChargeAura(float x, float y, float z, float size, unsigned frame);

static bool BoardEffect(const NxTableActor *actor)
{
    return (actor->kind >= NX_FX_STRIKE || actor->kind == NX_ACTOR_GATE)
        && gNxSettings.pokemon3d && sFxLight.vertices && sFxSolid.vertices;
}

static void EffectStrip(Mesh *mesh, unsigned a, unsigned b)
{
    Tri(mesh, a, a + 1, b);
    Tri(mesh, b, a + 1, b + 1);
}

static bool BuildGravity(Mesh *mesh, unsigned pose)
{
    enum { SEGMENTS = 64, RAYS = 12, STEPS = 12 };
    if (!MeshAlloc(mesh, SEGMENTS * 3 + RAYS * (STEPS + 1) * 2, (SEGMENTS * 2 + RAYS * STEPS) * 6))
        return false;
    float radius = 22 - pose * 4;
    if (pose < 4)
    {
        for (int i = 0; i < SEGMENTS; i++)
        {
            float a = i * (2 * (float)M_PI / SEGMENTS);
            float x = cosf(a), y = sinf(a);
            float z = 2 + (radius - 8) * .28f;
            Colour(255, 54, 185);
            Vert(mesh, x * (radius + 1), y * (radius + 1), z, 0, 0, 0, 0, 1);
            Colour(255, 227, 255);
            Vert(mesh, x * radius, y * radius, z + .6f, 0, 0, 0, 0, 1);
            Colour(241, 57, 178);
            Vert(mesh, x * (radius - 2), y * (radius - 2), z - 1, 0, 0, 0, 0, 1);
        }
        for (int i = 0; i < SEGMENTS; i++)
            for (int j = 0; j < 2; j++)
                EffectStrip(mesh, 3 * i + j, 3 * ((i + 1) % SEGMENTS) + j);
    }
    for (int i = 0; i < RAYS; i++)
    {
        float a = i * (2 * (float)M_PI / RAYS);
        // Long, twisting streams alternate with short radial flashes.
        bool longRay = !(i & 1);
        float reach = longRay ? 27 : 21 - pose * 1.5f;
        for (int j = 0; j <= STEPS; j++)
        {
            float t = j / (float)STEPS, r = 8 + (reach - 8) * t;
            float theta = a - (longRay ? 1.18f : .45f) * t;
            float x = cosf(theta), y = sinf(theta);
            float z = 1 + t * t * (longRay ? 10 : 4);
            float w = (longRay ? 1.15f : .65f) * sinf(t * (float)M_PI);
            Colour(255 - 140 * t, 242 - 175 * t, 255);
            unsigned k = Vert(mesh, x * (r - w) + y * w * .6f, y * (r - w) - x * w * .6f, z, 0, 0, 0, 0, 1);
            Colour(255, 68 + 140 * t, 255);
            Vert(mesh, x * (r + w) - y * w * .6f, y * (r + w) + x * w * .6f, z, 0, 0, 0, 0, 1);
            if (j)
                EffectStrip(mesh, k - 2, k);
        }
    }
    Colour(255, 255, 255);
    return true;
}

enum { GRAVITY_SPARKS = 42 };
static Mesh sGravitySparks, sGravityGlow;

// Billboards in the camera's right/up plane. Keep a strong coloured edge
// around the white core so the stars read against both halves of the shell.
static void EffectStar(Mesh *mesh, float x, float y, float z, float size, float c, float s,
                        unsigned tint, bool star)
{
    static const float dx[] = {1, .707f, 0, -.707f, -1, -.707f, 0, .707f};
    static const float dy[] = {0, .707f, 1, .707f, 0, -.707f, -1, -.707f};
    Colour(255, 255, 255);
    unsigned centre = Vert(mesh, x, y, z, 0, 0, 0, 0, 1);
    Colour(tint >> 16, (tint >> 8) & 255, tint & 255);
    for (unsigned j = 0; j < 8; j++)
    {
        float r = size * (star && (j & 1) ? .26f : 1);
        float h = dy[j] * r;
        Vert(mesh, x + dx[j] * r, y - h * c, z + h * s, 0, 0, 0, 0, 1);
        Tri(mesh, centre, centre + 1 + j, centre + 1 + (j + 1) % 8);
    }
}

static void GravityParticles(float cycle)
{
    float c = cosf(CAMERA_PITCH), s = sinf(CAMERA_PITCH);
    sGravityGlow.vertexCount = sGravityGlow.indexCount = 0;
    sGravitySparks.vertexCount = sGravitySparks.indexCount = 0;
    for (int i = 0; i < GRAVITY_SPARKS; i++)
    {
        // Stagger the births. Each mote starts above the rim, accelerates
        // down a spiral and vanishes at the collar before its next lap.
        float t = cycle + i * .618034f;
        t -= floorf(t);
        // Keep the angular spacing independent of the birth stagger.
        float a = i * 1.7f + 2.7f * t * t;
        float r = 9 + (1 - t * t) * (18 + i % 7);
        float z = 1 + (1 - t) * (6 + i % 11);
        float x = r * cosf(a), y = r * sinf(a);
        float fade = fminf(1, 6 * fminf(t, 1 - t));
        bool star = i % 4 == 0;
        float size = fade * (star ? 2.8f + .8f * sinf(12 * t) : .65f + .23f * (i % 3));
        unsigned tint = i % 3 == 0 ? 0x00a7ff : i % 3 == 1 ? 0xff0774 : 0x660dff;
        EffectStar(&sGravitySparks, x, y, z, size, c, s, tint, star);
        EffectStar(&sGravityGlow, x, y, z, size * 2, c, s, 0, false);
    }
    Colour(255, 255, 255);
    Upload(&sGravitySparks, true);
    Upload(&sGravityGlow, true);
}

static void Facet(Mesh *mesh, const float *a, const float *b, const float *c, unsigned rgb)
{
    float u[3], v[3];
    for (int i = 0; i < 3; i++)
    {
        u[i] = b[i] - a[i];
        v[i] = c[i] - a[i];
    }
    float x = u[1] * v[2] - u[2] * v[1];
    float y = u[2] * v[0] - u[0] * v[2];
    float z = u[0] * v[1] - u[1] * v[0];
    float length = sqrtf(x * x + y * y + z * z);
    if (length < .001f)
        return;
    Colour(rgb >> 16, (rgb >> 8) & 255, rgb & 255);
    const float *p[] = {a, b, c};
    unsigned first = mesh->vertexCount;
    for (int i = 0; i < 3; i++)
        Vert(mesh, p[i][0], p[i][1], p[i][2], 0, 0, x / length, y / length, z / length);
    Tri(mesh, first, first + 1, first + 2);
}

static bool BuildIceTrap(Mesh *mesh, int stage)
{
    static const float radius[] = {0, 7, 11, 12, 9};
    static const float height[] = {21, 18, 12, 5, 0};
    static const float twist[] = {0, .13f, -.10f, .08f, 0};
    static const unsigned tint[] = {0xc6ffff, 0x79eaff, 0x68e4ff, 0x478bff};
    static const float spread[] = {0, 0, 0, .48f, 1.15f, 4, 10, 15, 19};
    static const float size[] = {1, 1, 1, 1, 1, .83f, .56f, .33f, .16f};
    // Six wedges, each with sixteen outside triangles and eight cut faces.
    if (!MeshAlloc(mesh, 6 * 24 * 3, 6 * 24 * 3))
        return false;
    for (int k = 0; k < 6; k++)
    {
        float angle = (k + .32f) * (float)M_PI / 3;
        float p[5][3][3], scale = size[stage];
        float offset = spread[stage] + 8 * (1 - scale);
        for (int r = 0; r < 5; r++)
        {
            for (int j = 0; j < 3; j++)
            {
                float a = angle + (j - 1) * (float)M_PI / 6 + twist[r];
                float h = height[r] + (j == 1 && r == 1 ? (k % 3 == 1 ? 6 : 2) : 0);
                if (stage < 2)
                    h *= (stage ? .89f : .57f) * (j == 1 ? 1.30f : .76f);
                float reach = stage < 2 && r == 2 ? 9 : radius[r];
                p[r][j][0] = offset * cosf(angle) + scale * reach * cosf(a);
                p[r][j][1] = offset * sinf(angle) + scale * reach * sinf(a);
                p[r][j][2] = scale * h + (1 - scale) * (k % 3 + 2);
            }
        }
        for (int r = stage < 2 ? 2 : 0; r < 4; r++)
        {
            for (int j = 0; j < 2; j++)
            {
                Facet(mesh, p[r][j], p[r + 1][j], p[r + 1][j + 1], tint[r]);
                Facet(mesh, p[r][j], p[r + 1][j + 1], p[r][j + 1], j ? 0xffffff : 0x82ebff);
            }
            if (stage >= 3)
            {
                Facet(mesh, p[r][0], p[4][1], p[r + 1][0], 0x144eac);
                Facet(mesh, p[r][2], p[r + 1][2], p[4][1], 0x2674cc);
            }
        }
    }
    Colour(255, 255, 255);
    return true;
}

// Original folded blades and five-petal flowers. Local +Y faces the player.
// The ridge splits the blade into a sunlit fold and a darker return.
enum { PLANT_POSES = 3 };
static Mesh sPlants[4 * PLANT_POSES];

static void Blade(Mesh *mesh, float x, float y, float dx, float dy, float h, float w)
{
    float tip[] = {x + dx, y + dy, h};
    float row[3][3][3];
    for (int i = 0; i < 3; i++)
    {
        float t = i * .36f;
        for (int j = 0; j < 3; j++)
        {
            row[i][j][0] = x + dx * t * t + (j - 1) * w * (i == 2 ? .65f : 1);
            row[i][j][1] = y + dy * t - t * t + (j == 1 ? w * .5f : 0);
            row[i][j][2] = h * t - .15f;
        }
    }
    for (int j = 0; j < 2; j++)
    {
        for (int i = 0; i < 2; i++)
        {
            unsigned tint = j ? (i ? 0x21cf0c : 0x08731a) : (i ? 0x55f40c : 0x28c20a);
            Facet(mesh, row[i][j], row[i + 1][j], row[i][j + 1], tint);
            Facet(mesh, row[i][j + 1], row[i + 1][j], row[i + 1][j + 1], tint);
        }
        Facet(mesh, row[2][j], tip, row[2][j + 1], j ? 0x32e509 : 0x78ff13);
    }
}

// A shallow dome on a plane tilted towards the flippers.
static void FlowerDisc(Mesh *mesh, float x, float y, float z, float r, unsigned rim, unsigned face)
{
    float top[] = {x, y + .6f * r, z + .8f * r}, back[] = {x, y - .3f * r, z - .4f * r};
    float ring[8][3];
    for (int i = 0; i < 8; i++)
    {
        float a = i * .78539816f;
        ring[i][0] = x + r * cosf(a);
        ring[i][1] = y + .8f * r * sinf(a);
        ring[i][2] = z - .6f * r * sinf(a);
    }
    for (int i = 0; i < 8; i++)
    {
        Facet(mesh, top, ring[i], ring[(i + 1) % 8], face);
        Facet(mesh, back, ring[(i + 1) % 8], ring[i], rim);
    }
}

static void Blossom(Mesh *mesh, float x, float y, float h, bool pink)
{
    Blade(mesh, x, y, 0, 0, h + 1, 1.4f);
    Blade(mesh, x, y, -6, -2, 8, 2.8f);
    Blade(mesh, x, y, 6, 1, 6, 2.4f);
    Blade(mesh, x, y, -3, 5, 5, 2.1f);
    for (int i = 0; i < 5; i++)
    {
        float a = i * 1.256637f - 1.57f;
        FlowerDisc(mesh, x + 3.8f * cosf(a), y + 3 * sinf(a), h - 2.3f * sinf(a), 2.65f,
                   0xab1658, pink ? 0xff45c6 : 0xf62374);
    }
    FlowerDisc(mesh, x, y + 1, h + 1.3f, 2.1f, 0xef7814, 0xffda39);
}

static bool BuildPlant(Mesh *mesh, int index)
{
    int flowers = index / PLANT_POSES, pose = index % PLANT_POSES;
    // Ten triangles per blade, sixteen per dome.
    int vertices = 3 * (flowers ? flowers * (4 * 10 + 6 * 16) : 15 * 10);
    if (!MeshAlloc(mesh, vertices, vertices))
        return false;
    if (!flowers)
    {
        for (int i = -2; i <= 2; i++)
        {
            float x = 4.5f * i;
            Blade(mesh, x, -3, i * 2.8f + 1, -2, 21 - i * i, 3.2f);
            Blade(mesh, x, 0, i * 2.4f - 2, 0, 15 + (i & 1) * 3, 3.5f);
            Blade(mesh, x, 2, i * 2 + 1, 3, 12 - i * i, 3);
        }
    }
    else if (flowers == 1)
        Blossom(mesh, -1, 0, 14, false);
    else if (flowers == 2)
    {
        Blossom(mesh, -5, 0, 12, false);
        Blossom(mesh, 5, -2, 15, true);
    }
    else
    {
        Blossom(mesh, -3, -7, 18, true);
        Blossom(mesh, 3, -4, 14, false);
        Blossom(mesh, 0, 1, 9, true);
    }
    // Bake the sway about the roots. Normals take the inverse transpose
    // of the shear so the facets keep their lighting in the table shader.
    float lean = (pose == 1 ? 1 : pose == 2 ? -1 : 0) * (flowers ? .08f : .14f);
    for (unsigned i = 0; i < mesh->vertexCount; i++)
    {
        Vertex *v = &mesh->vertices[i];
        v->x += lean * v->z;
        v->nz -= lean * v->nx;
        float len = sqrtf(v->nx * v->nx + v->ny * v->ny + v->nz * v->nz);
        v->nx /= len;
        v->ny /= len;
        v->nz /= len;
    }
    Colour(255, 255, 255);
    return true;
}

static Mesh sBoulders[3];
static Mesh sCanopy, sNet, sCrystals, sIndicator, sMultiplier, sPlunger, sHand, sFingers[GRIP_STEPS + 1], sSocket;
static Mesh sModelTops, sModelSides, sModelRampTops, sModelLiveTops, sRamps, sRampSides, sFloorTops, sWallTops,
    sCabinetTops, sFaces, sWalls, sBall, sLid, sCup, sShadow;
static Mesh sFlipper[11], sShopLeaves[2], sShop, sShopSign, sSling[5];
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
#ifdef GBRED_MODEL_MACHINE
    if (GbTable() && sTableModel)
        return true;
#endif
    if (GbBonusTable() && sTableModel)
        return true;
    return false;
}

/* The diagonal band between the two posts kicks out towards the ball
 * and settles back. This is purely visual: the GBA already gave the
 * ball its impulse. Mirror the same local mesh for the right side. */
static bool BuildSling(Mesh *mesh, unsigned remaining)
{
    static const float kick[] = {0, 0.6f, 2.4f, 4.1f, 1.7f};
    const float h = HasMachine() ? 7.5f : sData->wallHeight;
    const bool ruby = sTable == 0 || GbTable();
    /* Its ends, the band's way and its side towards the ball. */
    const bool gb = GbTable();
    const float x0 = gb ? 62.2f : 68.7f, y0 = gb ? 334.5f : 343, dx = gb ? 14.8f : 18.6f, dy = gb ? 29.6f : 28;
    const float sideX = gb ? .891f : .835f, sideY = gb ? -.454f : -.55f;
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
        static const float gbCap[][2] = {{60.4f, 336.6f}, {61.6f, 336.2f}, {76.4f, 364.0f}, {74.6f, 363.4f}, {60.6f, 351.6f}, {60.2f, 344.0f}};
        const float (*shape)[2] = gb ? gbCap : cap;
        Colour(255, ruby ? 218 : 255, ruby ? 153 : 255);
        for (unsigned i = 0; i < 6; i++)
            Vert(mesh, shape[i][0], shape[i][1], h + .18f, 0, 0, 0, 0, 1);
        for (unsigned i = 1; i < 5; i++)
            Tri(mesh, 0, i, i + 1);
    }
    if (remaining)
        Colour(ruby ? 255 : 96, ruby ? 147 : 255, ruby ? 12 : 168);
    else if (GbBlueTable()) /* white, as the old table's edge */
        Colour(246, 252, 248);
    else if (ruby)
        Colour(201, 12, 57);
    else
        Colour(5, 159, 60);
    for (unsigned i = 0; i <= SPANS; i++)
    {
        /* (The Red table's has no posts to end in: it is rounded off.) */
        float t = (float)i / SPANS;
        if (gb && (i == 1 || i == SPANS - 1))
            t = i == 1 ? .035f : .965f;
        float bow = kick[remaining] * 4 * t * (1 - t);
        float thick = gb && (i == 0 || i == SPANS) ? .05f : 1;
        float x = x0 + dx * t + sideX * bow, y = y0 + dy * t + sideY * bow;
        for (unsigned j = 0; j < SIDES; j++)
        {
            float a = 2 * (float)M_PI * j / SIDES;
            float nx = sideX * cosf(a), ny = sideY * cosf(a), nz = sinf(a);
            Vert(mesh, x + nx * thick, y + ny * thick, h - 1.65f + nz * 1.4f * thick, 0, 0, nx, ny, nz);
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

/* Sapphire's television over its shop stands before the rail behind it: while
 * the evolution's item is on that rail, one sees through it. Its triangles
 * go last in the sides' mesh, and its picture is drawn apart (DrawTelevision). */
enum { TELEVISION_FADE = 20, TELEVISION_BIAS = 1024 }; // frames; depth
#define TELEVISION_CLEAR .6f
static struct { unsigned first, picture; float clear; } sTelevision;

static void PartTelevision(Mesh *mesh)
{
    uint32_t *own = malloc(mesh->indexCount * sizeof(*own));
    unsigned out = 0, count = 0;
    sTelevision.first = mesh->indexCount;
    if (!own)
        return;
    for (unsigned i = 0; i < mesh->indexCount; i += 3)
    {
        bool sign = true, stand = true;
        float top = 0;
        for (unsigned j = 0; j < 3; j++)
        {
            const Vertex *v = &mesh->vertices[mesh->indices[i + j]];
            sign = sign && v->x > 5 && v->x < 98 && v->y > 105 && v->y < 182 && v->z > 48;
            stand = stand && v->x > 36 && v->x < 71 && v->y > 140 && v->y < 182 && v->z > 21.9f;
            top = fmaxf(top, v->z);
        }
        stand = stand && top > 22.5f; // not the shop's own top, below it
        for (unsigned j = 0; j < 3; j++)
            if (sign || stand)
                own[count++] = mesh->indices[i + j];
            else
                mesh->indices[out++] = mesh->indices[i + j];
    }
    memcpy(mesh->indices + out, own, count * sizeof(*own));
    sTelevision.first = out;
    free(own);
}

#include "nx_hands.h"

static bool BuildLauncher(void)
{
    static const Section stem[] = {{0, -61, 0, 4.6f, 4.6f}, {0, -8, 0, 4.6f, 4.6f}};
    static const Section knob[] = {{0, -11, 0, 5, 5}, {0, -9, 0, 14, 14}, {0, -5, 0, 16, 16},
                                   {0, 4, 0, 16, 16}, {0, 9, 0, 12, 12},  {0, 10, 0, 0, 0}};
    static const Section mount[] = {{0, -36, 0, 20, 20}, {0, -32, 0, 20, 20}, {0, -27, 0, 14, 14}, {0, -26, 0, 5, 5}};

    if (!MeshAlloc(&sPlunger, 128, 768) || !MeshAlloc(&sSocket, 64, 384))
        return false;
    SWEEP(&sSocket, mount, 16, 0x8899BA);
    SWEEP(&sPlunger, stem, 10, 0xC6D9EE);
    SWEEP(&sPlunger, knob, 16, 0xE50D32);
    Colour(255, 255, 255);
    Upload(&sSocket, false);
    Upload(&sPlunger, false);
    return true;
}

/* The player's hand (the settings'), made when it changes. */
static int sHandMade = -1;

static void MakeHand(void)
{
    int item = gNxSettings.hand >= 0 && gNxSettings.hand < NX_HAND_COUNT ? gNxSettings.hand : NX_HAND_TODAY;

    if (item == sHandMade)
        return;
    sHandMade = item;
    MeshFree(&sHand);
    for (unsigned i = 0; i <= GRIP_STEPS; i++)
        MeshFree(&sFingers[i]);
    if (!BuildHand(item, &sHand, sFingers))
        sHandParts = 0; /* (no memory: the plunger moves alone) */
}
#undef SWEEP

/* Actors' sprites, composed per frame into an atlas, and the quads showing
 * them (rebuilt per frame). */
#define ATLAS_SIZE 512
#define ACTOR_MAX_SIZE 256 /* the ball saver's banner: two 128-pixel double-size sprites */
static uint32_t sAtlas[ATLAS_SIZE * ATLAS_SIZE];
static Mesh sBillboards, sDecals, sFront, sLeds, sLedBars;
static Mesh sBackLeds; /* the same on the machine's backglass */
enum { LED_WIDTH = 48, LED_HEIGHT = 32 };

/* The machine's backglass (led.py's panel of 106 x 64 dots, in the model's
 * picture): where a dot is on the table, from the model's own triangles. */
enum { BACKGLASS_WIDTH = 106, BACKGLASS_HEIGHT = 64 };
static bool sBackglassFound;
static float sBackglassAt[3][3]; /* its first corner, a dot across, a dot down */

static void FindBackglass(const float (*tris)[3][8], unsigned count)
{
    for (unsigned t = 0; t < count && !sBackglassFound; t++)
    {
        float g[3][2];
        bool in = true;
        for (int k = 0; k < 3; k++)
        {
            const float *v = tris[t][k];
            float x = v[3] * 512, y = (1 - v[4]) * 1024;
            in &= v[2] > 80 && x > -.5f && x < 200.5f && y > 899.5f && y < 1020.5f;
            g[k][0] = (x - .625f) / 1.875f, g[k][1] = (y - 900) / 1.875f;
        }
        float ax = g[1][0] - g[0][0], ay = g[1][1] - g[0][1], bx = g[2][0] - g[0][0], by = g[2][1] - g[0][1];
        float det = ax * by - ay * bx;
        if (!in || fabsf(det) < 1)
            continue;
        for (int i = 0; i < 3; i++)
        {
            float a = tris[t][1][i] - tris[t][0][i], b = tris[t][2][i] - tris[t][0][i];
            sBackglassAt[1][i] = (a * by - b * ay) / det;
            sBackglassAt[2][i] = (b * ax - a * bx) / det;
            sBackglassAt[0][i] = tris[t][0][i] - g[0][0] * sBackglassAt[1][i] - g[0][1] * sBackglassAt[2][i];
        }
        sBackglassFound = true;
    }
}

static void BackglassPoint(float x, float y, float out[3])
{
    for (int i = 0; i < 3; i++)
        out[i] = sBackglassAt[0][i] + x * sBackglassAt[1][i] + y * sBackglassAt[2][i];
}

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
/* What NxTable_Covered said of the next picture. */
static struct
{
    bool on;
    float part[4];
} sCovered;

void NxTable_Covered(const float part[4])
{
    sCovered.on = part != NULL;
    if (part != NULL)
        memcpy(sCovered.part, part, sizeof(sCovered.part));
}

/* The scene's depth at its nearest under what covers it: nothing drawn
 * there passes the depth test, so the GPU shades none of it. */
static void HideCovered(int width, int height)
{
    /* Two pixels in: the scene is scaled to the picture smoothly. */
    int x0 = (int)ceilf(sCovered.part[0] * width) + 2, x1 = (int)floorf(sCovered.part[2] * width) - 2;
    int y0 = (int)ceilf((1 - sCovered.part[3]) * height) + 2, y1 = (int)floorf((1 - sCovered.part[1]) * height) - 2;

    if (sCoverOn && x0 < x1 && y0 < y1)
    {
        NxGfx_Scissor(true, x0, y0, x1 - x0, y1 - y0);
        NxGfx_ClearDepth(0);
        NxGfx_Scissor(false, 0, 0, 0, 0);
    }
}

#if !defined(__SWITCH__) && !defined(NX_PHONE)
static bool sDumpTextures;
#endif
/* Camera position solved per table, and where the table's top edge is in
 * the image. */
static float sEyeY, sEyeZ, sTopV;
static float sStageTop, sStageBottom; /* image rows of what the camera centres (SolveCamera) */
static float sBoardTop; /* that of the board's top: sStageTop, but with the whole machine in view */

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

static Mat4 TurnAbout(int axis, float angle)
{
    Mat4 m = Scaling(1, 1, 1);
    int a = (axis + 1) % 3, b = (axis + 2) % 3;
    m.m[4 * a + a] = m.m[4 * b + b] = cosf(angle);
    m.m[4 * a + b] = sinf(angle);
    m.m[4 * b + a] = -m.m[4 * a + b];
    return m;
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
    float n = NEAR_PLANE, f = gNxSettings.background == NX_BG_LITTLEROOT ? 18000.0f : FAR_PLANE;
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
static int sViewWidth, sViewHeight; /* the picture it was last drawn to (NxTable_BoardToScreen) */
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
static void SolveCamera(float length)
{
    float topY = 0, topZ = sData->cabinetHeight, bottomY = length, bottomZ = 0;
    float s = sinf(CAMERA_PITCH), c = cosf(CAMERA_PITCH), v;
    float targetTop = -IMAGE_HALF_HEIGHT + 6, targetBottom = IMAGE_HALF_HEIGHT - 4;
    float near = 50, far = 5000;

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
    /* What is centred on the screen, on every table: from the top point to
     * the front bar's lower edge. A main table's bottom point is further
     * down, on the machine's front; a bonus board's is the bar itself. */
    sStageTop = targetTop, sStageBottom = targetBottom;
    if (HasMachine() && !BonusCabinet())
        ProjectPoint(sEyeY, sEyeZ, 485, 30, &sStageBottom);
    sBoardTop = sStageTop;
    if (HasMachine() && gNxSettings.view == NX_VIEW_MACHINE)
        ProjectPoint(sEyeY, sEyeZ, BonusCabinet() ? -22 : -24, BonusCabinet() ? 86 : 24, &sBoardTop);
}

/* The image row at the screen's middle, for a window half high: the table's
 * middle; once it is zoomed past the screen's height, its near end stays in
 * sight, with the flippers. */
static float CentreRow(float half)
{
    float bottom = sStageBottom + (IMAGE_HALF_HEIGHT - 236);

    return fmaxf((sStageTop + sStageBottom) / 2, bottom - half);
}

/* The rows the middle of a window half high may have with nothing past the
 * board's ends in it. Returns how far apart they are: 0 when the whole board
 * is in the window, and the view does not follow the ball. The lower one is
 * CentreRow's as soon as they part, so the view starts to follow from where
 * it was. */
static float FollowRange(float half, float *lo, float *hi)
{
    *lo = sBoardTop - 4 + half, *hi = sStageBottom + (IMAGE_HALF_HEIGHT - 236) - half;
    return sFollow.on > 0 ? fmaxf(0, *hi - *lo) : 0;
}

/* How far the ball's view has taken over from the still one (the height the
 * player set): all of it a little past the zoom where it starts. */
static float FollowWeight(float range)
{
    float t = fminf(1, range / 40);

    return t * t * (3 - 2 * t) * sFollow.on;
}

/* The row at the middle of the window. */
static float ViewRow(float half)
{
    float lo, hi, range = FollowRange(half, &lo, &hi);

    return range > 0 ? CentreRow(half) + sFollow.on * (lo + range * sFollow.at - CentreRow(half)) : CentreRow(half);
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

/* How much of the window a level rectangle of the table covers (0 to 1): the
 * window's middle on the image's row middle, half high and wide to each side. */
static float Cover(float left, float right, float far, float near, float z, float middle, float half, float wide)
{
    enum { ROWS = 24 };
    float s = sinf(CAMERA_PITCH), c = cosf(CAMERA_PITCH), covered = 0, top, bottom;

    if (!ProjectPoint(sEyeY, sEyeZ, far, z, &top))
        return 0;
    if (!ProjectPoint(sEyeY, sEyeZ, near, z, &bottom))
        bottom = middle + half;
    top = fmaxf(top, middle - half), bottom = fminf(bottom, middle + half);
    if (bottom <= top)
        return 0;
    for (int i = 0; i < ROWS; i++)
    {
        /* The depth, along the view, where this row meets the rectangle. */
        float row = top + (bottom - top) * (i + .5f) / ROWS;
        float depth = (sEyeZ - z) / (c + s * row / CAMERA_FOCAL);
        float scale = CAMERA_FOCAL / fmaxf(1, depth);

        covered += fmaxf(0, fminf(wide, (right - BOARD_WIDTH / 2) * scale) - fmaxf(-wide, (left - BOARD_WIDTH / 2) * scale));
    }
    return covered / ROWS * (bottom - top) / (4 * half * wide);
}

/* How much of the board the window leaves out, for the view to go sideways too:
 * past its ends, or on a narrow screen its sides. A main table's may be cut
 * at a zoom of 1 already, where the view stays still. */
static float LeftOut(float zoom)
{
    float lo, hi, range = FollowRange(IMAGE_HALF_HEIGHT / zoom, &lo, &hi);

    if (sFollow.on > 0)
    {
        float distance = (sEyeY - (OnBonusBoard() ? BonusLength() : 400)) * sinf(CAMERA_PITCH) + sEyeZ * cosf(CAMERA_PITCH);
        float side = fminf(CAMERA_FOCAL * BONUS_HALF_WIDTH / distance, sImageHalfWidth / BaseZoom());

        range = fmaxf(range, side - sImageHalfWidth / zoom - .01f);
    }
    return range;
}

/* Whether the stick looks away from the ball, instead of setting the height. */
static bool Following(void)
{
    float lo, hi;

    return gNxSettings.followBall && FollowRange(IMAGE_HALF_HEIGHT / (sZoomTarget * BaseZoom()), &lo, &hi) > 0;
}

/* The view after the ball, once a frame: a spring without bounce towards the
 * row the game says (followY: the ball's, ahead of it as it falls), which has
 * to leave a band around the middle before the view moves. The ends come last,
 * so a ball near them leaves the view still, with the flippers in it. */
static void UpdateFollow(const NxTableState *state, bool entered)
{
    float half = IMAGE_HALF_HEIGHT / (sZoom * BaseZoom()), lo, hi, row;
    float range = FollowRange(half, &lo, &hi), band = half * (gNxSettings.reduceMotion ? .3f : .08f);
    const float pull = .18f;

    if (!ProjectPoint(sEyeY, sEyeZ, state->followY, 0, &row))
        return;
    if (entered)
        sFollow.on = gNxSettings.followBall;
    else
        sFollow.on = gNxSettings.followBall ? fminf(1, sFollow.on + .05f) : fmaxf(0, sFollow.on - .05f);
    sFollow.held = entered ? row : fminf(row + band, fmaxf(row - band, sFollow.held));
    float goal = fminf(1, fmaxf(0, (sFollow.held + sLook * .25f * half - lo) / fmaxf(1, range)));
    if (entered)
    {
        sFollow.at = goal, sFollow.speed = 0;
        sFollow.glance = sFollow.glanceTarget = 0;
    }
    sFollow.speed += pull * pull * (goal - sFollow.at) - 2 * pull * sFollow.speed;
    sFollow.at += sFollow.speed;
    /* Still at last: a room is drawn anew for any other view. */
    if (fabsf(goal - sFollow.at) * range < .1f && fabsf(sFollow.speed) * range < .05f)
        sFollow.at = goal, sFollow.speed = 0;
    sFollow.at = fminf(1, fmaxf(0, sFollow.at));

    /* Sideways, only as far as it takes to keep the ball off the edges. */
    float x = state->ball.x - BOARD_WIDTH / 2, step = x - sFollow.ballX;
    float distance = (sEyeY - state->ball.y) * sinf(CAMERA_PITCH) + sEyeZ * cosf(CAMERA_PITCH);
    float wide = sImageHalfWidth / (sZoom * BaseZoom()), inner = fmaxf(.4f * wide, wide - 45);
    sFollow.ballX = x;
    sFollow.ballSpeed += ((entered || fabsf(step) > 20 ? 0 : step) - sFollow.ballSpeed) * .15f;
    x = (x + 12 * sFollow.ballSpeed) * CAMERA_FOCAL / fmaxf(1, distance);
    float sideGoal = x > inner ? x - inner : x < -inner ? x + inner : 0;
    if (entered)
        sFollow.side = sideGoal, sFollow.sideSpeed = 0;
    sFollow.sideSpeed += pull * pull * (sideGoal - sFollow.side) - 2 * pull * sFollow.sideSpeed;
    sFollow.side += sFollow.sideSpeed;
    if (fabsf(sideGoal - sFollow.side) < .1f && fabsf(sFollow.sideSpeed) < .05f)
        sFollow.side = sideGoal, sFollow.sideSpeed = 0;

    if (sFollow.glanceFrames > 0 && Following())
        sFollow.glanceFrames--;
    else
        sFollow.glanceTarget = 0;
    float d = sFollow.glanceTarget - sFollow.glance;
    sFollow.glance += fabsf(d) > .001f ? d * .15f : d;
}

static float Smoother(float t)
{
    t = fminf(1, fmaxf(0, t));
    return t * t * t * (t * (t * 6 - 15) + 10);
}

static float Mix(float a, float b, float t)
{
    return a + (b - a) * t;
}

static float sFlightTurn = 1; /* NxTable_SetFlightTurn */

void NxTable_SetFlightTurn(float turn)
{
    sFlightTurn = turn;
}

/*
 * The flight over the table while the board's opening wait lasts (left, 1 at
 * its start .. 0 when play begins). It starts low by the machine's front left
 * corner, looking up the playfield at the backbox, then swings round to the
 * middle while it climbs and pulls back, and lands on the play camera (eye,
 * target, up and the image window [u0, u1] x [v0, v1] as given) with no
 * speed left: every part eases to a stop, so the last frames are the play
 * camera's own. It turns about a focus, the point of the table the play
 * camera looks at: its bearing, elevation and distance from there, and the
 * focus itself, run from the start's to the play camera's. The bonus boards,
 * smaller and with their Pokémon arriving at the top, turn less and look at
 * that end.
 */
static void FlyCamera(float left, float eye[3], float target[3], float up[3], float *u0, float *u1, float *v0,
                      float *v1)
{
    float t = 1 - left, s = sinf(CAMERA_PITCH), c = cosf(CAMERA_PITCH);
    float turn = Smoother(t / .85f), move = Smoother(t);
    float bearing0, elevation0, distance0, start[3], focus[3];
    /* The play camera's focus, where its axis meets the table, and its
     * distance from there. */
    float d0 = eye[2] / c, end[3] = {eye[0], eye[1] - s * d0, 0};

    if (OnBonusBoard())
    {
        start[0] = BOARD_WIDTH / 2, start[1] = BonusLength() * .3f, start[2] = 10;
        bearing0 = -.45f, elevation0 = .55f, distance0 = d0 * .7f;
    }
    else
    {
        start[0] = BOARD_WIDTH / 2, start[1] = HasMachine() ? 120 : 150, start[2] = HasMachine() ? 70 : 20;
        bearing0 = -.85f, elevation0 = .26f, distance0 = d0 * .62f;
    }
    bool village = gNxSettings.background == NX_BG_LITTLEROOT && !OnBonusBoard();
    if (village)
    {
        /* Approach along Route 101, keeping the outer forest out of the opening shot. */
        start[1] = -245;
        start[2] = -185;
        bearing0 = -.10f;
        elevation0 = .69f;
        distance0 = 3550;
    }
    else
    {
        /* Pull back in portrait except in Littleroot, where that would reveal all of Oldale. */
        distance0 *= powf(fmaxf(1, IMAGE_HALF_HEIGHT * 16 / 9 / sImageHalfWidth), .8f);
    }
    bearing0 *= sFlightTurn;
    /* Bearing 0 is the play camera's: from the focus towards the player. */
    float bearing = Mix(bearing0, 0, turn), elevation = Mix(elevation0, (float)M_PI / 2 - CAMERA_PITCH, move);
    float distance = Mix(distance0, d0, move);
    if (village)
        distance = distance0 * powf(d0 / distance0, move);
    for (int i = 0; i < 3; i++)
        focus[i] = Mix(start[i], end[i], village ? Smoother(t / .68f) : move);
    eye[0] = focus[0] + sinf(bearing) * cosf(elevation) * distance;
    eye[1] = focus[1] + cosf(bearing) * cosf(elevation) * distance;
    eye[2] = focus[2] + sinf(elevation) * distance;
    memcpy(target, focus, sizeof(focus));
    /* Up: the world's, turned into the play camera's by the end (LookAt
     * squares it to the view either way). */
    up[0] = 0, up[1] = Mix(0, -c, move), up[2] = Mix(1, s, move);
    /* The image window: centred at the start, the play camera's at the end. */
    *u0 = Mix(-sImageHalfWidth, *u0, move), *u1 = Mix(sImageHalfWidth, *u1, move);
    *v0 = Mix(-IMAGE_HALF_HEIGHT, *v0, move), *v1 = Mix(IMAGE_HALF_HEIGHT, *v1, move);
}

static float sHandUnits, sHandX, sHandY; /* NxTable_SetHandView */

void NxTable_SetHandView(float units, float x, float y)
{
    sHandUnits = units, sHandX = x, sHandY = y;
}

/* The image's window around the hand on the plunger. */
static Mat4 HandProjection(float w, float h)
{
    float y = HasMachine() ? 531 : 520, z = HasMachine() ? -10 : 12;
    float distance = (sEyeY - y) * sinf(CAMERA_PITCH) + (sEyeZ - z) * cosf(CAMERA_PITCH);
    float scale = CAMERA_FOCAL / distance, high = sHandUnits * scale, wide = high * w / h, v = 0;
    float u = -(245 - BOARD_WIDTH / 2) * scale; /* (the image is mirrored: LookAt) */

    ProjectPoint(sEyeY, sEyeZ, y, z, &v);
    u += sHandX * wide, v -= sHandY * high;
    return WindowProjection(u - wide, u + wide, v - high, v + high);
}

static void SetCamera(const NxTableState *state)
{
    float s = sinf(CAMERA_PITCH), c = cosf(CAMERA_PITCH);
    float eye[3] = {BOARD_WIDTH / 2, sEyeY, sEyeZ};
    float target[3] = {BOARD_WIDTH / 2, sEyeY - s * 100, sEyeZ - c * 100};
    float up[3] = {0, -c, s};
    Mat4 view = LookAt(eye, target, up);
    float h = IMAGE_HALF_HEIGHT, w = sImageHalfWidth;
    /* The zoomed image's window: how far in, and the row at its middle. */
    float zoom = sZoom * BaseZoom(), middle = ViewRow(h / zoom);
    float side = FollowWeight(2.5f * LeftOut(zoom)) * sFollow.side;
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
            fit = fminf(fit, 2 * h / (2 * h + .75f * fmaxf(0, v - h)));
            side *= 1 - f;
            zoom += f * (fminf(sZoom, fmaxf(.4f, fit)) - sZoom);
            middle = ViewRow(h / zoom);
            middle += f * fmaxf(0, v - h / zoom - middle);
        }
    }
    float lo, hi, range = FollowRange(h / zoom, &lo, &hi);
    middle += (range > 0 ? 1 - FollowWeight(range) : 1) * sLook * LOOK_RANGE * h / zoom;
    if (sFollow.glance != 0)
    {
        /* As far as the still view looks, or to the board's end. */
        float away = sFollow.glance < 0 ? middle - lo : hi - middle;
        middle += sFollow.glance * fmaxf(range > 0 ? away : 0, LOOK_RANGE * h / zoom);
    }
    /* (The image is mirrored: LookAt.) */
    float u0 = -side - w / zoom, u1 = -side + w / zoom, v0 = middle - h / zoom, v1 = middle + h / zoom;
    Mat4 projection = WindowProjection(u0, u1, v0, v1);

    if (sHandUnits > 0)
        projection = HandProjection(w, h);
    if (state->intro > 0 && !gNxSettings.reduceMotion)
    {
        FlyCamera(state->intro, eye, target, up, &u0, &u1, &v0, &v1);
        view = LookAt(eye, target, up);
        projection = WindowProjection(u0, u1, v0, v1);
    }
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
/* Scenes taller than this get the frame art at 4x and, off the Switch, a
 * 4096 shadow map (2048 up to it). The Switch keeps 2x up to its docked 1080p,
 * with a shadow map of 1024 docked and 768 in the hand: about 2 ms a frame
 * there, hardly seen from a TV's distance. */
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
    float dir[2][4] = {{radius / (float)NxGfx_TextureWidth(tex[0]), 0, 0, 0},
                       {0, radius / (float)NxGfx_TextureHeight(tex[1]), 0, 0}};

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
static float sLightsBox[MAX_LIGHTS][4]; /* where each piece's looks are: x0, y0, x1, y1 (board) */

static NxGfxTexture *sSaver, *sSaverDepth;
static const float kSaverBox[4] = {100, 358.5f, 145, 385.5f}; /* its picture, among the lamps */
static void PrepareSaver(void);
static void DrawFlat(NxGfxTexture *texture, NxGfxBlend blend, float x, float y, float w, float h, int width,
                     int height, float u0, float v0, float u1, float v1, float r, float g, float b, float a);

static void FreeLights(void)
{
    DeleteTexture(&sSaver);
    DeleteTexture(&sSaverDepth);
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
    for (unsigned i = 0; i < sLights->pieceCount; i++)
    {
        const BoardLightPiece *piece = &sLights->pieces[i];
        bool saver = i == (sTable == 0 ? RUBY_LIGHTS_SAVER : SAPPHIRE_LIGHTS_SAVER);
        float *box = sLightsBox[i];

        box[0] = saver ? kSaverBox[0] : 1e9f, box[1] = saver ? kSaverBox[1] : 1e9f;
        box[2] = saver ? kSaverBox[2] : -1e9f, box[3] = saver ? kSaverBox[3] : -1e9f;
        for (unsigned j = 0; j < piece->states; j++)
        {
            const BoardLightState *look = &sLights->states[piece->firstState + j];

            for (unsigned v = look->firstVertex; v < look->firstVertex + look->vertices; v++)
            {
                float p[2];

                memcpy(p, sLights->vertices + v * 12, sizeof(p));
                box[0] = fminf(box[0], p[0]), box[1] = fminf(box[1], p[1]);
                box[2] = fmaxf(box[2], p[0]), box[3] = fmaxf(box[3], p[1]);
            }
        }
    }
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
 * or (shine) how much of each shines. Only: around that piece (-1: all). */
static void DrawLightsInto(NxGfxTexture *target, bool shine, int only)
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

    int part[4] = {0, 0, NxGfx_TextureWidth(target), NxGfx_TextureHeight(target)}; /* x0, y0, x1, y1 */
    float box[4] = {-1e9f, -1e9f, 1e9f, 1e9f}; /* the same on the board */

    if (only >= 0)
    {
        /* (Whole pixels of the last mip level, which is 16 of the first at most.) */
        for (int i = 0; i < 4; i++)
        {
            float scale = (float)NxGfx_TextureWidth(target) / kLightsBox[2];
            float at = (sLightsBox[only][i] - kLightsBox[i & 1]) * scale / 16;
            int edge = (int)(i < 2 ? floorf(at - .1f) : ceilf(at + .1f)) * 16;

            part[i] = edge < 0 ? 0 : edge > part[2 + (i & 1)] ? part[2 + (i & 1)] : edge;
            box[i] = part[i] / scale + kLightsBox[i & 1];
        }
        if (part[2] <= part[0] || part[3] <= part[1])
            return;
    }
    NxGfx_SetTarget(target, NULL);
    NxGfx_Scissor(only >= 0, part[0], part[1], part[2] - part[0], part[3] - part[1]);
    NxGfx_ClearColour(0, 0, 0, 0);
    if (!shine && sSaver)
    {
        unsigned piece = sTable == 0 ? RUBY_LIGHTS_SAVER : SAPPHIRE_LIGHTS_SAVER;
        DrawFlat(sSaver, NXG_BLEND_ALPHA, kSaverBox[0] - kLightsBox[0], kLightsBox[1] + kLightsBox[3] - kSaverBox[3],
                 kSaverBox[2] - kSaverBox[0], kSaverBox[3] - kSaverBox[1], kLightsBox[2], kLightsBox[3], 0, 0, 1, 1, 1, 1, 1, sLightsShown[piece] ? .32f : 1);
    }
    NxGfx_SetProgram(NXG_PROG_FE_VECTOR);
    NxGfx_SetState(&state);
    if (!shine)
        NxGfx_SetUniforms(&u, sizeof(u));
    for (unsigned i = 0; i < sLights->pieceCount; i++)
    {
        const BoardLightState *look = &sLights->states[sLights->pieces[i].firstState + sLightsShown[i]];

        if (shine && look->glow <= 0)
            continue;
        if (sLightsBox[i][0] > box[2] || sLightsBox[i][2] < box[0] || sLightsBox[i][1] > box[3]
            || sLightsBox[i][3] < box[1])
            continue;
        /* Shine: the look's own shapes, grey as bright as it shines. */
        if (shine)
        {
            u.tint[0] = u.tint[1] = u.tint[2] = 0, u.tint[3] = look->glow;
            NxGfx_SetUniforms(&u, sizeof(u));
        }
        NxGfx_Draw(&kLightsLayout, &stream, NXG_TRIANGLES, look->firstVertex, look->vertices, 1);
    }
    NxGfx_Scissor(false, 0, 0, 0, 0);
    NxGfx_GenerateMipmapsPart(target, part[0], part[1], part[2] - part[0], part[3] - part[1]);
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

static void UpdateLights(const NxBoardFrame *frame, bool layerDrawn)
{
    bool wantOn = (sTable == 0 || (sTable == 1 && sFieldInserts))
                  && sFloorDetails != NULL && gNxSettings.remastered && sData->liveArt
                  && sLightsRef != NULL && sLightsVertices != NULL && !(sDebug & DEBUG_NO_LIGHTS);
    if (!layerDrawn && sLightsDrawn && sLightsOn == wantOn)
        return;

    bool whole = !sLightsDrawn, changed[MAX_LIGHTS];
    float area = 0;
    int width = kLightsBox[2] * LIGHTS_SCALE, height = kLightsBox[3] * LIGHTS_SCALE;

    sTrapOpening = sTable <= 1 ? TrapOpening(frame) : 0;
    sLightsOn = wantOn;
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
        changed[i] = look != sLightsShown[i];
        if (changed[i])
            area += (sLightsBox[i][2] - sLightsBox[i][0] + 5) * (sLightsBox[i][3] - sLightsBox[i][1] + 5);
        sLightsShown[i] = look;
    }
    if (sLightsArt == NULL)
    {
        sLightsArt = RenderTexture(width, height, NXG_RGBA8, 5);
        sLightsLit = RenderTexture(width / 2, height / 2, NXG_R8, 4);
        whole = true;
    }
    if (sLightsArt == NULL || sLightsLit == NULL)
    {
        sLightsOn = false;
        return;
    }
    if (!sLightsDrawn)
        PrepareSaver();
    /* A lamp or two at a time, as they blink: around them alone, since all of
     * it is 3 ms of the Switch's GPU. (Unless they are most of it.) */
#ifdef __SWITCH__
    whole |= area > kLightsBox[2] * kLightsBox[3] * .6f;
#else
    /* (GL makes all of the smaller copies again for each part.) */
    whole |= area > 0;
#endif
    for (int i = whole ? -1 : 0; i < (whole ? 0 : (int)sLights->pieceCount); i++)
        if (whole || changed[i])
        {
            DrawLightsInto(sLightsArt, false, i);
            DrawLightsInto(sLightsLit, true, i);
        }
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
                            &sWallTops, &sCabinetTops, &sFaces, &sRamps, &sRampSides, &sShop, &sShopSign};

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

/* The shadow map's size follows the scene's: off the Switch, 2048 up to
 * DETAIL_LINES (a quarter of the pixels to fill each frame) and 4096 above;
 * on the Switch, 1024 docked and 768 in the hand. */
static NxGfxTexture *sShadowTex;
static int sShadowSize;

static void LightDirection(float l[3])
{
    /* A steeper key keeps the short cabinet out of the backbox shadow. */
    float lx = -0.35f, ly = BonusCabinet() && sTableModel ? -0.15f : -0.45f, lz = 0.82f;
    float n = sqrtf(lx * lx + ly * ly + lz * lz);
    l[0] = lx / n, l[1] = ly / n, l[2] = lz / n;
}

static int sLightCamKey = -1;

/* The light's view of the table's box, fitted around it. */
static void SetLightCamera(void)
{
    int key = sTable * 4 + (HasMachine() ? 2 : 0) + (sTableModel != NULL ? 1 : 0);
    if (sLightCamKey == key)
        return;
    sLightCamKey = key;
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

    for (int i = 0; good && i < GBA_TABLES; i++)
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
    for (int i = 0; good && i < GBA_TABLES; i++)
    {
        size_t top = CabinetPixels(i, false), second = CabinetPixels(i, true);
        uint16_t *art = malloc((top + second) * 2);
        char name[24];

        snprintf(name, sizeof(name), "cabinet_%d", i);
        good = art != NULL
            && NxRomCabinets_Make(rom, i, &(NxCabinetArt){sModels[i].topTexture, sModels[i].rampTopTexture, sModels[i].backglassLogo}, art, art + top)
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
    tables = LoadEntry("tables", GBA_TABLES * sizeof(*tables));
    for (int i = 0; i < GBA_TABLES; i++)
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

static Mesh *PlantMesh(const NxTableActor *actor)
{
    if (actor->kind != NX_ACTOR_PLANT || !gNxSettings.pokemon3d)
        return NULL;
    Mesh *mesh = &sPlants[actor->tilePose[1] * PLANT_POSES + actor->tilePose[0]];
    return Uploaded(mesh) ? mesh : NULL;
}

static const Mesh *GravityMesh(const NxTableState *state)
{
    if (!gNxSettings.pokemon3d || !state->gravityActor)
        return NULL;
    const NxTableActor *actor = &state->actors[state->gravityActor - 1];
    const Mesh *mesh = &sGravity[actor->tilePose[0]];
    return Uploaded(mesh) ? mesh : NULL;
}

static bool UseIceTrap(void)
{
    return sTable == 4 && gNxSettings.pokemon3d && Uploaded(&sIceTrap[0]);
}

/* ── Ruby's shop: its sheet and its sign ─────────────────────────────────── */

#ifdef RUBY_MODEL_SHOP
/* The sign's faces are the original's pictures while the sheet has none
 * painted (SHOP_KEY there: scripts/shop_art.py). They are in the cabinet's
 * sheet (build_model.py's cabinet_art), a pixel of theirs two texels wide. */
enum { SIGN_ART_W = 128, SIGN_ART_H = 80, SIGN_ART_X = 192 };
static const short kSignArtY[2] = {580, 664};
static unsigned short sSignArt[2][SIGN_ART_H][SIGN_ART_W];

static void KeepShopSigns(const unsigned short *cabinet)
{
    for (int i = 0; i < 2; i++)
        for (int y = 0; y < SIGN_ART_H; y++)
            memcpy(sSignArt[i][y], cabinet + (kSignArtY[i] + y) * 512 + SIGN_ART_X, sizeof(sSignArt[i][y]));
}

/* Scale2x, as hd.py's. */
static void Double(const unsigned short *from, int w, int h, unsigned short *to)
{
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
        {
            unsigned short e = from[y * w + x], b = from[(y ? y - 1 : 0) * w + x],
                           s = from[(y < h - 1 ? y + 1 : y) * w + x], d = from[y * w + (x ? x - 1 : 0)],
                           f = from[y * w + (x < w - 1 ? x + 1 : x)];
            unsigned short *out = to + (2 * y * w + x) * 2;
            bool bd = b == d, bf = b == f, ds = d == s, sf = s == f;

            out[0] = bd && !bf && !ds ? d : e;
            out[1] = bf && !bd && !sf ? f : e;
            out[2 * w] = ds && !bd && !sf ? d : e;
            out[2 * w + 1] = sf && !ds && !bf ? f : e;
        }
}

static NxGfxTexture *ShopTexture(void)
{
    _Static_assert(SHOP_SIGN_SCALE == 8, "the sign's pictures are made at eight texels a pixel");
    enum { W = SIGN_ART_W, H = SIGN_ART_H };
    unsigned short *sheet = malloc(sizeof(kShopSheet) + (4 + 16) * W * H * sizeof(*sheet));
    unsigned short *twice = sheet + SHOP_SHEET * SHOP_SHEET, *art = twice + 4 * W * H;

    if (sheet == NULL)
        NxPlatform_Fatal("no memory for the shop");
    memcpy(sheet, kShopSheet, sizeof(kShopSheet));
    for (int i = 0; i < 2; i++)
    {
        Double(sSignArt[i][0], W, H, twice);
        Double(twice, 2 * W, 2 * H, art);
        for (int y = 0; y < SHOP_SIGN_H; y++)
        {
            unsigned short *row = sheet + (kShopSignAt[i][1] + y) * SHOP_SHEET + kShopSignAt[i][0];
            const unsigned short *from = art + (SHOP_SIGN_CROP_Y * SHOP_SIGN_SCALE + y) * 4 * W
                                         + SHOP_SIGN_CROP_X * SHOP_SIGN_SCALE;

            for (int x = 0; x < SHOP_SIGN_W; x++)
                if (row[x] == SHOP_KEY)
                    row[x] = from[x];
        }
    }
    NxGfxTexture *texture = ArtTexture(SHOP_SHEET, SHOP_SHEET, sheet, true, NXG_SAMPLE_MIPMAPS);
    free(sheet);
    return texture;
}

/* The sign (build_model.py's SIGN and its shop.sign: a curved oval plate
 * leaning on the eaves), with a face on each side. It turns over its long
 * axis as the original's does, always with its top coming forwards, and
 * leaves the wall by as much as it needs to pass (the original's moves too).
 * It curves with the wall only while it lies on it: flat edge on, so that it
 * comes to rest on its other face with the same shape. */
#define SIGN_POINTS 24
enum { SIGN_X, SIGN_Y, SIGN_Z, SIGN_HALF, SIGN_TALL, SIGN_DROP, SIGN_BEND, SIGN_LEAN, SIGN_THICK, SIGN_LIFT, SIGN_RIM };
#define SIGN_TURN_FRAMES 36 /* the original's last picture: the turn is over */
#define SIGN_CLEARANCE 17.0f
static bool sSignTurning;

static float Dot3(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* How far round the sign is after some of the turn's frames: seen from the
 * player's side it is edge on halfway, as the original's fourth picture, which
 * is before a quarter turn as the sign is seen from above. */
static float SignAngle(int frames)
{
    float t = fminf(1, (float)frames / SIGN_TURN_FRAMES);

    return (float)M_PI * (t - .27f * t * (1 - t));
}

static void BuildShopSign(int face, int frames)
{
    static int builtFace = -1, builtFrames;
    const float *k = kRubyModelShopSign, *place = kRubyModelShopPlace;
    Mesh *mesh = &sShopSign;

    if (mesh->indexCount && face == builtFace && frames == builtFrames)
        return;
    builtFace = face, builtFrames = frames;
    float angle = SignAngle(frames), out = SIGN_CLEARANCE * sinf(angle);
    if (angle > (float)M_PI / 2) /* the other face is in front from here on */
        face = !face, angle -= (float)M_PI;
    float turnC = cosf(angle), turnS = sinf(angle), flat = turnC;
    sSignTurning = frames > 0 && frames < SIGN_TURN_FRAMES;

    /* The plate's axes: along, out of the face, and up its slope (x to the
     * right, y out from the wall, z up). */
    float n = sqrtf(1 + k[SIGN_LEAN] * k[SIGN_LEAN]);
    float normal[3] = {0, 1 / n, k[SIGN_LEAN] / n};
    float along[3] = {k[SIGN_HALF], k[SIGN_LEAN] * k[SIGN_DROP], -k[SIGN_DROP]};
    float length = sqrtf(Dot3(along, along));
    for (int i = 0; i < 3; i++)
        along[i] /= length;
    float up[3] = {normal[1] * along[2] - normal[2] * along[1], normal[2] * along[0] - normal[0] * along[2],
                   normal[0] * along[1] - normal[1] * along[0]};
    if (up[2] < 0)
        for (int i = 0; i < 3; i++)
            up[i] = -up[i];
    const float tall[3] = {0, k[SIGN_LEAN] * k[SIGN_TALL], -k[SIGN_TALL]};
    float middle = -k[SIGN_THICK] / 2; /* the axis: the middle of its thickness */
    float yawC = cosf(place[2]), yawS = sinf(place[2]);

    /* Front face, its bevel, the edge, the back's bevel and the back. */
    const struct { float size, depth; int kind; } kRings[] = {
        {1, k[SIGN_LIFT], 0}, {k[SIGN_RIM], 0, 0}, {k[SIGN_RIM], 0, 1}, {k[SIGN_RIM], -k[SIGN_THICK], 1},
        {k[SIGN_RIM], -k[SIGN_THICK], 2}, {1, -k[SIGN_THICK] - k[SIGN_LIFT], 2}};
    enum { RINGS = sizeof(kRings) / sizeof(kRings[0]) };

    mesh->vertexCount = mesh->indexCount = 0;
    Colour(255, 255, 255);
    for (int ring = 0; ring < RINGS; ring++)
        for (int i = 0; i < SIGN_POINTS; i++)
        {
            float a = i * 2 * (float)M_PI / SIGN_POINTS, c = cosf(a), s = sinf(a);
            float u = kRings[ring].size * c, v = kRings[ring].size * s;
            float rest[3], depth = kRings[ring].depth - middle - k[SIGN_BEND] * u * u * flat;
            /* On the plate: how far along, up and out. */
            float x = u * length + v * Dot3(tall, along) * flat + depth * along[1] * flat;
            float y = v * Dot3(tall, up) + depth * up[1] * flat, z = depth * normal[1];
            float turned[3] = {x, y * turnC - z * turnS, z * turnC + y * turnS};

            for (int j = 0; j < 3; j++)
                rest[j] = k[SIGN_X + j] + turned[0] * along[j] + turned[1] * up[j] + turned[2] * normal[j];
            /* Out towards the camera, along its sight: seen from the player
             * the sign turns in its place, as the original's, and does not
             * drop as it would going straight out of the wall. */
            rest[1] += middle + out;
            rest[2] += out * yawC / tanf(CAMERA_PITCH);

            /* Its light: at rest, and with the plain look, that of the shop's
             * walls (table.frag); its own while it turns. */
            float light[3] = {0, 0, 1};
            if (sSignTurning && gNxSettings.pokemon3d)
            {
                float rim = kRings[ring].kind == 1, side = kRings[ring].kind == 2 ? -1 : 1;
                float ln = side * (1 - rim) * (normal[1] + .15f * normal[2]), la = c * (rim + .75f * (1 - rim));
                float lu = -s * rim + side * (1 - rim) * (up[1] + .15f * up[2]);
                float tu = lu * turnC - ln * turnS, tn = ln * turnC + lu * turnS;
                float l[3];
                for (int j = 0; j < 3; j++)
                    l[j] = la * along[j] + tu * up[j] + tn * normal[j];
                float m = sqrtf(Dot3(l, l));
                light[0] = (l[0] * yawC + l[1] * yawS) / m;
                light[1] = (l[1] * yawC - l[0] * yawS) / m;
                light[2] = l[2] / m;
            }

            float tu = kShopSignEdge[0], tv = kShopSignEdge[1];
            if (kRings[ring].kind != 1)
            {
                /* Its place on the original's picture (36, 21 its middle). */
                int shown = kRings[ring].kind == 2 ? !face : face;
                float pv = kRings[ring].kind == 2 ? -v : v;
                tu = (kShopSignAt[shown][0] + (36 + 25 * u - SHOP_SIGN_CROP_X) * SHOP_SIGN_SCALE) / SHOP_SHEET;
                tv = (kShopSignAt[shown][1] + (21 + 14.7f * pv + 4 * u - SHOP_SIGN_CROP_Y) * SHOP_SIGN_SCALE)
                     / SHOP_SHEET;
            }
            Vert(mesh, place[0] + rest[0] * yawC + rest[1] * yawS, place[1] + rest[1] * yawC - rest[0] * yawS,
                 rest[2], tu, 1 - tv, light[0], light[1], light[2]);
        }
    for (int ring = 0; ring < RINGS; ring += 2)
        for (int i = 0; i < SIGN_POINTS; i++)
        {
            unsigned a = ring * SIGN_POINTS + i, b = ring * SIGN_POINTS + (i + 1) % SIGN_POINTS;
            Tri(mesh, a, b, b + SIGN_POINTS);
            Tri(mesh, a, b + SIGN_POINTS, a + SIGN_POINTS);
        }
    /* The faces in upright strips, which follow the curve. */
    for (int side = 0; side < 2; side++)
        for (int i = 0; i < SIGN_POINTS / 2; i++)
        {
            unsigned first = side ? (RINGS - 1) * SIGN_POINTS : 0;
            unsigned a = first + i, b = first + i + 1, c = first + (SIGN_POINTS - i - 1) % SIGN_POINTS,
                     d = first + (SIGN_POINTS - i) % SIGN_POINTS;
            if (b != c)
                Tri(mesh, a, b, c);
            if (a != d)
                Tri(mesh, a, c, d);
        }
    Upload(mesh, true);
}

static void DrawShopSign(void)
{
    float finish = sU.eye[3];

    if (sSignTurning && finish == 2)
    {
        /* The shop's paint and light go by the place (RubyCabinet and
         * RubyShopNormal): off the wall the sign brings its own. */
        sU.eye[3] = 1;
        Material(1.38f, 1.37f, 1.21f, 1);
    }
    DrawMesh(&sShopSign);
    sU.eye[3] = finish;
    Material(1, 1, 1, 1);
}
#endif

/* A table is made in steps: all at once (LoadTable), or one a frame while
 * the screen is white before it (NxTable_PrepareStep), so that no frame
 * takes long enough to empty the sound's queue. sTable is the table being
 * made; it is whole once sLoadStep is LOAD_DONE. */
enum
{
    LOAD_FREE,
    LOAD_FLOOR,
    LOAD_FLOOR_SHADOWS,
    LOAD_DETAILS,
    LOAD_LIGHTS,
    LOAD_INSERTS,
    LOAD_CABINET,
    LOAD_SHOP,
    LOAD_MESHES,
    LOAD_DONE,
};
static int sLoadStep = LOAD_DONE;

/* The floor: the table's own art, or the Game Boy ones' model's. */
static bool BuildFloor(void)
{
#ifdef GBRED_MODEL_FLOOR
    if (sTable == NX_TABLE_GB_RED && sTableModel != NULL)
        return BuildModelPart(&sFloorTops, kGbRedModelFloor, kGbRedModelFloorColours, GBRED_MODEL_FLOOR);
#endif
#ifdef GBBLUE_MODEL_FLOOR
    if (sTable == NX_TABLE_GB_BLUE && sTableModel != NULL)
        return BuildModelPart(&sFloorTops, kGbBlueModelFloor, kGbBlueModelFloorColours, GBBLUE_MODEL_FLOOR);
#endif
#ifdef HAVE_GB_BONUS
    if (GbBonusTable())
        return sTable == NX_TABLE_GB_DIGLETT ? BuildModelPart(&sFloorTops, kGbDiglettModelFloor, kGbDiglettModelFloorColours, GBDIGLETT_MODEL_FLOOR)
             : sTable == NX_TABLE_GB_GENGAR ? BuildModelPart(&sFloorTops, kGbGengarModelFloor, kGbGengarModelFloorColours, GBGENGAR_MODEL_FLOOR)
             : sTable == NX_TABLE_GB_MEOWTH ? BuildModelPart(&sFloorTops, kGbMeowthModelFloor, kGbMeowthModelFloorColours, GBMEOWTH_MODEL_FLOOR)
             : sTable == NX_TABLE_GB_SEEL   ? BuildModelPart(&sFloorTops, kGbSeelModelFloor, kGbSeelModelFloorColours, GBSEEL_MODEL_FLOOR)
                                            : BuildModelPart(&sFloorTops, kGbMewtwoModelFloor, kGbMewtwoModelFloorColours, GBMEWTWO_MODEL_FLOOR);
#endif
    return BuildTops(&sFloorTops, COVER_FLOOR, 0);
}

#include "nx_drain.h"
#include "nx_red_draw.h"
#include "nx_gb_bonus_draw.h"

/* The next step of making the table: false once it is whole. */
static bool LoadTableStep(int table)
{
    Mesh *meshes[] = {&sSling[0], &sSling[1], &sSling[2], &sSling[3], &sSling[4],
                      &sBoulders[0], &sBoulders[1], &sBoulders[2],
                      &sCanopy, &sNet, &sCrystals, &sGroundGlow, &sIndicator, &sMultiplier, &sWalls, &sRamps, &sRampSides, &sModelTops, &sModelSides, &sModelRampTops, &sModelLiveTops,
                      &sShopLeaves[0], &sShopLeaves[1], &sShop, &sShopSign, &sFloorTops, &sFloorOpen, &sDrainLip, &sDrain, &sWallTops, &sCabinetTops, &sFaces};

    uint64_t t = NxPlatform_Micros();

    if (table < 0 || table >= (int)TABLE_COUNT)
        table = 0;
    if (table != sTable)
        sLoadStep = LOAD_FREE;
    switch (sLoadStep)
    {
    case LOAD_FREE:
        break;
    case LOAD_FLOOR:
        if (sData->floor != NULL)
            sFloorTex = ArtTexture(256, sData->floorRows, sData->floor, false, NXG_SAMPLE_LINEAR);
        NxPlatform_Trace("load:floor", t);
        return ++sLoadStep < LOAD_DONE;
    case LOAD_FLOOR_SHADOWS:
        MakeFloorShadows();
        NxPlatform_Trace("load:floorshadows", t);
        return ++sLoadStep < LOAD_DONE;
    case LOAD_DETAILS:
        if ((sTable == 0 || sTable == 1) && sTableModel)
        {
            sFloorDetails = Texture(512, 1024, NXG_RGBA8, sTable == 0 ? kRubyDetails : kSapphireDetails,
                                    NXG_SAMPLE_MIPMAPS);
            NxPlatform_Trace("load:details", t);
        }
        return ++sLoadStep < LOAD_DONE;
    case LOAD_LIGHTS:
        if ((sTable == 0 || sTable == 1) && sTableModel)
        {
            LoadLights();
            NxPlatform_Trace("load:lights", t);
        }
        return ++sLoadStep < LOAD_DONE;
    case LOAD_INSERTS:
        if ((sTable == 0 || sTable == 1) && sTableModel)
        {
            sFieldInserts = Texture(512, 448, NXG_RGBA8, sTable == 0 ? kRubyInserts : kSapphireInserts,
                                    NXG_SAMPLE_MIPMAPS);
            NxPlatform_Trace("load:inserts", t);
        }
        return ++sLoadStep < LOAD_DONE;
    case LOAD_CABINET:
        if (sTableModel != NULL)
        {
            const unsigned short *topTexture = sTableModel->topTexture, *rampTopTexture = sTableModel->rampTopTexture;
#ifdef ROM_IMPORT
            /* (The Game Boy's tables' is ours: nothing of it is imported.) */
            unsigned short *cabinet = sTable < GBA_TABLES ? LoadCabinet(sTable) : NULL;

            if (cabinet != NULL)
                topTexture = cabinet, rampTopTexture = cabinet + sTableModel->textureWidth * sTableModel->textureRows;
            t = NxPlatform_Trace("load:cabinetread", t);
#endif
            sModelTopTex = ArtTexture(sTableModel->textureWidth, sTableModel->textureRows, topTexture, true,
                                      NXG_SAMPLE_MIPMAPS);
            if (sTableModel->rampTopCount > 0)
                sModelRampTex = ArtTexture(sTableModel->rampTextureWidth, sTableModel->rampTextureRows,
                                           rampTopTexture, true, NXG_SAMPLE_MIPMAPS);
#ifdef RUBY_MODEL_SHOP
            if (sTable == 0)
                KeepShopSigns(topTexture);
#endif
#ifdef ROM_IMPORT
            free(cabinet);
#endif
            NxPlatform_Trace("load:cabinettex", t);
        }
        return ++sLoadStep < LOAD_DONE;
    case LOAD_SHOP:
#ifdef RUBY_MODEL_SHOP
        if (sTable == 0 && sTableModel != NULL)
        {
            sShopTex = ShopTexture();
            NxPlatform_Trace("load:shop", t);
        }
#endif
        return ++sLoadStep < LOAD_DONE;
    case LOAD_MESHES:
        goto meshes;
    default:
        return false;
    }
    NxPlatform_TraceWindow(30);
    for (unsigned i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++)
        MeshFree(meshes[i]);
    for (unsigned i = 0; i < sizeof(sPlants) / sizeof(sPlants[0]); i++)
        MeshFree(&sPlants[i]);
    for (unsigned i = 0; i < sizeof(sIceTrap) / sizeof(sIceTrap[0]); i++)
        MeshFree(&sIceTrap[i]);
    FreeGbRed();
    FreeGbBonus();
    DeleteTexture(&sModelTopTex);
    DeleteTexture(&sModelRampTex);
    DeleteTexture(&sShopTex);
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
    sTable = table;
    sData = &sTables[sTable];
    sTableModel = sModels[sTable].tops != NULL ? &sModels[sTable] : NULL;

    if (sTable == 0 || sTable == 1 || GbTable())
        for (unsigned i = 0; i < 5; i++)
            if (!BuildSling(&sSling[i], i))
                NxPlatform_Fatal("no memory for slingshots");
    NxPlatform_Trace("load:free", t);
    sLoadStep = LOAD_FLOOR;
    return true;

meshes:
    if ((!sTableModel && !BuildWalls(&sWalls, sData->walls, sData->wallCount))
        || !BuildFloor() || !BuildDrain())
        NxPlatform_Fatal("no memory for the table");
    sBackglassFound = false;
    if (sTableModel != NULL)
    {
        if (!BuildModelPart(&sModelTops, sTableModel->tops, sTableModel->topColours, sTableModel->topCount)
            || !BuildModelPart(&sModelSides, sTableModel->sides, sTableModel->sideColours, sTableModel->sideCount)
            || !BuildModelPart(&sModelRampTops, sTableModel->rampTops, sTableModel->rampTopColours,
                               sTableModel->rampTopCount)
            || !BuildModelPart(&sModelLiveTops, sTableModel->liveTops, sTableModel->liveTopColours,
                               sTableModel->liveTopCount))
            NxPlatform_Fatal("no memory for the table model");
        FindBackglass(sTableModel->tops, sTableModel->topCount);
        FindBackglass(sTableModel->sides, sTableModel->sideCount);
        FindBackglass(sTableModel->rampTops, sTableModel->rampTopCount);
#ifdef KECLEON_MODEL_CANOPY
        if (sTable == 3)
            for (unsigned i = 0; i < sizeof(sPlants) / sizeof(sPlants[0]); i++)
                if (BuildPlant(&sPlants[i], i))
                    Upload(&sPlants[i], false);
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
        if (sTable == 4)
            for (unsigned i = 0; i < sizeof(sIceTrap) / sizeof(sIceTrap[0]); i++)
            {
                if (!BuildIceTrap(&sIceTrap[i], i))
                    NxPlatform_Fatal("no memory for Kyogre's ice");
                Upload(&sIceTrap[i], false);
            }
        if (sTable == 4)
        {
            if (!BuildGroundGlow(&sGroundGlow, &sModelLiveTops))
                NxPlatform_Fatal("no memory for Kyogre's intro");
            Upload(&sGroundGlow, false);
        }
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
        if (GbTable() && !BuildGbRed())
            NxPlatform_Fatal("no memory for the Game Boy's table");
        if (GbBonusTable() && !BuildGbBonus())
            NxPlatform_Fatal("no memory for the bonus board");
        if (HasMachine() && !BonusCabinet())
            RemoveFixedGrip(&sModelSides);
        if (table == 1)
            PartTelevision(&sModelSides);
#ifdef RUBY_MODEL_DOORLEFT
        if (table == 0
            && (!BuildModelPart(&sShopLeaves[0], kRubyModelDoorLeft, kRubyModelDoorLeftColours, RUBY_MODEL_DOORLEFT)
                || !BuildModelPart(&sShopLeaves[1], kRubyModelDoorRight, kRubyModelDoorRightColours,
                                   RUBY_MODEL_DOORRIGHT)))
            NxPlatform_Fatal("no memory for the shop doors");
#endif
#ifdef RUBY_MODEL_SHOP
        if (table == 0)
        {
            if (!BuildModelPart(&sShop, kRubyModelShop, kRubyModelShopColours, RUBY_MODEL_SHOP)
                || !MeshAlloc(&sShopSign, 7 * SIGN_POINTS, 30 * SIGN_POINTS))
                NxPlatform_Fatal("no memory for the shop");
            BuildShopSign(0, 0);
        }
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
    t = NxPlatform_Trace("load:meshes", t);
    for (unsigned i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++)
        if (meshes[i]->vertices != NULL)
            Upload(meshes[i], false);
    t = NxPlatform_Trace("load:upload", t);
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
    SolveCamera(sData->length);
    NxPlatform_Trace("load:glass", t);
    NxLog_Write(NX_LOG_VIDEO, "table %d: %s, %u model triangles; eye at y %.0f z %.0f, top at %.0f", table,
                sTableModel ? "model" : "generated",
                (sModelTops.indexCount + sModelSides.indexCount + sModelRampTops.indexCount + sModelLiveTops.indexCount
                 + sShopLeaves[0].indexCount + sShopLeaves[1].indexCount + sShop.indexCount + sShopSign.indexCount + sCanopy.indexCount + sNet.indexCount + sCrystals.indexCount + sIndicator.indexCount
                 + (PoolBoard() && sTableModel ? sFloorTops.indexCount : 0)) / 3,
                sEyeY, sEyeZ, sTopV);
    sLoadStep = LOAD_DONE;
    return false;
}

static void LoadTable(int table)
{
    while (LoadTableStep(table))
        ;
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
        if (BoardEffect(actor))
            continue;
        if (actor->kind == NX_ACTOR_CAPTURE_FX && sCapture.vertices)
            continue;
        if (state->gravityActor == a + 1 && GravityMesh(state))
            continue;
        if (PlantMesh(actor))
            continue;
        if (actor->kind == NX_ACTOR_CANOPY && Uploaded(&sCanopy))
            continue;
        if (actor->kind == NX_ACTOR_ICE_TRAP && UseIceTrap())
            continue;
        if (sTableModel && (actor->kind == NX_ACTOR_CRYSTAL || actor->kind == NX_ACTOR_BOULDER
                            || (actor->kind == NX_ACTOR_NET && Uploaded(&sNet))))
            continue;
#ifdef RUBY_MODEL_DOORLEFT
        if (sTable == 0 && sTableModel != NULL && actor->kind == NX_ACTOR_DOOR)
            continue; /* the two meshes replace this OAM group */
#endif
#ifdef RUBY_MODEL_SHOP
        if (sTable == 0 && sTableModel != NULL && actor->kind == NX_ACTOR_SHOP_SIGN)
            continue; /* the model's sign turns */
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
    return (sTable == 0 || GbTable()) && sTableModel != NULL && actor->support != NX_SUPPORT_DEFAULT;
}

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
       MON_PICHU_WALK = MON_PICHU + 3, MON_SPOINK = MON_PICHU_WALK + 4 * 8, // its walk, by direction
       MON_CYNDAQUIL = MON_SPOINK + 7, MON_CYNDAQUIL_LOW = MON_CYNDAQUIL + 5, MON_ZIGZAGOON = MON_CYNDAQUIL_LOW + 5,
       MON_WALL_ZIGZAGOON = MON_ZIGZAGOON + 2, MON_CATCH_ZIGZAGOON = MON_WALL_ZIGZAGOON + 2, MON_CATCH_NUZLEAF = MON_CATCH_ZIGZAGOON + 3,
       MON_CATCH_PIKACHU = MON_CATCH_NUZLEAF + 3, MON_CATCH_TORCHIC = MON_CATCH_PIKACHU + 3,
       MON_CATCH_TREECKO = MON_CATCH_TORCHIC + 3, MON_CATCH_WAILMER = MON_CATCH_TREECKO + 3,
       MON_SAPPHIRE_WAILMER = MON_CATCH_WAILMER + 3, MON_CATCH_POOCHYENA = MON_SAPPHIRE_WAILMER + 5, MON_CATCH_SILCOON = MON_CATCH_POOCHYENA + 3,
       MON_CATCH_CASCOON = MON_CATCH_SILCOON + 3, MON_CATCH_ANY = MON_CATCH_CASCOON + 3,
       MON_CAVE = MON_CATCH_ANY + 3,
       MON_SHELL_LEFT, MON_SHELL_RIGHT, MON_PRIZE, MON_LIFE, MON_SPINNER, MON_ROPE,
       MON_PICKUP = MON_ROPE + NX_ROPE_COUNT, MON_MESH_COUNT = MON_PICKUP + 10 }; // evoItemGfxIndex
enum { MON_LIMIT = 1 + 3 + 3 + 1 + 3 + 2 + 2 + 3 + 1 + 1 + 2 + 1 + 1 + NX_TABLE_MAX_BOSSES }; // the evolution's item, delivery rope, pond, Gulpin stack, Sharpedo, Chikorita, Makuhita, Nuzleaf, both savers, Spoink, Cyndaquil, cave, shell halves, ramp prize, spinner, both Zigzagoon, catch target, the bonus boards' Pokémon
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

// The four directions of Pichu's walk, as the sprite's: down, right, up, left.
static const float sPichuFacing[] = {0, -1.26f, 3.14f, 1.26f};

// Its paws stay on the floor, under a camera that looks down at it: the head
// alone turns up to the player, about the picture's horizontal. Walking up the
// board it looks ahead.
static void PichuLook(unsigned direction, float head, float *x, float *y, float *z, float *nx, float *ny, float *nz)
{
    if (direction == 2 || head <= 0)
        return;
    float a = sPichuFacing[direction], c = cosf(a), s = sinf(a), angle = head * .8f;
    // Across the picture, and into it.
    float px = *x, py = *y - .125f, pz = *z - .09f;
    float across = c * px - s * pz, into = s * px + c * pz;
    float nAcross = c * *nx - s * *nz, nInto = s * *nx + c * *nz;
    Bend(&into, &py, &nInto, ny, 0, 0, angle);
    *x = c * across + s * into;
    *y = py + .125f;
    *z = c * into - s * across + .09f;
    *nx = c * nAcross + s * nInto;
    *nz = c * nInto - s * nAcross;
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
        // On its back along the launch lane, its face to the camera: tilted
        // enough for the spring's end to rest on the floor with the body.
        scale = 61;
        pitch = 1.45f;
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
                Bend(&y, &z, &ny, &nz, .23f, .14f, neck * ((pose - MON_ZIGZAGOON) % 2 == 0 ? -.42f : -.68f));
                // Tuck the brush under the rail as the bumper slides home.
                Bend(&y, &z, &ny, &nz, .25f, -.19f, -.48f * tail);
                float tuck = 1 - .50f * tail;
                y = .10f + (y - .10f) * tuck;
                ny /= tuck;
            }
            y = fmaxf(0, y + .025f);
            if (pose >= MON_WALL_ZIGZAGOON && pose < MON_CATCH_ZIGZAGOON)
            {
                // Ruby's bumpers slide in and out of a wall 13 high: keep the
                // coat's spikes under its top wherever they can be inside. The
                // wall's edge goes from 2 ahead of the middle to 9 behind it
                // while the placing (BuildActorQuads) stretches it upwards.
                float ahead = scale * (.909f * z - .418f * fabsf(x));
                float grown = .78f + .02f * fminf(11, fmaxf(0, 2 - ahead));
                y = fminf(y, (11.3f / grown + fmaxf(0, ahead - 2)) / scale);
            }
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
            unsigned walk = pose - MON_PICHU_WALK;
            const float *weights = sSet[NX_SET_PICHU].weights + 4 * i;
            PichuStride(walk % 8, weights, &x, &y, &z, &nx, &ny, &nz);
            PichuLook(walk / 8, weights[0], &x, &y, &z, &nx, &ny, &nz);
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

static float BallGround(const NxTableState *state, float x, float *y, unsigned layer);
#include "nx_pickup.h"

/* Ruby's mirrored bumper. Both GLB parts use Z up, with the face at -Y.
 * Bake the fin and antenna poses once, sharing them across the three actors. */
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
    uint64_t start = NxPlatform_Micros();
    unsigned corners = 0;
    for (unsigned kind = 0; kind < PICKUP_KINDS; kind++)
    {
        if (!BuildPickup(kind))
            return false;
        corners += sMonMeshes[MON_PICKUP + kind].vertexCount;
    }
    NxLog_Write(NX_LOG_VIDEO, "the evolution's items made in %.0f ms, %u vertices", (NxPlatform_Micros() - start) / 1e3, corners);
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
    if (pose >= MON_PRIZE)
    {
        // Align the prize emblem with the screen plane.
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

/* The relief's top seen at height z of the board's (x, y): its map's rows are
 * the lanes' projection. */
static float SurfaceUnder(const NxTableState *state, float x, float y, float z)
{
    y -= state->shakeY;
#ifdef RUBY_MODEL_LANE_PROJECTION
    y -= z * RUBY_MODEL_LANE_PROJECTION;
#endif
    return ReliefAt(lroundf(x - state->shakeX), lroundf(y));
}

/* The height of the lowest point of a pose's mesh. */
static float MonLowest(unsigned pose)
{
    static float lowest[MON_MESH_COUNT];
    static unsigned counted[MON_MESH_COUNT];
    const Mesh *mesh = &sMonMeshes[pose];

    if (counted[pose] != mesh->vertexCount)
    {
        lowest[pose] = mesh->vertices[0].z;
        for (unsigned i = 1; i < mesh->vertexCount; i++)
            lowest[pose] = fminf(lowest[pose], mesh->vertices[i].z);
        counted[pose] = mesh->vertexCount;
    }
    return lowest[pose];
}

/* The last model placed, stood on what is seen at its feet: from the height of
 * its lowest point, down the line of sight to the first relief or the floor.
 * It stays where it was in the picture, and its shadow starts at its feet
 * instead of under a body in the air. By the usual camera's line, whatever its
 * tilt. share: 1 all the way, less for one still coming down to it. */
static void StandMon(const NxTableState *state, float share)
{
    unsigned pose = sMons[sMonCount - 1].pose;
    float *m = sMons[sMonCount - 1].model.m;

    if (sMonMeshes[pose].vertices == NULL || !sMonMeshes[pose].vertexCount)
        return;

    // Within the relief (a shelf it stands on), first straight up out of it.
    float slope = tanf(DEFAULT_PITCH * (float)M_PI / 180);
    float feet = m[14] + m[10] * MonLowest(pose), y = m[13], z = feet;
    while (z < feet + 16 && SurfaceUnder(state, m[12], y, z) > z)
        z += .25f;
    if (z == feet)
        for (; z > .5f && SurfaceUnder(state, m[12], y, z) < z; z -= .25f)
            y -= .25f * slope;
    m[13] += (y - m[13]) * share;
    m[14] += (z - feet) * share;
    sMons[sMonCount - 1].footZ += (z - sMons[sMonCount - 1].footZ) * share;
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

/* Sharpedo's mouth, while it is open: before its teeth, and inside. The ball
 * it takes goes by the first to the second. */
static bool sMouthOpen;
static float sMouth[2][3];
static float LostRamp(float t, float a, float b);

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
    bool changed = fresh;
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
        NxGfx_DestroyBuffer(&sCatchBlend.ibo);
        sCatchBlend.ibo = NxGfx_CreateBuffer(sCatchBlend.indices, sCatchBlend.indexCount * sizeof(uint32_t));
        sCatchBlend.indexData = (NxGfxData){sCatchBlend.ibo, 0};
        for (unsigned i = 0; i < target->vertexCount; i++)
        {
            Vertex *v = &sCatchBlend.vertices[i];
            const Vertex *t = &target->vertices[i];
            v->u = t->u, v->v = t->v;
            v->r = t->r, v->g = t->g, v->b = t->b, v->a = t->a;
        }
        sCatchBlendTarget = pose;
        changed = true;
    }
    unsigned steps = (actor->tilePose[1] + 50 - sCatchBlendTick) % 50;
    sCatchBlendTick = actor->tilePose[1];
    if (steps > 4)
        steps = 4;
    if (steps)
    {
        float rate = actor->tilePose[0] ? .42f : .16f;
        float keep = steps == 1 ? 1.0f - rate : powf(1.0f - rate, (float)steps);
        // The capture's shaded palette eases in and out.
        float shade = actor->catchDim;
        float shadeKeep = steps == 1 ? 0.58f : powf(0.58f, (float)steps);
        sCatchShade = shade + (sCatchShade - shade) * shadeKeep;
        if (base == MON_CATCH_ANY)
        {
            float mix = actor->tilePose[0] == 2;
            if (sCatchMix != mix)
            {
                sCatchMix = mix + (sCatchMix - mix) * keep;
                if (fabsf(sCatchMix - mix) < .002f)
                    sCatchMix = mix;
                MixCatchModel();
                changed = true;
            }
        }
        else
        {
            float maxDelta = 0.0f;
            for (unsigned i = 0; i < target->vertexCount; i++)
            {
                Vertex *v = &sCatchBlend.vertices[i];
                const Vertex *t = &target->vertices[i];
                float dx = v->x - t->x, dy = v->y - t->y, dz = v->z - t->z;
                float d = fabsf(dx) + fabsf(dy) + fabsf(dz);
                if (d > maxDelta)
                    maxDelta = d;
                v->x = t->x + dx * keep, v->y = t->y + dy * keep;
                v->z = t->z + dz * keep;
                v->nx = t->nx + (v->nx - t->nx) * keep, v->ny = t->ny + (v->ny - t->ny) * keep;
                v->nz = t->nz + (v->nz - t->nz) * keep;
            }
            if (maxDelta > 1e-4f)
                changed = true;
        }
    }
    if (changed)
    {
        sCatchBlend.dynamic = true;
        sCatchBlend.uploadedVertices = sCatchBlend.vertexCount;
        sCatchBlend.uploadedIndices = sCatchBlend.indexCount;
        sCatchBlend.uploadedFrame = ~0u; // upload again before the next draw
    }
    else if (sCatchBlend.dynamic)
    {
        NxGfx_DestroyBuffer(&sCatchBlend.vbo);
        sCatchBlend.vbo = NxGfx_CreateBuffer(sCatchBlend.vertices, sCatchBlend.vertexCount * sizeof(Vertex));
        sCatchBlend.vertexData = (NxGfxData){sCatchBlend.vbo, 0};
        sCatchBlend.dynamic = false;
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

/* Photograph the first (carry) pose once per table. Use the Pokédex ink
 * and shading, with the nose turned left above the SAVER lettering. */
static void PrepareSaver(void)
{
    unsigned boss = sTable == 1 ? NX_BOSS_LATIAS : NX_BOSS_LATIOS;
    const NxBossModel *m = BossModel(boss);
    if (!m || !m->poseCount || !m->vertexCount || !m->indexCount || !BossTexture(boss))
        return;

    enum { W = 45 * LIGHTS_SCALE, H = 27 * LIGHTS_SCALE };
    sSaverDepth = NxGfx_CreateTexture(W, H, NXG_DEPTH24, 1, 0, NXG_SAMPLE_NEAREST, NXG_TEX_RENDER);
    if (!sSaverDepth)
        return;
    sSaver = RenderTexture(W, H, NXG_RGBA8, 1);
    if (!sSaver)
        return;

    void *data;
    NxGfxData stream = NxGfx_Transient(NULL, m->vertexCount * sizeof(Vertex), &data);
    NxGfxData indices = NxGfx_Transient(m->indices, m->indexCount * sizeof(uint32_t), NULL);
    Vertex *vertices = data;
    float left = 512, right = -512, bottom = 512, top = -512;
    for (unsigned i = 0; i < m->vertexCount; i++)
    {
        const NxBossVertex *p = &m->vertices[i];
        Vertex *v = &vertices[i];
        v->x = (float)p->p[0] / NX_BOSS_UNIT;
        v->y = (float)p->p[1] / NX_BOSS_UNIT;
        v->z = (float)p->p[2] / NX_BOSS_UNIT;
        v->nx = p->n[0] / 127.f, v->ny = p->n[1] / 127.f, v->nz = p->n[2] / 127.f;
        v->u = p->uv[0] / 65535.f, v->v = 1 - p->uv[1] / 65535.f;
        Bend(&v->x, &v->z, &v->nx, &v->nz, 0, 0, .80f);
        Bend(&v->y, &v->z, &v->ny, &v->nz, 0, 0, .27f);
        Bend(&v->x, &v->y, &v->nx, &v->ny, 0, 0, -.84f);
        left = fminf(left, v->x), right = fmaxf(right, v->x);
        bottom = fminf(bottom, v->y), top = fmaxf(top, v->y);
    }
    struct
    {
        Mat4 mvp, model;
        float tint[4], eye[4], known[4];
    } u = {.model = Identity(), .mvp = Identity(), .tint = {1, 1, 1, 0}, .eye = {0, 0, 200, 0}, .known = {0, 1}};
    u.mvp.m[0] = 1.91f / fmaxf(1, right - left);
    u.mvp.m[5] = 1.86f / fmaxf(1, top - bottom);
    u.mvp.m[10] = -.005f;
    u.mvp.m[12] = -.5f * (left + right) * u.mvp.m[0];
    u.mvp.m[13] = -.5f * (top + bottom) * u.mvp.m[5];

    NxGfx_SetTarget(sSaver, sSaverDepth);
    NxGfx_ClearColour(0, 0, 0, 0);
    NxGfx_ClearDepth(1);
    NxGfx_SetProgram(NXG_PROG_FE_MODEL);
    Bind(0, sBossTexture[boss]);
    for (int pass = 0; pass < 2; pass++)
    {
        NxGfxState state = NXG_STATE(NXG_BLEND_NONE, pass ? NXG_DEPTH_LEQUAL : NXG_DEPTH_TEST_ONLY);
        u.tint[3] = pass ? 0 : 1.15f;
        NxGfx_SetState(&state);
        NxGfx_SetUniforms(&u, sizeof(u));
        NxGfx_DrawIndexed(&kMeshLayout, &stream, indices, 0, m->indexCount);
    }
    NxGfx_Discard(false, true);
}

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

/* The middle of Ruby's left lane at x, in the sprites' pixels: halfway between
 * the edges of its last sections (LEFT in build_model.py). */
static float NuzleafLane(float x)
{
    static const float path[][2] = {{27.5f, 107}, {33.5f, 96}, {40.5f, 87.5f}, {49.5f, 79.5f}, {60, 73},
                                    {71, 68.5f}, {83, 65.5f}, {87.5f, 64.5f}, {95, 64}};
    unsigned i = 0;

    while (i < sizeof(path) / sizeof(path[0]) - 2 && x > path[i + 1][0])
        i++;
    float t = fminf(1, fmaxf(0, (x - path[i][0]) / (path[i + 1][0] - path[i][0])));
    return path[i][1] + t * (path[i + 1][1] - path[i][1]);
}

static bool PlaceSideMons(const NxTableState *state, const NxTableActor *actor, const ActorCell *cell,
                          float y, float z, float s, float c, float caveFoot)
{
    // (A wild encounter that models.pack lacks keeps its sprite.)
    if (sMonCount >= MON_LIMIT || actor->rubyMon == NX_MON_ZIGZAGOON || actor->rubyMon == NX_MON_CATCH_ANY
        || CatchMesh(actor) != MON_MESH_COUNT)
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
        if (jump == 0)
            StandMon(state, 1);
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
        // Within the rails, where the three pixels of its bob do not fit
        // across the lane: they are in height.
        float bob = 52 + 3 - actor->y;
        y += 66 - (actor->y + cell->maxY);
        PlaceMon(frame >= 4 ? MON_LIFE : MON_PRIZE, actor->x + 8 + state->shakeX,
                 y, z + 7.8f + bob, s, c, 0, 0, turns[frame], 1);
        sMons[sMonCount - 1].footZ = z;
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
        StandMon(state, 1);
        return true;
    }
    if (actor->rubyMon == NX_MON_SPOINK)
    {
        float x = actor->x + cell->minX + 11 + state->shakeX;
        // The pearl touches the waiting ball, as in the sprite.
        PlaceMon(MON_SPOINK + actor->tilePose[0], x, 415.2f + state->shakeY, 6.3f, s, c, 0, 0, 0, 1);
        sMons[sMonCount - 1].footZ = 0;
        return true;
    }
    if (actor->rubyMon == NX_MON_PICHU_WALK)
    {
        float x = actor->x + (cell->minX + cell->maxX) * .5f + state->shakeX;
        unsigned direction = actor->tilePose[0];
        PlaceMon(MON_PICHU_WALK + 8 * direction + actor->tilePose[1], x, y, z, s, c, 5, 6, sPichuFacing[direction], 1);
        // The route starts and ends past the GBA's screen, which is the drain:
        // up out of the gap or down it, and along the sand between the flipper
        // with its guide and the front wall, by its own steps at the feet the
        // sprite has. Its lane's end is a shelf.
        float down = actor->tilePose[0] == 0 ? 8 * LostRamp(actor->y, 411, 426) : 0; // leaving, it stops short
        // Coming in, its nose is on the wall's side; going out, its ears on the guide's.
        float clear = actor->tilePose[0] == 1 || actor->tilePose[0] == 2 ? 3 : 0;
        // (Up from the wall by more: it hid the paws, level on the sand.)
        float foot = actor->y + 17.5f - 1.8f * clear * (1 - LostRamp(actor->y, 411, 418)) + down, deep = LostRamp(foot, 434, 449);
        float edge = 393 - .6f * (x - state->shakeX - 212); // where its nose meets it
        float ground = x - state->shakeX > 196 ? 9 * LostRamp(foot, edge - 12, edge - 2) : DrainGround(foot) - 16 * deep;
        float *m = sMons[sMonCount - 1].model.m;
        if (foot > 453)
        {
            sMonCount--;
            return true;
        }
        m[12] -= fmaxf(clear, 7 * LostRamp(foot, 426, 442));
        m[13] = foot + state->shakeY;
        m[14] = ground + .3f;
        sMons[sMonCount - 1].footZ = ground;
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
#ifdef RUBY_MODEL_LANE_PROJECTION
        if (sTable == 1)
        {
            // On its shelf as on Ruby's: the box's highest relief is the wall beside it.
            float foot = actor->y + cell->maxY;
            z = ReliefAt(x - state->shakeX, foot - 2);
            y = foot + state->shakeY + z * RUBY_MODEL_LANE_PROJECTION;
            z += .5f;
        }
#endif
#ifdef GBRED_MODEL_MACHINE
        if (GbTable())
        {
            // In its niche, at the outlane's foot.
            static const float niche[2] = GBRED_NICHE;
            x = (actor->x < 120 ? niche[0] : 2 * GBRED_AXIS - niche[0]) + state->shakeX;
            y = niche[1] + state->shakeY, z = GBRED_STEP;
        }
#endif
        PlaceMon((pichu ? MON_PICHU : MON_PIKACHU) + k, x, y, z, s, c, 4, 4,
                 pichu ? -.12f : .07f, pichu && k == 1 ? .94f : 1);
        // The charge goes with it: the arc over its body, the ring at its feet.
        float *m = sMons[sMonCount - 1].model.m;
        float airY = m[13], airZ = m[14];
        if (!GbTable())
            StandMon(state, 1);
        else if (sMonMeshes[sMons[sMonCount - 1].pose].vertexCount)
            m[13] = y, m[14] = z - m[10] * MonLowest(sMons[sMonCount - 1].pose);
        y += m[13] - airY;
        z += m[14] - airZ;
        if (flash)
        {
            // Scaled around the model's feet.
            float size = pichu ? sPichuScale : 1;
            unsigned start = sMonFx.vertexCount;
            sMons[sMonCount - 1].emission = 1;
            if (sFxLight.vertices)
            {
                ChargeAura(x - state->shakeX, m[13] - state->shakeY, sMons[sMonCount - 1].footZ, size, frame);
                return true;
            }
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
        // On the middle of its lane, inside both rails, or tipped over the gap
        // from its feet: its legs on one lane's end, its arms on the other's.
        unsigned k = state->nuzleaf.pose;
        float x = state->nuzleaf.x, tip = state->nuzleaf.tip;
        float lean = tip * (float)M_PI / 2;
        bool lying = lean > .7f;
        y += NuzleafLane(x) + 2 * tip - (actor->y + cell->maxY);
        x += state->shakeX;
        if (lying && k < 10)
            k = 10;
        else if (!lying && k >= 10)
            k = 0;
        if (tip == 1 && k == 11)
            SideEffect(x + 12, y, z, s, c, 18, 16, 3, 540, 40);
        else if (k == 2 || k == 6 || k == 7)
            SideEffect(x - 16, y, z, s, c, 36, 16, k == 2 ? 0 : k - 5, 540, 40);
        // Upright it looks a little to its left; over the gap, all the way.
        float turn = k == 9 ? -.92f : -.35f;
        turn += (-(float)M_PI / 2 - turn) * fminf(1, lean / .7f);
        PlaceMon(MON_NUZLEAF + k, x, y, z + state->nuzleaf.lift + 6.8f * tip, s, c, 0, 0,
                 lying ? 0 : turn, k == 1 ? .94f : 1);
        if (tip > 0 && tip < 1)
        {
            // (Its upright meshes lean back by .38, now away from the gap.)
            float angle = lying ? lean - (float)M_PI / 2 : lean + .38f * lean / .7f;
            float cs = cosf(angle), sn = sinf(angle);
            Mat4 *m = &sMons[sMonCount - 1].model;
            Mat4 fall = Identity(), t = Translation(m->m[12], m->m[13], m->m[14]);
            fall.m[0] = fall.m[10] = cs; // about the lane's width, its head towards x
            fall.m[2] = -sn;
            fall.m[8] = sn;
            m->m[12] = m->m[13] = m->m[14] = 0;
            fall = Multiply(&fall, m);
            *m = Multiply(&t, &fall);
        }
        sMons[sMonCount - 1].footZ = z;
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
        StandMon(state, 1);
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
            // The Gulpin stack is one actor, with two OAM entries per individual.
            // Use the top half of each visible pair and retain the original gas puff.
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
        if (pose == MON_SHARPEDO_BITE)
        {
            /* In the pose's own mesh (BuildSideMon): its face is to y. */
            static const float kAt[2][2] = {{22, -5}, {4, 2}};
            const float *m = sMons[sMonCount - 1].model.m;

            sMouthOpen = true;
            for (int at = 0; at < 2; at++)
                for (int k = 0; k < 3; k++)
                    sMouth[at][k] = m[4 + k] * kAt[at][0] + m[8 + k] * kAt[at][1] + m[12 + k];
        }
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

// A replacement that cannot draw still needs the original projection.
static bool FlatActor(const NxTableActor *a)
{
    return a->kind == NX_ACTOR_FLAT || a->kind == NX_FX_SHOCK
        || a->kind == NX_FX_WHIRLPOOL || a->kind == NX_FX_SURF
        || a->kind == NX_FX_BUBBLES || a->kind == NX_FX_CHARGE;
}

/* Whether the board's central display is drawn as LEDs: with everything drawn
 * anew. With the original sprites or board, its pictures stay as they were. */
static bool LedPanel(const NxTableActor *a)
{
    return a->panel != NX_PANEL_NONE && sTableModel != NULL && gNxSettings.pokemon3d && gNxSettings.remastered;
}

/* Billboard and decal quads for this frame's actors (3ds_table.c). */
static void BuildActorQuads(const NxBoardFrame *frame, const NxTableState *state)
{
    float s = sinf(CAMERA_PITCH), c = cosf(CAMERA_PITCH);

    sMonCount = 0;
    sMouthOpen = false;
    sCatchBlendShown = false;
    unsigned wakes = 0;
    memset(sU.pond, 0, sizeof(sU.pond));
    sMonFx.vertexCount = sMonFx.indexCount = 0;
    sFxLight.vertexCount = sFxLight.indexCount = 0;
    sFxSolid.vertexCount = sFxSolid.indexCount = 0;
    sBillboards.vertexCount = sBillboards.indexCount = 0;
    sFront.vertexCount = sFront.indexCount = 0;
    sDecals.vertexCount = sDecals.indexCount = 0;
    sTelevision.picture = ~0u;
    sLeds.vertexCount = sLeds.indexCount = 0;
    sLedBars.vertexCount = sLedBars.indexCount = 0;
    sShadowCards.vertexCount = sShadowCards.indexCount = 0;
    /* The egg cave's foot line, when it is shown: the egg sits on its nest,
     * in the plane of the cave's picture as on the GBA. */
    float caveFoot = -1;
    for (unsigned a = 0; a < state->actorCount; a++)
        if (state->actors[a].support == NX_SUPPORT_CAVE && sCells[a].cellX >= 0)
            caveFoot = state->actors[a].y + sCells[a].maxY;
    PlaceBosses(state, caveFoot);
    for (unsigned a = 0; a < state->actorCount; a++)
        if (state->actors[a].kind == NX_FX_PICKUP && BoardEffect(&state->actors[a]))
            PlacePickup(state, &state->actors[a]);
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
            && sMonCount < MON_LIMIT && Uploaded(&sMonMeshes[MON_WALL_ZIGZAGOON + actor->tilePose[0]]))
        {
            float facing = actor->tilePose[1] ? -1 : 1;
            float x = (x0 + x1) * .5f - 4 * facing;
            float y = actor->y + cell->maxY + state->shakeY - 9;
            // The game extends each bumper from 3 to 14 board pixels.
            float stretch = .78f + .02f * (actor->tilePose[2] - 3);
            PlaceMon(MON_WALL_ZIGZAGOON + actor->tilePose[0], x, y, .5f, s, c, 0, 0, -1.14f * facing, stretch);
            continue;
        }
        if (actor->kind == NX_ACTOR_SIGN && HasMachine())
        {
#ifdef SAPPHIRE_MODEL_MACHINE
            mesh = &sDecals;
            sTelevision.picture = mesh->indexCount;
            float x = state->shakeX, y = state->shakeY;
            const float (*glass)[3] = kSapphireGlass;
            i0 = Vert(mesh, x + glass[0][0], y + glass[0][1], glass[0][2], u0, v0, 0, .8f, .6f);
            i1 = Vert(mesh, x + glass[1][0], y + glass[1][1], glass[1][2], u1, v0, 0, .8f, .6f);
            i2 = Vert(mesh, x + glass[2][0], y + glass[2][1], glass[2][2], u1, v1, 0, .8f, .6f);
            i3 = Vert(mesh, x + glass[3][0], y + glass[3][1], glass[3][2], u0, v1, 0, .8f, .6f);
#else
            continue;
#endif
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
        else if (FlatActor(actor) || actor->kind == NX_ACTOR_WATER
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
            float z = (FlatActor(actor) ? fmaxf(actor->z, ReliefUnder(x0, x1, (y0 + y1) / 2)) : 0) + 0.5f;
            if (actor->kind == NX_ACTOR_WATER)
            {
                if (!sTableModel)
                    continue;
                z = -0.5f; /* dry land occludes the parts outside the water */
            }
            mesh = !LedPanel(actor) ? &sDecals : actor->panel == NX_PANEL_BAR ? &sLedBars : &sLeds;
            if (mesh == &sLeds && !sLeds.vertexCount)
            {
                /* The panel's own black, a little under its frame. */
                float bx0 = actor->clipX0 + state->shakeX - .8f, bx1 = actor->clipX1 + state->shakeX + .8f;
                float by0 = actor->clipY0 + state->shakeY - .8f, by1 = actor->clipY1 + state->shakeY + .8f;
                sColour[3] = 128;
                i0 = Vert(mesh, bx0, by0, z, u0, v0, 0, 0, 1);
                i1 = Vert(mesh, bx1, by0, z, u0, v0, 0, 0, 1);
                i2 = Vert(mesh, bx1, by1, z, u0, v0, 0, 0, 1);
                i3 = Vert(mesh, bx0, by1, z, u0, v0, 0, 0, 1);
                Tri(mesh, i0, i1, i2);
                Tri(mesh, i0, i2, i3);
            }
            sColour[3] = mesh == &sLedBars ? 0 : 255; /* (led.frag) */
            float nx0 = 0, ny0 = 0, nx1 = 0, ny1 = 0, nz = 1;
            if (mesh != &sDecals)
            {
                /* The place on the panel, for its LEDs. */
                nx0 = x0 - state->shakeX - actor->clipX0, nx1 = x1 - state->shakeX - actor->clipX0;
                ny0 = y0 - state->shakeY - actor->clipY0, ny1 = y1 - state->shakeY - actor->clipY0;
                nz = 0;
            }
            i0 = Vert(mesh, x0, y0, z, u0, v0, nx0, ny0, nz);
            i1 = Vert(mesh, x1, y0, z, u1, v0, nx1, ny0, nz);
            i2 = Vert(mesh, x1, y1, z, u1, v1, nx1, ny1, nz);
            i3 = Vert(mesh, x0, y1, z, u0, v1, nx0, ny1, nz);
            sColour[3] = 255;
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
                if (pose >= 8 && (!actor->lotad || !gNxSettings.remastered))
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
    Upload(&sLeds, true);
    Upload(&sLedBars, true);
    Upload(&sFront, true);
    Upload(&sShadowCards, true);
}

/* ── Drawing ────────────────────────────────────────────────────────────── */

static void Bind(unsigned unit, NxGfxTexture *texture)
{
    if (unit == 0)
    {
        sTex0Opaque = texture != NULL && texture == sWhite;
        sTex0White = sTex0Opaque;
    }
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
    sTex0Opaque = texture != NULL && (texture == sWhite || texture == sModelTopTex || texture == sModelRampTex
                                       || texture == sShopTex);
    sTex0White = texture != NULL && texture == sWhite;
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
    float height = !OnBonusBoard() ? (HasMachine() ? 8.5f : sData->wallHeight + 1) : FLIPPER_HEIGHT;
    Mat4 model = Scaling(side ? -1 : 1, 1, height / FLIPPER_HEIGHT);
    model.m[12] = state->flipperOriginX[side] + state->shakeX + (side ? 47.5f : 0);
    model.m[13] = state->flipperOriginY + state->shakeY;
    return model;
}

static const Mesh *FlipperMesh(const NxTableState *state, unsigned side)
{
    return &sFlipper[state->flipper[side] > 10 ? 10 : state->flipper[side]];
}

/* Some of a mesh's triangles. */
static Mesh MeshRange(const Mesh *mesh, unsigned first, unsigned end)
{
    Mesh part = *mesh;
    part.indexData.offset += first * sizeof(uint32_t);
    part.uploadedIndices = end - first;
    return part;
}

// Reuse the actors' expanded silhouette before the opaque surfaces.
// Depth test against the board, but let the real geometry own the depth.
static void BoardOutline(const Mesh *mesh, float width)
{
    if (!sU.eye[3] || !Uploaded(mesh))
        return;
    TableUniforms saved = sU;
    NxGfxState state = sState;
    bool opaque = sTex0Opaque, white = sTex0White;
    UseProgram(NXG_PROG_POKEMON);
    sU.mode = 1;
    sU.alphaRef = 0; /* the board's cut-out: to pokemon.frag, how much of it dissolves */
    sState.blend = NXG_BLEND_NONE;
    sState.depth = NXG_DEPTH_TEST_ONLY;
    Material(1, 1, 1, width);
    DrawMesh(mesh);
    UseProgram(NXG_PROG_TABLE);
    sTex0Opaque = opaque;
    sTex0White = white;
    sState = state;
    sU = saved;
}

/* The sides, without the television while one sees through it. */
static Mesh SolidSides(void)
{
    bool part = sTable == 1 && sTelevision.clear > 0;
    return MeshRange(&sModelSides, 0, part ? sTelevision.first : sModelSides.uploadedIndices);
}

static void DrawFlipper(const NxTableState *state, unsigned side)
{
    Mat4 model = FlipperModel(state, side);
    Model(&model);
    BoardOutline(FlipperMesh(state, side), .46f);
    DrawMesh(FlipperMesh(state, side));
}

/* The hand with the actors' light and ink. Each part is inked over the ones
 * before it, then painted: a finger's line falls on the glove behind. */
static void DrawHandPart(const Mesh *mesh, unsigned first, unsigned end)
{
    Mesh part = MeshRange(mesh, first, end);
    if (first == end)
        return;
    BoardOutline(&part, .48f);
    UseProgram(NXG_PROG_POKEMON);
    DrawMesh(&part);
}

static void DrawHand(const Mesh *hand, const Mesh *fingers)
{
    TableUniforms saved = sU;
    NxGfxState state = sState;
    bool opaque = sTex0Opaque, white = sTex0White;
    if (!sHandParts)
        return;
    sU.mode = 0;
    sU.alphaRef = sU.glow = 0;
    sState.blend = NXG_BLEND_NONE;
    /* Ink the bare fingers before painting the palm, so the palm hides
     * the outline where the knuckles sink into it. */
    bool bare = kHandLooks[sHandMade].cover == COVER_BARE;
    if (bare)
        BoardOutline(fingers, .48f);
    for (unsigned i = 0; i < sHandParts; i++)
        DrawHandPart(hand, sHandPart[i], sHandPart[i + 1]);
    if (bare)
    {
        UseProgram(NXG_PROG_POKEMON);
        DrawMesh(fingers);
    }
    else
    {
        for (unsigned i = 0, first = 0; i < 5; i++)
        {
            DrawHandPart(fingers, first, sDigitEnd[i]);
            first = sDigitEnd[i];
        }
    }
    UseProgram(NXG_PROG_TABLE);
    sTex0Opaque = opaque;
    sTex0White = white;
    sState = state;
    sU = saved;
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
    /* Ink around the knob; the stem (ten sides) slides into the bezel. */
    Mesh knob = MeshRange(&sPlunger, 10 * 6, sPlunger.uploadedIndices);
    float alphaRef = sU.alphaRef;
    sU.alphaRef = 0;
    BoardOutline(&knob, .44f);
    sU.alphaRef = alphaRef;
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
        DrawHand(&sHand, &sFingers[pose]);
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

/* The ramp's surface under the ball. Between Ruby's two lanes, Nuzleaf's back:
 * the ball climbs onto it from the one and comes down on the other. */
static float RampUnderBall(const NxTableState *state, float x, float y)
{
    float z = NxTable_RampHeightAt(x, y);

    if (sTable != 0 || x < 84 || x > 130 || y > 80)
        return z;
    for (unsigned i = 0; i < state->actorCount; i++)
        if (state->actors[i].rubyMon == NX_MON_NUZLEAF && state->nuzleaf.tip > .5f)
        {
            float t = fminf(1, fmaxf(0, fminf((x - 84) / 10, (130 - x) / 10)));
            return NxTable_RampHeightAt(state->actors[i].x + 16, state->actors[i].y + 38) + 13 * t * t * (3 - 2 * t);
        }
    return z;
}

/* 0 up to a, 1 from b on. */
static float LostRamp(float t, float a, float b)
{
    t = fminf(1, fmaxf(0, (t - a) / (b - a)));
    return t * t * (3 - 2 * t);
}

/* The ball lost for good (nx_ball_lost.h): how high it has risen, its size
 * and how much of it is left to see. With less motion it only fades away. */
static float LostLift(float tick)
{
    return gNxSettings.reduceMotion ? 0 : 42 * LostRamp(tick, 2, 58);
}

/* With the drain open it has fallen in by then: it comes up from under the
 * edge, and is where it always was as soon as it shows. */
static bool LostBack(const NxTableBall *ball)
{
    return DrainOpen() && ball->lostTick && !ball->hidden && ball->fallY == 0;
}

static float LostDepth(const NxTableBall *ball)
{
    return LostBack(ball) ? 28 * (1 - LostRamp(ball->lostTick, 9, 26)) : 0;
}

static float BallScale(const NxTableBall *ball)
{
    return ball->scale * (sMouthOpen ? 1 - .5f * ball->mouth : 1)
           * (gNxSettings.reduceMotion ? 1 : 1 - .75f * LostRamp(ball->lostTick, 32, 62));
}

static float BallFade(const NxTableBall *ball)
{
    return 1 - (gNxSettings.reduceMotion ? LostRamp(ball->lostTick, 10, 60) : LostRamp(ball->lostTick, 50, 62));
}

/* Its outline is gone by the time it begins to fade: it would be seen through it. */
static float BallOutline(const NxTableBall *ball)
{
    return 1 - (gNxSettings.reduceMotion ? LostRamp(ball->lostTick, 0, 10) : LostRamp(ball->lostTick, 36, 50));
}

/* The height of what the ball rolls on at a place of the board, whose row is
 * moved to where it is drawn. */
static float BallGround(const NxTableState *state, float x, float *y, unsigned layer)
{
    float z = layer >= 2 ? RampUnderBall(state, x, *y) : 0;
#ifdef RUBY_MODEL_LANE_PROJECTION
    if (sTable == 0 && sTableModel != NULL && layer >= 2)
        *y += z * RUBY_MODEL_LANE_PROJECTION;
#endif
#ifdef SAPPHIRE_MODEL_MACHINE
    if (sTable == 1 && sTableModel)
    {
        z = SapphireHeight(x, *y, layer);
        *y += z * SAPPHIRE_MODEL_LANE_PROJECTION;
    }
#endif
    return z;
}

/* Where the ball's centre is drawn, and the height of what it rolls on. */
static bool BallPosition(const NxTableState *state, float p[3], float *base)
{
    const NxTableBall *ball = &state->ball;

    /* On the ramp layers the ball rolls on the ramp's surface. */
    float x = ball->x + ball->fallX, low;
    p[0] = x + state->shakeX;
    p[1] = ball->y + ball->fallY;
    /* (Lost, it comes back up where it always has, over the whole floor.) */
    bool drain = !LostBack(ball) && DrainUnderBall(x, p[1], &low);
    *base = drain ? low : BallGround(state, x, &p[1], ball->layer);
    p[1] += state->shakeY;
    if (drain || ball->layer < 2 || (sTable == 1 && sTableModel))
        *base += ball->z; /* in Latios' or Latias' hands */
    if (sTable == 7 && sTableModel)
        *base = IceHeight(ball->x, ball->y) + ball->z;
    p[2] = *base + BALL_RADIUS * BallScale(ball) + ball->lift + LostLift(ball->lostTick) - LostDepth(ball);
    // The open-ball tiles sit at the head of the upright beam. Lift
    // both halves together, keeping the contact shadow on the floor.
    if (sMouthOpen)
        for (int i = 0; i < 3; i++)
        {
            float t = ball->mouth, u = 1 - t;

            p[i] = u * u * p[i] + 2 * u * t * sMouth[0][i] + t * t * sMouth[1][i];
        }
    p[0] += 4 * ball->opening;
    p[2] += 20 * ball->opening;
    return !ball->hidden && BallFade(ball) > 0;
}

#include "nx_capture.h"
#include "nx_ball_lost.h"
#include "nx_effects.h"

// Integrate once per frame in board space, before both shadow and colour passes.
// Camera shake and the projected ramp offset are not ball travel.
static Mat4 sBallRotation;

static void UpdateBallRotation(const NxTableBall *ball, bool entered)
{
    static float x, y, z, w, lastX, lastY;
    static bool tracking;
    float dx = ball->x + ball->fallX - lastX, dy = ball->y + ball->fallY - lastY;
    float distance = hypotf(dx, dy);
    if (entered || !tracking || ball->lift > 0 || ball->scriptedSpin || ball->hidden || ball->scale <= 0 || distance > 30)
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
    lastX = ball->x + ball->fallX;
    lastY = ball->y + ball->fallY;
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

static void DrawBallParts(const Mat4 *ball, float opening, bool shadow, float fade, float outline)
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
            if (fade < 1)
            {
                /* Its depth first: its far side is not seen through it. */
                NxGfxState state = sState;
                sState.colourMask = 0;
                DrawMesh(mesh);
                sState = state;
            }
            if (outline > 0)
                BoardOutline(mesh, .42f * outline);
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
    float over = p[2] - base, scale = BallScale(&state->ball), fade = BallFade(&state->ball);
    /* Taken up into the saver's hands: from the floor to under it there. */
    float carried = fminf(1, state->ball.lift / 24), shadow = 1 - LostDepth(&state->ball) / 28;
    if (sMouthOpen) /* (swallowed, it has none) */
        shadow *= 1 - state->ball.mouth;
    shadow *= fabsf(1 - 2 * carried);
    if (carried > .5f)
        base += state->ball.lift, over -= state->ball.lift;
    t = Translation(p[0] + 0.6f * over, p[1] + 0.75f * over, base + 0.4f);
    m = Scaling(scale * 0.9f, scale * 0.9f, 1);
    model = Multiply(&t, &m);
    Model(&model);
    Material(0, 0, 0, (NxSettings_Shadows() ? 0.3f : 0.45f) * fade * shadow);
    sU.alphaRef = 0;
    sState.depth = NXG_DEPTH_TEST_ONLY;
    DrawMesh(&sShadow);
    if (gNxSettings.trail && sTrailCount >= 2)
    {
        sState.blend = NXG_BLEND_ADD_ALPHA;
        DrawRibbon(scale);
        sState.blend = NXG_BLEND_ALPHA;
    }
    sState.depth = NXG_DEPTH_LEQUAL;
    sU.alphaRef = fade < 1 ? 0 : 0.25f;

    model = BallModel(p, scale);
    if (state->ball.lostTick)
    {
        /* It turns faster and faster on its way up. */
        t = Translation(p[0], p[1], p[2]);
        m = RotationZ(gNxSettings.reduceMotion ? 0 : .0045f * state->ball.lostTick * state->ball.lostTick);
        t = Multiply(&t, &m);
        m = Translation(-p[0], -p[1], -p[2]);
        t = Multiply(&t, &m);
        model = Multiply(&t, &model);
    }
    sU.specular = 0.8f;
    sU.mode = 3;
    sU.reflect = gNxSettings.reflections;
    float shine = LostShine(&state->ball);
    Material(shine, shine, shine, fade);
    sU.emission = state->ball.upgrade;
    DrawBallParts(&model, state->ball.opening, false, fade, BallOutline(&state->ball));
    sU.emission = 0;
    sU.alphaRef = 0.25f;
    sU.specular = 0;
    sU.mode = 0;
}

static float sTime;
static float sScenePixels; // the scene's pixels across one of the output's, 1 at least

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
    /* Its digits are the HUD's: never both at once, half of them cut by the
     * screen's edge under the ones in the corners. */
    sU.display[1] = DisplayOnScreen();
    Bind(UNIT_TEX0, sOverlayHudTex);
    sState.depthSlope = -1, sState.depthBias = -4;
    DrawMesh(&sDisplay);
    sU = saved;
    sState = savedState;
    UseProgram(NXG_PROG_TABLE);
}

static bool sFlightActive; /* the flight over the table before play */
static float sBackglassOn; /* 0 the logo .. 1 what is happening */
static bool sBackglassSeen; /* it was whole in the last picture */
static uint8_t sBackglassFrom; /* the last thing it showed: NX_BACKGLASS_* */
static NxGfxTexture *sPictureTex; /* the state's backglassPicture */
static uint8_t sPicture[48 * 32 * 4];

/* Whether the backglass shows what happens on the table: always in play,
 * wherever the camera looks, so that it never changes as it comes into view. */
static bool BackglassLive(void)
{
    return sBackglassFound && sTableModel != NULL && gNxSettings.pokemon3d && gNxSettings.remastered && !sFlightActive
        && DisplayShown();
}

/* How much of the backglass is in the picture: 0 nothing, 1 some, 2 the
 * whole of it, with some room to spare before it counts as whole and none
 * before it stops: it does not go back and forth at the edge. */
static int BackglassVisible(void)
{
    float edge = sBackglassSeen ? 1 : .96f;
    int out[4] = {0}, whole = 1;

    for (int i = 0; i < 4; i++)
    {
        float p[3], q[4];
        BackglassPoint(i & 1 ? BACKGLASS_WIDTH : 0, i & 2 ? BACKGLASS_HEIGHT : 0, p);
        Transform(&sViewProjection, p, q);
        whole &= q[3] > 0 && fabsf(q[0]) <= edge * q[3] && fabsf(q[1]) <= edge * q[3];
        out[0] += q[0] > q[3], out[1] += q[0] < -q[3], out[2] += q[1] > q[3], out[3] += q[1] < -q[3];
    }
    if (whole)
        return 2;
    return out[0] < 4 && out[1] < 4 && out[2] < 4 && out[3] < 4;
}

bool NxTable_BackglassInView(void)
{
    return sBackglassSeen;
}

/* led.frag's: a panel's size in LEDs, and how many of them a pixel takes. */
static void LedUniforms(float width, float height, int scale)
{
    sU.display[0] = width / 2, sU.display[1] = height / 2;
    sU.display[2] = 2 / width, sU.display[3] = 2 / height;
    sU.specular = sScenePixels;
    sU.emission = scale;
}

static unsigned BackglassVert(float x, float y, float u, float v)
{
    float p[3];
    BackglassPoint(x, y, p);
    return Vert(&sBackLeds, p[0], p[1], p[2], u, v, x, y, 0);
}

/* The quad of a picture on it, two by two LEDs a pixel, from its corners on
 * the picture (x, y) and in the texture (u, v). */
static void BackglassQuad(const float c[4][4])
{
    unsigned k[4];

    for (int j = 0; j < 4; j++)
        k[j] = BackglassVert((BACKGLASS_WIDTH - 2 * LED_WIDTH) / 2 + 2 * c[j][0], 2 * c[j][1], c[j][2], c[j][3]);
    Tri(&sBackLeds, k[0], k[1], k[2]);
    Tri(&sBackLeds, k[0], k[2], k[3]);
}

/* What happens on the table, on the backglass, over the logo with its light
 * down: what the board's central display shows, or a
 * picture of its own, twice as large. */
static void DrawBackglass(const NxTableState *state)
{
    bool live = BackglassLive();
    int visible = live ? BackglassVisible() : 0;
    bool on = live && (state->backglass == NX_BACKGLASS_SQUARE ? sLeds.indexCount != 0 : state->backglass == NX_BACKGLASS_PICTURE);
    TableUniforms saved = sU;
    NxGfxState savedState = sState;
    const Mesh *from[] = {&sLeds, &sLedBars};

    sBackglassSeen = visible == 2 && DisplayOnScreen();
    if (on)
        sBackglassFrom = state->backglass;
    if (on && sBackglassFrom == NX_BACKGLASS_PICTURE && memcmp(sPicture, state->backglassPicture, sizeof(sPicture)) != 0)
    {
        memcpy(sPicture, state->backglassPicture, sizeof(sPicture));
        NxGfx_Upload(sPictureTex, 0, 0, 0, LED_WIDTH, LED_HEIGHT, sPicture, 0);
    }
    sBackglassOn = fminf(1, fmaxf(0, sBackglassOn + (on ? 1 : -1) / 14.f));
    if (sBackglassOn <= 0 || !sBackLeds.vertices || (live && !visible))
        return;
    sBackLeds.vertexCount = sBackLeds.indexCount = 0;
    sColour[3] = 128; /* (led.frag: the panel's own black) */
    unsigned a = BackglassVert(0, 0, 0, 0), b = BackglassVert(BACKGLASS_WIDTH, 0, 0, 0);
    unsigned c = BackglassVert(BACKGLASS_WIDTH, BACKGLASS_HEIGHT, 0, 0), d = BackglassVert(0, BACKGLASS_HEIGHT, 0, 0);
    Tri(&sBackLeds, a, b, c);
    Tri(&sBackLeds, a, c, d);
    unsigned ground = sBackLeds.indexCount;
    bool picture = sBackglassFrom == NX_BACKGLASS_PICTURE;
    if (picture)
    {
        sColour[3] = 0;
        BackglassQuad((const float[4][4]){{0, 0, 0, 1}, {LED_WIDTH, 0, 1, 1},
                                          {LED_WIDTH, LED_HEIGHT, 1, 0}, {0, LED_HEIGHT, 0, 0}});
    }
    /* (Going, the board's display goes dark at once: the game may already have
     * the next picture there.) */
    for (int m = 0; m < 2 && !picture && on; m++)
        for (unsigned i = m ? 0 : 4; i + 3 < from[m]->vertexCount; i += 4) /* (sLeds' first is its black) */
        {
            float c[4][4];
            sColour[3] = m ? 0 : 255;
            for (int j = 0; j < 4; j++)
            {
                const Vertex *v = &from[m]->vertices[i + j];
                c[j][0] = v->nx, c[j][1] = v->ny, c[j][2] = v->u, c[j][3] = v->v;
            }
            BackglassQuad((const float(*)[4])c);
        }
    sColour[3] = 255;
    Upload(&sBackLeds, true);

    Mat4 model = Translation(state->shakeX, state->shakeY, 0);
    Model(&model);
    UseProgram(NXG_PROG_LED);
    Bind(UNIT_TEX0, picture ? sPictureTex : sAtlasTex);
    LedUniforms(BACKGLASS_WIDTH, BACKGLASS_HEIGHT, 2);
    sState.blend = NXG_BLEND_ALPHA;
    sState.depth = NXG_DEPTH_TEST_ONLY;
    sState.depthSlope = -1, sState.depthBias = -8;
    Material(1, 1, 1, .84f * sBackglassOn);
    Mesh part = MeshRange(&sBackLeds, 0, ground);
    DrawMesh(&part);
    if (sBackLeds.indexCount > ground)
    {
        Material(1, 1, 1, sBackglassOn);
        part = MeshRange(&sBackLeds, ground, sBackLeds.indexCount);
        DrawMesh(&part);
    }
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
#define CACHE_KEY 27
static NxGfxTexture *sRoomDepth;
typedef struct
{
    NxGfxTexture *texture;
    int width, height;             /* full size for static rooms, half otherwise */
    int sceneWidth, sceneHeight;
    bool mipmapped;
    float key[CACHE_KEY];
    unsigned band;
    bool moved;    /* redrawn whole for another view this frame */
    int unpainted; /* bands left to paint of what was left out then */
} ScreenCache;
static ScreenCache sEnvCache, sGlassCache;
static ScreenCache sMovingRoom;                /* the half-size one (sRoomHalf) */
static ScreenCache *sRoomShown = &sEnvCache;   /* the one of the two on the screen */
#define ROOM_REST 20
static unsigned sRoomRest; /* frames since the view last moved */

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
    key[26] = 0;
}

static int CacheBands(void)
{
#ifdef __SWITCH__
    return gNxBigScreen ? CACHE_BANDS : 6;
#else
    return CACHE_BANDS;
#endif
}

/* Whether the picture is of this view (not of its flowers' frame) and size. */
static bool CacheHolds(const ScreenCache *cache, int sceneWidth, int sceneHeight, const float key[CACHE_KEY])
{
    return cache->texture != NULL && cache->sceneWidth == sceneWidth && cache->sceneHeight == sceneHeight
           && cache->mipmapped == (gNxSettings.roomBlur != NX_BLUR_OFF)
           && memcmp(cache->key, key, (CACHE_KEY - 1) * sizeof(float)) == 0;
}

/* Binds the picture as the target, the scissor on the part to redraw. The
 * scene's size is divided by divisor (0: as the picture is usually kept).
 * inParts: a room that has to be redrawn whole is, but a band each time. */
static bool CacheBegin(ScreenCache *cache, int sceneWidth, int sceneHeight, const float key[CACHE_KEY], int divisor,
                       bool inParts)
{
    bool room = cache != &sGlassCache && NxEnv_Static();
    bool still = room || (cache == &sGlassCache && NxEnv_GlassStatic());
    bool blur = room && gNxSettings.roomBlur != NX_BLUR_OFF;
    int width = divisor ? (sceneWidth + divisor - 1) / divisor : (room || CACHE_FULL_SIZE ? sceneWidth : (sceneWidth + 1) / 2);
    int height = divisor ? (sceneHeight + divisor - 1) / divisor : (room || CACHE_FULL_SIZE ? sceneHeight : (sceneHeight + 1) / 2);
    bool whole = false;

    int bands = CacheBands();

    cache->moved = false;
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
        /* (But for its last, the flowers': the view is the same.) */
        cache->moved = memcmp(cache->key, key, (CACHE_KEY - 1) * sizeof(float)) != 0;
        memcpy(cache->key, key, sizeof(cache->key));
        whole = true;
    }
    if (whole)
        cache->unpainted = inParts ? bands : 0;
    whole = whole && !inParts;
    if (!whole && still && cache->unpainted-- <= 0)
    {
        cache->unpainted = 0;
        return false;
    }
    NxGfxTexture *depth = room ? NxPost_CacheDepth(width, height) : NULL;
    if (room && !depth && sRoomDepth
        && (NxGfx_TextureWidth(sRoomDepth) != width || NxGfx_TextureHeight(sRoomDepth) != height))
        DeleteTexture(&sRoomDepth);
    if (room && !depth && !sRoomDepth)
        sRoomDepth = NxGfx_CreateTexture(width, height, NXG_DEPTH24, 1, 0, NXG_SAMPLE_NEAREST,
                                           NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
    NxGfx_SetTarget(cache->texture, room && !depth ? sRoomDepth : depth);
    if (whole)
        NxGfx_Scissor(true, 0, 0, width, height);
    else
    {
        int band = cache->band % bands;
        int y0 = (int)(band * height / bands), y1 = (int)((band + 1) * height / bands);
        NxGfx_Scissor(true, 0, y0, width, y1 - y0);
        cache->band = (band + 1) % bands;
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

enum { HIDDEN_POINTS = 8, HIDDEN_CORNERS = 2 * HIDDEN_POINTS };

/* What a solid with these corners hides of a width x height picture, less a
 * margin (pixels) all around: a convex outline, or 0 corners. */
static unsigned HiddenOutline(const float (*points)[3], unsigned count, int width, int height, float margin,
                              float out[HIDDEN_CORNERS][2])
{
    float p[HIDDEN_POINTS][2];
    unsigned corners = count, from = 0, at;
    bool taken[HIDDEN_POINTS] = {false};
    unsigned hull[HIDDEN_POINTS], hullCount = 0;

    for (unsigned i = 0; i < count; i++)
    {
        float clip[4];

        Transform(&sViewProjection, points[i], clip);
        if (clip[3] < 1)
            return 0; /* beside the camera, or behind it */
        p[i][0] = (clip[0] / clip[3] + 1) / 2 * width, p[i][1] = (clip[1] / clip[3] + 1) / 2 * height;
        if (p[i][0] < p[from][0] || (p[i][0] == p[from][0] && p[i][1] < p[from][1]))
            from = i;
    }
    /* Around them, from the leftmost: always the next with none to its right. */
    at = from;
    do
    {
        unsigned next = at;

        taken[at] = true, hull[hullCount++] = at;
        for (unsigned i = 0; i < count; i++)
        {
            float ax = p[next][0] - p[at][0], ay = p[next][1] - p[at][1];
            float bx = p[i][0] - p[at][0], by = p[i][1] - p[at][1];

            if (i != at && (next == at || ax * by - ay * bx < 0))
                next = i;
        }
        at = next;
    } while (at != from && !taken[at] && hullCount < count);
    corners = hullCount;
    for (unsigned i = 0; i < corners; i++)
        memcpy(out[i], p[hull[i]], sizeof(out[i]));
    /* Each side moved in: what is left on its inner side. */
    for (unsigned s = 0; s < hullCount; s++)
    {
        const float *a = p[hull[s]], *b = p[hull[(s + 1) % hullCount]];
        float nx = a[1] - b[1], ny = b[0] - a[0], length = hypotf(nx, ny), in[HIDDEN_CORNERS][2];
        unsigned inCount = corners;

        if (length < 1e-3f)
            continue;
        nx /= length, ny /= length;
        memcpy(in, out, sizeof(in));
        corners = 0;
        for (unsigned i = 0; i < inCount; i++)
        {
            const float *u = in[i], *v = in[(i + 1) % inCount];
            float du = (u[0] - a[0]) * nx + (u[1] - a[1]) * ny - margin;
            float dv = (v[0] - a[0]) * nx + (v[1] - a[1]) * ny - margin;

            if (du >= 0 && corners < HIDDEN_CORNERS)
                memcpy(out[corners++], u, sizeof(out[0]));
            if ((du >= 0) != (dv >= 0) && corners < HIDDEN_CORNERS)
            {
                float t = du / (du - dv);

                out[corners][0] = u[0] + (v[0] - u[0]) * t, out[corners++][1] = u[1] + (v[1] - u[1]) * t;
            }
        }
    }
    return corners >= 3 ? corners : 0;
}

/* Into the kept picture's depth, in front of the room to be drawn: the
 * machine's body, closed by the playfield, and its backbox. Not up to their
 * edges: the room's blur takes from around each pixel, and the machine shakes
 * over the picture. What is left out is painted once the view stays. */
static void HideBehindMachine(ScreenCache *cache)
{
    /* (From machine.py, a little inside.) */
    float front = BonusCabinet() ? BonusLength() : 468;
    const float body[8][3] = {{-16, -18, 0}, {272, -18, 0}, {-16, front, 0}, {272, front, 0},
                              {-16, -18, -78}, {272, -18, -78}, {-16, front, -78}, {272, front, -78}};
    static const float backbox[4][3] = {{-42, -25.7f, 60}, {298, -25.7f, 60}, {-42, -48, 232}, {298, -48, 232}};
    float margin = 2 + 12.0f * cache->height / 480 + (cache->mipmapped ? 3 * exp2f(RoomBlurLod(cache->height)) : 1);
    float vertices[2 * 3 * HIDDEN_CORNERS][3];
    unsigned count = 0;

    if (!HasMachine() || SkyPillar())
        return;
    for (int part = 0; part < (DisplayShown() ? 2 : 1); part++)
    {
        float outline[HIDDEN_CORNERS][2];
        unsigned corners = part ? HiddenOutline(backbox, 4, cache->width, cache->height, margin, outline)
                                : HiddenOutline(body, 8, cache->width, cache->height, margin, outline);

        for (unsigned i = 2; i < corners; i++)
            for (unsigned k = 0; k < 3; k++)
            {
                const float *c = outline[k == 0 ? 0 : i - 2 + k];

                vertices[count][0] = c[0] / cache->width * 2 - 1, vertices[count][1] = c[1] / cache->height * 2 - 1;
                vertices[count++][2] = 0;
            }
    }
    if (count == 0)
        return;
    cache->unpainted = sBehind == 1 ? CacheBands() : 0;

    static const NxGfxLayout layout = {
        .count = 1, .attrs = {{0, 3, NXG_ATTR_FLOAT, 0, 0}}, .stride = {3 * sizeof(float)}};
    NxGfxState state = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_ALWAYS);
    NxGfxData stream = NxGfx_Transient(vertices, count * sizeof(vertices[0]), NULL);
    Mat4 identity = Identity();

    state.colourMask = 0;
    NxGfx_SetState(&state);
    NxGfx_SetProgram(NXG_PROG_DEPTH_ONLY);
    memcpy(sDepthU.mvp, identity.m, sizeof(sDepthU.mvp));
    NxGfx_SetUniforms(&sDepthU, sizeof(sDepthU));
    NxGfx_Draw(&layout, &stream, NXG_TRIANGLES, 0, count, 1);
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
        NxGfxTexture *in = i == 0 ? src : dst;
        float h[4] = {r * (i == 0 ? srcScale : 1) / (float)NxGfx_TextureWidth(in), 0, 0, 0};
        float v[4] = {0, r / (float)NxGfx_TextureHeight(tmp), 0, 0};
        NxGfx_SetUniforms(h, sizeof(h));
        NxGfx_BindTexture(0, in);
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
    GaussianInto(sRoomShown->texture, sRoomBlur[0], sRoomBlur[2], half, 4);
    GaussianInto(sRoomBlur[0], sRoomBlur[1], sRoomBlur[2], sqrtf(whole * whole - half * half), 1);
    sRoomBlurMade = lod;
}
#endif

/* The background into its picture, bound by CacheBegin. */
static void PaintRoom(ScreenCache *cache, bool hide)
{
    if (NxEnv_Static())
        NxGfx_ClearDepth(1);
    if (hide && sBehind && NxEnv_Static())
        HideBehindMachine(cache);
    DrawEnvironment();
    CacheEnd();
}

/* The kept pictures brought up to date, for a scene width x height. opening:
 * the view is one of the opening's, moving (flight) or not (the collection). */
static void UpdateCaches(int width, int height, bool flight, bool opening)
{
    float key[CACHE_KEY];
#ifdef __SWITCH__
    /* During the opening camera flight on Switch (handheld and docked) the
     * background redraws every frame: render it at 1/3 resolution while moving,
     * then full native resolution once landed. */
    bool flightEnv = flight;
#else
    bool flightEnv = false;
    (void)flight;
#endif
    int envW = flightEnv ? (width + 2) / 3 : width;
    int envH = flightEnv ? (height + 2) / 3 : height;

    if (gNxSettings.background != NX_BG_LITTLEROOT)
        NxEnv_ReleaseVillage();
    /* (Not from the opening's views, which have their own size, nor behind the
     * collection's hands, whose pictures are drawn once and kept.) */
    bool halved = sRoomHalf && gNxSettings.background == NX_BG_LITTLEROOT && KeepPictures() && !flight && !opening
                  && sHandUnits <= 0;
    if (!halved && sRoomShown != &sEnvCache)
    {
        sRoomShown = &sEnvCache;
        sEnvCache.sceneWidth = 0; /* (it may be part painted) */
    }
    if (gNxSettings.background != NX_BG_LITTLEROOT || !KeepPictures())
        DeleteTexture(&sMovingRoom.texture);
    if (sRoomDepth && (!KeepPictures() || !NxEnv_Static() || (!halved && NxPost_CacheDepth(envW, envH))))
        DeleteTexture(&sRoomDepth);
    if (!KeepPictures())
        return;
    CacheKey(key);
    if (gNxSettings.background != NX_BG_BLACK)
    {
        /* On Switch handheld, keep Littleroot's distant flowers static once
         * cached so the 3D village does not spike every 16 frames. */
        if (gNxSettings.background == NX_BG_LITTLEROOT
#ifdef __SWITCH__
            && gNxBigScreen
#endif
        )
            key[26] = NxEnv_FlowerFrame(sTime);
        bool redrawn = false;
        /* (The opening flight's picture is of this view too, but smaller.) */
        if (halved && !(CacheHolds(&sEnvCache, width, height, key) && sEnvCache.width == width)
            && !(sRoomShown == &sMovingRoom && CacheHolds(&sMovingRoom, width, height, key)))
        {
            /* The view moves. (What the machine hides stays unpainted here.) */
            sMovingRoom.sceneWidth = 0; /* whole, also in a view it already had */
            sRoomRest = 0;
            redrawn = CacheBegin(&sMovingRoom, width, height, key, 2, false);
            PaintRoom(&sMovingRoom, true);
            sMovingRoom.unpainted = 0;
            sRoomShown = &sMovingRoom;
            sEnvCache.sceneWidth = 0; /* of no view now */
        }
        else if (halved && sRoomShown == &sMovingRoom && Following() && ++sRoomRest < ROOM_REST)
            ; /* The view after the ball soon moves again: not whole for a moment. */
        else if (CacheBegin(&sEnvCache, width, height, key, flightEnv ? 3 : 0, halved))
        {
            /* (Not from the opening's views: the board has seams there that
             * show a pixel or two of the room.) */
            PaintRoom(&sEnvCache, sEnvCache.moved && !opening && !halved);
            if (sEnvCache.unpainted == 0)
                sRoomShown = &sEnvCache;
            redrawn = sRoomShown == &sEnvCache;
        }
        key[26] = 0;
        if (redrawn && sRoomShown->mipmapped)
            NxGfx_GenerateMipmaps(sRoomShown->texture);
#ifndef __SWITCH__
        if (sRoomShown->mipmapped && sRoomShown->texture != NULL)
            MakeRoomBlur(sRoomShown->width, sRoomShown->height, RoomBlurLod(sRoomShown->height), redrawn);
#endif
    }
    if (gNxSettings.glass && Uploaded(&sGlass)
#ifdef __SWITCH__
        && (!flight || gNxBigScreen)
#endif
        && CacheBegin(&sGlassCache, width, height, key, 0, false))
    {
        NxGfx_ClearColour(0, 0, 0, 0);
        sState = kOpaque;
        DrawGlassReflection(0, 0);
        CacheEnd();
    }
}

static float sLastIntro = -1;
static float sSceneInverse[2]; /* one over the size this frame's scene is drawn at */

static void DrawGlass(const NxTableState *state)
{
    if (!gNxSettings.glass || !Uploaded(&sGlass))
        return;
#ifdef __SWITCH__
    if (sFlightActive && !gNxBigScreen)
        return;
#endif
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
        memcpy(sU.invScene, sSceneInverse, sizeof(sU.invScene));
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

static void DrawPlants(const NxTableState *state, bool depth)
{
    if (sTable != 3 || !gNxSettings.pokemon3d)
        return;
    if (!depth)
        Material(1, 1, 1, 1);
    for (unsigned i = 0; i < state->actorCount; i++)
    {
        const NxTableActor *actor = &state->actors[i];
        Mesh *mesh = PlantMesh(actor);
        if (!mesh)
            continue;
        const NxTableSprite *first = &state->sprites[actor->first];
        int flowers = actor->tilePose[1];
        float x = actor->x + first->x + (flowers & 1 ? 12 : 16);
        float y = actor->y + first->y + (flowers == 3 ? 32 : 24);
        if (actor->support == NX_SUPPORT_FIELD)
            x = fminf(204, fmaxf(36, x));
        // The lower cards extend past the sloping banks. Plant their
        // roots on the meadow, just inside the edge of the playable area.
        else if (y >= 112)
        {
            y -= x > 120 ? 14 : 8;
            x += x > 120 ? -5 : 3;
        }
        Mat4 model = Translation(x + state->shakeX, y + state->shakeY, 0);
        if (depth)
        {
            Mat4 mvp = Multiply(&sLightViewProjection, &model);
            memcpy(sDepthU.mvp, mvp.m, sizeof(sDepthU.mvp));
        }
        else
            Model(&model);
        DrawMesh(mesh);
    }
}

static void DrawIceTrap(const NxTableState *state, bool depth)
{
    if (!UseIceTrap() || state->iceStage < 0)
        return;
    float p[3], base;
    BallPosition(state, p, &base);
    Mat4 model = Translation(p[0] + state->iceShake, p[1], base);
    Mesh *mesh = &sIceTrap[state->iceStage];
    if (depth)
    {
        Mat4 mvp = Multiply(&sLightViewProjection, &model);
        memcpy(sDepthU.mvp, mvp.m, sizeof(sDepthU.mvp));
    }
    else
    {
        Model(&model);
        Textured(sWhite);
        Material(1, 1, 1, state->iceStage < 5 ? .82f : 1);
        sU.specular = .7f;
    }
    DrawMesh(mesh);
    if (!depth)
        sU.specular = 0;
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
    const Mesh *meshes[] = {FloorMesh(), DrainOpen() ? &sDrainLip : FloorMesh(), &sCrystals, &sModelTops, &sModelSides, &sModelRampTops, &sModelLiveTops, &sWalls,
                            &sWallTops, &sCabinetTops, &sFaces, &sRamps, &sRampSides,
                            &sShopLeaves[0], &sShopLeaves[1], &sShop, &sShopSign};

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
    DrawGbDepth(state, &sLightViewProjection, true);
    DrawGbBonusDepth(state, &sLightViewProjection, true);
    memcpy(sDepthU.model, model.m, sizeof(sDepthU.model));
    if (Uploaded(&sCanopy))
    {
        Mat4 canopy = CanopyModel(state);
        mvp = Multiply(&sLightViewProjection, &canopy);
        memcpy(sDepthU.mvp, mvp.m, sizeof(sDepthU.mvp));
        DrawMesh(&sCanopy);
    }
    DrawNet(state, true);
    DrawPlants(state, true);
    DrawBoulders(state, true);
    DrawIceTrap(state, true);
    float p[3], base;
    if (BallPosition(state, p, &base))
    {
        Mat4 m = BallModel(p, BallScale(&state->ball) * BallFade(&state->ball));
        DrawBallParts(&m, state->ball.opening, true, 1, 0);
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

/* The table's program's per-frame state: the effects' maps and switches. */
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
    float ballRadius = BALL_RADIUS * BallScale(&state->ball) * BallFade(&state->ball);
    sU.contact[3] = BallPosition(state, sU.contact, &base) && ballRadius > 0 ? 1.0f / ballRadius : 0;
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

/* Far-plane background pass drawn after opaque table geometry so hardware
 * Early-Z/LRZ rejects covered pixels and NXG_BLEND_UNDER (DST_OVER) preserves
 * 1px outline overhangs without disturbing their depth. */
static void DrawDeferredBackground(const NxTableState *state, int sceneHeight)
{
    if (!KeepPictures())
    {
        Mat4 inverse = Inverse(&sViewProjection);
        float footprint[4];

        MachineFootprint(footprint);
        NxEnv_DrawUnder(inverse.m, sEye, FloorZ(), footprint, sTime);
    }
    else if (sRoomShown->mipmapped)
    {
        float focus[4] = {RoomBlurLod(sRoomShown->height > 0 ? sRoomShown->height : sceneHeight), 0,
                          gNxSettings.background == NX_BG_LITTLEROOT, gNxSettings.reduceMotion ? 0 : state->intro};
        NxGfxState bgState = NXG_STATE(NXG_BLEND_UNDER, NXG_DEPTH_TEST_ONLY);
        NxGfxTexture *blurHalf = sRoomShown->texture, *blurWhole = sRoomShown->texture;
#ifndef __SWITCH__
        if (sRoomBlur[0] != NULL && sRoomBlur[1] != NULL && sRoomBlurMade >= 0)
            focus[1] = 1, blurHalf = sRoomBlur[0], blurWhole = sRoomBlur[1];
#endif

        NxGfx_SetProgram(NXG_PROG_ROOM_FOCUS);
        NxGfx_SetState(&bgState);
        NxGfx_SetUniforms(focus, sizeof(focus));
        Bind(0, sRoomShown->texture);
        Bind(1, blurHalf);
        Bind(2, blurWhole);
        NxGfx_DrawQuad();
    }
    else
    {
        NxGfxState bgState = NXG_STATE(NXG_BLEND_UNDER, NXG_DEPTH_TEST_ONLY);

        NxGfx_SetProgram(NXG_PROG_BG_COPY);
        NxGfx_SetState(&bgState);
        Bind(0, sRoomShown->texture);
        NxGfx_DrawQuad();
    }
    UseProgram(NXG_PROG_TABLE);
    Textured(sWhite);
    Bind(UNIT_TEX1, sFloorTex ? sFloorTex : sWhite);
    Bind(UNIT_SHAPE, sShapeTex ? sShapeTex : sWhite);
}

/* The painted look of what is drawn next: cel shading, outlines and each main
 * table's own paint (table.frag: uEye.w). The board and the machine's parts
 * have it with the remastered board, whatever the Pokémon option says; the
 * loose objects with the 3D Pokémon, whatever board is under them. */
static float sBoardFinish;

static void Finish(bool board)
{
    sU.eye[3] = board ? sBoardFinish : !gNxSettings.pokemon3d ? 0 : sBoardFinish > 0 ? sBoardFinish : 1;
}

/* Once a frame. */
static void UpdateTelevision(const NxTableState *state, bool entered)
{
    // From lower than that (27 degrees) the item shows over it.
    bool behind = false, over = CAMERA_PITCH > .47f;
    for (unsigned a = 0; sTable == 1 && over && a < state->actorCount; a++)
        behind = behind || (state->actors[a].kind == NX_FX_PICKUP && BoardEffect(&state->actors[a])
                            && state->actors[a].tilePose[0] >> 4 == 6);
    float step = 1.f / TELEVISION_FADE;
    sTelevision.clear = entered ? behind : fminf(1, fmaxf(0, sTelevision.clear + (behind ? step : -step)));
}

/* The television, see-through, over what is behind it. */
static void DrawTelevision(const NxTableState *state)
{
    if (sTable != 1 || sTelevision.clear <= 0)
        return;
    TableUniforms saved = sU;
    NxGfxState before = sState;
    Mesh body = MeshRange(&sModelSides, sTelevision.first, sModelSides.uploadedIndices);
    float opacity = 1 - TELEVISION_CLEAR * sTelevision.clear;
    Mat4 model = Translation(state->shakeX, state->shakeY, 0);
    Finish(true);
    Model(&model);
    Textured(sWhite);
    SetLight(true);
    Material(1, 1, 1, opacity);
    // Its depth first, so that only its face shows, and a little nearer than
    // its ink, which is left with the edges.
    sState = NXG_STATE(NXG_BLEND_ALPHA, NXG_DEPTH_LEQUAL);
    sState.depthSlope = -2, sState.depthBias = -TELEVISION_BIAS;
    sState.colourMask = 0;
    DrawMesh(&body);
    if (sU.eye[3])
    {
        TableUniforms table = sU;
        UseProgram(NXG_PROG_POKEMON);
        sU.mode = 1;
        sU.alphaRef = opacity - 1;
        Material(1, 1, 1, .38f);
        sState = NXG_STATE(NXG_BLEND_ALPHA, NXG_DEPTH_TEST_ONLY);
        DrawMesh(&body);
        UseProgram(NXG_PROG_TABLE);
        Textured(sWhite);
        sU = table;
    }
    sState = NXG_STATE(NXG_BLEND_ALPHA, NXG_DEPTH_LEQUAL);
    sState.depthSlope = -2, sState.depthBias = -TELEVISION_BIAS;
    DrawMesh(&body);
    if (sTelevision.picture != ~0u)
    {
        Mesh picture = MeshRange(&sDecals, sTelevision.picture, sTelevision.picture + 6);
        model = Identity();
        Model(&model);
        Textured(sAtlasTex);
        SetLight(false);
        sState.depthBias = -2 * TELEVISION_BIAS;
        DrawMesh(&picture);
    }
    sState = before;
    sU = saved;
}

static void DrawScene(const NxTableState *state, int sceneHeight, bool deferBg)
{
    Mat4 model = Translation(state->shakeX, state->shakeY, 0);

    sDebugFloor = FloorMesh();
    UseProgram(NXG_PROG_TABLE);
    SetLight(true);
    SetEffects(state);
    Vec3(sU.eye, sEye[0], sEye[1], sEye[2]);
    // Only Ruby replaces the shop geometry. Sapphire uses its atlas in mode 11.
    bool rubyFinish = sTable == 0 && sTableModel && gNxSettings.remastered;
    sBoardFinish = rubyFinish ? 2 : (sTable == 1 && sLightsOn ? 3 : gNxSettings.remastered);
    bool fieldFinish = rubyFinish || (sTable == 1 && sLightsOn);
    Finish(true);
    unsigned inserts = sTable == 1 ? sSapphireInserts | (state->bonusMultiplier << 7) : state->rubyInserts;
    sU.display[1] = inserts | (sTrapOpening << 5);
    sU.display[2] = 4 + state->rubyTarget; /* guide_lights UV tag */
    sU.display[3] = state->rubyTargetTimer / 45.f;
    /* Borrow the ball reflection sampler for the playfield. */
    if (fieldFinish && sFieldInserts)
        Bind(UNIT_FLOOR_ART, sFieldInserts);
    sU.specular = 0;
    sU.cut = 0;
    sState = NXG_STATE(NXG_BLEND_ALPHA, NXG_DEPTH_LEQUAL);
    Model(&model);

    /* Depth-only prepass for the opaque 3D walls, ramps, cabinet and opaque 3D
     * Pokémon so hardware Early-Z / Hi-Z rejects hidden floor, wall, and
     * Pokemon self-overdraw fragments while preserving outline draw order. */
    const Mesh solidSides = SolidSides();
    if (sTableModel != NULL && !(sDebug & DEBUG_FLOOR_ONLY))
    {
        UseProgram(NXG_PROG_DEPTH);
        memcpy(sDepthU.mvp, sU.mvp, sizeof(sDepthU.mvp));
        sDepthU.alphaRef = 0;
        sState = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_LEQUAL);
        sState.colourMask = 0;
        DrawMesh(&sModelTops);
        DrawMesh(&sModelRampTops);
        DrawMesh(&solidSides);
        DrawMesh(&sShop);
        DrawMesh(&sShopSign);
        DrawGbDepth(state, &sViewProjection, false);
        DrawGbBonusDepth(state, &sViewProjection, false);
        memcpy(sDepthU.mvp, sU.mvp, sizeof(sDepthU.mvp));
        /* (The tower only in its place: rising, its shader cuts it at the front.) */
        if (sTable == 0 || (SkyPillar() && !state->towerShift))
            DrawMesh(&sModelLiveTops);
        if (sTable == 1 && Uploaded(&sNet) && state->netFrame != 255)
        {
            Mat4 netM = BasketRock(state);
            netM.m[12] += state->shakeX;
            netM.m[13] += state->shakeY;
            Mat4 netMvp = Multiply(&sViewProjection, &netM);
            memcpy(sDepthU.mvp, netMvp.m, sizeof(sDepthU.mvp));
            DrawMesh(&sNet);
        }
        for (unsigned i = 0; i < sMonCount; i++)
        {
            if (sMons[i].pose >= MON_MESH_COUNT)
            {
                unsigned k = sMons[i].pose - MON_MESH_COUNT;
                if (sMons[i].fade < 1.0f || sBosses[k].drowned >= .04f)
                    continue;
            }
            const Mat4 *m = &sMons[i].model;
            Mat4 monMvp = Multiply(&sViewProjection, m);
            memcpy(sDepthU.mvp, monMvp.m, sizeof(sDepthU.mvp));
            DrawMesh(MonMesh(i));
        }
        UseProgram(NXG_PROG_TABLE);
        sState = NXG_STATE(NXG_BLEND_ALPHA, NXG_DEPTH_LEQUAL);
    }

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
    else if ((GbTable() || GbBonusTable()) && sTableModel)
        Textured(sModelRampTex);
    else
        FloorTextured();
    /* The floor has no cutout. Reuse its shape sampler for remastered detail. */
    if (sFloorDetails && gNxSettings.remastered)
    {
        Bind(UNIT_SHAPE, sFloorDetails);
        sU.mode = sTable == 0 ? 10 : 11;
        UseLights(true);
    }
    DrawMesh(FloorMesh());
    if (DrainOpen())
    {
        /* Without their depth: only the front wall cuts what comes up out of
         * the gap, leaning back over the sand and the lip. */
        sState.depth = NXG_DEPTH_TEST_ONLY;
        DrawMesh(&sDrainLip);
        DrawMesh(&sDrain);
        sState.depth = NXG_DEPTH_LEQUAL;
    }
    UseLights(false);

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
        /* (Before the ink, which stands on it.) */
        if (GbTable() || GbBonusTable())
        {
            Textured(sModelRampTex);
            DrawMesh(&sModelRampTops);
        }
        BoardOutline(&solidSides, .38f);
        BoardOutline(&sShop, .38f);
        BoardOutline(&sShopSign, .38f);
        Textured(sModelTopTex);
        if (Uploaded(&sCanopy) && !gNxSettings.remastered)
            sU.mode = 9;
        /* Sapphire reads the title strip from the insert atlas on the lip. */
        DrawMesh(&sModelTops);
        if (fieldFinish && sFieldInserts)
            Bind(UNIT_FLOOR_ART, sFloorTex);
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
        if (sU.rubyLight[0] && !GbTable())
            sU.mode = 5;
        /* Bonus cabinets use the spare ramp sheet for backlit artwork. */
        if (BonusCabinet())
            SetLight(false);
        if (!GbTable() && !GbBonusTable())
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
        DrawMesh(&solidSides);
#ifdef RUBY_MODEL_DOORLEFT
        if (sTable == 0)
        {
#ifdef RUBY_MODEL_SHOP
            /* A painted sheet, smooth in every art setting. */
            int art = sU.art;
            sU.art = 1;
            Textured(sShopTex);
            DrawMesh(&sShop);
            DrawShopSign();
#endif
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
#ifdef RUBY_MODEL_SHOP
            sU.art = art;
            Textured(sWhite);
#endif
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
        if (sTable == 4 && state->groundLight > 0)
        {
            Textured(sModelTopTex);
            Material(state->groundLight, state->groundLight, state->groundLight, 1);
            SetLight(false);
            sState.blend = NXG_BLEND_ADD;
            DrawMesh(&sGroundGlow);
            sState.blend = NXG_BLEND_ALPHA;
            SetLight(true);
        }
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
    DrawGbRed(state);
    DrawGbBonus(state);
    DrawDisplay(state);
    DrawBackglass(state);

    Textured(sWhite);
    Finish(false);
    DrawNet(state, false);
    DrawPlants(state, false);
    DrawBoulders(state, false);
    Finish(true);
    if (!OnBonusBoard())
    {
        DrawLauncher(state);
        for (unsigned side = 0; side < 2; side++)
        {
            Mat4 local = Scaling(side ? -1 : 1, 1, 1);
            local.m[12] = side ? GbTable() ? 239.5f : 240 : 0;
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
    Finish(false);
    if (deferBg)
        DrawDeferredBackground(state, sceneHeight);
    DrawBall(state);
    DrawIceTrap(state, false);

    const Mesh *gravity = GravityMesh(state);
    if (gravity)
    {
        const NxTableActor *well = &state->actors[state->gravityActor - 1];
        float cycle = gNxSettings.reduceMotion ? 0 : well->tilePose[1] / 35.f;
        Mat4 origin = Translation(well->x + state->shakeX, well->y + state->shakeY, 0);
        // Six identical pairs of rays meet seamlessly across the cycle.
        Mat4 spin = RotationZ(cycle * (float)M_PI / 3);
        model = Multiply(&origin, &spin);
        Model(&model);
        Textured(sWhite);
        Material(1.35f, 1.17f, 1.3f, .86f);
        SetLight(false);
        sState.depth = NXG_DEPTH_TEST_ONLY;
        DrawMesh(gravity);
        if (sGravitySparks.vertices && sGravityGlow.vertices)
        {
            GravityParticles(cycle);
            Model(&origin);
            Material(1.15f, 1.1f, 1.2f, .98f);
            DrawMesh(&sGravitySparks);
            sState.blend = NXG_BLEND_ADD_ALPHA;
            Material(.68f, .21f, 1, .35f);
            DrawMesh(&sGravityGlow);
            sState.blend = NXG_BLEND_ALPHA;
        }
        sState.depth = NXG_DEPTH_LEQUAL;
    }

    /* The game's own sprites: flat ones on the table, then standing ones. */
    model = Identity();
    Model(&model);
    Textured(sAtlasTex);
    Material(1, 1, 1, 1);
    SetLight(false);
    sState.depthSlope = -1, sState.depthBias = -2;
    if (sLeds.indexCount)
    {
        /* The display's LEDs, a pixel each: from the atlas itself, not from
         * its redraw (HQ art). First: its frame and the effects lie over it. */
        UseProgram(NXG_PROG_LED);
        Bind(UNIT_TEX0, sAtlasTex);
        float display[4];
        memcpy(display, sU.display, sizeof(display));
        LedUniforms(LED_WIDTH, LED_HEIGHT, 1);
        sState.depth = NXG_DEPTH_TEST_ONLY;
        DrawMesh(&sLeds);
        DrawMesh(&sLedBars);
        sState.depth = NXG_DEPTH_LEQUAL;
        sU.specular = sU.emission = 0;
        memcpy(sU.display, display, sizeof(display));
        UseProgram(NXG_PROG_TABLE);
        Textured(sAtlasTex);
    }
    if (sTelevision.clear > 0 && sTelevision.picture != ~0u)
    {
        Mesh before = MeshRange(&sDecals, 0, sTelevision.picture);
        Mesh after = MeshRange(&sDecals, sTelevision.picture + 6, sDecals.uploadedIndices);
        DrawMesh(&before);
        DrawMesh(&after);
    }
    else
        DrawMesh(&sDecals);
    /* Standing sprites are flat cut-outs of things with volume: a little
     * depth towards the camera keeps them out of the walls they touch. */
    if ((sTable == 0 || GbTable()) && sTableModel)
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
                if ((CatchPose(sMons[i].pose) && sMons[i].beamTick) || sMons[i].footZ <= -1000)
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
                float back = sMons[i].pose >= MON_PICKUP ? 0 : 3; // the item floats right over it
                Mat4 t = Translation(m->m[12], m->m[13] - back, sMons[i].footZ + .45f);
                Mat4 scale = sMons[i].pose == MON_CAVE ? Scaling(3.2f, 1.85f, 1) : Scaling(1.52f, 1.14f, 1);
                if (sMons[i].pose >= MON_PICKUP) // as large as the item, while it appears
                {
                    float k = sqrtf(m->m[0] * m->m[0] + m->m[1] * m->m[1] + m->m[2] * m->m[2]);
                    scale = Scaling(1.52f * k, 1.14f * k, 1);
                }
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
            const float *own = sBosses[k].tint;
            bool plain = sTable == NX_TABLE_GB_SEEL; // of one colour (mode 1's ink, by its own)
            if (plain)
                Material(own[0], own[1], own[2], .48f);
            else
                Material(.34f, .34f, .5f, .48f);
            sU.mode = plain, sU.glow = 0;
            sU.alphaRef = 1 - sBosses[k].drowned * sMons[i].fade;
            sState.depth = NXG_DEPTH_LEQUAL;
            Model(&flat);
            Bind(UNIT_TEX0, ArtOf(FrameArt(sBossTexture[sBosses[k].boss])));
            DrawMesh(MonMesh(i));
            Bind(UNIT_TEX0, ArtOf(FrameArt(sMonTexture)));
        }
        NxGfxTexture *curTex = sMonTexture;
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
                if (sMons[i].pose >= MON_PICKUP && sMons[i].pose < MON_MESH_COUNT)
                    sU.glow = sMons[i].emission; // the evolution's item, white as it appears
                Model(&sMons[i].model);
                /* Outline pass samples no texture; body pass only rebinds on change. */
                if (!outline)
                {
                    NxGfxTexture *want = own ? own : sMonTexture;
                    if (want != curTex)
                    {
                        Bind(UNIT_TEX0, ArtOf(FrameArt(want)));
                        curTex = want;
                    }
                }
                DrawMesh(MonMesh(i));
            }
        }
        if (curTex != sMonTexture)
            Bind(UNIT_TEX0, ArtOf(FrameArt(sMonTexture)));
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
    DrawBoardEffects(state);
    DrawTelevision(state);
    DrawCapture(state);
    DrawLostBall(state);
    DrawGlass(state);
}

#if !defined(__SWITCH__) && !defined(NX_PHONE)
/* PINBALL_DUMP_TEX=1 (PC): on the frames dumped, the pictures the table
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

/* A lens over the whole screen (NxBoardFrame.lensAlpha: Kecleon's Scope),
 * blended as the GBA blends it: the GBA screen at the overlay picture's scale,
 * its centre (the rings') on the screen's, or, where the screen is taller than
 * wide and the board only its lower part, on the board's; its scan lines run on
 * to the screen's edges. */
#define LENS_ROWS 1024
static void DrawLens(const NxBoardFrame *frame, int width, int height, float scale)
{
    static uint32_t pixels[240 * LENS_ROWS];

    if (frame->lensAlpha == 0)
        return;
    if (sLensTex == NULL
        && (sLensTex = NxGfx_CreateTexture(240, LENS_ROWS, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, 0)) == NULL)
        return;
    float pictureTop = (height - 160 * scale) / 2, x0, centre;
    if (height > width && NxTable_BoardToScreen(BOARD_WIDTH / 2, BonusLength() / 2, 0, &x0, &centre))
        /* All it draws on the screen (its last 12 rows are only scan lines),
         * wherever the player's camera has the board. */
        pictureTop = fmaxf(0, fminf(centre - 80 * scale, height - 148 * scale));
    int above = pictureTop > 0 ? (int)ceilf(pictureTop / scale) : 0; /* rows beyond the picture */
    int below = (int)ceilf((height - pictureTop) / scale) - 160;
    above = above > LENS_ROWS - 160 ? LENS_ROWS - 160 : above;
    below = below < 0 ? 0 : below > LENS_ROWS - 160 - above ? LENS_ROWS - 160 - above : below;
    unsigned rows = (unsigned)(above + 160 + below);
    NxGba_DecodeLens(frame, (unsigned)above, rows, pixels);
    NxGfx_Upload(sLensTex, 0, 0, 0, 240, (int)rows, pixels, 0);
    float w = 240 * scale, h = rows * scale, x = (width - w) / 2, y = pictureTop - above * scale;
    float v1 = rows / (float)LENS_ROWS;
    DrawFlat(sLensTex, NXG_BLEND_ALPHA, x, y, w, h, width, height, 0, 0, 1, v1, 1, 1, 1, 1);
    if (x > 0)
    {
        DrawFlat(sLensTex, NXG_BLEND_ALPHA, 0, y, x, h, width, height, 0, 0, 0.5f / 240, v1, 1, 1, 1, 1);
        DrawFlat(sLensTex, NXG_BLEND_ALPHA, x + w, y, width - x - w, h, width, height, 239.5f / 240, 0, 1, v1, 1, 1,
                 1, 1);
    }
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

void NxTable_DrawImageOver(NxGfxTexture *texture, const float uv[4], float x, float y, float w, float h,
                           int width, int height)
{
    DrawFlat(texture, NXG_BLEND_ALPHA, x, y, w, h, width, height, uv[0], uv[1], uv[2], uv[3], 1, 1, 1, 1);
}

static void StartCamera(void);

#ifdef ROM_IMPORT
void NxTable_Restart(void)
{
    sTime = 0;
    sTable = -1;
    sPrepared = sPreparing = -1;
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
    GPU_SCENE,   /* table, sprites, ball */
    GPU_POST,    /* resolve, bloom, compose */
    GPU_OVERLAY, /* banners, HUD */
    GPU_MENUS = NX_TABLE_MARK_MENUS, /* the frontend's, over the table (nx_platform.c) */
    GPU_MARKS
};
static const char *const kGpuMarkNames[GPU_MARKS] = {"", "layers", "maps", "shadow", "env", "scene", "post", "overlay", "menus"};
static struct
{
    uint64_t layers, sprites, overlay, total;
    uint64_t gpu[GPU_MARKS], gpuWorst;
    unsigned frames, gpuFrames, gpuLate; /* late: over 16 ms */
    unsigned layerDrawn, atlasDrawn, overlayDrawn; /* frames each was redrawn in */
    int sceneWidth, sceneHeight; /* the last frame's */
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
        uint64_t whole = t[GPU_MARKS - 1] - t[0];

        sProfile.gpu[0] += whole;
        sProfile.gpuWorst = whole > sProfile.gpuWorst ? whole : sProfile.gpuWorst;
        sProfile.gpuLate += whole > 16000;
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

    if (sProfileWindow == 0 && generation != NxSettings_Generation())
    {
        /* A window for each state of the settings (sweep=N measures them
         * one after another). */
        generation = NxSettings_Generation();
        memset(&sProfile, 0, sizeof(sProfile));
    }
    if (++sProfile.frames < (sProfileWindow ? sProfileWindow : 600))
        return;
    for (int m = 1; m < GPU_MARKS && sProfile.gpuFrames; m++)
        at += snprintf(gpu + at, sizeof(gpu) - at, " %s %llu", kGpuMarkNames[m],
                       (unsigned long long)(sProfile.gpu[m] / sProfile.gpuFrames));
    gpu[at] = 0;
    NxLog_Write(NX_LOG_VIDEO, "table us/frame to %u: layers %llu sprites %llu overlay %llu cpu %llu gpu %llu (worst %llu, %u over 16 ms):%s, scene at %dx%d",
                NxPlatform_FrameCount(), (unsigned long long)(sProfile.layers / sProfile.frames),
                (unsigned long long)(sProfile.sprites / sProfile.frames),
                (unsigned long long)(sProfile.overlay / sProfile.frames),
                (unsigned long long)(sProfile.total / sProfile.frames),
                (unsigned long long)(sProfile.gpuFrames ? sProfile.gpu[0] / sProfile.gpuFrames : 0),
                (unsigned long long)sProfile.gpuWorst, sProfile.gpuLate, gpu,
                sProfile.sceneWidth, sProfile.sceneHeight);
    NxLog_Write(NX_LOG_VIDEO, "table art redrawn in %u frames: layer %u atlas %u (%d rows) overlay %u", sProfile.frames,
                sProfile.layerDrawn, sProfile.atlasDrawn, sAtlasRows, sProfile.overlayDrawn);
    sProfile.layerDrawn = sProfile.atlasDrawn = sProfile.overlayDrawn = 0;
    sProfile.layers = sProfile.sprites = sProfile.overlay = sProfile.total = 0;
    memset(sProfile.gpu, 0, sizeof(sProfile.gpu));
    sProfile.frames = sProfile.gpuFrames = sProfile.gpuLate = 0;
    sProfile.gpuWorst = 0;
}

/* The settings' camera in use: the two main tables share one, the six bonus
 * boards the other. It is the last table drawn's (FollowCameraSettings): one
 * made ahead changes nothing yet. */
typedef struct
{
    int *pitch, *zoom, *look;
} CameraSettings;

static CameraSettings Camera(void)
{
    if (sBonusCamera)
        return (CameraSettings){&gNxSettings.bonusPitch, &gNxSettings.bonusZoom, &gNxSettings.bonusLook};
    return (CameraSettings){&gNxSettings.pitch, &gNxSettings.zoom, &gNxSettings.look};
}

bool NxTable_BonusCamera(void)
{
    return sBonusCamera;
}

/* Where the settings have it, at once. */
static void StartCamera(void)
{
    CameraSettings camera;

    sBonusCamera = OnBonusBoard();
    camera = Camera();
    sPitchDegrees = sPitchTarget = (float)*camera.pitch;
    sZoom = sZoomTarget = *camera.zoom / 100.0f;
    sLook = sLookTarget = *camera.look / 100.0f;
    sView = gNxSettings.view;
}

/* The camera eases towards its targets, which the buttons move freely (a
 * little per frame while held) and the menu sets; the settings keep them
 * rounded (degrees, percent). */
static void FollowCameraSettings(void)
{
    bool moved = false;

    if (sBonusCamera != OnBonusBoard())
    {
        /* Another kind of board: its own camera, at once. */
        StartCamera();
        moved = true;
    }
    CameraSettings camera = Camera();
    if (gNxSettings.view != sView)
    {
        sView = gNxSettings.view;
        moved = true;
    }
    if (*camera.pitch != (int)lroundf(sPitchTarget))
        sPitchTarget = (float)*camera.pitch;
    if (*camera.zoom != (int)lroundf(sZoomTarget * 100))
        sZoomTarget = *camera.zoom / 100.0f;
    if (*camera.look != (int)lroundf(sLookTarget * 100))
        sLookTarget = *camera.look / 100.0f;
    float dp = sPitchTarget - sPitchDegrees, dz = sZoomTarget - sZoom;
    if (fabsf(dp) > 0.01f || fabsf(dz) > 0.0005f)
    {
        sPitchDegrees += fabsf(dp) > 0.01f ? dp * 0.2f : dp;
        sZoom += fabsf(dz) > 0.0005f ? dz * 0.2f : dz;
        moved = true;
    }
    if (moved)
        SolveCamera(sData->length);
    /* SetCamera applies it each frame. */
    sLook += fabsf(sLookTarget - sLook) > 0.001f ? (sLookTarget - sLook) * 0.15f : sLookTarget - sLook;
}

static void KeepCamera(int *setting, float value)
{
    if (*setting != (int)lroundf(value))
    {
        *setting = (int)lroundf(value);
        NxSettings_MarkChanged();
    }
}

void NxTable_AdjustPitch(float degrees)
{
    /* Past 55 degrees the camera cannot frame the table. */
    sPitchTarget = fminf(55, fmaxf(5, sPitchTarget + degrees));
    KeepCamera(Camera().pitch, sPitchTarget);
}

/* Before a view looking away comes back to the ball. */
#define GLANCE_FRAMES 30

void NxTable_HoldLook(void)
{
    if (sFollow.glanceTarget != 0)
        sFollow.glanceFrames = GLANCE_FRAMES;
}

void NxTable_AdjustLook(float amount)
{
    if (amount == 0) /* (each frame, with the stick at rest) */
        return;
    if (Following())
    {
        sFollow.glanceTarget = fminf(1, fmaxf(-1, sFollow.glanceTarget + amount));
        sFollow.glanceFrames = GLANCE_FRAMES;
        return;
    }
    sLookTarget = fminf(1, fmaxf(-1, sLookTarget + amount));
    KeepCamera(Camera().look, sLookTarget * 100);
}

void NxTable_AdjustZoom(float factor)
{
    sZoomTarget = fminf(MAX_ZOOM, fmaxf(MIN_ZOOM, sZoomTarget * factor));
    KeepCamera(Camera().zoom, sZoomTarget * 100);
}

void NxTable_CameraGoals(float *look, float *zoom, float *pitch)
{
    *look = sLookTarget + sFollow.glanceTarget, *zoom = sZoomTarget, *pitch = sPitchTarget;
}

bool NxTable_BoardToScreen(float x, float y, float z, float *sx, float *sy)
{
    const float p[3] = {x, y, z};
    float c[4];

    if (sViewWidth <= 0)
        return false;
    Transform(&sViewProjection, p, c);
    if (c[3] <= 1e-4f)
        return false;
    *sx = (c[0] / c[3] + 1) * 0.5f * sViewWidth;
    *sy = (1 - c[1] / c[3]) * 0.5f * sViewHeight;
    return true;
}


/* Nothing of the table is seen: a fade at its end, over the overlay too. */
static bool Hidden(const NxTableState *state)
{
    return fabsf(state->fade) >= 1 && state->fadeOverlay;
}

/* A Switch in the hands, or a PC told to size its scene as one. */
static bool Handheld(void)
{
#ifdef __SWITCH__
    return !gNxBigScreen;
#else
    return (sDebug & DEBUG_HANDHELD) != 0;
#endif
}

/*
 * What the scene costs a handheld Switch's GPU (measured there: ms at 90 % of
 * a 1280x720 screen): with the default camera, and with the table over the
 * whole picture, which is all shaded by the longest programs. In between it
 * goes with the picture's part covered (its first column: the default
 * camera's). The frame's other passes take 3.4 ms, and 0.7 more while the
 * view follows the ball.
 */
static const struct
{
    float cover, ms, msFull;
} kSceneCost[TABLE_COUNT] = {
    {.42f, 10.1f, 18.4f}, /* Ruby */
    {.42f, 9.4f, 16.0f},  /* Sapphire */
    /* The bonus boards. Dusclops and Kecleon measured at 10.9 and 11.1 close
     * up, with room for a boss in the way. Groudon, Rayquaza and Spheal have
     * the least size close up; the default figures of Groudon and Spheal
     * are under what they cost (12.1), which fits with those boards' lighter
     * passes, for the default camera to stay whole. */
    {.85f, 10.1f, 13.0f}, /* Dusclops */
    {.85f, 10.8f, 13.0f}, /* Kecleon */
    {.74f, 8.9f, 14.9f},  /* Kyogre */
    {.74f, 10.3f, 20.0f}, /* Groudon */
    {.725f, 10.9f, 20.0f}, /* Rayquaza */
    {.74f, 10.0f, 17.4f}, /* Spheal */
    {.42f, 10.1f, 18.4f}, /* the Game Boy's Red: Ruby's, not measured */
    {.42f, 10.1f, 18.4f}, /* and Blue: the same */
    /* Their five bonus boards: Groudon's, not measured either. */
    {.74f, 10.3f, 20.0f}, {.74f, 10.3f, 20.0f}, {.74f, 10.3f, 20.0f}, {.74f, 10.3f, 20.0f}, {.74f, 10.3f, 20.0f},
};
#define SCENE_MS 11.2f      /* the scene's share of a 60th of a second, with some room */
#define SCENE_FIXED_MS 3.3f /* of its time, what does not go with its size */
#define SCENE_LEAST .68f    /* of the screen: no smaller, whatever the camera */

/*
 * The part of a handheld's scene (width x height, for a screen outHeight
 * high) that is drawn, by the camera alone: whole with the default one, and
 * smaller the more of the picture the table covers, closer or lower. By the
 * zoom and the tilt as they ease, the same view always the same size: it
 * neither jumps while they move nor changes as the view follows the ball. A
 * scene already that small, as upright, stays as it is.
 */
static void CameraPart(int outHeight, int *width, int *height)
{
    float zoom = sZoom * BaseZoom(), half = IMAGE_HALF_HEIGHT / zoom, wide = sImageHalfWidth / zoom;
    float middle = CentreRow(half), box[4], cover, ms, pixels = *width * *height / (1152.0f * 648);
    float share, least = SCENE_LEAST * outHeight / *height;

    if (sDebug & DEBUG_NO_CAMERA_PART)
        return;
    MachineFootprint(box);
    cover = Cover(box[0], box[2], box[1], box[3], 30, middle, half, wide);
    if (!OnBonusBoard()) /* the playfield costs more than the machine around it */
        cover = (cover + Cover(0, BOARD_WIDTH, 0, sData->length, 0, middle, half, wide)) / 2;
    cover = fminf(1, fmaxf(0, (cover - kSceneCost[sTable].cover) / (1 - kSceneCost[sTable].cover)));
    ms = (Mix(kSceneCost[sTable].ms, kSceneCost[sTable].msFull, cover) - SCENE_FIXED_MS) * pixels;
    if (ms <= SCENE_MS - SCENE_FIXED_MS)
        return;
    share = fmaxf(sqrtf((SCENE_MS - SCENE_FIXED_MS) / ms), least);
    if (share < 1)
        *width = (int)(*width * share + .5f), *height = (int)(*height * share + .5f);
}

static void SceneSize(int width, int height, int *sceneWidth, int *sceneHeight, int *samples)
{
    NxPost_SceneSize(width, height, sceneWidth, sceneHeight, samples);
    /* Handheld (307 MHz): cap the 3D scene relative to the output size while
     * keeping HUD, banners, cards and menus at native 720p/720x1280, with GPU
     * headroom even during Catch Mode, Sapphire, and the Caught popup.
     * Landscape caps at 0.90x (1152x648), and closer or lower cameras draw a
     * part of that (CameraPart); portrait fills ~2x more pixels with heavy
     * board shaders plus a 90-degree screen copy (~1.5 ms), so it caps at
     * 5/8 = 0.625x (450x800, exact 9:16).
     * Capping against output size avoids double-scaling when Applet Mode
     * (gNxLowMemory -> 405x720) or adaptive scaling already reduced the scene.
     * Docked (768 MHz) stays native 1080p. */
    if (Handheld() && gNxSettings.resolution == NX_RES_AUTO)
    {
        int maxW, maxH;

        if (width > height)
            maxW = ((width * 9 + 5) / 10) & ~1, maxH = ((height * 9 + 5) / 10) & ~1;
        else
            maxW = ((width * 5 + 4) / 8) & ~1, maxH = ((height * 5 + 4) / 8) & ~1;
        if (*sceneWidth > maxW || *sceneHeight > maxH)
            *sceneWidth = maxW, *sceneHeight = maxH;
#ifndef __SWITCH__
        *samples = 0;
#endif
        return;
    }
#ifndef __SWITCH__
    /* Four fully shaded samples also smooth alpha-tested sprites, reflections
     * and lamps. The linear resolve at pixel centres averages each 2x2 block.
     * Keep manual resolutions, low-memory mode and native high-DPI output. */
    if ((sTable == 0 || GbTable()) && gNxSettings.resolution == NX_RES_AUTO && *samples == 4 &&
        NxSettings_Art() == NX_ART_HQ && width <= 1920 && height <= 1080)
    {
        *sceneWidth = width * 2;
        *sceneHeight = height * 2;
        *samples = 0;
    }
#endif
}

/* The next step of making a table ahead (NxTable_Prepare): true once it is
 * made. Each is a few milliseconds on a PC and up to some tens on a phone. */
enum
{
    PREPARE_TABLE,
    PREPARE_HQ_ART,
    PREPARE_AO,
    PREPARE_POKEMON, /* one a step */
    PREPARE_TARGETS = PREPARE_POKEMON + sizeof kNxTableBosses[0],
    PREPARE_ENV,
    PREPARE_FINISH,
    PREPARE_DONE,
};

bool NxTable_PrepareStep(int table, int outWidth, int outHeight)
{
    uint64_t t = NxPlatform_Micros();
    int width, height, samples;

    if (!sReady || table < 0 || table >= (int)TABLE_COUNT || (sDebug & DEBUG_NO_PREPARE))
        return true;
    if (sPrepared == table)
        return true;
    if (sPreparing != table)
    {
        /* Made anew even if it is the one shown last, as a board's start makes it. */
        sPreparing = table;
        sPrepareStep = PREPARE_TABLE;
        sPrepared = sTable = -1;
    }
    switch (sPrepareStep)
    {
    case PREPARE_TABLE:
        if (LoadTableStep(table))
            return false;
        break;
    case PREPARE_HQ_ART:
        MakeHqArt();
        NxPlatform_Trace("prepare:hqart", t);
        break;
    case PREPARE_AO:
        if (gNxSettings.occlusion && !sAoReady)
            BuildAoMap();
        NxPlatform_Trace("prepare:ao", t);
        break;
    case PREPARE_TARGETS:
        SceneSize(outWidth, outHeight, &width, &height, &samples);
        NxPost_PrepareScene(width, height, samples);
        NxPlatform_Trace("prepare:targets", t);
        break;
    case PREPARE_ENV:
        NxEnv_Prepare();
        NxPlatform_Trace("prepare:env", t);
        break;
    case PREPARE_FINISH:
        if (!NxPost_PrepareFinish(outWidth, outHeight))
        {
            NxPlatform_Trace("prepare:finish", t);
            return false;
        }
        NxPlatform_Trace("prepare:finish", t);
        break;
    default:
        if (sPrepareStep >= PREPARE_POKEMON && sPrepareStep < PREPARE_TARGETS)
        {
            PrepareBoss(table, sPrepareStep - PREPARE_POKEMON);
            NxPlatform_Trace("prepare:pokemon", t);
        }
        break;
    }
    if (++sPrepareStep < PREPARE_DONE)
        return false;
    sPrepared = table;
    sPreparing = -1;
    return true;
}

void NxTable_Prepare(int table, int outWidth, int outHeight)
{
    while (!NxTable_PrepareStep(table, outWidth, outHeight))
        ;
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
    uint64_t t0 = NxPlatform_Micros(), t1, t2, t3, tt;
    int width = NxGfx_TextureWidth(target), height = NxGfx_TextureHeight(target);
    int sceneWidth, sceneHeight, samples;
    bool layerDrawn, atlasDrawn, overlayDrawn, covered = sCovered.on;

    sCovered.on = false; /* (said for this picture alone) */
    if (!sReady)
        return;
    sViewWidth = width, sViewHeight = height;
    /* The board's fade to the next at its whitest (or blackest), over the
     * GBA screen's overlay too: nothing of the table is seen. The next table
     * is made then, and the frames left show the fade's colour alone. */
    if (frame->entered && sPrepared >= 0 && sPrepared != state->table)
        sPrepared = -1; /* a board other than the one made ahead */
    if (frame->entered && sPreparing >= 0 && sPreparing != state->table)
        sPreparing = -1;
    if (sPreparing >= 0 && sPreparing == state->table)
        NxTable_Prepare(sPreparing, width, height); /* its first frame came before the steps ended */
    if (Hidden(state) && state->nextTable >= 0 && state->nextTable != state->table)
        NxTable_PrepareStep(state->nextTable, width, height);
    if ((sPrepared >= 0 && state->table != sPrepared) || sPreparing >= 0)
    {
        if (Hidden(state))
        {
            float level = state->fade > 0 ? 1 : 0;

            sTime += 1 / 60.0f; /* (the animations keep their time) */
            NxGfx_SetTarget(target, NULL);
            NxGfx_ClearColour(level, level, level, 1);
            return;
        }
        /* The game went elsewhere: its own table is made below. */
        sPrepared = sPreparing = -1;
    }
    ProfileGpuBegin();
    sTime += 1 / 60.0f;
    sImageHalfWidth = IMAGE_HALF_HEIGHT * width / (float)height;
    if (sPrepared >= 0)
    {
        /* Made ahead: only the camera is left. */
        sPrepared = -1;
        NxPlatform_TraceWindow(30);
        SolveCamera(sData->length);
    }
    else if (frame->entered)
        sTable = -1;
    LoadTable(state->table);
    MakeHand();
    FollowCameraSettings();
    tt = NxPlatform_Trace("table:load", t0);

    /* The game's live layers the table samples: the playfield (BG3), and
     * the ramps (BG2) unless a model draws them. */
    SceneSize(width, height, &sceneWidth, &sceneHeight, &samples);
    sScenePixels = fmaxf(1, sceneHeight / (float)height);
    NxGpuGba_Upload(frame);
    tt = NxPlatform_Trace("table:gbaupload", tt);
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
    tt = NxPlatform_Trace("table:layers", tt);
    t1 = NxPlatform_Micros();
    atlasDrawn = PrepareSprites(frame, state);
#ifdef RUBY_MODEL_SHOP
    if (sTable == 0 && sTableModel != NULL)
        BuildShopSign(state->shopSign, state->shopSignTurn);
#endif
    if (sCheckGpu)
        CheckTarget("atlas", sAtlasTex, ATLAS_SIZE, ATLAS_SIZE, sAtlas);
    BuildActorQuads(frame, state);
    NxGpuGba_SetFullOverlay(sCheckGpu);
    overlayDrawn = NxGpuGba_Overlays(sOverlayTex, sOverlayHudTex, sOverlayLowTex);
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
    tt = NxPlatform_Trace("table:sprites", tt);

    /* The effects' maps. */
    MakeHqArt();
    tt = NxPlatform_Trace("table:hqart", tt);
    if (LightFloorShadows(layerDrawn))
        layerDrawn = true;
#ifdef __SWITCH__
    /* Switch portrait handheld is 720x1280: size detail by the shorter side so
     * handheld portrait never jumps to 4x frame art at 307 MHz. */
    int detailLines = sceneWidth < sceneHeight ? sceneWidth : sceneHeight;
#else
    int detailLines = sceneHeight;
#endif
    UpscaleFrameArt(detailLines > DETAIL_LINES ? 4 : 2, layerDrawn, atlasDrawn, overlayDrawn);
    tt = NxPlatform_Trace("table:frameart", tt);
    if (gNxSettings.lights)
        BuildGlowMap(frame);
    UpdateLights(frame, layerDrawn);
    tt = NxPlatform_Trace("table:lights", tt);
    if (gNxSettings.occlusion && !sAoReady)
        BuildAoMap();
    tt = NxPlatform_Trace("table:ao", tt);
    UpdateFollow(state, frame->entered);
    SetCamera(state);
    SetLightCamera();
    GpuMark(GPU_MAPS);
#if !defined(__SWITCH__) && !defined(NX_PHONE)
    if (sDumpTextures && NxPlatform_FrameDumpDue())
    {
        DumpTextures();
        DumpPalette(frame);
    }
#endif
    UpdateGbRed(state);
    UpdateGbBonus(state);
    UpdateBallRotation(&state->ball, frame->entered);
    UpdateTelevision(state, frame->entered);
    if (frame->entered)
        sBackglassOn = 0;
    if (NxSettings_Shadows() && !((sDebug & DEBUG_NO_SHADOW_MAP) && sShadowTex != NULL))
#ifdef __SWITCH__
        DrawShadowMap(state, gNxBigScreen ? 1024 : 768);
#else
        /* A PC's: sharper, for the sprites' and the ball's shadows. */
        DrawShadowMap(state, detailLines > DETAIL_LINES ? 4096 : 2048);
#endif
    GpuMark(GPU_SHADOW);
    tt = NxPlatform_Trace("table:shadowmap", tt);
    if (frame->entered)
        sTrailCount = 0;
    RecordTrail(state);
    t2 = NxPlatform_Micros();
    sFlightActive = state->intro > 0 && !gNxSettings.reduceMotion
                    && (frame->entered ? sFlightTurn == 1 : fabsf(state->intro - sLastIntro) > 1e-5f);
    sLastIntro = state->intro;
    UpdateCaches(sceneWidth, sceneHeight, sFlightActive, state->intro > 0 && !gNxSettings.reduceMotion);
    tt = NxPlatform_Trace("table:caches", tt);

    /* The scene, at the settings' resolution, then onto the screen. */
    int partWidth = sceneWidth, partHeight = sceneHeight;
    if (Handheld() && gNxSettings.resolution == NX_RES_AUTO) /* a chosen one stays */
        CameraPart(height, &partWidth, &partHeight);
    sProfile.sceneWidth = partWidth, sProfile.sceneHeight = partHeight;
    NxPost_BeginScene(sceneWidth, sceneHeight, samples, partWidth, partHeight);
    bool deferBg = sTableModel != NULL && gNxSettings.background != NX_BG_BLACK && (KeepPictures() || !NxEnv_Static());
    NxGfx_ClearDepth(1);
    if (gNxSettings.background == NX_BG_BLACK)
    {
        /* The cabinet around the table: its colour, darker (in the scene's
         * scale). */
        unsigned backdrop = HasMachine() ? 0x10142B : sData->backdrop;
        float k = 0.6f / 255 * NX_SCENE_SCALE;
        NxGfx_ClearColour((backdrop >> 16) * k, ((backdrop >> 8) & 255) * k, (backdrop & 255) * k, 1);
    }
    else if (deferBg)
    {
        /* Clear to transparent black (free fast-clear on tiled GPUs): opaque
         * table geometry fills depth & alpha=1 first, then DrawDeferredBackground
         * fills the far plane behind it with Early-Z rejection. */
        NxGfx_ClearColour(0, 0, 0, 0);
    }
    else
    {
        NxGfx_Discard(true, false);
        DrawEnvironment();
        if (NxEnv_Static())
            NxGfx_ClearDepth(1);
    }
    GpuMark(GPU_ENV);
    tt = NxPlatform_Trace("table:env", tt);
    if (covered)
        HideCovered(partWidth, partHeight);
    sSceneInverse[0] = 1.0f / partWidth, sSceneInverse[1] = 1.0f / partHeight;
    DrawScene(state, sceneHeight, deferBg);
    GpuMark(GPU_SCENE);
    tt = NxPlatform_Trace("table:scene", tt);
    NxPost_EndScene(target);
    GpuMark(GPU_POST);
    NxPlatform_Trace("table:post", tt);

    /* The GBA screen's overlay: the picture's banners over the table's
     * middle; the HUD row on one line at the screen's top (unless the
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
        float pw = 240 * pictureScale, ph = 144 * pictureScale;
        float pictureTop = height - 160 * pictureScale;
        DrawLens(frame, width, height, pictureScale);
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
            /* One line at the top, a part at each side: the score at the left
             * (the blank column before it, its digits) and the counters at the
             * right (columns 17 to 29, the last the Pikachu charge's, blank
             * until it is full), as far from the side as each other. Smaller if
             * the screen is too narrow for both, two columns apart. */
            float scoreW = 8 * (1 + fminf(fmaxf(state->hudScoreTiles, 7), 12)), countersX = 136, countersW = 104;
            float side = margin;
#ifdef NX_PHONE
            /* A phone lying down: past its rounded corners, and the camera's
             * hole some have in one. */
            if (width > height)
                side = fmaxf(minSide * 0.07f, fmaxf(NxFold_PictureInsets().left, NxFold_PictureInsets().right));
#endif
            float scale = fminf(hudScale, (width - 2 * side) / (scoreW + 16 + countersW));
            /* (Close to the top: the table's top lanes are under it.) */
            float right = width - side - countersW * scale, y = minSide * 0.015f, h = 16 * scale;
#ifdef NX_PHONE
            /* A phone upright: below the camera's hole that many have at
             * the top's middle (the picture goes under it). */
            if (height > width)
                y = fmaxf(y, fmaxf(height * 0.05f, NxFold_PictureInsets().top));
#endif
            DrawFlat(sOverlayHudTex, NXG_BLEND_ALPHA, side, y, scoreW * scale, h, width, height, 0, 144 / 160.0f,
                     scoreW / 240.0f, 1, 1, 1, 1, 1);
            DrawFlat(sOverlayHudTex, NXG_BLEND_ALPHA, right, y, countersW * scale, h, width, height,
                     countersX / 240.0f, 144 / 160.0f, (countersX + countersW) / 240.0f, 1, 1, 1, 1, 1);
            /* Each coin won: the counter's own coin (columns 170 to 186)
             * rises into it, turning, and lands a little large, over the
             * game's 17 frames of its hop. It comes from the table's side:
             * right under the counters the frontend draws the countdown. */
            for (int c = 0; c < 2; c++)
            {
                if (!state->coinHop[c])
                    continue;
                float t = (17 - state->coinHop[c]) / 16.0f, rise = 1 - (1 - t) * (1 - t);
                float turn = gNxSettings.reduceMotion ? 1 : fabsf(cosf(t * 6.2831853f));
                float grow = 1 + .35f * sinf(t * 3.1415927f), cw = 16 * scale * grow, ch = h * grow;
                float cx = right + (178 - countersX) * scale - (1 - rise) * 3.2f * h;
                float cy = y + h / 2 + (1 - rise) * 2.2f * h;
                DrawFlat(sOverlayHudTex, NXG_BLEND_ALPHA, cx - cw * fmaxf(turn, .15f) / 2, cy - ch / 2,
                         cw * fmaxf(turn, .15f), ch, width, height, 170 / 240.0f, 144 / 160.0f, 186 / 240.0f, 1, 1, 1,
                         1, fminf(1, t * 4));
            }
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
#if !defined(__SWITCH__) && !defined(NX_PHONE)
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
    if (!NxGpuGba_Init())
        return false;
    StartCamera();
    sWhite = Texture(2, 2, NXG_RGBA8, white, NXG_SAMPLE_NEAREST);
    sShadowDummy = NxGfx_CreateTexture(1, 1, NXG_DEPTH24, 1, 0, NXG_SAMPLE_SHADOW, NXG_TEX_RENDER);
    sAtlasTex = NxGfx_CreateTexture(ATLAS_SIZE, ATLAS_SIZE, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, NXG_TEX_RENDER);
    sPictureTex = Texture(LED_WIDTH, LED_HEIGHT, NXG_RGBA8, sPicture, NXG_SAMPLE_NEAREST);
    sLayerTex[0] = NxGfx_CreateTexture(256, 512, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
    sLayerTex[1] = NxGfx_CreateTexture(256, 512, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
    sOverlayTex = NxGfx_CreateTexture(240, 160, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, NXG_TEX_RENDER);
    sOverlayHudTex = NxGfx_CreateTexture(240, 160, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, NXG_TEX_RENDER);
    sOverlayLowTex = NxGfx_CreateTexture(240, 160, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, NXG_TEX_RENDER);
    if (sWhite == NULL || sShadowDummy == NULL || sAtlasTex == NULL || sPictureTex == NULL || sLayerTex[0] == NULL || sLayerTex[1] == NULL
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
        || !MeshAlloc(&sDecals, NX_TABLE_MAX_ACTORS * 4, NX_TABLE_MAX_ACTORS * 6)
        || !MeshAlloc(&sLeds, 5 * 4, 5 * 6) || !MeshAlloc(&sLedBars, 4 * 4, 4 * 6)
        || !MeshAlloc(&sBackLeds, 9 * 4, 9 * 6))
        return false;
    if (!BuildLauncher() || !BuildBall(&sBall, BALL_WHOLE) || !BuildBall(&sLid, BALL_LID)
        || !BuildBall(&sCup, BALL_CUP) || !BuildDisc(&sShadow)
        || !BuildDisplay())
        return false;
    Upload(&sBall, false);
    Upload(&sLid, false);
    Upload(&sCup, false);
    Upload(&sShadow, false);
    if (!MeshAlloc(&sFxLight, 4096, 16384) || !MeshAlloc(&sFxSolid, 4096, 24576))
    {
        MeshFree(&sFxLight);
        MeshFree(&sFxSolid);
    }
    if (!MeshAlloc(&sCapture, CAPTURE_VERTICES, CAPTURE_INDICES))
        MeshFree(&sCapture);
    if (!MeshAlloc(&sGravitySparks, GRAVITY_SPARKS * 9, GRAVITY_SPARKS * 24)
        || !MeshAlloc(&sGravityGlow, GRAVITY_SPARKS * 9, GRAVITY_SPARKS * 24))
    {
        MeshFree(&sGravitySparks);
        MeshFree(&sGravityGlow);
    }
    for (unsigned i = 0; i < sizeof(sGravity) / sizeof(sGravity[0]); i++)
        if (BuildGravity(&sGravity[i], i))
            Upload(&sGravity[i], false);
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
                      &sCanopy, &sNet, &sCrystals, &sGroundGlow, &sIndicator, &sMultiplier, &sModelTops, &sModelSides, &sModelRampTops, &sModelLiveTops, &sRamps, &sRampSides,
                      &sFloorTops, &sFloorOpen, &sDrainLip, &sDrain, &sWallTops, &sCabinetTops, &sFaces, &sWalls, &sBall, &sLid, &sCup, &sShadow,
                      &sMonFx, &sBillboards, &sDecals, &sLeds, &sLedBars, &sBackLeds, &sFront, &sShadowCards, &sShopLeaves[0], &sShopLeaves[1], &sShop, &sShopSign, &sDisplay, &sGlass};

    if (!sReady)
        return;
    for (unsigned i = 0; i < sizeof(meshes) / sizeof(meshes[0]); i++)
        MeshFree(meshes[i]);
    for (unsigned i = 0; i < sizeof(sPlants) / sizeof(sPlants[0]); i++)
        MeshFree(&sPlants[i]);
    for (unsigned i = 0; i < sizeof(sIceTrap) / sizeof(sIceTrap[0]); i++)
        MeshFree(&sIceTrap[i]);
    for (unsigned i = 0; i < sizeof(sGravity) / sizeof(sGravity[0]); i++)
        MeshFree(&sGravity[i]);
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
    MeshFree(&sFxLight);
    MeshFree(&sFxSolid);
    MeshFree(&sCapture);
    MeshFree(&sGravitySparks);
    MeshFree(&sGravityGlow);
    MeshFree(&sRibbon);
    MeshFree(&sPlunger);
    MeshFree(&sSocket);
    sHandMade = -1;
    MeshFree(&sHand);
    for (unsigned i = 0; i <= GRIP_STEPS; i++)
        MeshFree(&sFingers[i]);
    FreeHqArt();
    FreeLights();
    NxGfxTexture **textures[] = {&sWhite, &sMonTexture, &sMonFxTex, &sFloorDetails, &sFieldInserts, &sShadowDark, &sShadowLit, &sFloorLayer, &sShadowDummy, &sFloorTex, &sRampTex, &sRampMaskTex, &sShapeTex, &sModelTopTex, &sModelRampTex, &sShopTex,
                          &sLayerTex[0], &sLayerTex[1], &sOverlayTex, &sOverlayHudTex, &sOverlayLowTex, &sLensTex, &sAtlasTex, &sPictureTex, &sLayerHq, &sLayerMid, &sAtlasHq,
                          &sAtlasMid, &sOverlayHq, &sOverlayMid, &sGlowTex[0], &sGlowTex[1], &sLampBase, &sPlainTex, &sAoTex[0], &sAoTex[1],
                          &sShadowTex, &sRoomDepth, &sEnvCache.texture, &sMovingRoom.texture, &sGlassCache.texture};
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
