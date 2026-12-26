/* Classic mode's background and filters (nx_classic_look.h). */
#include "nx_classic_look.h"
#include "nx_gfx.h"
#include "nx_settings.h"
#include "nx_table.h"

/* The blurred picture: its target, and how much of each frame goes into it,
 * so that a flash of the table's is not one of the whole screen. */
#define BLUR_WIDTH 32
#define BLUR_HEIGHT 32
#define BLUR_FOLLOW 0.12f

enum { BACK_BALLS = 1, BACK_BLUR, BACK_SHOW }; /* classic_back.frag's */

static NxGfxTexture *sBlur;

/* flat.vert's block, with the meanings that each shader gives it. */
static void Draw(int program, NxGfxTexture *texture, NxGfxBlend blend, const float rect[4], const float uv[4],
                 const float values[4], int mode)
{
    struct
    {
        float rect[4], uvRect[4], values[4];
        int mode, pad[3];
    } block = {{rect[0], rect[1], rect[2], rect[3]},
               {uv[0], uv[1], uv[2] - uv[0], uv[3] - uv[1]},
               {values[0], values[1], values[2], values[3]},
               mode,
               {0}};
    NxGfxState state = NXG_STATE(blend, NXG_DEPTH_OFF);

    NxGfx_SetProgram(program);
    NxGfx_SetState(&state);
    NxGfx_SetUniforms(&block, sizeof(block));
    NxGfx_BindTexture(0, texture);
    NxGfx_DrawQuad();
}

static const float kWhole[4] = {-1, 1, 2, -2}, kAll[4] = {0, 0, 1, 1};

static void Blurred(const NxClassicPicture *p, NxGfxTexture *target)
{
    float values[4] = {(float)p->textureWidth, (float)p->textureHeight, 0, BLUR_FOLLOW};

    if (sBlur == NULL)
    {
        sBlur = NxGfx_CreateTexture(BLUR_WIDTH, BLUR_HEIGHT, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, NXG_TEX_RENDER);
        if (sBlur == NULL)
            return;
        values[3] = 1;
    }
    NxGfx_SetTarget(sBlur, NULL);
    Draw(NXG_PROG_CLASSIC_BACK, p->texture, NXG_BLEND_ALPHA, kWhole, p->uv, values, BACK_BLUR);
    NxGfx_SetTarget(target, NULL);
    Draw(NXG_PROG_CLASSIC_BACK, sBlur, NXG_BLEND_NONE, kWhole, kAll, values, BACK_SHOW);
}

void NxClassicLook_Back(const NxClassicPicture *p, NxGfxTexture *target, int width, int height)
{
    const float values[4] = {(float)width, (float)height, (float)p->scale, 0};

    if (p->x <= 0 && p->y <= 0)
        return; /* (nothing of it is seen) */
    if (gNxSettings.classicBack != NX_BACK_BLACK && !NxGfx_HasProgram(NXG_PROG_CLASSIC_BACK))
        return; /* (the plain colour) */
    switch (gNxSettings.classicBack)
    {
    case NX_BACK_BALLS:
        Draw(NXG_PROG_CLASSIC_BACK, p->texture, NXG_BLEND_ALPHA, kWhole, kAll, values, BACK_BALLS);
        break;
    case NX_BACK_BLUR:
        Blurred(p, target);
        break;
    case NX_BACK_BLACK:
        NxGfx_ClearColour(0, 0, 0, 1);
        break;
    default:
        break;
    }
}

void NxClassicLook_Picture(const NxClassicPicture *p, int width, int height)
{
    const float rect[4] = {-1 + 2 * p->x / width, 1 - 2 * p->y / height, 2 * p->w / width, -2 * p->h / height};
    const float values[4] = {(float)p->scale, (float)p->textureWidth, (float)p->textureHeight, 0};

    if (gNxSettings.classicFilter == NX_FILTER_NONE || !NxGfx_HasProgram(NXG_PROG_CLASSIC_PICTURE))
        NxTable_DrawImageOver(p->texture, p->uv, p->x, p->y, p->w, p->h, width, height);
    else
        Draw(NXG_PROG_CLASSIC_PICTURE, p->texture, NXG_BLEND_ALPHA, rect, p->uv, values, gNxSettings.classicFilter);
}

void NxClassicLook_Shutdown(void)
{
    NxGfx_DestroyTexture(&sBlur);
}
