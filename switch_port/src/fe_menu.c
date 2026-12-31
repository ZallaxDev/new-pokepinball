/*
 * The remastered title screen, main menu and field select (fe_menu.h).
 *
 * Drawn from the game's state each frame; the animations run on this
 * file's own clock (frames at 60 Hz) and start when the state changes.
 * Design units: 1 = a 1080th of the screen's shorter side, so a layout
 * holds its proportions at any resolution; it changes with the shape
 * (landscape or portrait).
 *
 * The pictures (logo layers, its outline and shadow, the pokeball) come
 * from menu.pack, made by the build from art/menu/png (scripts/menu_art.py,
 * menu_pack.py) with their mipmaps; boards.pack has the board pictures. The
 * words are run-time text in the player's language (texts/, section title),
 * in the looks the pictures of them had; the logo, the game's name, stays a
 * picture. Boxes are drawn from their distance function, the rest as plain
 * triangles.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fe_draw.h"
#include "fe_menu.h"
#include "fe_options.h"
#include "fe_dex.h"
#include "fe_ereader.h"
#include "fe_scores.h"
#include "fe_ui.h"
#include "nx_gameboy.h"
#include "nx_sfx.h"
#include "nx_platform.h"
#include "nx_product.h"
#include "nx_update.h"
#include "nx_settings.h"

#define PI 3.14159265f

/* ---------- pictures ---------- */

enum
{
    P_LOGO_0, P_LOGO_1, P_LOGO_2, P_LOGO_3, P_LOGO_4, P_LOGO_5, P_LOGO_6,
    P_LOGO_OUTLINE, P_LOGO_BASE, P_LOGO_SHADOW, P_POKEBALL, P_LOGO_BALL, P_LOGO_TRAIL,
    P_BOARD_RUBY,
    P_BOARD_SAPPHIRE,
    P_CLASSIC_RUBY, /* the same as a classic game has them */
    P_CLASSIC_SAPPHIRE,
    P_BOARD_RED, /* (their classic ones: GameBoyPicture) */
    P_BOARD_BLUE,
    P_COUNT
};

static const char *const kPicNames[P_COUNT] = {
    "logo_0", "logo_1", "logo_2", "logo_3", "logo_4", "logo_5", "logo_6",
    "logo_outline", "logo_base", "logo_shadow", "pokeball", "logo_ball", "logo_trail",
    "board_ruby", "board_sapphire", "classic_ruby", "classic_sapphire", "board_red", "board_blue",
};

typedef struct
{
    NxGfxTexture *tex;
    int w, h, x, y; /* size; where it sits in its whole (logo pixels) */
} Pic;

static Pic sPics[P_COUNT];
static Pic sGbPics[NX_GB_TABLES]; /* the Game Boy tables' (GameBoyPicture) */

/* The packs are read a piece at a time (FeMenu_Preload, in the frames before
 * the menus: the intro's), so that the first menu frame does not stall on
 * 55 MB of pictures: a band of rows of one mip level each step. */
#define LOAD_BAND (512 * 1024)

static const char *const kPacks[] = {"menu.pack", "boards.pack"};
#define PACK_COUNT (sizeof(kPacks) / sizeof(kPacks[0]))

static struct
{
    unsigned pack; /* the one being read; PACK_COUNT once all are */
    FILE *file;
    uint32_t count, at; /* its pictures; the one being read */
    bool inPicture;
    int32_t head[5]; /* the picture's size, place and levels */
    int slot, level, row;
    uint8_t *band;
    size_t bandSize;
} sLoad;

/* The pack being read is over (failed: why). */
static void LoadClose(const char *failed)
{
    if (failed != NULL)
        NxLog_Write(NX_LOG_ERROR, "menu: %s: %s", kPacks[sLoad.pack], failed);
    else
        NxLog_Write(NX_LOG_INFO, "menu: pictures from %s", kPacks[sLoad.pack]);
    if (failed != NULL && sLoad.pack == 0)
        NxLog_Write(NX_LOG_ERROR, "menu: no pictures; the menus will be blank");
    if (sLoad.file != NULL)
        fclose(sLoad.file);
    sLoad.file = NULL;
    sLoad.inPicture = false;
    sLoad.pack++;
}

static void LoadStep(void)
{
    if (sLoad.file == NULL)
    {
        char magic[4];

        sLoad.file = NxPlatform_OpenBundled(kPacks[sLoad.pack]);
        if (sLoad.file == NULL)
            LoadClose("not found");
        else if (fread(magic, 1, 4, sLoad.file) != 4 || memcmp(magic, "FMP1", 4) != 0
                 || fread(&sLoad.count, 4, 1, sLoad.file) != 1)
            LoadClose("not a picture pack");
        sLoad.at = 0;
    }
    else if (!sLoad.inPicture)
    {
        char picName[33] = {0};

        if (sLoad.at == sLoad.count)
        {
            LoadClose(NULL);
            return;
        }
        if (fread(picName, 1, 32, sLoad.file) != 32 || fread(sLoad.head, 4, 5, sLoad.file) != 5)
        {
            LoadClose("cut short");
            return;
        }
        sLoad.slot = -1;
        for (int p = 0; p < P_COUNT; p++)
            if (strcmp(kPicNames[p], picName) == 0)
                sLoad.slot = p;
        if (sLoad.slot >= 0)
        {
            NxGfx_DestroyTexture(&sPics[sLoad.slot].tex);
            sPics[sLoad.slot] = (Pic){NxGfx_CreateTexture(sLoad.head[0], sLoad.head[1], NXG_RGBA8, sLoad.head[4], 0,
                                                          NXG_SAMPLE_MIPMAPS, 0),
                                      sLoad.head[0], sLoad.head[1], sLoad.head[2], sLoad.head[3]};
        }
        sLoad.level = sLoad.row = 0;
        sLoad.inPicture = true;
    }
    else if (sLoad.level >= sLoad.head[4])
        sLoad.inPicture = false, sLoad.at++;
    else
    {
        int w = sLoad.head[0] >> sLoad.level, h = sLoad.head[1] >> sLoad.level, rows;

        w = w < 1 ? 1 : w, h = h < 1 ? 1 : h;
        rows = LOAD_BAND / (w * 4);
        rows = rows < 1 ? 1 : rows;
        rows = rows > h - sLoad.row ? h - sLoad.row : rows;
        if (sLoad.bandSize < (size_t)w * rows * 4)
        {
            free(sLoad.band);
            sLoad.bandSize = (size_t)w * rows * 4 > LOAD_BAND ? (size_t)w * rows * 4 : LOAD_BAND;
            sLoad.band = malloc(sLoad.bandSize);
        }
        if (sLoad.band == NULL || fread(sLoad.band, 1, (size_t)w * rows * 4, sLoad.file) != (size_t)w * rows * 4)
        {
            sLoad.bandSize = sLoad.band != NULL ? sLoad.bandSize : 0;
            LoadClose("cut short");
            return;
        }
        if (sLoad.slot >= 0 && sPics[sLoad.slot].tex != NULL)
            NxGfx_Upload(sPics[sLoad.slot].tex, sLoad.level, 0, sLoad.row, w, rows, sLoad.band, w * 4);
        sLoad.row += rows;
        if (sLoad.row == h)
            sLoad.level++, sLoad.row = 0;
    }
}

bool FeMenu_Preload(unsigned micros)
{
    uint64_t start = NxPlatform_Micros();

    while (sLoad.pack < PACK_COUNT && NxPlatform_Micros() - start < micros)
        LoadStep();
    if (sLoad.pack == PACK_COUNT && sLoad.band != NULL)
    {
        free(sLoad.band);
        sLoad.band = NULL, sLoad.bandSize = 0;
    }
    return sLoad.pack == PACK_COUNT;
}

void FeMenu_Shutdown(void)
{
    for (int i = 0; i < NX_GB_TABLES; i++)
        NxGfx_DestroyTexture(&sGbPics[i].tex);
    FeDex_Shutdown();
    for (int i = 0; i < P_COUNT; i++)
        NxGfx_DestroyTexture(&sPics[i].tex);
    if (sLoad.file != NULL)
        fclose(sLoad.file);
    free(sLoad.band);
    memset(&sLoad, 0, sizeof(sLoad));
}

/* ---------- maths ---------- */

static float Clamp01(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
static float Clampf(float x, float a, float b) { return x < a ? a : x > b ? b : x; }
static float Lerp(float a, float b, float k) { return a + (b - a) * k; }
/* How far t is into [t0, t0 + d]. */
static float Tw(float t, float t0, float d) { return Clamp01((t - t0) / d); }
static float OutCubic(float k) { return 1 - powf(1 - k, 3); }
static float InCubic(float k) { return k * k * k; }
static float InOut(float k) { return k < .5f ? 4 * k * k * k : 1 - powf(-2 * k + 2, 3) / 2; }
static float OutBack(float k, float s) { return 1 + (s + 1) * powf(k - 1, 3) + s * powf(k - 1, 2); }
static float OutElastic(float k)
{
    if (k <= 0)
        return 0;
    if (k >= 1)
        return 1;
    return powf(2, -10 * k) * sinf((k * 10 - .75f) * 2 * PI / 3) + 1;
}
/* A damped spring from 0 to 1 over about d seconds. */
static float Spring(float t, float d)
{
    return t <= 0 ? 0 : 1 - expf(-6 * t / d) * cosf(9 * t / d);
}

/* Affine transforms as SVG's matrix(a, b, c, d, e, f). */
typedef struct
{
    float m[6];
} Mat;

static Mat MatT(float x, float y) { return (Mat){{1, 0, 0, 1, x, y}}; }
static Mat MatTRS(float x, float y, float rot, float sx, float sy)
{
    float c = cosf(rot), s = sinf(rot);
    return (Mat){{c * sx, s * sx, -s * sy, c * sy, x, y}};
}
/* a then b applied after: b(a(p)). */
static Mat MatMul(Mat b, Mat a)
{
    return (Mat){{b.m[0] * a.m[0] + b.m[2] * a.m[1], b.m[1] * a.m[0] + b.m[3] * a.m[1],
                  b.m[0] * a.m[2] + b.m[2] * a.m[3], b.m[1] * a.m[2] + b.m[3] * a.m[3],
                  b.m[0] * a.m[4] + b.m[2] * a.m[5] + b.m[4], b.m[1] * a.m[4] + b.m[3] * a.m[5] + b.m[5]}};
}

static const Mat kIdentity = {{1, 0, 0, 1, 0, 0}};

/* ---------- colours ---------- */

typedef struct
{
    float r, g, b, a;
} Col;

#define HEX(v, a) ((Col){((v) >> 16 & 255) / 255.0f, ((v) >> 8 & 255) / 255.0f, ((v) & 255) / 255.0f, (a)})
static const Col kNavy = HEX(0x14234f, 1), kYellow = HEX(0xffcf1f, 1), kWhite = HEX(0xffffff, 1);
static const Col kRed = HEX(0xe3203a, 1);
/* Ruby, Sapphire, Red, Blue. */
static const Col kBoardC1[4] = {HEX(0xe3203a, 1), HEX(0x2c63d9, 1), HEX(0xe2542b, 1), HEX(0x2f8fdc, 1)};
static const Col kBoardC2[4] = {HEX(0x8e0f22, 1), HEX(0x13307a, 1), HEX(0x861f12, 1), HEX(0x124f8c, 1)};

static void ColTo(float out[4], Col c) { out[0] = c.r, out[1] = c.g, out[2] = c.b, out[3] = c.a; }

/* ---------- triangles ---------- */

#define MAX_VERTS 6144
static FeVertex sVerts[MAX_VERTS];
static int sVertCount;

static void V(float x, float y, Col c)
{
    if (sVertCount >= MAX_VERTS)
        return;
    sVerts[sVertCount++] = (FeVertex){x, y, {(unsigned char)(Clamp01(c.r) * 255 + .5f),
                                            (unsigned char)(Clamp01(c.g) * 255 + .5f),
                                            (unsigned char)(Clamp01(c.b) * 255 + .5f),
                                            (unsigned char)(Clamp01(c.a) * 255 + .5f)}};
}

static void Flush(Mat m, float alpha)
{
    FeDraw_Tris(sVerts, sVertCount, m.m, alpha);
    sVertCount = 0;
}

/* A quad, corners clockwise from top left, a colour each. */
static void Quad4(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3,
                  Col c0, Col c1, Col c2, Col c3)
{
    V(x0, y0, c0), V(x1, y1, c1), V(x2, y2, c2);
    V(x0, y0, c0), V(x2, y2, c2), V(x3, y3, c3);
}

static void Rect(float x, float y, float w, float h, Col c)
{
    Quad4(x, y, x + w, y, x + w, y + h, x, y + h, c, c, c, c);
}

/* A thick line from a to b. */
static void Line(float ax, float ay, float bx, float by, float width, Col c)
{
    float dx = bx - ax, dy = by - ay, l = sqrtf(dx * dx + dy * dy);
    float nx, ny;

    if (l <= 0)
        return;
    nx = -dy / l * width / 2, ny = dx / l * width / 2;
    Quad4(ax + nx, ay + ny, bx + nx, by + ny, bx - nx, by - ny, ax - nx, ay - ny, c, c, c, c);
}

static void Ring(float x, float y, float r, float width, Col c)
{
    int n = (int)Clampf(r / 6, 24, 96);
    float r0 = r - width / 2, r1 = r + width / 2;

    for (int i = 0; i < n; i++)
    {
        float a0 = i * 2 * PI / n, a1 = (i + 1) * 2 * PI / n;
        Quad4(x + cosf(a0) * r1, y + sinf(a0) * r1, x + cosf(a1) * r1, y + sinf(a1) * r1,
              x + cosf(a1) * r0, y + sinf(a1) * r0, x + cosf(a0) * r0, y + sinf(a0) * r0, c, c, c, c);
    }
}

static void Disc(float x, float y, float r, Col c)
{
    int n = (int)Clampf(r / 4, 16, 96);

    for (int i = 0; i < n; i++)
    {
        float a0 = i * 2 * PI / n, a1 = (i + 1) * 2 * PI / n;
        V(x, y, c), V(x + cosf(a0) * r, y + sinf(a0) * r, c), V(x + cosf(a1) * r, y + sinf(a1) * r, c);
    }
}

/* ---------- the screen ---------- */

static float sW, sH; /* design size */
static bool sLand;
static float sUnit; /* picture pixels per design unit */
static float sAbove, sBelow; /* gFeUi's, of the frame drawn */

/* What can be tapped in the frame being drawn (FeMenu_HitTest), in design
 * units, the topmost last. A FE_HIT_NONE box blocks what is under it. */
#define MAX_HITS 32
static struct
{
    FeMenuHit hit;
    float x0, y0, x1, y1;
} sHits[MAX_HITS];
static int sHitCount;

/* The frame drawn was one of fe_ui.h's game screens (its hits are there). */
static bool sGameScreen;

static void AddHit(int kind, int index, float cx, float cy, float w, float h)
{
    if (sHitCount >= MAX_HITS)
        return;
    sHits[sHitCount].hit = (FeMenuHit){kind, index};
    sHits[sHitCount].x0 = cx - w / 2, sHits[sHitCount].x1 = cx + w / 2;
    sHits[sHitCount].y0 = cy - h / 2, sHits[sHitCount].y1 = cy + h / 2;
    sHitCount++;
}

float FeMenu_Unit(void)
{
    return sUnit;
}

FeMenuHit FeMenu_HitTest(float x, float y)
{
    if (sGameScreen)
        return FeUi_HitTest(x, y);
    float dx = sUnit > 0 ? x / sUnit : x, dy = (sUnit > 0 ? y / sUnit : y) - sAbove;

    for (int i = sHitCount - 1; i >= 0; i--)
        if (dx >= sHits[i].x0 && dx < sHits[i].x1 && dy >= sHits[i].y0 && dy < sHits[i].y1)
            return sHits[i].hit;
    return (FeMenuHit){FE_HIT_NONE, 0};
}

/* Sprite p over (x, y, w, h) in m's space. */
static void Sprite(int p, Mat m, float x, float y, float w, float h, FeTint tint)
{
    FeDraw_Sprite(sPics[p].tex, m.m, x, y, w, h, tint);
}

static FeTint Tint(Col c, float alpha)
{
    return (FeTint){{c.r, c.g, c.b}, 0, alpha, {0, 0, 0, 0}};
}

/* The looks of this file's words: as the pictures they replace had them
 * (menu_art.py, formerly): Noto Sans, white or with a navy outline .14 em
 * thick, and letters spaced out by so much of an em. */
enum
{
    L_PRESS,  /* PRESS START */
    L_MENU,   /* the main menu's items */
    L_MENU_O, /* the chosen one */
    L_HEAD,   /* FIELD SELECT */
    L_NAME,   /* a card's table name */
    L_BEST,   /* the best score's label */
    L_SPEED,  /* BALL SPEED */
    L_CHOICE, /* its two choices */
    L_HINT,   /* the words beside the buttons */
    L_BUTTON, /* the buttons' letters */
    L_DELETE, /* the delete question */
    L_DIGITS, /* the best score (its digits were pictures each, cropped to
               * their ink: the font's even digits, closer, as wide) */
};

static const struct
{
    int font;
    bool outline;
    float tracking;
} kLooks[] = {
    [L_PRESS] = {FE_FONT_BLACK, true, .08f},  [L_MENU] = {FE_FONT_BLACK, false, .04f},
    [L_MENU_O] = {FE_FONT_BLACK, true, .04f}, [L_HEAD] = {FE_FONT_BLACK, false, .12f},
    [L_NAME] = {FE_FONT_BLACK, true, .08f},   [L_BEST] = {FE_FONT_BLACK, false, .08f},
    [L_SPEED] = {FE_FONT_BLACK, false, .16f}, [L_CHOICE] = {FE_FONT_BLACK, false, .02f},
    [L_HINT] = {FE_FONT_BOLD, false, 0},      [L_BUTTON] = {FE_FONT_BLACK, false, 0},
    [L_DELETE] = {FE_FONT_BLACK, true, .04f}, [L_DIGITS] = {FE_FONT_BLACK, false, -.015f},
};

static FeTextStyle Look(int look, float px, Col c)
{
    FeTextStyle st = {kLooks[look].font, px, {c.r, c.g, c.b, c.a}, {0}, 0, {0}, {0}, 0, .5f, kLooks[look].tracking};

    if (kLooks[look].outline)
        ColTo(st.outline, kNavy), st.outlineWidth = .14f;
    return st;
}

/* The width of s in look at font size px, its letters' spacing between them
 * only (as the pictures were cropped). */
static float TextWidth(int look, const char *s, float px)
{
    FeTextStyle st = Look(look, px, kWhite);

    return FeDraw_TextWidth(s, &st) - kLooks[look].tracking * px;
}

/* The size, at most px, at which s fits in width (0: any). */
static float FitSize(int look, const char *s, float px, float width)
{
    float w = TextWidth(look, s, px);

    return width > 0 && w > width ? fmaxf(px * width / w, px * .25f) : px;
}

/* s centred on (x, y) in m's space (y the middle of its capitals), its font
 * size px, smaller if need be to fit in width. */
static void TextM(int look, const char *s, Mat m, float x, float y, float px, Col c, float alpha, float width)
{
    FeTextStyle st;

    px = FitSize(look, s, px, width);
    st = Look(look, px, c);
    /* (FeDraw_Text centres the spacing after the last letter too.) Outlined
     * letters overlap their neighbours' outlines: see through, they are
     * drawn whole first, so that they fade as one picture. */
    if (kLooks[look].outline && alpha < .999f)
    {
        if (alpha <= 0)
            return;
        FeDraw_BeginGroup();
        FeDraw_Text(s, m.m, x + kLooks[look].tracking * px / 2, y, &st, 1);
        FeDraw_EndGroup(alpha);
    }
    else
        FeDraw_Text(s, m.m, x + kLooks[look].tracking * px / 2, y, &st, alpha);
}

static void Text(int look, const char *s, float x, float y, float px, Col c, float alpha, float width)
{
    TextM(look, s, kIdentity, x, y, px, c, alpha, width);
}

static void Pokeball(float x, float y, float r, float rot, float alpha)
{
    Sprite(P_POKEBALL, MatTRS(x, y, rot, 1, 1), -r, -r, 2 * r, 2 * r, Tint(kWhite, alpha));
}

static void Box(Mat m, float w, float h, float radius, Col top, Col bottom, Col border, float borderW, float alpha)
{
    FeBox b = {0};

    ColTo(b.top, top), ColTo(b.bottom, bottom), ColTo(b.border, border);
    b.borderWidth = borderW, b.radius = radius;
    FeDraw_Box(m.m, w, h, &b, alpha);
}

static void Shadow(Mat m, float w, float h, float radius, float blur, Col c)
{
    float col[4];

    ColTo(col, c);
    FeDraw_BoxShadow(m.m, w, h, radius, blur, col);
}

/* A face button (FE_BTN_A or B) as a disc of colour c, its letter ink, as on
 * Nintendo's; with another controller or the keyboard, its own (light: on a
 * dark box). */
static void Button(int button, float x, float y, float s, Col c, Col ink, float alpha)
{
    if (gFeUi.glyphs == FE_GLYPHS_KEYBOARD || NxPlatform_PadStyle() != NX_PAD_NINTENDO)
    {
        FeUi_GlyphLight(ink.r < .5f);
        FeUi_Glyph(button, x, y, s * 1.24f, alpha);
        FeUi_GlyphLight(false);
        return;
    }
    Disc(x, y, s * .62f, c);
    Flush(kIdentity, alpha);
    Text(L_BUTTON, button == FE_BTN_A ? "A" : "B", x, y, s * .72f, ink, alpha, 0);
}

/* A face button and its word; returns the width used. */
static float Hint(int button, const char *word, float x, float y, float s, float alpha)
{
    Button(button, x, y, s, (Col){kNavy.r, kNavy.g, kNavy.b, .85f}, kWhite, alpha);
    Text(L_HINT, word, x + s * .9f + TextWidth(L_HINT, word, s * .62f) / 2, y, s * .62f,
         (Col){kNavy.r, kNavy.g, kNavy.b, 1}, .85f * alpha, 0);
    return s * .9f + TextWidth(L_HINT, word, s * .62f);
}

/* How wide the strip below is. */
static float HintBarWidth(void)
{
    const float hs = 38;
    const char *select = FeText(TX_TITLE_SELECT), *back = FeText(TX_TITLE_BACK);

    if (FeUi_ByTouch())
        return fmaxf(190, TextWidth(L_HINT, back, 36) + 80);
    return hs * (.75f + .62f + .9f + 1.1f + .9f + .75f) + TextWidth(L_HINT, select, hs * .62f)
           + TextWidth(L_HINT, back, hs * .62f);
}

/* The A/B strip, sized to what it holds. */
static void HintBar(float alpha)
{
    float hs = 38, pad = hs * .75f, w1, bw = HintBarWidth(), bh = hs * 1.9f, x0, y = sH - 60, x;
    const char *select = FeText(TX_TITLE_SELECT), *back = FeText(TX_TITLE_BACK);

    if (alpha <= 0)
        return;
    if (FeUi_ByTouch())
    {
        /* Just the way back, a button: the rest is tapped where it is. */
        bh = 92, y = sH - 78;
        x = sLand ? sW - bw / 2 - 40 : sW / 2;
        Shadow(MatT(x, y + 8), bw, bh, bh / 2, 20, (Col){10 / 255.0f, 20 / 255.0f, 48 / 255.0f, .35f * alpha});
        Box(MatT(x, y), bw, bh, bh / 2, kWhite, HEX(0xe9f0fb, 1), HEX(0x2c63b9, .35f), 4, alpha);
        Text(L_HINT, back, x, y, 36, kNavy, alpha, 0);
        if (alpha > .5f)
            AddHit(FE_HIT_B, 0, x, y, bw + 20, bh * 1.3f);
        return;
    }
    w1 = hs * .9f + TextWidth(L_HINT, select, hs * .62f) + hs * 1.1f;
    x0 = sLand ? sW - bw - 40 : (sW - bw) / 2;
    Box(MatT(x0 + bw / 2, y), bw, bh, bh / 2, (Col){1, 1, 1, .88f}, (Col){1, 1, 1, .88f}, kWhite, 0, alpha);
    x = x0 + pad + hs * .62f;
    Hint(FE_BTN_A, select, x, y, hs, alpha);
    Hint(FE_BTN_B, back, x + w1, y, hs, alpha);
    if (alpha > .5f)
    {
        float split = x + w1 - hs * .75f;
        AddHit(FE_HIT_A, 0, (x0 + split) / 2, y, split - x0, bh * 1.3f);
        AddHit(FE_HIT_B, 0, (split + x0 + bw) / 2, y, x0 + bw - split, bh * 1.3f);
    }
}

/* ---------- title ---------- */

static struct
{
    int screen;
    float enterT;   /* when this screen came up */
    float logoT;    /* the logo's build starts here (far back: already built) */
    float menuK;    /* 0 title .. 1 menu, eased as it moves */
    float menuOpenT;
    int cursor, cursorPrev;
    float cursorT;
    bool cursorJump; /* the next move is a tap's (FeMenu_CursorJump) */
    float chosenT;
    float deleteK;
    /* The pokeball wipe between the menus, in place of the game's white
     * fade: it closes while the screen being left fades out and opens on
     * the next as that fades in. */
    bool wipe;
    int wipeFrom; /* the screen it closes over */
    /* Field select */
    int field, fieldPrev;
    float fieldT;
    int pick[2];  /* the field chosen on each page */
    float pageK;  /* 0 the first page .. 1 the second, eased as it moves */
    float drawerK;
    float modesK; /* the switch of the modes: 1 there .. 0 the console's name in its place */
    bool savedDrawer; /* what the drawer asks for */
    bool gbNew;
    int speed, speedPrev;
    float speedT;
    int classic; /* the next game's mode, as last drawn */
    float modeT;
    float goT;
    float lastT;
} S;

#define T_PINBALL .78f
#define T_SNAP 1.75f
static const float kBall[3] = {439, 363, 356}; /* the logo's pokeball: centre, radius */
#define LOGO_W 1319.0f
#define LOGO_H 726.0f

static void TitleBackground(float t)
{
    float step = 7, off = fmodf(t * 14, step);

    Quad4(0, -sAbove, sW, -sAbove, sW, sH + sBelow, 0, sH + sBelow, kWhite, kWhite, HEX(0xdfe9f3, 1), HEX(0xdfe9f3, 1));
    for (float y = -step * (1 + ceilf(sAbove / step)) + off; y < sH + sBelow; y += step)
        Rect(0, y, sW, 2.2f, (Col){170 / 255.0f, 195 / 255.0f, 220 / 255.0f, .16f});
    Flush(kIdentity, 1);
    /* Large faint pokeball outlines drifting across. */
    for (int i = 0; i < 6; i++)
    {
        float r = 180 + 90 * (i % 3), sp = 18 + 7 * i;
        float x = (fmodf(i * .37f + t * sp / sW, 1.4f) - .2f) * sW;
        float y = fmodf(i * .61f + .1f, 1) * sH + sinf(t * .4f + i) * 30;
        float rot = t * .15f * (i % 2 ? 1 : -1) + i;
        Col c = {44 / 255.0f, 99 / 255.0f, 185 / 255.0f, .07f};

        Ring(0, 0, r, 26, c);
        Line(-r, 0, -r * .32f, 0, 26, c);
        Line(r * .32f, 0, r, 0, 26, c);
        Ring(0, 0, r * .32f, 26, c);
        Flush(MatTRS(x, y, rot, 1, 1), 1);
    }
}

/* Sun rays behind the finished logo. */
static void Rays(float x, float y, float R, float t, float a)
{
    const int n = 18;
    Col c0 = {1, 207 / 255.0f, 31 / 255.0f, .55f}, c1 = c0, c2 = c0;

    if (a <= 0)
        return;
    c1.a = .18f, c2.a = 0;
    for (int i = 0; i < n; i++)
    {
        float a0 = i * 2 * PI / n, a1 = a0 + PI / n;
        for (int s = 0; s < 3; s++)
        {
            float b0 = Lerp(a0, a1, s / 3.0f), b1 = Lerp(a0, a1, (s + 1) / 3.0f);
            float r1 = R * .45f;
            V(0, 0, c0), V(cosf(b0) * r1, sinf(b0) * r1, c1), V(cosf(b1) * r1, sinf(b1) * r1, c1);
            Quad4(cosf(b0) * r1, sinf(b0) * r1, cosf(b0) * R, sinf(b0) * R, cosf(b1) * R, sinf(b1) * R,
                  cosf(b1) * r1, sinf(b1) * r1, c1, c2, c2, c1);
        }
    }
    Flush(MatTRS(x, y, t * .12f, 1, 1), a * .9f);
}

typedef struct
{
    float s, x, y;
} Place;

/* Where the logo sits: its centre, the size of one logo pixel. */
static Place LogoPlace(float menuK)
{
    Place a, b;
    float k = InOut(menuK);

    if (sLand)
    {
        a = (Place){fminf(sW * .62f / LOGO_W, sH * .58f / LOGO_H), sW / 2, sH * .43f};
        b = (Place){fminf(sW * .44f / LOGO_W, sH * .52f / LOGO_H), sW * .31f, sH * .47f};
    }
    else
    {
        a = (Place){sW * .9f / LOGO_W, sW / 2, sH * .38f};
        b = (Place){sW * .8f / LOGO_W, sW / 2, sH * .24f};
    }
    return (Place){Lerp(a.s, b.s, k), Lerp(a.x, b.x, k), Lerp(a.y, b.y, k)};
}

/* Logo layer i turned and scaled about a pivot (logo pixels), within m. */
static void Layer(Mat m, int i, float px, float py, float dx, float dy, float sc, float rot, float alpha, float sx,
                  float sy)
{
    const Pic *p = &sPics[P_LOGO_0 + i];
    Mat l;

    if (alpha <= 0 || sc <= 0)
        return;
    l = MatMul(m, MatMul(MatTRS(px + dx, py + dy, rot, sc * sx, sc * sy), MatT(-px, -py)));
    Sprite(P_LOGO_0 + i, l, p->x, p->y, p->w, p->h, Tint(kWhite, alpha));
}

static float Shake(float t)
{
    static const float kShakes[2][2] = {{T_PINBALL, 14}, {T_SNAP, 6}};
    float a = 0;

    for (int i = 0; i < 2; i++)
    {
        float k = t - kShakes[i][0];
        if (k >= 0 && k < .5f)
            a += kShakes[i][1] * expf(-k * 9) * sinf(k * 70);
    }
    return a;
}

/* Stars and dots thrown from where PINBALL lands (logo pixels). */
static void Dust(Mat m, float t)
{
    float k = t - T_PINBALL;

    if (k < 0 || k > 1)
        return;
    for (int i = 0; i < 26; i++)
    {
        float a = PI + i / 25.0f * PI + sinf(i * 7.3f) * .15f;
        float v = 520 + 380 * ((i * 37) % 11) / 11.0f;
        float x = 610 + cosf(a) * v * k * (1.1f - .45f * k) * (i % 2 ? 1.3f : 1);
        float y = 619 + sinf(a) * v * k * .35f + 420 * k * k;
        float s = (14 + (i % 4) * 6) * (1 - k);
        Col c = i % 3 == 0 ? kYellow : i % 3 == 1 ? kWhite : HEX(0x9cc3ff, 1);

        if (i % 2)
            for (int j = 0; j < 8; j++)
            {
                float r0 = j % 2 ? s * .45f : s, r1 = (j + 1) % 2 ? s * .45f : s;
                float b0 = j * PI / 4 + k * 4, b1 = (j + 1) * PI / 4 + k * 4;
                V(x, y, c), V(x + cosf(b0) * r0, y + sinf(b0) * r0, c), V(x + cosf(b1) * r1, y + sinf(b1) * r1, c);
            }
        else
            Disc(x, y, s * .6f, c);
    }
    Flush(m, 1 - k);
}

/* The logo built piece by piece (m: logo pixels to design units). */
static void LogoBuild(Mat m, float t)
{
    /* Pokeball: spins in, then its trail streaks out to the right from
     * behind it (layer 0 split in two, menu_art.py). */
    {
        float k = Tw(t, 0, .5f);
        float sc = OutBack(k, 2.2f), rot = (1 - OutCubic(k)) * -PI * 1.6f;
        float wipe = OutCubic(Tw(t, .38f, .32f));
        const Pic *tr = &sPics[P_LOGO_TRAIL], *ba = &sPics[P_LOGO_BALL];

        if (wipe > 0)
        {
            Mat l = MatMul(m, MatMul(MatTRS(kBall[0], kBall[1], 0, wipe, 1), MatT(-kBall[0], -kBall[1])));
            Sprite(P_LOGO_TRAIL, l, tr->x, tr->y, tr->w, tr->h, FE_TINT_NONE);
        }
        if (k > 0)
        {
            Mat l = MatMul(m, MatMul(MatTRS(kBall[0], kBall[1], rot, sc, sc), MatT(-kBall[0], -kBall[1])));
            Sprite(P_LOGO_BALL, l, ba->x, ba->y, ba->w, ba->h, Tint(kWhite, Clamp01(k * 4)));
        }
        if (wipe > 0 && wipe < 1)
        {
            for (int i = 0; i < 5; i++)
            {
                float y = 150 + i * 120 + i * 18, x0 = kBall[0] + (LOGO_W - kBall[0]) * wipe;
                Line(x0 + 30 + i * 25, y, x0 + 190 + i * 40, y, 10 - i, (Col){kNavy.r, kNavy.g, kNavy.b, (1 - wipe) * .8f});
            }
            Flush(m, 1);
        }
    }
    /* Ring of light where the ball lands. */
    {
        float k = Tw(t, .42f, .45f);
        if (k > 0 && k < 1)
        {
            Ring(kBall[0], kBall[1], kBall[2] * (1 + k * .35f), 40 * (1 - k), kWhite);
            Flush(m, 1 - k);
        }
    }
    /* PINBALL falls and lands with a squash. */
    {
        float k = Tw(t, T_PINBALL - .3f, .3f), q = t - T_PINBALL;
        float sq = q > 0 ? expf(-q * 7) * sinf(q * 26) : 0;
        Layer(m, 3, 610, 619, 0, (1 - InCubic(k)) * -900, 1, 0, k > 0 ? 1 : 0, 1 + sq * .12f, 1 - sq * .16f);
    }
    /* Poke drops in with a tilt and an elastic settle. */
    {
        float k = Tw(t, 1.0f, .55f), e = OutElastic(k);
        Layer(m, 6, 528, 349, 0, (1 - e) * -700, Lerp(.6f, 1, e), (1 - e) * -.35f, Clamp01(k * 5), 1, 1);
    }
    /* RUBY & SAPPHIRE rises; the two small balls roll in from the sides. */
    {
        float k = OutBack(Tw(t, 1.25f, .4f), 1.7f), r = OutCubic(Tw(t, 1.3f, .55f));
        Layer(m, 5, 591, 661, 0, (1 - k) * 110, 1, 0, Clamp01(Tw(t, 1.25f, .1f)), 1, 1);
        Layer(m, 1, 226.5f, 661.5f, (1 - r) * -420, 0, 1, (1 - r) * -PI * 4, Clamp01(r * 6), 1, 1);
        Layer(m, 2, 956.5f, 661.5f, (1 - r) * 420, 0, 1, (1 - r) * PI * 4, Clamp01(r * 6), 1, 1);
    }
    /* NEW pops with a spin. */
    {
        float k = Tw(t, 1.5f, .6f);
        Layer(m, 4, 176, 268, 0, 0, OutElastic(k), (1 - OutCubic(k)) * PI * 2, Clamp01(k * 6), 1, 1);
    }
    Dust(m, t);
}

/* The finished logo: one picture, NEW on its own, a periodic shine. */
static void LogoDone(Mat m, float t, float shine)
{
    const Pic *b = &sPics[P_LOGO_BASE]; /* (larger than the logo: its border) */
    FeTint tint = FE_TINT_NONE;
    float p = fmodf(fmodf(t - 2.4f, 3) + 3, 3), k = p < .5f ? sinf(p / .5f * PI) : 0;

    if (shine >= 0 && shine <= 1)
    {
        /* A slanted band crossing the logo (u = (x + .35 y - centre) / 160). */
        float xc = Lerp(-500, LOGO_W + 500, InOut(shine));
        tint.sheen[0] = 1 / 160.0f, tint.sheen[1] = .35f / 160, tint.sheen[2] = -xc / 160, tint.sheen[3] = .75f;
    }
    Sprite(P_LOGO_BASE, m, b->x, b->y, b->w, b->h, tint);
    {
        const Pic *n = &sPics[P_LOGO_4];
        Mat l = MatMul(m, MatMul(MatTRS(176, 268, sinf(p * 30) * .05f * k, 1 + .12f * k, 1 + .12f * k), MatT(-176, -268)));
        Sprite(P_LOGO_4, l, n->x, n->y, n->w, n->h, tint);
    }
}

static void DrawLogo(float t, Place place)
{
    bool done = t >= T_SNAP;
    float bob = done ? sinf((t - T_SNAP) * 1.6f) * 6 : 0;
    Mat m = MatMul(MatTRS(place.x, place.y + Shake(t) + bob, 0, place.s, place.s), MatT(-LOGO_W / 2, -LOGO_H / 2));

    if (!done)
    {
        LogoBuild(m, t);
        return;
    }
    {
        float k = Tw(t, T_SNAP, .45f), sc = Lerp(1.06f, 1, OutBack(k, 3));
        const Pic *sh = &sPics[P_LOGO_SHADOW], *ou = &sPics[P_LOGO_OUTLINE];
        float sh0 = t - T_SNAP - .25f, cyc = sh0 < 1 ? sh0 / .8f : fmodf(sh0 - 1, 6) / .8f;

        Sprite(P_LOGO_SHADOW, m, sh->x, sh->y + 22, sh->w * 2.0f, sh->h * 2.0f, Tint(kWhite, Clamp01(k * 3)));
        m = MatMul(m, MatMul(MatTRS(LOGO_W / 2, LOGO_H / 2, 0, sc, sc), MatT(-LOGO_W / 2, -LOGO_H / 2)));
        /* A white halo of the outline grows out behind as it snaps on. */
        if (k < 1)
        {
            float hs = 1 + OutCubic(k) * .12f;
            Mat h = MatMul(m, MatMul(MatTRS(LOGO_W / 2, LOGO_H / 2, 0, hs, hs), MatT(-LOGO_W / 2, -LOGO_H / 2)));
            Sprite(P_LOGO_OUTLINE, h, ou->x, ou->y, ou->w, ou->h, Tint(kWhite, (1 - k) * .85f));
        }
        LogoDone(m, t, cyc);
    }
}

/* The title menu's rows as shown: the game's, with the port's COLLECTION
 * after POKéDEX (fe_collection.h) and its e-READER last (fe_ereader.h). */
static int DexRow(const FeMenuState *st)
{
    return st->hasSave ? 2 : 1;
}

static int MenuRow(const FeMenuState *st)
{
    if (st->onCollection)
        return DexRow(st) + 1;
    if (st->onEreader)
        return st->hasSave ? 6 : 5;
    return st->cursor + (st->cursor > DexRow(st));
}

static void DrawMenu(const FeMenuState *st, float t)
{
    int n = (st->hasSave ? 5 : 4) + 2, dexRow = DexRow(st);
    float cx, y0, pw, ph, gap, chK, selY;
    float open = S.menuK;
    /* The last item is in its place when the menu is fully open, however many there are. */
    float stagger = fminf(.07f, (1 - .45f - .27f) / (n - 1));

    if (sLand)
    {
        pw = fminf(sW * .34f, 640), ph = n > 5 ? 96 : 104, gap = n > 5 ? 20 : 26;
        cx = sW * .73f, y0 = sH * .47f - (n * ph + (n - 1) * gap) / 2;
    }
    else
    {
        /* From under the logo to above the hints: where they do not fit so
         * (a 3:4 picture), the rows start higher, then come smaller. */
        Place logo = LogoPlace(1);
        float top = logo.y + LOGO_H * logo.s / 2 + 20, bottom = sH - 140, total;

        pw = sW * .74f, ph = n > 5 ? 108 : 118, gap = n > 5 ? 26 : 40;
        cx = sW / 2, y0 = sH * .52f;
        total = n * ph + (n - 1) * gap;
        if (y0 + total > bottom)
        {
            float fit;

            y0 = fmaxf(top, bottom - total);
            fit = fminf(1, (bottom - y0) / total);
            ph *= fit, gap *= fit;
        }
    }
    chK = Spring(t - S.cursorT, .4f);
    selY = Lerp(y0 + S.cursorPrev * (ph + gap), y0 + S.cursor * (ph + gap), Clampf(chK, 0, 1.2f));
    for (int i = 0; i < n; i++)
    {
        /* Items come in one after another as the menu opens (and leave so). */
        float k = OutBack(Clamp01((open - .45f - i * stagger) / .27f), 1.4f);
        float y = y0 + i * (ph + gap), off = sLand ? (1 - k) * sW * .5f : 0, offY = sLand ? 0 : (1 - k) * sH * .4f;
        bool sel = i == S.cursor;
        float selK = sel ? Clamp01(chK) : (i == S.cursorPrev ? 1 - Clamp01(chK) : 0);
        float press = sel && t - S.chosenT < .3f ? sinf((t - S.chosenT) / .3f * PI) : 0;
        float sc = 1 + .06f * selK - .05f * press;
        static const int kItems[] = {TX_TITLE_GAME_START, TX_TITLE_CONTINUE, TX_TITLE_POKEDEX, TX_TITLE_OPTIONS,
                                     TX_TITLE_HI_SCORE};
        bool collection = i == dexRow + 1, ereader = i == n - 1;
        int item = i - (i > dexRow); /* the game's (its cursor's) */
        const char *word = collection ? FeText(TX_COLLECTION_MENU)
                           : ereader  ? FeText(TX_EREADER_MENU)
                                      : FeText(kItems[st->hasSave ? item : (item == 0 ? 0 : item + 1)]); /* CONTINUE second */
        Mat m;

        if (k <= 0)
            continue;
        m = MatTRS(cx + off, y + ph / 2 + offY, 0, sc, sc);
        if (k > .9f)
            AddHit(FE_HIT_ITEM, collection ? FE_ITEM_COLLECTION : ereader ? FE_ITEM_EREADER : item, cx + off, y + ph / 2 + offY, pw * sc,
                   (ph + gap * .9f) * sc);
        Shadow(MatMul(m, MatT(0, 8)), pw, ph, ph / 2, 18, (Col){16 / 255.0f, 30 / 255.0f, 70 / 255.0f, .25f});
        Box(m, pw, ph, ph / 2, (Col){1, 1, 1, .94f}, (Col){1, 1, 1, .94f}, (Col){44 / 255.0f, 99 / 255.0f, 185 / 255.0f, .25f},
            selK > 0 ? 0 : 4, 1);
        if (selK > 0)
        {
            Box(m, pw, ph, ph / 2, HEX(0x3f82ea, 1), HEX(0x2350a6, 1), kWhite, 7, selK);
            Box(MatMul(m, MatT(0, -ph / 2 + 8 + ph * .16f)), pw - ph * .5f, ph * .32f, ph * .16f, (Col){1, 1, 1, .18f},
                (Col){1, 1, 1, .18f}, kWhite, 0, selK);
        }
        if (selK > .5f)
            TextM(L_MENU_O, word, m, 0, 0, ph * .42f, kWhite, 1, pw - ph * .8f);
        else
            TextM(L_MENU, word, m, 0, 0, ph * .42f, kNavy, 1, pw - ph * .8f);
        /* Something won and not looked at yet. */
        if (collection && st->collectionNew)
        {
            const char *tag = FeText(TX_OPTIONS_TAG_NEW);
            float size = ph * .2f, tw = TextWidth(L_BEST, tag, size) + size * 1.4f, tx = pw / 2 - tw / 2 - ph * .3f;

            Box(MatMul(m, MatT(tx, 0)), tw, size * 1.7f, size * .85f, kWhite, kWhite, HEX(0x1f9d55, 1), 3, k);
            TextM(L_BEST, tag, m, tx, 0, size, HEX(0x1f9d55, 1), k, 0);
        }
    }
    /* Pokeball cursors either side of the chosen item. */
    {
        float ca = Clamp01((open - .8f) / .2f);
        if (ca > 0)
        {
            float bounce = sinf(t * 5) * 8, r = ph * .36f;
            float spin = t - S.cursorT < .5f ? (1 - OutCubic(Tw(t, S.cursorT, .5f))) * PI * 3 : 0;
            Pokeball(cx - pw / 2 - r * 1.5f - bounce, selY + ph / 2, r, spin, ca);
            Pokeball(cx + pw / 2 + r * 1.5f + bounce, selY + ph / 2, r, -spin, ca);
        }
    }
    HintBar(Clamp01((open - .8f) / .2f));
}

/* The game's own question (L + left + R x3 on the title screen). */
static void DrawDelete(float k)
{
    float pw, ph = 300;
    Mat m;

    if (k <= 0)
        return;
    pw = fminf(sW * .8f, 900);
    AddHit(FE_HIT_NONE, 0, sW / 2, sH / 2, sW * 2, sH * 2); /* the question covers the menu */
    Box(MatT(sW / 2, sH / 2), sW * 2, sH * 2, 0, (Col){0, 0, 0, .45f}, (Col){0, 0, 0, .45f}, kWhite, 0, Clamp01(k));
    m = MatTRS(sW / 2, sH / 2 + (1 - k) * 60, 0, 1, 1);
    Shadow(MatMul(m, MatT(0, 10)), pw, ph, 40, 30, (Col){0, 0, 0, .45f});
    Box(m, pw, ph, 40, (Col){14 / 255.0f, 24 / 255.0f, 56 / 255.0f, .96f}, (Col){14 / 255.0f, 24 / 255.0f, 56 / 255.0f, .96f},
        kWhite, 6, Clamp01(k));
    Text(L_DELETE, FeText(TX_TITLE_DELETE_SAVE), sW / 2, sH / 2 - 50 + (1 - k) * 60, 54, kWhite, Clamp01(k), pw - 90);
    if (FeUi_ByTouch())
    {
        for (int i = 0; i < 2; i++)
        {
            float bw = 260, bh = 92, x = sW / 2 + (i ? 1 : -1) * (bw / 2 + 18), y = sH / 2 + 70 + (1 - k) * 60;

            Box(MatT(x, y), bw, bh, bh / 2, i ? kWhite : HEX(0x3f82ea, 1), i ? kWhite : HEX(0x2350a6, 1), kWhite, i ? 0 : 5,
                Clamp01(k));
            Text(L_HINT, FeText(i ? TX_TITLE_NO : TX_TITLE_YES), x, y, 40, i ? kNavy : kWhite, Clamp01(k), bw - 50);
            if (k > .5f)
                AddHit(i ? FE_HIT_B : FE_HIT_A, 0, x, y, bw + 20, bh * 1.3f);
        }
    }
    else
    {
        const char *yes = FeText(TX_TITLE_YES), *no = FeText(TX_TITLE_NO);
        float hs = 44, w1 = hs * .9f + TextWidth(L_HINT, yes, hs * .62f) + hs * 1.6f;
        float w = w1 + hs * .9f + TextWidth(L_HINT, no, hs * .62f), x = sW / 2 - w / 2 + hs * .3f;
        float y = sH / 2 + 70 + (1 - k) * 60;
        if (k > .5f)
        {
            AddHit(FE_HIT_A, 0, x - hs * .7f + w1 / 2, y, w1, hs * 2.4f);
            AddHit(FE_HIT_B, 0, x + w1 - hs * .7f + (w - w1) / 2 + hs * .4f, y, w - w1 + hs * .8f, hs * 2.4f);
        }
        Button(FE_BTN_A, x, y, hs, kWhite, kNavy, Clamp01(k));
        Text(L_HINT, yes, x + hs * .9f + TextWidth(L_HINT, yes, hs * .62f) / 2, y, hs * .62f, kWhite, Clamp01(k), 0);
        Button(FE_BTN_B, x + w1, y, hs, kWhite, kNavy, Clamp01(k));
        Text(L_HINT, no, x + w1 + hs * .9f + TextWidth(L_HINT, no, hs * .62f) / 2, y, hs * .62f, kWhite, Clamp01(k), 0);
    }
}

/* One of its texts, from x; returns where it ends. */
static float CornerText(const char *text, float x, float y, float alpha)
{
    const float px = 26;
    float w = TextWidth(L_HINT, text, px);

    if (alpha > 0)
        Text(L_HINT, text, x + w / 2, y, px, kNavy, .6f * alpha, 0);
    return x + w;
}

/* The version and the build's number, the game's page (without its
 * "https://") and whether a newer version is out: small, from the bottom left
 * corner, clear of the phones' rounded corners. All in a line where it fits
 * beside the menu's hints; if not (in portrait), the news go above, and the
 * address leaves its place to the hints as the menu opens. */
static void DrawVersion(float alpha)
{
    const float left = 48, y = sH - 60, bar = HintBarWidth();
    const float room = (sLand ? sW - bar - 40 : (sW - bar) / 2) - 24; /* to here */
    const char *address = strstr(NX_GAME_SITE, "://");
    char page[128], news[80] = " · ";
    float x, end;

    if (alpha <= 0)
        return;
    snprintf(page, sizeof(page), " · %s", address != NULL ? address + 3 : NX_GAME_SITE);
    x = CornerText("v" NX_GAME_VERSION_TEXT, left, y, alpha);
    end = CornerText(page, x, y, 0);
    CornerText(page, x, y, end <= room ? alpha : alpha * (1 - Clamp01(S.menuK / .5f)));
    if (NxUpdate_Newer() == NULL)
        return;
    {
        const size_t n = strlen(news);

        FeTextf(TX_UPDATE_CORNER, news + n, sizeof(news) - n, NxUpdate_Newer());
        if (CornerText(news, end, y, 0) <= room)
            CornerText(news, end, y, alpha);
        else
            CornerText(news + n, left, y - 26 * 1.4f, alpha);
    }
}

static void DrawTitle(const FeMenuState *st, float t)
{
    float lt = t - S.logoT;
    Place place;

    TitleBackground(t);
    place = LogoPlace(S.menuK);
    Rays(place.x, place.y, fmaxf(sW, sH) * .75f, t, Tw(lt, T_SNAP, .8f));
    DrawLogo(lt, place);
    DrawVersion(Tw(lt, 2.5f, .4f)); /* with PRESS START */

    /* PRESS START (by touch, TAP TO START), with a pokeball either side. */
    if (S.menuK < .7f)
    {
        float a = Tw(lt, 2.5f, .4f), y = sLand ? sH * .86f : sH * .74f, size = sLand ? 58 : 64;
        float alpha = a * (.55f + .45f * cosf((t - 2.9f) * 3.4f)), sc = 1, hw, bob = sinf(t * 3.4f) * 10;
        Mat m;

        if (S.menuOpenT > -99)
        {
            float k = Tw(t, S.menuOpenT, .4f);
            alpha = (1 - k) * (k < .2f ? (((int)(k * 40)) % 2 ? .2f : 1) : 1);
            sc = 1 + k * .5f;
        }
        m = MatTRS(sW / 2, y, 0, sc, sc);
        {
            const char *word = FeText(FeUi_ByTouch() ? TX_TITLE_TAP_TO_START : TX_TITLE_PRESS_START);
            float fit = FitSize(L_PRESS, word, size, sW - 260);

            TextM(L_PRESS, word, m, 0, 0, fit, kWhite, alpha, 0);
            hw = TextWidth(L_PRESS, word, fit) / 2 + size * .9f;
        }
        Sprite(P_POKEBALL, MatMul(m, MatTRS(-hw - bob, 0, t * 3, 1, 1)), -size * .42f, -size * .42f, size * .84f, size * .84f,
               Tint(kWhite, alpha));
        Sprite(P_POKEBALL, MatMul(m, MatTRS(hw + bob, 0, -t * 3, 1, 1)), -size * .42f, -size * .42f, size * .84f, size * .84f,
               Tint(kWhite, alpha));
    }
    if (S.menuK > 0)
        DrawMenu(st, t);
    DrawDelete(S.deleteK);
}

/* ---------- field select ---------- */

/* How far the field select has gone to the classic mode: 0 .. 1. */
static float ClassicK(float t)
{
    float k = Tw(t, S.modeT, .22f);

    return S.classic ? OutCubic(k) : 1 - OutCubic(k);
}

static void FieldBackground(float t)
{
    float st = 90, off = fmodf(t * 40, st * 2);
    Col c0 = HEX(0x2fd36b, 1), c1 = HEX(0x0d8c45, 1), cm = {(c0.r + c1.r) / 2, (c0.g + c1.g) / 2, (c0.b + c1.b) / 2, 1};
    Col edge = {0, 40 / 255.0f, 15 / 255.0f, .45f}, clear = {0, 40 / 255.0f, 15 / 255.0f, 0};
    float r0 = fminf(sW, sH) * .3f, r1 = fmaxf(sW, sH) * .75f;

    float top = -sAbove, low = sH + sBelow, high = low - top;

    Quad4(0, top, sW, top, sW, low, 0, low, c0, cm, c1, cm);
    for (float x = -high - st * 2 + off; x < sW + high; x += st * 2)
        Quad4(x, top, x + st, top, x + st - high, low, x - high, low, (Col){1, 1, 1, .07f}, (Col){1, 1, 1, .07f},
              (Col){1, 1, 1, .07f}, (Col){1, 1, 1, .07f});
    /* Darker towards the edges. */
    for (int i = 0; i < 48; i++)
    {
        float a0 = i * 2 * PI / 48, a1 = (i + 1) * 2 * PI / 48;
        Quad4(sW / 2 + cosf(a0) * r0, sH / 2 + sinf(a0) * r0, sW / 2 + cosf(a0) * r1, sH / 2 + sinf(a0) * r1,
              sW / 2 + cosf(a1) * r1, sH / 2 + sinf(a1) * r1, sW / 2 + cosf(a1) * r0, sH / 2 + sinf(a1) * r0,
              clear, edge, edge, clear);
    }
    Flush(kIdentity, 1);
}

static const char *FieldName(int b)
{
    static const int kNames[] = {TX_TABLE_RUBY, TX_TABLE_SAPPHIRE, TX_GAMEBOY_RED, TX_GAMEBOY_BLUE};

    return FeText(kNames[b]);
}

/* The Game Boy tables' pictures, which are made from the player's ROM: each
 * pixel a square of GB_ZOOM, to stay sharp at any size. */
#define GB_ZOOM 4

static const Pic *GameBoyPicture(int table)
{
    enum { W = NX_GB_PICTURE_W * GB_ZOOM, H = NX_GB_PICTURE_H * GB_ZOOM };
    const uint32_t *from = NxGameBoy_Picture(table);
    Pic *pic = &sGbPics[table];
    uint32_t *big;

    if (pic->tex != NULL || from == NULL || (big = malloc(W * H * sizeof(*big))) == NULL)
        return pic;
    for (int y = 0; y < H; y++)
        for (int x = 0; x < W; x++)
            big[y * W + x] = from[y / GB_ZOOM * NX_GB_PICTURE_W + x / GB_ZOOM];
    *pic = (Pic){NxGfx_CreateTexture(W, H, NXG_RGBA8, 0, 0, NXG_SAMPLE_MIPMAPS, 0), W, H, 0, 0};
    if (pic->tex != NULL)
    {
        NxGfx_Upload(pic->tex, 0, 0, 0, W, H, big, 0);
        NxGfx_GenerateMipmaps(pic->tex);
    }
    free(big);
    return pic;
}

/* A field's picture in a mode. Red's and Blue's new ones are shown only with
 * their ROM and where they can be played so, and are the classic ones if the
 * import did not make them (it takes their 3D models: bridge/nx_rom_record.c). */
static const Pic *CardPicture(int b, bool classic)
{
    if (b < 2)
        return &sPics[(classic ? P_CLASSIC_RUBY : P_BOARD_RUBY) + b];
    if (!classic && S.gbNew && sPics[P_BOARD_RED + b - 2].tex != NULL && GameBoyPicture(b - 2)->tex != NULL)
        return &sPics[P_BOARD_RED + b - 2];
    return GameBoyPicture(b - 2);
}

static void DrawCard(int b, float x, float y, float w, float h, float t, float selK, float enterK, float press)
{
    float flip = fabsf(cosf((1 - OutCubic(enterK)) * PI / 2));
    float sc = Lerp(.88f, 1.06f, selK) * (1 - .04f * press);
    float lift = selK * (18 + sinf(t * 2.2f) * 6), R = 34, m0 = 18, top = 92;
    Mat m;

    if (enterK <= 0)
        return;
    m = MatTRS(x, y - lift + (1 - OutCubic(enterK)) * sH * .3f, selK * sinf(t * 1.4f) * .012f, sc * flip, sc);
    if (enterK > .9f)
        AddHit(FE_HIT_CARD, b, x, y - lift, w * sc, h * sc);
    /* Glow in the board's colour when chosen, a plain shadow otherwise. */
    if (selK > 0)
        Shadow(MatMul(m, MatT(0, Lerp(14, 26, selK))), w, h, R, Lerp(20, 70, selK),
               (Col){kBoardC1[b].r, kBoardC1[b].g, kBoardC1[b].b, selK});
    Shadow(MatMul(m, MatT(0, 14)), w, h, R, 20, (Col){0, 0, 0, .4f * (1 - selK)});
    Box(m, w, h, R, HEX(0xffd36a, 1), HEX(0xe38a1f, 1), kWhite, 0, 1);
    /* The board's picture, panning slowly; dimmed when not chosen. The
     * classic one comes and goes over the new one. */
    for (int classic = 0; classic < 2; classic++)
    {
        const Pic *pic = CardPicture(b, classic);
        FeBox box = {0};
        float alpha = classic ? ClassicK(t) : 1;
        float iw = w - 2 * m0, ih = h - top - m0, z, pan = sinf(t * .35f) * .5f + .5f;
        float uw, uh;

        if (alpha <= 0 || (classic && pic->tex == NULL))
            continue;
        if (pic->tex != NULL)
        {
            z = fmaxf(iw / pic->w, ih / pic->h) * Lerp(1.04f, 1.14f, selK);
            uw = iw / (pic->w * z), uh = ih / (pic->h * z);
            box.picture = pic->tex;
            box.uv[0] = (1 - uw) / 2, box.uv[2] = box.uv[0] + uw;
            box.uv[1] = (1 - uh) * pan, box.uv[3] = box.uv[1] + uh;
        }
        if (pic->tex != NULL)
            ColTo(box.top, (Col){10 / 255.0f, 20 / 255.0f, 40 / 255.0f, 1}), memcpy(box.bottom, box.top, sizeof(box.top));
        else
            ColTo(box.top, kBoardC1[b]), ColTo(box.bottom, kBoardC2[b]);
        box.darken = (1 - selK) * .55f;
        box.radius = R * .6f;
        ColTo(box.border, (Col){120 / 255.0f, 60 / 255.0f, 0, .6f});
        box.borderWidth = 5;
        FeDraw_Box(MatMul(m, MatT(0, (top - m0) / 2)).m, iw, ih, &box, alpha);
        if (b >= 2 && pic->tex == NULL) /* (no ROM yet) */
            Sprite(P_POKEBALL, MatMul(m, MatT(0, (top - m0) / 2)), -iw * .27f, -iw * .27f, iw * .54f, iw * .54f, Tint(kWhite, .3f));
    }
    /* Name tab */
    Box(MatMul(m, MatT(0, -h / 2 + m0 + (top - m0 * 1.6f) / 2)), w - 2 * m0, top - m0 * 1.6f, R * .55f, kBoardC1[b],
        kBoardC2[b], kWhite, 0, 1);
    TextM(L_NAME, FieldName(b), MatMul(m, MatT(0, -h / 2 + m0 + (top - m0 * 1.6f) / 2)), 0,
          0, 44, kWhite, Lerp(.75f, 1, selK), w - 2 * m0 - 30);
}

/* A pokeball with speed lines behind it, running at the ball's speed. */
static void SpeedIcon(Mat m, float r, float t, bool fast, bool on)
{
    int n = fast ? 3 : 2;
    float rate = fast ? 2.4f : .7f;

    for (int i = 0; i < n; i++)
    {
        float yy = (i - (n - 1) / 2.0f) * r * .62f, len = r * (fast ? 1.5f : .9f);
        float ph = fmodf(t * rate + i * .37f, 1), x0 = -r * 1.25f - ph * r * .6f;
        Col c = on ? (Col){kNavy.r, kNavy.g, kNavy.b, 1 - ph * .7f} : (Col){1, 1, 1, .5f - ph * .35f};
        Line(x0, yy, x0 - len, yy, r * .22f, c);
    }
    Flush(m, 1);
    Sprite(P_POKEBALL, MatMul(m, MatTRS(0, 0, t * (fast ? 9 : 2.5f) * (on ? 1 : .3f), 1, 1)), -r, -r, 2 * r, 2 * r,
           Tint(kWhite, on ? 1 : .6f));
}

/* Ball speed: a drawer out from under the chosen card. */
static void DrawSpeed(int b, float x, float y, float cw, float dh, float k, float t)
{
    float dw = cw * .9f, slide = Clampf(k, 0, 1.2f), a = Clamp01(k * 3);
    float ck = S.speedT < -99 ? 1 : Clampf(Spring(t - S.speedT, .35f), 0, 1.15f);
    float chw = (dw - 60) / 2, chh = dh * .44f, cy = dh * .44f;
    Mat m = MatT(x, y - dh * .55f + slide * dh * .55f);

    Shadow(MatMul(m, MatT(0, dh * .25f + 10)), dw, dh * 1.1f, 30, 12, (Col){0, 0, 0, .4f * a});
    Box(MatMul(m, MatT(0, dh * .25f)), dw, dh * 1.1f, 30, (Col){14 / 255.0f, 24 / 255.0f, 56 / 255.0f, .95f},
        (Col){14 / 255.0f, 24 / 255.0f, 56 / 255.0f, .95f}, kBoardC1[b], 5, a);
    Text(L_SPEED, FeText(S.savedDrawer ? TX_GAMEBOY_SAVED : TX_TITLE_BALL_SPEED), x, m.m[5] + dh * .05f, dh * .16f, kYellow, a, dw - 50);
    for (int i = 0; i < 2; i++)
    {
        bool on = i == S.speed;
        float kk = on ? ck : (i == S.speedPrev && S.speedT > -99 ? 1 - ck : 0);
        float sc = 1 + .06f * Clampf(kk, 0, 1.15f) - .06f;
        Mat c = MatMul(m, MatTRS((i ? 1 : -1) * (chw / 2 + 10), cy, 0, sc, sc));

        if (a > .5f)
            AddHit(FE_HIT_SPEED, i, c.m[4], c.m[5], chw, chh);

        Box(c, chw, chh, chh * .3f, (Col){1, 1, 1, .1f}, (Col){1, 1, 1, .1f}, kWhite, 0, a);
        if (kk > 0)
            Box(c, chw, chh, chh * .3f, kWhite, kWhite, kBoardC1[b], 5, a * Clamp01(kk));
        if (S.savedDrawer && i == 0) /* the saved game: on from where it was */
        {
            Mat at = MatMul(c, MatT(0, -chh * .14f));
            float r = chh * .19f;
            Col ink = kk > .5f ? kNavy : (Col){1, 1, 1, .6f};

            V(-r * .7f, -r, ink), V(r, 0, ink), V(-r * .7f, r, ink);
            Flush(at, a);
        }
        else if (S.savedDrawer)
            Sprite(P_POKEBALL, MatMul(c, MatTRS(0, -chh * .14f, kk > .5f ? t * 2 : 0, 1, 1)), -chh * .2f, -chh * .2f, chh * .4f,
                   chh * .4f, Tint(kWhite, a * (kk > .5f ? 1 : .6f)));
        else
            SpeedIcon(MatMul(c, MatT(0, -chh * .14f)), chh * .2f, t, i == 0, kk > .5f);
        TextM(L_CHOICE, FeText(S.savedDrawer ? (i ? TX_GAMEBOY_NEW : TX_GAMEBOY_GO_ON) : i ? TX_TITLE_SPEED_SLOW : TX_TITLE_SPEED_NORMAL), MatMul(c, MatT(0, chh * .29f)), 0, 0,
              chh * .24f, kk > .5f ? kNavy : (Col){1, 1, 1, 1}, a * (kk > .5f ? 1 : .6f), chw - 24);
    }
}

/* New or classic: a switch under the title. */
static void DrawMode(float x, float y, float w, float h, float t, float alpha)
{
    static const int kWords[] = {TX_TITLE_MODE_NEW, TX_TITLE_MODE_CLASSIC};
    float k = ClassicK(t), half = w / 2 - 10;
    Mat m = MatT(x, y);

    if (alpha <= 0)
        return;
    Shadow(MatMul(m, MatT(0, 7)), w, h, h / 2, 16, (Col){0, 0, 0, .35f * alpha});
    Box(m, w, h, h / 2, kNavy, kNavy, kWhite, 5, alpha);
    Box(MatMul(m, MatT(Lerp(-half / 2, half / 2, k), 0)), half, h - 20, (h - 20) / 2, kWhite, kWhite, kWhite, 0, alpha);
    for (int i = 0; i < 2; i++)
    {
        float on = i ? k : 1 - k;
        FeCol c = {Lerp(.62f, kNavy.r, on), Lerp(.69f, kNavy.g, on), Lerp(.85f, kNavy.b, on), 1};

        FeUi_TextFit(FeText(kWords[i]), FE_ID, x + (i ? half / 2 : -half / 2), y, h * .42f, FE_FONT_BLACK, c, .5f, alpha,
                     half - 28);
        if (alpha > .9f)
            AddHit(FE_HIT_MODE, i, x + (i ? w / 4 : -w / 4), y, w / 2, h * 1.2f);
    }
    if (FeUi_ByTouch())
        return;
    for (int i = -1; i < 2; i += 2) /* up or down changes it */
    {
        float ax = x + w / 2 + h * .48f, ay = y + i * h * .16f;

        V(ax - h * .2f, ay, kWhite), V(ax + h * .2f, ay, kWhite), V(ax, ay + i * h * .26f, kWhite);
    }
    Flush(kIdentity, alpha);
}

/* For a Game Boy table with no new mode, in the switch's place: whose it is. */
static void DrawConsole(float x, float y, float w, float h, float alpha)
{
    if (alpha <= 0)
        return;
    Shadow(MatT(x, y + 7), w, h, h / 2, 16, (Col){0, 0, 0, .35f * alpha});
    Box(MatT(x, y), w, h, h / 2, kNavy, kNavy, kWhite, 5, alpha);
    Text(L_HINT, FeText(TX_GAMEBOY_CONSOLE), x, y, h * .4f, kWhite, alpha, w - h);
}

/* The way to the other pair of tables: a round arrow at that side, with its
 * name under it; in portrait, a button under the cards. */
static void DrawPageLink(int to, float y, float alpha)
{
    const char *word = FeText(to ? TX_GAMEBOY_PAGE : TX_GAMEBOY_PAGE_BACK);
    int side = to ? 1 : -1;
    float x, r = sLand ? 50 : 34, w = sLand ? 200 : 620, h = sLand ? 190 : 100, at;

    if (alpha <= 0)
        return;
    if (sLand)
    {
        x = at = sW / 2 + side * (sW / 2 - 118);
        Shadow(MatT(x, y + 7), 2 * r, 2 * r, r, 16, (Col){0, 0, 0, .35f * alpha});
        Box(MatT(x, y), 2 * r, 2 * r, r, kNavy, kNavy, kWhite, 5, alpha);
        /* In two lines: a 4:3 screen has the card beside it. */
        if (strchr(word, ' ') != NULL)
            FeUi_Lines(word, x, y + r + 34, 170, 27, FE_WHITE, 2, alpha);
        else
            Text(L_HINT, word, x, y + r + 34, 27, kWhite, alpha, 180);
    }
    else
    {
        x = sW / 2, at = x + side * (w / 2 - 56);
        Shadow(MatT(x, y + 7), w, h, h / 2, 16, (Col){0, 0, 0, .35f * alpha});
        Box(MatT(x, y), w, h, h / 2, kNavy, kNavy, kWhite, 5, alpha);
        Text(L_HINT, word, x - side * 26, y, 38, kWhite, alpha, w - 190);
    }
    V(at - side * r * .3f, y - r * .48f, kYellow), V(at + side * r * .5f, y, kYellow), V(at - side * r * .3f, y + r * .48f, kYellow);
    Flush(kIdentity, alpha);
    if (alpha > .5f)
        AddHit(FE_HIT_PAGE, to, x, sLand ? y + 20 : y, w, h);
}

/* Without the Game Boy tables' ROM: what they need, and the way to add it. */
static void DrawAdd(float y, float alpha)
{
    float w = sLand ? 560 : 760, h = sLand ? 92 : 120, press = 1 + .015f * sinf(S.lastT * 3);

    if (alpha <= 0)
        return;
    Shadow(MatT(sW / 2, y + 8), w, h, h / 2, 20, (Col){0, 0, 0, .4f * alpha});
    Box(MatTRS(sW / 2, y, 0, press, press), w, h, h / 2, HEX(0x4d8cff, 1), HEX(0x2353c4, 1), kWhite, 5, alpha);
    Text(L_HEAD, FeText(TX_GAMEBOY_ADD), sW / 2, y, sLand ? 42 : 50, kWhite, alpha, w - 80);
    FeUi_Lines(FeText(TX_GAMEBOY_ADD_TEXT), sW / 2, y + h / 2 + 40, sLand ? 900 : sW - 140, sLand ? 28 : 36, FE_WHITE, 3, alpha);
    if (alpha > .5f)
        AddHit(FE_HIT_A, 0, sW / 2, y, w, h);
}

/* A score with the language's thousands separator. */
static void Digits(uint64_t v, float x, float y, float px, Col c, float alpha, float width)
{
    char s[48];

    FeText_Number(s, sizeof(s), v);
    Text(L_DIGITS, s, x, y, px, c, alpha, width);
}

static void DrawField(const FeMenuState *st, float t)
{
    float t0 = S.enterT, cw, ch, cy, dx, dk = S.drawerK, dh, zoom, chK;
    float modeY = sLand ? 168 : 290, modeH = sLand ? 76 : 112;
    float page = InOut(S.pageK), add = st->noRom ? Clamp01(page * 2 - 1) : 0, linkY;
    int order[2];

    FieldBackground(t);
    /* Header ribbon */
    {
        float hk = OutBack(Tw(t, t0 + .1f, .45f), 1.7f), hy = Lerp(-120, sLand ? 70 : 120, hk);
        float hw = sLand ? 620 : 760, hh = 92;
        Mat m = MatT(sW / 2, hy);

        Shadow(MatMul(m, MatT(0, 8)), hw, hh, hh / 2, 20, (Col){0, 0, 0, .35f});
        Box(m, hw, hh, hh / 2, kNavy, kNavy, kWhite, 6, 1);
        Text(L_HEAD, FeText(TX_TITLE_FIELD_SELECT), sW / 2, hy, 50, kWhite, 1, hw - hh * 2.2f);
        Pokeball(sW / 2 - hw / 2 + hh / 2, hy, hh * .34f, t * 1.5f, 1);
        Pokeball(sW / 2 + hw / 2 - hh / 2, hy, hh * .34f, -t * 1.5f, 1);
    }
    DrawMode(sW / 2, modeY, sLand ? 500 : 660, modeH, t, Tw(t, t0 + .35f, .3f) * Clamp01(S.modesK * 2 - 1));
    DrawConsole(sW / 2, modeY, sLand ? 500 : 660, modeH, Tw(t, t0 + .35f, .3f) * Clamp01(1 - S.modesK * 2));
    if (sLand)
        ch = sH * .61f, cw = ch * .72f, cy = sH * .56f, dx = fminf(sW * .19f, cw * .78f);
    else
    {
        /* Under the switch, with room for the drawer: in a picture that is
         * not tall the cards are smaller. */
        float top = modeY + modeH / 2 + 50, room = (sH - 120 - top - 24) / 1.3f;

        cw = sW * .465f, ch = cw / .72f, dx = sW * .245f;
        if (ch > room)
            ch = room, cw = ch * .72f, dx = cw * .53f;
        cy = fmaxf(sH * .44f, top + 24 + ch * .53f);
    }
    /* In landscape the cards shrink a little to make room for the drawer. */
    if (sLand)
    {
        float q = InOut(fmaxf(Clamp01(dk), st->noRom ? S.pageK : 0));
        ch = Lerp(ch, sH * .5f, q), cw = ch * .72f, cy = Lerp(cy, sH * .505f, q), dx = fminf(sW * .19f, cw * .8f);
    }
    dh = cw * .4f;
    chK = Clampf(Spring(t - S.fieldT, .42f), 0, 1.15f);
    zoom = S.goT < -99 ? 0 : InCubic(Tw(t, S.goT + .2f, .7f));
    linkY = sLand ? cy - 10 : fminf(cy + ch / 2 + (st->noRom ? 400 : 330), sH - 215);
    /* The pages side by side, the one on show and the one coming or going. */
    for (int j = 0; j < 4; j++)
    {
        int p = j / 2;

        order[0] = S.pick[p] == p * 2 ? p * 2 + 1 : p * 2, order[1] = S.pick[p];
        if ((p == 0 && page >= 1) || (p == 1 && page <= 0))
            continue;
        int i = order[j % 2];
        float selK = i == S.field ? chK : (i == S.fieldPrev ? 1 - chK : 0);
        float enterK = Tw(t, t0 + .25f + i * .12f, .55f);
        float press = i == S.field && t - S.chosenT < .3f ? sinf((t - S.chosenT) / .3f * PI) : 0;
        float x = sW / 2 + (i & 1 ? dx : -dx) + (p - page) * sW * 1.1f, y = cy;

        if (S.fieldT < -99)
            selK = i == S.field ? 1 : 0;
        selK = Clampf(selK * Tw(t, t0 + .6f, .4f), 0, 1);
        if (zoom > 0 && i == S.field)
        {
            /* The chosen card grows to fill the screen. */
            float z = 1 + zoom * 2.6f;
            x = Lerp(x, sW / 2, zoom), y = Lerp(y, sH / 2, zoom);
            x = sW / 2 + (x - sW / 2) * z, y = sH / 2 + (y - sH / 2) * z;
            if (dk > 0)
                DrawSpeed(i, x, y + ch * .53f * z, cw * z, dh * z, dk * (1 - zoom), t);
            DrawCard(i, x, y, cw * z, ch * z, t, selK, enterK, press);
            continue;
        }
        if (zoom > 0)
            continue; /* the other card fades out: simply gone under the white */
        if (i == S.field && dk > 0)
            DrawSpeed(i, x, y + ch * .53f, cw, dh, dk, t);
        DrawCard(i, x, y, cw, ch, t, selK, enterK, press);
    }
    if (add > 0)
        DrawAdd(sLand ? cy + ch / 2 + 84 : cy + ch / 2 + 130, add * Tw(t, t0 + .5f, .3f));
    /* (Under the drawer there may be no room for it.) */
    if (st->unsaved)
        FeUi_Lines(FeText(TX_GAMEBOY_UNSAVED), sW / 2, sLand ? sH - 84 : sH - 250, sLand ? 620 : sW - 140, sLand ? 28 : 36, FE_WHITE, 2,
                   Clamp01(page * 2 - 1) * (1 - zoom));
    DrawPageLink(st->page == 0, linkY, Tw(t, t0 + .7f, .3f) * (1 - Clamp01(dk * 3)) * (1 - zoom)
                 * (fabsf(S.pageK - st->page) < .5f ? 1 - 2 * fabsf(S.pageK - st->page) : 0));
    /* Portrait has room for the chosen field's best score. */
    if (!sLand && !st->noRom)
    {
        float bk = OutBack(Tw(t, t0 + .7f, .45f), 1.7f) * (1 - zoom);
        float bw = sW * .78f, bh = 170, by = cy + ch / 2 + 160 + Clamp01(dk) * dh * .95f + (1 - bk) * 60;
        int b = S.field;
        Mat m = MatT(sW / 2, by);

        /* Where there is no room for it under the cards, or under the drawer. */
        if (cy + ch / 2 + 160 + bh / 2 > linkY - 60)
            bk = 0;
        else if (cy + ch / 2 + 160 + dh * .95f + bh / 2 > sH - 130)
            bk *= 1 - Clamp01(dk * 3);

        if (bk > 0)
        {
            Shadow(MatMul(m, MatT(0, 8)), bw, bh, 36, 12, (Col){0, 0, 0, .3f * Clamp01(bk)});
            Box(m, bw, bh, 36, kBoardC1[b], kBoardC1[b], kWhite, 0, Clamp01(bk));
            Box(MatT(sW / 2 + 11, by), bw - 22, bh, 36, (Col){1, 1, 1, .97f}, (Col){1, 1, 1, .97f}, kWhite, 0, Clamp01(bk));
            char label[96];

            FeTextf(TX_TITLE_BEST_SCORE, label, sizeof(label), FieldName(b));
            Text(L_BEST, label, sW / 2 + 11, by - bh / 2 + 46, 32, kBoardC2[b], Clamp01(bk), bw - 90);
            Digits(st->best[b], sW / 2 + 11, by + 26, 70, kNavy, Clamp01(bk), bw - 90);
        }
    }
    HintBar(Tw(t, t0 + .8f, .4f) * (1 - zoom));
}

/* ---------- the pokeball wipe ---------- */

/* Half a disc (the upper one turned by rot), n slices. */
static void HalfDisc(float x, float y, float r, float rot, Col c)
{
    enum { N = 96 };

    for (int i = 0; i < N; i++)
    {
        float a0 = rot + PI + i * PI / N, a1 = rot + PI + (i + 1) * PI / N;
        V(x, y, c), V(x + cosf(a0) * r, y + sinf(a0) * r, c), V(x + cosf(a1) * r, y + sinf(a1) * r, c);
    }
}

static void RingN(float x, float y, float r, float width, Col c)
{
    enum { N = 128 };
    float r0 = r - width / 2, r1 = r + width / 2;

    for (int i = 0; i < N; i++)
    {
        float a0 = i * 2 * PI / N, a1 = (i + 1) * 2 * PI / N;
        Quad4(x + cosf(a0) * r1, y + sinf(a0) * r1, x + cosf(a1) * r1, y + sinf(a1) * r1,
              x + cosf(a1) * r0, y + sinf(a1) * r0, x + cosf(a0) * r0, y + sinf(a0) * r0, c, c, c, c);
    }
}

/* A pokeball drawn in its own units (the mockup's 40 x 40 picture, centred
 * on 0, 0: radius 18, outlines 3 wide), sharp at any size. */
static void WipeBall(Mat m, float alpha)
{
    const Col paper = HEX(0xffffff, 1);

    FeDraw_BeginGroup();
    HalfDisc(0, 0, 18, 0, kRed);
    HalfDisc(0, 0, 18, PI, paper);
    Rect(-18, -1.5f, 36, 3, kNavy);
    RingN(0, 0, 18, 3, kNavy);
    {
        /* The button: white, outlined. */
        enum { N = 64 };
        for (int i = 0; i < N; i++)
        {
            float a0 = i * 2 * PI / N, a1 = (i + 1) * 2 * PI / N;
            V(0, 0, paper), V(cosf(a0) * 5.5f, sinf(a0) * 5.5f, paper), V(cosf(a1) * 5.5f, sinf(a1) * 5.5f, paper);
        }
    }
    RingN(0, 0, 5.5f, 3, kNavy);
    Flush(m, 1);
    FeDraw_EndGroup(alpha);
}

/* closing: 0 .. 1 as the screen being left fades out; else opening, 0 ..
 * 1 as the next fades in. The ball spins in from nothing to cover the
 * screen, then grows on and fades to show the next one. */
static void DrawWipe(float k, bool closing)
{
    float cover = fmaxf(sW, sH) * 2.6f / 40; /* the mockup's: 2.6 times the long side */
    float scale, rot = 0, alpha = 1;

    if (closing)
    {
        float p = InOut(k);

        if (p <= 0)
            return;
        scale = cover * p;
        rot = -200 * PI / 180 * (1 - p);
    }
    else
    {
        float q = OutCubic(k);

        if (q >= 1)
            return;
        scale = cover * (1 + .3f * q);
        alpha = 1 - q;
    }
    WipeBall(MatTRS(sW / 2, sH / 2, rot, scale, scale), alpha);
}

void FeMenu_DrawWipe(float w, float h, float k, bool closing)
{
    sW = w, sH = h;
    DrawWipe(k, closing);
}

/* ---------- state changes ---------- */

/* The wipe's sounds (none with reduce motion: the wipe is a plain fade). */
static void WipeSound(int sound)
{
    if (!gNxSettings.reduceMotion)
        NxSfx_Play(sound);
}

static void Follow(const FeMenuState *st, float t)
{
    float dt = t - S.lastT;

    S.lastT = t;
    if (gNxSettings.classic != S.classic)
        S.classic = gNxSettings.classic, S.modeT = t;
    if (st->screen != S.screen)
    {
        int from = S.screen;

        S.screen = st->screen;
        S.enterT = t;
        S.goT = S.speedT = S.modeT = S.fieldT = S.chosenT = S.menuOpenT = -1000;
        S.cursorT = -1000;
        if (st->screen == FE_MENU_TITLE)
        {
            /* Back from a menu (the game shows its menu at once): logo built. */
            bool back = st->menuVisible;
            S.logoT = back ? t - 100 : t;
            S.menuK = back ? 1 : 0;
            S.cursor = S.cursorPrev = MenuRow(st);
            S.deleteK = 0;
        }
        else if (st->screen == FE_MENU_FIELD_SELECT)
        {
            S.field = S.fieldPrev = st->field;
            S.pick[0] = st->page == 0 ? st->field : 1, S.pick[1] = st->page == 1 ? st->field : 2;
            S.pageK = (float)st->page;
            S.speed = S.speedPrev = st->ballSpeed;
            S.drawerK = 0;
            S.modesK = !st->onlyClassic;
        }
        else if (st->screen == FE_MENU_SCORES)
            FeScores_Reset();
        else if (st->screen == FE_MENU_POKEDEX)
            FeDex_Reset();
        /* A wipe goes on only from the screen it closed over. */
        if (S.wipe && from != S.wipeFrom)
            S.wipe = false;
        if (S.wipe)
            WipeSound(NX_SFX_WIPE_OUT);
    }
    if (st->screen == FE_MENU_TITLE)
    {
        bool open = st->subState >= FE_TITLE_START_PRESSED && st->subState != FE_TITLE_MENU_CLOSE &&
                    st->subState != FE_TITLE_DELETE_SAVE && (st->menuVisible || st->subState == FE_TITLE_START_PRESSED ||
                                                             st->subState >= FE_TITLE_EXEC);
        if (st->subState == FE_TITLE_FADE_TO_ACTION || st->subState == FE_TITLE_WAIT_START)
            open = false;
        if (st->subState == FE_TITLE_EXEC && !st->menuVisible)
            open = false;
        if (open && S.menuOpenT < -99 && S.menuK == 0)
            S.menuOpenT = t;
        if (!open && S.menuK == 0)
            S.menuOpenT = -1000;
        S.menuK = Clamp01(S.menuK + (open ? dt : -dt) / .9f);
        if (MenuRow(st) != S.cursor && S.cursorJump)
            S.cursorPrev = S.cursor = MenuRow(st), S.cursorT = -1000;
        else if (MenuRow(st) != S.cursor)
            S.cursorPrev = S.cursor, S.cursor = MenuRow(st), S.cursorT = t;
        S.cursorJump = false;
        if ((st->subState == FE_TITLE_ITEM_CHOSEN || st->subState == FE_TITLE_ITEM_CHOSEN_SAVED) && S.chosenT < S.enterT)
            S.chosenT = t;
        S.deleteK = Clamp01(S.deleteK + (st->deleteWindow ? dt : -dt) / .25f);
        if (st->subState == FE_TITLE_EXEC && !S.wipe &&
            (st->menuAction == FE_ACTION_FIELD_SELECT || st->menuAction == FE_ACTION_SCORES ||
             st->menuAction == FE_ACTION_POKEDEX || st->menuAction == FE_ACTION_OPTIONS))
        {
            S.wipe = true, S.wipeFrom = FE_MENU_TITLE;
            WipeSound(NX_SFX_WIPE_IN);
        }
    }
    else if (st->screen == FE_MENU_SCORES || st->screen == FE_MENU_POKEDEX || st->screen == FE_MENU_OPTIONS)
    {
        /* Leaving (high_scores.c's, pokedex.c's and options.c's exits to the
         * title fade out). */
        int leaving = st->screen == FE_MENU_SCORES ? 11 : st->screen == FE_MENU_POKEDEX ? 12 : 3;
        if (st->subState == leaving && st->white > 0 && !S.wipe)
        {
            S.wipe = true, S.wipeFrom = st->screen;
            WipeSound(NX_SFX_WIPE_IN);
        }
    }
    else
    {
        bool drawer = st->speedVisible;

        if (drawer)
            S.savedDrawer = st->savedDrawer;
        S.gbNew = st->gbNew;
        S.modesK = gNxSettings.reduceMotion ? !st->onlyClassic : Clamp01(S.modesK + (st->onlyClassic ? -dt : dt) / .3f);

        if (st->field != S.field)
            S.fieldPrev = S.field, S.field = st->field, S.fieldT = t;
        S.pick[st->page] = st->field;
        S.pageK = gNxSettings.reduceMotion ? (float)st->page : Clamp01(S.pageK + (st->page ? dt : -dt) / .4f);
        if (st->ballSpeed != S.speed)
            S.speedPrev = S.speed, S.speed = st->ballSpeed, S.speedT = t;
        if (drawer && S.drawerK == 0)
            S.chosenT = t;
        /* The drawer springs out (overshooting) and slides back in. */
        if (drawer)
            S.drawerK = Clampf(S.drawerK + dt / .45f, 0, 1);
        else
            S.drawerK = Clamp01(S.drawerK - dt / .25f);
        if (st->fieldState == FE_FIELD_CONFIRMED && S.goT < -99)
            S.goT = t, S.chosenT = t;
        else if (st->fieldState != FE_FIELD_CONFIRMED) /* (called off, or back from a Game Boy game: the card comes back) */
            S.goT = -1000;
        /* Back to the title (B): it fades out as the title fades in. */
        if (st->toTitle && st->white > 0 && !S.wipe)
        {
            S.wipe = true, S.wipeFrom = FE_MENU_FIELD_SELECT;
            WipeSound(NX_SFX_WIPE_IN);
        }
    }
    if (S.wipe && st->screen != S.wipeFrom && st->white <= 0)
        S.wipe = false;
}

void FeMenu_CursorJump(void)
{
    S.cursorJump = true;
}

void FeMenu_Draw(NxGfxTexture *out, int width, int height, const FeMenuState *st)
{
    static unsigned frames;
    float unit = fminf((float)width, (float)height) / 1080.0f;
    float t, k;
    bool closing, extras;

    while (!FeMenu_Preload(1000000)) /* what the frames before did not read */
        ;
    t = frames++ / 60.0f;
    Follow(st, t);
    sW = width / unit, sH = FeUi_SafeHeight(height, unit);
    sLand = sW >= sH;
    sUnit = unit;
    sHitCount = 0;
    if (st->screen == FE_MENU_POKEDEX)
        FeDex_Prepare();
    FeDraw_Begin(width, height, sW, sH);
    sGameScreen = st->screen >= FE_MENU_SCORES;
    /* (The title and the field select draw their own, but their buttons too
     * are drawn as the keyboard's keys: FeUi_Glyph.) */
    FeUi_BeginFrame(sW, sH, unit, t, st->screen == FE_MENU_SCORES ? st->hs.field : 0);
    sAbove = gFeUi.above, sBelow = gFeUi.below;
    if (st->screen == FE_MENU_TITLE)
        DrawTitle(st, t);
    else if (st->screen == FE_MENU_FIELD_SELECT)
        DrawField(st, t);
    else
    {
        if (st->screen == FE_MENU_SCORES)
            FeScores_Draw(st);
        else if (st->screen == FE_MENU_POKEDEX)
            FeDex_Draw(st);
        else if (st->screen == FE_MENU_OPTIONS)
            FeOptions_DrawScreen();
    }
    extras = FeEreader_TitleWipe(&k, &closing); /* (over the title, not a screen of the game's) */
    /* Reduce motion: the game's own fade alone. */
    if (S.wipe && !gNxSettings.reduceMotion)
    {
        closing = st->screen == S.wipeFrom;
        DrawWipe(closing ? Clamp01(st->white * 1.15f) : 1 - Clamp01(st->white), closing);
    }
    else if (st->white > 0)
        FeDraw_Fill(1, 1, 1, st->white);
    else if (extras)
        DrawWipe(k, closing);
    FeDraw_End(out);
}
