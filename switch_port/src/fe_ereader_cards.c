/*
 * The e-Reader menu's cards (fe_ereader_cards.h). All are laid out alike:
 * white, a strip of dot code along both long edges, and between them a panel
 * from blue to red with the title on a torn piece of paper and a Poké Ball
 * under it, with something around the ball that says what the card is for.
 * Lengths are a tenth of a millimetre.
 */
#include <string.h>

#include "fe_ereader_cards.h"
#include "fe_text.h"
#include "fe_ui.h"

enum
{
    W = 880, H = 630,
    PANEL_X = 44, PANEL_Y = 78, PANEL_W = W - 2 * PANEL_X, PANEL_H = H - 2 * PANEL_Y,
    TORN = 14, /* points round a piece of paper */
    BALL_X = W / 2, BALL_Y = 382, BALL_R = 104,
};

typedef struct
{
    float x, y, rx, ry; /* its middle, and half its size */
} Paper;

static const int kNames[FE_ER_CARDS] = {TX_EREADER_BONUS_STAGE, TX_EREADER_SPECIAL_GUESTS, TX_EREADER_RUINS, TX_EREADER_DX_MODE,
                                        TX_EREADER_RATE_UP};
static const int kHelp[FE_ER_CARDS] = {TX_EREADER_BONUS_STAGE_HELP, TX_EREADER_SPECIAL_GUESTS_HELP, TX_EREADER_RUINS_HELP,
                                       TX_EREADER_DX_MODE_HELP, TX_EREADER_RATE_UP_HELP};

static NxGfxTexture *sCards[FE_ER_CARDS], *sFronts[FE_ER_CARDS];

const char *FeEreaderCards_Name(int card)
{
    return FeText(kNames[card]);
}

const char *FeEreaderCards_Help(int card)
{
    return FeText(kHelp[card]);
}

/* 0..1, always the same for the same two numbers. */
static float Chance(unsigned a, unsigned b)
{
    unsigned x = a * 374761393u + b * 668265263u;

    x = (x ^ x >> 13) * 1274126177u;
    return ((x ^ x >> 16) & 0xffff) / 65535.0f;
}

/* A strip of dot code, made up: our dots say nothing. */
static void DotCode(float x, float y, float w, float h, unsigned seed)
{
    enum { ROWS = 13 };
    const float dot = h / ROWS;
    const int columns = (int)(w / dot);
    const FeCol ink = FE_HEX(0x23252e, 1);

    for (int i = 0; i < columns; i++)
    {
        for (int row = 0; row < ROWS; row++)
            if (i % 27 < 3 ? (row < 3 || row >= ROWS - 3) && !(i % 27 == 1 && (row == 1 || row == ROWS - 2)) : Chance(seed + i, row) < .38f)
                FeUi_Rect(x + i * dot, y + row * dot, dot * .8f, dot * .8f, ink);
        if (i % 40 == 39)
            FeUi_Flush(FE_ID, 1);
    }
    FeUi_Flush(FE_ID, 1);
}

/* A torn piece: about a box with its corners off, no two alike. */
static void DrawPaper(const Paper *p, unsigned seed)
{
    const FeCol ink = FE_HEX(0x15171f, 1), shade = FE_HEX(0x62a4e0, 1);
    float x[TORN], y[TORN];

    for (int i = 0; i < TORN; i++)
    {
        float a = 2 * FE_PI * (i + .6f * Chance(seed, i)) / TORN, c = cosf(a), s = sinf(a);
        float far = (i & 1 ? .84f : .95f) + .12f * Chance(seed + 7, i);
        /* (Between an ellipse and a box.) */
        float k = powf(powf(fabsf(c), 3.6f) + powf(fabsf(s), 3.6f), -1 / 3.6f) * far;

        x[i] = p->x + p->rx * c * k, y[i] = p->y + p->ry * s * k;
    }
    for (int pass = 0; pass < 3; pass++)
    {
        float dx = pass == 0 ? 8 : 0, dy = pass == 0 ? 9 : 0;
        FeCol c = pass == 0 ? shade : pass == 1 ? ink : FE_HEX(0xfcfcfa, 1);

        for (int i = 0; i < TORN; i++)
        {
            int j = (i + 1) % TORN;

            if (pass < 2)
                FeUi_Line(x[i] + dx, y[i] + dy, x[j] + dx, y[j] + dy, 7, c), FeUi_Disc(x[i] + dx, y[i] + dy, 3.5f, c);
            if (pass != 1)
                FeUi_V(p->x + dx, p->y + dy, c), FeUi_V(x[i] + dx, y[i] + dy, c), FeUi_V(x[j] + dx, y[j] + dy, c);
        }
        FeUi_Flush(FE_ID, 1);
    }
    /* The ink again, over the paper's edge. */
    for (int i = 0; i < TORN; i++)
        FeUi_Line(x[i], y[i], x[(i + 1) % TORN], y[(i + 1) % TORN], 6, ink), FeUi_Disc(x[i], y[i], 3, ink);
    FeUi_Flush(FE_ID, 1);
}

/* Red letters with a white edge and a blue one. */
static void Title(const char *name, const Paper *p)
{
    const float width = p->rx * 1.62f;
    float size = FeUi_FitSize(name, width, p->ry * 1.25f, FE_FONT_BLACK);
    FeTextStyle st = {.font = FE_FONT_BLACK, .size = size, .fill = {.14f, .24f, .62f, 1}, .outline = {.14f, .24f, .62f, 1},
                      .outlineWidth = .19f, .align = .5f, .tracking = .035f};

    FeDraw_Text(name, FE_ID.m, p->x, p->y, &st, 1);
    memcpy(st.fill, (float[4]){.89f, .11f, .19f, 1}, sizeof(st.fill));
    memcpy(st.outline, (float[4]){1, 1, 1, 1}, sizeof(st.outline));
    st.outlineWidth = .085f;
    FeDraw_Text(name, FE_ID.m, p->x, p->y, &st, 1);
}

/* The panel's colours, stripes and words, and the card's white around it. */
static void DrawPanel(void)
{
    const float x1 = PANEL_X + PANEL_W, y1 = PANEL_Y + PANEL_H, step = 150, lean = PANEL_H * .8f;
    const FeCol blue = FE_HEX(0x7f93d6, 1), pale = FE_HEX(0xe9e4f3, 1), red = FE_HEX(0xf07478, 1);
    const FeBox edge = {.border = {.97f, .97f, .96f, 1}, .borderWidth = 40, .radius = 62};
    const FeBox line = {.border = {.17f, .19f, .30f, 1}, .borderWidth = 5, .radius = 24};
    FeTextStyle st = {.font = FE_FONT_BLACK, .size = 52, .fill = {1, 1, 1, .30f}, .tracking = .04f};

    FeUi_Rect(0, 0, W, H, FE_HEX(0xf7f7f5, 1));
    FeUi_Quad4(PANEL_X, PANEL_Y, W / 2.0f, PANEL_Y, W / 2.0f, y1, PANEL_X, y1, blue, pale, pale, blue);
    FeUi_Quad4(W / 2.0f, PANEL_Y, x1, PANEL_Y, x1, y1, W / 2.0f, y1, pale, red, red, pale);
    FeUi_Flush(FE_ID, 1);
    FeDraw_Clip(true, PANEL_X, PANEL_Y, x1, y1);
    for (int i = -3; i < 7; i++)
    {
        float x = PANEL_X + i * step;

        FeUi_Quad4(x + lean, PANEL_Y, x + lean + 9, PANEL_Y, x + 9, y1, x, y1, FE_HEX(0xffffff, .45f), FE_HEX(0xffffff, .45f),
                   FE_HEX(0xffffff, .45f), FE_HEX(0xffffff, .45f));
        FeUi_Flush(FE_ID, 1);
        FeDraw_Text(i & 1 ? "PINBALL" : "e-CARD", FeUi_TRS(x + step * .5f + 6 + (i & 1 ? 0 : lean * .45f), y1 - 8 - (i & 1 ? 0 : PANEL_H * .45f), -atan2f(PANEL_H, lean), 1, 1).m, 0,
                    0, &st, 1);
    }
    FeDraw_Clip(false, 0, 0, 0, 0);
    /* Round corners: the card's white over the square ones. */
    FeDraw_Box(FeUi_T(W / 2.0f, H / 2.0f).m, PANEL_W + 78, PANEL_H + 78, &edge, 1);
    FeDraw_Box(FeUi_T(W / 2.0f, H / 2.0f).m, PANEL_W + 2, PANEL_H + 2, &line, 1);
}

/* Small stars, clear of the title and of what is around the ball. */
static void Stars(const Paper *title, unsigned seed)
{
    static const unsigned kColours[3] = {0xf6c91c, 0xe5304c, 0x35a9e8};

    for (int i = 0, n = 0; i < 90 && n < 18; i++)
    {
        float x = 40 + (W - 80) * Chance(seed + 31, i), y = PANEL_Y + 14 + (PANEL_H - 34) * Chance(seed + 57, i);
        float r = 8 + 14 * Chance(seed + 3, i) * Chance(seed + 5, i);

        if ((fabsf(x - title->x) > title->rx + r || y > title->y + title->ry + r) && fabsf(x - BALL_X) > 270 + r)
            FeUi_Star(x, y, r, Chance(seed, i) * 2, FE_HEX(kColours[n % 3], 1)), n++;
    }
    FeUi_Flush(FE_ID, 1);
}

/* An arrow up, its point at x, y. */
static void Arrow(float x, float y, float size, float edge, FeCol c)
{
    float w = size * .5f + edge * 1.3f, neck = size * .24f + edge, top = y - edge * 1.5f, mid = y + size * .52f + edge * .6f;

    FeUi_V(x, top, c), FeUi_V(x + w, mid, c), FeUi_V(x - w, mid, c);
    FeUi_Rect(x - neck, mid - 1, 2 * neck, size * .58f + edge, c);
}

/* A column of the Ruins, broken off at the top. */
static void Column(float x, float foot, float height, bool left)
{
    const FeCol ink = FE_NAVY, stone = FE_HEX(0xd8c9a4, 1), dark = FE_HEX(0xb29c72, 1);
    float low = foot - height + (left ? 34 : 0), high = foot - height + (left ? 0 : 34);

    FeUi_Quad4(x - 45, low - 9, x + 45, high - 9, x + 45, foot, x - 45, foot, ink, ink, ink, ink);
    FeUi_Rect(x - 65, foot - 34, 130, 42, ink);
    FeUi_Quad4(x - 37, low, x + 37, high, x + 37, foot - 34, x - 37, foot - 34, stone, stone, stone, stone);
    for (int i = -1; i <= 1; i++)
        FeUi_Rect(x + i * 22 - 4, foot - height + 44, 8, height - 86, dark);
    FeUi_Rect(x - 57, foot - 26, 114, 26, stone);
}

/* What the card is for. */
static void Emblem(int card)
{
    const float x = BALL_X, y = BALL_Y;
    const FeCol ink = FE_NAVY, gold = FE_HEX(0xffcf1f, 1), pale = FE_HEX(0xfff1a8, 1);

    switch (card)
    {
    case FE_ER_BONUS_STAGE:
        FeUi_Star(x, y + 4, 196, 0, ink), FeUi_Star(x, y + 4, 172, 0, gold);
        break;
    case FE_ER_SPECIAL_GUESTS:
        /* Who will come? */
        for (int side = -1; side <= 1; side += 2)
        {
            FeMat m = FeUi_TRS(x + side * 178, y + 6, side * .14f, 1, 1);

            FeUi_Box(m, 138, 184, 20, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_NAVY, 9, 1);
            FeUi_Text("?", m, 0, 0, 124, FE_FONT_BLACK, FE_WHITE, .5f, 1);
        }
        break;
    case FE_ER_RUINS:
        FeUi_Rect(x - 256, 504, 512, 34, ink), FeUi_Rect(x - 248, 512, 496, 18, FE_HEX(0xb29c72, 1));
        Column(x - 178, 508, 246, true), Column(x + 178, 508, 206, false);
        break;
    case FE_ER_DX_MODE:
        for (int pass = 0; pass < 2; pass++)
            for (int i = 0; i < 20; i++)
            {
                float a = i * FE_PI / 10, r = (i & 1 ? 150 : 178) - pass * 16, w = 27 - pass * 9, c = cosf(a), s = sinf(a);

                FeUi_V(x + c * r, y + s * r, pass ? pale : ink);
                FeUi_V(x - s * w + c * 90, y + c * w + s * 90, pass ? gold : ink);
                FeUi_V(x + s * w + c * 90, y - c * w + s * 90, pass ? gold : ink);
            }
        break;
    default:
        for (int side = -1; side <= 1; side += 2)
            Arrow(x + side * 190, 306, 150, 10, ink), Arrow(x + side * 190, 306, 150, 0, FE_HEX(0x35b36b, 1));
        break;
    }
    FeUi_Flush(FE_ID, 1);
}

static void DrawFront(int k)
{
    /* (Its paper as wide as the title needs, clear of the panel's sides.) */
    float half = FeUi_TextWidth(FeEreaderCards_Name(k), 65, FE_FONT_BLACK) * .65f;
    const Paper title = {W / 2.0f, 142, half < 150 ? 150 : half > 330 ? 330 : half, 52};
    char number[8] = {(char)('1' + k), '/', (char)('0' + FE_ER_CARDS), 0};

    DrawPanel();
    DotCode(150, 24, W - 210, 36, 7 + k * 1000);
    DotCode(40, H - 24 - 36, W - 210, 36, 99 + k * 1000);
    FeUi_Pokeball(FeUi_T(W - 84, H - 42), 25, 1);
    FeUi_Text(number, FE_ID, 92, 42, 34, FE_FONT_BLACK, FE_HEX(0x2a49a8, 1), .5f, 1);
    Stars(&title, 41 * k + 3);
    Emblem(k);
    FeUi_Pokeball(FeUi_T(BALL_X, BALL_Y), BALL_R, 1);
    DrawPaper(&title, 5 + 23 * k);
    Title(FeEreaderCards_Name(k), &title);
}

/* The same on all. */
static void DrawBack(void)
{
    const float cx = W * 1.5f, cy = H / 2.0f;
    const FeCol blue = FE_HEX(0x2a49a8, 1), red = FE_HEX(0xd92b3a, 1), cream = FE_HEX(0xfdf1d8, 1), none = FE_HEX(0, 0);

    FeUi_Quad4(W, 0, 2 * W, 0, 2 * W, H, W, H, blue, red, red, blue);
    FeUi_Flush(FE_ID, 1);
    FeUi_Box(FeUi_T(cx, cy), W - 76, H - 76, 34, cream, cream, FE_HEX(0x15171f, 1), 5, 1);
    for (int i = 0; i < 6; i++)
    {
        /* Bursts, in the corners and at the sides. */
        float x = cx + (i % 3 - 1) * 300.0f + (i > 2 ? 40 : -30), y = cy + (i > 2 ? 170 : -170);
        FeCol c = i & 1 ? FE_HEX(0xf6b9a0, .55f) : FE_HEX(0x9cc4e6, .55f);

        for (int n = 0; n < 10; n++)
        {
            float a = n * FE_PI / 5 + i, r = n & 1 ? 52 : 80;

            FeUi_V(x + cosf(a) * r, y + sinf(a) * r, c), FeUi_V(x + cosf(a + .5f) * 24, y + sinf(a + .5f) * 24, c);
            FeUi_V(x + cosf(a - .5f) * 24, y + sinf(a - .5f) * 24, c);
        }
        FeUi_Disc(x, y, 24, c);
    }
    FeUi_Flush(FE_ID, 1);
    FeUi_Pokeball(FeUi_TRS(cx, cy - 34, -.25f, 1, 1), 158, 1);
    FeUi_Box(FeUi_T(cx, cy + 96), 640, 172, 40, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_HEX(0x15171f, 1), 7, 1);
    FeUi_Box(FeUi_T(cx, cy + 96), 622, 154, 32, none, none, FE_WHITE, 5, 1);
    {
        FeTextStyle st = {.font = FE_FONT_BLACK, .size = 88, .fill = {1, .82f, .12f, 1}, .outline = {.06f, .10f, .28f, 1}, .outlineWidth = .13f, .align = .5f};

        FeDraw_Text("PINBALL", FE_ID.m, cx, cy + 72, &st, 1);
        st.size = 38, st.outlineWidth = .1f, st.fill[1] = st.fill[2] = 1;
        FeDraw_Text("Ruby & Sapphire", FE_ID.m, cx, cy + 138, &st, 1);
    }
}

NxGfxTexture *FeEreaderCards_Picture(int k)
{
    if (sCards[k] != NULL)
        return sCards[k];
    sCards[k] = NxGfx_CreateTexture(2 * W, H, NXG_RGBA8, 4, 0, NXG_SAMPLE_MIPMAPS, NXG_TEX_RENDER);
    if (sCards[k] == NULL)
        return NULL;
    FeDraw_Begin(2 * W, H, 2 * W, H);
    FeUi_BeginFrame(2 * W, H, 1, 0, 0);
    DrawFront(k);
    DrawBack();
    FeDraw_End(sCards[k]);
    NxGfx_GenerateMipmaps(sCards[k]);
    return sCards[k];
}

NxGfxTexture *FeEreaderCards_Front(int k)
{
    enum { FRONT_W = W * 4 / 5, FRONT_H = H * 4 / 5 };

    if (sFronts[k] != NULL)
        return sFronts[k];
    sFronts[k] = NxGfx_CreateTexture(FRONT_W, FRONT_H, NXG_RGBA8, 3, 0, NXG_SAMPLE_MIPMAPS, NXG_TEX_RENDER);
    if (sFronts[k] == NULL)
        return NULL;
    FeDraw_Begin(FRONT_W, FRONT_H, W, H);
    FeUi_BeginFrame(W, H, FRONT_W / (float)W, 0, 0);
    DrawFront(k);
    FeDraw_End(sFronts[k]);
    NxGfx_GenerateMipmaps(sFronts[k]);
    return sFronts[k];
}

void FeEreaderCards_Shutdown(void)
{
    for (int k = 0; k < FE_ER_CARDS; k++)
        NxGfx_DestroyTexture(&sCards[k]), NxGfx_DestroyTexture(&sFronts[k]);
}
