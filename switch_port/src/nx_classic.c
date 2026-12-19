/*
 * Classic mode on the screen (nx_classic.h): the scale, what part of the
 * table is seen, where the GBA screen's layer goes over it and what fills
 * the rest.
 */
#include <string.h>

#include "nx_classic.h"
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
#define TEXTURE_COLUMNS (NX_CLASSIC_COLUMNS + 8) /* the last ones, for the colour around */

static uint32_t sFill[NX_CLASSIC_ROWS];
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

int NxClassic_Below(void)
{
    return sBelow;
}

bool NxClassic_Init(void)
{
    sPicture = NxGfx_CreateTexture(TEXTURE_COLUMNS, NX_CLASSIC_ROWS, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, 0);
    return sPicture != NULL;
}

void NxClassic_Shutdown(void)
{
    NxGfx_DestroyTexture(&sPicture);
}

void NxClassic_Window(const NxClassicFrame *f, uint32_t out[240 * 160])
{
    NxClassicView v = {.x = f->cameraX, .y = f->cameraY, .width = 240, .height = 160};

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

/* The colour around each row of the picture, in its texture's last column.
 * A main board's own background, plain but for the band at its head: its
 * left side down to where its letters start, then that of its foot. A bonus
 * board's scenery, its left side blurred. */
static void FillColours(const NxClassicFrame *f, const NxClassicView *v)
{
    static NxClassicFrame bare;
    static NxClassicView side;
    static uint32_t colours[NX_CLASSIC_ROWS], columns[NX_CLASSIC_ROWS][8];
    const int rows = f->bottom - f->top;

    bare = *f, bare.spriteCount = 0, bare.screenLayers |= 1;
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
        for (int k = 0; k < 8; k++)
            columns[i][k] = sFill[i];
    NxGfx_Upload(sPicture, 0, NX_CLASSIC_COLUMNS, 0, 8, v->height, columns, 0);
}

static void DrawPicture(const NxClassicView *v, int scale, int width, int height)
{
    const float px = 1.0f / TEXTURE_COLUMNS, py = 1.0f / NX_CLASSIC_ROWS, fill = (NX_CLASSIC_COLUMNS + 4) * px;
    const float w = (float)(v->width * scale), h = (float)(v->height * scale);
    const float x = (float)((width - v->width * scale) / 2), y = (float)((height - v->height * scale) / 2);
    const float top = .5f * py, bottom = ((float)v->height - .5f) * py;

    /* (one pixel left over goes all to the foot, or to the right) */
    if (y > 0)
        NxTable_DrawImagePart(sPicture, (float[4]){fill, top, fill, top}, 0, 0, (float)width, y, width, height);
    if (y + h < (float)height)
        NxTable_DrawImagePart(sPicture, (float[4]){fill, bottom, fill, bottom}, 0, y + h, (float)width,
                              (float)height - y - h, width, height);
    if (w < (float)width)
        NxTable_DrawImagePart(sPicture, (float[4]){fill, 0, fill, (float)v->height * py}, 0, y, (float)width, h, width, height);
    NxTable_DrawImagePart(sPicture, (float[4]){0, 0, (float)v->width * px, (float)v->height * py}, x, y, w, h, width, height);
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
    FillColours(f, &v);
    v.around = sFill;
    NxClassic_Compose(f, &v, sPixels);
    NxGfx_Upload(sPicture, 0, 0, 0, v.width, v.height, sPixels, 0);
    NxGfx_SetTarget(target, NULL);
    DrawPicture(&v, scale, width, height);
}
