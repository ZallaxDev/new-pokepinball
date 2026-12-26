/*
 * Classic mode on the screen (nx_classic.h): the scale, what part of the
 * table is seen, where the GBA screen's layer goes over it and what fills
 * the rest.
 */
#include <string.h>

#include "fe_draw.h"
#include "nx_classic.h"
#include "nx_classic_look.h"
#include "nx_gfx.h"
#include "nx_platform.h"
#include "nx_settings.h"
#include "nx_table.h"

#define SCREEN_COLUMNS 240
#define SCREEN_LINES 160
#define TIMER_LINES 24 /* the timer's, at the top of the GBA's screen */
#define SCORE_LINE 144 /* from here down, the score's */

#define PLAIN_ROWS 128 /* of a main board's left side */
#define BLUR 24
/* The picture's texture has two more strips of columns, both a colour per row:
 * what is around the picture, and the frame's. */
#define STRIP 8
#define FILL_AT NX_CLASSIC_COLUMNS
#define FRAME_AT (FILL_AT + STRIP)
#define TEXTURE_COLUMNS (FRAME_AT + STRIP)

/* The frame round the picture, its sizes in the game's pixels. */
#define FRAME_WIDTH 3
#define FRAME_SHADE 0.58f /* of the colour around it */
#define SHADOW_BLUR 10.0f
#define SHADOW_DROP 2.5f
#define SHADOW_ALPHA 0.5f

static uint32_t sFill[NX_CLASSIC_ROWS];
static uint32_t sAround[NX_CLASSIC_ROWS]; /* sFill, see-through */
static NxGfxTexture *sPicture;
static uint32_t sPixels[NX_CLASSIC_ROWS * NX_CLASSIC_COLUMNS];

static uint16_t sButtons;

void NxClassic_SetButtons(uint16_t keys)
{
    sButtons = keys;
}

uint16_t NxClassic_Buttons(void)
{
    return sButtons;
}

static int sBelow;
static int sScale = 1, sLeft, sTop; /* as last drawn: the scale, where the view's corner went */
static int sViewX, sViewY;          /* the table's pixel in that corner */

int NxClassic_Below(void)
{
    return sBelow;
}

void NxClassic_TableToScreen(float x, float y, float *screenX, float *screenY)
{
    *screenX = sLeft + (x - sViewX) * sScale;
    *screenY = sTop + (y - sViewY) * sScale;
}

int NxClassic_PixelSize(void)
{
    return sScale;
}

bool NxClassic_Init(void)
{
    sPicture = NxGfx_CreateTexture(TEXTURE_COLUMNS, NX_CLASSIC_ROWS, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, 0);
    return sPicture != NULL;
}

void NxClassic_Shutdown(void)
{
    NxGfx_DestroyTexture(&sPicture);
    NxClassicLook_Shutdown();
}

void NxClassic_Window(const NxClassicFrame *f, uint32_t out[240 * 160])
{
    NxClassicView v = {.x = f->cameraX, .y = f->cameraY, .width = 240, .height = 160, .window = true};

    for (int i = 0; i < 160; i++)
        v.line[i] = (int16_t)i;
    NxClassic_Compose(f, &v, out);
}

void NxClassic_Table(const NxClassicFrame *f, uint32_t *out)
{
    NxClassicView v = {.x = f->left, .y = 0, .width = NX_CLASSIC_WIDTH, .height = NX_CLASSIC_ROWS, .screenY = NX_CLASSIC_ROWS};

    memset(v.line, -1, sizeof(v.line));
    NxClassic_Compose(f, &v, out);
}

static int Clamp(int value, int min, int max)
{
    return value > max ? max : value < min ? min : value;
}

int NxClassic_MaxScale(int width, int height)
{
    int wide = width / SCREEN_COLUMNS, high = height / SCREEN_LINES, most = wide < high ? wide : high;

    return most > 1 ? most : 1;
}

/* Screen pixels per pixel of the game, always whole. Automatic: the largest
 * with the whole table in sight (its sides may lose what the GBA does not
 * show at once), or the next one, with the camera after the ball, if that
 * leaves more than a quarter of the height without table. */
int NxClassic_Scale(const NxClassicFrame *f, int width, int height)
{
    int rows = f->bottom - f->top, wide = width / SCREEN_COLUMNS, most = NxClassic_MaxScale(width, height), scale;

    if (gNxSettings.classicScale > 0)
        return Clamp(gNxSettings.classicScale, 1, most);
    scale = height / rows < wide ? height / rows : wide;
    if (scale < most && rows * scale * 4 < height * 3)
        scale++;
    return scale > 1 ? scale : 1;
}

/* The table's part in sight: around the GBA's window, within the table. The
 * nudges and shakes, which move the GBA's camera, move this one the same. */
static void Place(const NxClassicFrame *f, NxClassicView *v)
{
    int cameraX = f->cameraX - f->shakeX, cameraY = f->cameraY - f->shakeY;
    int windowX, windowY, middle = (v->width - SCREEN_COLUMNS) / 2, spare = v->width - (f->right - f->left);

    v->x = spare > 0 ? f->left - spare / 2 : Clamp(cameraX - middle, f->left, f->left - spare);
    v->y = Clamp(cameraY + (SCREEN_LINES - v->height) / 2, f->top, f->bottom - v->height);
    windowX = cameraX - v->x, windowY = Clamp(cameraY - v->y, 0, v->height - SCREEN_LINES);
    if (f->panel)
        windowX = middle, windowY = v->height - SCREEN_LINES;
    /* The banners are where the GBA has them, the timer and the score at the
     * picture's head and foot. */
    v->screenX = windowX, v->screenY = windowY;
    for (int row = 0; row < v->height; row++)
    {
        int line = row - windowY, foot = row - (v->height - SCREEN_LINES);

        v->line[row] = -1, v->lineX[row] = (int16_t)middle;
        if (foot >= SCORE_LINE)
            v->line[row] = (int16_t)foot;
        else if (line >= (f->panel ? 0 : TIMER_LINES) && line < SCORE_LINE)
            v->line[row] = (int16_t)line, v->lineX[row] = (int16_t)windowX;
        else if (row < TIMER_LINES && !f->panel)
            v->line[row] = (int16_t)row;
    }
    v->x += f->shakeX, v->y += f->shakeY;
}

/* The colour around each row of the picture, and the frame's from it, into
 * their strips of the texture.
 * A main board's own background, plain but for the band at its head: its
 * left side down to where its letters start, then that of its foot. A bonus
 * board's scenery, its left side blurred. */
static void FillColours(const NxClassicFrame *f, const NxClassicView *v)
{
    static NxClassicFrame bare;
    static NxClassicView side;
    static uint32_t colours[NX_CLASSIC_ROWS], columns[NX_CLASSIC_ROWS][2 * STRIP];
    const int rows = f->bottom - f->top;

    /* (the ground's colour, not that of the trees in front of it) */
    bare = *f, bare.spriteCount = 0, bare.screenLayers |= 1, bare.trees = false;
    side.x = f->left, side.y = f->top, side.width = 1, side.height = rows;
    memset(side.line, -1, sizeof(side.line));
    NxClassic_Compose(&bare, &side, colours);
    for (int i = 0; i < v->height; i++)
    {
        int row = Clamp(v->y + i, f->top, f->bottom - 1) - f->top;
        unsigned sum[3] = {0}, count = 0;

        if (f->mainBoard)
        {
            sFill[i] = colours[row < PLAIN_ROWS ? row : rows - 1];
            continue;
        }
        for (int k = row - BLUR; k <= row + BLUR; k++, count++)
            for (int c = 0; c < 3; c++)
                sum[c] += colours[Clamp(k, 0, rows - 1)] >> (8 * c) & 255;
        sFill[i] = sum[0] / count | sum[1] / count << 8 | sum[2] / count << 16 | 0xFF000000u;
    }
    for (int i = 0; i < v->height; i++)
    {
        uint32_t dark = 0xFF000000u;

        for (int c = 0; c < 3; c++)
            dark |= (uint32_t)((float)(sFill[i] >> (8 * c) & 255) * FRAME_SHADE) << (8 * c);
        for (int k = 0; k < STRIP; k++)
            columns[i][k] = sFill[i], columns[i][STRIP + k] = dark;
        sAround[i] = sFill[i] & 0x00FFFFFFu;
    }
    NxGfx_Upload(sPicture, 0, FILL_AT, 0, 2 * STRIP, v->height, columns, 0);
}

/* A strip of the texture, its rows from top to bottom (0 to 1: all of the
 * view's) stretched over the rectangle. */
static void DrawStrip(int at, const NxClassicView *v, float top, float bottom, float x, float y, float w, float h,
                      int width, int height)
{
    const float u = (at + STRIP / 2) * (1.0f / TEXTURE_COLUMNS), rows = (float)v->height / NX_CLASSIC_ROWS;

    if (w > 0 && h > 0)
        NxTable_DrawImagePart(sPicture, (float[4]){u, top * rows, u, bottom * rows}, x, y, w, h, width, height);
}

/* A soft shadow and a band of the colour around, darker, outside the
 * rectangle: what the screen has no room for is left out. */
static void DrawFrame(const NxClassicView *v, int scale, float x, float y, float w, float h, NxGfxTexture *target,
                      int width, int height)
{
    const float band = (float)(FRAME_WIDTH * scale), half = .5f / (float)v->height;
    const float centre[6] = {1, 0, 0, 1, x + w / 2, y + h / 2 + SHADOW_DROP * scale};
    const float shade[4] = {0, 0, 0, SHADOW_ALPHA};

    FeDraw_BeginOver(target, width, height, (float)width, (float)height);
    FeDraw_BoxShadow(centre, w + 2 * band, h + 2 * band, band, SHADOW_BLUR * scale, shade);
    FeDraw_End(target);
    NxGfx_SetTarget(target, NULL);
    /* (within the rectangle nothing of the shadow: a nudge shows there) */
    DrawStrip(FILL_AT, v, 0, 1, x, y, w, h, width, height);
    DrawStrip(FRAME_AT, v, 0, 1, x - band, y, band, h, width, height);
    DrawStrip(FRAME_AT, v, 0, 1, x + w, y, band, h, width, height);
    DrawStrip(FRAME_AT, v, half, half, x - band, y - band, w + 2 * band, band, width, height);
    DrawStrip(FRAME_AT, v, 1 - half, 1 - half, x - band, y + h, w + 2 * band, band, width, height);
}

/* The colour around, the frame, and the picture over them: what is past the
 * table in it is see-through but for the sprites that cross its sides, which
 * so go over the frame. The frame keeps to the table when the picture gets
 * wider for them. */
static void DrawPicture(const NxClassicView *v, int table, int scale, NxGfxTexture *target, int width, int height)
{
    const float px = 1.0f / TEXTURE_COLUMNS, py = 1.0f / NX_CLASSIC_ROWS;
    const float w = (float)(v->width * scale), h = (float)(v->height * scale);
    const float x = (float)((width - v->width * scale) / 2), y = (float)((height - v->height * scale) / 2);
    const int framed = v->width < table ? v->width : table;
    const float fw = (float)(framed * scale), fx = (float)((width - framed * scale) / 2);
    const float half = .5f / (float)v->height;
    const NxClassicPicture picture = {.texture = sPicture, .textureWidth = TEXTURE_COLUMNS, .textureHeight = NX_CLASSIC_ROWS,
                                      .uv = {0, 0, (float)v->width * px, (float)v->height * py},
                                      .x = x, .y = y, .w = w, .h = h, .scale = scale};
    NxClassicPicture framedPicture = picture;

    /* (one pixel left over goes all to the foot, or to the right) */
    DrawStrip(FILL_AT, v, half, half, 0, 0, (float)width, y, width, height);
    DrawStrip(FILL_AT, v, 1 - half, 1 - half, 0, y + h, (float)width, (float)height - y - h, width, height);
    DrawStrip(FILL_AT, v, 0, 1, 0, y, (float)width, h, width, height);
    framedPicture.x = fx, framedPicture.w = fw;
    framedPicture.uv[0] = (float)((v->width - framed) / 2) * px, framedPicture.uv[2] = framedPicture.uv[0] + (float)framed * px;
    NxClassicLook_Back(&framedPicture, target, width, height);
    if (fx > 0 || y > 0)
        DrawFrame(v, scale, fx, y, fw, h, target, width, height);
    NxClassicLook_Picture(&picture, width, height);
}

/* Whether a sprite crosses the table's sides, or the GBA screen's. */
static bool Crosses(const NxClassicFrame *f)
{
    for (unsigned i = 0; i < f->spriteCount; i++)
    {
        const NxClassicSprite *s = &f->sprites[i];
        int left = s->screen ? 0 : f->left, right = s->screen ? SCREEN_COLUMNS : f->right, end = s->x + NxClassic_SpriteWidth(s);

        if (!s->over)
            continue;
        if ((s->x < left && end > left) || (s->x < right && end > right))
            return true;
    }
    return false;
}

void NxClassic_Draw(const NxClassicFrame *f, NxGfxTexture *target, int width, int height)
{
    static NxClassicView v;
    int scale = NxClassic_Scale(f, width, height), table = f->right - f->left, columns = width / scale;

    /* As wide as the table, or as the screen when something goes past it. */
    columns = Clamp(columns, 1, NX_CLASSIC_COLUMNS);
    v.width = columns > table ? Crosses(f) ? columns & ~1 : table : columns;
    v.height = Clamp(height / scale, 1, f->bottom - f->top);
    sBelow = (height - v.height * scale) / 2;
    Place(f, &v);
    sScale = scale, sViewX = v.x, sViewY = v.y;
    sLeft = (width - v.width * scale) / 2, sTop = (height - v.height * scale) / 2;
    FillColours(f, &v);
    v.around = sAround;
    NxClassic_Compose(f, &v, sPixels);
    NxGfx_Upload(sPicture, 0, 0, 0, v.width, v.height, sPixels, 0);
    NxGfx_SetTarget(target, NULL);
    DrawPicture(&v, table, scale, target, width, height);
}
