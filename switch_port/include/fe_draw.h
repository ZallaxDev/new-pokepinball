#ifndef FE_DRAW_H
#define FE_DRAW_H
/*
 * Drawing for the port's own frontend (the remastered intro and the
 * menus): vector art (fe_art.h) and flat colour, placed in a design space
 * (the intro's is the GBA's 240x160 screen) that is fitted to the output
 * whatever its size and shape: the 240x160 area is always whole and
 * centred, the longer side shows more around it. Drawn multisampled, then
 * resolved into the output picture.
 */
#include <stdbool.h>
#include "nx_gfx.h"

typedef struct
{
    float mul[3]; /* colour multiplied (1: as drawn) */
    float white;  /* then this much of the way to white */
    float alpha;
    /* A band of light across the art: where u = sheen[0] * x + sheen[1] * y
     * + sheen[2] (design units) is within -1..1, brightened towards white
     * by sheen[3] * (1 - u^2)^2. Strength 0: none. */
    float sheen[4];
} FeTint;

#define FE_TINT_NONE ((FeTint){{1, 1, 1}, 0, 1, {0, 0, 0, 0}})

bool FeDraw_Init(void);
void FeDraw_Shutdown(void);
/* A frame of frontend drawing into a width x height picture, design space
 * designW x designH fitted to it; cleared to black. */
void FeDraw_Begin(int width, int height, float designW, float designH);
/* As FeDraw_Begin, drawn straight into out (no multisampling): for frames
 * that are a framed scene and full-screen fills only. */
void FeDraw_BeginOn(NxGfxTexture *out, int width, int height, float designW, float designH);
/* As FeDraw_BeginOn, over what out already shows (not cleared): overlays. */
void FeDraw_BeginOver(NxGfxTexture *out, int width, int height, float designW, float designH);
/* The frame begun moved, so that this much of it (design units) is shown over y 0. */
void FeDraw_Above(float above);
/* Art drawn with transform m (a, b, c, d, e, f as SVG's matrix(): art units
 * to design units). */
void FeDraw_Art(int art, const float m[6], FeTint tint);
/* Art at (x, y) scaled by sx, sy (about its own origin). */
void FeDraw_ArtAt(int art, float x, float y, float sx, float sy, FeTint tint);
/* Art repeated every repeatW x repeatH from (x, y) over the whole view,
 * as a GBA background wraps. */
void FeDraw_ArtWrapped(int art, float x, float y, float repeatW, float repeatH, FeTint tint);
/* A picture (RGBA) at x, y, w, h in design space, nearest filtered. */
void FeDraw_Image(NxGfxTexture *texture, float x, float y, float w, float h, FeTint tint);
/* A picture as palette indices (NXG_R8, index / 255) with its palette (256
 * x 1, RGBA8), filtered: as FeDraw_Image. */
void FeDraw_Indexed(NxGfxTexture *index, NxGfxTexture *palette, float x, float y, float w, float h, FeTint tint);
void FeDraw_IndexedRepeated(NxGfxTexture *index, NxGfxTexture *palette, float x, float y, float w, float h,
                            float periodW, float periodH, FeTint tint);
/* The whole view in one colour (alpha blended). */
void FeDraw_Fill(float r, float g, float b, float a);
/* Drawing between these is made whole first, then laid over the picture at
 * alpha: a semi-transparent sprite fades as one picture (as on the GBA),
 * its parts don't show through each other. Groups don't nest. */
void FeDraw_BeginGroup(void);
/* The same, for a group that stays within a rectangle of the design: only
 * that part costs anything (a whole screen's group, about 1 ms on the Switch). */
void FeDraw_BeginGroupIn(float x0, float y0, float x1, float y1);
/* The whole design area (designW x designH from FeDraw_Begin) drawn between
 * these is shown whole and centred, as large as it fits; the rest of the
 * screen, whatever its shape, gets the scene stretched over it, blurred
 * and darkened by brightness (0: plain black). Drawing after EndScene covers both. Only in
 * a frame begun with FeDraw_BeginOn (the scene is copied into out). */
void FeDraw_BeginScene(void);
void FeDraw_EndScene(float brightness);
void FeDraw_EndGroup(float alpha);
/* The frame resolved into out (same size as given to Begin; nothing to do
 * after BeginOn). */
void FeDraw_End(NxGfxTexture *out);

/* The finished picture (width x height) onto the screen target (screenW x
 * screenH, cleared around it), turned by quarter turns clockwise (1 or 3)
 * and scaled by scale, its turned box's corner at x, y: the Switch held
 * upright (nx_orient.h). Leaves the frontend's frame state as it was. */
void FeDraw_TurnedToScreen(NxGfxTexture *picture, int width, int height, int turns, int screenW, int screenH,
                           float x, float y, float scale);

/* ---- for the menus (fe_menu.c) ---- */

/* A vertex of FeDraw_Tris: design units (before m), straight RGBA. */
typedef struct
{
    float x, y;
    unsigned char rgba[4];
} FeVertex;

/* Drawing from here kept inside the design rectangle x0, y0 to x1, y1 of
 * the target drawn into (on: false, the whole of it again). A new target
 * (a group, a scene) starts unclipped, and so does the one a group returns
 * to: no group inside a clipped stretch. */
void FeDraw_Clip(bool on, float x0, float y0, float x1, float y1);

/* count / 3 triangles, transformed by m, at alpha. */
void FeDraw_Tris(const FeVertex *v, int count, const float m[6], float alpha);

/* A rounded box (from its distance function: any size, sharp at any
 * scale), centred on m's origin, w x h in m's units. */
typedef struct
{
    float top[4], bottom[4]; /* fill, top to bottom (straight alpha) */
    float border[4];
    float borderWidth, radius;
    NxGfxTexture *picture; /* drawn inside instead of the fill (opaque) */
    float uv[4];           /* its corners over the box: u0, v0, u1, v1 */
    float darken;          /* the picture this far towards top[] */
    bool cutout;           /* the picture is premultiplied, clear where it has nothing */
} FeBox;

void FeDraw_Box(const float m[6], float w, float h, const FeBox *box, float alpha);
/* Its soft shadow: colour (straight), blurred over blur units either side. */
void FeDraw_BoxShadow(const float m[6], float w, float h, float radius, float blur, const float colour[4]);
/* A premultiplied picture over (x, y, w, h) in m's units; tint as FeTint
 * (its sheen in m's units too). */
void FeDraw_Sprite(NxGfxTexture *texture, const float m[6], float x, float y, float w, float h, FeTint tint);

/* ---- run-time text (Noto Sans, fe_font.h and fe_font_zh.h) ---- */

enum
{
    FE_FONT_BLACK,
    FE_FONT_BOLD,
    FE_FONT_LANGUAGE, /* a language's own name, in Black in its own script */
};

typedef struct
{
    int font;          /* FE_FONT_* */
    float size;        /* em, in m's units */
    float fill[4];     /* straight alpha */
    float outline[4];  /* around the letters (alpha 0: none) */
    float outlineWidth; /* em (up to about .2) */
    float shadow[4];   /* a soft copy under the text (alpha 0: none) */
    float shadowOffset[2], shadowBlur; /* em */
    float align;       /* 0 left, .5 centred, 1 right on x */
    float tracking;    /* extra space after each letter, em */
} FeTextStyle;

/* Width of UTF-8 text in em units times size (without the outline). */
float FeDraw_TextWidth(const char *text, const FeTextStyle *style);
/* Text placed by m: x as style->align says, y the middle of its capitals. */
void FeDraw_Text(const char *text, const float m[6], float x, float y, const FeTextStyle *style, float alpha);

#endif
