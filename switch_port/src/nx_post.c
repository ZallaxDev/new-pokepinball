/*
 * The table's frame from the scene to the screen: the 3D scene is drawn into
 * a high dynamic range target at the chosen resolution (multisampled), then
 * resolved, given its bloom (bright parts blurred over a chain of smaller
 * targets) and composed onto the output: what is over 1.0 turned towards
 * white (the game's colours, up to 1.0, untouched), colour grading,
 * vignette and a little dither against banding. Only light over 1.0 blooms:
 * the lit lamps, the ball's highlight, the room's lights.
 */
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "nx_gfx.h"
#include "nx_platform.h"
#include "nx_post.h"
#include "nx_settings.h"

/* The chain starts at a quarter of the scene's size (half was twice the
 * Switch GPU's time for a glow that is soft anyway). */
#define BLOOM_LEVELS 5

/* The scene: multisampled colour and depth and its resolved copy; without
 * multisampling the scene is drawn straight into the copy. The scene is
 * 8-bit, holding half its light (NX_SCENE_SCALE): up to 2.0, for the bloom.
 * Float targets would be better, but Ryujinx resolves multisampled float
 * targets wrongly. */
static NxGfxTexture *sSceneColour, *sSceneDepth, *sResolved;
static int sSceneWidth, sSceneHeight, sSceneSamples = -1;
/* The part of the scene's targets this frame's scene is drawn to, from their
 * first corner: all of it, or less where the camera makes the table dear
 * (nx_table.c). The bloom's chain keeps its size, so its glow does too. */
static int sPartWidth, sPartHeight;
static NxGfxTexture *sBloom[BLOOM_LEVELS];
static int sBloomWidth[BLOOM_LEVELS], sBloomHeight[BLOOM_LEVELS];

/* Precomputed for the composition (each part cost the Switch about 0.2 ms
 * a frame at 720p): the output's size, R the vignette's factor and G the
 * dither noise, remade when the size or the vignette setting changes. */
static NxGfxTexture *sFinish;
static int sFinishVignette = -1;

/* The finishing map, made in bands of rows (one a call ahead of its first
 * frame, NxPost_PrepareFinish): its pixels so far. */
static struct
{
    uint8_t *pixels;
    int width, height, rows, vignette;
} sFinishMaking;

/* Makes up to `rows` more rows of the finishing map: true once it is made. */
static bool MakeFinishMapPart(int width, int height, bool vignette, int rows)
{
    float aspect = (float)width / height;
    int end;

    if (sFinish != NULL && NxGfx_TextureWidth(sFinish) == width && NxGfx_TextureHeight(sFinish) == height
        && sFinishVignette == vignette)
    {
        free(sFinishMaking.pixels); /* one begun for another size */
        sFinishMaking.pixels = NULL;
        return true;
    }
    if (sFinishMaking.pixels == NULL || sFinishMaking.width != width || sFinishMaking.height != height
        || sFinishMaking.vignette != vignette)
    {
        free(sFinishMaking.pixels);
        sFinishMaking.pixels = malloc((size_t)width * height * 2);
        if (sFinishMaking.pixels == NULL)
            NxPlatform_Fatal("post: no memory for the finishing map");
        sFinishMaking.width = width, sFinishMaking.height = height, sFinishMaking.rows = 0;
        sFinishMaking.vignette = vignette;
    }
    end = sFinishMaking.rows + rows < height ? sFinishMaking.rows + rows : height;
    for (int y = sFinishMaking.rows; y < end; y++)
        for (int x = 0; x < width; x++)
        {
            uint8_t *p = sFinishMaking.pixels + ((size_t)y * width + x) * 2;
            float k = 1;
            uint32_t h = ((uint32_t)x * 1664525u) ^ ((uint32_t)y * 22695477u);

            if (vignette)
            {
                /* 1 - 0.38 smoothstep(0.35, 0.95, distance from the middle, in heights) */
                float dx = ((x + 0.5f) / width - 0.5f) * aspect, dy = (y + 0.5f) / height - 0.5f;
                float t = (sqrtf(dx * dx + dy * dy) - 0.35f) / 0.6f;
                t = t < 0 ? 0 : t > 1 ? 1 : t;
                k = 1 - 0.38f * t * t * (3 - 2 * t);
            }
            h = (h ^ (h >> 16)) * 0x45d9f3bu;
            h ^= h >> 16;
            p[0] = (uint8_t)(k * 255 + 0.5f);
            p[1] = (uint8_t)(h >> 24);
        }
    sFinishMaking.rows = end;
    if (end < height)
        return false;
    NxGfx_DestroyTexture(&sFinish);
    sFinish = NxGfx_CreateTexture(width, height, NXG_RG8, 1, 0, NXG_SAMPLE_NEAREST, 0);
    NxGfx_Upload(sFinish, 0, 0, 0, width, height, sFinishMaking.pixels, 0);
    free(sFinishMaking.pixels);
    sFinishMaking.pixels = NULL;
    sFinishVignette = vignette;
    return true;
}

static void MakeFinishMap(int width, int height, bool vignette)
{
    MakeFinishMapPart(width, height, vignette, height);
}

static void FreeTargets(void)
{
    NxGfx_DestroyTexture(&sSceneColour);
    NxGfx_DestroyTexture(&sSceneDepth);
    NxGfx_DestroyTexture(&sResolved);
    for (int i = 0; i < BLOOM_LEVELS; i++)
        NxGfx_DestroyTexture(&sBloom[i]);
}

static bool MakeTargets(int width, int height, int samples)
{
    bool implicit = samples > 0 && NxGfx_ImplicitMsaa();

    if (sResolved != NULL && width == sSceneWidth && height == sSceneHeight && samples == sSceneSamples)
        return true;
    FreeTargets();
    if (implicit)
    {
        /* Implicit MSAA resolves inside tile memory straight into a sampleable
         * 2D texture: no separate resolve copy or second full-res target needed. */
        sResolved = NxGfx_CreateTexture(width, height, NXG_RGBA8, 1, samples, NXG_SAMPLE_LINEAR,
                                        NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
    }
    else
    {
        sResolved = NxGfx_CreateTexture(width, height, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR,
                                        NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
        if (samples > 0)
            sSceneColour = NxGfx_CreateTexture(width, height, NXG_RGBA8, 1, samples, NXG_SAMPLE_NEAREST,
                                               NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
    }
    sSceneDepth = NxGfx_CreateTexture(width, height, NXG_DEPTH24, 1, samples, NXG_SAMPLE_NEAREST,
                                      NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
    for (int i = 0; i < BLOOM_LEVELS; i++)
    {
        sBloomWidth[i] = (width >> (i + 2)) > 1 ? width >> (i + 2) : 1;
        sBloomHeight[i] = (height >> (i + 2)) > 1 ? height >> (i + 2) : 1;
        sBloom[i] = NxGfx_CreateTexture(sBloomWidth[i], sBloomHeight[i], NXG_RG11B10F, 1, 0, NXG_SAMPLE_LINEAR,
                                        NXG_TEX_RENDER | NXG_TEX_COMPRESSED);
    }
    /* Composed with the bloom off too (times 0): no NaN left in it. */
    if (sBloom[0] != NULL)
    {
        NxGfx_SetTarget(sBloom[0], NULL);
        NxGfx_ClearColour(0, 0, 0, 1);
    }
    sSceneWidth = width, sSceneHeight = height, sSceneSamples = samples;
    if (sResolved == NULL || sSceneDepth == NULL || (!implicit && samples > 0 && sSceneColour == NULL))
    {
        NxLog_Write(NX_LOG_ERROR, "post: scene target %dx%d x%d not made", width, height, samples);
        return false;
    }
    NxLog_Write(NX_LOG_VIDEO, "post: scene %dx%d, %d samples", width, height, samples);
    NxPlatform_LogMemory("render targets");
    return true;
}

void NxPost_SceneSize(int outWidth, int outHeight, int *width, int *height, int *samples)
{
    static const int kHeights[NX_RES_COUNT] = {0, 720, 900, 1080};
    static const int kSamples[NX_AA_COUNT] = {0, 4}; /* no 2x: Ryujinx resolves it at half width */
#ifdef __SWITCH__
    int h = kHeights[gNxSettings.resolution] ? kHeights[gNxSettings.resolution] : outHeight;
#elif defined(__ANDROID__)
    /* The chosen size is the scene's shorter side (phones turn either way),
     * never above the screen's. */
    int shorter = outWidth < outHeight ? outWidth : outHeight, want = kHeights[gNxSettings.resolution];
    int h = want != 0 && want < shorter ? (int)((float)outHeight * want / shorter + 0.5f) : outHeight;
#else
    int h = outHeight; /* the picture's size is the chosen one (NxSettings.screenWidth) */
    (void)kHeights;
#endif

    *samples = kSamples[gNxSettings.antialias];
    if (gNxLowMemory)
        h = h > 720 ? 720 : h, *samples = 0;
    {
        /* Smaller where the machine does not keep up (NxSettings_SceneScale),
         * its shorter side never under 360. */
        float scale = NxSettings_SceneScale();
        int shortest = outWidth < outHeight ? (int)((float)h * outWidth / outHeight) : h;

        if (scale < 1 && shortest > 360)
        {
            if (shortest * scale < 360)
                scale = 360.0f / shortest;
            h = ((int)(h * scale + 0.5f) + 1) & ~1;
        }
    }
    *width = (int)((float)h * outWidth / outHeight + 0.5f);
    *height = h;
}

/* Reuse the scene depth before the board clears it, when sample counts match. */
NxGfxTexture *NxPost_CacheDepth(int width, int height)
{
    return sSceneSamples == 0 && width == sSceneWidth && height == sSceneHeight ? sSceneDepth : NULL;
}

void NxPost_BeginScene(int width, int height, int samples, int partWidth, int partHeight)
{
    if (!MakeTargets(width, height, samples))
        MakeTargets(width, height, 0);
    sPartWidth = partWidth < width ? partWidth : width, sPartHeight = partHeight < height ? partHeight : height;
    NxGfx_SetTarget(sSceneColour ? sSceneColour : sResolved, sSceneDepth);
    if (sPartWidth < width || sPartHeight < height)
        NxGfx_Viewport(0, 0, sPartWidth, sPartHeight);
}

void NxPost_PrepareScene(int width, int height, int samples)
{
    if (!MakeTargets(width, height, samples))
        MakeTargets(width, height, 0);
}

bool NxPost_PrepareFinish(int outWidth, int outHeight)
{
    return MakeFinishMapPart(outWidth, outHeight, gNxSettings.vignette != 0, (outHeight + 7) / 8);
}

/* The scene's part for the shaders that read it. What is past it is not the
 * picture's: nothing is read beyond the middle of its last pixels. */
static void ScenePart(float part[4])
{
    bool whole = sPartWidth == sSceneWidth && sPartHeight == sSceneHeight;

    part[0] = (float)sPartWidth / sSceneWidth, part[1] = (float)sPartHeight / sSceneHeight;
    part[2] = whole ? 1 : (sPartWidth - 0.5f) / sSceneWidth, part[3] = whole ? 1 : (sPartHeight - 0.5f) / sSceneHeight;
}

void NxPost_EndScene(NxGfxTexture *target)
{
    static const float kBloom[NX_BLOOM_COUNT] = {0, 0.55f, 1.0f};
    float strength = kBloom[gNxSettings.bloom];
    struct
    {
        float texel[2], threshold, scale, part[4];
    } down;
    struct
    {
        float texel[2], pad[2];
    } up;
    struct
    {
        float bloomStrength, pad[3], part[4];
    } compose = {.bloomStrength = strength};
    NxGfxState opaque = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_OFF), add = NXG_STATE(NXG_BLEND_ADD, NXG_DEPTH_OFF);

    /* Nothing reads the scene's depth after this. */
    NxGfx_Discard(false, true);
    if (sSceneColour != NULL)
        NxGfx_Resolve(sSceneColour, sResolved);
    if (strength > 0)
    {
        NxGfx_SetProgram(NXG_PROG_POST_DOWN);
        NxGfx_SetState(&opaque);
        for (int i = 0; i < BLOOM_LEVELS; i++)
        {
            int sw = i == 0 ? sSceneWidth : sBloomWidth[i - 1], sh = i == 0 ? sSceneHeight : sBloomHeight[i - 1];
            NxGfx_SetTarget(sBloom[i], NULL);
            NxGfx_Discard(true, false); /* drawn whole */
            NxGfx_BindTexture(0, i == 0 ? sResolved : sBloom[i - 1]);
            /* The first level spans four scene pixels: its taps two apart. */
            down.texel[0] = (i == 0 ? 2.0f : 1.0f) / sw, down.texel[1] = (i == 0 ? 2.0f : 1.0f) / sh;
            down.threshold = i == 0 ? 1.0f : 0;
            down.scale = i == 0 ? 1 / NX_SCENE_SCALE : 1;
            if (i == 0)
                ScenePart(down.part);
            else
                down.part[0] = down.part[1] = down.part[2] = down.part[3] = 1;
            NxGfx_SetUniforms(&down, sizeof(down));
            NxGfx_DrawQuad();
        }
        NxGfx_SetProgram(NXG_PROG_POST_UP);
        NxGfx_SetState(&add);
        for (int i = BLOOM_LEVELS - 1; i > 0; i--)
        {
            NxGfx_SetTarget(sBloom[i - 1], NULL);
            NxGfx_BindTexture(0, sBloom[i]);
            up.texel[0] = 1.0f / sBloomWidth[i], up.texel[1] = 1.0f / sBloomHeight[i];
            up.pad[0] = up.pad[1] = 0;
            NxGfx_SetUniforms(&up, sizeof(up));
            NxGfx_DrawQuad();
        }
    }
    /* Before the pass is set up: making a texture is not part of one. */
    MakeFinishMap(NxGfx_TextureWidth(target), NxGfx_TextureHeight(target), gNxSettings.vignette != 0);
    NxGfx_SetTarget(target, NULL);
    NxGfx_Discard(true, false); /* drawn whole */
    NxGfx_SetProgram(NXG_PROG_POST_COMPOSE0 + gNxSettings.grade);
    NxGfx_SetState(&opaque);
    NxGfx_BindTexture(0, sResolved);
    NxGfx_BindTexture(1, sBloom[0]);
    NxGfx_BindTexture(2, sFinish);
    ScenePart(compose.part);
    NxGfx_SetUniforms(&compose, sizeof(compose));
    NxGfx_DrawQuad();
}

void NxPost_Shutdown(void)
{
    FreeTargets();
    NxGfx_DestroyTexture(&sFinish);
    free(sFinishMaking.pixels);
    sFinishMaking.pixels = NULL;
}
