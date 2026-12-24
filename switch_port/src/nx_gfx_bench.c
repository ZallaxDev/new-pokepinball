/* A short GPU benchmark of the costs the renderer is built from, run before
 * the game when the command line has gfxbench=1 (nx_platform.c): what a
 * pass costs beyond its pixels (switching render target, the barrier that
 * comes with it), and what full-screen and bloom-sized passes cost. One
 * line per case in the log, in microseconds per pass. */

#include <string.h>

#include "nx_gfx.h"
#include "nx_gfx_programs.h"
#include "nx_platform.h"

#define BENCH_FRAMES 8
#define REPEATS 16

enum
{
    CASE_SWITCH_16F,   /* 64x64 RGBA16F ping-pong: a target switch per pass */
    CASE_SAME_16F,     /* 64x64 RGBA16F, the same target every pass */
    CASE_SWITCH_8,     /* 64x64 RGBA8 ping-pong */
    CASE_SWITCH_EMPTY, /* target switches with a clear each, no draw */
    CASE_DOWN,         /* the bloom's first level: 320x180 from 1280x720 */
    CASE_COMPOSE,      /* the composition: 1280x720 RGBA8 */
    CASE_FILL,         /* 1280x720 RGBA8, the flat-image program */
    CASE_DOWN_PLAIN,   /* CASE_DOWN from an uncompressed 1280x720 */
    CASE_COMPOSE_PLAIN, /* CASE_COMPOSE, uncompressed images */
    CASE_COUNT
};

/* Marks 0..CASE_COUNT; 14 and 15 are the platform's. */
_Static_assert(CASE_COUNT < 14, "too many cases for the marks");

static const char *const kNames[CASE_COUNT] = {
    "switch 64x64 16F", "same 64x64 16F", "switch 64x64 RGBA8", "switch+clear, no draw",
    "bloom down 320x180", "compose 1280x720", "flat 1280x720", "bloom down, plain source", "compose, plain images",
};

static void Quad(int program, NxGfxTexture *source, const void *block, size_t size)
{
    NxGfxState opaque = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_OFF);

    NxGfx_SetProgram(program);
    NxGfx_SetState(&opaque);
    NxGfx_BindTexture(0, source);
    NxGfx_BindTexture(1, source);
    if (size > 0)
        NxGfx_SetUniforms(block, size);
    NxGfx_DrawQuad();
}

static void Record(NxGfxTexture *small16[2], NxGfxTexture *small8[2], NxGfxTexture *big, NxGfxTexture *big2,
                   NxGfxTexture *plain[2], NxGfxTexture *bloom)
{
    struct
    {
        float texel[2], threshold, scale, part[4];
    } down = {{2.0f / 1280, 2.0f / 720}, 1, 2, {1, 1, 1, 1}};
    struct
    {
        float texel[2], pad[2];
    } up = {{1.0f / 64, 1.0f / 64}, {0, 0}};
    struct
    {
        float bloomStrength, pad[3], part[4];
    } compose = {0.55f, {0, 0, 0}, {1, 1, 1, 1}};
    struct
    {
        float rect[4], uvRect[4], colour[4];
        int textured, pad[3];
    } flat = {{-1, -1, 2, 2}, {0, 0, 1, 1}, {1, 1, 1, 1}, 1, {0, 0, 0}};

    NxGfx_Mark(0);
    for (int i = 0; i < REPEATS; i++)
    {
        NxGfx_SetTarget(small16[i & 1], NULL);
        Quad(NXG_PROG_POST_UP, small16[(i + 1) & 1], &up, sizeof(up));
    }
    NxGfx_Mark(1 + CASE_SWITCH_16F);
    NxGfx_SetTarget(small16[0], NULL);
    for (int i = 0; i < REPEATS; i++)
        Quad(NXG_PROG_POST_UP, small8[0], &up, sizeof(up));
    NxGfx_Mark(1 + CASE_SAME_16F);
    for (int i = 0; i < REPEATS; i++)
    {
        NxGfx_SetTarget(small8[i & 1], NULL);
        Quad(NXG_PROG_POST_UP, small8[(i + 1) & 1], &up, sizeof(up));
    }
    NxGfx_Mark(1 + CASE_SWITCH_8);
    for (int i = 0; i < REPEATS; i++)
    {
        NxGfx_SetTarget(small8[i & 1], NULL);
        NxGfx_ClearColour(0, 0, 0, 1);
    }
    NxGfx_Mark(1 + CASE_SWITCH_EMPTY);
    for (int i = 0; i < REPEATS; i++)
    {
        NxGfx_SetTarget(bloom, NULL);
        Quad(NXG_PROG_POST_DOWN, big, &down, sizeof(down));
        NxGfx_SetTarget(small16[i & 1], NULL); /* so each pass has its own target switch, as in the game */
        NxGfx_ClearColour(0, 0, 0, 1);
    }
    NxGfx_Mark(1 + CASE_DOWN);
    for (int i = 0; i < REPEATS; i++)
    {
        NxGfx_SetTarget(i & 1 ? big : big2, NULL);
        Quad(NXG_PROG_POST_COMPOSE0, i & 1 ? big2 : big, &compose, sizeof(compose));
    }
    NxGfx_Mark(1 + CASE_COMPOSE);
    for (int i = 0; i < REPEATS; i++)
    {
        NxGfx_SetTarget(i & 1 ? big : big2, NULL);
        Quad(NXG_PROG_FLAT, i & 1 ? big2 : big, &flat, sizeof(flat));
    }
    NxGfx_Mark(1 + CASE_FILL);
    for (int i = 0; i < REPEATS; i++)
    {
        NxGfx_SetTarget(bloom, NULL);
        Quad(NXG_PROG_POST_DOWN, plain[0], &down, sizeof(down));
        NxGfx_SetTarget(small16[i & 1], NULL);
        NxGfx_ClearColour(0, 0, 0, 1);
    }
    NxGfx_Mark(1 + CASE_DOWN_PLAIN);
    for (int i = 0; i < REPEATS; i++)
    {
        NxGfx_SetTarget(plain[i & 1], NULL);
        Quad(NXG_PROG_POST_COMPOSE0, plain[(i + 1) & 1], &compose, sizeof(compose));
    }
    NxGfx_Mark(1 + CASE_COMPOSE_PLAIN);
}

void NxGfxBench_Run(void)
{
    NxGfxTexture *small16[2], *small8[2], *big, *big2, *plain[2], *bloom, *maps[1];
    uint64_t sum[CASE_COUNT] = {0};
    unsigned frames = 0;

    for (int i = 0; i < 2; i++)
    {
        small16[i] = NxGfx_CreateTexture(64, 64, NXG_RGBA16F, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
        small8[i] = NxGfx_CreateTexture(64, 64, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
        plain[i] = NxGfx_CreateTexture(1280, 720, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
    }
    big = NxGfx_CreateTexture(1280, 720, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
    big2 = NxGfx_CreateTexture(1280, 720, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
    bloom = NxGfx_CreateTexture(320, 180, NXG_RGBA16F, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
    /* The composition's finishing map (contents don't matter). */
    maps[0] = NxGfx_CreateTexture(1280, 720, NXG_RG8, 1, 0, NXG_SAMPLE_NEAREST, 0);
    for (int f = 0; f < BENCH_FRAMES + NXG_FRAMES_LATE; f++)
    {
        int w, h;
        uint64_t t[CASE_COUNT + 1];
        int m;

        NxGfx_BeginFrame(&w, &h);
        for (m = 0; m <= CASE_COUNT && NxGfx_MarkStamp((unsigned)m, &t[m]); m++)
            ;
        if (m > CASE_COUNT)
        {
            for (int c = 0; c < CASE_COUNT; c++)
                sum[c] += t[c + 1] - t[c];
            frames++;
        }
        NxGfx_BindTexture(2, maps[0]);
        Record(small16, small8, big, big2, plain, bloom);
        NxGfx_EndFrame(false, 0);
    }
    for (int c = 0; c < CASE_COUNT && frames > 0; c++)
        NxLog_Write(NX_LOG_VIDEO, "gfxbench %-24s %6.1f us/pass", kNames[c],
                    (double)sum[c] / frames / REPEATS);
    if (frames == 0)
        NxLog_Write(NX_LOG_VIDEO, "gfxbench: no timestamps");
    for (int i = 0; i < 2; i++)
        NxGfx_DestroyTexture(&small16[i]), NxGfx_DestroyTexture(&small8[i]), NxGfx_DestroyTexture(&plain[i]);
    NxGfx_DestroyTexture(&big), NxGfx_DestroyTexture(&big2), NxGfx_DestroyTexture(&bloom);
    NxGfx_DestroyTexture(&maps[0]);
}
