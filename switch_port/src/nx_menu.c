/*
 * Small overlay drawing (nx_settings.h's NxUi_*): text from a signed
 * distance field atlas (nx_font.h, DejaVu Sans Bold), sharp at any
 * resolution, and rounded boxes from the same shader, for the touch
 * controls' marks. It drew the port's first options menu, which the
 * frontend's options screen (fe_options.c) replaced.
 */
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "nx_gfx.h"
#include "nx_platform.h"
#include "nx_settings.h"
#include "nx_font.h"

/* ── Drawing: quads batched for one draw ───────────────────────────────── */

typedef struct
{
    float x, y, u, v;
    float r, g, b, a;
    float mode, p0, p1, p2; /* mode 0 text (p0 softness), 1 box (p0 radius, p1/p2 size) */
} UiVertex;

#define MAX_QUADS 2048
static UiVertex sVertices[MAX_QUADS * 6];
static unsigned sVertexCount;
static NxGfxTexture *sFontTex;
static int sWidth, sHeight;


static void Push(float x, float y, float u, float v, const float colour[4], float mode, float p0, float p1, float p2)
{
    UiVertex *vx = &sVertices[sVertexCount++];
    vx->x = x, vx->y = y, vx->u = u, vx->v = v;
    vx->r = colour[0], vx->g = colour[1], vx->b = colour[2], vx->a = colour[3];
    vx->mode = mode, vx->p0 = p0, vx->p1 = p1, vx->p2 = p2;
}

static void Quad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1,
                 const float colour[4], float mode, float p0, float p1, float p2)
{
    if (sVertexCount + 6 > MAX_QUADS * 6)
        return;
    Push(x0, y0, u0, v0, colour, mode, p0, p1, p2);
    Push(x1, y0, u1, v0, colour, mode, p0, p1, p2);
    Push(x1, y1, u1, v1, colour, mode, p0, p1, p2);
    Push(x0, y0, u0, v0, colour, mode, p0, p1, p2);
    Push(x1, y1, u1, v1, colour, mode, p0, p1, p2);
    Push(x0, y1, u0, v1, colour, mode, p0, p1, p2);
}

static void Box(float x, float y, float w, float h, float radius, const float colour[4])
{
    Quad(x, y, x + w, y + h, 0, 0, w, h, colour, 1, radius, w, h);
}

static unsigned NextCode(const char **text)
{
    const unsigned char *s = (const unsigned char *)*text;
    unsigned code = *s++;

    if (code >= 0xE0 && s[0] && s[1])
        code = ((code & 15) << 12) | ((s[0] & 63) << 6) | (s[1] & 63), s += 2;
    else if (code >= 0xC0 && s[0])
        code = ((code & 31) << 6) | (s[0] & 63), s += 1;
    *text = (const char *)s;
    return code;
}

static const NxGlyph *Glyph(unsigned code)
{
    for (unsigned i = 0; i < sizeof(kNxGlyphs) / sizeof(kNxGlyphs[0]); i++)
        if (kNxGlyphs[i].code == code)
            return &kNxGlyphs[i];
    return &kNxGlyphs['?' - 32];
}

static float TextWidth(const char *text, float size)
{
    float scale = size / NX_FONT_LINE, w = 0;

    while (*text)
        w += Glyph(NextCode(&text))->advance * scale;
    return w;
}

/* Text with its top at y (the line's height is size). */
static void Text(float x, float y, float size, const char *text, const float colour[4])
{
    float scale = size / NX_FONT_LINE;
    float top = y - (NX_FONT_ASCENT - NX_FONT_LINE * 0.8f) * scale;

    while (*text)
    {
        const NxGlyph *g = Glyph(NextCode(&text));
        if (g->code != ' ')
        {
            float x0 = x + g->bearing * scale, w = g->w * scale, h = NX_FONT_CELL_H * scale;
            Quad(x0, top, x0 + w, top + h, g->x / (float)NX_FONT_ATLAS_W, g->y / (float)NX_FONT_ATLAS_H,
                 (g->x + g->w) / (float)NX_FONT_ATLAS_W, (g->y + NX_FONT_CELL_H) / (float)NX_FONT_ATLAS_H, colour,
                 0, 0, 0, 0);
        }
        x += g->advance * scale;
    }
}

static void Flush(void)
{
    if (sVertexCount == 0)
        return;
    static const NxGfxLayout layout = {4,
                                       {{0, 2, NXG_ATTR_FLOAT, 0, 0},
                                        {1, 2, NXG_ATTR_FLOAT, 0, 8},
                                        {2, 4, NXG_ATTR_FLOAT, 0, 16},
                                        {3, 4, NXG_ATTR_FLOAT, 0, 32}},
                                       {sizeof(UiVertex), 0},
                                       {false, false}};
    float screen[4] = {(float)sWidth, (float)sHeight, 0, 0};
    NxGfxState state = NXG_STATE(NXG_BLEND_ALPHA, NXG_DEPTH_OFF);
    NxGfxData stream = NxGfx_Transient(sVertices, sVertexCount * sizeof(UiVertex), NULL);

    NxGfx_SetProgram(NXG_PROG_UI);
    NxGfx_SetState(&state);
    NxGfx_SetUniforms(screen, sizeof(screen));
    NxGfx_BindTexture(0, sFontTex);
    NxGfx_Draw(&layout, &stream, NXG_TRIANGLES, 0, sVertexCount, 1);
    sVertexCount = 0;
}

void NxUi_Box(float x, float y, float w, float h, float radius, const float colour[4])
{
    Box(x, y, w, h, radius, colour);
}

void NxUi_Text(float x, float y, float size, const char *text, const float colour[4])
{
    Text(x, y, size, text, colour);
}

float NxUi_TextWidth(const char *text, float size)
{
    return TextWidth(text, size);
}

void NxUi_Flush(int width, int height)
{
    sWidth = width, sHeight = height;
    Flush();
}

bool NxMenu_Init(void)
{
    sFontTex = NxGfx_CreateTexture(NX_FONT_ATLAS_W, NX_FONT_ATLAS_H, NXG_R8, 1, 0, NXG_SAMPLE_LINEAR, 0);
    if (sFontTex == NULL)
        return false;
    NxGfx_Upload(sFontTex, 0, 0, 0, NX_FONT_ATLAS_W, NX_FONT_ATLAS_H, kNxFontAtlas, NX_FONT_ATLAS_W);
    return true;
}

void NxMenu_Shutdown(void)
{
    NxGfx_DestroyTexture(&sFontTex);
}
