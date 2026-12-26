#ifndef NX_GFX_H
#define NX_GFX_H
/*
 * The renderer's view of the GPU, shaped after deko3d (the Switch's native
 * API) rather than after OpenGL: explicit formats and usage, a fixed set of
 * samplers, static buffers for geometry built once, transient per-frame
 * memory for what changes every frame (vertices, instances, uniform blocks,
 * texture uploads), programs precompiled and chosen by id, the pipeline's
 * state as one value, render passes with explicit targets and clears.
 *
 * Backends: nx_gfx_dk.c (deko3d, Switch: command lists, push constants,
 * compressed render targets, Zcull, frames in flight without CPU waits) and
 * nx_gfx_gl.c (OpenGL 4.3 core, the Linux/PC build; OpenGL ES 3.1+ on
 * Android). Nothing of either leaks through here.
 *
 * Conventions: texture rows go bottom-up as in GL (row 0 is the bottom one
 * when rendering, the first uploaded row when uploading); clip space z in
 * -1..1 (deko3d is set to the GL convention); one uniform block per
 * program, std140, binding 0, seen by both stages; texture slot n is
 * layout(binding = n) in the shaders.
 */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct NxGfxTexture NxGfxTexture;
typedef struct NxGfxBuffer NxGfxBuffer;

/* ── Textures ───────────────────────────────────────────────────────────── */

typedef enum
{
    NXG_RGBA8,    /* unorm */
    NXG_R8,       /* unorm */
    NXG_RG8,      /* unorm */
    NXG_RGBA16F,
    NXG_RG11B10F, /* 32-bit unsigned float RGB (full-rate bloom on Maxwell/GLES) */
    NXG_R16F,
    NXG_R8UI,     /* integer, sampled with usampler2D and texelFetch */
    NXG_DEPTH24,  /* depth (with stencil where the hardware pairs them) */
} NxGfxFormat;

typedef enum
{
    NXG_SAMPLE_NEAREST,   /* nearest, clamp to edge */
    NXG_SAMPLE_LINEAR,    /* bilinear, clamp to edge */
    NXG_SAMPLE_MIPMAPS,   /* trilinear, 8x anisotropic, clamp to edge */
    NXG_SAMPLE_SHADOW,    /* depth compare (<=), bilinear: sampler2DShadow */
    NXG_SAMPLER_COUNT
} NxGfxSampler;

enum
{
    NXG_TEX_RENDER = 1 << 0,     /* a render target */
    NXG_TEX_COMPRESSED = 1 << 1, /* a render target the hardware may compress (deko3d) */
};

/* levels: 1, or the mip levels to keep (0: all of them). samples: 0/1, or
 * 4 for a multisampled render target (not sampled: Resolve it). The
 * sampler is the texture's own, used whenever it is bound. */
NxGfxTexture *NxGfx_CreateTexture(int width, int height, NxGfxFormat format, int levels, int samples,
                                  NxGfxSampler sampler, unsigned flags);
void NxGfx_DestroyTexture(NxGfxTexture **texture);
int NxGfx_TextureWidth(const NxGfxTexture *texture);
int NxGfx_TextureHeight(const NxGfxTexture *texture);
/* Pixels into a rectangle of a level, rows of rowBytes (tightly packed when
 * 0), in the order the GPU executes the frame's commands: a texture can be
 * uploaded, drawn from, uploaded again in one frame. RGBA8 data is R, G, B,
 * A bytes; R8/RG8/R8UI bytes; RGBA16F/R16F 16-bit floats. */
void NxGfx_Upload(NxGfxTexture *texture, int level, int x, int y, int width, int height, const void *pixels,
                  int rowBytes);
/* Levels 1.. remade from level 0 (up to the texture's levels). */
void NxGfx_GenerateMipmaps(NxGfxTexture *texture);
/* The same where only a rectangle of level 0 (rows from the bottom) changed:
 * its edges at multiples of the last level's pixels. (GL: all of it.) */
void NxGfx_GenerateMipmapsPart(NxGfxTexture *texture, int x, int y, int width, int height);
/* RGBA8 pixels back from a texture, bottom row first (slow: waits for the
 * GPU; debug checks and frame dumps only). NULL: the frame being drawn. */
void NxGfx_ReadPixels(NxGfxTexture *texture, int x, int y, int width, int height, uint32_t *out);

/* ── Buffers ────────────────────────────────────────────────────────────── */

/* Where vertex or index data is: a static buffer, or transient memory. */
typedef struct
{
    NxGfxBuffer *buffer;
    uint32_t offset;
} NxGfxData;

/* GPU memory filled once (meshes built at load). */
NxGfxBuffer *NxGfx_CreateBuffer(const void *data, size_t size);
void NxGfx_DestroyBuffer(NxGfxBuffer **buffer);
/* Memory valid until the end of the frame: data copied in (or, with data
 * NULL, *write gets a pointer to fill before the next draw call). */
NxGfxData NxGfx_Transient(const void *data, size_t size, void **write);

/* ── Programs and state ─────────────────────────────────────────────────── */

/* Programs, generated from switch_port/shaders (see programs.txt there). */
#include "nx_gfx_programs.h"

typedef enum
{
    NXG_BLEND_NONE,
    NXG_BLEND_ALPHA,    /* colour: src alpha, 1 - src alpha; alpha: one, 1 - src alpha */
    NXG_BLEND_ADD,      /* one, one */
    NXG_BLEND_PREMUL,   /* one, 1 - src alpha */
    NXG_BLEND_ADD_ALPHA, /* src alpha, one */
    NXG_BLEND_UNDER,    /* 1 - dst alpha, one (Porter-Duff DST_OVER: draw behind existing pixels) */
} NxGfxBlend;

typedef enum
{
    NXG_DEPTH_OFF,       /* no test, no write */
    NXG_DEPTH_LESS,      /* test <, write */
    NXG_DEPTH_LEQUAL,    /* test <=, write */
    NXG_DEPTH_TEST_ONLY, /* test <=, no write */
    NXG_DEPTH_ALWAYS,    /* no test, write */
} NxGfxDepth;

typedef enum
{
    NXG_CULL_NONE,
    NXG_CULL_BACK,
    NXG_CULL_FRONT,
} NxGfxCull;

typedef struct
{
    uint8_t blend;      /* NxGfxBlend */
    uint8_t depth;      /* NxGfxDepth */
    uint8_t cull;       /* NxGfxCull (front faces are counter-clockwise) */
    uint8_t colourMask; /* bits R G B A = 1 2 4 8; 0 writes no colour */
    float depthBias, depthSlope;
} NxGfxState;

#define NXG_STATE(blend_, depth_) ((NxGfxState){(blend_), (depth_), NXG_CULL_NONE, 15, 0, 0})

void NxGfx_SetProgram(NxGfxProgram program);
void NxGfx_SetState(const NxGfxState *state);
/* The program's uniform block for the draws that follow (copied). */
void NxGfx_SetUniforms(const void *data, size_t size);
void NxGfx_BindTexture(unsigned slot, NxGfxTexture *texture);

/* ── Vertex input ───────────────────────────────────────────────────────── */

typedef enum
{
    NXG_ATTR_FLOAT,   /* float components */
    NXG_ATTR_UNORM8,  /* bytes, 0..255 as 0..1 */
    NXG_ATTR_SINT16,  /* signed 16-bit integers, read as ints (ivec) */
    NXG_ATTR_UINT16,  /* unsigned 16-bit integers, read as ints (ivec) */
} NxGfxAttrType;

typedef struct
{
    uint8_t location, components, type; /* type: NxGfxAttrType */
    uint8_t stream;                     /* 0 or 1 */
    uint16_t offset;
} NxGfxAttr;

typedef struct
{
    uint8_t count;
    NxGfxAttr attrs[6];
    uint16_t stride[2];
    bool instanced[2]; /* stream advances per instance */
} NxGfxLayout;

typedef enum
{
    NXG_TRIANGLES,
    NXG_TRIANGLE_STRIP,
} NxGfxPrimitive;

/* streams: one or two (instanced) vertex streams, as the layout says. */
void NxGfx_Draw(const NxGfxLayout *layout, const NxGfxData *streams, NxGfxPrimitive primitive, unsigned first,
                unsigned count, unsigned instances);
/* 32-bit indices. */
void NxGfx_DrawIndexed(const NxGfxLayout *layout, const NxGfxData *streams, NxGfxData indices, unsigned first,
                       unsigned count);
/* The full-screen quad: a strip of four vertices with aPos (location 0) in
 * 0..1, no stream needed. */
void NxGfx_DrawQuad(void);

/* ── Passes ─────────────────────────────────────────────────────────────── */

/* Draws go to colour (or the screen, with NxGfx_SetScreenTarget) and depth
 * (either may be NULL, not both); the viewport is set to the whole target
 * and the scissor turned off. Pixels drawn are visible to textures bound
 * afterwards (the backend orders that). */
void NxGfx_SetTarget(NxGfxTexture *colour, NxGfxTexture *depth);
void NxGfx_SetScreenTarget(void);
void NxGfx_Viewport(int x, int y, int width, int height);
/* The scissor also limits clears. */
void NxGfx_Scissor(bool enable, int x, int y, int width, int height);
void NxGfx_ClearColour(float r, float g, float b, float a);
void NxGfx_ClearDepth(float depth);
/* A hint for GPUs that draw a tile at a time (phones): the bound target's
 * colour and/or depth are not needed from here on. Before drawing over
 * all of a target that is not cleared, it saves reading the old picture
 * back; after the last draw that needs the depth buffer, writing it out.
 * What is discarded is undefined afterwards. Queued with the draws. */
void NxGfx_Discard(bool colour, bool depth);
/* True when multisampled targets resolve implicitly into a sampleable texture
 * (tiled mobile GPUs with EXT_multisampled_render_to_texture). */
bool NxGfx_ImplicitMsaa(void);

/* The screen as a target, when the picture can be drawn straight on it
 * (its size is the screen's: no copy at the end of the frame), or NULL.
 * Only a target: never bound as a texture, never a source. */
NxGfxTexture *NxGfx_ScreenTexture(void);
/* A multisampled target into a plain one of the same size and format. */
void NxGfx_Resolve(NxGfxTexture *source, NxGfxTexture *destination);
/* A whole texture onto a rectangle of another's first level (x, y from
 * the corner the target's rows start at; width 0: the whole of it),
 * scaled and filtered, neither multisampled: at half the size, a 2x2 box
 * filter. The bound target stays as it was. */
void NxGfx_Copy(NxGfxTexture *source, NxGfxTexture *destination, int x, int y, int width, int height);
/* A rectangle of a texture onto the same one of another of its size, pixel by
 * pixel (coordinates as NxGfx_Scissor's), neither multisampled. */
void NxGfx_CopyPart(NxGfxTexture *source, NxGfxTexture *destination, int x, int y, int width, int height);
/* A rectangle of a texture onto the screen target, filtered. */
void NxGfx_BlitToScreen(NxGfxTexture *source, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh);

/* ── Frames ─────────────────────────────────────────────────────────────── */

/* window: the backend's surface (an SDL_Window for GL, NULL on Switch). */
bool NxGfx_Init(void *window);
/* Whether the driver took a program that can be done without (classic mode's looks). */
bool NxGfx_HasProgram(int program);
void NxGfx_Shutdown(void);
/* A frame starts: the screen's size now (docked or handheld). */
void NxGfx_BeginFrame(int *width, int *height);
/* The frame is queued; shown when present. interval: display refreshes a
 * frame stays up (1: each; 2: every other, on a 120 Hz screen); 0: shown
 * at once, not waiting for the display. */
void NxGfx_EndFrame(bool present, int interval);
/* What the frame that last ended asked of the driver (for the log). */
typedef struct
{
    uint32_t passes;                    /* targets bound */
    uint32_t draws;                     /* draw calls */
    uint32_t flushes;                   /* times queued draws were sent */
    uint32_t vertexBytes, uniformBytes; /* transient data */
    uint32_t uploads, uploadBytes;      /* texture uploads */
    uint32_t copies, mipmaps;           /* copies, resolves and blits; mip chains remade */
} NxGfxStats;
void NxGfx_Stats(NxGfxStats *stats);
/* Frames begun so far (transient data is valid within one). */
unsigned NxGfx_Frame(void);
/* GPU timestamps: up to NXG_MARKS per frame, read back NXG_FRAMES_LATE
 * frames later without waiting. Marks 0..13 are the table's, 14 and 15 the
 * platform's (whole frame). */
#define NXG_MARKS 16
#define NXG_FRAMES_LATE 4
void NxGfx_Mark(unsigned mark);
/* Backend diagnostics, set before NxGfx_Init (command line KEY=VALUE):
 * gpusplit=1 makes each mark wait for all earlier GPU work, so the time
 * between marks is the pass's own; deko3d also takes compress=0 (no
 * hardware compression of render targets) and tiledcache=0; both take
 * aniso=N, the trilinear sampler's anisotropy (8). False for a
 * key the backend doesn't know. */
bool NxGfx_Option(const char *key, int value);
/* nx_gfx_bench.c: a short GPU benchmark, logged; outside a frame. */
void NxGfxBench_Run(void);
/* Of the frame NXG_FRAMES_LATE ago: when the GPU passed the mark, in real
 * microseconds from an arbitrary origin; false when that frame had none. */
bool NxGfx_MarkStamp(unsigned mark, uint64_t *micros);
/* The backend's name and the GPU's, for the log. */
const char *NxGfx_Describe(void);

#endif
