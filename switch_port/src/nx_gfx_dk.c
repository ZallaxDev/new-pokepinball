/*
 * nx_gfx.h on deko3d: the Switch build.
 *
 * Frames in flight: FRAMES_IN_FLIGHT slots, each with its own command
 * buffer (command memory chunks added on demand), transient memory blocks
 * and a fence. The CPU waits only for the fence of the slot it is about to
 * reuse, right after submitting a frame. Everything recorded between two
 * EndFrame calls goes into one command list, so uploads, copies, blits and
 * draws run in the order they were asked for.
 *
 * Memory: textures get one memblock each (images may need big-page
 * alignment; there are few of them); static buffers are sub-allocated from
 * pooled memblocks (large ones get their own); transient data (vertices,
 * instances, upload staging) comes from per-slot ring blocks, grown with
 * extra blocks when a frame needs more. Uniform blocks are pushed into one
 * GPU uniform buffer with dkCmdBufPushConstants (in-band, versioned by the
 * GPU: no per-frame copy needed). Frees are deferred until the GPU has
 * finished every frame that may have used the object.
 *
 * Ordering rules (see GpuBarrier/BeforeTransfer/Before3D):
 *   - render target change after drawing: fragment barrier + texture cache
 *     invalidate (what was drawn is sampled next);
 *   - copy engine (uploads, readback) or 2D engine (blits, resolve, mips)
 *     after 3D work: wait for idle first (the texture may still be read by
 *     earlier draws, of this frame or the previous one, or be a target);
 *   - 3D work after a 2D transfer: wait for idle + texture cache invalidate;
 *     after a copy-engine transfer: full barrier + invalidate.
 *
 * Coordinates: the device is created with DkDeviceFlags_OriginLowerLeft and
 * DkDeviceFlags_DepthMinusOneToOne, the GL conventions. Images are then
 * stored "upside down" (memory row 0 is the bottom row, gl_FragCoord.y counts
 * from it, the swapchain is flipped by the compositor), which is exactly the
 * GL texture convention: the first uploaded row is row 0 and image copies
 * and blits work in the same row numbers as glTexSubImage2D, glReadPixels
 * and glBlitFramebuffer.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <switch.h>
#include <deko3d.h>

#include "nx_gfx.h"
#include "nx_platform.h"

#define FRAMES_IN_FLIGHT 3
#define SWAPCHAIN_IMAGES 3
#define CMD_CHUNK (1u << 20)
#define MAX_CMD_CHUNKS 32
#define TRANSIENT_BLOCK (8u << 20)
#define MAX_TRANSIENT_BLOCKS 16
#define UNIFORM_SIZE 4096 /* the largest block a program may have (multiple of 256) */
#define MAX_IMAGES 1024   /* image descriptors (slot 0: a 1x1 dummy for unbound units) */
#define MAX_TEXTURE_SLOTS 16
#define POOL_SIZE (4u << 20)
#define POOL_RANGES 256
#define MAX_POOLS 32
#define BUFFER_ALIGN 256
/* Diagnostics (NxGfx_Option). Tiled caching (the binner) for the whole
 * frame: on by default; 0 turns it off if hardware shows artefacts. */
static bool sSyncMarks, sCompress = true, sTiledCache = true;
static int sAnisotropy = 8;

_Static_assert(FRAMES_IN_FLIGHT <= NXG_FRAMES_LATE, "timestamps must be complete when read back");

static inline uint32_t AlignU(uint32_t v, uint32_t a)
{
    return (v + a - 1) & ~(a - 1);
}

/* ── Types ──────────────────────────────────────────────────────────────── */

typedef struct Pool Pool;

struct NxGfxBuffer
{
    DkGpuAddr addr;
    uint32_t size;
    uint8_t *cpu;
    Pool *pool;      /* sub-allocated from a pool at offset */
    uint32_t offset;
    DkMemBlock own;  /* or a memblock of its own */
};

struct NxGfxTexture
{
    DkImage image;
    DkMemBlock memory;
    int width, height, levels, samples;
    NxGfxFormat format;
    NxGfxSampler sampler;
    int descriptor; /* image descriptor index, -1 when multisampled */
};

typedef struct
{
    uint32_t offset, size;
} Range;

struct Pool
{
    DkMemBlock block;
    uint8_t *cpu;
    DkGpuAddr addr;
    Range free_[POOL_RANGES];
    unsigned freeCount;
};

typedef struct
{
    DkMemBlock memory;
    NxGfxBuffer buffer; /* what NxGfx_Transient's NxGfxData point at */
    uint32_t used;
} TransientBlock;

typedef struct
{
    DkCmdBuf cmdbuf;
    DkMemBlock cmdMemory[MAX_CMD_CHUNKS];
    uint32_t cmdSize[MAX_CMD_CHUNKS];
    unsigned cmdCount, cmdUsed;
    DkFence fence;
    bool fenceValid;
    TransientBlock transient[MAX_TRANSIENT_BLOCKS];
    unsigned transientCount, transientCurrent;
} Slot;

enum
{
    DEFER_TEXTURE,
    DEFER_BUFFER,
    DEFER_MEMBLOCK,
};

typedef struct
{
    int kind;
    unsigned frame; /* free once this frame has completed */
    DkMemBlock memory;
    int descriptor;
    Pool *pool;
    uint32_t offset, size;
} Deferred;

typedef struct
{
    DkImageFormat dk;
    int bytes;
} Format;

static const Format kFormats[] = {
    [NXG_RGBA8] = {DkImageFormat_RGBA8_Unorm, 4},    [NXG_R8] = {DkImageFormat_R8_Unorm, 1},
    [NXG_RG8] = {DkImageFormat_RG8_Unorm, 2},        [NXG_RGBA16F] = {DkImageFormat_RGBA16_Float, 8},
    [NXG_RG11B10F] = {DkImageFormat_RG11B10_Float, 4},
    [NXG_R16F] = {DkImageFormat_R16_Float, 2},       [NXG_R8UI] = {DkImageFormat_R8_Uint, 1},
    [NXG_DEPTH24] = {DkImageFormat_Z24S8, 4},
};

/* Pending transfer work the 3D engine must wait for. */
enum
{
    PENDING_COPY = 1, /* copy engine */
    PENDING_2D = 2,   /* 2D engine */
};

/* ── State ──────────────────────────────────────────────────────────────── */

static DkDevice sDevice;
static DkQueue sQueue;
static Slot sSlots[FRAMES_IN_FLIGHT];
static Slot *sSlot;
static DkCmdBuf sCmd;
static unsigned sFrame;
static long long sCompleted = -1; /* the latest frame the GPU is known to have finished */

static DkMemBlock sCodeMemory;
static DkShader sShaders[NXG_PROGRAM_COUNT][2];
static NxGfxProgram sProgram;
static bool sProgramValid;

static DkMemBlock sDescriptorMemory; /* image descriptors, then sampler descriptors */
static DkImageDescriptor *sImageDescriptors;
static DkGpuAddr sImageDescriptorAddr, sSamplerDescriptorAddr;
static int sFreeDescriptors[MAX_IMAGES];
static unsigned sFreeDescriptorCount;

static DkMemBlock sUniformMemory;
static DkGpuAddr sUniformAddr;
static uint8_t sUniforms[UNIFORM_SIZE];
static uint32_t sUniformSize, sPushedSize;
static bool sUniformsPending, sPushedValid;
static uint8_t sPushed[UNIFORM_SIZE];

static DkMemBlock sReportMemory; /* timestamps: [NXG_FRAMES_LATE + 1][NXG_MARKS] 16-byte reports */
static DkGpuAddr sReportAddr;
static const volatile uint64_t *sReports;
static uint32_t sMarksWritten[NXG_FRAMES_LATE + 1];

static Pool *sPools[MAX_POOLS];
static unsigned sPoolCount;
static Deferred *sDeferred;
static size_t sDeferredCount, sDeferredCapacity;

static NxGfxBuffer *sQuadBuffer;
static NxGfxTexture *sDummy;

/* Swapchain */
static DkMemBlock sScreenMemory;
static DkImage sScreenImages[SWAPCHAIN_IMAGES];
static DkSwapchain sSwapchain;
static int sScreenWidth, sScreenHeight;
static int sScreenSlot = -1; /* acquired image this frame */
static int sSwapInterval = -1;

/* Pipeline state as asked and as bound */
static NxGfxState sState = {NXG_BLEND_NONE, NXG_DEPTH_OFF, NXG_CULL_NONE, 15, 0, 0};
static struct
{
    bool valid;
    uint8_t cull;
    bool bias;
    float depthBias, depthSlope;
    uint8_t blend, colourMask, depth;
} sBound;
static NxGfxTexture *sBoundTextures[MAX_TEXTURE_SLOTS];
static DkResHandle sBoundHandles[MAX_TEXTURE_SLOTS];
static uint32_t sBoundHandleValid;

/* Vertex input as bound */
static NxGfxLayout sLayout;
static bool sLayoutValid;
static DkGpuAddr sVertexAddr[2];
static uint32_t sVertexSize[2];
static bool sVertexValid;
static DkGpuAddr sIndexAddr;
static bool sIndexValid;

/* Target */
static NxGfxTexture *sColour, *sDepth;
static bool sScreenTarget, sTargetValid;
static int sTargetWidth, sTargetHeight;
static DkMsMode sMsMode = DkMsMode_1x;

/* Ordering */
static bool sDrawnSinceFragmentBarrier, sDrawnSinceIdle;
static unsigned sPending;

static char sDescription[128];

/* ── Memory ─────────────────────────────────────────────────────────────── */

static DkMemBlock MemBlock(uint32_t size, uint32_t flags)
{
    DkMemBlockMaker maker;
    DkMemBlock block;

    dkMemBlockMakerDefaults(&maker, sDevice, AlignU(size ? size : 1, DK_MEMBLOCK_ALIGNMENT));
    maker.flags = flags;
    block = dkMemBlockCreate(&maker);
    if (block == NULL)
        NxLog_Write(NX_LOG_ERROR, "gfx: memblock of %u bytes (flags %x) failed", (unsigned)size, (unsigned)flags);
    return block;
}

static void Defer(Deferred d)
{
    if (sDeferredCount == sDeferredCapacity)
    {
        size_t capacity = sDeferredCapacity ? sDeferredCapacity * 2 : 64;
        Deferred *grown = realloc(sDeferred, capacity * sizeof(*grown));
        if (grown == NULL)
            NxPlatform_Fatal("gfx: out of memory (deferred frees)");
        sDeferred = grown, sDeferredCapacity = capacity;
    }
    d.frame = sFrame;
    sDeferred[sDeferredCount++] = d;
}

static void PoolFree(Pool *pool, uint32_t offset, uint32_t size);

static void ReleaseDeferred(const Deferred *d)
{
    switch (d->kind)
    {
    case DEFER_TEXTURE:
        if (d->descriptor > 0)
            sFreeDescriptors[sFreeDescriptorCount++] = d->descriptor;
        /* fallthrough */
    case DEFER_MEMBLOCK:
        if (d->memory != NULL)
            dkMemBlockDestroy(d->memory);
        break;
    case DEFER_BUFFER:
        if (d->pool != NULL)
            PoolFree(d->pool, d->offset, d->size);
        else if (d->memory != NULL)
            dkMemBlockDestroy(d->memory);
        break;
    }
}

/* Frees what the GPU can no longer be using. */
static void CollectDeferred(void)
{
    size_t kept = 0;

    for (size_t i = 0; i < sDeferredCount; i++)
    {
        if ((long long)sDeferred[i].frame <= sCompleted)
            ReleaseDeferred(&sDeferred[i]);
        else
            sDeferred[kept++] = sDeferred[i];
    }
    sDeferredCount = kept;
}

static Pool *PoolCreate(void)
{
    Pool *pool;

    if (sPoolCount == MAX_POOLS)
        return NULL;
    pool = calloc(1, sizeof(*pool));
    if (pool == NULL)
        return NULL;
    pool->block = MemBlock(POOL_SIZE, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
    if (pool->block == NULL)
    {
        free(pool);
        return NULL;
    }
    pool->cpu = dkMemBlockGetCpuAddr(pool->block);
    pool->addr = dkMemBlockGetGpuAddr(pool->block);
    pool->free_[0] = (Range){0, POOL_SIZE};
    pool->freeCount = 1;
    sPools[sPoolCount++] = pool;
    return pool;
}

static bool PoolAlloc(Pool *pool, uint32_t size, uint32_t *offset)
{
    for (unsigned i = 0; i < pool->freeCount; i++)
    {
        Range *r = &pool->free_[i];
        if (r->size < size)
            continue;
        *offset = r->offset;
        r->offset += size, r->size -= size;
        if (r->size == 0)
        {
            memmove(r, r + 1, (pool->freeCount - i - 1) * sizeof(*r));
            pool->freeCount--;
        }
        return true;
    }
    return false;
}

static void PoolFree(Pool *pool, uint32_t offset, uint32_t size)
{
    unsigned i = 0;

    while (i < pool->freeCount && pool->free_[i].offset < offset)
        i++;
    /* Merge with the range before and/or after. */
    bool before = i > 0 && pool->free_[i - 1].offset + pool->free_[i - 1].size == offset;
    bool after = i < pool->freeCount && offset + size == pool->free_[i].offset;
    if (before && after)
    {
        pool->free_[i - 1].size += size + pool->free_[i].size;
        memmove(&pool->free_[i], &pool->free_[i + 1], (pool->freeCount - i - 1) * sizeof(Range));
        pool->freeCount--;
    }
    else if (before)
        pool->free_[i - 1].size += size;
    else if (after)
        pool->free_[i].offset = offset, pool->free_[i].size += size;
    else if (pool->freeCount < POOL_RANGES)
    {
        memmove(&pool->free_[i + 1], &pool->free_[i], (pool->freeCount - i) * sizeof(Range));
        pool->free_[i] = (Range){offset, size};
        pool->freeCount++;
    }
    else
        NxLog_Write(NX_LOG_ERROR, "gfx: buffer pool fragmented, %u bytes lost", (unsigned)size);
}

/* ── Command buffers and frames ─────────────────────────────────────────── */

/* deko3d's out-of-memory callback: the slot's next command memory chunk. */
static void AddCommandMemory(void *userData, DkCmdBuf cmdbuf, size_t minReqSize)
{
    Slot *slot = userData;

    while (slot->cmdUsed < slot->cmdCount && slot->cmdSize[slot->cmdUsed] < minReqSize)
        slot->cmdUsed++;
    if (slot->cmdUsed == slot->cmdCount)
    {
        uint32_t size = AlignU((uint32_t)minReqSize > CMD_CHUNK ? (uint32_t)minReqSize : CMD_CHUNK,
                               DK_MEMBLOCK_ALIGNMENT);
        if (slot->cmdCount == MAX_CMD_CHUNKS)
            NxPlatform_Fatal("gfx: out of command memory chunks");
        slot->cmdMemory[slot->cmdCount] = MemBlock(size, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
        if (slot->cmdMemory[slot->cmdCount] == NULL)
            NxPlatform_Fatal("gfx: out of memory (commands)");
        slot->cmdSize[slot->cmdCount++] = size;
    }
    dkCmdBufAddMemory(cmdbuf, slot->cmdMemory[slot->cmdUsed], 0, slot->cmdSize[slot->cmdUsed]);
    slot->cmdUsed++;
}

/* The state every command list starts with (the queue keeps 3D state
 * between lists; this only makes each list stand on its own). */
static void RecordListStart(void)
{
    dkCmdBufBindImageDescriptorSet(sCmd, sImageDescriptorAddr, MAX_IMAGES);
    dkCmdBufBindSamplerDescriptorSet(sCmd, sSamplerDescriptorAddr, NXG_SAMPLER_COUNT);
    dkCmdBufBindUniformBuffer(sCmd, DkStage_Vertex, 0, sUniformAddr, UNIFORM_SIZE);
    dkCmdBufBindUniformBuffer(sCmd, DkStage_Fragment, 0, sUniformAddr, UNIFORM_SIZE);
    if (sTiledCache)
        dkCmdBufTiledCacheOp(sCmd, DkTiledCacheOp_Enable);
}

/* The slot for frame sFrame: wait for the GPU to be done with it, then
 * recycle its memory. */
static void BeginSlot(void)
{
    Slot *slot = &sSlots[sFrame % FRAMES_IN_FLIGHT];

    if (slot->fenceValid)
    {
        dkFenceWait(&slot->fence, -1);
        slot->fenceValid = false;
        if ((long long)sFrame - FRAMES_IN_FLIGHT > sCompleted)
            sCompleted = (long long)sFrame - FRAMES_IN_FLIGHT;
    }
    CollectDeferred();
    sSlot = slot;
    sCmd = slot->cmdbuf;
    dkCmdBufClear(sCmd);
    slot->cmdUsed = 0;
    AddCommandMemory(slot, sCmd, 0);
    /* Transient blocks: those of the usual size are kept for the slot's next
     * frames; oversized ones (a large upload at load) are dropped. */
    unsigned kept = 0;
    for (unsigned i = 0; i < slot->transientCount; i++)
    {
        if (slot->transient[i].buffer.size > TRANSIENT_BLOCK)
        {
            dkMemBlockDestroy(slot->transient[i].memory);
            continue;
        }
        slot->transient[kept] = slot->transient[i];
        slot->transient[kept++].used = 0;
    }
    slot->transientCount = kept;
    slot->transientCurrent = 0;
    RecordListStart();
}

/* Submits what was recorded so far and waits for the GPU to go idle
 * (ReadPixels, shutdown, swapchain changes). */
static void SubmitAndWait(void)
{
    DkCmdList list = dkCmdBufFinishList(sCmd);

    if (list)
        dkQueueSubmitCommands(sQueue, list);
    dkQueueWaitIdle(sQueue);
    if ((long long)sFrame - 1 > sCompleted)
        sCompleted = (long long)sFrame - 1;
    sDrawnSinceFragmentBarrier = sDrawnSinceIdle = false;
    /* Idle, but the texture caches may still hold what was there before:
     * the next draw invalidates them (Before3D). */
    sPending = PENDING_2D;
    CollectDeferred();
}

/* ── Ordering ───────────────────────────────────────────────────────────── */

static void GpuBarrier(DkBarrier mode, uint32_t invalidate)
{
    dkCmdBufBarrier(sCmd, mode, invalidate);
    if (mode >= DkBarrier_Fragments)
        sDrawnSinceFragmentBarrier = false;
    if (mode >= DkBarrier_Primitives)
    {
        sDrawnSinceIdle = false;
        sPending &= ~PENDING_2D;
    }
    if (mode == DkBarrier_Full)
        sPending = 0;
}

/* Before a copy-engine (PENDING_COPY) or 2D-engine (PENDING_2D) transfer. */
static void BeforeTransfer(unsigned kind)
{
    if (kind == PENDING_2D && (sPending & PENDING_COPY))
        GpuBarrier(DkBarrier_Full, 0);
    else if (sDrawnSinceIdle || (sPending & PENDING_2D))
    {
        if (sTiledCache && sDrawnSinceIdle)
            dkCmdBufTiledCacheOp(sCmd, DkTiledCacheOp_Flush);
        GpuBarrier(DkBarrier_Primitives, 0);
    }
}

static void AfterTransfer(unsigned kind)
{
    sPending |= kind;
}

/* Before a draw or clear. */
static void Before3D(void)
{
    if (sPending & PENDING_COPY)
        GpuBarrier(DkBarrier_Full, DkInvalidateFlags_Image);
    else if (sPending)
        GpuBarrier(DkBarrier_Primitives, DkInvalidateFlags_Image);
}

static void Drawn(void)
{
    sDrawnSinceFragmentBarrier = sDrawnSinceIdle = true;
}

/* ── Textures ───────────────────────────────────────────────────────────── */

static int MipCount(int width, int height)
{
    int n = 1;

    while (width > 1 || height > 1)
        width = width > 1 ? width / 2 : 1, height = height > 1 ? height / 2 : 1, n++;
    return n;
}

static int LevelSize(int size, int level)
{
    size >>= level;
    return size > 0 ? size : 1;
}

NxGfxTexture *NxGfx_CreateTexture(int width, int height, NxGfxFormat format, int levels, int samples,
                                  NxGfxSampler sampler, unsigned flags)
{
    NxGfxTexture *t = calloc(1, sizeof(*t));
    DkImageLayoutMaker maker;
    DkImageLayout layout;

    if (t == NULL)
        return NULL;
    t->width = width, t->height = height, t->format = format, t->sampler = sampler;
    t->samples = samples > 1 ? samples : 0;
    t->levels = t->samples ? 1 : levels <= 0 ? MipCount(width, height) : levels;
    t->descriptor = -1;

    dkImageLayoutMakerDefaults(&maker, sDevice);
    maker.type = t->samples ? DkImageType_2DMS : DkImageType_2D;
    maker.flags = DkImageFlags_Usage2DEngine; /* mipmaps, resolves, blits to the screen */
    if ((flags & NXG_TEX_RENDER) || format == NXG_DEPTH24)
        maker.flags |= DkImageFlags_UsageRender;
    if ((flags & NXG_TEX_COMPRESSED) && sCompress)
        maker.flags |= DkImageFlags_HwCompression;
    maker.format = kFormats[format].dk;
    maker.msMode = t->samples == 0 ? DkMsMode_1x : t->samples <= 2 ? DkMsMode_2x : t->samples <= 4 ? DkMsMode_4x
                                                                                                  : DkMsMode_8x;
    maker.dimensions[0] = (uint32_t)width;
    maker.dimensions[1] = (uint32_t)height;
    maker.mipLevels = (uint32_t)t->levels;
    dkImageLayoutInitialize(&layout, &maker);

    t->memory = MemBlock((uint32_t)dkImageLayoutGetSize(&layout), DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image);
    if (t->memory == NULL)
    {
        free(t);
        return NULL;
    }
    dkImageInitialize(&t->image, &layout, t->memory, 0);

    if (!t->samples)
    {
        DkImageView view;

        if (sFreeDescriptorCount == 0)
        {
            NxLog_Write(NX_LOG_ERROR, "gfx: out of image descriptors");
            dkMemBlockDestroy(t->memory);
            free(t);
            return NULL;
        }
        t->descriptor = sFreeDescriptors[--sFreeDescriptorCount];
        dkImageViewDefaults(&view, &t->image);
        /* Written by the CPU: the GPU's descriptor caches are invalidated at
         * every queue flush, before the frame that uses it runs, and a slot
         * is reused only once the frames that saw its last texture are done. */
        dkImageDescriptorInitialize(&sImageDescriptors[t->descriptor], &view, false, false);
    }
    return t;
}

void NxGfx_DestroyTexture(NxGfxTexture **texture)
{
    NxGfxTexture *t = *texture;

    if (t == NULL)
        return;
    /* Forget it in the bound state (a new texture may get the same address). */
    if (sColour == t || sDepth == t)
        sTargetValid = false;
    for (unsigned i = 0; i < MAX_TEXTURE_SLOTS; i++)
        if (sBoundTextures[i] == t)
            sBoundTextures[i] = NULL, sBoundHandleValid &= ~(1u << i);
    Defer((Deferred){.kind = DEFER_TEXTURE, .memory = t->memory, .descriptor = t->descriptor});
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

static void *TransientAlloc(size_t size, uint32_t align, NxGfxData *where);

void NxGfx_Upload(NxGfxTexture *texture, int level, int x, int y, int width, int height, const void *pixels,
                  int rowBytes)
{
    int bytes = kFormats[texture->format].bytes;
    size_t row = (size_t)width * bytes, stride = rowBytes ? (size_t)rowBytes : row;
    NxGfxData staging;
    uint8_t *dst;
    DkImageView view;
    DkCopyBuf src;
    DkImageRect rect;

    if (width <= 0 || height <= 0 || texture->samples || level >= texture->levels)
        return;
    dst = TransientAlloc(row * height, BUFFER_ALIGN, &staging);
    for (int i = 0; i < height; i++)
        memcpy(dst + i * row, (const uint8_t *)pixels + i * stride, row);

    BeforeTransfer(PENDING_COPY);
    dkImageViewDefaults(&view, &texture->image);
    view.mipLevelOffset = (uint8_t)level;
    src.addr = staging.buffer->addr + staging.offset;
    src.rowLength = 0; /* tightly packed */
    src.imageHeight = 0;
    rect = (DkImageRect){(uint32_t)x, (uint32_t)y, 0, (uint32_t)width, (uint32_t)height, 1};
    dkCmdBufCopyBufferToImage(sCmd, &src, &view, &rect, 0);
    AfterTransfer(PENDING_COPY);
}

void NxGfx_GenerateMipmaps(NxGfxTexture *texture)
{
    NxGfx_GenerateMipmapsPart(texture, 0, 0, texture->width, texture->height);
}

void NxGfx_GenerateMipmapsPart(NxGfxTexture *texture, int x, int y, int width, int height)
{
    DkImageRect src = {(uint32_t)x, (uint32_t)y, 0, (uint32_t)width, (uint32_t)height, 1};

    if (width <= 0 || height <= 0)
        return;
    for (int l = 1; l < texture->levels; l++)
    {
        DkImageView from, to;
        DkImageRect dst = {src.x / 2, src.y / 2, 0, (uint32_t)LevelSize((int)src.width, 1),
                           (uint32_t)LevelSize((int)src.height, 1), 1};

        BeforeTransfer(PENDING_2D); /* also orders each level after the one it is made from */
        dkImageViewDefaults(&from, &texture->image);
        dkImageViewDefaults(&to, &texture->image);
        from.mipLevelOffset = (uint8_t)(l - 1);
        to.mipLevelOffset = (uint8_t)l;
        dkCmdBufBlitImage(sCmd, &from, &src, &to, &dst, DkBlitFlag_FilterLinear, 0);
        AfterTransfer(PENDING_2D);
        src = dst;
    }
}

static bool AcquireScreen(void);

void NxGfx_ReadPixels(NxGfxTexture *texture, int x, int y, int width, int height, uint32_t *out)
{
    const DkImage *image;
    DkImageView view;
    DkImageRect rect;
    DkCopyBuf dst;
    DkMemBlock readback;
    uint32_t size = (uint32_t)width * (uint32_t)height * 4;

    if (width <= 0 || height <= 0)
        return;
    if (texture == NULL)
    {
        if (!AcquireScreen())
        {
            memset(out, 0, size);
            return;
        }
        image = &sScreenImages[sScreenSlot];
    }
    else if (texture->format != NXG_RGBA8 || texture->samples)
    {
        NxLog_Write(NX_LOG_ERROR, "gfx: ReadPixels needs a plain RGBA8 texture");
        memset(out, 0, size);
        return;
    }
    else
        image = &texture->image;
    readback = MemBlock(size, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
    if (readback == NULL)
    {
        memset(out, 0, size);
        return;
    }
    BeforeTransfer(PENDING_COPY);
    dkImageViewDefaults(&view, image);
    rect = (DkImageRect){(uint32_t)x, (uint32_t)y, 0, (uint32_t)width, (uint32_t)height, 1};
    dst.addr = dkMemBlockGetGpuAddr(readback);
    dst.rowLength = 0;
    dst.imageHeight = 0;
    dkCmdBufCopyImageToBuffer(sCmd, &view, &rect, &dst, 0);
    SubmitAndWait(); /* waits with a cache flush: the rows are in memory */
    memcpy(out, dkMemBlockGetCpuAddr(readback), size);
    dkMemBlockDestroy(readback);
}

/* ── Buffers ────────────────────────────────────────────────────────────── */

NxGfxBuffer *NxGfx_CreateBuffer(const void *data, size_t size)
{
    NxGfxBuffer *b = calloc(1, sizeof(*b));
    uint32_t bytes = AlignU(size ? (uint32_t)size : 4, BUFFER_ALIGN);

    if (b == NULL)
        return NULL;
    b->size = (uint32_t)size;
    if (bytes <= POOL_SIZE / 4)
    {
        for (unsigned i = 0; i < sPoolCount && b->pool == NULL; i++)
            if (PoolAlloc(sPools[i], bytes, &b->offset))
                b->pool = sPools[i];
        if (b->pool == NULL)
        {
            Pool *pool = PoolCreate();
            if (pool != NULL && PoolAlloc(pool, bytes, &b->offset))
                b->pool = pool;
        }
    }
    if (b->pool != NULL)
    {
        b->addr = b->pool->addr + b->offset;
        b->cpu = b->pool->cpu + b->offset;
    }
    else
    {
        b->own = MemBlock(bytes, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
        if (b->own == NULL)
        {
            free(b);
            return NULL;
        }
        b->addr = dkMemBlockGetGpuAddr(b->own);
        b->cpu = dkMemBlockGetCpuAddr(b->own);
    }
    /* Uncached CPU writes; the GPU's L2 is invalidated at every queue flush. */
    if (data != NULL && size > 0)
        memcpy(b->cpu, data, size);
    return b;
}

void NxGfx_DestroyBuffer(NxGfxBuffer **buffer)
{
    NxGfxBuffer *b = *buffer;

    if (b == NULL)
        return;
    sVertexValid = false; /* a new buffer may reuse the memory: rebind */
    sIndexValid = false;
    Defer((Deferred){.kind = DEFER_BUFFER,
                     .memory = b->own,
                     .pool = b->pool,
                     .offset = b->offset,
                     .size = AlignU(b->size ? b->size : 4, BUFFER_ALIGN)});
    free(b);
    *buffer = NULL;
}

static void *TransientAlloc(size_t size, uint32_t align, NxGfxData *where)
{
    Slot *s = sSlot;
    TransientBlock *block;
    uint32_t at;

    for (;;)
    {
        if (s->transientCurrent == s->transientCount)
        {
            /* A new block, kept for the slot's later frames. */
            uint32_t bytes = AlignU(size > TRANSIENT_BLOCK ? (uint32_t)size : TRANSIENT_BLOCK, DK_MEMBLOCK_ALIGNMENT);
            if (s->transientCount == MAX_TRANSIENT_BLOCKS)
                NxPlatform_Fatal("gfx: out of transient memory");
            block = &s->transient[s->transientCount];
            block->memory = MemBlock(bytes, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
            if (block->memory == NULL)
                NxPlatform_Fatal("gfx: out of memory (transient)");
            block->buffer.addr = dkMemBlockGetGpuAddr(block->memory);
            block->buffer.cpu = dkMemBlockGetCpuAddr(block->memory);
            block->buffer.size = bytes;
            block->used = 0;
            if (s->transientCount > 0 && bytes == TRANSIENT_BLOCK)
                NxLog_Write(NX_LOG_VIDEO, "gfx: transient memory grown to %u blocks", s->transientCount + 1);
            s->transientCount++;
        }
        block = &s->transient[s->transientCurrent];
        at = AlignU(block->used, align);
        if ((size_t)at + size <= block->buffer.size)
            break;
        s->transientCurrent++;
    }
    block->used = at + (uint32_t)size;
    where->buffer = &block->buffer;
    where->offset = at;
    return block->buffer.cpu + at;
}

NxGfxData NxGfx_Transient(const void *data, size_t size, void **write)
{
    NxGfxData d;
    void *p = TransientAlloc(size, 16, &d);

    if (data != NULL)
        memcpy(p, data, size);
    if (write != NULL)
        *write = p;
    return d;
}

/* ── Programs and state ─────────────────────────────────────────────────── */

void NxGfx_SetProgram(NxGfxProgram program)
{
    if (sProgramValid && program == sProgram)
        return;
    const DkShader *stages[] = {&sShaders[program][0], &sShaders[program][1]};
    dkCmdBufBindShaders(sCmd, DkStageFlag_GraphicsMask, stages, 2);
    sProgram = program;
    sProgramValid = true;
}

void NxGfx_SetState(const NxGfxState *state)
{
    sState = *state;
}

/* Binds what of the asked state differs from the bound one. */
static void FlushState(void)
{
    const NxGfxState *s = &sState;
    bool bias = s->depthBias != 0 || s->depthSlope != 0;
    /* GL (Mesa) ignores the depth test without a depth buffer: so here. */
    uint8_t depth = sDepth != NULL && !sScreenTarget ? s->depth : NXG_DEPTH_OFF;

    if (!sBound.valid || sBound.cull != s->cull || sBound.bias != bias)
    {
        DkRasterizerState r;
        dkRasterizerStateDefaults(&r);
        r.cullMode = s->cull == NXG_CULL_BACK ? DkFace_Back : s->cull == NXG_CULL_FRONT ? DkFace_Front : DkFace_None;
        r.frontFace = DkFrontFace_CCW;
        r.depthBiasEnableMask = bias ? DkPolygonFlag_Fill : 0;
        dkCmdBufBindRasterizerState(sCmd, &r);
        sBound.cull = s->cull, sBound.bias = bias;
    }
    if (bias && (!sBound.valid || sBound.depthBias != s->depthBias || sBound.depthSlope != s->depthSlope))
    {
        /* As glPolygonOffset(factor = slope, units = bias); deko3d scales
         * the units as nouveau does. */
        dkCmdBufSetDepthBias(sCmd, s->depthBias, 0.0f, s->depthSlope);
        sBound.depthBias = s->depthBias, sBound.depthSlope = s->depthSlope;
    }
    if (!sBound.valid || sBound.blend != s->blend)
    {
        DkColorState c;
        DkBlendState b;

        dkColorStateDefaults(&c);
        dkColorStateSetBlendEnable(&c, 0, s->blend != NXG_BLEND_NONE);
        dkCmdBufBindColorState(sCmd, &c);
        /* Note: deko3d 0.5 programs the alpha destination factor from the
         * colour one (dstColorBlendFactor); every mode here has them equal. */
        dkBlendStateDefaults(&b);
        dkBlendStateSetOps(&b, DkBlendOp_Add, DkBlendOp_Add);
        switch (s->blend)
        {
        case NXG_BLEND_NONE:
            break;
        case NXG_BLEND_ALPHA:
            dkBlendStateSetFactors(&b, DkBlendFactor_SrcAlpha, DkBlendFactor_InvSrcAlpha, DkBlendFactor_One,
                                   DkBlendFactor_InvSrcAlpha);
            break;
        case NXG_BLEND_ADD:
            dkBlendStateSetFactors(&b, DkBlendFactor_One, DkBlendFactor_One, DkBlendFactor_One, DkBlendFactor_One);
            break;
        case NXG_BLEND_PREMUL:
            dkBlendStateSetFactors(&b, DkBlendFactor_One, DkBlendFactor_InvSrcAlpha, DkBlendFactor_One,
                                   DkBlendFactor_InvSrcAlpha);
            break;
        case NXG_BLEND_ADD_ALPHA:
            dkBlendStateSetFactors(&b, DkBlendFactor_SrcAlpha, DkBlendFactor_One, DkBlendFactor_SrcAlpha,
                                   DkBlendFactor_One);
            break;
        case NXG_BLEND_UNDER:
            dkBlendStateSetFactors(&b, DkBlendFactor_InvDstAlpha, DkBlendFactor_One, DkBlendFactor_InvDstAlpha,
                                   DkBlendFactor_One);
            break;
        }
        if (s->blend != NXG_BLEND_NONE)
            dkCmdBufBindBlendState(sCmd, 0, &b);
        sBound.blend = s->blend;
    }
    if (!sBound.valid || sBound.colourMask != s->colourMask)
    {
        DkColorWriteState w;
        dkColorWriteStateDefaults(&w);
        dkColorWriteStateSetMask(&w, 0, s->colourMask & 15);
        dkCmdBufBindColorWriteState(sCmd, &w);
        sBound.colourMask = s->colourMask;
    }
    if (!sBound.valid || sBound.depth != depth)
    {
        DkDepthStencilState d;
        dkDepthStencilStateDefaults(&d);
        d.depthTestEnable = depth != NXG_DEPTH_OFF;
        d.depthWriteEnable = depth != NXG_DEPTH_OFF && depth != NXG_DEPTH_TEST_ONLY;
        d.depthCompareOp = depth == NXG_DEPTH_LESS     ? DkCompareOp_Less
                           : depth == NXG_DEPTH_ALWAYS ? DkCompareOp_Always
                                                       : DkCompareOp_Lequal;
        dkCmdBufBindDepthStencilState(sCmd, &d);
        sBound.depth = depth;
    }
    sBound.valid = true;
}

void NxGfx_SetUniforms(const void *data, size_t size)
{
    if (size > sizeof(sUniforms))
        size = sizeof(sUniforms);
    memcpy(sUniforms, data, size);
    sUniformSize = AlignU((uint32_t)size, 4);
    if (sUniformSize > size)
        memset(sUniforms + size, 0, sUniformSize - size);
    sUniformsPending = true;
}

/* Pushes the block into the uniform buffer, in the command stream, when it
 * differs from the one pushed last. */
static void FlushUniforms(void)
{
    if (!sUniformsPending)
        return;
    sUniformsPending = false;
    if (sUniformSize == 0)
        return;
    if (sPushedValid && sPushedSize == sUniformSize && memcmp(sPushed, sUniforms, sUniformSize) == 0)
        return;
    dkCmdBufPushConstants(sCmd, sUniformAddr, UNIFORM_SIZE, 0, sUniformSize, sUniforms);
    memcpy(sPushed, sUniforms, sUniformSize);
    sPushedSize = sUniformSize;
    sPushedValid = true;
}

void NxGfx_BindTexture(unsigned slot, NxGfxTexture *texture)
{
    DkResHandle handle;

    if (slot >= MAX_TEXTURE_SLOTS)
        return;
    if (texture == NULL || texture->descriptor < 0)
        texture = sDummy;
    handle = dkMakeTextureHandle((uint32_t)texture->descriptor, texture->sampler);
    sBoundTextures[slot] = texture;
    if ((sBoundHandleValid & (1u << slot)) && sBoundHandles[slot] == handle)
        return;
    /* No vertex shader samples a texture: bind fragment stage only. */
    dkCmdBufBindTexture(sCmd, DkStage_Fragment, slot, handle);
    sBoundHandles[slot] = handle;
    sBoundHandleValid |= 1u << slot;
}

/* ── Draws ──────────────────────────────────────────────────────────────── */

static void SetLayout(const NxGfxLayout *layout, const NxGfxData *streams)
{
    unsigned count = 1;

    for (unsigned i = 0; i < layout->count; i++)
        if (layout->attrs[i].stream + 1u > count)
            count = layout->attrs[i].stream + 1u;
    if (!sLayoutValid || memcmp(&sLayout, layout, sizeof(sLayout)) != 0)
    {
        static const DkVtxAttribSize sizes[3][4] = {
            {DkVtxAttribSize_1x32, DkVtxAttribSize_2x32, DkVtxAttribSize_3x32, DkVtxAttribSize_4x32},
            {DkVtxAttribSize_1x16, DkVtxAttribSize_2x16, DkVtxAttribSize_3x16, DkVtxAttribSize_4x16},
            {DkVtxAttribSize_1x8, DkVtxAttribSize_2x8, DkVtxAttribSize_3x8, DkVtxAttribSize_4x8},
        };
        static const DkVtxAttribType types[] = {
            [NXG_ATTR_FLOAT] = DkVtxAttribType_Float,
            [NXG_ATTR_UNORM8] = DkVtxAttribType_Unorm,
            [NXG_ATTR_SINT16] = DkVtxAttribType_Sint,
            [NXG_ATTR_UINT16] = DkVtxAttribType_Uint,
        };
        DkVtxAttribState attribs[8];
        DkVtxBufferState buffers[2];
        unsigned locations = 0;

        /* Indexed by location; locations not given are fixed (constant). */
        memset(attribs, 0, sizeof(attribs));
        for (unsigned l = 0; l < 8; l++)
        {
            attribs[l].isFixed = 1;
            attribs[l].size = DkVtxAttribSize_1x32;
            attribs[l].type = DkVtxAttribType_Float;
        }
        for (unsigned i = 0; i < layout->count; i++)
        {
            const NxGfxAttr *a = &layout->attrs[i];
            unsigned width = a->type == NXG_ATTR_FLOAT ? 0 : a->type == NXG_ATTR_UNORM8 ? 2 : 1;
            DkVtxAttribState *s = &attribs[a->location & 7];

            s->bufferId = a->stream;
            s->isFixed = 0;
            s->offset = a->offset;
            s->size = sizes[width][(a->components - 1) & 3];
            s->type = types[a->type];
            s->isBgra = 0;
            if ((a->location & 7) + 1u > locations)
                locations = (a->location & 7) + 1u;
        }
        for (unsigned i = 0; i < count; i++)
        {
            buffers[i].stride = layout->stride[i];
            buffers[i].divisor = layout->instanced[i] ? 1 : 0;
        }
        dkCmdBufBindVtxAttribState(sCmd, attribs, locations);
        dkCmdBufBindVtxBufferState(sCmd, buffers, count);
        sLayout = *layout;
        sLayoutValid = true;
        sVertexValid = false;
    }
    for (unsigned i = 0; i < count; i++)
    {
        DkGpuAddr addr = streams[i].buffer->addr + streams[i].offset;
        uint32_t size = streams[i].buffer->size > streams[i].offset ? streams[i].buffer->size - streams[i].offset : 0;

        if (sVertexValid && sVertexAddr[i] == addr && sVertexSize[i] == size)
            continue;
        dkCmdBufBindVtxBuffer(sCmd, i, addr, size);
        sVertexAddr[i] = addr, sVertexSize[i] = size;
    }
    sVertexValid = true;
}

static bool PrepareDraw(const NxGfxLayout *layout, const NxGfxData *streams)
{
    if (!sTargetValid)
        return false;
    Before3D();
    FlushState();
    FlushUniforms();
    SetLayout(layout, streams);
    return true;
}

static const DkPrimitive kPrimitives[] = {DkPrimitive_Triangles, DkPrimitive_TriangleStrip};

void NxGfx_Draw(const NxGfxLayout *layout, const NxGfxData *streams, NxGfxPrimitive primitive, unsigned first,
                unsigned count, unsigned instances)
{
    unsigned n = instances > 1 || layout->instanced[0] || layout->instanced[1] ? instances : 1;

    if (count == 0 || n == 0 || !PrepareDraw(layout, streams))
        return;
    dkCmdBufDraw(sCmd, kPrimitives[primitive], count, n, first, 0);
    Drawn();
}

void NxGfx_DrawIndexed(const NxGfxLayout *layout, const NxGfxData *streams, NxGfxData indices, unsigned first,
                       unsigned count)
{
    DkGpuAddr addr;

    if (count == 0 || !PrepareDraw(layout, streams))
        return;
    addr = indices.buffer->addr + indices.offset;
    if (!sIndexValid || sIndexAddr != addr)
    {
        dkCmdBufBindIdxBuffer(sCmd, DkIdxFormat_Uint32, addr);
        sIndexAddr = addr;
        sIndexValid = true;
    }
    dkCmdBufDrawIndexed(sCmd, DkPrimitive_Triangles, count, 1, first, 0, 0);
    Drawn();
}

void NxGfx_DrawQuad(void)
{
    static const NxGfxLayout layout = {1, {{0, 2, NXG_ATTR_FLOAT, 0, 0}}, {8, 0}, {false, false}};
    NxGfxData stream = {sQuadBuffer, 0};

    NxGfx_Draw(&layout, &stream, NXG_TRIANGLE_STRIP, 0, 4, 1);
}

/* ── Passes ─────────────────────────────────────────────────────────────── */

static DkViewport sCurViewport;
static DkScissor sCurScissor;
static bool sViewportValid, sScissorValid;

static void FullViewport(void)
{
    DkViewport v = {0, 0, (float)sTargetWidth, (float)sTargetHeight, 0, 1};
    DkScissor s = {0, 0, (uint32_t)sTargetWidth, (uint32_t)sTargetHeight};

    if (!sViewportValid || memcmp(&sCurViewport, &v, sizeof(v)) != 0)
    {
        dkCmdBufSetViewports(sCmd, 0, &v, 1);
        sCurViewport = v, sViewportValid = true;
    }
    if (!sScissorValid || memcmp(&sCurScissor, &s, sizeof(s)) != 0)
    {
        dkCmdBufSetScissors(sCmd, 0, &s, 1);
        sCurScissor = s, sScissorValid = true;
    }
}

static void BindTarget(const DkImage *colour, const DkImage *depth, DkMsMode msMode)
{
    DkImageView colourView, depthView;
    const DkImageView *colours[1] = {&colourView};

    /* What was drawn before is sampled by what follows. */
    if (sDrawnSinceFragmentBarrier)
        GpuBarrier(DkBarrier_Fragments, DkInvalidateFlags_Image);
    if (colour != NULL)
        dkImageViewDefaults(&colourView, colour);
    if (depth != NULL)
        dkImageViewDefaults(&depthView, depth);
    dkCmdBufBindRenderTargets(sCmd, colours, colour != NULL ? 1 : 0, depth != NULL ? &depthView : NULL);
    if (msMode != sMsMode)
    {
        DkMultisampleState ms;
        dkMultisampleStateDefaults(&ms);
        ms.mode = msMode;
        dkMultisampleStateSetLocations(&ms, NULL, 0);
        dkCmdBufBindMultisampleState(sCmd, &ms);
        sMsMode = msMode;
    }
    sTargetValid = true;
    sBound.depth = 0xFF; /* the depth test depends on the target having depth: rebind */
}

void NxGfx_SetTarget(NxGfxTexture *colour, NxGfxTexture *depth)
{
    NxGfxTexture *t = colour ? colour : depth;

    if (t == NULL)
        return;
    if (!sTargetValid || sScreenTarget || sColour != colour || sDepth != depth)
    {
        int samples = t->samples;
        BindTarget(colour ? &colour->image : NULL, depth ? &depth->image : NULL,
                   samples == 0 ? DkMsMode_1x : samples <= 2 ? DkMsMode_2x : samples <= 4 ? DkMsMode_4x : DkMsMode_8x);
        sColour = colour, sDepth = depth, sScreenTarget = false;
    }
    sTargetWidth = t->width, sTargetHeight = t->height;
    FullViewport();
}

static bool AcquireScreen(void)
{
    if (sScreenSlot < 0 && sSwapchain != NULL)
    {
        /* The queue waits for the image from here on: what was recorded so
         * far goes first, so the frame's offscreen work does not wait for the
         * display to release a buffer. */
        DkCmdList list = dkCmdBufFinishList(sCmd);
        if (list)
            dkQueueSubmitCommands(sQueue, list);
        sScreenSlot = dkQueueAcquireImage(sQueue, sSwapchain);
    }
    return sScreenSlot >= 0;
}

void NxGfx_SetScreenTarget(void)
{
    if (!AcquireScreen())
        return;
    BindTarget(&sScreenImages[sScreenSlot], NULL, DkMsMode_1x);
    sColour = sDepth = NULL, sScreenTarget = true;
    sTargetWidth = sScreenWidth, sTargetHeight = sScreenHeight;
    FullViewport();
}

void NxGfx_Viewport(int x, int y, int width, int height)
{
    DkViewport v = {(float)x, (float)y, (float)width, (float)height, 0, 1};

    if (!sViewportValid || memcmp(&sCurViewport, &v, sizeof(v)) != 0)
    {
        dkCmdBufSetViewports(sCmd, 0, &v, 1);
        sCurViewport = v, sViewportValid = true;
    }
}

void NxGfx_Scissor(bool enable, int x, int y, int width, int height)
{
    DkScissor s = {0, 0, (uint32_t)sTargetWidth, (uint32_t)sTargetHeight};

    if (enable)
    {
        if (x < 0)
            width += x, x = 0;
        if (y < 0)
            height += y, y = 0;
        s = (DkScissor){(uint32_t)x, (uint32_t)y, (uint32_t)(width > 0 ? width : 0),
                        (uint32_t)(height > 0 ? height : 0)};
    }
    if (!sScissorValid || memcmp(&sCurScissor, &s, sizeof(s)) != 0)
    {
        dkCmdBufSetScissors(sCmd, 0, &s, 1);
        sCurScissor = s, sScissorValid = true;
    }
}

/* Clears honour the scissor (deko3d sets ClearBufferFlags.Scissor). */
void NxGfx_ClearColour(float r, float g, float b, float a)
{
    if (!sTargetValid || (sColour == NULL && !sScreenTarget))
        return;
    Before3D();
    if (!sBound.valid || sBound.colourMask != 15)
    {
        /* As GL: every channel cleared whatever the colour mask. */
        DkColorWriteState w;
        dkColorWriteStateDefaults(&w);
        dkCmdBufBindColorWriteState(sCmd, &w);
        sBound.colourMask = 15;
    }
    dkCmdBufClearColorFloat(sCmd, 0, DkColorMask_RGBA, r, g, b, a);
    Drawn();
}

void NxGfx_ClearDepth(float depth)
{
    DkDepthStencilState d;

    if (!sTargetValid || sDepth == NULL || sScreenTarget)
        return;
    Before3D();
    /* As GL: written whatever the depth mask (and the test does not apply). */
    dkDepthStencilStateDefaults(&d);
    d.depthTestEnable = false;
    d.depthWriteEnable = true;
    dkCmdBufBindDepthStencilState(sCmd, &d);
    sBound.depth = 0xFF;
    /* Stencil cleared too (unused): a whole-surface clear for Zcull and
     * compression. */
    dkCmdBufClearDepthStencil(sCmd, true, depth, 0xFF, 0);
    Drawn();
}

bool NxGfx_ImplicitMsaa(void)
{
    return false;
}

/* The Tegra X1 does not draw a tile at a time: nothing to save. */
void NxGfx_Discard(bool colour, bool depth)
{
    (void)colour, (void)depth;
}

void NxGfx_Resolve(NxGfxTexture *source, NxGfxTexture *destination)
{
    DkImageView from, to;

    BeforeTransfer(PENDING_2D);
    dkImageViewDefaults(&from, &source->image);
    dkImageViewDefaults(&to, &destination->image);
    dkCmdBufResolveImage(sCmd, &from, &to);
    AfterTransfer(PENDING_2D);
    /* As the GL backend: the destination is left bound as the target, the
     * viewport as it was, the scissor off. */
    if (!sTargetValid || sScreenTarget || sColour != destination || sDepth != NULL)
    {
        BindTarget(&destination->image, NULL, DkMsMode_1x);
        sColour = destination, sDepth = NULL, sScreenTarget = false;
    }
    sTargetWidth = destination->width, sTargetHeight = destination->height;
    NxGfx_Scissor(false, 0, 0, 0, 0);
}

void NxGfx_Copy(NxGfxTexture *source, NxGfxTexture *destination, int x, int y, int width, int height)
{
    DkImageView from, to;
    DkImageRect src = {0, 0, 0, (uint32_t)source->width, (uint32_t)source->height, 1};
    DkImageRect dst = {0, 0, 0, (uint32_t)destination->width, (uint32_t)destination->height, 1};

    if (width > 0 && height > 0)
        dst = (DkImageRect){(uint32_t)x, (uint32_t)y, 0, (uint32_t)width, (uint32_t)height, 1};

    BeforeTransfer(PENDING_2D);
    dkImageViewDefaults(&from, &source->image);
    dkImageViewDefaults(&to, &destination->image);
    dkCmdBufBlitImage(sCmd, &from, &src, &to, &dst, DkBlitFlag_FilterLinear | DkBlitFlag_ModeBlit, 0);
    AfterTransfer(PENDING_2D);
}

void NxGfx_CopyPart(NxGfxTexture *source, NxGfxTexture *destination, int x, int y, int width, int height)
{
    DkImageView from, to;
    DkImageRect part = {(uint32_t)x, (uint32_t)y, 0, (uint32_t)width, (uint32_t)height, 1};

    if (width <= 0 || height <= 0)
        return;
    BeforeTransfer(PENDING_2D);
    dkImageViewDefaults(&from, &source->image);
    dkImageViewDefaults(&to, &destination->image);
    dkCmdBufBlitImage(sCmd, &from, &part, &to, &part, DkBlitFlag_FilterNearest | DkBlitFlag_ModeBlit, 0);
    AfterTransfer(PENDING_2D);
}

void NxGfx_BlitToScreen(NxGfxTexture *source, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh)
{
    DkImageView from, to;
    DkImageRect src, dst;
    float kx, ky;

    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0 || !AcquireScreen())
        return;
    /* Clip the destination to the screen (the source follows). */
    kx = (float)sw / dw, ky = (float)sh / dh;
    if (dx < 0)
        sx -= (int)(dx * kx), sw += (int)(dx * kx), dw += dx, dx = 0;
    if (dy < 0)
        sy -= (int)(dy * ky), sh += (int)(dy * ky), dh += dy, dy = 0;
    if (dx + dw > sScreenWidth)
        sw -= (int)((dx + dw - sScreenWidth) * kx), dw = sScreenWidth - dx;
    if (dy + dh > sScreenHeight)
        sh -= (int)((dy + dh - sScreenHeight) * ky), dh = sScreenHeight - dy;
    if (sx < 0)
        sw += sx, sx = 0;
    if (sy < 0)
        sh += sy, sy = 0;
    if (sx + sw > source->width)
        sw = source->width - sx;
    if (sy + sh > source->height)
        sh = source->height - sy;
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0)
        return;
    BeforeTransfer(PENDING_2D);
    dkImageViewDefaults(&from, &source->image);
    dkImageViewDefaults(&to, &sScreenImages[sScreenSlot]);
    src = (DkImageRect){(uint32_t)sx, (uint32_t)sy, 0, (uint32_t)sw, (uint32_t)sh, 1};
    dst = (DkImageRect){(uint32_t)dx, (uint32_t)dy, 0, (uint32_t)dw, (uint32_t)dh, 1};
    dkCmdBufBlitImage(sCmd, &from, &src, &to, &dst, DkBlitFlag_FilterLinear | DkBlitFlag_ModeBlit, 0);
    AfterTransfer(PENDING_2D);
    NxGfx_Scissor(false, 0, 0, 0, 0); /* as the GL backend */
}

/* ── Swapchain ──────────────────────────────────────────────────────────── */

static void DestroySwapchain(void)
{
    if (sSwapchain != NULL)
        dkSwapchainDestroy(sSwapchain);
    if (sScreenMemory != NULL)
        dkMemBlockDestroy(sScreenMemory);
    sSwapchain = NULL, sScreenMemory = NULL;
    sScreenSlot = -1;
    sSwapInterval = -1;
}

static bool CreateSwapchain(int width, int height)
{
    DkImageLayoutMaker maker;
    DkImageLayout layout;
    DkSwapchainMaker swapMaker;
    const DkImage *images[SWAPCHAIN_IMAGES];
    uint32_t size, align;

    dkImageLayoutMakerDefaults(&maker, sDevice);
    /* Not HwCompression: the 2D engine blits the picture in (deko3d's own
     * examples leave compression off on blitted-to swapchain images). */
    maker.flags = DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_Usage2DEngine;
    maker.format = DkImageFormat_RGBA8_Unorm;
    maker.dimensions[0] = (uint32_t)width;
    maker.dimensions[1] = (uint32_t)height;
    dkImageLayoutInitialize(&layout, &maker);
    align = dkImageLayoutGetAlignment(&layout);
    size = AlignU((uint32_t)dkImageLayoutGetSize(&layout), align);
    sScreenMemory = MemBlock(size * SWAPCHAIN_IMAGES, DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image);
    if (sScreenMemory == NULL)
        return false;
    for (unsigned i = 0; i < SWAPCHAIN_IMAGES; i++)
    {
        dkImageInitialize(&sScreenImages[i], &layout, sScreenMemory, i * size);
        images[i] = &sScreenImages[i];
    }
    dkSwapchainMakerDefaults(&swapMaker, sDevice, nwindowGetDefault(), images, SWAPCHAIN_IMAGES);
    sSwapchain = dkSwapchainCreate(&swapMaker);
    if (sSwapchain == NULL)
    {
        NxLog_Write(NX_LOG_ERROR, "gfx: swapchain %dx%d failed", width, height);
        dkMemBlockDestroy(sScreenMemory);
        sScreenMemory = NULL;
        return false;
    }
    sScreenWidth = width, sScreenHeight = height;
    NxLog_Write(NX_LOG_VIDEO, "gfx: swapchain %dx%d, %d images", width, height, SWAPCHAIN_IMAGES);
    return true;
}

/* ── Frames ─────────────────────────────────────────────────────────────── */

static void DebugCallback(void *userData, const char *context, DkResult result, const char *message)
{
    (void)userData;
    NxLog_Write(NX_LOG_ERROR, "deko3d: %s: %d %s", context ? context : "?", (int)result, message ? message : "");
    if (result != DkResult_Success)
        NxPlatform_Fatal("deko3d error");
}

static bool LoadShaders(void)
{
    const unsigned char *codes[NXG_PROGRAM_COUNT * 2];
    uint32_t offsets[NXG_PROGRAM_COUNT * 2], total = 0;
    unsigned unique = 0;
    uint8_t *cpu;

    /* Stages shared by programs (quad.vert, table.vert) are loaded once. */
    for (unsigned p = 0; p < NXG_PROGRAM_COUNT; p++)
        for (unsigned s = 0; s < 2; s++)
        {
            const NxGfxShaderCode *c = &kNxGfxShaderDk[p][s];
            unsigned i = 0;
            while (i < unique && codes[i] != c->code)
                i++;
            if (i == unique)
            {
                codes[unique] = c->code;
                offsets[unique++] = total;
                total += AlignU(c->size, DK_SHADER_CODE_ALIGNMENT);
            }
        }
    sCodeMemory = MemBlock(total + DK_SHADER_CODE_UNUSABLE_SIZE,
                           DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached | DkMemBlockFlags_Code);
    if (sCodeMemory == NULL)
        return false;
    cpu = dkMemBlockGetCpuAddr(sCodeMemory);
    for (unsigned p = 0; p < NXG_PROGRAM_COUNT; p++)
        for (unsigned s = 0; s < 2; s++)
        {
            const NxGfxShaderCode *c = &kNxGfxShaderDk[p][s];
            DkShaderMaker maker;
            unsigned i = 0;

            while (codes[i] != c->code)
                i++;
            memcpy(cpu + offsets[i], c->code, c->size); /* copied again when shared: same bytes */
            dkShaderMakerDefaults(&maker, sCodeMemory, offsets[i]);
            dkShaderInitialize(&sShaders[p][s], &maker);
            if (!dkShaderIsValid(&sShaders[p][s]) ||
                dkShaderGetStage(&sShaders[p][s]) != (s == 0 ? DkStage_Vertex : DkStage_Fragment))
            {
                NxLog_Write(NX_LOG_ERROR, "gfx: program %s, %s stage invalid", kNxGfxProgramNames[p],
                            s == 0 ? "vertex" : "fragment");
                return false;
            }
        }
    return true;
}

bool NxGfx_HasProgram(int program)
{
    (void)program;
    return true; /* (made with the program itself: all or none) */
}

static bool CreateDescriptors(void)
{
    uint32_t imageBytes = MAX_IMAGES * sizeof(DkImageDescriptor);
    DkSamplerDescriptor *samplers;

    sDescriptorMemory = MemBlock(imageBytes + NXG_SAMPLER_COUNT * sizeof(DkSamplerDescriptor),
                                 DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
    if (sDescriptorMemory == NULL)
        return false;
    sImageDescriptors = dkMemBlockGetCpuAddr(sDescriptorMemory);
    sImageDescriptorAddr = dkMemBlockGetGpuAddr(sDescriptorMemory);
    sSamplerDescriptorAddr = sImageDescriptorAddr + imageBytes;
    samplers = (DkSamplerDescriptor *)((uint8_t *)sImageDescriptors + imageBytes);
    memset(sImageDescriptors, 0, imageBytes);
    for (unsigned i = 0; i < NXG_SAMPLER_COUNT; i++)
    {
        DkSampler s;

        dkSamplerDefaults(&s);
        s.wrapMode[0] = s.wrapMode[1] = s.wrapMode[2] = DkWrapMode_ClampToEdge;
        s.minFilter = s.magFilter = i == NXG_SAMPLE_NEAREST ? DkFilter_Nearest : DkFilter_Linear;
        s.mipFilter = i == NXG_SAMPLE_MIPMAPS ? DkMipFilter_Linear : DkMipFilter_None;
        if (i == NXG_SAMPLE_MIPMAPS)
            s.maxAnisotropy = (float)sAnisotropy;
        if (i == NXG_SAMPLE_SHADOW)
        {
            s.compareEnable = true;
            s.compareOp = DkCompareOp_Lequal;
        }
        dkSamplerDescriptorInitialize(&samplers[i], &s);
    }
    /* Free slots handed out from the low end; slot 0 is kept for the dummy. */
    sFreeDescriptorCount = 0;
    for (int i = MAX_IMAGES - 1; i >= 0; i--)
        sFreeDescriptors[sFreeDescriptorCount++] = i;
    return true;
}

static void ScreenSize(int *width, int *height)
{
    bool docked = appletGetOperationMode() == AppletOperationMode_Console;

    *width = docked ? 1920 : 1280;
    *height = docked ? 1080 : 720;
}

bool NxGfx_Init(void *window)
{
    static const float quad[] = {0, 0, 1, 0, 0, 1, 1, 1};
    static const uint32_t black = 0;
    DkDeviceMaker deviceMaker;
    DkQueueMaker queueMaker;
    int width, height;

    (void)window;
    dkDeviceMakerDefaults(&deviceMaker);
    deviceMaker.cbDebug = DebugCallback;
    deviceMaker.flags = DkDeviceFlags_OriginLowerLeft | DkDeviceFlags_DepthMinusOneToOne;
    sDevice = dkDeviceCreate(&deviceMaker);
    if (sDevice == NULL)
        return false;

    dkQueueMakerDefaults(&queueMaker, sDevice);
    queueMaker.flags = DkQueueFlags_Graphics | DkQueueFlags_MediumPrio | DkQueueFlags_EnableZcull;
    queueMaker.commandMemorySize = 0x40000;
    queueMaker.flushThreshold = queueMaker.commandMemorySize / 8;
    sQueue = dkQueueCreate(&queueMaker);
    if (sQueue == NULL)
        return false;

    for (unsigned i = 0; i < FRAMES_IN_FLIGHT; i++)
    {
        DkCmdBufMaker maker;
        dkCmdBufMakerDefaults(&maker, sDevice);
        maker.userData = &sSlots[i];
        maker.cbAddMem = AddCommandMemory;
        sSlots[i].cmdbuf = dkCmdBufCreate(&maker);
        if (sSlots[i].cmdbuf == NULL)
            return false;
    }
    if (!LoadShaders() || !CreateDescriptors())
        return false;

    sUniformMemory = MemBlock(UNIFORM_SIZE, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
    sReportMemory = MemBlock((NXG_FRAMES_LATE + 1) * NXG_MARKS * 16,
                             DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
    if (sUniformMemory == NULL || sReportMemory == NULL)
        return false;
    sUniformAddr = dkMemBlockGetGpuAddr(sUniformMemory);
    sReportAddr = dkMemBlockGetGpuAddr(sReportMemory);
    sReports = dkMemBlockGetCpuAddr(sReportMemory);

    ScreenSize(&width, &height);
    if (!CreateSwapchain(width, height))
        return false;

    BeginSlot();
    sQuadBuffer = NxGfx_CreateBuffer(quad, sizeof(quad));
    sDummy = NxGfx_CreateTexture(1, 1, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, 0);
    if (sQuadBuffer == NULL || sDummy == NULL || sDummy->descriptor != 0)
        return false;
    NxGfx_Upload(sDummy, 0, 0, 0, 1, 1, &black, 0);
    snprintf(sDescription, sizeof(sDescription), "deko3d 0.5, NVIDIA Tegra X1, %d frames in flight",
             FRAMES_IN_FLIGHT);
    return true;
}

void NxGfx_Shutdown(void)
{
    if (sDevice == NULL)
        return;
    if (sQueue != NULL)
    {
        if (sCmd != NULL)
            SubmitAndWait();
        else
            dkQueueWaitIdle(sQueue);
    }
    NxGfx_DestroyTexture(&sDummy);
    NxGfx_DestroyBuffer(&sQuadBuffer);
    sCompleted = (long long)sFrame;
    CollectDeferred();
    free(sDeferred);
    sDeferred = NULL, sDeferredCount = sDeferredCapacity = 0;
    DestroySwapchain();
    for (unsigned i = 0; i < FRAMES_IN_FLIGHT; i++)
    {
        Slot *s = &sSlots[i];
        if (s->cmdbuf != NULL)
            dkCmdBufDestroy(s->cmdbuf);
        for (unsigned c = 0; c < s->cmdCount; c++)
            dkMemBlockDestroy(s->cmdMemory[c]);
        for (unsigned t = 0; t < s->transientCount; t++)
            dkMemBlockDestroy(s->transient[t].memory);
        memset(s, 0, sizeof(*s));
    }
    for (unsigned i = 0; i < sPoolCount; i++)
    {
        dkMemBlockDestroy(sPools[i]->block);
        free(sPools[i]);
    }
    sPoolCount = 0;
    if (sReportMemory != NULL)
        dkMemBlockDestroy(sReportMemory);
    if (sUniformMemory != NULL)
        dkMemBlockDestroy(sUniformMemory);
    if (sDescriptorMemory != NULL)
        dkMemBlockDestroy(sDescriptorMemory);
    if (sCodeMemory != NULL)
        dkMemBlockDestroy(sCodeMemory);
    sReportMemory = sUniformMemory = sDescriptorMemory = sCodeMemory = NULL;
    if (sQueue != NULL)
        dkQueueDestroy(sQueue);
    dkDeviceDestroy(sDevice);
    sQueue = NULL, sDevice = NULL, sCmd = NULL, sSlot = NULL;
}

void NxGfx_BeginFrame(int *width, int *height)
{
    int w, h;

    ScreenSize(&w, &h);
    if (w != sScreenWidth || h != sScreenHeight)
    {
        /* Docked or handheld: a new swapchain at the screen's size. */
        if (sScreenSlot >= 0)
        {
            /* An image acquired already (outside a frame): give it back. */
            DkCmdList list = dkCmdBufFinishList(sCmd);
            if (list)
                dkQueueSubmitCommands(sQueue, list);
            dkQueuePresentImage(sQueue, sSwapchain, sScreenSlot);
            sScreenSlot = -1;
            if (sScreenTarget)
                sTargetValid = false;
        }
        SubmitAndWait();
        DestroySwapchain();
        if (!CreateSwapchain(w, h))
            NxPlatform_Fatal("gfx: no swapchain");
    }
    *width = sScreenWidth, *height = sScreenHeight;
    sIndexValid = false;
    sViewportValid = sScissorValid = false;
    sMarksWritten[sFrame % (NXG_FRAMES_LATE + 1)] = 0;
}

void NxGfx_EndFrame(bool present, int interval)
{
    DkCmdList list;

    if (sScreenSlot >= 0 && present && sSwapInterval != interval)
    {
        sSwapInterval = interval;
        dkSwapchainSetSwapInterval(sSwapchain, (uint32_t)sSwapInterval);
    }
    if (sTiledCache && sDrawnSinceIdle)
        dkCmdBufTiledCacheOp(sCmd, DkTiledCacheOp_Flush);
    list = dkCmdBufFinishList(sCmd);
    if (list)
        dkQueueSubmitCommands(sQueue, list);
    /* The fence flushes the GPU caches: the frame's timestamps are in memory
     * once it is signalled. */
    dkQueueSignalFence(sQueue, &sSlot->fence, true);
    sSlot->fenceValid = true;
    if (sScreenSlot >= 0)
    {
        /* An acquired image must go back even when not shown (headless). */
        dkQueuePresentImage(sQueue, sSwapchain, sScreenSlot);
        sScreenSlot = -1;
        if (sScreenTarget)
            sTargetValid = false;
    }
    else
        dkQueueFlush(sQueue);
    sFrame++;
    BeginSlot();
}

unsigned NxGfx_Frame(void)
{
    return sFrame;
}

/* Not counted here: the command lists are cheap to fill (0.6 ms a frame). */
void NxGfx_Stats(NxGfxStats *stats)
{
    memset(stats, 0, sizeof(*stats));
}

/* The swapchain's images are not targets the picture is drawn on (the
 * output is a compressed target, blitted): always the copy. */
NxGfxTexture *NxGfx_ScreenTexture(void)
{
    return NULL;
}

bool NxGfx_Option(const char *key, int value)
{
    if (strcmp(key, "gpusplit") == 0)
        sSyncMarks = value != 0;
    else if (strcmp(key, "compress") == 0)
        sCompress = value != 0;
    else if (strcmp(key, "tiledcache") == 0)
        sTiledCache = value != 0;
    else if (strcmp(key, "aniso") == 0 && value >= 1 && value <= 16)
        sAnisotropy = value;
    else
        return false;
    return true;
}

void NxGfx_Mark(unsigned mark)
{
    unsigned slot = sFrame % (NXG_FRAMES_LATE + 1);

    if (mark >= NXG_MARKS)
        return;
    if (sSyncMarks)
        GpuBarrier(DkBarrier_Full, DkInvalidateFlags_Image); /* it stands in for the barriers it clears */
    dkCmdBufReportCounter(sCmd, DkCounter_Timestamp, sReportAddr + (slot * NXG_MARKS + mark) * 16);
    sMarksWritten[slot] |= 1u << mark;
}

bool NxGfx_MarkStamp(unsigned mark, uint64_t *micros)
{
    unsigned slot = (sFrame + 1) % (NXG_FRAMES_LATE + 1); /* the oldest frame kept */
    uint64_t t;

    if (sFrame < NXG_FRAMES_LATE || mark >= NXG_MARKS || !(sMarksWritten[slot] & (1u << mark)))
        return false;
    /* A report is 16 bytes: a 64-bit counter value (0 for timestamps), then
     * the 64-bit GPU timer. The Tegra X1's GPU timer runs at 19.2 MHz;
     * dkTimestampToNs scales by 625/384, the same correction Mesa needed on
     * this hardware. Frame sFrame - NXG_FRAMES_LATE has completed: its slot
     * fence was waited for (FRAMES_IN_FLIGHT <= NXG_FRAMES_LATE). */
    t = sReports[(slot * NXG_MARKS + mark) * 2 + 1];
    *micros = dkTimestampToNs(t) / 1000;
    return true;
}

const char *NxGfx_Describe(void)
{
    return sDescription;
}
