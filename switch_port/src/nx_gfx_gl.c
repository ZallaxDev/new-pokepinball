/*
 * nx_gfx.h on OpenGL 4.3 core (the Linux/PC build), on 4.1 core with NX_GL41
 * (macOS) and, with NX_GLES, on OpenGL ES 3.1+ (Android). Written for phones'
 * GPUs first, which draw a tile at a time and whose drivers are slow at what a
 * desktop's shrugs off:
 *
 * - Draws are queued (state, textures, uniform blocks, vertex data in CPU
 *   memory) and sent when the target changes or something needs them done.
 *   The frame's transient vertices and uniform blocks then go to the GPU in
 *   one write each per pass, into buffers the GPU is not reading: three of
 *   each, used in turn, never reallocated while a fence says the frame that
 *   used one is done. (Writing into a buffer with draws pending makes a
 *   phone's driver copy the whole buffer, or wait.)
 * - Redundant state, texture, buffer and vertex format calls are dropped
 *   when the queue is sent: a vertex array object per layout remembers what
 *   it points at.
 * - Multisampled targets resolve inside the tile where the driver can
 *   (EXT_multisampled_render_to_texture): the samples are never written to
 *   memory. Elsewhere they are renderbuffers, resolved by a blit.
 * - On ES, copies between targets are textured quads, part of the target's
 *   own pass, not glBlitFramebuffer (slow and unreliable on phones).
 * - The screen can be a target like any other (NxGfx_ScreenTexture).
 *
 * Uniform blocks stay std140 at binding 0; samplers are sampler objects;
 * textures immutable storage (but on 4.1, which has none).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL.h>

#include "nx_gfx.h"
#include "nx_gl.h"
#include "nx_platform.h"

#define UNIFORM_STREAM_MAX (4 << 20)
#define VERTEX_STREAM_MAX (16 << 20)
#define STREAM_SLOTS 3
#define MAX_TEXTURE_SLOTS 16
#define FBO_CACHE 64
#define VAO_CACHE 32
#define NO_NAME 0xffffffffu

/* The window's framebuffer: 0, but on iOS, where it is one like any other
 * (the layer's renderbuffer in it: sdl_ios.m), with attachments' names. */
#ifdef NX_IOS
extern unsigned NxIos_ScreenFramebuffer(void);
#define SCREEN_FBO ((GLuint)NxIos_ScreenFramebuffer())
#define SCREEN_COLOUR GL_COLOR_ATTACHMENT0
#define SCREEN_DEPTH GL_DEPTH_ATTACHMENT
#else
#define SCREEN_FBO 0u
#define SCREEN_COLOUR GL_COLOR
#define SCREEN_DEPTH GL_DEPTH
#endif

struct NxGfxTexture
{
    GLuint name;         /* texture; renderbuffer when multisampled and not implicit */
    int width, height, levels, samples;
    NxGfxFormat format;
    NxGfxSampler sampler;
    bool implicit;       /* multisampled, resolved by the driver into the texture `name` */
    bool screen;         /* the window's framebuffer (NxGfx_ScreenTexture) */
};

struct NxGfxBuffer
{
    GLuint name;
};

typedef struct
{
    GLenum internal, format, type;
    int bytes;
} Format;

static const Format kFormats[] = {
    [NXG_RGBA8] = {GL_RGBA8, GL_RGBA, GL_UNSIGNED_BYTE, 4},
    [NXG_R8] = {GL_R8, GL_RED, GL_UNSIGNED_BYTE, 1},
    [NXG_RG8] = {GL_RG8, GL_RG, GL_UNSIGNED_BYTE, 2},
    [NXG_RGBA16F] = {GL_RGBA16F, GL_RGBA, GL_HALF_FLOAT, 8},
    [NXG_RG11B10F] = {GL_R11F_G11F_B10F, GL_RGB, GL_UNSIGNED_INT_10F_11F_11F_REV, 4},
    [NXG_R16F] = {GL_R16F, GL_RED, GL_HALF_FLOAT, 2},
    [NXG_R8UI] = {GL_R8UI, GL_RED_INTEGER, GL_UNSIGNED_BYTE, 1},
    [NXG_DEPTH24] = {GL_DEPTH_COMPONENT24, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, 4},
};

/* Transient data: the frame's bytes in CPU memory, sent to this frame's
 * buffer (one of STREAM_SLOTS) as the queue is sent. */
typedef struct
{
    GLenum target;
    GLuint name[STREAM_SLOTS];
    size_t held[STREAM_SLOTS]; /* each buffer's size now */
    uint8_t *mapped[STREAM_SLOTS]; /* each buffer's memory, where it stays mapped (sPersistent) */
    size_t size, max;          /* the size buffers are made at; the most a frame may use */
    uint8_t *shadow;
    size_t at;       /* allocated so far this frame */
    size_t ready;    /* ...of which written by the caller (a draw followed) */
    size_t uploaded; /* ...of which in the GL buffer */
    unsigned slot;
} Stream;

typedef struct
{
    NxGfxLayout layout;
    GLuint vao;
    GLuint buffer[2]; /* what each stream's attributes point at */
    uint32_t offset[2];
    GLuint elements;
    uint8_t streams;  /* 1 or 2 */
} Vao;

enum
{
    CMD_PROGRAM,
    CMD_STATE,
    CMD_TEXTURE,
    CMD_VIEWPORT,
    CMD_SCISSOR,
    CMD_CLEAR_COLOUR,
    CMD_CLEAR_DEPTH,
    CMD_DISCARD,
    CMD_DRAW,
    CMD_DRAW_INDEXED,
};

typedef struct
{
    uint8_t kind;
    union
    {
        uint8_t program;
        NxGfxState state;
        struct
        {
            uint8_t slot;
            NxGfxTexture *texture;
        } texture;
        struct
        {
            int x, y, width, height;
            bool enable;
        } rect;
        float colour[4];
        float depth;
        struct
        {
            bool colour, depth;
        } discard;
        struct
        {
            uint8_t vao, primitive;
            NxGfxData streams[2], indices;
            uint32_t first, count, instances, uniformAt, uniformSize;
        } draw;
    } u;
} Cmd;

static SDL_Window *sWindow;
static GLuint sPrograms[NXG_PROGRAM_COUNT];
static GLuint sSamplers[NXG_SAMPLER_COUNT];
static int sAnisotropy = 8; /* aniso=N (NxGfx_Option) */
static NxGfxBuffer sQuad;
static const NxGfxLayout kQuadLayout = {1, {{0, 2, NXG_ATTR_FLOAT, 0, 0}}, {8, 0}, {false, false}};
static NxGfxTexture sScreen = {.screen = true, .levels = 1, .format = NXG_RGBA8};

static Stream sVertices = {.target = GL_ARRAY_BUFFER, .size = 1 << 20, .max = VERTEX_STREAM_MAX};
static Stream sBlocks = {.target = GL_UNIFORM_BUFFER, .size = 256 << 10, .max = UNIFORM_STREAM_MAX};
static GLsync sFences[STREAM_SLOTS];
static NxGfxBuffer sTransientRing; /* the frame's vertex stream buffer, as NxGfxData names it */
static GLint sUniformAlign = 256;
static uint8_t sUniforms[4096];
static size_t sUniformSize, sUniformAt;
static bool sUniformsDirty;

static Cmd *sCmds;
static unsigned sCmdCount, sCmdMax;

/* What GL has now, so that nothing is set twice. */
static NxGfxState sState;
static bool sStateValid;
static GLuint sBoundProgram = NO_NAME, sBoundFbo = NO_NAME, sBoundVao = NO_NAME, sArrayBuffer = NO_NAME;
static GLuint sSlotTexture[MAX_TEXTURE_SLOTS], sSlotSampler[MAX_TEXTURE_SLOTS];
static unsigned sActiveSlot;
static size_t sBlockAt = (size_t)-1, sBlockSize;
static int sViewport[4], sScissor[4];
static bool sViewportValid, sScissorOn;
static NxGfxTexture *sTargetColour, *sTargetDepth;
static bool sTargetValid;
static int sSwapInterval = -1;

static Vao sVaos[VAO_CACHE];
static unsigned sVaoCount;
static struct
{
    uint64_t colour, depth;
    GLuint fbo;
} sFbos[FBO_CACHE];

/* Extensions and options. */
static bool sImplicitMsaa; /* EXT_multisampled_render_to_texture */
static bool sColorBufferFloat = true; /* GL_EXT_color_buffer_float (RG11B10F renderability on GLES) */
static bool sDiscardCheck; /* discards as garish clears (discardcheck=1) */
static bool sStreamMap = true; /* streams written through a mapping (streammap=N), else glBufferSubData */
/* Streams on storage that stays mapped (buffer storage, where the driver
 * has it; persistent=N): written without a GL call. Each call to write a
 * buffer costs an Adreno's driver about 35 us, and there are two a pass. */
static bool sPersistent, sWantPersistent = true;
static bool sDiscards = true;  /* discard hints sent (discards=N) */
#ifdef NX_GLES
static bool sCopyDraws = true; /* copies as textured quads (copydraw=N) */
static bool sTimerQueries;     /* EXT_disjoint_timer_query, when asked (gputimes=1) */
static bool sWantTimes;
#else
static bool sCopyDraws;
#endif
static GLuint sCopyProgram;
static GLint sCopyRect;

static GLuint sQueries[NXG_FRAMES_LATE + 1][NXG_MARKS];
static uint32_t sMarksWritten[NXG_FRAMES_LATE + 1];
static unsigned sFrame;
static NxGfxStats sStats, sLastStats;
static char sDescription[256];

static void FlushCommands(void);

/* ── GL state, set once ─────────────────────────────────────────────────── */

static void BindFbo(GLuint fbo)
{
    if (sBoundFbo != fbo)
    {
        glBindFramebuffer(GL_FRAMEBUFFER, fbo);
        sBoundFbo = fbo;
    }
}

static void BindArrayBuffer(GLuint name)
{
    if (sArrayBuffer != name)
    {
        glBindBuffer(GL_ARRAY_BUFFER, name);
        sArrayBuffer = name;
    }
}

static void UseProgram(GLuint program)
{
    if (sBoundProgram != program)
    {
        glUseProgram(program);
        sBoundProgram = program;
    }
}

static void ActiveSlot(unsigned slot)
{
    if (sActiveSlot != slot)
    {
        glActiveTexture(GL_TEXTURE0 + slot);
        sActiveSlot = slot;
    }
}

static void BindSlot(unsigned slot, GLuint name, GLuint sampler)
{
    if (sSlotTexture[slot] != name)
    {
        ActiveSlot(slot);
        glBindTexture(GL_TEXTURE_2D, name);
        sSlotTexture[slot] = name;
    }
    if (sSlotSampler[slot] != sampler)
    {
        glBindSampler(slot, sampler);
        sSlotSampler[slot] = sampler;
    }
}

/* A texture bound to be changed (storage, upload, mipmaps), on whichever
 * slot is active, and that slot's own texture back after it (EditDone): a
 * texture the caller bound there before the change is still the one its
 * next draw samples (the post-processing's last pass sampled the finish map
 * as its bloom in the frame that map was remade). */
static void EditTexture(GLuint name)
{
    if (sSlotTexture[sActiveSlot] != name)
        glBindTexture(GL_TEXTURE_2D, name);
}

static void EditDone(GLuint name)
{
    if (sSlotTexture[sActiveSlot] != name)
        glBindTexture(GL_TEXTURE_2D, sSlotTexture[sActiveSlot]);
}

static void SetViewport(int x, int y, int width, int height)
{
    if (sViewportValid && sViewport[0] == x && sViewport[1] == y && sViewport[2] == width && sViewport[3] == height)
        return;
    glViewport(x, y, width, height);
    sViewport[0] = x, sViewport[1] = y, sViewport[2] = width, sViewport[3] = height;
    sViewportValid = true;
}

static void SetScissor(bool enable, int x, int y, int width, int height)
{
    if (enable)
    {
        if (!sScissorOn)
            glEnable(GL_SCISSOR_TEST);
        if (!sScissorOn || sScissor[0] != x || sScissor[1] != y || sScissor[2] != width || sScissor[3] != height)
        {
            glScissor(x, y, width, height);
            sScissor[0] = x, sScissor[1] = y, sScissor[2] = width, sScissor[3] = height;
        }
    }
    else if (sScissorOn)
        glDisable(GL_SCISSOR_TEST);
    sScissorOn = enable;
}

/* What the bound framebuffer held need not be kept. A hint of GL 4.3's and
 * ES 3.0's: 4.1 goes without it. */
static void Invalidate(GLsizei count, const GLenum *attachments)
{
#ifdef NX_GL41
    (void)count, (void)attachments;
#else
    glInvalidateFramebuffer(GL_FRAMEBUFFER, count, attachments);
#endif
}

static void ApplyState(const NxGfxState *s)
{
    if (sStateValid && memcmp(s, &sState, sizeof(sState)) == 0)
        return;
    if (!sStateValid || s->blend != sState.blend)
    {
        switch (s->blend)
        {
        case NXG_BLEND_NONE:
            glDisable(GL_BLEND);
            break;
        case NXG_BLEND_ALPHA:
            glEnable(GL_BLEND);
            glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            break;
        case NXG_BLEND_ADD:
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE);
            break;
        case NXG_BLEND_PREMUL:
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
            break;
        case NXG_BLEND_ADD_ALPHA:
            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE);
            break;
        case NXG_BLEND_UNDER:
            glEnable(GL_BLEND);
            glBlendFunc(GL_ONE_MINUS_DST_ALPHA, GL_ONE);
            break;
        }
    }
    if (!sStateValid || s->depth != sState.depth)
    {
        switch (s->depth)
        {
        case NXG_DEPTH_OFF:
            glDisable(GL_DEPTH_TEST);
            glDepthMask(GL_FALSE);
            break;
        case NXG_DEPTH_LESS:
        case NXG_DEPTH_LEQUAL:
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(s->depth == NXG_DEPTH_LESS ? GL_LESS : GL_LEQUAL);
            glDepthMask(GL_TRUE);
            break;
        case NXG_DEPTH_TEST_ONLY:
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_LEQUAL);
            glDepthMask(GL_FALSE);
            break;
        case NXG_DEPTH_ALWAYS:
            glEnable(GL_DEPTH_TEST);
            glDepthFunc(GL_ALWAYS);
            glDepthMask(GL_TRUE);
            break;
        }
    }
    if (!sStateValid || s->cull != sState.cull)
    {
        if (s->cull == NXG_CULL_NONE)
            glDisable(GL_CULL_FACE);
        else
        {
            glEnable(GL_CULL_FACE);
            glCullFace(s->cull == NXG_CULL_BACK ? GL_BACK : GL_FRONT);
        }
    }
    if (!sStateValid || s->colourMask != sState.colourMask)
        glColorMask(s->colourMask & 1, (s->colourMask >> 1) & 1, (s->colourMask >> 2) & 1, (s->colourMask >> 3) & 1);
    if (!sStateValid || s->depthBias != sState.depthBias || s->depthSlope != sState.depthSlope)
    {
        if (s->depthBias != 0 || s->depthSlope != 0)
        {
            glEnable(GL_POLYGON_OFFSET_FILL);
            glPolygonOffset(s->depthSlope, s->depthBias);
        }
        else
            glDisable(GL_POLYGON_OFFSET_FILL);
    }
    sState = *s;
    sStateValid = true;
}

/* ── Textures ───────────────────────────────────────────────────────────── */

static int MipCount(int width, int height)
{
    int n = 1;

    while (width > 1 || height > 1)
        width = width > 1 ? width / 2 : 1, height = height > 1 ? height / 2 : 1, n++;
    return n;
}

static bool IsRenderbuffer(const NxGfxTexture *t)
{
    return t->samples != 0 && !t->implicit;
}

/* Every level of the bound texture, its contents undefined. */
static void TexStorage(const Format *f, int levels, int width, int height)
{
#ifdef NX_GL41
    /* No immutable storage (4.2): each level made apart. */
    for (int level = 0; level < levels; level++)
    {
        glTexImage2D(GL_TEXTURE_2D, level, (GLint)f->internal, width, height, 0, f->format, f->type, NULL);
        width = width > 1 ? width / 2 : 1, height = height > 1 ? height / 2 : 1;
    }
    /* Drawing takes its filters from sampler objects. These make the texture
     * complete by itself too, whatever its format and levels: the defaults
     * would not (mipmaps to filter between, an integer one filtered). */
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
#else
    glTexStorage2D(GL_TEXTURE_2D, levels, f->internal, width, height);
#endif
}

NxGfxTexture *NxGfx_CreateTexture(int width, int height, NxGfxFormat format, int levels, int samples,
                                  NxGfxSampler sampler, unsigned flags)
{
    NxGfxTexture *t = calloc(1, sizeof(*t));

    if (format == NXG_RG11B10F && !sColorBufferFloat)
        format = NXG_RGBA16F;
    const Format *f = &kFormats[format];

    (void)flags;
    if (t == NULL)
        return NULL;
    t->width = width, t->height = height, t->format = format, t->sampler = sampler;
    t->samples = samples > 1 ? samples : 0;
    t->levels = levels <= 0 ? MipCount(width, height) : levels;
    /* Multisampled colour the driver resolves as it draws: a plain texture. */
    t->implicit = t->samples != 0 && sImplicitMsaa && format != NXG_DEPTH24;
    if (IsRenderbuffer(t))
    {
        glGenRenderbuffers(1, &t->name);
        glBindRenderbuffer(GL_RENDERBUFFER, t->name);
#ifdef NX_GLES
        /* Depth for an implicitly resolved colour target: the extension's own storage. */
        if (sImplicitMsaa)
            glRenderbufferStorageMultisampleEXT(GL_RENDERBUFFER, t->samples, f->internal, width, height);
        else
#endif
            glRenderbufferStorageMultisample(GL_RENDERBUFFER, t->samples, f->internal, width, height);
        t->levels = 1;
        return t;
    }
    if (t->implicit)
        t->levels = 1;
    glGenTextures(1, &t->name);
    EditTexture(t->name);
    TexStorage(f, t->levels, width, height);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, t->levels - 1);
    EditDone(t->name);
    return t;
}

static uint64_t FboKey(const NxGfxTexture *t, bool multisampled)
{
    /* Textures and renderbuffers number apart; a texture attached with or
     * without the driver's multisampling is two framebuffers. */
    return t == NULL ? 0 : (uint64_t)t->name | (uint64_t)(IsRenderbuffer(t) ? 1 : multisampled ? 2 : 4) << 32;
}

void NxGfx_DestroyTexture(NxGfxTexture **texture)
{
    NxGfxTexture *t = *texture;

    if (t == NULL || t->screen)
        return;
    FlushCommands();
    if (sTargetColour == t || sTargetDepth == t)
        sTargetValid = false;
    for (unsigned i = 0; i < FBO_CACHE; i++)
        if (sFbos[i].fbo != 0
            && (sFbos[i].colour == FboKey(t, false) || sFbos[i].colour == FboKey(t, true)
                || sFbos[i].depth == FboKey(t, false)))
        {
            if (sBoundFbo == sFbos[i].fbo)
                sBoundFbo = NO_NAME;
            glDeleteFramebuffers(1, &sFbos[i].fbo);
            memset(&sFbos[i], 0, sizeof(sFbos[i]));
        }
    if (IsRenderbuffer(t))
        glDeleteRenderbuffers(1, &t->name);
    else
    {
        /* GL unbinds it where it was bound. */
        for (unsigned i = 0; i < MAX_TEXTURE_SLOTS; i++)
            if (sSlotTexture[i] == t->name)
                sSlotTexture[i] = 0;
        glDeleteTextures(1, &t->name);
    }
    free(t);
    *texture = NULL;
}

int NxGfx_TextureWidth(const NxGfxTexture *texture)
{
    return texture->width;
}

int NxGfx_TextureHeight(const NxGfxTexture *texture)
{
    return texture->height;
}

void NxGfx_Upload(NxGfxTexture *texture, int level, int x, int y, int width, int height, const void *pixels,
                  int rowBytes)
{
    const Format *f = &kFormats[texture->format];

    FlushCommands(); /* draws queued before it read the old pixels */
    EditTexture(texture->name);
    if (rowBytes != 0)
        glPixelStorei(GL_UNPACK_ROW_LENGTH, rowBytes / f->bytes);
    glTexSubImage2D(GL_TEXTURE_2D, level, x, y, width, height, f->format, f->type, pixels);
    if (rowBytes != 0)
        glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    EditDone(texture->name);
    sStats.uploads++;
    sStats.uploadBytes += (uint32_t)(width * height * f->bytes);
}

void NxGfx_GenerateMipmaps(NxGfxTexture *texture)
{
    FlushCommands();
    EditTexture(texture->name);
    glGenerateMipmap(GL_TEXTURE_2D);
    EditDone(texture->name);
    sStats.mipmaps++;
}

void NxGfx_GenerateMipmapsPart(NxGfxTexture *texture, int x, int y, int width, int height)
{
    (void)x, (void)y, (void)width, (void)height;
    NxGfx_GenerateMipmaps(texture);
}

/* The framebuffer of a colour and/or depth target. draw: to be drawn into
 * (an implicitly resolved colour target then takes its samples); else read
 * from, or the plain texture drawn over. */
static GLuint Fbo(NxGfxTexture *colour, NxGfxTexture *depth, bool draw)
{
    bool multisampled = draw && colour != NULL && colour->implicit;
    uint64_t c = FboKey(colour, multisampled), d = FboKey(depth, false);
    unsigned free_ = FBO_CACHE;

    if (colour != NULL && colour->screen)
        return SCREEN_FBO;
    for (unsigned i = 0; i < FBO_CACHE; i++)
    {
        if (sFbos[i].fbo != 0 && sFbos[i].colour == c && sFbos[i].depth == d)
            return sFbos[i].fbo;
        if (sFbos[i].fbo == 0 && free_ == FBO_CACHE)
            free_ = i;
    }
    if (free_ == FBO_CACHE)
    {
        /* Full: drop one (the cache only saves remaking them). */
        free_ = sFrame % FBO_CACHE;
        if (sBoundFbo == sFbos[free_].fbo)
            sBoundFbo = NO_NAME;
        glDeleteFramebuffers(1, &sFbos[free_].fbo);
    }
    GLuint fbo;
    GLenum none = GL_NONE, attachment0 = GL_COLOR_ATTACHMENT0;
    glGenFramebuffers(1, &fbo);
    BindFbo(fbo);
    if (colour)
    {
        if (IsRenderbuffer(colour))
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, colour->name);
#ifdef NX_GLES
        else if (multisampled)
            glFramebufferTexture2DMultisampleEXT(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colour->name, 0,
                                                 colour->samples);
#endif
        else
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, colour->name, 0);
        glDrawBuffers(1, &attachment0);
    }
    else
    {
        glDrawBuffers(1, &none);
#ifdef NX_GL41
        /* Nor read from: a depth-only target must say so too on 4.1. */
        glReadBuffer(GL_NONE);
#endif
    }
    if (depth)
    {
        if (IsRenderbuffer(depth))
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth->name);
        else
            glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth->name, 0);
    }
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
        NxLog_Write(NX_LOG_ERROR, "gfx: target incomplete (%dx%d)", colour ? colour->width : depth->width,
                    colour ? colour->height : depth->height);
    sFbos[free_].colour = c, sFbos[free_].depth = d, sFbos[free_].fbo = fbo;
    return fbo;
}

void NxGfx_ReadPixels(NxGfxTexture *texture, int x, int y, int width, int height, uint32_t *out)
{
    GLuint previous;

    FlushCommands();
    previous = sBoundFbo;
    BindFbo(texture ? Fbo(texture, NULL, false) : SCREEN_FBO);
    glPixelStorei(GL_PACK_ALIGNMENT, 4);
    glReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, out);
    if (previous != NO_NAME)
        BindFbo(previous);
}

/* ── Buffers ────────────────────────────────────────────────────────────── */

NxGfxBuffer *NxGfx_CreateBuffer(const void *data, size_t size)
{
    NxGfxBuffer *b = calloc(1, sizeof(*b));

    if (b == NULL)
        return NULL;
    glGenBuffers(1, &b->name);
    BindArrayBuffer(b->name);
    glBufferData(GL_ARRAY_BUFFER, size ? size : 4, data, GL_STATIC_DRAW);
    return b;
}

void NxGfx_DestroyBuffer(NxGfxBuffer **buffer)
{
    if (*buffer == NULL)
        return;
    FlushCommands();
    /* Its name may be given to another buffer: nothing points at it now. */
    for (unsigned i = 0; i < sVaoCount; i++)
    {
        for (unsigned s = 0; s < 2; s++)
            if (sVaos[i].buffer[s] == (*buffer)->name)
                sVaos[i].buffer[s] = 0;
        if (sVaos[i].elements == (*buffer)->name)
            sVaos[i].elements = 0;
    }
    if (sArrayBuffer == (*buffer)->name)
        sArrayBuffer = NO_NAME;
    glDeleteBuffers(1, &(*buffer)->name);
    free(*buffer);
    *buffer = NULL;
}

static void StreamBind(Stream *s)
{
    if (s->target == GL_ARRAY_BUFFER)
        BindArrayBuffer(s->name[s->slot]);
    else
        glBindBuffer(s->target, s->name[s->slot]);
}

/* New storage for the stream's buffer in use: s->size bytes, mapped for
 * good where that can be (storage of that kind cannot be made again on the
 * same name, so the buffer is another one then; draws already sent keep
 * the old). If copyBytes > 0 on a persistent buffer, the already-written
 * prefix is copied GPU-side via glCopyBufferSubData without CPU readback. */
static void StreamStorage(Stream *s, size_t copyBytes)
{
    unsigned slot = s->slot;
    GLuint old = 0;

    if (sPersistent || s->mapped[slot] != NULL)
    {
        old = s->name[slot];
        /* Its name may be given to the new buffer: nothing points at it now. */
        for (unsigned i = 0; i < sVaoCount; i++)
            for (unsigned k = 0; k < 2; k++)
                if (sVaos[i].buffer[k] == old)
                    sVaos[i].buffer[k] = 0;
        if (sArrayBuffer == old)
            sArrayBuffer = NO_NAME;
        if (copyBytes == 0)
        {
            glDeleteBuffers(1, &old);
            old = 0;
        }
        glGenBuffers(1, &s->name[slot]);
        s->mapped[slot] = NULL;
        sBlockAt = (size_t)-1;
        if (s->target == GL_ARRAY_BUFFER)
            sTransientRing.name = s->name[slot];
    }
    StreamBind(s);
    if (sPersistent)
    {
        /* GL_MAP_PERSISTENT_BIT, GL_MAP_COHERENT_BIT, GL_DYNAMIC_STORAGE_BIT */
        const GLbitfield kept = GL_MAP_WRITE_BIT | 0x0040 | 0x0080;

#ifdef NX_GLES
        glBufferStorageEXT(s->target, (GLsizeiptr)s->size, NULL, kept | 0x0100);
#else
        glBufferStorage(s->target, (GLsizeiptr)s->size, NULL, kept | 0x0100);
#endif
        if (old != 0 && copyBytes > 0)
        {
            glBindBuffer(GL_COPY_READ_BUFFER, old);
            glUnmapBuffer(GL_COPY_READ_BUFFER);
            glBindBuffer(GL_COPY_WRITE_BUFFER, s->name[slot]);
            glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, (GLsizeiptr)copyBytes);
            glBindBuffer(GL_COPY_READ_BUFFER, 0);
            glBindBuffer(GL_COPY_WRITE_BUFFER, 0);
            glDeleteBuffers(1, &old);
            old = 0;
        }
        s->mapped[slot] = glMapBufferRange(s->target, 0, (GLsizeiptr)s->size, kept);
    }
    else
        glBufferData(s->target, (GLsizeiptr)s->size, NULL, GL_STREAM_DRAW);
    if (old != 0)
        glDeleteBuffers(1, &old);
    s->held[slot] = s->size;
}

/* The frame's buffer: the one of three used longest ago, with new storage
 * only when the GPU may still be reading it (busy) or it must grow. */
static void StreamBegin(Stream *s, unsigned slot, bool busy)
{
    s->slot = slot;
    s->at = s->ready = s->uploaded = 0;
    if (busy || s->held[slot] < s->size || (s->mapped[slot] != NULL) != sPersistent)
        StreamStorage(s, 0);
}

static size_t StreamAllocate(Stream *s, size_t size, size_t align)
{
    size_t at = (s->at + align - 1) & ~(align - 1);

    if (at + size > s->max)
    {
        NxLog_Write(NX_LOG_ERROR, "gfx: transient memory full");
        FlushCommands();
        /* Re-orphan storage so new writes at offset 0 cannot race with the
         * draws just submitted from the previous buffer. */
        StreamStorage(s, 0);
        at = 0;
        s->ready = s->uploaded = 0;
    }
    else if (s->mapped[s->slot] != NULL && at + size > s->held[s->slot])
    {
        while (s->size < at + size)
            s->size *= 2;
        StreamStorage(s, s->at);
    }
    s->at = at + size;
    return at;
}

static uint8_t *StreamWritePtr(Stream *s, size_t at, size_t size)
{
    uint8_t *mapped = s->mapped[s->slot];

    if (mapped != NULL && at + size <= s->held[s->slot])
        return mapped + at;
    return s->shadow + at;
}

/* What the caller has written since the last time, into the GL buffer. */
static void StreamUpload(Stream *s, uint32_t *bytes)
{
    size_t from = s->uploaded, size;
    void *p;

    if (s->ready <= from)
        return;
    if (s->mapped[s->slot] != NULL)
    {
        /* Already written straight into persistent mapped storage (StreamAllocate
         * grew the buffer GPU-side if needed). */
        size = s->ready - from;
        s->uploaded = s->ready;
        *bytes += (uint32_t)size;
        return;
    }
    if (s->ready > s->held[s->slot])
    {
        /* Outgrown: larger storage (draws already sent keep the old one). */
        while (s->size < s->ready)
            s->size *= 2;
        StreamStorage(s, 0);
        from = 0;
        sBlockAt = (size_t)-1;
    }
    size = s->ready - from;
    StreamBind(s);
    /* Not synchronised: nothing the GPU has been sent reads these bytes. */
    p = sStreamMap ? glMapBufferRange(s->target, (GLintptr)from, (GLsizeiptr)size,
                                      GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_RANGE_BIT | GL_MAP_UNSYNCHRONIZED_BIT)
                   : NULL;
    if (p != NULL)
    {
        memcpy(p, s->shadow + from, size);
        glUnmapBuffer(s->target);
    }
    else
        glBufferSubData(s->target, (GLintptr)from, (GLsizeiptr)size, s->shadow + from);
    s->uploaded = s->ready;
    *bytes += (uint32_t)size;
}

NxGfxData NxGfx_Transient(const void *data, size_t size, void **write)
{
    NxGfxData d = {&sTransientRing, 0};
    size_t at = StreamAllocate(&sVertices, size, 16);
    uint8_t *dst = StreamWritePtr(&sVertices, at, size);

    d.offset = (uint32_t)at;
    if (data != NULL)
        memcpy(dst, data, size);
    if (write != NULL)
        *write = dst;
    return d;
}

/* ── The queue ──────────────────────────────────────────────────────────── */

static Cmd *Record(uint8_t kind)
{
    Cmd *c;

    if (sCmdCount == sCmdMax)
    {
        unsigned max = sCmdMax ? sCmdMax * 2 : 1024;
        Cmd *grown = realloc(sCmds, max * sizeof(*sCmds));
        static Cmd lost;

        if (grown == NULL)
        {
            FlushCommands(); /* sent as they are; the array kept */
            if (sCmdMax == 0)
                return &lost;
        }
        else
            sCmds = grown, sCmdMax = max;
    }
    c = &sCmds[sCmdCount++];
    c->kind = kind;
    return c;
}

void NxGfx_SetProgram(NxGfxProgram program)
{
    Record(CMD_PROGRAM)->u.program = (uint8_t)program;
}

void NxGfx_SetState(const NxGfxState *s)
{
    /* Whole, padding included, so that states compare by their bytes. */
    Cmd *c = Record(CMD_STATE);

    memset(&c->u.state, 0, sizeof(c->u.state));
    c->u.state.blend = s->blend, c->u.state.depth = s->depth, c->u.state.cull = s->cull;
    c->u.state.colourMask = s->colourMask;
    c->u.state.depthBias = s->depthBias, c->u.state.depthSlope = s->depthSlope;
}

void NxGfx_SetUniforms(const void *data, size_t size)
{
    if (size > sizeof(sUniforms))
        size = sizeof(sUniforms);
    if (!sUniformsDirty && size == sUniformSize && memcmp(sUniforms, data, size) == 0)
        return; /* the block the last draw used */
    memcpy(sUniforms, data, size);
    sUniformSize = size;
    sUniformsDirty = true;
}

void NxGfx_BindTexture(unsigned slot, NxGfxTexture *texture)
{
    Cmd *c;

    if (slot >= MAX_TEXTURE_SLOTS)
        return;
    c = Record(CMD_TEXTURE);
    c->u.texture.slot = (uint8_t)slot;
    c->u.texture.texture = texture;
}

void NxGfx_Viewport(int x, int y, int width, int height)
{
    Cmd *c = Record(CMD_VIEWPORT);

    c->u.rect.x = x, c->u.rect.y = y, c->u.rect.width = width, c->u.rect.height = height;
}

void NxGfx_Scissor(bool enable, int x, int y, int width, int height)
{
    Cmd *c = Record(CMD_SCISSOR);

    c->u.rect.enable = enable;
    c->u.rect.x = x, c->u.rect.y = y, c->u.rect.width = width, c->u.rect.height = height;
}

void NxGfx_ClearColour(float r, float g, float b, float a)
{
    Cmd *c = Record(CMD_CLEAR_COLOUR);

    c->u.colour[0] = r, c->u.colour[1] = g, c->u.colour[2] = b, c->u.colour[3] = a;
}

void NxGfx_ClearDepth(float depth)
{
    Record(CMD_CLEAR_DEPTH)->u.depth = depth;
}

void NxGfx_Discard(bool colour, bool depth)
{
    Cmd *c = Record(CMD_DISCARD);

    c->u.discard.colour = colour, c->u.discard.depth = depth;
}

static bool SameLayout(const NxGfxLayout *a, const NxGfxLayout *b)
{
    if (a->count != b->count || a->stride[0] != b->stride[0] || a->stride[1] != b->stride[1]
        || a->instanced[0] != b->instanced[0] || a->instanced[1] != b->instanced[1])
        return false;
    for (unsigned i = 0; i < a->count; i++)
        if (a->attrs[i].location != b->attrs[i].location || a->attrs[i].components != b->attrs[i].components
            || a->attrs[i].type != b->attrs[i].type || a->attrs[i].stream != b->attrs[i].stream
            || a->attrs[i].offset != b->attrs[i].offset)
            return false;
    return true;
}

/* The layout's vertex array object (made when the queue is sent). */
static unsigned LayoutVao(const NxGfxLayout *layout)
{
    static unsigned last;

    if (last < sVaoCount && SameLayout(&sVaos[last].layout, layout))
        return last;
    for (unsigned i = 0; i < sVaoCount; i++)
        if (SameLayout(&sVaos[i].layout, layout))
            return last = i;
    if (sVaoCount == VAO_CACHE)
    {
        /* More layouts than expected: the first one's place, made again. */
        FlushCommands();
        if (sBoundVao == sVaos[0].vao)
            sBoundVao = NO_NAME;
        glDeleteVertexArrays(1, &sVaos[0].vao);
        sVaos[0] = sVaos[--sVaoCount];
    }
    memset(&sVaos[sVaoCount], 0, sizeof(sVaos[0]));
    sVaos[sVaoCount].layout = *layout;
    sVaos[sVaoCount].streams = 1;
    for (unsigned i = 0; i < layout->count; i++)
        if (layout->attrs[i].stream == 1)
            sVaos[sVaoCount].streams = 2;
    return last = sVaoCount++;
}

static Cmd *RecordDraw(uint8_t kind, const NxGfxLayout *layout, const NxGfxData *streams, unsigned first,
                       unsigned count)
{
    unsigned vao = LayoutVao(layout);
    Cmd *c;

    if (sUniformsDirty)
    {
        sUniformAt = StreamAllocate(&sBlocks, sUniformSize, (size_t)sUniformAlign);
        memcpy(StreamWritePtr(&sBlocks, sUniformAt, sUniformSize), sUniforms, sUniformSize);
        sBlocks.ready = sBlocks.at;
        sUniformsDirty = false;
    }
    c = Record(kind);
    c->u.draw.vao = (uint8_t)vao;
    c->u.draw.streams[0] = streams[0];
    c->u.draw.streams[1] = sVaos[vao].streams > 1 ? streams[1] : streams[0];
    c->u.draw.first = first, c->u.draw.count = count;
    c->u.draw.uniformAt = (uint32_t)sUniformAt, c->u.draw.uniformSize = (uint32_t)sUniformSize;
    /* Transient memory handed out before a draw is written by now. */
    sVertices.ready = sVertices.at;
    return c;
}

void NxGfx_Draw(const NxGfxLayout *layout, const NxGfxData *streams, NxGfxPrimitive primitive, unsigned first,
                unsigned count, unsigned instances)
{
    Cmd *c = RecordDraw(CMD_DRAW, layout, streams, first, count);

    c->u.draw.primitive = (uint8_t)primitive;
    c->u.draw.instances = instances > 1 || layout->instanced[0] || layout->instanced[1] ? instances : 0;
}

void NxGfx_DrawIndexed(const NxGfxLayout *layout, const NxGfxData *streams, NxGfxData indices, unsigned first,
                       unsigned count)
{
    Cmd *c = RecordDraw(CMD_DRAW_INDEXED, layout, streams, first, count);

    c->u.draw.indices = indices;
}

void NxGfx_DrawQuad(void)
{
    NxGfxData stream = {&sQuad, 0};

    NxGfx_Draw(&kQuadLayout, &stream, NXG_TRIANGLE_STRIP, 0, 4, 1);
}

#ifdef NX_GL_BY_NAME
/* The layout's attributes pointing at the draw's data: ES 3.0 and GL 4.1 say
 * where and how in one call an attribute, made again when the buffer or offset
 * changes. */
static void UseVao(Vao *v, const NxGfxData *streams)
{
    static const GLenum types[] = {GL_FLOAT, GL_UNSIGNED_BYTE, GL_SHORT, GL_UNSIGNED_SHORT};
    bool fresh = v->vao == 0;
    unsigned nstreams = v->streams ? v->streams : 1;

    if (fresh)
        glGenVertexArrays(1, &v->vao);
    if (sBoundVao != v->vao)
    {
        glBindVertexArray(v->vao);
        sBoundVao = v->vao;
    }
    for (unsigned s = 0; s < nstreams; s++)
    {
        GLuint name = streams[s].buffer->name;

        if (!fresh && v->buffer[s] == name && v->offset[s] == streams[s].offset)
            continue;
        BindArrayBuffer(name);
        for (unsigned i = 0; i < v->layout.count; i++)
        {
            const NxGfxAttr *a = &v->layout.attrs[i];
            const void *at = (const void *)(uintptr_t)(streams[s].offset + a->offset);

            if (a->stream != s)
                continue;
            if (a->type == NXG_ATTR_SINT16 || a->type == NXG_ATTR_UINT16)
                glVertexAttribIPointer(a->location, a->components, types[a->type], v->layout.stride[s], at);
            else
                glVertexAttribPointer(a->location, a->components, types[a->type], a->type == NXG_ATTR_UNORM8,
                                      v->layout.stride[s], at);
            if (fresh)
            {
                glVertexAttribDivisor(a->location, v->layout.instanced[s] ? 1 : 0);
                glEnableVertexAttribArray(a->location);
            }
        }
        v->buffer[s] = name, v->offset[s] = streams[s].offset;
    }
}
#else
/* The layout's attributes pointing at the draw's data: GL 4.3 / GLES 3.1
 * separate attribute format set once on creation, one glBindVertexBuffer per
 * stream when the buffer or offset changes. */
static void UseVao(Vao *v, const NxGfxData *streams)
{
    static const GLenum types[] = {GL_FLOAT, GL_UNSIGNED_BYTE, GL_SHORT, GL_UNSIGNED_SHORT};
    bool fresh = v->vao == 0;
    unsigned nstreams = v->streams ? v->streams : 1;

    if (fresh)
        glGenVertexArrays(1, &v->vao);
    if (sBoundVao != v->vao)
    {
        glBindVertexArray(v->vao);
        sBoundVao = v->vao;
    }
    if (fresh)
    {
        for (unsigned i = 0; i < v->layout.count; i++)
        {
            const NxGfxAttr *a = &v->layout.attrs[i];

            if (a->type == NXG_ATTR_SINT16 || a->type == NXG_ATTR_UINT16)
                glVertexAttribIFormat(a->location, a->components, types[a->type], a->offset);
            else
                glVertexAttribFormat(a->location, a->components, types[a->type], a->type == NXG_ATTR_UNORM8, a->offset);
            glVertexAttribBinding(a->location, a->stream);
            glEnableVertexAttribArray(a->location);
        }
        for (unsigned s = 0; s < nstreams; s++)
            glVertexBindingDivisor(s, v->layout.instanced[s] ? 1 : 0);
    }
    for (unsigned s = 0; s < nstreams; s++)
    {
        GLuint name = streams[s].buffer->name;

        if (!fresh && v->buffer[s] == name && v->offset[s] == streams[s].offset)
            continue;
        glBindVertexBuffer(s, name, (GLintptr)streams[s].offset, v->layout.stride[s]);
        v->buffer[s] = name, v->offset[s] = streams[s].offset;
    }
}
#endif

static const GLenum kPrimitives[] = {GL_TRIANGLES, GL_TRIANGLE_STRIP};

#ifndef NX_GLES
/* fragcount=1 (a test): the fragments the table's program keeps (they pass
 * the depth test), a frame, logged every 300 against the screen's pixels:
 * how many times over the scene is shaded. */
#define FRAG_QUERIES 512
static bool sFragCount;
static GLuint sFragQueries[FRAG_QUERIES];
static unsigned sFragQueryCount, sFragFrames;
static uint64_t sFragTotal, sFragGeneral;
static bool sFragIsGeneral[FRAG_QUERIES];
static unsigned sReplayProgram;

static void FragCountFrame(void)
{
    if (!sFragCount)
        return;
    for (unsigned i = 0; i < sFragQueryCount; i++)
    {
        GLuint n = 0;
        glGetQueryObjectuiv(sFragQueries[i], GL_QUERY_RESULT, &n);
        sFragTotal += n;
        if (sFragIsGeneral[i])
            sFragGeneral += n;
    }
    sFragQueryCount = 0;
    if (++sFragFrames == 300)
    {
        NxLog_Write(NX_LOG_VIDEO,
                    "gfx: table fragments a frame %.2f times the screen's %dx%d pixels (%.2f by the general program)",
                    (double)sFragTotal / sFragFrames / ((double)sScreen.width * sScreen.height), sScreen.width,
                    sScreen.height, (double)sFragGeneral / sFragFrames / ((double)sScreen.width * sScreen.height));
        sFragTotal = 0, sFragGeneral = 0, sFragFrames = 0;
    }
}
#endif

static void SendDraw(const Cmd *c)
{
    Vao *v = &sVaos[c->u.draw.vao];
#ifndef NX_GLES
    bool counted = sFragCount && sReplayProgram >= NXG_PROG_TABLE && sReplayProgram <= NXG_PROG_TABLE_FLOOR_SAPPHIRE_FAST && sFragQueryCount < FRAG_QUERIES;

    if (counted)
    {
        if (sFragQueries[sFragQueryCount] == 0)
            glGenQueries(1, &sFragQueries[sFragQueryCount]);
        sFragIsGeneral[sFragQueryCount] = sReplayProgram == NXG_PROG_TABLE;
        glBeginQuery(0x8914 /* GL_SAMPLES_PASSED */, sFragQueries[sFragQueryCount++]);
    }
#endif

    UseVao(v, c->u.draw.streams);
    if (c->u.draw.uniformSize != 0 && (sBlockAt != c->u.draw.uniformAt || sBlockSize != c->u.draw.uniformSize))
    {
        sBlockAt = c->u.draw.uniformAt, sBlockSize = c->u.draw.uniformSize;
        glBindBufferRange(GL_UNIFORM_BUFFER, 0, sBlocks.name[sBlocks.slot], (GLintptr)sBlockAt, (GLsizeiptr)sBlockSize);
    }
    if (c->kind == CMD_DRAW_INDEXED)
    {
        if (v->elements != c->u.draw.indices.buffer->name)
        {
            v->elements = c->u.draw.indices.buffer->name;
            glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, v->elements);
        }
        glDrawElements(GL_TRIANGLES, (GLsizei)c->u.draw.count, GL_UNSIGNED_INT,
                       (const void *)(uintptr_t)(c->u.draw.indices.offset + c->u.draw.first * 4));
    }
    else if (c->u.draw.instances != 0)
        glDrawArraysInstanced(kPrimitives[c->u.draw.primitive], (GLint)c->u.draw.first, (GLsizei)c->u.draw.count,
                              (GLsizei)c->u.draw.instances);
    else
        glDrawArrays(kPrimitives[c->u.draw.primitive], (GLint)c->u.draw.first, (GLsizei)c->u.draw.count);
#ifndef NX_GLES
    if (counted)
        glEndQuery(0x8914);
#endif
    sStats.draws++;
}

/* Everything queued, to the driver: the transient data first. */
static void FlushCommands(void)
{
    unsigned count = sCmdCount;

    if (count == 0)
        return;
    sCmdCount = 0; /* nothing below queues; were it to, it would not recurse */
    StreamUpload(&sVertices, &sStats.vertexBytes);
    StreamUpload(&sBlocks, &sStats.uniformBytes);
    for (unsigned i = 0; i < count; i++)
    {
        const Cmd *c = &sCmds[i];

        switch (c->kind)
        {
        case CMD_PROGRAM:
            UseProgram(sPrograms[c->u.program]);
#ifndef NX_GLES
            sReplayProgram = c->u.program;
#endif
            break;
        case CMD_STATE:
            ApplyState(&c->u.state);
            break;
        case CMD_TEXTURE:
        {
            const NxGfxTexture *t = c->u.texture.texture;

            if (t != NULL && (t->screen || IsRenderbuffer(t)))
                t = NULL; /* never sampled */
            BindSlot(c->u.texture.slot, t ? t->name : 0, t ? sSamplers[t->sampler] : 0);
            break;
        }
        case CMD_VIEWPORT:
            SetViewport(c->u.rect.x, c->u.rect.y, c->u.rect.width, c->u.rect.height);
            break;
        case CMD_SCISSOR:
            SetScissor(c->u.rect.enable, c->u.rect.x, c->u.rect.y, c->u.rect.width, c->u.rect.height);
            break;
        case CMD_CLEAR_COLOUR:
            if (!sStateValid || sState.colourMask != 15)
            {
                glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                sState.colourMask = 15;
            }
            glClearColor(c->u.colour[0], c->u.colour[1], c->u.colour[2], c->u.colour[3]);
            glClear(GL_COLOR_BUFFER_BIT);
            break;
        case CMD_CLEAR_DEPTH:
            if (!sStateValid || sState.depth == NXG_DEPTH_OFF || sState.depth == NXG_DEPTH_TEST_ONLY)
            {
                glDepthMask(GL_TRUE);
                if (sStateValid)
                    sState.depth = 0xFF; /* force depth-mask/func reapply on next draw */
            }
#ifdef NX_GLES
            glClearDepthf(c->u.depth);
#else
            glClearDepth(c->u.depth);
#endif
            glClear(GL_DEPTH_BUFFER_BIT);
            break;
        case CMD_DISCARD:
        {
            GLenum attachments[2];
            GLsizei n = 0;

            if (c->u.discard.colour)
                attachments[n++] = sBoundFbo == SCREEN_FBO ? SCREEN_COLOUR : GL_COLOR_ATTACHMENT0;
            if (c->u.discard.depth)
                attachments[n++] = sBoundFbo == SCREEN_FBO ? SCREEN_DEPTH : GL_DEPTH_ATTACHMENT;
            if (sDiscardCheck)
            {
                /* What is discarded must not be seen: make it garish, so a
                 * frame dump shows a wrong hint (discardcheck=1). */
                bool scissor = sScissorOn;

                SetScissor(false, 0, 0, 0, 0);
                if (c->u.discard.colour)
                {
                    glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
                    glClearColor(1, 0, 1, 1);
                    glClear(GL_COLOR_BUFFER_BIT);
                }
                if (c->u.discard.depth)
                {
                    glDepthMask(GL_TRUE);
#ifdef NX_GLES
                    glClearDepthf(0);
#else
                    glClearDepth(0);
#endif
                    glClear(GL_DEPTH_BUFFER_BIT);
                }
                sStateValid = false;
                if (scissor)
                    SetScissor(true, sScissor[0], sScissor[1], sScissor[2], sScissor[3]);
            }
            else if (n != 0 && sDiscards)
                Invalidate(n, attachments);
            break;
        }
        case CMD_DRAW:
        case CMD_DRAW_INDEXED:
            SendDraw(c);
            break;
        }
    }
    sStats.flushes++;
}

/* ── Passes ─────────────────────────────────────────────────────────────── */

void NxGfx_SetTarget(NxGfxTexture *colour, NxGfxTexture *depth)
{
    NxGfxTexture *t = colour ? colour : depth;

    if (sTargetValid && sTargetColour == colour && sTargetDepth == depth)
    {
        NxGfx_Viewport(0, 0, t->width, t->height);
        NxGfx_Scissor(false, 0, 0, 0, 0);
        return;
    }
    FlushCommands();
    BindFbo(Fbo(colour, depth, true));
    sTargetColour = colour, sTargetDepth = depth, sTargetValid = true;
    SetViewport(0, 0, t->width, t->height);
    SetScissor(false, 0, 0, 0, 0);
    sStats.passes++;
}

bool NxGfx_ImplicitMsaa(void)
{
    return sImplicitMsaa;
}

void NxGfx_SetScreenTarget(void)
{
    NxGfx_SetTarget(&sScreen, NULL);
}

NxGfxTexture *NxGfx_ScreenTexture(void)
{
    return &sScreen;
}

/* The source's rectangle (in its pixels) over a rectangle of a framebuffer,
 * as a textured quad; GL's viewport and scissor put back afterwards. */
static void CopyQuad(NxGfxTexture *source, int sx, int sy, int sw, int sh, GLuint fbo, int x, int y, int width,
                     int height, bool whole)
{
    static const NxGfxState kCopyState = {NXG_BLEND_NONE, NXG_DEPTH_OFF, NXG_CULL_NONE, 15, 0, 0};
    static Vao quad = {.layout = {1, {{0, 2, NXG_ATTR_FLOAT, 0, 0}}, {8, 0}, {false, false}}};
    NxGfxData stream = {&sQuad, 0};
    NxGfxData streams[2];
    int viewport[4] = {sViewport[0], sViewport[1], sViewport[2], sViewport[3]};
    int scissor[4] = {sScissor[0], sScissor[1], sScissor[2], sScissor[3]};
    bool scissorOn = sScissorOn;

    streams[0] = streams[1] = stream;
    BindFbo(fbo);
    if (whole)
    {
        /* All of it drawn over: the old picture need not be read back. */
        GLenum attachment = fbo == SCREEN_FBO ? SCREEN_COLOUR : GL_COLOR_ATTACHMENT0;

        Invalidate(1, &attachment);
    }
    SetViewport(x, y, width, height);
    SetScissor(false, 0, 0, 0, 0);
    ApplyState(&kCopyState);
    UseProgram(sCopyProgram);
    glUniform4f(sCopyRect, sx / (float)source->width, sy / (float)source->height, sw / (float)source->width,
                sh / (float)source->height);
    BindSlot(0, source->name, sSamplers[NXG_SAMPLE_LINEAR]);
    UseVao(&quad, streams);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    SetViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    SetScissor(scissorOn, scissor[0], scissor[1], scissor[2], scissor[3]);
}

/* glBlitFramebuffer between two framebuffers; `after` is left bound. */
static void Blit(GLuint from, int sx0, int sy0, int sx1, int sy1, GLuint to, int dx0, int dy0, int dx1, int dy1,
                 GLenum filter, GLuint after)
{
    bool scissorOn = sScissorOn;

    glBindFramebuffer(GL_READ_FRAMEBUFFER, from);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, to);
    if (scissorOn)
        glDisable(GL_SCISSOR_TEST);
    glBlitFramebuffer(sx0, sy0, sx1, sy1, dx0, dy0, dx1, dy1, GL_COLOR_BUFFER_BIT, filter);
    if (scissorOn)
        glEnable(GL_SCISSOR_TEST);
    sBoundFbo = NO_NAME;
    BindFbo(after);
}

void NxGfx_Resolve(NxGfxTexture *source, NxGfxTexture *destination)
{
    GLuint to;

    FlushCommands();
    to = Fbo(destination, NULL, true);
    if (IsRenderbuffer(source))
    {
        GLuint from = Fbo(source, NULL, true);
        Blit(from, 0, 0, source->width, source->height, to, 0, 0, destination->width, destination->height, GL_NEAREST,
             from);
        if (sDiscards)
        {
            GLenum att = GL_COLOR_ATTACHMENT0;
            Invalidate(1, &att);
        }
        BindFbo(to);
    }
    else if (sCopyDraws)
        /* Resolved already (implicit): the picture, as it is. */
        CopyQuad(source, 0, 0, source->width, source->height, to, 0, 0, destination->width, destination->height,
                 true);
    else
        Blit(Fbo(source, NULL, false), 0, 0, source->width, source->height, to, 0, 0, destination->width,
             destination->height, GL_NEAREST, to);
    sTargetColour = destination, sTargetDepth = NULL, sTargetValid = true;
    /* The destination is the target from here, whole. */
    SetViewport(0, 0, destination->width, destination->height);
    SetScissor(false, 0, 0, 0, 0);
    sStats.copies++;
}

void NxGfx_Copy(NxGfxTexture *source, NxGfxTexture *destination, int x, int y, int width, int height)
{
    GLuint bound, to;

    if (width <= 0 || height <= 0)
        x = y = 0, width = destination->width, height = destination->height;
    FlushCommands();
    bound = sBoundFbo;
    to = Fbo(destination, NULL, true);
    if (bound == NO_NAME)
        bound = to;
    if (sCopyDraws && !IsRenderbuffer(source))
    {
        CopyQuad(source, 0, 0, source->width, source->height, to, x, y, width, height,
                 x == 0 && y == 0 && width == destination->width && height == destination->height);
        BindFbo(bound);
    }
    else
        Blit(Fbo(source, NULL, false), 0, 0, source->width, source->height, to, x, y, x + width, y + height,
             GL_LINEAR, bound);
    sStats.copies++;
}

void NxGfx_CopyPart(NxGfxTexture *source, NxGfxTexture *destination, int x, int y, int width, int height)
{
    GLuint bound, to;

    if (width <= 0 || height <= 0)
        return;
    FlushCommands();
    bound = sBoundFbo;
    to = Fbo(destination, NULL, true);
    if (bound == NO_NAME)
        bound = to;
    if (sCopyDraws && !IsRenderbuffer(source))
    {
        CopyQuad(source, x, y, width, height, to, x, y, width, height,
                 x == 0 && y == 0 && width == destination->width && height == destination->height);
        BindFbo(bound);
    }
    else
        Blit(Fbo(source, NULL, false), x, y, x + width, y + height, to, x, y, x + width, y + height, GL_NEAREST, bound);
    sStats.copies++;
}

void NxGfx_BlitToScreen(NxGfxTexture *source, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh)
{
    FlushCommands();
    if (sCopyDraws && !IsRenderbuffer(source))
    {
        CopyQuad(source, sx, sy, sw, sh, SCREEN_FBO, dx, dy, dw, dh,
                 dx == 0 && dy == 0 && dw == sScreen.width && dh == sScreen.height);
        BindFbo(SCREEN_FBO);
    }
    else
        Blit(Fbo(source, NULL, false), sx, sy, sx + sw, sy + sh, SCREEN_FBO, dx, dy, dx + dw, dy + dh, GL_LINEAR,
             SCREEN_FBO);
    sTargetValid = false;
    sStats.copies++;
}

/* ── Frames ─────────────────────────────────────────────────────────────── */

#if defined(NX_ES30)
#define GLSL_HEAD "#version 300 es\nprecision highp float;\n"
#elif defined(NX_GLES)
#define GLSL_HEAD "#version 310 es\nprecision highp float;\n"
#elif defined(NX_GL41)
#define GLSL_HEAD "#version 410 core\n"
#else
#define GLSL_HEAD "#version 430 core\n"
#endif

static const char kCopyVertex[] = GLSL_HEAD "layout(location = 0) in vec2 aPos;\n"
                                            "uniform vec4 uRect;\n"
                                            "out vec2 vUv;\n"
                                            "void main()\n"
                                            "{\n"
                                            "    vUv = uRect.xy + aPos * uRect.zw;\n"
                                            "    gl_Position = vec4(aPos * 2.0 - 1.0, 0.0, 1.0);\n"
                                            "}\n";
static const char kCopyFragment[] = GLSL_HEAD "uniform highp sampler2D uTex;\n"
                                              "in vec2 vUv;\n"
                                              "layout(location = 0) out vec4 oColour;\n"
                                              "void main()\n"
                                              "{\n"
                                              "    oColour = texture(uTex, vUv);\n"
                                              "}\n";

static GLuint Program(unsigned id)
{
    static const char *const kAttributes[] = {NULL};

    return NxGl_Program(kNxGfxShaderGl[id][0], kNxGfxShaderGl[id][1], kAttributes);
}

/* Classic mode's looks: a driver that refuses one of them goes without it. */
static bool Spared(unsigned id)
{
    return id == NXG_PROG_CLASSIC_BACK || id == NXG_PROG_CLASSIC_PICTURE;
}

bool NxGfx_HasProgram(int program)
{
    return sPrograms[program] != 0;
}

static bool HasExtension(const char *name)
{
    GLint count = 0;

    glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (GLint i = 0; i < count; i++)
    {
        const char *e = (const char *)glGetStringi(GL_EXTENSIONS, (GLuint)i);

        if (e != NULL && strcmp(e, name) == 0)
            return true;
    }
    return false;
}

static bool StreamInit(Stream *s)
{
    s->shadow = malloc(s->max); /* pages are only touched as frames use them */
    if (s->shadow == NULL)
        return false;
    glGenBuffers(STREAM_SLOTS, s->name);
    return true;
}

bool NxGfx_Init(void *window)
{
    static const float quad[] = {0, 0, 1, 0, 0, 1, 1, 1};
    static const char *const kNoAttributes[] = {NULL};
    uint64_t start = NxPlatform_Micros();

    sWindow = window;
#ifdef NX_GLES
    sPersistent = sWantPersistent && HasExtension("GL_EXT_buffer_storage") && glBufferStorageEXT != NULL;
#else
    sPersistent = sWantPersistent && HasExtension("GL_ARB_buffer_storage") && glBufferStorage != NULL;
#endif
#ifdef NX_GLES
    sImplicitMsaa = HasExtension("GL_EXT_multisampled_render_to_texture")
                    && glFramebufferTexture2DMultisampleEXT != NULL && glRenderbufferStorageMultisampleEXT != NULL;
    sColorBufferFloat = HasExtension("GL_EXT_color_buffer_float");
    if (sWantTimes && HasExtension("GL_EXT_disjoint_timer_query") && glQueryCounterEXT != NULL
        && glGetQueryObjectui64vEXT != NULL && glGetQueryivEXT != NULL)
    {
        GLint bits = 0;

        glGetQueryivEXT(GL_TIMESTAMP_EXT, GL_QUERY_COUNTER_BITS_EXT, &bits);
        sTimerQueries = bits > 0;
    }
#endif
    for (unsigned i = 0; i < NXG_PROGRAM_COUNT; i++)
        if ((sPrograms[i] = Program(i)) == 0)
        {
            NxLog_Write(NX_LOG_ERROR, "gfx: program %s", kNxGfxProgramNames[i]);
            if (!Spared(i))
                return false;
        }
    sCopyProgram = NxGl_Program(kCopyVertex, kCopyFragment, kNoAttributes);
    if (sCopyProgram == 0)
        return false;
    sCopyRect = glGetUniformLocation(sCopyProgram, "uRect");
    glGenSamplers(NXG_SAMPLER_COUNT, sSamplers);
    for (unsigned i = 0; i < NXG_SAMPLER_COUNT; i++)
    {
        GLuint s = sSamplers[i];
        glSamplerParameteri(s, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(s, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glSamplerParameteri(s, GL_TEXTURE_MAG_FILTER, i == NXG_SAMPLE_NEAREST ? GL_NEAREST : GL_LINEAR);
        glSamplerParameteri(s, GL_TEXTURE_MIN_FILTER, i == NXG_SAMPLE_NEAREST   ? GL_NEAREST
                                                      : i == NXG_SAMPLE_MIPMAPS ? GL_LINEAR_MIPMAP_LINEAR
                                                                                : GL_LINEAR);
    }
    glSamplerParameterf(sSamplers[NXG_SAMPLE_MIPMAPS], 0x84FE, (float)sAnisotropy); /* GL_TEXTURE_MAX_ANISOTROPY */
    glGetError();
    glSamplerParameteri(sSamplers[NXG_SAMPLE_SHADOW], GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glSamplerParameteri(sSamplers[NXG_SAMPLE_SHADOW], GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glGetIntegerv(GL_UNIFORM_BUFFER_OFFSET_ALIGNMENT, &sUniformAlign);
    if (sUniformAlign < 16)
        sUniformAlign = 16;
    if (!StreamInit(&sVertices) || !StreamInit(&sBlocks))
        return false;
    glGenBuffers(1, &sQuad.name);
    BindArrayBuffer(sQuad.name);
    glBufferData(GL_ARRAY_BUFFER, sizeof(quad), quad, GL_STATIC_DRAW);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glGenQueries((NXG_FRAMES_LATE + 1) * NXG_MARKS, &sQueries[0][0]);
    snprintf(sDescription, sizeof(sDescription), "OpenGL %s, %s", (const char *)glGetString(GL_VERSION),
             (const char *)glGetString(GL_RENDERER));
    NxLog_Write(NX_LOG_VIDEO, "gfx: %d programs in %.0f ms; multisampling %s, copies as %s, streams %s",
                NXG_PROGRAM_COUNT, (NxPlatform_Micros() - start) / 1e3,
                sImplicitMsaa ? "resolved by the driver" : "in renderbuffers", sCopyDraws ? "quads" : "blits",
                sPersistent ? "mapped for good" : "written a pass");
    return true;
}

void NxGfx_Shutdown(void)
{
    for (unsigned i = 0; i < NXG_PROGRAM_COUNT; i++)
        glDeleteProgram(sPrograms[i]);
    glDeleteProgram(sCopyProgram);
    glDeleteSamplers(NXG_SAMPLER_COUNT, sSamplers);
    glDeleteBuffers(STREAM_SLOTS, sVertices.name);
    glDeleteBuffers(STREAM_SLOTS, sBlocks.name);
    glDeleteBuffers(1, &sQuad.name);
    for (unsigned i = 0; i < sVaoCount; i++)
        if (sVaos[i].vao)
            glDeleteVertexArrays(1, &sVaos[i].vao);
    glDeleteQueries((NXG_FRAMES_LATE + 1) * NXG_MARKS, &sQueries[0][0]);
    for (unsigned i = 0; i < FBO_CACHE; i++)
        if (sFbos[i].fbo)
            glDeleteFramebuffers(1, &sFbos[i].fbo);
    for (unsigned i = 0; i < STREAM_SLOTS; i++)
        if (sFences[i])
            glDeleteSync(sFences[i]);
    free(sVertices.shadow);
    free(sBlocks.shadow);
    free(sCmds);
}

void NxGfx_BeginFrame(int *width, int *height)
{
    unsigned slot = sFrame % STREAM_SLOTS;
    bool busy = false;

    FlushCommands(); /* what was drawn outside a frame */
#ifndef NX_GLES
    FragCountFrame();
#endif
    SDL_GL_GetDrawableSize(sWindow, width, height);
    sScreen.width = *width, sScreen.height = *height;
    /* The buffers of three frames ago: done with, unless the GPU is that
     * far behind (then they get new storage, the old left to it). */
    if (sFences[slot] != 0)
    {
        GLenum state = glClientWaitSync(sFences[slot], 0, 0);

        busy = state != GL_ALREADY_SIGNALED && state != GL_CONDITION_SATISFIED;
        glDeleteSync(sFences[slot]);
        sFences[slot] = 0;
    }
    StreamBegin(&sVertices, slot, busy);
    StreamBegin(&sBlocks, slot, busy);
    sTransientRing.name = sVertices.name[slot];
    sBlockAt = (size_t)-1;
    sUniformsDirty = sUniformSize > 0;
    sTargetValid = false;
    sMarksWritten[sFrame % (NXG_FRAMES_LATE + 1)] = 0;
}

void NxGfx_EndFrame(bool present, int interval)
{
    unsigned slot = sFrame % STREAM_SLOTS;

    FlushCommands();
    if (sFences[slot] != 0)
        glDeleteSync(sFences[slot]);
    sFences[slot] = glFenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
    if (present)
    {
        if (sSwapInterval != interval)
        {
            sSwapInterval = interval;
            SDL_GL_SetSwapInterval(interval);
        }
        SDL_GL_SwapWindow(sWindow);
    }
    else
        glFlush(); /* nothing else sends the frame (and its fence) off */
    sLastStats = sStats;
    memset(&sStats, 0, sizeof(sStats));
    sFrame++;
}

void NxGfx_Stats(NxGfxStats *stats)
{
    *stats = sLastStats;
}

/* GL timestamps are taken once earlier commands complete: gpusplit is
 * already so. */
bool NxGfx_Option(const char *key, int value)
{
    if (strcmp(key, "aniso") == 0 && value >= 1 && value <= 16)
        return sAnisotropy = value, true;
    if (strcmp(key, "copydraw") == 0)
        return sCopyDraws = value != 0, true;
    if (strcmp(key, "discardcheck") == 0)
        return sDiscardCheck = value != 0, true;
#ifndef NX_GLES
    if (strcmp(key, "fragcount") == 0)
        return sFragCount = value != 0, true;
#endif
    if (strcmp(key, "streammap") == 0)
        return sStreamMap = value != 0, true;
    if (strcmp(key, "persistent") == 0)
    {
        sWantPersistent = value != 0;
        sPersistent = sPersistent && sWantPersistent; /* (not turned on after NxGfx_Init) */
        return true;
    }
    if (strcmp(key, "discards") == 0)
        return sDiscards = value != 0, true;
#ifdef NX_GLES
    if (strcmp(key, "gputimes") == 0)
        return sWantTimes = value != 0, true;
#endif
    return strcmp(key, "gpusplit") == 0;
}

void NxGfx_Mark(unsigned mark)
{
    unsigned slot = sFrame % (NXG_FRAMES_LATE + 1);

    if (mark >= NXG_MARKS)
        return;
#ifdef NX_GLES
    if (!sTimerQueries)
        return;
    FlushCommands();
    glQueryCounterEXT(sQueries[slot][mark], GL_TIMESTAMP_EXT);
#else
    FlushCommands();
    glQueryCounter(sQueries[slot][mark], GL_TIMESTAMP);
#endif
    sMarksWritten[slot] |= 1u << mark;
}

bool NxGfx_MarkStamp(unsigned mark, uint64_t *micros)
{
    unsigned slot = (sFrame + 1) % (NXG_FRAMES_LATE + 1); /* the oldest frame kept */
    GLuint64 t = 0;

    if (sFrame < NXG_FRAMES_LATE || mark >= NXG_MARKS || !(sMarksWritten[slot] & (1u << mark)))
        return false;
#ifdef NX_GLES
    {
        /* Never waited for on a phone: skipped when not there yet. */
        GLuint available = 0;

        glGetQueryObjectuiv(sQueries[slot][mark], GL_QUERY_RESULT_AVAILABLE, &available);
        if (!available)
            return false;
        glGetQueryObjectui64vEXT(sQueries[slot][mark], GL_QUERY_RESULT, &t);
    }
#else
    glGetQueryObjectui64v(sQueries[slot][mark], GL_QUERY_RESULT, &t);
#endif
    *micros = NX_GPU_MICROS(t);
    return true;
}

unsigned NxGfx_Frame(void)
{
    return sFrame;
}

const char *NxGfx_Describe(void)
{
    return sDescription;
}
