/*
 * The frontend's drawing (fe_draw.h): the vector art in one static buffer,
 * drawn with an affine transform per draw into a multisampled target.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

#include "fe_art.h"
#include "fe_draw.h"
#include "fe_font.h"
#include "fe_font_zh.h"
#include "fe_text.h"
#include "nx_platform.h"

#define SAMPLES 4

/* The part of design space on screen. */
typedef struct
{
    float x0, y0, x1, y1;
} FeView;

static NxGfxBuffer *sArt;
static NxGfxTexture *sWhite; /* bound where a program samples but draws no picture */
enum { FONT_BLACK, FONT_BOLD, FONT_ZH_BLACK, FONT_ZH_BOLD, FONT_ZH_NAME, FONT_COUNT };
static const FeFontData *const kFonts[FONT_COUNT] = {&kFeBlack, &kFeBold, &kFeZhBlack, &kFeZhBold, &kFeZhName};
static NxGfxTexture *sFontTex[FONT_COUNT];
static NxGfxTexture *sTarget;
/* The frame's picture: sTarget, or the caller's (FeDraw_BeginOn). */
static NxGfxTexture *sFrame;
/* A group (FeDraw_BeginGroup): drawn in sGroup, copied to sGroupFlat (see
 * sScene), then laid over the target it interrupted (its size: sGroupW x
 * sGroupH). */
static NxGfxTexture *sGroup, *sGroupFlat;
static int sGroupW, sGroupH;
/* The part of it drawn on (FeDraw_BeginGroupIn), in the target's pixels as
 * NxGfx_Scissor takes them: the rest is neither cleared, copied nor laid. */
static struct
{
    int x, y, w, h;
} sGroupPart;
/* The scene (FeDraw_BeginScene): the design area alone, at its size on the
 * screen, copied to its place at the end. The blur reads sBlur: the scene
 * at half size (copied too: in Ryujinx a texture the GPU drew into reads
 * stale where the 2D engine's copies don't) with the few mip levels it needs. What surrounds the scene
 * is worked out small (sAmbient: an eighth of the screen) and stretched. */
static NxGfxTexture *sScene, *sBlur, *sAmbient;
static int sSceneW, sSceneH, sAmbientW, sAmbientH;
static float sSceneBlur; /* the mip level the surroundings read */
/* Where drawing goes outside a group, and its size. */
static NxGfxTexture *sCurrent;
static int sCurrentW, sCurrentH;
static float sDesignW, sDesignH;
static int sTargetW, sTargetH;
static int sWidth, sHeight;
static FeView sView;
/* Design space to clip space: x' = sx * x + tx, y' = sy * y + ty. */
static float sSx, sSy, sTx, sTy;
/* The frame's view and transform, kept while a scene is drawn. */
static FeView sFrameView;
static float sFrameSx, sFrameSy, sFrameTx, sFrameTy;

typedef struct
{
    float row0[4], row1[4], tint[4], extra[4], sheen[4];
} Uniforms;

static const NxGfxLayout kArtLayout = {2,
                                       {{0, 2, NXG_ATTR_FLOAT, 0, 0}, {1, 4, NXG_ATTR_UNORM8, 0, 8}},
                                       {FE_ART_VERTEX_SIZE, 0},
                                       {false, false}};
static const NxGfxLayout kImageLayout = {2,
                                         {{0, 2, NXG_ATTR_FLOAT, 0, 0}, {1, 2, NXG_ATTR_FLOAT, 0, 8}},
                                         {16, 0},
                                         {false, false}};

#ifdef NX_IOS
/* What the panels over a game are drawn with, ready before the first (NxGfx_Warm). */
static void WarmPrograms(void)
{
    static const uint8_t kBoxes[] = {NXG_PROG_FE_BOX, NXG_PROG_FE_SHADOW};
    static const uint8_t kImages[] = {NXG_PROG_FE_GROUP, NXG_PROG_FE_SPRITE, NXG_PROG_FE_TEXT};
    static const NxGfxLayout box = {1, {{0, 2, NXG_ATTR_FLOAT, 0, 0}}, {8, 0}, {false, false}}; /* kBoxLayout */

    NxGfx_Warm(NXG_PROG_FE_VECTOR, &kArtLayout, NXG_BLEND_ALPHA, 15, true, false);
    for (unsigned i = 0; i < sizeof(kBoxes); i++)
        NxGfx_Warm(kBoxes[i], &box, NXG_BLEND_PREMUL, 15, true, false);
    for (unsigned i = 0; i < sizeof(kImages); i++)
        NxGfx_Warm(kImages[i], &kImageLayout, NXG_BLEND_PREMUL, 15, true, false);
}
#endif

bool FeDraw_Init(void)
{
    static const uint32_t kWhitePixel = 0xffffffff;

#ifdef NX_IOS
    WarmPrograms();
#endif
    sWhite = NxGfx_CreateTexture(1, 1, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, 0);
    if (sWhite == NULL)
        return false;
    NxGfx_Upload(sWhite, 0, 0, 0, 1, 1, &kWhitePixel, 4);
    if (gFeArtVertexCount == 0) /* no art drawn yet */
        return true;
    sArt = NxGfx_CreateBuffer(gFeArtVertices, (size_t)gFeArtVertexCount * FE_ART_VERTEX_SIZE);
    return sArt != NULL;
}

void FeDraw_Shutdown(void)
{
    NxGfx_DestroyBuffer(&sArt);
    NxGfx_DestroyTexture(&sWhite);
    for (int i = 0; i < FONT_COUNT; i++)
        NxGfx_DestroyTexture(&sFontTex[i]);
    NxGfx_DestroyTexture(&sTarget);
    NxGfx_DestroyTexture(&sGroup);
    NxGfx_DestroyTexture(&sGroupFlat);
    NxGfx_DestroyTexture(&sScene);
    NxGfx_DestroyTexture(&sBlur);
    NxGfx_DestroyTexture(&sAmbient);
}

/* The view (design units) mapped on the whole target. */
static void SetView(FeView view)
{
    sView = view;
    /* Design y grows down, clip y up (as nx_menu.c's quads). */
    sSx = 2 / (sView.x1 - sView.x0), sTx = -1 - sView.x0 * sSx;
    sSy = -2 / (sView.y1 - sView.y0), sTy = 1 - sView.y0 * sSy;
}

static void BeginFrame(NxGfxTexture *frame, int width, int height, float designW, float designH, bool clear)
{
    float scale = fminf(width / designW, height / designH);
    float halfW = width / scale / 2, halfH = height / scale / 2;

    if (sWidth != width || sHeight != height)
    {
        /* Made again at the new size when next used. */
        NxGfx_DestroyTexture(&sScene);
        NxGfx_DestroyTexture(&sBlur);
        NxGfx_DestroyTexture(&sAmbient);
    }
    sWidth = width, sHeight = height;
    SetView((FeView){designW / 2 - halfW, designH / 2 - halfH, designW / 2 + halfW, designH / 2 + halfH});
    sDesignW = designW, sDesignH = designH;
    sFrame = sCurrent = frame;
    sCurrentW = width, sCurrentH = height;
    NxGfx_SetTarget(frame, NULL);
    if (clear)
        NxGfx_ClearColour(0, 0, 0, 1);
}

void FeDraw_Begin(int width, int height, float designW, float designH)
{
    if (sTarget == NULL || sTargetW != width || sTargetH != height)
    {
        NxGfx_DestroyTexture(&sTarget);
        sTarget = NxGfx_CreateTexture(width, height, NXG_RGBA8, 1, SAMPLES, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
        if (sTarget == NULL)
            NxPlatform_Fatal("frontend: no multisampled target");
        sTargetW = width, sTargetH = height;
    }
    BeginFrame(sTarget, width, height, designW, designH, true);
}

void FeDraw_BeginOn(NxGfxTexture *out, int width, int height, float designW, float designH)
{
    BeginFrame(out, width, height, designW, designH, true);
}

void FeDraw_BeginOver(NxGfxTexture *out, int width, int height, float designW, float designH)
{
    BeginFrame(out, width, height, designW, designH, false);
}

void FeDraw_Above(float above)
{
    SetView((FeView){sView.x0, -above, sView.x1, sView.y1 - sView.y0 - above});
}

static void SetUniforms(const float m[6], FeTint tint)
{
    /* clip = S * m * p, m as SVG's matrix(a, b, c, d, e, f). */
    Uniforms u = {{sSx * m[0], sSx * m[2], sSx * m[4] + sTx, 0},
                  {sSy * m[1], sSy * m[3], sSy * m[5] + sTy, 0},
                  {tint.mul[0], tint.mul[1], tint.mul[2], tint.white},
                  {tint.alpha, 0, 0, 0},
                  /* The sheen's function in art units: u(m p). */
                  {tint.sheen[0] * m[0] + tint.sheen[1] * m[1], tint.sheen[0] * m[2] + tint.sheen[1] * m[3],
                   tint.sheen[0] * m[4] + tint.sheen[1] * m[5] + tint.sheen[2], tint.sheen[3]}};
    NxGfx_SetUniforms(&u, sizeof(u));
}

void FeDraw_Art(int art, const float m[6], FeTint tint)
{
    const FeArtAsset *a;
    NxGfxState state = NXG_STATE(NXG_BLEND_ALPHA, NXG_DEPTH_OFF);
    NxGfxData stream = {sArt, 0};

    if (art < 0 || art >= FE_ART_COUNT || tint.alpha <= 0)
        return;
    a = &gFeArtAssets[art];
    if (a->count == 0)
        return;
    NxGfx_SetProgram(NXG_PROG_FE_VECTOR);
    NxGfx_SetState(&state);
    SetUniforms(m, tint);
    NxGfx_Draw(&kArtLayout, &stream, NXG_TRIANGLES, a->first, a->count, 1);
}

void FeDraw_ArtAt(int art, float x, float y, float sx, float sy, FeTint tint)
{
    float m[6] = {sx, 0, 0, sy, x, y};
    FeDraw_Art(art, m, tint);
}

/* The first copy at or left of/above the view's edge, x + k * repeat. */
static float FirstRepeat(float x, float repeat, float edge, float size)
{
    return x + floorf((edge - size - x) / repeat + 1) * repeat - repeat;
}

void FeDraw_ArtWrapped(int art, float x, float y, float repeatW, float repeatH, FeTint tint)
{
    const FeArtAsset *a;

    if (art < 0 || art >= FE_ART_COUNT)
        return;
    a = &gFeArtAssets[art];
    /* The art's own box (its viewBox) is one period of the repeat. */
    for (float cy = FirstRepeat(y, repeatH, sView.y0, a->view[3]); cy < sView.y1; cy += repeatH)
        for (float cx = FirstRepeat(x, repeatW, sView.x0, a->view[2]); cx < sView.x1; cx += repeatW)
            FeDraw_ArtAt(art, cx, cy, 1, 1, tint);
}

void FeDraw_Image(NxGfxTexture *texture, float x, float y, float w, float h, FeTint tint)
{
    float v[24] = {x, y, 0, 0, x + w, y, 1, 0, x + w, y + h, 1, 1, x, y, 0, 0, x + w, y + h, 1, 1, x, y + h, 0, 1};
    float m[6] = {1, 0, 0, 1, 0, 0};
    NxGfxState state = NXG_STATE(NXG_BLEND_ALPHA, NXG_DEPTH_OFF);
    NxGfxData stream;

    if (texture == NULL || tint.alpha <= 0)
        return;
    stream = NxGfx_Transient(v, sizeof(v), NULL);
    NxGfx_SetProgram(NXG_PROG_FE_IMAGE);
    NxGfx_SetState(&state);
    SetUniforms(m, tint);
    NxGfx_BindTexture(0, texture);
    NxGfx_Draw(&kImageLayout, &stream, NXG_TRIANGLES, 0, 6, 1);
}

void FeDraw_Indexed(NxGfxTexture *index, NxGfxTexture *palette, float x, float y, float w, float h, FeTint tint)
{
    float v[24] = {x, y, 0, 0, x + w, y, 1, 0, x + w, y + h, 1, 1, x, y, 0, 0, x + w, y + h, 1, 1, x, y + h, 0, 1};
    float m[6] = {1, 0, 0, 1, 0, 0};
    NxGfxState state = NXG_STATE(NXG_BLEND_ALPHA, NXG_DEPTH_OFF);
    NxGfxData stream;

    if (index == NULL || palette == NULL || tint.alpha <= 0)
        return;
    stream = NxGfx_Transient(v, sizeof(v), NULL);
    NxGfx_SetProgram(NXG_PROG_FE_INDEXED);
    NxGfx_SetState(&state);
    SetUniforms(m, tint);
    NxGfx_BindTexture(0, index);
    NxGfx_BindTexture(1, palette);
    NxGfx_Draw(&kImageLayout, &stream, NXG_TRIANGLES, 0, 6, 1);
}

void FeDraw_IndexedRepeated(NxGfxTexture *index, NxGfxTexture *palette, float x, float y, float w, float h,
                            float periodW, float periodH, FeTint tint)
{
    for (float cy = FirstRepeat(y, periodH, sView.y0, h); cy < sView.y1; cy += periodH)
        for (float cx = FirstRepeat(x, periodW, sView.x0, w); cx < sView.x1; cx += periodW)
            FeDraw_Indexed(index, palette, cx, cy, w, h, tint);
}

void FeDraw_Fill(float r, float g, float b, float a)
{
    static const unsigned char kWhite[4] = {255, 255, 255, 255};
    float m[6] = {1, 0, 0, 1, 0, 0};
    unsigned char v[6 * FE_ART_VERTEX_SIZE];
    float corners[6][2] = {{sView.x0, sView.y0}, {sView.x1, sView.y0}, {sView.x1, sView.y1},
                           {sView.x0, sView.y0}, {sView.x1, sView.y1}, {sView.x0, sView.y1}};
    NxGfxState state = NXG_STATE(NXG_BLEND_ALPHA, NXG_DEPTH_OFF);
    NxGfxData stream;

    if (a <= 0)
        return;
    for (int i = 0; i < 6; i++)
    {
        memcpy(v + i * FE_ART_VERTEX_SIZE, corners[i], 8);
        memcpy(v + i * FE_ART_VERTEX_SIZE + 8, kWhite, 4);
    }
    stream = NxGfx_Transient(v, sizeof(v), NULL);
    NxGfx_SetProgram(NXG_PROG_FE_VECTOR);
    NxGfx_SetState(&state);
    SetUniforms(m, (FeTint){{r, g, b}, 0, a, {0, 0, 0, 0}});
    NxGfx_Draw(&kArtLayout, &stream, NXG_TRIANGLES, 0, 6, 1);
}

/* Design space to clip space to the target's pixels, y up (GL's convention,
 * which the deko3d backend follows): a rectangle's first pixel and size. */
static void PixelRect(float x0, float y0, float x1, float y1, int out[4])
{
    int w = sCurrentW, h = sCurrentH; /* (a group is the size of the target it interrupted) */
    float cx0 = sSx * x0 + sTx, cx1 = sSx * x1 + sTx, cyTop = sSy * y0 + sTy, cyBottom = sSy * y1 + sTy;
    int px0 = (int)floorf((cx0 + 1) / 2 * w), px1 = (int)ceilf((cx1 + 1) / 2 * w);
    int py0 = (int)floorf((cyBottom + 1) / 2 * h), py1 = (int)ceilf((cyTop + 1) / 2 * h);

    out[0] = px0, out[1] = py0;
    out[2] = px1 > px0 ? px1 - px0 : 0, out[3] = py1 > py0 ? py1 - py0 : 0;
}

void FeDraw_Clip(bool on, float x0, float y0, float x1, float y1)
{
    int r[4];

    if (!on)
    {
        NxGfx_Scissor(false, 0, 0, 0, 0);
        return;
    }
    PixelRect(x0, y0, x1, y1, r);
    NxGfx_Scissor(true, r[0], r[1], r[2], r[3]);
}

void FeDraw_BeginGroup(void)
{
    FeDraw_BeginGroupIn(sView.x0, sView.y0, sView.x1, sView.y1);
}

void FeDraw_BeginGroupIn(float x0, float y0, float x1, float y1)
{
    int r[4], right, top;

    /* A pixel more each way, and within the target. */
    PixelRect(x0, y0, x1, y1, r);
    right = r[0] + r[2] + 1, top = r[1] + r[3] + 1;
    sGroupPart.x = r[0] > 1 ? r[0] - 1 : 0, sGroupPart.y = r[1] > 1 ? r[1] - 1 : 0;
    sGroupPart.w = (right < sCurrentW ? right : sCurrentW) - sGroupPart.x;
    sGroupPart.h = (top < sCurrentH ? top : sCurrentH) - sGroupPart.y;
    if (sGroupPart.w < 0 || sGroupPart.h < 0)
        sGroupPart.w = sGroupPart.h = 0; /* (off the target: nothing) */
    /* Single-sampled: groups are pictures in a scene (textured quads). */
    if (sGroup == NULL || sGroupW != sCurrentW || sGroupH != sCurrentH)
    {
        NxGfx_DestroyTexture(&sGroup);
        NxGfx_DestroyTexture(&sGroupFlat);
        sGroup = NxGfx_CreateTexture(sCurrentW, sCurrentH, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, NXG_TEX_RENDER);
        sGroupFlat = NxGfx_CreateTexture(sCurrentW, sCurrentH, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, NXG_TEX_RENDER);
        if (sGroup == NULL || sGroupFlat == NULL)
            NxPlatform_Fatal("frontend: no group target");
        sGroupW = sCurrentW, sGroupH = sCurrentH;
    }
    NxGfx_SetTarget(sGroup, NULL);
    NxGfx_Scissor(true, sGroupPart.x, sGroupPart.y, sGroupPart.w, sGroupPart.h);
    /* Drawn with alpha blending over clear black, the target ends up with
     * premultiplied colour, its alpha the group's coverage. */
    NxGfx_ClearColour(0, 0, 0, 0);
}

void FeDraw_EndGroup(float alpha)
{
    float v[24] = {sView.x0, sView.y0, 0, 0, sView.x1, sView.y0, 0, 0, sView.x1, sView.y1, 0, 0,
                   sView.x0, sView.y0, 0, 0, sView.x1, sView.y1, 0, 0, sView.x0, sView.y1, 0, 0};
    NxGfxState state = NXG_STATE(NXG_BLEND_PREMUL, NXG_DEPTH_OFF);
    NxGfxData stream;
    Uniforms u;

    NxGfx_SetTarget(sCurrent, NULL);
    if (alpha <= 0 || sGroupPart.w == 0 || sGroupPart.h == 0)
        return;
    NxGfx_CopyPart(sGroup, sGroupFlat, sGroupPart.x, sGroupPart.y, sGroupPart.w, sGroupPart.h);
    NxGfx_Scissor(true, sGroupPart.x, sGroupPart.y, sGroupPart.w, sGroupPart.h);
    stream = NxGfx_Transient(v, sizeof(v), NULL);
    NxGfx_SetProgram(NXG_PROG_FE_GROUP);
    NxGfx_SetState(&state);
    u = (Uniforms){{sSx, 0, sTx, 0}, {0, sSy, sTy, 0}, {1, 1, 1, 0}, {alpha, 1.0f / sGroupW, 1.0f / sGroupH, 0},
                   {0, 0, 0, 0}};
    NxGfx_SetUniforms(&u, sizeof(u));
    NxGfx_BindTexture(0, sGroupFlat);
    NxGfx_Draw(&kImageLayout, &stream, NXG_TRIANGLES, 0, 6, 1);
    NxGfx_Scissor(false, 0, 0, 0, 0);
}

void FeDraw_BeginScene(void)
{
    float fit = fminf(sWidth / sDesignW, sHeight / sDesignH);
    int w = (int)lroundf(sDesignW * fit), h = (int)lroundf(sDesignH * fit);

    if (sScene == NULL || sSceneW != w || sSceneH != h)
    {
        /* The blur: about a fortieth of the screen's shorter side, as a mip
         * level of the scene (one less in sBlur, at half size); levels made
         * up to the one above it (trilinear). */
        int levels = 1, bw = w / 2 > 0 ? w / 2 : 1, bh = h / 2 > 0 ? h / 2 : 1;
        sSceneBlur = log2f(fmaxf(fminf((float)sWidth, (float)sHeight) / 40, 1));
        while ((float)(levels - 1) < sSceneBlur && (bw >> levels) > 0 && (bh >> levels) > 0)
            levels++;
        NxGfx_DestroyTexture(&sScene);
        NxGfx_DestroyTexture(&sBlur);
        sScene = NxGfx_CreateTexture(w, h, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
        sBlur = NxGfx_CreateTexture(bw, bh, NXG_RGBA8, levels, 0, NXG_SAMPLE_MIPMAPS, NXG_TEX_RENDER);
        if (sScene == NULL || sBlur == NULL)
            NxPlatform_Fatal("frontend: no scene target");
        sSceneW = w, sSceneH = h;
    }
    sFrameView = sView, sFrameSx = sSx, sFrameSy = sSy, sFrameTx = sTx, sFrameTy = sTy;
    SetView((FeView){0, 0, sDesignW, sDesignH});
    sCurrent = sScene;
    sCurrentW = w, sCurrentH = h;
    NxGfx_SetTarget(sScene, NULL);
    NxGfx_ClearColour(0, 0, 0, 1);
}

/* A rectangle of design space, drawn with the program bound, as two
 * triangles of fe_image's layout (its texture coordinates unused). */
static void DesignQuad(float x0, float y0, float x1, float y1, NxGfxTexture *texture, const Uniforms *u)
{
    float v[24] = {x0, y0, 0, 0, x1, y0, 0, 0, x1, y1, 0, 0, x0, y0, 0, 0, x1, y1, 0, 0, x0, y1, 0, 0};
    NxGfxData stream = NxGfx_Transient(v, sizeof(v), NULL);
    NxGfx_SetUniforms(u, sizeof(*u));
    NxGfx_BindTexture(0, texture);
    NxGfx_Draw(&kImageLayout, &stream, NXG_TRIANGLES, 0, 6, 1);
}

void FeDraw_EndScene(float brightness)
{
    NxGfxState opaque = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_OFF);
    float fit = fminf(sWidth / sDesignW, sHeight / sDesignH);
    float cover = fmaxf(sWidth / sDesignW, sHeight / sDesignH);
    /* fe_ambient.frag: the scene's size, the cover scale, the blur level;
     * brightness, the screen's size; this target's pixels to the screen's. */
    Uniforms u = {{0}, {0}, {(float)sSceneW, (float)sSceneH, fit / cover, sSceneBlur},
                  {brightness, (float)sWidth, (float)sHeight, 0}, {0, 0, 0, 0}};

    sView = sFrameView, sSx = sFrameSx, sSy = sFrameSy, sTx = sFrameTx, sTy = sFrameTy;
    u.row0[0] = sSx, u.row0[2] = sTx, u.row1[1] = sSy, u.row1[2] = sTy;
    NxGfx_SetState(&opaque);
    if (brightness <= 0)
    {
        NxGfx_SetTarget(sFrame, NULL);
        NxGfx_ClearColour(0, 0, 0, 1);
    }
    else if (sView.x0 < 0 || sView.y0 < 0)
    {
        /* The surroundings: blurred at an eighth of the screen's size (the
         * blur is wider than that), then stretched over it. */
        int aw = (sWidth + 7) / 8, ah = (sHeight + 7) / 8;
        Uniforms copy = {{sSx, 0, sTx, 0}, {0, sSy, sTy, 0}, {1, 1, 1, 0}, {1, 1.0f / sWidth, 1.0f / sHeight, 0},
                         {0, 0, 0, 0}};
        if (sAmbient == NULL || sAmbientW != aw || sAmbientH != ah)
        {
            NxGfx_DestroyTexture(&sAmbient);
            sAmbient = NxGfx_CreateTexture(aw, ah, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
            if (sAmbient == NULL)
                NxPlatform_Fatal("frontend: no ambient target");
            sAmbientW = aw, sAmbientH = ah;
        }
        NxGfx_Copy(sScene, sBlur, 0, 0, 0, 0);
        NxGfx_GenerateMipmaps(sBlur);
        NxGfx_SetTarget(sAmbient, NULL);
        NxGfx_SetState(&opaque);
        NxGfx_SetProgram(NXG_PROG_FE_AMBIENT);
        u.sheen[0] = (float)sWidth / aw, u.sheen[1] = (float)sHeight / ah;
        DesignQuad(sView.x0, sView.y0, sView.x1, sView.y1, sBlur, &u);
        NxGfx_SetTarget(sFrame, NULL);
        NxGfx_SetState(&opaque);
        NxGfx_SetProgram(NXG_PROG_FE_GROUP);
        DesignQuad(sView.x0, sView.y0, sView.x1, sView.y1, sAmbient, &copy);
    }
    else
        NxGfx_SetTarget(sFrame, NULL);
    sCurrent = sFrame;
    sCurrentW = sWidth, sCurrentH = sHeight;
    /* The scene where it is, centred: the same pixels, copied (the 2D
     * engine on the Switch; Ryujinx samples the GPU-drawn scene stale). */
    NxGfx_Copy(sScene, sFrame, (sWidth - sSceneW) / 2, (sHeight - sSceneH) / 2, sSceneW, sSceneH);
}

void FeDraw_End(NxGfxTexture *out)
{
    if (sFrame == sTarget)
        NxGfx_Resolve(sTarget, out);
}

void FeDraw_TurnedToScreen(NxGfxTexture *picture, int width, int height, int turns, int screenW, int screenH,
                           float x, float y, float scale)
{
    /* Two triangles over the picture, its pixels as positions; the texture
     * read the way NxGfx_BlitToScreen reads it (its first row the bottom). */
    float w = (float)width, h = (float)height;
    float v[24] = {0, 0, 0, 1, w, 0, 1, 1, w, h, 1, 0, 0, 0, 0, 1, w, h, 1, 0, 0, h, 0, 0};
    NxGfxState opaque = NXG_STATE(NXG_BLEND_NONE, NXG_DEPTH_OFF);
    FeView view = sView;
    float sx = sSx, sy = sSy, tx = sTx, ty = sTy, m[6];
    NxGfxData stream;
    Uniforms u;

    /* Picture pixels to screen pixels: a quarter turn clockwise puts its
     * top on the screen's right, three on its left. */
    if (turns == 1)
        m[0] = 0, m[1] = scale, m[2] = -scale, m[3] = 0, m[4] = x + h * scale, m[5] = y;
    else
        m[0] = 0, m[1] = -scale, m[2] = scale, m[3] = 0, m[4] = x, m[5] = y + w * scale;
    NxGfx_SetScreenTarget();
    if (x > 0.25f || y > 0.25f) /* (half a pixel short: a column to clear) */
        NxGfx_ClearColour(0, 0, 0, 1);
    else
        NxGfx_Discard(true, false);
    SetView((FeView){0, 0, (float)screenW, (float)screenH});
    u = (Uniforms){{sSx * m[0], sSx * m[2], sSx * m[4] + sTx, 0},
                   {sSy * m[1], sSy * m[3], sSy * m[5] + sTy, 0},
                   {1, 1, 1, 0},
                   {1, 0, 0, 0},
                   {0, 0, 0, 0}};
    stream = NxGfx_Transient(v, sizeof(v), NULL);
    NxGfx_SetProgram(NXG_PROG_FE_SPRITE);
    NxGfx_SetState(&opaque);
    NxGfx_SetUniforms(&u, sizeof(u));
    NxGfx_BindTexture(0, picture);
    NxGfx_Draw(&kImageLayout, &stream, NXG_TRIANGLES, 0, 6, 1);
    sView = view, sSx = sx, sSy = sy, sTx = tx, sTy = ty;
}

/* ---- for the menus ---- */

typedef struct
{
    float row0[4], row1[4], size[4], top[4], bottom[4], border[4], mode[4], uv[4], extra[4];
} BoxUniforms;

static const NxGfxLayout kBoxLayout = {1, {{0, 2, NXG_ATTR_FLOAT, 0, 0}}, {8, 0}, {false, false}};

void FeDraw_Tris(const FeVertex *v, int count, const float m[6], float alpha)
{
    NxGfxState state = NXG_STATE(NXG_BLEND_ALPHA, NXG_DEPTH_OFF);
    NxGfxData stream;

    if (count < 3 || alpha <= 0)
        return;
    _Static_assert(sizeof(FeVertex) == FE_ART_VERTEX_SIZE, "FeVertex is the art's vertex");
    stream = NxGfx_Transient(v, (size_t)count * sizeof(FeVertex), NULL);
    NxGfx_SetProgram(NXG_PROG_FE_VECTOR);
    NxGfx_SetState(&state);
    SetUniforms(m, (FeTint){{1, 1, 1}, 0, alpha, {0, 0, 0, 0}});
    NxGfx_Draw(&kArtLayout, &stream, NXG_TRIANGLES, 0, (unsigned)count, 1);
}

static void BoxDraw(int program, const float m[6], float w, float h, float pad, BoxUniforms *u)
{
    float x0 = -w / 2 - pad, y0 = -h / 2 - pad, x1 = w / 2 + pad, y1 = h / 2 + pad;
    float v[12] = {x0, y0, x1, y0, x1, y1, x0, y0, x1, y1, x0, y1};
    NxGfxState state = NXG_STATE(NXG_BLEND_PREMUL, NXG_DEPTH_OFF);
    NxGfxData stream = NxGfx_Transient(v, sizeof(v), NULL);

    u->row0[0] = sSx * m[0], u->row0[1] = sSx * m[2], u->row0[2] = sSx * m[4] + sTx;
    u->row1[0] = sSy * m[1], u->row1[1] = sSy * m[3], u->row1[2] = sSy * m[5] + sTy;
    NxGfx_SetProgram(program);
    NxGfx_SetState(&state);
    NxGfx_SetUniforms(u, sizeof(*u));
    NxGfx_Draw(&kBoxLayout, &stream, NXG_TRIANGLES, 0, 6, 1);
}

void FeDraw_Box(const float m[6], float w, float h, const FeBox *box, float alpha)
{
    BoxUniforms u;

    if (alpha <= 0)
        return;
    memset(&u, 0, sizeof(u));
    u.size[0] = w / 2, u.size[1] = h / 2, u.size[2] = fminf(box->radius, fminf(w, h) / 2);
    u.size[3] = box->borderWidth;
    memcpy(u.top, box->top, sizeof(u.top));
    memcpy(u.bottom, box->bottom, sizeof(u.bottom));
    memcpy(u.border, box->border, sizeof(u.border));
    u.mode[1] = box->cutout, u.mode[2] = box->darken, u.mode[3] = box->picture != NULL;
    memcpy(u.uv, box->uv, sizeof(u.uv));
    u.extra[0] = alpha;
    NxGfx_BindTexture(0, box->picture != NULL ? box->picture : sWhite);
    BoxDraw(NXG_PROG_FE_BOX, m, w, h, 2, &u);
}

void FeDraw_BoxShadow(const float m[6], float w, float h, float radius, float blur, const float colour[4])
{
    BoxUniforms u;

    if (colour[3] <= 0)
        return;
    memset(&u, 0, sizeof(u));
    u.size[0] = w / 2, u.size[1] = h / 2, u.size[2] = fminf(radius, fminf(w, h) / 2);
    memcpy(u.top, colour, sizeof(u.top));
    u.mode[0] = fmaxf(blur, 0.5f);
    u.extra[0] = 1;
    NxGfx_BindTexture(0, sWhite);
    BoxDraw(NXG_PROG_FE_SHADOW, m, w, h, blur * 1.2f + 2, &u);
}

void FeDraw_Sprite(NxGfxTexture *texture, const float m[6], float x, float y, float w, float h, FeTint tint)
{
    float v[24] = {x, y, 0, 0, x + w, y, 1, 0, x + w, y + h, 1, 1, x, y, 0, 0, x + w, y + h, 1, 1, x, y + h, 0, 1};
    NxGfxState state = NXG_STATE(NXG_BLEND_PREMUL, NXG_DEPTH_OFF);
    NxGfxData stream;
    Uniforms u = {{sSx * m[0], sSx * m[2], sSx * m[4] + sTx, 0},
                  {sSy * m[1], sSy * m[3], sSy * m[5] + sTy, 0},
                  {tint.mul[0], tint.mul[1], tint.mul[2], tint.white},
                  {tint.alpha, 0, 0, 0},
                  {tint.sheen[0], tint.sheen[1], tint.sheen[2], tint.sheen[3]}};

    if (texture == NULL || tint.alpha <= 0)
        return;
    stream = NxGfx_Transient(v, sizeof(v), NULL);
    NxGfx_SetProgram(NXG_PROG_FE_SPRITE);
    NxGfx_SetState(&state);
    NxGfx_SetUniforms(&u, sizeof(u));
    NxGfx_BindTexture(0, texture);
    NxGfx_Draw(&kImageLayout, &stream, NXG_TRIANGLES, 0, 6, 1);
}

/* ---------- run-time text ---------- */

/* Measure and draw with the same face, also when the language changes
 * while the picker is open. A shared code point can have different shapes
 * in Japanese and Simplified Chinese. */
static int Font(const char *text, int font)
{
    if (font == FE_FONT_LANGUAGE)
        return strcmp(text, kFeLanguages[FE_LANGUAGE_ZH_CN].name) == 0 ? FONT_ZH_NAME : FONT_BLACK;
    if (gNxSettings.language == FE_LANGUAGE_ZH_CN)
        return font == FE_FONT_BOLD ? FONT_ZH_BOLD : FONT_ZH_BLACK;
    return font == FE_FONT_BOLD ? FONT_BOLD : FONT_BLACK;
}

/* Upload once on first draw, never when measuring. The language list needs
 * just the small name atlas to show Chinese before it has been chosen. */
static NxGfxTexture *FontTexture(int index)
{
    const FeFontData *f = kFonts[index];
    uLongf size = (uLongf)f->atlasW * f->atlasH;
    unsigned char *atlas;

    if (sFontTex[index] != NULL)
        return sFontTex[index];
    atlas = malloc(size);
    if (atlas == NULL || uncompress(atlas, &size, f->atlas, f->packed) != Z_OK ||
        size != (uLongf)f->atlasW * f->atlasH)
        NxPlatform_Fatal("frontend: cannot unpack font");
    sFontTex[index] = NxGfx_CreateTexture(f->atlasW, f->atlasH, NXG_R8, 1, 0, NXG_SAMPLE_LINEAR, 0);
    if (sFontTex[index] == NULL)
        NxPlatform_Fatal("frontend: no font texture");
    NxGfx_Upload(sFontTex[index], 0, 0, 0, f->atlasW, f->atlasH, atlas, f->atlasW);
    free(atlas);
    return sFontTex[index];
}

static unsigned NextCode(const char **text)
{
    const unsigned char *s = (const unsigned char *)*text;
    unsigned c = *s++;

    if (c >= 0xf0 && (s[0] & 0xc0) == 0x80 && (s[1] & 0xc0) == 0x80 && (s[2] & 0xc0) == 0x80)
        c = (c & 7) << 18 | (s[0] & 63) << 12 | (s[1] & 63) << 6 | (s[2] & 63), s += 3;
    else if (c >= 0xe0 && (s[0] & 0xc0) == 0x80 && (s[1] & 0xc0) == 0x80)
        c = (c & 15) << 12 | (s[0] & 63) << 6 | (s[1] & 63), s += 2;
    else if (c >= 0xc0 && (s[0] & 0xc0) == 0x80)
        c = (c & 31) << 6 | (s[0] & 63), s += 1;
    *text = (const char *)s;
    return c;
}

static const FeGlyph *Glyph(const FeFontData *f, unsigned code)
{
    /* The full atlases start with ASCII. The small label has only its
     * letters and a question mark, also sorted by code. */
    int lo = f == &kFeZhName ? 0 : 95, hi = f->count - 1;

    if (lo != 0 && code >= 32 && code < 127)
        return &f->glyphs[code - 32];
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;

        if (f->glyphs[mid].code == code)
            return &f->glyphs[mid];
        if (f->glyphs[mid].code < code)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return &f->glyphs[f == &kFeZhName ? 0 : '?' - 32];
}

float FeDraw_TextWidth(const char *text, const FeTextStyle *style)
{
    const FeFontData *f = kFonts[Font(text, style->font)];
    float w = 0;

    while (*text)
        w += Glyph(f, NextCode(&text))->advance / FE_FONT_EM + style->tracking;
    return w * style->size;
}

/* One pass of the text's quads: fill (and outline) or its shadow. */
static void TextPass(const char *text, const float m[6], float x, float y, const FeTextStyle *style,
                     const float fill[4], const float outline[4], float outlineWidth, float soft, float alpha)
{
    enum { MAX_GLYPHS = 160 };
    static float v[MAX_GLYPHS * 24];
    int index = Font(text, style->font);
    const FeFontData *f = kFonts[index];
    NxGfxTexture *texture = FontTexture(index);
    float s = style->size / FE_FONT_EM; /* m's units per atlas texel */
    float top = y + f->cap * s / 2 - f->ascent * s, h = f->cellH * s;
    int n = 0;
    NxGfxState state = NXG_STATE(NXG_BLEND_PREMUL, NXG_DEPTH_OFF);
    /* Distance units: 1 render pixel of the atlas is 127 / (SPREAD * 255);
     * an em is FE_FONT_EM * 4 of them (scripts/fe_font.py's SCALE). */
    float perEm = FE_FONT_EM * 4 * 127 / (f->spread * 4 * 255);
    Uniforms u = {{sSx * m[0], sSx * m[2], sSx * m[4] + sTx, 0},
                  {sSy * m[1], sSy * m[3], sSy * m[5] + sTy, 0},
                  {fill[0], fill[1], fill[2], fill[3]},
                  {outline[0], outline[1], outline[2], outline[3]},
                  {outlineWidth * perEm, alpha, soft * perEm, 0}};
    NxGfxData stream;

    x -= FeDraw_TextWidth(text, style) * style->align;
    while (*text)
    {
        const FeGlyph *g = Glyph(f, NextCode(&text));
        float x0 = x + g->bearing * s, x1 = x0 + g->w * s, y1 = top + h;
        float u0 = g->x / (float)f->atlasW, u1 = (g->x + g->w) / (float)f->atlasW;
        float v0 = g->y / (float)f->atlasH, v1 = (g->y + f->cellH) / (float)f->atlasH;
        float q[24] = {x0, top, u0, v0, x1, top, u1, v0, x1, y1, u1, v1,
                       x0, top, u0, v0, x1, y1, u1, v1, x0, y1, u0, v1};

        if (g->w > 1) /* (not a space) */
            memcpy(&v[n++ * 24], q, sizeof(q));
        x += g->advance * s + style->tracking * style->size;
        if (n == MAX_GLYPHS || (n > 0 && !*text))
        {
            stream = NxGfx_Transient(v, (size_t)n * 24 * sizeof(float), NULL);
            NxGfx_SetProgram(NXG_PROG_FE_TEXT);
            NxGfx_SetState(&state);
            NxGfx_SetUniforms(&u, sizeof(u));
            NxGfx_BindTexture(0, texture);
            NxGfx_Draw(&kImageLayout, &stream, NXG_TRIANGLES, 0, n * 6, 1);
            n = 0;
        }
    }
}

void FeDraw_Text(const char *text, const float m[6], float x, float y, const FeTextStyle *style, float alpha)
{
    if (alpha <= 0 || text == NULL || *text == 0)
        return;
    if (style->shadow[3] > 0)
    {
        float mm[6] = {m[0], m[1], m[2], m[3],
                       m[4] + m[0] * style->shadowOffset[0] * style->size + m[2] * style->shadowOffset[1] * style->size,
                       m[5] + m[1] * style->shadowOffset[0] * style->size + m[3] * style->shadowOffset[1] * style->size};

        TextPass(text, mm, x, y, style, style->shadow, style->shadow,
                 style->outline[3] > 0 ? style->outlineWidth : 0, style->shadowBlur, alpha);
    }
    TextPass(text, m, x, y, style, style->fill, style->outline, style->outline[3] > 0 ? style->outlineWidth : 0, 0,
             alpha);
}
