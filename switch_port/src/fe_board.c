/*
 * The frontend's screens over the 3D table (fe_board.h).
 *
 * Each frame the bridge says which moment of the game shows and its state;
 * the game runs it (its keys, its timing, its sounds). A screen that the
 * game ends at once (the ball saved, a catch's card) plays its own
 * animation out to the end.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fe_addon.h"
#include "fe_board.h"
#include "fe_gameboy.h"
#include "fe_dex_model.h"
#include "fe_gb.h"
#include "fe_options.h"
#include "fe_smooth.h"
#include "fe_ui.h"
#include "nx_classic.h"
#include "nx_gfx.h"
#include "nx_fold.h"
#include "nx_platform.h"
#include "nx_settings.h"
#include "nx_sfx.h"
#include "nx_table.h"
#include "nx_touch.h"

/* The game's species (constants/species.h) that have a picture here. */
enum
{
    SPECIES_PICHU_FE = 154,
    SPECIES_SPHEAL_FE = 172,
    SPECIES_LATIAS_FE = 195,
    SPECIES_LATIOS_FE = 196
};
/* GBA keys (what the touches mean). */
#define KEY_A 0x001
#define KEY_B 0x002
#define KEY_RIGHT 0x010
#define KEY_LEFT 0x020
#define KEY_UP 0x040
#define KEY_DOWN 0x080
#define KEY_START 0x008

#define MAX_BURSTS 8
#define MAX_HITS 24

enum
{
    HIT_NONE,
    HIT_CARD,  /* index: offset from the chosen card */
    HIT_KEY,   /* index: the GBA key it presses */
    HIT_SCREEN, /* anywhere: A */
    HIT_PAUSE   /* index: the pause screen's line */
};

#define PAUSE_LINES 4

static struct
{
    int screen;        /* the screen drawn (may outlive the game's) */
    bool showing;      /* the game showed one last frame */
    float clock, t0;   /* the frontend's clock, when the screen started */
    float goneT;       /* when the game stopped showing it */
    FeBoardState last; /* its state when the game last showed it */
    float unit;

    /* the carousels (shop, evolution): position in cards, following the
     * cursor; a finger dragging it, in cards */
    float pos, drag;
    int lastCursor;
    int goal; /* the card a touch chose (-1 none): the game's cursor is walked there */
    float boughtT, closeT, shakeT, swapT;
    int ballSold; /* the ball the shop's upgrade is from */
    float coinsShown;
    int coinsFrom;
    int multiplier;   /* the end of ball bonus' (the game spends it) */
    float phaseT[8];  /* when each bonus phase started */
    int lastPhase;
    float flyT;       /* the caught card leaves */
    uint16_t lastKeys, pressed; /* the frame's keys, and those new in it */

    /* the machine's backglass as the screen of the shop and the evolution
     * choice (DrawPanel) */
    struct
    {
        bool cards;     /* the shop or the evolution choice is on it, not over the picture */
        bool drawing;   /* what is drawn now goes on it (TopY, Dim) */
        float unit;     /* its picture's pixels a design unit, as last drawn */
        float w, h;     /* its design space, as last drawn (PANEL_H) */
        bool large;     /* fewer cards, larger: the whole picture is upright */
        NxGfxTexture *tex; /* its picture */
        const char *yes, *no; /* its answers over the picture, for a finger; NULL: not that one */
        float floatAlpha;
    } panel;

    /* the mode's countdown, in its corner */
    struct
    {
        bool on;
        float k;        /* out of the screen 0, in its place 1 */
        float most;     /* the longest it has shown: the ring's whole turn */
        float tickT;    /* when the seconds last changed */
        FeBoardClock last;
    } count;

    struct
    {
        float x, y, t0, r;
        int n;
        FeCol c;
    } bursts[MAX_BURSTS];

    struct
    {
        int kind, index;
        float x0, y0, x1, y1;
    } hits[MAX_HITS];
    int hitCount;

    struct
    {
        bool down, moved;
        float x0, y0, x, y;
    } finger;

    /* the pause screen, over the rest */
    struct
    {
        bool on;            /* the game is paused (as last drawn) */
        float t0, outT;     /* when it opened, when it closed */
        int line;           /* the line chosen */
        float lineT;        /* when it was chosen */
        bool confirm;       /* "quit without saving?" asked */
        float confirmT, confirmOutT;
        int action;         /* FE_PAUSE_*: for the game, once */
        bool chosen;        /* an action given: no more keys */
        float quietUntil;   /* the options just closed: their keys are theirs */
        FeBoardState last;
    } pause;
} S;

/* Smoothed portraits, a few kept. */
#define PORTRAIT_SLOTS 16 /* (the area paintings behind them too) */
#define SMOOTH 8
#define SWAY .105f /* radians each way, the card's model that moves */
enum { DEX_SEEN = 1, DEX_CAUGHT = 4 }; /* the Pokédex's flags (fe_dex.c) */
static struct
{
    int key;
    unsigned used;
    NxGfxTexture *tex;
} sPortraits[PORTRAIT_SLOTS];
static unsigned sPortraitClock;

/* ---------- small helpers ---------- */

static bool Still(void)
{
    return gNxSettings.reduceMotion;
}

/* The UTF-8 characters of s, one by one, into out (each NUL-ended). */
static int Chars(const char *s, char out[][5], int max)
{
    int n = 0;

    while (*s && n < max)
    {
        int len = (*s & 0xe0) == 0xc0 ? 2 : (*s & 0xf0) == 0xe0 ? 3 : (*s & 0xf8) == 0xf0 ? 4 : 1;
        memcpy(out[n], s, len);
        out[n][len] = 0;
        s += len, n++;
    }
    return n;
}

/* A pseudo-random number in 0..1 from an integer. */
static float Hash(int i)
{
    unsigned x = (unsigned)i * 2654435761u;
    x ^= x >> 15, x *= 2246822519u, x ^= x >> 13;
    return (x & 0xffff) / 65535.0f;
}

/* A vertical shear by degrees about the column x. */
static FeMat SkewY(float x, float degrees)
{
    float k = tanf(degrees * FE_PI / 180);
    return (FeMat){{1, k, 0, 1, 0, -k * x}};
}

static void Hit(int kind, int index, float cx, float cy, float w, float h)
{
    if (S.hitCount < MAX_HITS)
        S.hits[S.hitCount++] = (typeof(S.hits[0])){kind, index, cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2};
}

static void Burst(float x, float y, int n, FeCol c, float r)
{
    int slot = 0;

    if (Still())
        return;
    for (int i = 1; i < MAX_BURSTS; i++)
        if (S.bursts[i].t0 < S.bursts[slot].t0)
            slot = i;
    S.bursts[slot].x = x, S.bursts[slot].y = y, S.bursts[slot].t0 = S.clock;
    S.bursts[slot].n = n, S.bursts[slot].c = c, S.bursts[slot].r = r;
}

static void DrawBursts(void)
{
    for (int b = 0; b < MAX_BURSTS; b++)
    {
        float k = (S.clock - S.bursts[b].t0) / .7f;

        if (S.bursts[b].n == 0 || k < 0 || k >= 1)
            continue;
        for (int i = 0; i < S.bursts[b].n; i++)
        {
            float a = (i + Hash(i + b * 31) * .6f) / S.bursts[b].n * 2 * FE_PI;
            float d = S.bursts[b].r * (.55f + .45f * Hash(i * 7 + b)) * FeUi_OutCubic(k);
            float s = (14 + 10 * Hash(i * 3 + b)) * (1 - k * .7f);
            float x = S.bursts[b].x + cosf(a) * d, y = S.bursts[b].y + sinf(a) * d + k * k * 60;

            if (i % 3 == 0)
                FeUi_Star(x, y, s, k * 4 + i, FeUi_A(S.bursts[b].c, 1 - k));
            else
                FeUi_Disc(x, y, s * .45f, FeUi_A(i % 3 == 1 ? FE_WHITE : S.bursts[b].c, 1 - k));
        }
    }
    FeUi_Flush(FE_ID, 1);
}

/* s laid in lines no wider than width (FeUi_BreakLine), centred on x from y. */
static void Wrapped(const char *s, float x, float y, float width, float size, int font, FeCol c, float alpha)
{
    char line[384];
    int n = 0;

    while (*s)
    {
        s = FeUi_BreakLine(s, width, size, font, line, sizeof(line));
        FeUi_Text(line, FE_ID, x, y + n++ * size * 1.32f, size, font, c, .5f, alpha);
    }
}

/* How many lines, and whether one ends between a number and its seconds (30 s). */
static int WrappedLines(const char *s, float width, float size, int font, bool *split)
{
    char line[384];
    int n = 0;

    for (*split = false; *s; n++)
    {
        size_t length;

        s = FeUi_BreakLine(s, width, size, font, line, sizeof(line));
        length = strlen(line);
        while (length > 0 && line[length - 1] == ' ')
            length--;
        if (length > 0 && line[length - 1] >= '0' && line[length - 1] <= '9' && s[0] == 's' && strchr(" ,.", s[1]) != NULL)
            *split = true;
    }
    return n;
}

/* The same from the size asked for down, for its last line to end over bottom;
 * and its lines much alike, without a word alone in the last. */
static void WrappedOver(const char *s, float x, float y, float width, float size, float bottom, int font, FeCol c,
                        float alpha)
{
    float best = width;
    bool split;
    int n;

    while (n = WrappedLines(s, width, size, font, &split), size > 24 && y + ((n - 1) * 1.32f + .5f) * size > bottom)
        size -= 2;
    for (float w = width; w > width * .5f && WrappedLines(s, w, size, font, &split) == n; w -= 20)
        if (!split)
            best = w;
    Wrapped(s, x, y, best, size, font, c, alpha);
}

/* The row under the game's HUD (its corners stay over these screens). */
static float TopY(void)
{
    if (S.panel.drawing)
        return S.panel.large ? 60 : 92;
    return gFeUi.land ? 178 : 250;
}

static void Dim(float a)
{
    float w = gFeUi.w, h = gFeUi.h;

    /* (The backglass has a ground of its own: DrawPanel.) */
    if (a <= 0 || S.panel.drawing)
        return;
    FeUi_Quad4(0, 0, w, 0, w, h, 0, h, FE_HEX(0x0a1430, .55f), FE_HEX(0x0a1430, .55f), FE_HEX(0x050a1c, .7f),
               FE_HEX(0x050a1c, .7f));
    FeUi_Flush(FE_ID, a);
}

/* A soft round glow: c at the middle, clear at radius r. */
static void Glow(float x, float y, float r, FeCol c)
{
    const int n = 48;

    for (int i = 0; i < n; i++)
    {
        float a0 = i * 2 * FE_PI / n, a1 = (i + 1) * 2 * FE_PI / n;
        FeUi_V(x, y, c);
        FeUi_V(x + cosf(a0) * r * .45f, y + sinf(a0) * r * .45f, FeUi_A(c, .55f));
        FeUi_V(x + cosf(a1) * r * .45f, y + sinf(a1) * r * .45f, FeUi_A(c, .55f));
        FeUi_V(x + cosf(a0) * r * .45f, y + sinf(a0) * r * .45f, FeUi_A(c, .55f));
        FeUi_V(x + cosf(a0) * r, y + sinf(a0) * r, FeUi_A(c, 0));
        FeUi_V(x + cosf(a1) * r, y + sinf(a1) * r, FeUi_A(c, 0));
        FeUi_V(x + cosf(a0) * r * .45f, y + sinf(a0) * r * .45f, FeUi_A(c, .55f));
        FeUi_V(x + cosf(a1) * r, y + sinf(a1) * r, FeUi_A(c, 0));
        FeUi_V(x + cosf(a1) * r * .45f, y + sinf(a1) * r * .45f, FeUi_A(c, .55f));
    }
}

/* A lightning bolt (Pikachu's), h tall, centred on (x, y). */
static void Bolt(float x, float y, float h, FeCol c)
{
    static const float k[][2] = {{.12f, -.5f}, {-.3f, .06f}, {-.02f, .06f}, {-.14f, .5f}, {.3f, -.08f}, {.02f, -.08f}};
    float s = h;

    FeUi_V(x + k[0][0] * s, y + k[0][1] * s, c), FeUi_V(x + k[1][0] * s, y + k[1][1] * s, c), FeUi_V(x + k[2][0] * s, y + k[2][1] * s, c);
    FeUi_V(x + k[0][0] * s, y + k[0][1] * s, c), FeUi_V(x + k[2][0] * s, y + k[2][1] * s, c), FeUi_V(x + k[5][0] * s, y + k[5][1] * s, c);
    FeUi_V(x + k[5][0] * s, y + k[5][1] * s, c), FeUi_V(x + k[4][0] * s, y + k[4][1] * s, c), FeUi_V(x + k[3][0] * s, y + k[3][1] * s, c);
    FeUi_V(x + k[2][0] * s, y + k[2][1] * s, c), FeUi_V(x + k[5][0] * s, y + k[5][1] * s, c), FeUi_V(x + k[3][0] * s, y + k[3][1] * s, c);
}

/* A coin: gold, its rim and a shine. */
static void Coin(float x, float y, float r, float alpha)
{
    FeUi_Disc(x, y + r * .1f, r, FE_HEX(0xb36b00, 1));
    FeUi_Disc(x, y, r, FE_HEX(0xf2a900, 1));
    FeUi_Disc(x, y, r * .74f, FE_HEX(0xffd84a, 1));
    FeUi_Rect(x - r * .12f, y - r * .42f, r * .24f, r * .84f, FE_HEX(0xf2a900, 1));
    FeUi_Disc(x - r * .38f, y - r * .4f, r * .14f, FE_HEX(0xffffff, .8f));
    FeUi_Flush(FE_ID, alpha);
}

/* ---------- portraits ---------- */

/* A 48 x 32 picture of the game's, smoothed, kept under key. NULL: not kept
 * yet; Smoothed() then makes it. */
static NxGfxTexture *Kept(int key)
{
    sPortraitClock++;
    for (int i = 0; i < PORTRAIT_SLOTS; i++)
        if (sPortraits[i].tex != NULL && sPortraits[i].key == key)
        {
            sPortraits[i].used = sPortraitClock;
            return sPortraits[i].tex;
        }
    return NULL;
}

static NxGfxTexture *Smoothed(int key, const uint8_t *rgba)
{
    int slot = 0, n = 48 * SMOOTH * 32 * SMOOTH, colours;
    uint8_t *big, *pixels;
    uint32_t palette[256];

    for (int i = 0; i < PORTRAIT_SLOTS; i++)
        if (sPortraits[i].used < sPortraits[slot].used)
            slot = i;
    NxGfx_DestroyTexture(&sPortraits[slot].tex);
    sPortraits[slot].key = key, sPortraits[slot].used = sPortraitClock;
    memset(palette, 0, sizeof(palette));
    big = FeSmooth_Upscale(rgba, 48, 32, SMOOTH, false, palette, &colours);
    pixels = malloc((size_t)n * 4);
    if (big != NULL && pixels != NULL)
    {
        for (int i = 0; i < n; i++)
        {
            float v = (float)(i / (48 * SMOOTH)) / (32 * SMOOTH);

            if (big[i] != 0)
                memcpy(&pixels[i * 4], &palette[big[i]], 4);
            else
            {
                pixels[i * 4 + 0] = (uint8_t)(0xee - 0x22 * v);
                pixels[i * 4 + 1] = (uint8_t)(0xf4 - 0x16 * v);
                pixels[i * 4 + 2] = (uint8_t)(0xfd - 0x0a * v);
                pixels[i * 4 + 3] = 255;
            }
        }
        sPortraits[slot].tex = NxGfx_CreateTexture(48 * SMOOTH, 32 * SMOOTH, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, 0);
        if (sPortraits[slot].tex != NULL)
            NxGfx_Upload(sPortraits[slot].tex, 0, 0, 0, 48 * SMOOTH, 32 * SMOOTH, pixels, 0);
    }
    free(big);
    free(pixels);
    return sPortraits[slot].tex;
}

/* The species' portrait, smoothed, as the Pokédex shows it. NULL: unseen. */
static NxGfxTexture *Portrait(int species, int flag)
{
    int key = species * 8 + flag;
    uint8_t rgba[48 * 32 * 4];
    NxGfxTexture *tex = Kept(key);

    return tex != NULL ? tex : NxFrontend_MonPortrait(species, flag, rgba) ? Smoothed(key, rgba) : NULL;
}

/* ---------- the areas' paintings ---------- */

static NxGfxTexture *Area(int picture)
{
    int key = -1 - picture; /* (never a portrait's) */
    uint8_t rgba[48 * 32 * 4];
    NxGfxTexture *tex = Kept(key);

    return tex != NULL ? tex : NxFrontend_AreaPicture(picture, rgba) ? Smoothed(key, rgba) : NULL;
}

/* The places that go with what is shown: three each, one after the other. */
#define PLACES 3
#define PLACE_TIME 5.0f
#define PLACE_FADE 1.1f

static const int *Places(int species, int field)
{
    /* (NxFrontend_AreaPicture's numbers.) */
    static const int kRuby[PLACES] = {0, 9, 4}, kSapphire[PLACES] = {5, 11, 1};
    static const struct
    {
        int species, places[PLACES];
    } kOf[] = {
        {SPECIES_SPHEAL_FE, {5, 4, 10}},
        {SPECIES_LATIAS_FE, {5, 3, 10}},
        {SPECIES_LATIOS_FE, {2, 0, 12}},
        {SPECIES_PICHU_FE, {8, 2, 0}},
    };

    for (unsigned i = 0; i < sizeof(kOf) / sizeof(kOf[0]); i++)
        if (kOf[i].species == species)
            return kOf[i].places;
    return field ? kSapphire : kRuby;
}

/* A painting filling a w x h box about m's origin, drifting slowly; darken
 * 0..1 towards c. */
static void Painting(FeMat m, int picture, float w, float h, float radius, float drift, FeCol c, float darken, float alpha)
{
    FeBox box = {.picture = Area(picture), .radius = radius, .top = {c.r, c.g, c.b, 1}, .darken = darken};
    float zoom = Still() ? 1.06f : 1.12f + .05f * sinf(drift * .5f), uw = 1 / zoom, vh = uw * 1.5f * h / w, u, v;

    if (vh > 1 / 1.02f)
        uw *= 1 / 1.02f / vh, vh = 1 / 1.02f;
    u = .5f + (Still() ? 0 : sinf(drift * .37f) * .45f * (1 - uw));
    v = .5f + (Still() ? 0 : cosf(drift * .29f) * .45f * (1 - vh));
    if (box.picture == NULL)
    {
        FeUi_Box(m, w, h, radius, c, c, c, 0, alpha);
        return;
    }
    box.uv[0] = u - uw / 2, box.uv[1] = v - vh / 2, box.uv[2] = u + uw / 2, box.uv[3] = v + vh / 2;
    FeDraw_Box(m.m, w, h, &box, alpha);
}

/* The whole of what is drawn, one place turning into the next. */
static void Scenery(const int places[PLACES], FeCol c, float darken, float alpha)
{
    float W = gFeUi.w, H = gFeUi.h, at = Still() ? 0 : fmodf(S.clock, PLACES * PLACE_TIME);
    int i = (int)(at / PLACE_TIME) % PLACES;
    float next = FeUi_InOut(FeUi_Clamp01((at - i * PLACE_TIME - (PLACE_TIME - PLACE_FADE)) / PLACE_FADE));

    Painting(FeUi_T(W / 2, H / 2), places[i], W + 4, H + 4, 0, S.clock + i, c, darken, alpha);
    if (next > 0)
        Painting(FeUi_T(W / 2, H / 2), places[(i + 1) % PLACES], W + 4, H + 4, 0, S.clock + i + 1, c, darken, alpha * next);
}

/* A Pokémon framed, centred on m's origin, w wide: its 3D model posed as its
 * portrait, or the portrait (a question mark in a dark frame when it is
 * unseen). live: it sways a little; since: the clock when it began to. */
static void FramedLive(FeMat m, int species, int flag, float w, float alpha, bool live, float since)
{
    float h = w * 32 / 48, shown = 1;
    NxGfxTexture *tex = NULL;
    bool model = false;
    FeBox box = {0};

    if (gNxSettings.pokemon3d && species >= 0 && flag != 0)
        model = FeCardModel_Want(species, (int)(w * S.unit + .5f), live, false,
                                 live && !Still() ? sinf((S.clock - since) * 1.7f) * SWAY : 0, flag == DEX_SEEN,
                                 flag == DEX_CAUGHT ? 1 : .55f, &tex, &shown);
    if (!model && species >= 0)
        tex = Portrait(species, flag), shown = 1;

    FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 12)), w, h, w * .07f, 24, FE_HEX(0x0a1a44, .3f * alpha));
    if (tex == NULL && !model)
    {
        FeUi_Box(m, w, h, w * .07f, FE_HEX(0x4a5370, 1), FE_HEX(0x141a2c, 1), FE_WHITE, 6, alpha);
        FeUi_Text("?", m, 0, 0, h * .5f, FE_FONT_BLACK, FE_WHITE, .5f, alpha);
        return;
    }
    if (tex == NULL)
    {
        /* Being read: a few frames of white. */
        FeUi_Box(m, w, h, w * .07f, FE_WHITE, FE_WHITE, FE_WHITE, 6, alpha);
        return;
    }
    box.picture = tex;
    /* A model's picture has its first row at the bottom. */
    box.uv[0] = 0, box.uv[1] = model, box.uv[2] = 1, box.uv[3] = !model;
    box.radius = w * .07f, box.borderWidth = 6;
    box.border[0] = box.border[1] = box.border[2] = box.border[3] = 1;
    FeDraw_Box(m.m, w, h, &box, alpha);
    if (shown < 1)
        FeUi_Box(m, w, h, w * .07f, FE_WHITE, FE_WHITE, FE_WHITE, 6, alpha * (1 - shown));
}

static void Framed(FeMat m, int species, int flag, float w, float alpha)
{
    FramedLive(m, species, flag, w, alpha, false, 0);
}

/* ---------- the shop's items ---------- */

enum
{
    PRIZE_SAVER_30 = 0,
    PRIZE_SAVER_60 = 1,
    PRIZE_SAVER_90 = 2,
    PRIZE_PICHU = 3,
    PRIZE_EXTRA_BALL = 4,
    PRIZE_BALL_A = 10,
    PRIZE_BALL_B = 11,
    PRIZE_BALL_C = 12,
    PRIZE_BONUS_TIME = 20,
    PRIZE_SPHEAL_RUBY = 22,
    PRIZE_SPHEAL_SAPPHIRE = 23,
};

static const char *BallName(int level)
{
    static const int kNames[] = {TX_BALL_POKE, TX_BALL_GREAT, TX_BALL_ULTRA, TX_BALL_MASTER};

    return FeText(kNames[level < 0 ? 0 : level > 3 ? 3 : level]);
}

static const char *Lati(int field)
{
    return FeText(field ? TX_SHOP_LATIAS : TX_SHOP_LATIOS);
}

static void ItemName(int item, char *out, int size)
{
    switch (item)
    {
    case PRIZE_SAVER_30:
    case PRIZE_SAVER_60:
    case PRIZE_SAVER_90:
        FeTextf(TX_SHOP_BALL_SAVER, out, size, 30 * (item + 1));
        break;
    case PRIZE_BALL_A:
    case PRIZE_BALL_B:
    case PRIZE_BALL_C:
        snprintf(out, size, "%s", FeText(TX_SHOP_BALL_UPGRADE));
        break;
    case PRIZE_BONUS_TIME:
        snprintf(out, size, "%s", FeText(TX_SHOP_BONUS_TIME));
        break;
    case PRIZE_PICHU:
        snprintf(out, size, "%s", FeText(TX_SHOP_PICHU));
        break;
    case PRIZE_SPHEAL_RUBY:
        snprintf(out, size, "%s", FeText(TX_SHOP_SPHEAL_WHISCASH));
        break;
    case PRIZE_SPHEAL_SAPPHIRE:
        snprintf(out, size, "%s", FeText(TX_SHOP_SPHEAL_PELIPPER));
        break;
    case PRIZE_EXTRA_BALL:
        snprintf(out, size, "%s", FeText(TX_SHOP_EXTRA_BALL));
        break;
    default:
        out[0] = 0;
    }
}

static void ItemText(int item, int field, int ballLevel, char *out, int size)
{
    const char *l = Lati(field);

    switch (item)
    {
    case PRIZE_SAVER_30:
        FeTextf(TX_SHOP_SAVER_30_HELP, out, size, l);
        break;
    case PRIZE_SAVER_60:
        FeTextf(TX_SHOP_SAVER_60_HELP, out, size, l);
        break;
    case PRIZE_SAVER_90:
        FeTextf(TX_SHOP_SAVER_90_HELP, out, size, l);
        break;
    case PRIZE_BALL_A:
    case PRIZE_BALL_B:
    case PRIZE_BALL_C:
        FeTextf(TX_SHOP_BALL_UPGRADE_HELP, out, size, BallName(ballLevel), BallName(ballLevel + 1));
        break;
    case PRIZE_BONUS_TIME:
        snprintf(out, size, "%s", FeText(TX_SHOP_BONUS_TIME_HELP));
        break;
    case PRIZE_PICHU:
        snprintf(out, size, "%s", FeText(TX_SHOP_PICHU_HELP));
        break;
    case PRIZE_SPHEAL_RUBY:
    case PRIZE_SPHEAL_SAPPHIRE:
        snprintf(out, size, "%s", FeText(TX_SHOP_SPHEAL_HELP));
        break;
    case PRIZE_EXTRA_BALL:
        snprintf(out, size, "%s", FeText(TX_SHOP_EXTRA_BALL_HELP));
        break;
    default:
        out[0] = 0;
    }
}

/* The items' pictures, in a 100 x 100 box centred on m's origin. */
static void Badge(float x, float y, float r, FeCol c, const char *text, FeMat m, float alpha)
{
    FeUi_Disc(x, y, r + 4, FE_WHITE);
    FeUi_Disc(x, y, r, c);
    FeUi_Flush(m, alpha);
    if (text != NULL)
        FeUi_Text(text, m, x, y, r * 1.0f, FE_FONT_BLACK, FE_WHITE, .5f, alpha);
}

/* A ball of one of the four kinds, r its radius, about m's origin. */
static void KindBall(FeMat m, float r, int level, float alpha)
{
    static const struct
    {
        FeCol top, mark;
    } kKinds[] = {{{.89f, .17f, .24f, 1}, {0, 0, 0, 0}}, {{.17f, .42f, .86f, 1}, {.89f, .17f, .24f, 1}},
                  {{.16f, .17f, .22f, 1}, {1, .81f, .12f, 1}}, {{.48f, .22f, .68f, 1}, {.96f, .45f, .72f, 1}}};
    int kind = level < 0 ? 0 : level > 3 ? 3 : level, n = 28;
    float e = r * .15f;

    FeUi_Disc(0, 0, r, FE_NAVY);
    FeUi_Disc(0, 0, r - e, FE_WHITE);
    for (int i = 0; i < n; i++)
    {
        float a0 = FE_PI + i * FE_PI / n, a1 = FE_PI + (i + 1) * FE_PI / n, q = r - e;

        FeUi_V(0, 0, kKinds[kind].top), FeUi_V(cosf(a0) * q, sinf(a0) * q, kKinds[kind].top),
            FeUi_V(cosf(a1) * q, sinf(a1) * q, kKinds[kind].top);
    }
    if (kind == 3)
    {
        /* Its two bumps and its M. */
        FeUi_Disc(-r * .5f, -r * .42f, r * .19f, kKinds[3].mark), FeUi_Disc(r * .5f, -r * .42f, r * .19f, kKinds[3].mark);
        FeUi_Line(-r * .2f, -r * .36f, -r * .16f, -r * .66f, r * .08f, FE_WHITE);
        FeUi_Line(-r * .16f, -r * .66f, 0, -r * .44f, r * .08f, FE_WHITE);
        FeUi_Line(0, -r * .44f, r * .16f, -r * .66f, r * .08f, FE_WHITE);
        FeUi_Line(r * .16f, -r * .66f, r * .2f, -r * .36f, r * .08f, FE_WHITE);
    }
    else if (kind != 0)
        for (int side = -1; side <= 1; side += 2)
            FeUi_Line(side * r * .3f, -r * .74f, side * r * .56f, -r * .3f, r * .2f, kKinds[kind].mark);
    FeUi_Rect(-r + e / 2, -e / 2, 2 * r - e, e, FE_NAVY);
    FeUi_Disc(0, 0, r * .33f, FE_NAVY);
    FeUi_Disc(0, 0, r * .2f, FE_WHITE);
    FeUi_Disc(-r * .42f, r * -.5f, r * .1f, FE_HEX(0xffffff, kind == 0 ? .55f : 0));
    FeUi_Flush(m, alpha);
}

/* What an item brings, w wide (3:2) about m's origin: over a painting of
 * where it lives, the Pokémon that comes, or the ball; and its number in the
 * corner. */
static void ItemPicture(int item, const FeBoardState *st, FeMat m, float w, bool chosen, float alpha)
{
    float h = w * 2 / 3, bob = chosen && !Still() ? sinf(S.clock * 2.6f) * 6 : 0, r = w * .15f;
    int species = -1, places = item % PLACES;
    FeMat corner = FeUi_Mul(m, FeUi_T(w / 2 - r * .62f, h / 2 - r * .55f));
    FeCol none = {0, 0, 0, 0};
    char n[8];

    if (item == PRIZE_SAVER_30 || item == PRIZE_SAVER_60 || item == PRIZE_SAVER_90)
        species = st->field ? SPECIES_LATIAS_FE : SPECIES_LATIOS_FE;
    else if (item == PRIZE_PICHU)
        species = SPECIES_PICHU_FE;
    else if (item == PRIZE_SPHEAL_RUBY || item == PRIZE_SPHEAL_SAPPHIRE)
        species = SPECIES_SPHEAL_FE, places = 0;
    Painting(m, Places(species, st->field)[places], w, h, 26, chosen ? S.clock * 1.6f : (float)item, FE_WHITE, .12f, alpha);
    if (species >= 0)
    {
        NxGfxTexture *tex = NULL;
        float shown = 1;

        /* As on the card that says it is caught, and still: that is its best
         * side, its portrait's (Latios' neck looks odd from others). */
        if (gNxSettings.pokemon3d
            && FeCardModel_Want(species, (int)(w * 1.12f * S.unit + .5f), chosen, true, 0, false, 1, &tex, &shown))
        {
            /* (Its first row is the bottom one.) */
            FeBox box = {.picture = tex, .uv = {0, 1, 1, 0}, .radius = 26, .cutout = true};
            if (tex != NULL)
                FeDraw_Box(m.m, w, h, &box, alpha * shown);
        }
        else if ((tex = Portrait(species, DEX_CAUGHT)) != NULL)
        {
            FeBox box = {.picture = tex, .uv = {0, 0, 1, 1}, .radius = 26};
            FeDraw_Box(m.m, w, h, &box, alpha);
        }
    }
    else if (item == PRIZE_BONUS_TIME)
    {
        FeMat o = FeUi_Mul(m, FeUi_T(0, bob + 6));

        FeUi_Rect(-13, -h * .46f, 26, 16, FE_NAVY);
        FeUi_Disc(0, 0, h * .37f, FE_NAVY), FeUi_Disc(0, 0, h * .31f, FE_WHITE);
        FeUi_Line(0, 0, 0, -h * .22f, 9, FE_NAVY), FeUi_Line(0, 0, h * .15f, h * .09f, 9, FE_NAVY);
        FeUi_Disc(0, 0, 8, FE_NAVY);
        FeUi_Flush(o, alpha);
    }
    else
        KindBall(FeUi_Mul(m, FeUi_TRS(0, bob, chosen && !Still() ? sinf(S.clock * 1.8f) * .22f : 0, 1, 1)), h * .37f,
                 item == PRIZE_EXTRA_BALL ? 0 : S.ballSold + 1, alpha);
    FeUi_Box(m, w, h, 26, none, none, FE_NAVY, 7, alpha);
    switch (item)
    {
    case PRIZE_SAVER_30:
    case PRIZE_SAVER_60:
    case PRIZE_SAVER_90:
        /* The seconds, in a ring of as much of ninety. */
        FeUi_Disc(0, 0, r + 5, FE_WHITE), FeUi_Disc(0, 0, r, FE_NAVY);
        FeUi_Arc(0, 0, r * .82f, r * .2f, 0, (item + 1) / 3.0f * 2 * FE_PI, FE_HEX(0x58c8ff, 1));
        FeUi_Flush(corner, alpha);
        snprintf(n, sizeof(n), "%d", 30 * (item + 1));
        FeUi_Text(n, corner, 0, 1, r * .95f, FE_FONT_BLACK, FE_WHITE, .5f, alpha);
        break;
    case PRIZE_BONUS_TIME:
        Badge(0, 0, r * .95f, FE_RED, NULL, corner, alpha);
        FeUi_Text("+30", corner, 0, 1, r * .8f, FE_FONT_BLACK, FE_WHITE, .5f, alpha);
        break;
    case PRIZE_EXTRA_BALL:
        Badge(0, 0, r * .9f, FE_RED, "+1", corner, alpha);
        break;
    case PRIZE_BALL_A:
    case PRIZE_BALL_B:
    case PRIZE_BALL_C:
        FeUi_Disc(0, 0, r * .9f + 5, FE_WHITE), FeUi_Disc(0, 0, r * .9f, FE_HEX(0x2fd36b, 1));
        FeUi_Line(0, r * .45f, 0, -r * .42f, 8, FE_WHITE);
        FeUi_Line(-r * .36f, -r * .08f, 0, -r * .46f, 8, FE_WHITE), FeUi_Line(r * .36f, -r * .08f, 0, -r * .46f, 8, FE_WHITE);
        FeUi_Flush(corner, alpha);
        break;
    default:
        break;
    }
}

/* ---------- the carousel (shop and evolution) ---------- */

/* d: a card's offset from the chosen one, in cards (fractional while it
 * moves). Its transform and how it shows. */
static FeMat CardAt(float cx, float cy, float gap, float d, float *alpha, float *shade, float *depth)
{
    float ad = fabsf(d), z = fminf(ad, 3) * 160, s = 1800 / (1800 + z) * (ad < .5f ? 1.1f - ad * .2f : 1);
    float turn = cosf(FeUi_Clamp(d, -2, 2) * 14 * FE_PI / 180);

    *alpha = ad > 2.6f ? 0 : ad < .5f ? 1 : ad < 1.5f ? 1 - (ad - .5f) * .2f : .8f - (ad - 1.5f) * .4f;
    *shade = fminf(ad, 2) * .18f;
    *depth = ad;
    return FeUi_TRS(cx + d * gap * (1800 / (1800 + z)), cy, 0, s * turn, s);
}

/* The order to draw n cards in: far ones first. */
static void Order(int n, float pos, int out[])
{
    for (int i = 0; i < n; i++)
        out[i] = i;
    for (int i = 1; i < n; i++)
        for (int j = i; j > 0; j--)
        {
            float a = fabsf(remainderf(out[j] - pos, (float)n)), b = fabsf(remainderf(out[j - 1] - pos, (float)n));
            if (a <= b)
                break;
            int t = out[j];
            out[j] = out[j - 1], out[j - 1] = t;
        }
}

/* The carousel's position follows the cursor (the short way round). */
static void Follow(int cursor, int n)
{
    float goal;

    if (n <= 0)
        return;
    if (S.goal == cursor)
        S.goal = -1;
    if (S.goal >= 0)
        cursor = S.goal;
    goal = S.pos + remainderf(cursor - S.pos, (float)n);
    S.pos = Still() ? goal : FeUi_Approach(S.pos, goal, .09f);
    if (fabsf(S.pos - goal) < .001f)
        S.pos = goal;
    S.pos = fmodf(S.pos + n * 100, (float)n);
    if (cursor != S.lastCursor)
        S.swapT = S.clock;
    S.lastCursor = cursor;
}

/* The card's wobble and lift when chosen; its entrance. */
static float CardEnter(float t, int i, float sel, int n, bool fromAbove)
{
    float order = fabsf(remainderf(i - sel, (float)n));
    float k = FeUi_Tw(t, .12f + order * .06f, .7f);

    return Still() ? 0 : (1 - FeUi_OutBack(k, 1.5f)) * (fromAbove ? -520 : 520);
}

/* The cards' buttons on the backglass. For a finger they float over the picture
 * instead (FloatButtons), larger and by the thumb: the backglass is only a part
 * of it, a small one on an upright phone. */
static void PanelButtons(const int *buttons, const char *const *words, int count, float alpha)
{
    const char *yes = NULL, *no = NULL;

    if (!FeUi_ByTouch())
    {
        FeUi_Prompts(buttons, words, count, alpha);
        return;
    }
    for (int i = 0; i < count; i++) /* (the D-pad's: what a finger does by itself) */
        if (buttons[i] == FE_BTN_A)
            yes = words[i];
        else if (buttons[i] == FE_BTN_B)
            no = words[i];
    if (S.panel.drawing)
        S.panel.yes = yes, S.panel.no = no, S.panel.floatAlpha = alpha;
    else
        FeUi_AnswersFloat(yes, no, gFeUi.w / 2, gFeUi.h - 32 - gFeUi.foot, alpha);
}

/* An item's name, in two lines before its letters get small. */
static void CardName(const char *name, FeMat m, float y, float width, float most, float alpha)
{
    char line[2][96];
    float size = FeUi_FitSize(name, width, most, FE_FONT_BLACK);

    for (float two = most; size < most * .85f && two > size * 1.1f; two -= 2)
    {
        const char *rest = FeUi_BreakLine(name, width, two, FE_FONT_BLACK, line[0], sizeof(line[0]));

        rest = FeUi_BreakLine(rest, width, two, FE_FONT_BLACK, line[1], sizeof(line[1]));
        if (*rest != 0 || line[1][0] == 0 || FeUi_TextWidth(line[0], two, FE_FONT_BLACK) > width
            || FeUi_TextWidth(line[1], two, FE_FONT_BLACK) > width)
            continue;
        for (int i = 0; i < 2; i++)
            FeUi_Text(line[i], m, 0, y + (i - .5f) * two * 1.15f, two, FE_FONT_BLACK, FE_NAVY, .5f, alpha);
        return;
    }
    FeUi_Text(name, m, 0, y, size, FE_FONT_BLACK, FE_NAVY, .5f, alpha);
}

/* ---------- the shop ---------- */

static void Shop(float t, const FeBoardState *st)
{
    float W = gFeUi.w, H = gFeUi.h, land = gFeUi.land;
    float cx = W / 2, gap = land ? 430 : 400, cw = 340, ch = 470;
    bool large = S.panel.drawing && S.panel.large;
    float cy = large ? 392 : land ? H * (!FeUi_ByTouch() ? .53f : S.panel.drawing ? .5f : .48f) : H * .44f;
    float close = S.closeT > 0 ? FeUi_InOut(FeUi_Clamp01((S.clock - S.closeT) / .45f)) : 0;
    float appear = FeUi_Clamp01(t / .3f) * (1 - close);
    int n = st->shop.count, order[FE_SHOP_ITEMS], sel = st->shop.cursor;
    char buf[256];

    if (st->shop.closing && S.closeT == 0)
        S.closeT = S.clock;
    if (st->shop.bought && S.boughtT == 0)
    {
        S.boughtT = S.clock;
        S.coinsFrom = (int)S.coinsShown;
    }
    /* The game upgrades the ball with the shop still open: the card stamped
     * BOUGHT! keeps the ball it sold, not the one after it. */
    if (S.boughtT == 0)
        S.ballSold = st->shop.ballLevel, S.coinsShown = (float)st->shop.coins;
    else
        S.coinsShown = FeUi_Lerp((float)S.coinsFrom, (float)st->shop.coins, FeUi_InOut(FeUi_Tw(S.clock, S.boughtT, .8f)));
    Follow(sel, n);
    /* A when it cannot be paid: the game says no (its sound); the card shakes. */
    if (st->shop.ready && !st->shop.bought && (S.pressed & KEY_A)
        && (st->shop.price[sel] < 0 || st->shop.price[sel] > st->shop.coins))
        S.shakeT = S.clock;
    Dim(appear * .9f);
    /* (Clear of the coin counter at the right: 220 wide, centred W - 190 or W - 150.) */
    FeUi_BadgeFit(FeText(TX_SHOP_TITLE), cx,
                  TopY() + (Still() ? 0 : (1 - FeUi_OutBack(FeUi_Tw(t, 0, .6f), 1.6f)) * -220) + close * -200, appear,
                  W - 2 * ((land ? 190 : 150) + 120));
    {
        /* The coins, top right. */
        float x = W - (land ? 190 : 150), y = TopY(), pop = Still() ? 1 : FeUi_OutBack(FeUi_Tw(t, .15f, .5f), 1.8f);
        float bump = S.boughtT > 0 ? sinf(FeUi_Tw(S.clock, S.boughtT + .6f, .4f) * FE_PI) * .12f : 0;
        FeMat m = FeUi_Mul(FeUi_T(x, y), FeUi_TRS(0, 0, 0, pop + bump, pop + bump));

        FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 8)), 220, 86, 43, 20, FE_HEX(0x000000, .35f * appear));
        FeUi_Box(m, 220, 86, 43, FE_NAVY, FE_NAVY, FE_WHITE, 5, appear);
        Coin(x - 62 * (pop + bump), y, 26 * (pop + bump), appear);
        snprintf(buf, sizeof(buf), "%d", (int)(S.coinsShown + .5f));
        FeUi_Text(buf, m, 30, 0, 50, FE_FONT_BLACK, FE_YELLOW, .5f, appear);
    }
    Order(n, S.pos + S.drag, order);
    for (int o = 0; o < n; o++)
    {
        int i = order[o], item = st->shop.item[i], price = st->shop.price[i];
        float d = remainderf(i - (S.pos + S.drag), (float)n), a, shade, depth;
        bool chosen = i == sel && fabsf(d) < .5f, poor = price < 0 || price > (int)S.coinsShown;
        float lift = CardEnter(t, i, (float)sel, n, false) + close * (300 + fabsf(d) * 80);
        float shake = i == sel && S.shakeT > 0 ? sinf((S.clock - S.shakeT) * 48) * 22 * (1 - FeUi_Tw(S.clock, S.shakeT, .42f)) : 0;
        float stamp = i == sel && S.boughtT > 0 ? FeUi_Tw(S.clock, S.boughtT + .82f, .45f) : 0;
        float bump = stamp > 0 ? sinf(FeUi_Clamp01(stamp * 1.2f) * FE_PI) * .08f : 0;
        FeMat m = CardAt(cx, cy, gap, d, &a, &shade, &depth);

        m = FeUi_Mul(FeUi_T(shake, lift), FeUi_Mul(m, FeUi_TRS(0, 0, 0, 1 + bump, 1 + bump)));
        a *= appear;
        if (a <= 0.01f)
            continue;
        if (depth < 2.6f)
            Hit(HIT_CARD, (int)lroundf(d), cx + d * gap * .9f, cy, cw * .9f, ch);
        if (chosen)
        {
            FeUi_Shadow(m, cw + 40, ch + 40, 60, 60, FE_HEX(0xffcf1f, .55f * a));
            FeUi_Box(m, cw + 16, ch + 16, 46, FE_WHITE, FE_WHITE, FE_WHITE, 0, a);
        }
        else
            FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 22)), cw, ch, 40, 40, FE_HEX(0x000000, .45f * a));
        FeUi_Box(m, cw, ch, 40, FE_WHITE, FE_HEX(0xe8eef8, 1), chosen ? FE_YELLOW : FE_HEX(0xc9d5ea, 1), chosen ? 8 : 4, a);
        ItemPicture(item, st, FeUi_Mul(m, FeUi_T(0, -ch * .5f + 26 + (cw - 48) / 3)), cw - 48, chosen, a);
        ItemName(item, buf, sizeof(buf));
        CardName(buf, m, ch * .13f, cw - 40, large ? 46 : 38, a);
        {
            /* The price: a dark pill, red when it cannot be paid. */
            FeMat p = FeUi_Mul(m, FeUi_T(0, ch * .36f));
            float flash = i == sel && S.shakeT > 0 ? 1 - FeUi_Tw(S.clock, S.shakeT, .6f) : 0;
            FeCol bg = FeUi_Mix(poor ? FE_HEX(0x5b2030, 1) : FE_NAVY, FE_RED, flash);

            FeUi_Box(p, 170, 64, 32, bg, bg, FE_WHITE, 4, a);
            if (price < 0)
                FeUi_TextFit(FeText(TX_SHOP_SOLD_OUT), p, 0, 0, 28, FE_FONT_BLACK, FE_HEX(0xff9aa8, 1), .5f, a, 150);
            else
            {
                snprintf(buf, sizeof(buf), "%d", price);
                {
                    FeMat cm = FeUi_Mul(p, FeUi_T(-40, 0));
                    FeUi_Disc(0, 2, 20, FE_HEX(0xb36b00, 1)), FeUi_Disc(0, 0, 20, FE_HEX(0xf2a900, 1)),
                        FeUi_Disc(0, 0, 14, FE_HEX(0xffd84a, 1));
                    FeUi_Flush(cm, a);
                }
                FeUi_Text(buf, p, 22, 0, 36, FE_FONT_BLACK, poor ? FE_HEX(0xff9aa8, 1) : FE_YELLOW, .5f, a);
            }
        }
        if (shade > 0)
        {
            FeUi_Box(m, cw, ch, 40, FE_HEX(0x0a1430, shade * 1.6f), FE_HEX(0x0a1430, shade * 1.6f), FE_HEX(0, 0), 0, a);
        }
        if (stamp > 0)
        {
            /* BOUGHT!: stamped on with a spring. */
            float k = Still() ? 1 : FeUi_OutBack(stamp, 2.2f), s = 2.2f - 1.2f * k;
            FeMat sm = FeUi_Mul(m, FeUi_TRS(0, -ch * .08f, -.22f, s, s));

            FeUi_Box(sm, 300, 84, 18, FE_HEX(0xffffff, .9f), FE_HEX(0xffffff, .9f), FE_RED, 7, FeUi_Clamp01(stamp * 3) * a);
            FeUi_TextFit(FeText(TX_SHOP_BOUGHT), sm, 0, 0, 42, FE_FONT_BLACK, FE_RED, .5f, FeUi_Clamp01(stamp * 3) * a,
                         270);
        }
    }
    if (S.boughtT > 0 && !Still())
    {
        /* Coins fly from the counter to the price. */
        float fx = W - (land ? 252 : 212), fy = TopY(), tx = cx, ty = cy + ch * .36f * 1.1f;
        int coins = 10;

        for (int i = 0; i < coins; i++)
        {
            float k = FeUi_Tw(S.clock, S.boughtT + i * .045f, .65f), e = FeUi_InOut(k);
            float mx = (fx + tx) / 2 + (Hash(i) - .5f) * 300, my = fminf(fy, ty) - 200 - Hash(i + 9) * 150;
            float x = (1 - e) * (1 - e) * fx + 2 * (1 - e) * e * mx + e * e * tx;
            float y = (1 - e) * (1 - e) * fy + 2 * (1 - e) * e * my + e * e * ty;

            if (k > 0 && k < 1)
                Coin(x, y, 20 * (1.3f - .5f * e), 1);
        }
        if (S.clock - S.boughtT > .82f && S.clock - S.boughtT < .82f + 1 / 60.0f)
            Burst(cx, cy, 26, FE_YELLOW, 300);
    }
    {
        /* What the chosen item does. */
        int item = st->shop.item[sel], price = st->shop.price[sel];
        float y = cy + ch * .55f + (large ? 42 : 70), swap = Still() ? 1 : FeUi_Clamp01((S.clock - S.swapT) / .25f);
        char text[512];

        ItemText(item, st->field, st->shop.ballLevel, text, sizeof(text));
        if (price > st->shop.coins && !st->shop.bought)
        {
            size_t len = strlen(text);
            if (len < sizeof(text) - 1)
                text[len++] = '\n';
            FeTextf(TX_SHOP_NEED_COINS, text + len, (int)(sizeof(text) - len), price - st->shop.coins);
        }
        float alpha = appear * FeUi_Tw(t, .45f, .3f) * swap * (1 - (S.boughtT > 0));
        /* (Larger on the backglass, which is only a part of the picture.) */
        if (large)
            WrappedOver(text, cx, y + (1 - swap) * 14, W - 100, 42, H - (FeUi_ByTouch() ? 12 : 110), FE_FONT_BOLD, FE_WHITE,
                        alpha);
        else
            Wrapped(text, cx, y + (1 - swap) * 14, S.panel.drawing ? 1500 : land ? FeUi_ByTouch() ? fminf(1500, W - 120) : 1100 : W - 120,
                    S.panel.drawing ? 42 : 32, FE_FONT_BOLD, FE_WHITE, alpha);
    }
    if (!st->shop.bought && !st->shop.closing)
    {
        static const int kButtons[] = {FE_BTN_LEFTRIGHT, FE_BTN_A, FE_BTN_B};
        const char *words[] = {FeText(TX_HINT_CHOOSE), FeText(TX_SHOP_BUY), FeText(TX_SHOP_LEAVE)};

        PanelButtons(kButtons, words, 3, appear * FeUi_Tw(t, .4f, .3f));
    }
    DrawBursts();
}

/* ---------- the evolution choice ---------- */

/* The finger's up and down: another stage of the chosen card's chain. It
 * answers nothing, so it is no FeUi_Answer but a small button on the card's
 * edge, with the chain's dots, one a stage. */
static void StageButton(float cx, float cy, int stage, int last, float alpha)
{
    const char *word = FeText(TX_EVOLUTION_STAGE);
    float size = 32, h = 72, dots = (last + 1) * 24, text = fminf(FeUi_TextWidth(word, size, FE_FONT_BLACK), 200);
    float w = 26 + 26 + 16 + text + 18 + dots + 14, x = cx - w / 2 + 26 + 13;
    FeMat m = FeUi_T(x, cy);

    if (alpha <= 0)
        return;
    FeUi_Shadow(FeUi_T(cx, cy + 6), w, h, h / 2, 16, FE_HEX(0x0a1430, .35f * alpha));
    FeUi_Box(FeUi_T(cx, cy), w, h, h / 2, FE_NAVY, FE_NAVY, FE_WHITE, 4, alpha);
    for (int way = -1; way <= 1; way += 2)
    {
        FeUi_V(0, way * 22, FE_WHITE), FeUi_V(-12, way * 6, FE_WHITE), FeUi_V(12, way * 6, FE_WHITE);
    }
    FeUi_Flush(m, alpha);
    x += 13 + 16;
    FeUi_TextFit(word, FE_ID, x, cy, size, FE_FONT_BLACK, FE_WHITE, 0, alpha, text);
    x += text + 18 + 12;
    for (int i = 0; i <= last; i++)
        FeUi_Disc(x + i * 24, cy, 8, i == stage ? FE_HEX(0x2fd36b, 1) : FE_HEX(0x6d7fae, 1));
    FeUi_Flush(FE_ID, alpha);
    if (alpha > .5f)
        Hit(HIT_KEY, stage < last ? KEY_UP : KEY_DOWN, cx, cy, w + 40, h * 1.6f);
}

static void Evo(float t, const FeBoardState *st)
{
    float W = gFeUi.w, H = gFeUi.h, land = gFeUi.land;
    float cx = W / 2, cy = S.panel.drawing && S.panel.large ? 382 : land ? H * .54f : H * .44f, gap = land ? 430 : 400, cw = 360, ch = 470;
    float close = S.closeT > 0 ? FeUi_Clamp01((S.clock - S.closeT) / .5f) : 0;
    float appear = FeUi_Clamp01(t / .3f);
    int n = st->evo.count, order[FE_EVO_MAX], sel = st->evo.cursor;
    char buf[160];

    if (st->evo.closing && S.closeT == 0)
        S.closeT = S.clock;
    if (n <= 0)
        return;
    Follow(sel, n);
    Dim(appear * .85f * (1 - FeUi_Tw(S.clock - S.closeT, .9f, .4f) * (S.closeT > 0)));
    FeUi_Badge(FeText(TX_EVOLUTION_TITLE), cx, TopY() + (Still() ? 0 : (1 - FeUi_OutBack(FeUi_Tw(t, 0, .6f), 1.6f)) * -220),
               appear * (1 - close));
    Order(n, S.pos + S.drag, order);
    for (int o = 0; o < n; o++)
    {
        int i = order[o];
        float d = remainderf(i - (S.pos + S.drag), (float)n), a, shade, depth;
        bool chosen = i == sel && fabsf(d) < .5f;
        float lift = CardEnter(t, i, (float)sel, n, true);
        FeMat m = CardAt(cx, cy, gap, d, &a, &shade, &depth);
        int species = st->evo.species[i], to = st->evo.evolvesTo[i];
        /* Up / down look at the chain's later stages, on the chosen card. */
        int shown = chosen && st->evo.chain > 0 ? st->evo.preview : species;
        int shownFlag = chosen && st->evo.chain > 0 ? st->evo.previewFlag : 4;

        if (n == 1)
            a = 1, shade = 0;
        m = FeUi_Mul(FeUi_T(0, lift), m);
        a *= appear * (i == sel ? 1 - FeUi_Tw(S.clock - S.closeT, .5f, .35f) * (S.closeT > 0) : 1 - close);
        if (a <= .01f)
            continue;
        if (depth < 2.6f)
            Hit(HIT_CARD, (int)lroundf(d), cx + d * gap * .9f, cy, cw * .9f, ch);
        if (chosen)
        {
            FeUi_Shadow(m, cw + 40, ch + 40, 60, 60, FE_HEX(0x2fd36b, .6f * a));
            FeUi_Box(m, cw + 16, ch + 16, 46, FE_WHITE, FE_WHITE, FE_WHITE, 0, a);
        }
        else
            FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 22)), cw, ch, 40, 40, FE_HEX(0x000000, .45f * a));
        FeUi_Box(m, cw, ch, 40, FE_WHITE, FE_HEX(0xe8eef8, 1), chosen ? FE_HEX(0x2fd36b, 1) : FE_HEX(0xc9d5ea, 1), chosen ? 8 : 4, a);
        {
            /* The stage: a pedestal and the Pokémon. */
            float bob = chosen && !Still() ? sinf(S.clock * 2.2f) * 8 : 0;
            FeMat pm = FeUi_Mul(m, FeUi_T(0, -ch * .14f));

            FeUi_Disc(0, 96, 120, FE_HEX(0xc9d5ea, .6f));
            FeUi_Flush(FeUi_Mul(pm, FeUi_TRS(0, 0, 0, 1, .22f)), a);
            FramedLive(FeUi_Mul(pm, FeUi_T(0, bob)), shown, shownFlag, 270, a, chosen, S.t0);
            if (chosen && close > 0 && !Still())
            {
                /* Confirmed: it beats white, faster and faster. */
                float beat = sinf(powf(close, 1.6f) * 40);
                FeUi_Box(FeUi_Mul(pm, FeUi_T(0, bob)), 270, 180, 19, FE_WHITE, FE_WHITE, FE_HEX(0, 0), 0, a * (beat > 0 ? beat : 0));
            }
        }
        snprintf(buf, sizeof(buf), "%d/%d", i + 1, n);
        FeUi_Box(FeUi_Mul(m, FeUi_T(-cw / 2 + 62, -ch / 2 + 40)), 92, 40, 20, FE_NAVY, FE_NAVY, FE_HEX(0, 0), 0, a);
        FeUi_Text(buf, FeUi_Mul(m, FeUi_T(-cw / 2 + 62, -ch / 2 + 40)), 0, 0, 22, FE_FONT_BLACK, FE_WHITE, .5f, a);
        FeUi_TextFit(shown >= 0 && shownFlag ? FeDex_Name(shown) : "?????", m, 0, ch * .16f, 44, FE_FONT_BLACK, FE_NAVY,
                     .5f, a, cw - 40);
        {
            /* What it becomes: its name once the Pokédex has seen it (looking
             * at a later stage: what it comes from). */
            const char *name = to < 0 ? "-" : st->evo.flag[i] ? FeDex_Name(to) : "???";
            float nudge = Still() ? 0 : sinf(S.clock * 5) * 4, small = S.panel.drawing && S.panel.large ? 36 : 28;
            FeMat em = FeUi_Mul(m, FeUi_T(0, ch * .32f));

            if (shown != species)
            {
                FeTextf(TX_EVOLUTION_FROM, buf, sizeof(buf), FeDex_Name(species));
                FeUi_TextFit(buf, em, 0, 0, small, FE_FONT_BOLD, FE_HEX(0x6a7593, 1), .5f, a, cw - 40);
            }
            else
            {
                float size = FeUi_FitSize(name, cw - 100, small, FE_FONT_BOLD);
                float ax = -FeUi_TextWidth(name, size, FE_FONT_BOLD) / 2 - 30 + nudge;
                FeUi_Line(ax - 14, 0, ax + 8, 0, 6, FE_HEX(0x1f9d55, 1));
                FeUi_Line(ax, -9, ax + 10, 0, 6, FE_HEX(0x1f9d55, 1));
                FeUi_Line(ax, 9, ax + 10, 0, 6, FE_HEX(0x1f9d55, 1));
                FeUi_Flush(em, a);
                FeUi_Text(name, em, 10, 0, size, FE_FONT_BOLD, FE_HEX(0x6a7593, 1), .5f, a);
            }
        }
        if (chosen && st->evo.chainMax > 0 && !FeUi_ByTouch()) /* (the finger's button has them) */
        {
            /* The chain: a dot a stage. */
            for (int k = 0; k <= st->evo.chainMax; k++)
            {
                float x = (k - st->evo.chainMax / 2.0f) * 30;
                FeUi_Disc(x, ch * .44f, 9, k == st->evo.chain ? FE_HEX(0x2fd36b, 1) : FE_HEX(0xc9d5ea, 1));
            }
            FeUi_Flush(m, a);
        }
        if (shade > 0 && n > 1)
            FeUi_Box(m, cw, ch, 40, FE_HEX(0x0a1430, shade * 1.6f), FE_HEX(0x0a1430, shade * 1.6f), FE_HEX(0, 0), 0, a);
    }
    if (close > 0 && !Still())
    {
        /* The flash. */
        float k = FeUi_Clamp01((S.clock - S.closeT) / .5f), out = FeUi_Tw(S.clock, S.closeT + .5f, .6f);
        float r = FeUi_Lerp(200, W, FeUi_OutCubic(k));

        Glow(cx, cy - ch * .14f, r, FE_HEX(0xffffff, 1));
        FeUi_Flush(FE_ID, k * (1 - out));
        if (S.clock - S.closeT > .5f && S.clock - S.closeT < .5f + 1 / 60.0f)
            Burst(cx, cy - ch * .14f, 40, FE_HEX(0x2fd36b, 1), 420);
    }
    if (!st->evo.closing)
    {
        static const int kButtons[] = {FE_BTN_LEFTRIGHT, FE_BTN_UPDOWN, FE_BTN_A};
        const char *words[] = {FeText(TX_HINT_CHOOSE), FeText(TX_EVOLUTION_STAGE), FeText(TX_EVOLUTION_EVOLVE)};
        int first = n > 1 ? 0 : 1, count = st->evo.chainMax > 0 ? 3 : 2;

        if (st->evo.chainMax > 0 && FeUi_ByTouch())
            StageButton(cx, cy + ch / 2, st->evo.chain, st->evo.chainMax, appear * FeUi_Tw(t, .4f, .3f));
        if (st->evo.chainMax == 0)
        {
            static const int kNoChain[] = {FE_BTN_LEFTRIGHT, FE_BTN_A};
            const char *w2[] = {words[0], words[2]};
            PanelButtons(kNoChain + first, w2 + first, 2 - first, appear * FeUi_Tw(t, .4f, .3f));
        }
        else
            PanelButtons(kButtons + first, words + first, count - first, appear * FeUi_Tw(t, .4f, .3f));
    }
    DrawBursts();
}

/* ---------- the evolution itself ---------- */

/* The original's cutscene, kept in time with the game's (RunEvolutionCutscene,
 * its frames): a black band wipes in behind the Pokémon at 36, the word
 * EVOLUTION runs along it in three sizes and speeds, orange to red, lightning
 * strikes from 120, the picture turns white from 270, the screen from 300,
 * and at 360 the white lifts off what it became. */
#define EVO_BAND 30
#define EVO_STRIKES 120
#define EVO_WHITE 300
#define EVO_REVEAL 360

/* The word over and over along y, coming in from the left at frame from:
 * speed in units a second. */
static void EvoWords(float f, float from, float y, float size, float speed, FeCol c, FeCol edge, FeMat m, float alpha)
{
    const char *word = FeText(TX_EVOLUTION_TITLE);
    float W = gFeUi.w, w = FeUi_TextWidth(word, size, FE_FONT_BLACK), step = w + size * .55f;
    float head = Still() ? W * .5f + step : (f - from) / 60 * speed - W * .08f;
    FeTextStyle st = {FE_FONT_BLACK, size, {c.r, c.g, c.b, 1}, {0}, 0, {edge.r, edge.g, edge.b, 1}, {0, .07f}, .01f, 1, 0};

    if (f < from)
        return;
    while (head - w > W * 1.05f)
        head -= step;
    for (float x = head; x > -W * .05f; x -= step)
        FeDraw_Text(word, m.m, x, y, &st, alpha);
}

/* A strike of lightning from (x, y0) down to y1, its own shape by seed: a
 * white core in a blue glow, and a branch or two. */
static void Lightning(float x, float y0, float y1, int seed, float width, float alpha)
{
    const int n = 9;
    float px[10], py[10];

    for (int i = 0; i <= n; i++)
    {
        px[i] = x + (Hash(seed * 31 + i) - .5f) * (y1 - y0) * .2f;
        py[i] = y0 + (y1 - y0) * i / n;
    }
    for (int pass = 0; pass < 3; pass++)
    {
        float w = pass == 0 ? width * 4.5f : pass == 1 ? width * 2.2f : width;
        FeCol c = pass == 0 ? FE_HEX(0x2f7bff, .22f) : pass == 1 ? FE_HEX(0x7cc4ff, .6f) : FE_WHITE;

        for (int i = 0; i < n; i++)
            FeUi_Line(px[i], py[i], px[i + 1], py[i + 1], w * (1 - .4f * i / n), c);
        for (int b = 0; b < 2; b++)
        {
            int at = 3 + b * 3;
            float side = Hash(seed * 7 + b) < .5f ? -1 : 1, bx = px[at], by = py[at];

            for (int i = 0; i < 3; i++)
            {
                float nx = bx + side * (y1 - y0) * (.04f + .05f * Hash(seed * 13 + b * 5 + i));
                float ny = by + (y1 - y0) * .075f;
                FeUi_Line(bx, by, nx, ny, w * (.55f - .12f * i), c);
                bx = nx, by = ny;
            }
        }
    }
    FeUi_Flush(FE_ID, alpha);
}

static void Rays(float x, float y, float r, float t, FeCol c, float alpha);

static void Evolving(float t, const FeBoardState *st, bool gone)
{
    float W = gFeUi.w, H = gFeUi.h, land = gFeUi.land, f = (float)st->timer;
    float cx = W / 2, cy = land ? H * .5f : H * .44f, bh = land ? 620 : 700, pw = land ? 460 : 520;
    float leave = gone ? 1 - FeUi_Tw(S.clock, S.goneT, .25f) : 1;
    float white = f < EVO_WHITE    ? 0
                  : f < EVO_REVEAL ? FeUi_Clamp01((f - EVO_WHITE) / 16)
                                   : FeUi_Clamp01(1 - (f - EVO_REVEAL) / 56);
    FeMat skew = SkewY(cx, Still() ? 0 : -4);

    FeUi_Rect(0, 0, W, H, FE_HEX(0x0a1430, .55f));
    FeUi_Flush(FE_ID, FeUi_Clamp01(f / 30) * leave);
    if (f < EVO_REVEAL)
    {
        NxGfxTexture *early;
        float shown;

        float in = Still() ? 1 : FeUi_InOut(FeUi_Clamp01((f - EVO_BAND) / 34)), a = Still() ? FeUi_Clamp01(f / 30) : 1;
        float x0 = -W * .05f, right = x0 + W * 1.1f * in;
        /* Towards the change everything quickens: 0 at 150, 1 at the white. */
        float rush = FeUi_Clamp01((f - 150) / 150);

        /* What it will be is read by the time its silhouette flicks in. */
        if (gNxSettings.pokemon3d)
            FeCardModel_Want(st->evolving.to, (int)(pw * S.unit + .5f), false, false, 0, true, .55f, &early, &shown);

        /* The band, the light of the change rising in its middle. */
        FeUi_Rect(x0, cy - bh / 2, right - x0, bh, FE_HEX(0x08060a, .96f));
        FeUi_Flush(skew, a);
        if (rush > 0)
        {
            FeCol mid = FE_HEX(0xff7a1c, .42f * rush), off = FE_HEX(0xff3a0c, 0);
            FeUi_Quad4(x0, cy - bh / 2, right, cy - bh / 2, right, cy, x0, cy, off, off, mid, mid);
            FeUi_Quad4(x0, cy, right, cy, right, cy + bh / 2, x0, cy + bh / 2, mid, mid, off, off);
            FeUi_Flush(skew, a);
        }

        /* The words: the far ones small, slow and dark, behind the Pokémon. */
        {
            static const struct
            {
                float from, y, size, speed; /* y and size in the band's height */
                unsigned c, edge;
            } kRows[] = {
                {90, -.1f, .085f, 340, 0xb81a22, 0x4a0810}, {96, .11f, .085f, 340, 0xb81a22, 0x4a0810},
                {80, -.25f, .14f, 560, 0xf03a1c, 0x7a1408}, {100, .25f, .14f, 560, 0xf03a1c, 0x7a1408},
                {60, -.455f, .235f, 840, 0xff8412, 0xb83a00}, {120, .455f, .235f, 840, 0xff8412, 0xb83a00},
            };

            for (unsigned i = 0; i < sizeof(kRows) / sizeof(kRows[0]); i++)
                EvoWords(f, kRows[i].from - 25, cy + kRows[i].y * bh, kRows[i].size * bh, kRows[i].speed * (land ? 1 : .8f),
                         FE_HEX(kRows[i].c, 1), FE_HEX(kRows[i].edge, 1), skew, a);
        }

        /* Lightning down the band, beside the Pokémon, now and then on it. */
        if (f > EVO_STRIKES - 20 && !Still())
            for (int lane = 0; lane < 3; lane++)
            {
                int every = lane == 2 ? 46 : 31, n = (int)(f + lane * 13) / every;
                float age = fmodf(f + lane * 13, (float)every) / 15;
                float x = lane == 2 ? cx + (Hash(n * 5) - .5f) * pw * .8f
                                    : cx + (lane ? 1 : -1) * (pw * .62f + Hash(n * 3 + lane) * (W * .5f - pw * .62f) * .85f);

                if (age < 1 && (lane < 2 || f > 180))
                    Lightning(x, cy - bh * .5f, cy + bh * .42f, n * 17 + lane, land ? 12 : 10,
                              (fmodf(age * 3, 1) < .75f ? 1 : .35f) * (1 - age * age));
            }

        /* The Pokémon: its light, and its picture flicking to what it will
         * be, faster and faster, until both are white. */
        {
            float pop = Still() ? 1 : FeUi_OutBack(FeUi_Clamp01((f - 8) / 26), 1.6f), appear = FeUi_Clamp01((f - 4) / 14);
            float pulse = Still() ? 0 : sinf(rush * rush * 60) * .5f + .5f;
            float s = pop * (1 + .08f * rush * pulse + .25f * FeUi_Clamp01((f - 285) / 30));
            float turns = rush * rush * 11, blank = .18f * rush * pulse;
            bool next = !Still() && rush > 0 && rush < 1 && fmodf(turns, 1) > .5f;
            float shake = Still() ? 0 : rush * 7;
            FeMat m = FeUi_TRS(cx + sinf(f * 2.3f) * shake, cy + cosf(f * 3.1f) * shake, 0, s, s);

            if (rush > 0 && !Still())
            {
                Glow(cx, cy, pw * (.75f + .7f * rush + .1f * pulse), FE_HEX(0xffd98a, .75f * rush));
                FeUi_Flush(FE_ID, 1);
                /* Sparks drawn into it. */
                for (int i = 0; i < 26; i++)
                {
                    float k = fmodf(Hash(i + 11) + f / 60 * (1.1f + Hash(i) * .8f), 1), an = Hash(i + 40) * 2 * FE_PI;
                    float r = pw * (1.5f * (1 - k * k) + .2f), r2 = r + 46 * (1 - k) + 14;

                    FeUi_Line(cx + cosf(an) * r, cy + sinf(an) * r * .75f, cx + cosf(an) * r2, cy + sinf(an) * r2 * .75f, 6,
                              FeUi_A(i % 3 ? FE_YELLOW : FE_WHITE, rush * FeUi_Clamp01(k * 4)));
                }
                FeUi_Flush(FE_ID, 1);
            }
            Framed(m, next ? st->evolving.to : st->evolving.from, next ? 1 : 4, pw, appear * a);
            blank = fmaxf(blank, next ? .2f : 0);
            blank = fmaxf(blank, FeUi_Clamp01((f - 262) / 36));
            FeUi_Box(m, pw, pw * 32 / 48, pw * .07f, FE_WHITE, FE_WHITE, FE_WHITE, 0, blank * appear * a);
        }
    }
    else
    {
        /* What it became: out of the white, in a burst of light. */
        float k = f - EVO_REVEAL, s = Still() ? 1 : 1.25f - .25f * FeUi_OutCubic(FeUi_Clamp01(k / 40));
        float bob = Still() ? 0 : sinf(S.clock * 2) * 8;

        Rays(cx, cy, fmaxf(W, H) * .8f, t, FE_HEX(0xffe27a, .5f), FeUi_Clamp01(k / 30) * leave);
        Glow(cx, cy, pw * 1.15f, FE_HEX(0xfff3c4, .8f));
        FeUi_Flush(FE_ID, leave);
        Framed(FeUi_TRS(cx, cy + bob, 0, s, s), st->evolving.to, 4, pw, leave);
        if (S.lastPhase < 0 && k > 18)
        {
            S.lastPhase = 1;
            if (!Still())
                Burst(cx, cy, 34, FE_YELLOW, 620), Burst(cx, cy, 18, FE_WHITE, 420);
        }
        DrawBursts();
    }
    if (white > 0)
    {
        FeUi_Rect(0, 0, W, H, FE_WHITE);
        FeUi_Flush(FE_ID, white);
    }
}

/* ---------- "caught!" ---------- */

#define CAUGHT_FLY .7f

static void Caught(float t, const FeBoardState *st, bool gone)
{
    float W = gFeUi.w, H = gFeUi.h, land = gFeUi.land;
    float cx = W / 2, cy = land ? H * .5f : H * .44f, cw = land ? 1180 : 960, chh = land ? 520 : 760;
    /* The game slides its banner out from frame 156: the card flies then. */
    bool leaving = gone || st->timer > 155;
    float open = Still() ? FeUi_Clamp01(t / .3f) : FeUi_OutCubic(FeUi_Tw(t, .15f, .7f));
    float fly, e, counterX = W - (land ? 180 : 150), counterY = TopY();
    int count = st->caught.caughtCount + (st->caught.evolution ? 0 : 1);
    char buf[160];

    if (st->caught.evolution && !Still())
        t += .14f, open = FeUi_OutCubic(FeUi_Tw(t, .15f, .7f)); /* straight from the evolution's light */
    if (leaving && S.flyT == 0)
        S.flyT = S.clock;
    fly = S.flyT > 0 ? FeUi_Clamp01((S.clock - S.flyT) / CAUGHT_FLY) : 0;
    e = FeUi_InOut(fly);
    {
        /* The board darkens a little under the card. */
        float a = .55f * (st->caught.evolution ? 1 : FeUi_Clamp01(t / .3f)) * (1 - e); /* dark already if it evolved */
        FeUi_Rect(0, 0, W, H, FE_HEX(0x0a1430, a));
        FeUi_Flush(FE_ID, 1);
    }
    if (!st->caught.evolution)
    {
        /* The caught count, top right: it takes the card in. */
        float bump = fly >= 1 ? sinf(FeUi_Tw(S.clock, S.flyT + CAUGHT_FLY, .5f) * FE_PI) * .25f : 0;
        float pop = Still() ? 1 : FeUi_OutBack(FeUi_Tw(t, .1f, .5f), 1.8f);
        FeMat m = FeUi_Mul(FeUi_T(counterX, counterY), FeUi_TRS(0, 0, 0, pop + bump, pop + bump));
        float a = FeUi_Clamp01(t / .3f) * (1 - FeUi_Tw(S.clock, S.flyT + CAUGHT_FLY + .9f, .4f) * (S.flyT > 0));

        FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 8)), 200, 86, 43, 20, FE_HEX(0x000000, .35f * a));
        FeUi_Box(m, 200, 86, 43, FE_NAVY, FE_NAVY, FE_WHITE, 5, a);
        FeUi_Pokeball(FeUi_Mul(m, FeUi_T(-50, 0)), 28, a);
        snprintf(buf, sizeof(buf), "%d", fly >= 1 ? count : count - 1);
        FeUi_Text(buf, m, 32, 0, 46, FE_FONT_BLACK, FE_WHITE, .5f, a);
        if (fly >= 1 && S.clock - S.flyT - CAUGHT_FLY < 1 / 60.0f)
            Burst(counterX, counterY, 16, FE_YELLOW, 140);
    }
    if (fly < 1)
    {
        float tx = st->caught.evolution ? cx : counterX, ty = st->caught.evolution ? cy - 300 : counterY;
        float s = FeUi_Lerp(.2f + .8f * open, .06f, e), a = (st->caught.evolution ? 1 - e : 1 - e * .6f) * FeUi_Clamp01(t * 6);
        FeMat m = FeUi_Mul(FeUi_T(FeUi_Lerp(cx, tx, e), FeUi_Lerp(cy, ty, e)), FeUi_TRS(0, 0, 0, s, s));
        float px = land ? -cw * .25f : 0, py = land ? 0 : -chh * .2f, tx0 = land ? -cw * .02f : -cw * .42f, ty0 = land ? -110 : chh * .09f;
        int sp = st->caught.species;

        if (t < .65f && !Still())
        {
            /* The flash as it opens. */
            float k = FeUi_Tw(t, .15f, .5f);
            FeUi_Rect(0, 0, W, H, FE_HEX(0xffffff, .9f * sinf(k * FE_PI)));
            FeUi_Flush(FE_ID, 1);
        }
        FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 24)), cw, chh, 60, 50, FE_HEX(0x000000, .5f * a));
        FeUi_Box(m, cw, chh, 56, FE_WHITE, FE_HEX(0xe9f0fb, 1), FE_YELLOW, 8, a);
        {
            /* Rays turning behind the Pokémon. */
            float rot = Still() ? 0 : S.clock * .2f;
            for (int i = 0; i < 22; i++)
            {
                float a0 = rot + i * 2 * FE_PI / 22, a1 = a0 + FE_PI / 22, r = land ? 360 : 340;
                FeUi_V(px, py, FE_HEX(0xffcf1f, .32f));
                FeUi_V(px + cosf(a0) * r, py + sinf(a0) * r, FE_HEX(0xffcf1f, 0));
                FeUi_V(px + cosf(a1) * r, py + sinf(a1) * r, FE_HEX(0xffcf1f, 0));
            }
            FeUi_Flush(m, a);
        }
        FramedLive(FeUi_Mul(m, FeUi_T(px, py + (Still() ? 0 : sinf(S.clock * 2) * 8))), sp, 4, land ? 420 : 480, a,
                   true, S.t0);
        {
            float align = 0;
            float x = tx0, y = ty0, room = land ? cw / 2 - tx0 - 50 : cw - 80;

            if (!land)
                x = 0, align = .5f;
            FeUi_TextFit(st->caught.evolution ? FeText(TX_EVOLUTION_DONE) : FeText(TX_CAUGHT_TITLE), m, x, y, 34,
                         FE_FONT_BLACK, FE_BLUE_BOTTOM, align, a, room);
            FeUi_TextFit(FeDex_Name(sp), m, x, y + 84, 92, FE_FONT_BLACK, FE_NAVY, align, a, room);
            FeTextf(TX_CAUGHT_NUMBER, buf, sizeof(buf), FeDex_Number(sp));
            FeUi_TextFit(buf, m, x, y + 164, 32, FE_FONT_BOLD, FE_HEX(0x6a7593, 1), align, a, room);
            if (st->caught.newInDex)
            {
                /* NEW IN THE POKÉDEX: springs in. */
                float k = Still() ? 1 : FeUi_OutBack(FeUi_Tw(t, .75f, .5f), 1.8f);
                const char *s = FeText(TX_CAUGHT_NEW);
                float size = FeUi_FitSize(s, room - 60, 32, FE_FONT_BLACK), bw = FeUi_TextWidth(s, size, FE_FONT_BLACK) + 60;
                FeMat bm = FeUi_Mul(m, FeUi_Mul(FeUi_T(x + bw * (.5f - align) - (1 - k) * 60, y + 250), FeUi_TRS(0, 0, 0, .6f + .4f * k, .6f + .4f * k)));

                FeUi_Box(bm, bw, 64, 20, FE_RED, FE_RED, FE_HEX(0, 0), 0, a * FeUi_Clamp01(k * 2));
                FeUi_Text(s, bm, 0, 0, size, FE_FONT_BLACK, FE_WHITE, .5f, a * FeUi_Clamp01(k * 2));
            }
        }
        if (t > .15f && t < .15f + 1 / 60.0f)
            Burst(cx, cy, 24, FE_YELLOW, 420);
    }
    DrawBursts();
}

/* ---------- the ball saved ---------- */

/* Latios (Ruby) is blue, Latias (Sapphire) red: their two colours. */
static void LatiColours(int field, FeCol *c1, FeCol *c2)
{
    *c1 = field ? FE_HEX(0xe3203a, 1) : FE_HEX(0x3d6fe0, 1);
    *c2 = field ? FE_HEX(0xffb0bb, 1) : FE_HEX(0xa9c4ff, 1);
}

/* About three seconds, as the original's banner. */
#define SAVED_LENGTH 3.1f

/* A piece of the ribbon behind BALL SAVED: from u0 to u1 along it and v0 to
 * v1 across it (0 its middle), shaded from c0 to c1. The ribbon points left
 * like an arrow, by lean at its edges (v = half), so its ends and all that is
 * drawn on it share one shape; what is outside lo..hi is cut off. */
typedef struct
{
    float cy, half, lean;
} Ribbon;

static void RibbonPiece(const Ribbon *r, float u0, float u1, float v0, float v1, float lo, float hi, FeCol c0,
                        FeCol c1)
{
    float a = fmaxf(u0, lo), b = fminf(u1, hi);
    FeCol ca, cb;

    if (b <= a)
        return;
    ca = FeUi_Mix(c0, c1, (a - u0) / (u1 - u0)), cb = FeUi_Mix(c0, c1, (b - u0) / (u1 - u0));
    /* Above and below the middle: the arrow's two sides. */
    for (int side = 0; side < 2; side++)
    {
        float top = side ? fmaxf(v0, 0) : v0, bottom = side ? v1 : fminf(v1, 0);
        float dt = fabsf(top) / r->half * r->lean, db = fabsf(bottom) / r->half * r->lean;

        if (bottom > top)
            FeUi_Quad4(a + dt, r->cy + top, b + dt, r->cy + top, b + db, r->cy + bottom, a + db, r->cy + bottom, ca, cb,
                       cb, ca);
    }
}

static void Saved(float t, int field)
{
    const char *word = FeText(TX_BANNER_BALL_SAVED);
    char letters[40][5];
    float W = gFeUi.w, H = gFeUi.h, cx = W / 2, cy = H / 2;
    float h = gFeUi.land ? 260 : 190;
    float size = gFeUi.land ? 160 : 84, widths[40], total = 0;
    int n = Chars(word, letters, 40);
    FeMat skew = SkewY(cx, -6);
    FeCol c1, c2, deep;
    bool still = Still();
    float calm = FeUi_Clamp01(t / .3f) * FeUi_Clamp01((SAVED_LENGTH - t) / .3f); /* reduce motion: only fades */

    LatiColours(field, &c1, &c2);
    deep = FeUi_Mix(FE_HEX(0x060a1c, 1), c1, .25f);
    {
        /* The table darkens towards the band, in Latios' or Latias' colour. */
        float a = still ? calm : FeUi_Clamp01(t / .4f) * FeUi_Clamp01((SAVED_LENGTH - t) / .5f);
        FeCol edge = FeUi_A(deep, .14f), middle = FeUi_A(deep, .62f);

        FeUi_Quad4(0, 0, W, 0, W, cy, 0, cy, edge, edge, middle, middle);
        FeUi_Quad4(0, cy, W, cy, W, H, 0, H, middle, middle, edge, edge);
        FeUi_Flush(FE_ID, a);
    }
    if (!still)
    {
        /* Streaks of wind along the band: a sharp head to the left, a tail that
         * thins out; fewer, smaller and slower the farther from it. */
        float a = FeUi_Clamp01(t / .4f) * FeUi_Clamp01((SAVED_LENGTH - .2f - t) / .5f);
        float span = W + 2400; /* (a streak starts over once all of it is outside) */

        for (int i = 0; i < 30; i++)
        {
            float far = powf((i / 2 + Hash(i)) / 15, 1.4f), near = 1 - far;
            float y = cy + (i % 2 ? 1 : -1) * (h * .5f + 40 + far * H * .46f);
            float len = 260 + Hash(i + 20) * 380 + near * 360, w = 2.5f + near * (4 + Hash(i + 5) * 7);
            float x = fmodf(Hash(i + 40) * span - t * (1500 + near * 1500 + Hash(i + 60) * 500), span);
            FeCol c = FeUi_A(i % 3 ? c2 : FE_WHITE, .3f + .5f * near), gone = FeUi_A(c, 0);

            x += (x < 0 ? span : 0) - 1200;
            FeUi_V(x, y, c), FeUi_V(x + w * 5, y - w / 2, c), FeUi_V(x + w * 5, y + w / 2, c);
            FeUi_V(x + w * 5, y - w / 2, c), FeUi_V(x + len, y, gone), FeUi_V(x + w * 5, y + w / 2, c);
        }
        FeUi_Flush(skew, a);
    }
    {
        /* The band sweeps in from the right and out to the left, pointing the way
         * it goes: a dark ribbon with two light lines, then the band on it. */
        Ribbon r = {cy, h / 2, gFeUi.land ? 95 : 70};
        float from = -W * .1f - r.lean, to = W * 1.1f, lo = from, hi = to, out = h / 2 + 22;
        float mid = FeUi_Lerp(from, to, .55f);

        if (!still)
        {
            lo = to - (to - from) * FeUi_OutCubic(FeUi_Tw(t, .5f, .38f));
            hi = to - (to - from) * FeUi_InOut(FeUi_Tw(t, 2.55f, .42f));
        }
        RibbonPiece(&r, from, to, -out, out, lo, hi, FeUi_A(deep, .85f), FeUi_A(deep, .85f));
        for (int s = -1; s <= 1; s += 2)
            RibbonPiece(&r, from, to, s < 0 ? -out + 6 : out - 12, s < 0 ? -out + 12 : out - 6, lo, hi, c2, FE_WHITE);
        RibbonPiece(&r, from, mid, -r.half, r.half, lo, hi, FeUi_Mix(c1, deep, .45f), c1);
        RibbonPiece(&r, mid, to, -r.half, r.half, lo, hi, c1, FeUi_Mix(c1, c2, .75f));
        {
            /* Arrows run along it, faint, the way it goes. */
            float step = gFeUi.land ? 250 : 190, run = still ? 0 : fmodf(t * 420, step);

            for (float u = from - run; u < to; u += step)
                RibbonPiece(&r, u, u + step * .62f, -r.half, r.half, lo, hi, FeUi_A(c2, .34f), FeUi_A(c2, 0));
        }
        if (!still)
        {
            /* One gleam, once the letters are there. */
            float g = FeUi_Lerp(to + 200, from - 200, FeUi_InOut(FeUi_Tw(t, 1.2f, .6f)));

            RibbonPiece(&r, g - 60, g, -r.half, r.half, lo, hi, FeUi_A(FE_WHITE, 0), FeUi_A(FE_WHITE, .5f));
            RibbonPiece(&r, g, g + 160, -r.half, r.half, lo, hi, FeUi_A(FE_WHITE, .5f), FeUi_A(FE_WHITE, 0));
        }
        FeUi_Flush(skew, still ? calm : 1);
    }
    for (int i = 0; i < n; i++)
        total += widths[i] = FeUi_TextWidth(letters[i], size, FE_FONT_BLACK) + size * .02f;
    if (total > W * .92f)
    {
        /* (A language's longer words, smaller.) */
        for (int i = 0; i < n; i++)
            widths[i] *= W * .92f / total;
        size *= W * .92f / total, total = W * .92f;
    }
    {
        /* The letters arrive leaning and leave the other way. */
        float x = cx - total / 2;

        for (int i = 0; i < n; i++)
        {
            float kin = FeUi_Tw(t, .62f + i * .035f, .52f), kout = FeUi_Tw(t, 2.3f + i * .022f, .38f);
            float dx = (1 - FeUi_OutBack(kin, 1.4f)) * 500 - FeUi_InOut(kout) * 500;
            float lean = (1 - kin) * -.55f + FeUi_InOut(kout) * .55f;
            float a = FeUi_Clamp01(kin * 3) * (1 - kout);

            if (still)
                dx = 0, lean = 0, a = FeUi_Clamp01((t - .3f) / .3f) * FeUi_Clamp01((SAVED_LENGTH - .3f - t) / .3f);
            if (a > 0)
            {
                FeMat m = FeUi_Mul(skew, FeUi_Mul(FeUi_T(x + widths[i] / 2 + dx, cy), (FeMat){{1, 0, lean, 1, 0, 0}}));
                FeUi_Title(letters[i], m, 0, 0, size, .5f, a);
            }
            x += widths[i];
        }
    }
}

/* ---------- the end of ball bonus ---------- */

/* The line's icon, in a 64 x 64 box centred on (x, y). */
static void LineIcon(int kind, float x, float y, float alpha)
{
    FeUi_Box(FeUi_T(x, y), 64, 64, 20, FE_HEX(0xffffff, .1f), FE_HEX(0xffffff, .1f), FE_HEX(0, 0), 0, alpha);
    switch (kind)
    {
    case 0:
        FeUi_Pokeball(FeUi_T(x, y), 21, alpha);
        break;
    case 1:
        FeUi_V(x, y - 18, FE_HEX(0x2fd36b, 1)), FeUi_V(x + 18, y + 14, FE_HEX(0x2fd36b, 1)),
            FeUi_V(x - 18, y + 14, FE_HEX(0x2fd36b, 1));
        FeUi_Flush(FE_ID, alpha);
        break;
    case 2:
        FeUi_Line(x - 16, y, x + 12, y, 7, FE_HEX(0x7fb6ef, 1));
        FeUi_Line(x + 2, y - 12, x + 16, y, 7, FE_HEX(0x7fb6ef, 1));
        FeUi_Line(x + 2, y + 12, x + 16, y, 7, FE_HEX(0x7fb6ef, 1));
        FeUi_Flush(FE_ID, alpha);
        break;
    case 3:
        FeUi_Text("7", FE_ID, x, y, 38, FE_FONT_BLACK, FE_RED, .5f, alpha);
        break;
    default:
        Bolt(x, y, 40, FE_YELLOW);
        FeUi_Flush(FE_ID, alpha);
        break;
    }
}

static void Bonus(float t, const FeBoardState *st)
{
    static const int kLines[] = {TX_BONUS_CAUGHT, TX_BONUS_EVOLUTIONS, TX_BONUS_AREAS, TX_BONUS_SLOTS, TX_BONUS_PIKA_SAVER};
    float W = gFeUi.w, H = gFeUi.h, land = gFeUi.land;
    float pw = land ? 1060 : 980, rows = 5, ph = 150 + rows * 76 + 210;
    /* (A 4:3 picture: between the score's chip and the hints, which the
     * card's end would be under there.) */
    float cx = W / 2, cy = land ? H * (W < 1560 ? .555f : .6f) : H * .5f;
    int phase = st->step, sinceRow = 212 - st->timer;
    float close = S.closeT > 0 ? FeUi_InOut(FeUi_Clamp01((S.clock - S.closeT) / .35f)) : 0;
    float enter = Still() ? 1 : FeUi_OutBack(FeUi_Tw(t, 0, .6f), 1.2f);
    float py = cy + (1 - enter) * H * .8f + close * H, top = py - ph / 2, a = FeUi_Clamp01(t / .25f);
    char buf[160], num[40];

    if (st->bonus.closing && S.closeT == 0)
        S.closeT = S.clock;
    if (phase < 6 && st->bonus.multiplier > 0)
        S.multiplier = st->bonus.multiplier;
    if (phase != S.lastPhase && phase >= 0 && phase < 8)
    {
        S.phaseT[phase] = S.clock;
        S.lastPhase = phase;
    }
    Dim(a * .8f * (1 - close));
    {
        /* The score, at the top, as the total goes in. */
        float sy = TopY(), bump = st->bonus.complete && !Still() ? sinf(S.clock * 14) * .03f : 0;
        FeMat m = FeUi_Mul(FeUi_T(cx, sy), FeUi_TRS(0, 0, 0, 1 + bump, 1 + bump));

        FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 8)), 640, 100, 50, 24, FE_HEX(0x000000, .4f * a));
        FeUi_Box(m, 640, 100, 50, FE_NAVY, FE_NAVY, FE_WHITE, 5, a * (1 - close));
        FeText_Number(num, sizeof(num), st->bonus.score);
        FeUi_TextFit(FeText(TX_BONUS_SCORE), m, -280, 0, 24, FE_FONT_BLACK, FE_HEX(0x9fb0d8, 1), 0, a * (1 - close),
                     540 - FeUi_TextWidth(num, 50, FE_FONT_BLACK));
        FeUi_Text(num, m, 280, 0, 50, FE_FONT_BLACK, FE_WHITE, 1, a * (1 - close));
    }
    FeUi_Shadow(FeUi_T(cx, py + 20), pw, ph, 50, 50, FE_HEX(0x000000, .5f * a));
    FeUi_Panel(FeUi_T(cx, py), pw, ph, a);
    {
        float x0 = cx - pw / 2 + 54, x1 = cx + pw / 2 - 54, y = top + 70;

        FeUi_TextFit(FeText(TX_BONUS_TITLE), FE_ID, x0, y, 48, FE_FONT_BLACK, FE_WHITE, 0, a, (x1 - x0) * .56f);
        if (st->bonus.ball > 0)
            FeTextf(TX_BONUS_BALLS_LEFT, buf, sizeof(buf), st->bonus.ball);
        else
            snprintf(buf, sizeof(buf), "%s", FeText(TX_BONUS_LAST_BALL));
        FeUi_TextFit(buf, FE_ID, x1, y, 30, FE_FONT_BOLD, FE_HEX(0x9fb0d8, 1), 1, a, (x1 - x0) * .4f);
        y += 90;
        for (int i = 0; i < 5; i++, y += 76)
        {
            /* A line shows from its phase; its points count up as the game
             * tallies them. */
            float k = phase > i ? 1 : phase == i ? FeUi_Clamp01((sinceRow - 90) / 50.0f) : 0;
            float in = phase >= i ? (Still() ? 1 : FeUi_OutCubic(FeUi_Clamp01((S.clock - S.phaseT[i]) / .45f))) : 0;
            uint64_t v = (uint64_t)st->bonus.count[i] * st->bonus.value[i];

            if (phase > i && S.phaseT[i] == 0)
                in = 1;
            if (in <= 0)
                continue;
            {
                float ox = (1 - in) * -40, la = a * in;
                LineIcon(st->bonus.kind[i], x0 + 32 + ox, y, la);
                FeUi_TextFit(FeText(kLines[i]), FE_ID, x0 + 84 + ox, y, 34, FE_FONT_BOLD, FE_WHITE, 0, la,
                             x1 - x0 - 84 - 330 - 90);
                snprintf(buf, sizeof(buf), "%d", st->bonus.count[i]);
                FeUi_Text(buf, FE_ID, x1 - 330 + ox, y, 36, FE_FONT_BLACK, FE_YELLOW, 1, la);
                FeUi_Text("×", FE_ID, x1 - 290 + ox, y, 28, FE_FONT_BOLD, FE_HEX(0x7d8bb3, 1), .5f, la);
                FeText_Number(num, sizeof(num), (uint64_t)(v * k));
                FeUi_Text(num, FE_ID, x1 + ox, y, 36, FE_FONT_BLACK, FE_WHITE, 1, la);
            }
        }
        {
            /* Subtotal, the multiplier, the total. */
            float sk = phase >= 5 ? (Still() ? 1 : FeUi_OutCubic(FeUi_Clamp01((S.clock - S.phaseT[5]) / .5f))) : 0;
            float tk = phase >= 6 ? (Still() ? 1 : FeUi_OutBack(FeUi_Clamp01((S.clock - S.phaseT[6]) / .5f), 1.5f)) : 0;

            if (phase >= 5 && S.phaseT[5] == 0)
                sk = 1;
            if (phase >= 6 && S.phaseT[6] == 0)
                tk = 1;
            FeUi_Rect(x0, y - 20, (x1 - x0) * sk, 4, FE_HEX(0xffffff, .2f));
            FeUi_Flush(FE_ID, a);
            y += 34;
            FeText_Number(num, sizeof(num), (uint64_t)(st->bonus.subtotal * FeUi_Clamp01(sk * 1.4f)));
            FeUi_TextFit(FeText(TX_BONUS_SUBTOTAL), FE_ID, x0, y, 38, FE_FONT_BOLD, FE_WHITE, 0, a * sk,
                         x1 - x0 - 150 - FeUi_TextWidth(num, 38, FE_FONT_BLACK) - 40);
            FeUi_Text(num, FE_ID, x1 - 150, y, 38, FE_FONT_BLACK, FE_WHITE, 1, a * sk);
            if (tk > 0)
            {
                float s = .6f + .4f * tk;
                snprintf(buf, sizeof(buf), "×%d", S.multiplier > 0 ? S.multiplier : 1);
                FeUi_Text(buf, FeUi_Mul(FeUi_T(x1 - 50, y), FeUi_TRS(0, 0, (1 - tk) * 3, s, s)), 0, 0, 46, FE_FONT_BLACK, FE_YELLOW, .5f, a);
                if (S.clock - S.phaseT[6] < 1 / 60.0f)
                    Burst(x1 - 50, y, 20, FE_YELLOW, 160);
            }
            y += 96;
            if (tk > 0)
            {
                FeMat m = FeUi_T(cx, y);
                FeUi_Box(m, x1 - x0, 104, 34, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 5, a * FeUi_Clamp01(tk * 2));
                FeText_Number(num, sizeof(num), st->bonus.total);
                FeUi_TextFit(FeText(TX_BONUS_TOTAL), m, -(x1 - x0) / 2 + 34, 0, 42, FE_FONT_BLACK, FE_WHITE, 0,
                             a * FeUi_Clamp01(tk * 2), x1 - x0 - 68 - FeUi_TextWidth(num, 58, FE_FONT_BLACK) - 30);
                FeUi_Text(num, m, (x1 - x0) / 2 - 34, 0, 58, FE_FONT_BLACK, FE_YELLOW, 1, a * FeUi_Clamp01(tk * 2));
            }
        }
    }
    {
        static const int kButtons[] = {FE_BTN_A};
        const char *words[] = {st->bonus.complete ? FeText(TX_BONUS_SKIP) : FeText(TX_BONUS_SPEED_UP)};

        FeUi_Prompts(kButtons, words, 1, a * (1 - close) * FeUi_Tw(t, .5f, .3f));
    }
    DrawBursts();
}

/* ---------- game over ---------- */

static void GameOver(float t, const FeBoardState *st)
{
    static const char kWord[] = "GAME OVER";
    float W = gFeUi.w, H = gFeUi.h, land = gFeUi.land;
    float size = land ? 160 : 132, x, total = 0, widths[9];
    float more = FeAddon_OverRoom();
    float cw = land ? 1080 : 960, chh = (st->over.rank >= 0 ? 440 : 360) + more, cy = land ? 350 + chh / 2 : H * .5f;
    float card = Still() ? FeUi_Clamp01((t - .6f) / .3f) : FeUi_OutBack(FeUi_Tw(t, .6f, .7f), 1.3f);
    float a = FeUi_Clamp01(t / .3f);
    char num[40], buf[160];

    Dim(a * .85f);
    for (int i = 0; i < 9; i++)
    {
        char c[2] = {kWord[i], 0};
        total += widths[i] = kWord[i] == ' ' ? size * .4f : FeUi_TextWidth(c, size, FE_FONT_BLACK) + size * .04f;
    }
    x = W / 2 - total / 2;
    for (int i = 0; i < 9; i++)
    {
        /* The letters drop in, then wave (as the original's). */
        char c[2] = {kWord[i], 0};
        float k = FeUi_Tw(t, i * .07f, .9f), drop = Still() ? 0 : (1 - FeUi_OutBack(k, 1.7f)) * -500;
        float wave = Still() ? 0 : sinf((t - .9f - i * .11f) * 2 * FE_PI / 2.4f) * 14 * FeUi_Clamp01(t - .9f);
        float y = (land ? 228 : H * .5f - chh / 2 - 160) + drop + wave;

        if (kWord[i] != ' ')
            FeUi_Title(c, FE_ID, x + widths[i] / 2, y, size, .5f, FeUi_Clamp01(k * 4));
        x += widths[i];
    }
    if (card > 0)
    {
        FeMat m = FeUi_Mul(FeUi_T(W / 2, cy + (1 - card) * 200), FeUi_TRS(0, 0, 0, .9f + .1f * card, .9f + .1f * card));
        float ca = FeUi_Clamp01(card * 2), count = FeUi_OutCubic(FeUi_Tw(t, .9f, 1.5f));

        FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 20)), cw, chh, 50, 50, FE_HEX(0x000000, .5f * ca));
        FeUi_Panel(m, cw, chh, ca);
        FeUi_TextFit(FeText(TX_OVER_FINAL_SCORE), m, 0, -chh / 2 + 70, 34, FE_FONT_BOLD, FE_HEX(0x9fb0d8, 1), .5f, ca,
                     cw - 80);
        /* (A float has 24 bits: the score itself when the count is over.) */
        FeText_Number(num, sizeof(num), Still() || count >= 1 ? st->over.score : (uint64_t)(st->over.score * (double)count));
        FeUi_Text(num, m, 0, -chh / 2 + 160, 100, FE_FONT_BLACK, FE_WHITE, .5f, ca);
        {
            /* Caught this game. */
            float k = Still() ? 1 : FeUi_OutBack(FeUi_Tw(t, 1.7f, .5f), 1.6f);
            FeMat sm = FeUi_Mul(m, FeUi_Mul(FeUi_T(0, -chh / 2 + 270), FeUi_TRS(0, 0, 0, k, k)));

            FeUi_Box(sm, 360, 92, 26, FE_HEX(0xffffff, .08f), FE_HEX(0xffffff, .08f), FE_HEX(0, 0), 0, ca * FeUi_Clamp01(k));
            FeUi_Pokeball(FeUi_Mul(sm, FeUi_T(-130, 0)), 24, ca * FeUi_Clamp01(k));
            FeTextf(TX_OVER_CAUGHT, buf, sizeof(buf), st->over.caught);
            FeUi_TextFit(buf, sm, -94, 0, 36, FE_FONT_BLACK, FE_WHITE, 0, ca * FeUi_Clamp01(k), 360 - 86 - 24);
        }
        if (st->over.rank >= 0)
        {
            /* A new high score: the ribbon. */
            float k = Still() ? 1 : FeUi_OutBack(FeUi_Tw(t, 2.4f, .5f), 1.8f);
            FeMat rm = FeUi_Mul(m, FeUi_Mul(FeUi_T(0, chh / 2 - more - 70), FeUi_TRS(0, 0, -.03f, k, k)));
            float sheen = fmodf(t - 3.2f, 2.2f) / .8f;

            FeTextf(TX_OVER_HIGH_SCORE, buf, sizeof(buf), st->over.rank + 1,
                    FeText(st->over.gb == 2 ? TX_GAMEBOY_BLUE : st->over.gb ? TX_GAMEBOY_RED : st->field ? TX_TABLE_SAPPHIRE : TX_TABLE_RUBY));
            FeUi_Box(rm, cw - 120, 80, 18, FE_YELLOW, FE_HEX(0xf2a900, 1), FE_WHITE, 5, ca * FeUi_Clamp01(k));
            if (!Still() && t > 3.2f && sheen < 1)
            {
                float sx = FeUi_Lerp(-(cw - 120) / 2, (cw - 120) / 2, sheen);
                FeUi_Quad4(sx - 40, -40, sx, -40, sx - 30, 40, sx - 70, 40, FE_HEX(0xffffff, .6f), FE_HEX(0xffffff, .6f),
                           FE_HEX(0xffffff, .6f), FE_HEX(0xffffff, .6f));
                FeUi_Flush(rm, ca);
            }
            FeUi_TextFit(buf, rm, 0, 0, 34, FE_FONT_BLACK, FE_NAVY, .5f, ca * FeUi_Clamp01(k), cw - 160);
            if (t > 2.4f && t < 2.4f + 1 / 60.0f)
                Burst(W / 2, cy + chh / 2 - more - 70, 30, FE_YELLOW, 320);
        }
    }
    {
        static const int kButtons[] = {FE_BTN_A};
        const char *words[] = {FeText(TX_HINT_CONTINUE)};

        if (!FeAddon_OverPrompts(a * FeUi_Tw(t, 1.6f, .3f)))
            FeUi_Prompts(kButtons, words, 1, a * FeUi_Tw(t, 1.6f, .3f));
    }
    DrawBursts();
    /* (Over the confetti: it has small words to read.) */
    if (more > 0 && card > 0)
        FeAddon_OverDraw(W / 2, cy + (1 - card) * 200 + chh / 2 - more / 2 - 17, cw - 72, FeUi_Clamp01(card * 2));
}

/* ---------- the frame ---------- */

/* How long a screen goes on after the game has moved on (its outro). */
/* ---------- a mode starts: the banner ---------- */

static void BannerColours(int kind, FeCol *c1, FeCol *c2)
{
    switch (kind)
    {
    case FE_BANNER_CATCH:
        *c1 = FE_HEX(0xe3203a, 1), *c2 = FE_HEX(0xff9a1f, 1);
        break;
    case FE_BANNER_EVOLUTION:
        *c1 = FE_HEX(0x12924a, 1), *c2 = FE_HEX(0x7ad63a, 1);
        break;
    case FE_BANNER_TRAVEL:
        *c1 = FE_HEX(0x1f6fd6, 1), *c2 = FE_HEX(0x3fc6f0, 1);
        break;
    case FE_BANNER_JIRACHI:
        *c1 = FE_HEX(0x23307a, 1), *c2 = FE_HEX(0xe8b923, 1);
        break;
    case FE_BANNER_LOTAD:
        *c1 = FE_HEX(0x1d8f5a, 1), *c2 = FE_HEX(0x2f7fe0, 1);
        break;
    case FE_BANNER_SHROOMISH:
        *c1 = FE_HEX(0x5d8a2c, 1), *c2 = FE_HEX(0xc9a15a, 1);
        break;
    default: /* Chinchou */
        *c1 = FE_HEX(0x2557c9, 1), *c2 = FE_HEX(0xf0c419, 1);
        break;
    }
}

static const char *BannerTitle(int kind)
{
    switch (kind)
    {
    case FE_BANNER_CATCH:
        return FeText(TX_BANNER_CATCH);
    case FE_BANNER_EVOLUTION:
        return FeText(TX_BANNER_EVOLUTION);
    case FE_BANNER_TRAVEL:
        return FeText(TX_BANNER_TRAVEL);
    case FE_BANNER_JIRACHI:
        return FeText(TX_BANNER_JIRACHI);
    default:
        return FeText(TX_BANNER_TRIPLE);
    }
}

static void BannerText(const FeBoardState *st, char *out, int size)
{
    switch (st->banner.kind)
    {
    case FE_BANNER_CATCH:
        snprintf(out, size, "%s", FeText(TX_BANNER_CATCH_HELP));
        break;
    case FE_BANNER_EVOLUTION:
        snprintf(out, size, "%s", FeText(TX_BANNER_EVOLUTION_HELP));
        break;
    case FE_BANNER_TRAVEL:
        snprintf(out, size, "%s", FeText(st->banner.side == 1   ? TX_BANNER_TRAVEL_HELP_LEFT
                                         : st->banner.side == 2 ? TX_BANNER_TRAVEL_HELP_RIGHT : TX_BANNER_TRAVEL_HELP));
        break;
    case FE_BANNER_JIRACHI:
        snprintf(out, size, "%s", FeText(TX_BANNER_JIRACHI_HELP));
        break;
    default:
        FeTextf(TX_BANNER_TRIPLE_HELP, out, size, st->banner.species >= 0 ? FeDex_Name(st->banner.species) : "");
        break;
    }
}

#define BANNER_OUT .5f

static void Banner(float t, const FeBoardState *st, bool gone)
{
    float W = gFeUi.w, H = gFeUi.h, land = gFeUi.land, cy = land ? H * .46f : H * .42f;
    float h = land ? 250 : 210, size = land ? 128 : 84, out = gone ? FeUi_Tw(S.clock, S.goneT, BANNER_OUT) : 0;
    float in = Still() ? 1 : FeUi_OutCubic(FeUi_Tw(t, 0, .35f));
    float a = (Still() ? FeUi_Clamp01(t / .25f) : 1) * (Still() ? 1 - out : 1);
    char letters[40][5], text[320];
    float widths[40], total = 0;
    int n = Chars(BannerTitle(st->banner.kind), letters, 40);
    FeCol c1, c2;
    FeMat skew = SkewY(W / 2, -5);
    float pw = land ? 300 : 230, px = land ? W * .2f : W * .24f; /* the Pokémon's card */

    BannerColours(st->banner.kind, &c1, &c2);
    /* A light veil, and speed lines along the band. */
    FeUi_Rect(0, 0, W, H, FE_HEX(0x0a1430, .35f));
    FeUi_Flush(FE_ID, a * in * (1 - out));
    if (!Still())
    {
        float drift = fmodf(t * 1400, 90);

        for (int i = 0; i < 14; i++)
        {
            float y = cy - h * .5f + Hash(i) * h, len = 160 + Hash(i + 20) * 260;
            float x = fmodf(Hash(i + 40) * W * 1.4f - t * (900 + Hash(i + 60) * 700) + drift, W * 1.4f);
            x = x < 0 ? x + W * 1.4f : x;
            FeUi_Line(x - W * .2f, y, x - W * .2f + len, y, 3 + Hash(i + 5) * 4, FeUi_A(FE_WHITE, .5f));
        }
        FeUi_Flush(skew, a * in * (1 - out) * .6f);
    }
    {
        /* The band: in from the left, out to the right. */
        float x0 = -W * .05f, x1 = W * 1.05f, w = x1 - x0;
        float left = Still() ? x0 : x0 + w * FeUi_InOut(out), right = Still() ? x1 : x0 + w * in;

        if (right > left)
        {
            FeUi_Quad4(left, cy - h / 2, right, cy - h / 2, right, cy + h / 2, left, cy + h / 2,
                       FeUi_Mix(c1, c2, (left - x0) / w), FeUi_Mix(c1, c2, (right - x0) / w),
                       FeUi_Mix(c1, c2, (right - x0) / w), FeUi_Mix(c1, c2, (left - x0) / w));
            FeUi_Rect(left, cy - h / 2 + 10, right - left, 6, FeUi_A(FE_WHITE, .45f));
            FeUi_Rect(left, cy + h / 2 - 16, right - left, 6, FeUi_A(FE_WHITE, .25f));
            FeUi_Flush(skew, a);
            /* Its white edges. */
            FeUi_Rect(left, cy - h / 2 - 14, right - left, 10, FE_WHITE);
            FeUi_Rect(left, cy + h / 2 + 4, right - left, 10, FE_WHITE);
            FeUi_Flush(skew, a * .9f);
        }
    }
    if (st->banner.kind == FE_BANNER_JIRACHI && !Still())
    {
        for (int i = 0; i < 12; i++)
        {
            float k = fmodf(t * .6f + Hash(i), 1), x = Hash(i + 3) * W, y = cy - h * .8f + Hash(i + 9) * h * 1.6f;
            FeUi_Star(x, y - k * 60, 14 + Hash(i + 2) * 16, t * 2 + i, FeUi_A(FE_YELLOW, 1 - k));
        }
        FeUi_Flush(FE_ID, a * (1 - out));
    }

    /* The Pokémon, in a card that pops up at the band's left. */
    {
        float k = Still() ? 1 : FeUi_OutBack(FeUi_Tw(t, .18f, .45f), 1.7f), ko = Still() ? 0 : FeUi_InOut(out);
        float py = cy - (land ? 6 : 0);
        float bob = Still() ? 0 : sinf(t * 3) * 6;

        if (st->banner.species >= 0 && k > 0)
        {
            if (!Still() && t < .9f)
                Glow(px, py, pw * (.6f + FeUi_OutCubic(FeUi_Tw(t, .2f, .5f)) * .7f),
                     FeUi_A(FE_WHITE, .9f * (1 - FeUi_Tw(t, .35f, .5f))));
            FeUi_Flush(FE_ID, a);
            Framed(FeUi_TRS(px - ko * 300, py + bob, -.1f + ko * -.4f, k * (1 - ko * .3f), k * (1 - ko * .3f)),
                   st->banner.species, 4, pw, a * (1 - ko));
            if (st->banner.whole && gNxSettings.pokemon3d)
                FeCardModel_Whole();
            if (st->banner.kind == FE_BANNER_EVOLUTION && st->banner.evolvesTo >= 0)
            {
                /* What it becomes: a smaller card behind an arrow. */
                float k2 = Still() ? 1 : FeUi_OutBack(FeUi_Tw(t, .45f, .4f), 1.6f);
                float qx = px + pw * .62f, qy = py + pw * .32f;

                Framed(FeUi_TRS(qx - ko * 300, qy + bob, .12f, k2 * .5f, k2 * .5f), st->banner.flag ? st->banner.evolvesTo : -1,
                       st->banner.flag, pw, a * (1 - ko));
            }
        }
    }

    /* The title: letters that slam in, then leave to the right. */
    for (int i = 0; i < n; i++)
        total += widths[i] = FeUi_TextWidth(letters[i], size, FE_FONT_BLACK) + size * .02f;
    {
        /* Narrower if it would not fit beside the card. */
        float room = st->banner.species < 0 ? W * .9f : fminf(W * .66f, W * .98f - (px + pw * .5f + 30));

        if (total > room)
        {
            for (int i = 0; i < n; i++)
                widths[i] *= room / total;
            size *= room / total, total = room;
        }
    }
    {
        float x = (st->banner.species >= 0 && land ? W * .58f : W * .5f) - total / 2;
        float ty = cy - (land ? 26 : 22);

        if (!land && st->banner.species >= 0)
            x = fminf(W * .62f - total / 2, W * .97f - total);
        if (st->banner.species >= 0)
            x = fmaxf(x, px + pw * .5f + 30); /* not over the card */
        for (int i = 0; i < n; i++)
        {
            float kin = Still() ? 1 : FeUi_Tw(t, .25f + i * .03f, .4f);
            float kout = Still() ? 0 : FeUi_Tw(S.clock, gone ? S.goneT + i * .015f : 1e9f, .3f);
            float s2 = Still() ? 1 : 1 + (1 - FeUi_OutBack(kin, 2.2f)) * 1.6f;
            float la = FeUi_Clamp01(kin * 2.5f) * (1 - kout) * a;

            if (la > 0)
            {
                FeMat m = FeUi_Mul(skew, FeUi_Mul(FeUi_T(x + widths[i] / 2 + kout * 600, ty), FeUi_TRS(0, 0, 0, s2, s2)));
                FeUi_Title(letters[i], m, 0, 0, size, .5f, la);
            }
            x += widths[i];
        }
    }
    /* What to do now. */
    BannerText(st, text, sizeof(text));
    {
        float k = Still() ? 1 : FeUi_OutCubic(FeUi_Tw(t, .55f, .35f));
        float x = st->banner.species >= 0 ? (land ? W * .58f : W * .62f) : W * .5f;
        float size = FeUi_FitSize(text, W - 140, land ? 34 : 28, FE_FONT_BOLD);
        float tw = FeUi_TextWidth(text, size, FE_FONT_BOLD) + 60, y = cy + h * .3f + (1 - k) * 14;

        if (!land && tw > W * .7f)
            x = W * .5f;
        x = fminf(x, W - 20 - tw / 2);
        FeUi_Box(FeUi_Mul(skew, FeUi_T(x, y)), tw, land ? 62 : 54, 31, FE_HEX(0x0a1430, .85f), FE_HEX(0x0a1430, .85f),
                 FE_HEX(0, 0), 0, a * k * (1 - out));
        FeUi_Text(text, skew, x, y, size, FE_FONT_BOLD, FE_WHITE, .5f, a * k * (1 - out));
    }
}

/* ---------- the zone change ---------- */

static const char *AreaName(int area)
{
    static const uint16_t kGbAreas[] = {
        TX_GB_AREA_PALLET, TX_GB_AREA_VIRIDIAN_CITY, TX_GB_AREA_VIRIDIAN_FOREST,
        TX_GB_AREA_PEWTER, TX_GB_AREA_MT_MOON, TX_GB_AREA_CERULEAN,
        TX_GB_AREA_VERMILION_SEASIDE, TX_GB_AREA_VERMILION_STREETS, TX_GB_AREA_ROCK_MOUNTAIN,
        TX_GB_AREA_LAVENDER, TX_GB_AREA_CELADON, TX_GB_AREA_CYCLING_ROAD,
        TX_GB_AREA_FUCHSIA, TX_GB_AREA_SAFARI, TX_GB_AREA_SAFFRON,
        TX_GB_AREA_SEAFOAM, TX_GB_AREA_CINNABAR, TX_GB_AREA_INDIGO,
    };

    if (area >= FE_GB_AREAS && area < FE_GB_AREAS + (int)(sizeof(kGbAreas) / sizeof(kGbAreas[0])))
        return FeText(kGbAreas[area - FE_GB_AREAS]);
    switch (area)
    {
    case 0:
    case 1:
        return FeText(TX_AREA_FOREST);
    case 2:
    case 3:
        return FeText(TX_AREA_PLAINS);
    case 4:
    case 5:
        return FeText(TX_AREA_OCEAN);
    case 6:
    case 7:
        return FeText(TX_AREA_CAVE);
    case 8:
        return FeText(TX_AREA_SAFARI);
    case 9:
        return FeText(TX_AREA_VOLCANO);
    case 10:
        return FeText(TX_AREA_LAKE);
    case 11:
        return FeText(TX_AREA_WILDERNESS);
    default:
        return FeText(TX_AREA_RUINS);
    }
}

/* A question's two answers, side by side around x (for the finger, as
 * FeUi_Answers has them): A (chosen), B, and their taps; they come in from delay seconds. */
static void AskButtons(float x, float y, const char *aWord, const char *bWord, float t, float delay, float a)
{
    if (FeUi_ByTouch())
    {
        /* (y: the first one's middle.) */
        float k = Still() ? 1 : FeUi_OutBack(FeUi_Tw(t, delay, .4f), 1.5f);

        FeUi_Answers(aWord, bWord, false, x, y - FeUi_AnswerH() / 2 + (1 - k) * 40, FeUi_AnswerW(),
                     a * FeUi_Clamp01(k * 2));
        return;
    }
    for (int i = 0; i < 2; i++)
    {
        float bw = 300, bh = 96, k4 = Still() ? 1 : FeUi_OutBack(FeUi_Tw(t, delay + i * .07f, .4f), 1.5f);
        float bx = x + (i == 0 ? -1 : 1) * (bw / 2 + 18), by = y + (1 - k4) * 40;
        bool keys = gFeUi.glyphs == FE_GLYPHS_KEYBOARD;

        if (i == 0)
            FeUi_Selected(FeUi_T(bx, by), bw, bh, bh / 2, a * FeUi_Clamp01(k4 * 2));
        else
            FeUi_Pill(FeUi_T(bx, by), bw, bh, a * FeUi_Clamp01(k4 * 2));
        /* (A key is wider than a button: as FeUi_Dialog.) */
        FeUi_Glyph(i == 0 ? FE_BTN_A : FE_BTN_B, bx - bw / 2 + (keys ? 64 : 50), by, 46, a * FeUi_Clamp01(k4 * 2));
        {
            /* (Between the button's glyph and the edge.) */
            float wx = bx + FeUi_Beside(keys ? 36 : 22);
            float left = FeUi_ByTouch() ? bx - bw / 2 + 24 : bx - bw / 2 + (keys ? 97 : 83);

            FeUi_TextFit(i == 0 ? aWord : bWord, FE_ID, wx, by, 38, FE_FONT_BLACK, i == 0 ? FE_WHITE : FE_NAVY, .5f,
                         a * FeUi_Clamp01(k4 * 2), 2 * fminf(wx - left, bx + bw / 2 - 24 - wx));
        }
        Hit(HIT_KEY, i == 0 ? KEY_A : KEY_B, bx, by, bw, bh * 1.2f);
    }
}

#define BONUSASK_OUT .3f

/* The centre hole asks whether to go to the next bonus stage: its two
 * answers low in the middle, over a light shade, the table seen through (the
 * table's own screen leaves its question out meanwhile). In a classic game
 * the original's question stays (this one or the travel's), and the
 * keyboard's keys or another maker's buttons cover the GBA's letters on it:
 * Nintendo's have those, and the finger has the touch controls' own A and B. */
#define SIGN_X 104       /* the middle of its A and B, in the table's pixels */
#define SIGN_A_Y 307.5f
#define SIGN_B_Y 323.5f
#define SIGN_LETTER 13   /* their circles' size */

static void BonusAsk(float t, const FeBoardState *st, bool gone)
{
    float W = gFeUi.w, H = gFeUi.h, land = gFeUi.land;
    static float leaveT; /* when it was answered (A: the warp goes on, step 1) */
    bool leaving = gone || st->step == 1;
    float out, a, y = land ? H * .8f : H * .76f;

    if (!leaving)
        leaveT = 0;
    else if (leaveT == 0)
        leaveT = gone ? S.goneT : S.clock;
    if (FeUi_ByTouch()) /* (both above the bottom) */
        y = fminf(y, H - 40 - gFeUi.foot - FeUi_AnswersH(2) + FeUi_AnswerH() / 2 - 10);
    out = leaving ? FeUi_Tw(S.clock, leaveT, BONUSASK_OUT) : 0;
    a = FeUi_Clamp01(t / .2f) * (1 - out);
    if (st->classic)
    {
        float size = SIGN_LETTER * NxClassic_PixelSize() / S.unit;

        if ((gFeUi.glyphs != FE_GLYPHS_KEYBOARD && NxPlatform_PadStyle() == NX_PAD_NINTENDO) || FeUi_ByTouch())
            return;
        for (int i = 0; i < 2; i++)
        {
            float x, cy;

            NxClassic_TableToScreen(SIGN_X, i == 0 ? SIGN_A_Y : SIGN_B_Y, &x, &cy);
            FeUi_Glyph(i == 0 ? FE_BTN_A : FE_BTN_B, x / S.unit, cy / S.unit, size, a);
        }
        return;
    }

    Dim(a * .3f);
    FeUi_BadgeFit(FeText(TX_STAGE_TITLE), W / 2, y - 120 + (Still() ? 0 : (1 - FeUi_OutCubic(FeUi_Tw(t, 0, .35f))) * 30),
                  a, W - 120);
    if (a > 0)
        AskButtons(W / 2, y + 10 + out * 30, FeText(TX_STAGE_PLAY), FeText(TX_HINT_CANCEL), t, .1f, a);
}

#define TRAVEL_OUT .6f

static void Travel(float t, const FeBoardState *st, bool gone)
{
    float W = gFeUi.w, H = gFeUi.h, land = gFeUi.land;
    float out = gone ? FeUi_Tw(S.clock, S.goneT, TRAVEL_OUT) : 0;
    float a = FeUi_Clamp01(t / .25f) * (1 - out);

    if (st->travel.asking)
    {
        /* The question alone, in the middle: the table shows the place. */
        float tx = W / 2, ty = land ? H * .42f : H * .44f;
        float room = W - 120;
        float k2 = Still() ? 1 : FeUi_OutCubic(FeUi_Tw(t, .1f, .4f));
        float k3 = Still() ? 1 : FeUi_OutCubic(FeUi_Tw(t, .2f, .4f));
        char buf[160], *big;

        Dim(a * .85f);
        if (FeUi_ByTouch())
        {
            /* (On a dialog's panel, as the other questions: it is read over any table.) */
            float top = ty - 140, bottom = ty + 220 - FeUi_AnswerH() / 2 + FeUi_AnswersH(2) + 46, w = land ? 980 : 900;

            FeUi_Panel(FeUi_T(tx, (top + bottom) / 2), w, bottom - top, a);
            room = w - 80;
        }
        FeUi_Badge(FeText(TX_TRAVEL_TITLE), W / 2, TopY() + 20, a * FeUi_Tw(t, .05f, .25f));
        /* A small line, and a big one under it, then where from. */
        FeTextf(TX_TRAVEL_QUESTION, buf, sizeof(buf), AreaName(st->travel.to));
        if ((big = strchr(buf, '\n')) != NULL)
        {
            *big++ = 0;
            FeUi_TextFit(buf, FE_ID, tx, ty - 70 + (1 - k2) * 20, 42, FE_FONT_BOLD, FE_HEX(0xc9d6f2, 1), .5f, a * k2,
                         room);
        }
        big = big != NULL ? big : buf;
        FeUi_Title(big, FE_ID, tx, ty + 20 + (1 - k2) * 20, FeUi_FitSize(big, room, 104, FE_FONT_BLACK), .5f, a * k2);
        FeTextf(TX_TRAVEL_FROM, buf, sizeof(buf), AreaName(st->travel.from));
        FeUi_TextFit(buf, FE_ID, tx, ty + 110, 34, FE_FONT_BOLD, FE_HEX(0x9fb4e6, 1), .5f, a * k3, room);
        /* A goes, B stays. */
        AskButtons(tx, ty + 220, FeText(TX_TRAVEL_GO), FeText(TX_TRAVEL_STAY), t, .3f, a);
        return;
    }

    /* On the way: nothing over the table until it arrives, then the new
     * area's name is stamped over it. */
    {
        static float sArrivedT;
        float arrive, ny = H * .3f;

        if (!st->travel.arrived)
        {
            sArrivedT = 0;
            return;
        }
        if (sArrivedT <= 0)
            sArrivedT = S.clock;
        arrive = Still() ? 1 : FeUi_Tw(S.clock, sArrivedT, .5f);
        if (!Still() && S.clock - sArrivedT < 1 / 50.0f)
            Burst(W / 2, ny, 30, FE_YELLOW, 380);
        {
            float e = Still() ? 1 : FeUi_OutBack(arrive, 2), room = W - 80;
            FeMat m = FeUi_Mul(FeUi_T(W / 2, ny), FeUi_TRS(0, 0, -.04f, 1.6f - .6f * e, 1.6f - .6f * e));

            FeUi_TextFit(FeText(TX_TRAVEL_NEW_AREA), m, 0, -70, 36, FE_FONT_BLACK, FE_YELLOW, .5f,
                         a * FeUi_Clamp01(arrive * 3), room);
            FeUi_Title(AreaName(st->travel.to), m, 0, 10,
                       FeUi_FitSize(AreaName(st->travel.to), room, land ? 130 : 100, FE_FONT_BLACK), .5f,
                       a * FeUi_Clamp01(arrive * 3));
        }
        DrawBursts();
    }
}

/* ---------- a bonus board ends ---------- */

/* Light rays turning behind (x, y). */
static void Rays(float x, float y, float r, float t, FeCol c, float alpha)
{
    const int n = 14;
    float turn = Still() ? 0 : t * .35f;

    for (int i = 0; i < n; i++)
    {
        float a0 = turn + i * 2 * FE_PI / n, a1 = a0 + FE_PI / n * .55f;
        FeUi_V(x, y, c), FeUi_V(x + cosf(a0) * r, y + sinf(a0) * r, FeUi_A(c, 0)),
            FeUi_V(x + cosf(a1) * r, y + sinf(a1) * r, FeUi_A(c, 0));
    }
    FeUi_Flush(FE_ID, alpha);
}

/* The score chip at the top, as the points go in. */
static void ScoreChip(uint64_t score, float alpha)
{
    float W = gFeUi.w, sy = TopY();
    char num[40];
    FeMat m = FeUi_T(W / 2, sy);

    FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 8)), 640, 100, 50, 24, FE_HEX(0x000000, .4f * alpha));
    FeUi_Box(m, 640, 100, 50, FE_NAVY, FE_NAVY, FE_WHITE, 5, alpha);
    FeText_Number(num, sizeof(num), score);
    FeUi_TextFit(FeText(TX_BONUS_SCORE), m, -280, 0, 24, FE_FONT_BLACK, FE_HEX(0x9fb0d8, 1), 0, alpha,
                 540 - FeUi_TextWidth(num, 50, FE_FONT_BLACK));
    FeUi_Text(num, m, 280, 0, 50, FE_FONT_BLACK, FE_WHITE, 1, alpha);
}

/* The points won and the ball's multiplier, in a pill centred on (x, y). */
static void PointsPill(float x, float y, uint64_t points, int multiplier, float k, float alpha)
{
    char num[40], buf[48], mult[16];
    float size = gFeUi.land ? 64 : 54, w;

    FeText_Number(num, sizeof(num), points);
    snprintf(buf, sizeof(buf), "+%s", num);
    snprintf(mult, sizeof(mult), "×%d", multiplier > 0 ? multiplier : 1);
    w = FeUi_TextWidth(buf, size, FE_FONT_BLACK) + FeUi_TextWidth(mult, size * .7f, FE_FONT_BLACK) + 120;
    {
        float s = Still() ? 1 : .6f + .4f * FeUi_OutBack(k, 1.8f);
        FeMat m = FeUi_Mul(FeUi_T(x, y), FeUi_TRS(0, 0, 0, s, s));

        FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 10)), w, size * 1.7f, size * .85f, 30, FE_HEX(0x000000, .45f * alpha));
        FeUi_Box(m, w, size * 1.7f, size * .85f, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 5, alpha * FeUi_Clamp01(k * 3));
        FeUi_Text(buf, m, -w / 2 + 44, 0, size, FE_FONT_BLACK, FE_YELLOW, 0, alpha * FeUi_Clamp01(k * 3));
        FeUi_Text(mult, m, w / 2 - 44, 0, size * .7f, FE_FONT_BLACK, FE_WHITE, 1, alpha * FeUi_Clamp01(k * 3));
    }
}

static void Cleared(float t, const FeBoardState *st)
{
    float W = gFeUi.w, H = gFeUi.h, land = gFeUi.land;
    float close = S.closeT > 0 ? FeUi_InOut(FeUi_Clamp01((S.clock - S.closeT) / .45f)) : 0;
    float a = FeUi_Clamp01(t / .25f) * (1 - close);
    bool caught = st->end.kind == FE_END_CAUGHT;
    float cx = W / 2, py = land ? H * .4f : H * .38f, pw = land ? 330 : 380;
    FeCol gold = FE_HEX(0xffd84a, 1);
    char buf[160];

    if (st->end.closing && S.closeT == 0)
        S.closeT = S.clock;
    Dim(a * .75f);
    Rays(cx, py, land ? 700 : 620, t, FeUi_A(caught ? FE_HEX(0x7fe3ff, 1) : gold, .55f), a * FeUi_Tw(t, .1f, .5f));
    /* The board's Pokémon, popping up. */
    {
        float k = Still() ? 1 : FeUi_OutBack(FeUi_Tw(t, .05f, .5f), 1.6f), bob = Still() ? 0 : sinf(t * 2.2f) * 8;

        if (!Still() && t < .8f)
            Glow(cx, py, pw * (.5f + FeUi_OutCubic(FeUi_Tw(t, .05f, .5f)) * .9f),
                 FeUi_A(FE_WHITE, .9f * (1 - FeUi_Tw(t, .3f, .5f))));
        FeUi_Flush(FE_ID, a);
        Framed(FeUi_TRS(cx, py + bob + close * 200, Still() ? 0 : sinf(t * 1.3f) * .04f, k, k), st->end.species, 4, pw, a);
        if (!Still() && t - (1 / 60.0f) < .3f && t >= .3f)
            Burst(cx, py, 28, caught ? FE_HEX(0x7fe3ff, 1) : gold, pw);
    }
    /* "Bonus stage" and the word, slammed in. */
    {
        float k = Still() ? 1 : FeUi_Tw(t, .35f, .45f), s = Still() ? 1 : 1 + (1 - FeUi_OutBack(k, 2.2f)) * 1.4f;
        float ty = py + pw * .62f + (land ? 70 : 90);
        FeMat m = FeUi_Mul(FeUi_T(cx, ty), FeUi_TRS(0, 0, -.03f, s, s));

        const char *title = caught ? FeText(TX_CAUGHT_TITLE) : FeText(TX_STAGE_CLEARED);

        FeUi_TextFit(FeText(TX_STAGE_TITLE), FE_ID, cx, ty - (land ? 92 : 84), 34, FE_FONT_BLACK,
                     FE_HEX(0xc9d6f2, 1), .5f, a * FeUi_Tw(t, .3f, .3f), W - 80);
        FeUi_Title(title, m, 0, 0, FeUi_FitSize(title, fminf(W - 100, 1200), land ? 130 : 112, FE_FONT_BLACK), .5f,
                   a * FeUi_Clamp01(k * 2.5f));
        if (caught)
            FeTextf(TX_STAGE_YOURS, buf, sizeof(buf), FeDex_Name(st->end.species));
        else
            FeTextf(TX_STAGE_BEATEN, buf, sizeof(buf), FeDex_Name(st->end.species));
        FeUi_TextFit(buf, FE_ID, cx, ty + (land ? 86 : 78), 36, FE_FONT_BOLD, FE_WHITE, .5f, a * FeUi_Tw(t, .6f, .3f),
                     W - 80);
        /* The points, and the score they go into. */
        PointsPill(cx, ty + 190, st->end.points, st->end.multiplier, Still() ? 1 : FeUi_Tw(t, .8f, .4f), a);
        if (!Still() && t - (1 / 60.0f) < .9f && t >= .9f)
            Burst(cx, ty + 190, 24, FE_YELLOW, 360);
    }
    ScoreChip(st->end.score, a * FeUi_Tw(t, .2f, .3f));
    DrawBursts();
}

/* Spheal's results: those in the net, the balls in the net, the total. */
static void SphealResults(float t, const FeBoardState *st)
{
    float W = gFeUi.w, H = gFeUi.h, land = gFeUi.land;
    float pw = land ? 1000 : 940, ph = 560, cx = W / 2, cy = land ? H * .56f : H * .48f;
    float close = S.closeT > 0 ? FeUi_InOut(FeUi_Clamp01((S.clock - S.closeT) / .4f)) : 0;
    float enter = Still() ? 1 : FeUi_OutBack(FeUi_Tw(t, 0, .6f), 1.2f);
    float py = cy + (1 - enter) * H * .8f + close * H, top = py - ph / 2, a = FeUi_Clamp01(t / .25f) * (1 - close * .6f);
    float x0 = cx - pw / 2 + 54, x1 = cx + pw / 2 - 54, y;
    bool counted = st->end.shown[0] == st->end.count[0] && st->end.shown[1] == st->end.count[1];
    uint64_t total = (uint64_t)st->end.shown[0] * st->end.value[0] + (uint64_t)st->end.shown[1] * st->end.value[1];
    char buf[160], num[40];

    if (st->end.closing && S.closeT == 0)
        S.closeT = S.clock;
    if (counted && S.phaseT[0] == 0)
        S.phaseT[0] = S.clock;
    for (int i = 0; i < 2; i++)
        if (st->end.shown[i] != S.phaseT[2 + i] && !Still())
        {
            /* A count went up: a pop on its number. */
            S.phaseT[2 + i] = (float)st->end.shown[i];
            S.phaseT[4 + i] = S.clock;
        }
    Dim(a * .8f);
    ScoreChip(st->end.score, a * (1 - close));
    FeUi_Shadow(FeUi_T(cx, py + 20), pw, ph, 50, 50, FE_HEX(0x000000, .5f * a));
    FeUi_Panel(FeUi_T(cx, py), pw, ph, a);
    y = top + 74;
    FeUi_TextFit(FeText(TX_STAGE_SPHEAL), FE_ID, x0, y, 48, FE_FONT_BLACK, FE_WHITE, 0, a, x1 - x0 - 200);
    Framed(FeUi_TRS(x1 - 70, top + 10, .12f, .55f, .55f), SPECIES_SPHEAL_FE, 4, 330, a);
    y += 110;
    for (int i = 0; i < 2; i++, y += 100)
    {
        float in = Still() ? 1 : FeUi_OutCubic(FeUi_Tw(t, .3f + i * .15f, .4f)), ox = (1 - in) * -40, la = a * in;
        float pop = Still() || S.phaseT[4 + i] == 0 ? 0 : 1 - FeUi_Clamp01((S.clock - S.phaseT[4 + i]) / .15f);

        FeUi_Box(FeUi_T(x0 + 32 + ox, y), 64, 64, 20, FE_HEX(0xffffff, .1f), FE_HEX(0xffffff, .1f), FE_HEX(0, 0), 0, la);
        if (i == 0)
            Framed(FeUi_TRS(x0 + 32 + ox, y, -.08f, .24f, .24f), SPECIES_SPHEAL_FE, 4, 300, la);
        else
            FeUi_Pokeball(FeUi_T(x0 + 32 + ox, y), 21, la);
        FeUi_TextFit(i == 0 ? FeText(TX_STAGE_SPHEAL_IN) : FeText(TX_STAGE_BALLS_IN),
                     FE_ID, x0 + 84 + ox, y, 34, FE_FONT_BOLD, FE_WHITE, 0, la, x1 - x0 - 84 - 330 - 90);
        snprintf(buf, sizeof(buf), "%d", st->end.shown[i]);
        FeUi_Text(buf, FeUi_Mul(FeUi_T(x1 - 330 + ox, y), FeUi_TRS(0, 0, 0, 1 + pop * .3f, 1 + pop * .3f)), 0, 0, 40,
                  FE_FONT_BLACK, FE_YELLOW, 1, la);
        FeUi_Text("×", FE_ID, x1 - 290 + ox, y, 28, FE_FONT_BOLD, FE_HEX(0x7d8bb3, 1), .5f, la);
        FeText_Number(num, sizeof(num), (uint64_t)st->end.shown[i] * st->end.value[i]);
        FeUi_Text(num, FE_ID, x1 + ox, y, 38, FE_FONT_BLACK, FE_WHITE, 1, la);
    }
    {
        float tk = S.phaseT[0] == 0 ? 0 : Still() ? 1 : FeUi_OutBack(FeUi_Clamp01((S.clock - S.phaseT[0]) / .5f), 1.5f);

        FeUi_Rect(x0, y - 30, x1 - x0, 4, FE_HEX(0xffffff, .2f));
        FeUi_Flush(FE_ID, a);
        y += 60;
        {
            FeMat m = FeUi_T(cx, y);
            float ta = a * (counted ? FeUi_Clamp01(.5f + tk) : .5f);

            FeUi_Box(m, x1 - x0, 110, 36, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 5, ta);
            FeText_Number(num, sizeof(num), total);
            FeUi_TextFit(FeText(TX_BONUS_TOTAL), m, -(x1 - x0) / 2 + 34, 0, 42, FE_FONT_BLACK, FE_WHITE, 0, ta,
                         x1 - x0 - 34 - 150 - FeUi_TextWidth(num, 56, FE_FONT_BLACK) - 30);
            FeUi_Text(num, m, (x1 - x0) / 2 - 150, 0, 56, FE_FONT_BLACK, FE_YELLOW, 1, ta);
            if (tk > 0)
            {
                float s = .6f + .4f * tk;
                snprintf(buf, sizeof(buf), "×%d", st->end.multiplier);
                FeUi_Text(buf, FeUi_Mul(FeUi_T((x1 - x0) / 2 - 64, 0), FeUi_Mul(m, FeUi_TRS(0, 0, (1 - tk) * 3, s, s))), 0, 0,
                          46, FE_FONT_BLACK, FE_WHITE, .5f, ta);
                if (S.clock - S.phaseT[0] < 1 / 60.0f)
                    Burst(cx + (x1 - x0) / 2 - 64, y, 20, FE_YELLOW, 160);
            }
        }
    }
    if (st->timer > 189)
    {
        static const int kButtons[] = {FE_BTN_A};
        const char *words[] = {FeText(TX_HINT_CONTINUE)};

        FeUi_Prompts(kButtons, words, 1, a * (1 - close) * (Still() ? 1 : FeUi_Clamp01((st->timer - 189) / 20.0f)));
    }
    DrawBursts();
}

static void BonusEnd(float t, const FeBoardState *st)
{
    if (st->end.kind == FE_END_SPHEAL)
        SphealResults(t, st);
    else
        Cleared(t, st);
}

/* ---------- the mode's countdown ---------- */

/* Kept up with each frame; screen: what shows over the board. */
static void FollowClock(int screen)
{
    FeBoardClock now;
    bool room = screen == FE_BOARD_NONE || screen == FE_BOARD_BANNER;
    bool on = room && NxFrontend_BoardClock(&now);

    if (on)
    {
        float left = now.seconds + now.tenths * .1f;

        /* More time than before: another mode's, or time won. */
        if (!S.count.on || left > S.count.most)
            S.count.most = left;
        if (S.count.last.seconds != now.seconds)
            S.count.tickT = S.clock;
        S.count.last = now;
    }
    S.count.on = on;
    S.count.k = FeUi_Clamp01(S.count.k + (on ? 1 : -1) / (60 * .35f));
}

/* A pill at the right, under the top counters: the ring
 * empties as the time goes; yellow when it runs low, red and beating in the
 * last seconds. */
static void DrawClock(void)
{
    const FeBoardClock *c = &S.count.last;
    float k = S.count.k, w = 286, h = 104, r = 34, cornerW, cornerH, x, y, left, beat, s;
    FeCol ring = c->level == 2 ? FE_WHITE : c->level == 1 ? FE_YELLOW : FE_HEX(0x58c8ff, 1);
    FeCol top = c->level == 2 ? FE_HEX(0xf0334c, .95f) : FE_HEX(0x22386f, .92f);
    FeCol bottom = c->level == 2 ? FE_HEX(0xa80f28, .95f) : FE_HEX(0x101b40, .92f);
    char text[16];
    FeMat m;

    if (k <= 0)
        return;
    NxTouch_CornerSize(&cornerW, &cornerH);
    beat = Still() ? 0 : 1 - FeUi_Tw(S.clock, S.count.tickT, .3f);
    s = 1 + (c->level == 2 ? .1f : c->level == 1 ? .04f : 0) * beat;
    x = gFeUi.w - 36 - w / 2 + (Still() ? 0 : (1 - FeUi_OutBack(k, 1.3f)) * (w + 60));
    y = fmaxf(118, cornerH * gFeUi.h) + 14 + h / 2;
#ifdef NX_PHONE
    /* On a phone upright the counters are lower (nx_table.c), and right over it. */
    if (!gFeUi.land)
        y = fmaxf(y, fmaxf(gFeUi.h * .05f, NxFold_PictureInsets().top / gFeUi.unit) + gFeUi.w * .06f + 14 + h / 2);
#endif
    m = FeUi_TRS(x, y, 0, s, s);
    FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 8)), w, h, h / 2, 24, FE_HEX(0x000000, .4f * k));
    FeUi_Box(m, w, h, h / 2, top, bottom, c->level == 1 ? FE_YELLOW : FE_WHITE, 5, k);
    /* The stopwatch: its crown, the ring left, and a hand. */
    left = S.count.most > 0 ? FeUi_Clamp01((c->seconds + c->tenths * .1f) / S.count.most) : 0;
    FeUi_Rect(-w / 2 + 56 - 6, -r - 9, 12, 8, FE_WHITE);
    FeUi_Ring(-w / 2 + 56, 2, r - 4, 8, FE_HEX(0xffffff, .22f));
    FeUi_Arc(-w / 2 + 56, 2, r - 4, 8, 0, left * 2 * FE_PI, ring);
    {
        float an = left * 2 * FE_PI;
        FeUi_Line(-w / 2 + 56, 2, -w / 2 + 56 + sinf(an) * (r - 14), 2 - cosf(an) * (r - 14), 5, FE_WHITE);
        FeUi_Disc(-w / 2 + 56, 2, 5, FE_WHITE);
    }
    FeUi_Flush(m, k);
    /* The digits, each in its own place so that they do not dance. */
    snprintf(text, sizeof(text), "%d:%02d", c->seconds / 60, c->seconds % 60);
    {
        float size = 66, dw = FeUi_TextWidth("0", size, FE_FONT_BLACK), cw = dw * .56f, tx = -w / 2 + 110;
        FeCol ink = c->level == 1 ? FE_YELLOW : FE_WHITE;

        for (const char *p = text; *p != 0; p++)
        {
            char one[2] = {*p, 0};
            float cell = *p == ':' ? cw : dw;

            FeUi_Text(one, m, tx + cell / 2, *p == ':' ? -4 : 0, size, FE_FONT_BLACK, ink, .5f, k);
            tx += cell;
        }
    }
}

#define TIMEUP_OUT .4f

/* A stopwatch at (x, y), its hand at the top. */
static void Stopwatch(float x, float y, float r, float t, float alpha)
{
    FeUi_Rect(x - r * .18f, y - r * 1.32f, r * .36f, r * .3f, FE_WHITE);
    FeUi_Disc(x, y, r, FE_WHITE);
    FeUi_Disc(x, y, r * .82f, FE_HEX(0xe3203a, 1));
    for (int i = 0; i < 12; i++)
    {
        float an = i * FE_PI / 6;
        FeUi_Line(x + cosf(an) * r * .62f, y + sinf(an) * r * .62f, x + cosf(an) * r * .74f, y + sinf(an) * r * .74f, 4,
                  FE_WHITE);
    }
    FeUi_Line(x, y, x + sinf(t) * r * .6f, y - cosf(t) * r * .6f, 7, FE_WHITE);
    FeUi_Disc(x, y, r * .1f, FE_WHITE);
    FeUi_Flush(FE_ID, alpha);
}

static void TimeUp(float t, const FeBoardState *st, bool gone)
{
    float W = gFeUi.w, H = gFeUi.h, land = gFeUi.land, cy = H * .45f, h = land ? 220 : 190;
    float out = gone ? FeUi_Tw(S.clock, S.goneT, TIMEUP_OUT) : 0;
    float in = Still() ? 1 : FeUi_OutCubic(FeUi_Tw(t, 0, .3f)), a = FeUi_Clamp01(t / .2f) * (1 - out);
    float shake = Still() || t > .8f ? 0 : sinf(t * 60) * 10 * (1 - t / .8f);
    FeMat skew = SkewY(W / 2, -4);
    const char *word = FeText(TX_BANNER_TIME_UP);
    float r = land ? 72 : 60, gap = 40;
    float size = FeUi_FitSize(word, W * .92f - gap - 2 * r, land ? 150 : 120, FE_FONT_BLACK);
    float tw = FeUi_TextWidth(word, size, FE_FONT_BLACK), x = W / 2 - (tw + gap + 2 * r) / 2;

    (void)st;
    Dim(a * .45f);
    {
        float x0 = -W * .05f, x1 = W * 1.05f, w = x1 - x0;
        float left = Still() ? x0 : x0 + w * FeUi_InOut(out), right = Still() ? x1 : x0 + w * in;

        if (right > left)
        {
            FeUi_Quad4(left, cy - h / 2, right, cy - h / 2, right, cy + h / 2, left, cy + h / 2, FE_HEX(0xb3122b, 1),
                       FE_HEX(0xff6a2f, 1), FE_HEX(0xff6a2f, 1), FE_HEX(0xb3122b, 1));
            FeUi_Flush(skew, a);
            FeUi_Rect(left, cy - h / 2 - 14, right - left, 10, FE_WHITE);
            FeUi_Rect(left, cy + h / 2 + 4, right - left, 10, FE_WHITE);
            FeUi_Flush(skew, a * .9f);
        }
    }
    {
        float k = Still() ? 1 : FeUi_OutBack(FeUi_Tw(t, .1f, .4f), 2), s = Still() ? 1 : 1 + (1 - k) * 1.2f;

        Stopwatch(x + r + shake, cy + 6, r * (Still() ? 1 : FeUi_OutBack(FeUi_Tw(t, .05f, .35f), 2)), Still() ? 0 : t * 8,
                  a);
        FeUi_Title(word, FeUi_Mul(skew, FeUi_Mul(FeUi_T(x + 2 * r + gap + tw / 2 + shake, cy), FeUi_TRS(0, 0, 0, s, s))), 0,
                   0, size, .5f, a * FeUi_Clamp01(k * 2.5f));
    }
}

/* ---------- the pause ---------- */

static const char *PauseWord(int line)
{
    switch (line)
    {
    case 0:
        return FeText(TX_HINT_CONTINUE);
    case 1:
        return FeText(TX_PAUSE_OPTIONS);
    case 2:
        return FeText(TX_PAUSE_SAVE);
    default:
        return FeText(TX_PAUSE_QUIT);
    }
}

static const char *PauseHelp(int line)
{
    switch (line)
    {
    case 0:
        return FeText(TX_PAUSE_CONTINUE_HELP);
    case 1:
        return FeText(TX_PAUSE_OPTIONS_HELP);
    case 2:
        if (FeGameBoy_Active() || S.pause.last.pause.gb)
            return FeText(TX_GAMEBOY_SAVE_HELP);
        return FeAddon_SaveHelp() != NULL ? FeAddon_SaveHelp() : FeText(TX_PAUSE_SAVE_HELP);
    default:
        return FeText(TX_PAUSE_QUIT_HELP);
    }
}

/* The line's icon, centred on (x, y), r its half size. */
static void PauseIcon(int line, float x, float y, float r, FeCol c, float alpha)
{
    switch (line)
    {
    case 0: /* play */
        FeUi_V(x - r * .55f, y - r * .75f, c), FeUi_V(x + r * .8f, y, c), FeUi_V(x - r * .55f, y + r * .75f, c);
        break;
    case 1: /* a cog */
        for (int k = 0; k < 8; k++)
        {
            float a = k * FE_PI / 4;
            FeUi_Line(x + cosf(a) * r * .5f, y + sinf(a) * r * .5f, x + cosf(a) * r * .95f, y + sinf(a) * r * .95f,
                      r * .32f, c);
        }
        FeUi_Ring(x, y, r * .55f, r * .28f, c);
        break;
    case 2: /* into a tray */
        FeUi_Line(x, y - r * .85f, x, y + r * .15f, r * .22f, c);
        FeUi_Line(x - r * .45f, y - r * .25f, x, y + r * .2f, r * .22f, c);
        FeUi_Line(x + r * .45f, y - r * .25f, x, y + r * .2f, r * .22f, c);
        FeUi_Line(x - r * .85f, y + r * .2f, x - r * .85f, y + r * .8f, r * .2f, c);
        FeUi_Line(x - r * .85f, y + r * .8f, x + r * .85f, y + r * .8f, r * .2f, c);
        FeUi_Line(x + r * .85f, y + r * .8f, x + r * .85f, y + r * .2f, r * .2f, c);
        break;
    default: /* out of a door */
        FeUi_Line(x - r * .2f, y - r * .85f, x - r * .85f, y - r * .85f, r * .2f, c);
        FeUi_Line(x - r * .85f, y - r * .85f, x - r * .85f, y + r * .85f, r * .2f, c);
        FeUi_Line(x - r * .85f, y + r * .85f, x - r * .2f, y + r * .85f, r * .2f, c);
        FeUi_Line(x - r * .35f, y, x + r * .9f, y, r * .22f, c);
        FeUi_Line(x + r * .45f, y - r * .45f, x + r * .9f, y, r * .22f, c);
        FeUi_Line(x + r * .45f, y + r * .45f, x + r * .9f, y, r * .22f, c);
        break;
    }
    FeUi_Flush(FE_ID, alpha);
}

static void PauseChoose(int line)
{
    if (S.pause.chosen)
        return;
    S.pause.line = line;
    switch (line)
    {
    case 0:
        S.pause.action = FE_PAUSE_CONTINUE, S.pause.chosen = true;
        break;
    case 1:
        NxSfx_Play(NX_SFX_TAB);
        FeOptions_Open(true);
        break;
    case 2:
        NxSfx_Play(NX_SFX_TOGGLE_ON);
        S.pause.action = FE_PAUSE_SAVE_QUIT, S.pause.chosen = true;
        break;
    default:
        NxSfx_Play(NX_SFX_TAB);
        S.pause.confirm = true, S.pause.confirmT = S.clock;
        break;
    }
}

static void PauseMove(int line)
{
    line = (line + PAUSE_LINES) % PAUSE_LINES;
    if (line == S.pause.line)
        return;
    S.pause.line = line, S.pause.lineT = S.clock;
    NxLog_Write(NX_LOG_INFO, "pause: line %d", line); /* (check_pad.sh counts them) */
    NxSfx_Play(NX_SFX_SLIDER);
}

static void PauseConfirm(bool quit)
{
    if (quit)
    {
        NxSfx_Play(NX_SFX_TOGGLE_OFF);
        S.pause.action = FE_PAUSE_QUIT, S.pause.chosen = true;
    }
    else
        NxSfx_Play(NX_SFX_SLIDER);
    S.pause.confirm = false, S.pause.confirmOutT = S.clock;
}

static void PauseKeys(void)
{
    uint16_t pressed = S.pressed;

    if (FeOptions_IsOpen())
    {
        S.pause.quietUntil = S.clock + .15f;
        return;
    }
    if (S.pause.chosen || S.clock < S.pause.quietUntil || S.clock - S.pause.t0 < .15f)
        return;
    if (S.pause.confirm)
    {
        if (pressed & (KEY_A | KEY_B))
            PauseConfirm((pressed & KEY_A) != 0);
        return;
    }
    if (pressed & KEY_UP)
        PauseMove(S.pause.line - 1);
    else if (pressed & KEY_DOWN)
        PauseMove(S.pause.line + 1);
    else if (pressed & KEY_A)
        PauseChoose(S.pause.line);
    else if (pressed & KEY_B)
        PauseChoose(0);
}

static void Pause(void)
{
    const FeBoardState *st = &S.pause.last;
    float W = gFeUi.w, H = gFeUi.h, land = gFeUi.land;
    float t = S.clock - S.pause.t0;
    float a = S.pause.on ? FeUi_Clamp01(t / .2f) : 1 - FeUi_Clamp01((S.clock - S.pause.outT) / .2f);
    float bw = land ? 680 : 820, bh = land ? 100 : 118, gap = land ? 22 : 28;
    float top = land ? TopY() + 230 : H * .5f - 2 * (bh + gap);
    float cx = W / 2, chosenY = 0;
    char buf[48], num[32];

    /* (A 3:4 picture: the lines under the score's chip, not on it.) */
    if (!land)
        top = fmaxf(top, TopY() + 150 + 35 + 24 + bh / 2);
    if (a <= 0)
        return;
    Dim(st->pause.dimmed ? a * .4f : a);
    FeUi_Badge(FeText(TX_PAUSE_TITLE), cx, land ? TopY() + 30 : TopY() + 40, a * FeUi_Tw(t, .03f, .25f));

    /* The score so far, in a chip under the badge. */
    {
        float k = Still() ? 1 : FeUi_OutCubic(FeUi_Tw(t, .08f, .35f));
        float y = (land ? TopY() + 120 : TopY() + 150) - (1 - k) * 20, w;

        FeText_Number(num, sizeof(num), st->pause.score);
        snprintf(buf, sizeof(buf), "%s", num);
        w = FeUi_TextWidth(buf, 40, FE_FONT_BLACK) + FeUi_TextWidth(FeText(TX_BONUS_SCORE), 22, FE_FONT_BLACK) + 110;
        FeUi_Box(FeUi_T(cx, y), w, 70, 35, FE_HEX(0x14234f, .92f), FE_HEX(0x0a1430, .92f), FE_HEX(0xffffff, .9f), 3,
                 a * k);
        FeUi_Text(FeText(TX_BONUS_SCORE), FE_ID, cx - w / 2 + 34, y + 1, 22, FE_FONT_BLACK, FE_HEX(0x9fb4e6, 1), 0,
                  a * k);
        FeUi_Text(buf, FE_ID, cx + w / 2 - 34, y, 40, FE_FONT_BLACK, FE_YELLOW, 1, a * k);
    }

    for (int i = 0; i < PAUSE_LINES; i++)
    {
        float k = Still() ? FeUi_Tw(t, .05f, .2f) : FeUi_OutBack(FeUi_Tw(t, .08f + i * .05f, .4f), 1.4f);
        float y = top + i * (bh + gap) + (1 - k) * 80, la = a * FeUi_Clamp01(k * 1.5f);
        bool sel = i == S.pause.line;
        float pop = sel && !Still() ? FeUi_OutBack(FeUi_Tw(S.clock, S.pause.lineT, .25f), 2) : 1;
        float sc = sel ? .96f + .04f * pop : .94f;
        FeMat m = FeUi_Mul(FeUi_T(cx, y), FeUi_TRS(0, 0, 0, sc, sc));
        FeCol ink = sel ? FE_WHITE : i == 3 ? FE_RED : FE_NAVY;

        if (sel)
        {
            chosenY = y;
            FeUi_Selected(m, bw, bh, bh / 2, la);
        }
        else
            FeUi_Pill(m, bw, bh, la * .96f);
        PauseIcon(i, cx - bw * sc / 2 + 62, y, bh * .2f, sel ? FE_WHITE : i == 3 ? FE_RED : FE_HEX(0x2350a6, 1), la);
        FeUi_TextFit(PauseWord(i), FE_ID, cx + 20, y + 2, land ? 38 : 44, FE_FONT_BLACK, ink, .5f, la, bw - 160);
        Hit(HIT_PAUSE, i, cx, y, bw, bh + gap);
    }

    /* Two Poké Balls beside the line chosen, bobbing. */
    if (chosenY != 0)
    {
        float bob = Still() ? 0 : sinf(S.clock * 4) * 5;

        for (int side = -1; side <= 1; side += 2)
        {
            float x = cx + side * (bw / 2 + 44);
            FeUi_Pokeball(FeUi_TRS(x, chosenY + bob * side, Still() ? 0 : sinf(S.clock * 3) * .25f, 1, 1), 26,
                          a * FeUi_Tw(t, .3f, .2f));
        }
    }

    /* What the line does. */
    {
        float y = top + PAUSE_LINES * (bh + gap) + (land ? 10 : 30);
        float k = FeUi_Tw(S.clock, S.pause.lineT, .2f);

        FeUi_TextFit(PauseHelp(S.pause.line), FE_ID, cx, y + (1 - k) * 8, land ? 30 : 34,
                     FE_FONT_BOLD, FE_HEX(0xdce6fb, 1), .5f, a * k * FeUi_Tw(t, .35f, .25f), gFeUi.w - 80);
    }

    {
        static const int kButtons[] = {FE_BTN_UPDOWN, FE_BTN_A, FE_BTN_B};
        const char *words[] = {FeText(TX_HINT_CHOOSE), FeText(TX_PAUSE_ACCEPT), FeText(TX_PAUSE_RESUME)};

        if (!S.pause.confirm && !FeUi_ByTouch()) /* (its lines are the buttons) */
            FeUi_Prompts(kButtons, words, 3, a * FeUi_Tw(t, .4f, .3f));
    }

    /* "Quit without saving?" */
    {
        float k = S.pause.confirm ? (Still() ? 1 : FeUi_Tw(S.clock, S.pause.confirmT, .3f))
                                  : S.pause.confirmOutT > 0 ? 1 - FeUi_Tw(S.clock, S.pause.confirmOutT, .15f) : 0;

        if (k > 0)
            FeUi_Dialog(FeText(TX_PAUSE_QUIT_QUESTION), FeText(TX_PAUSE_QUIT_TEXT), FeText(TX_HINT_QUIT),
                        FeText(TX_HINT_CANCEL), true, k * a);
    }
}

bool FeBoard_PauseShown(void)
{
    return S.pause.on;
}

int FeBoard_PauseAction(void)
{
    int action = S.pause.action;

    S.pause.action = FE_PAUSE_NONE;
    return action;
}

/* The title's demonstration: what the title itself asks, in its words and
 * with its pokeballs, on the bar at the foot of the table. */
static void DemoPrompt(void)
{
    const char *word = FeText(FeUi_ByTouch() ? TX_TITLE_TAP_TO_START : TX_TITLE_PRESS_START);
    float size = FeUi_FitSize(word, gFeUi.w - 300, gFeUi.land ? 58 : 64, FE_FONT_BLACK), t = S.clock;
    float y = gFeUi.h * (gFeUi.land ? .86f : .85f), ball = size * .42f;
    float alpha = .7f + .3f * cosf(t * 3.4f), bob = Still() ? 0 : sinf(t * 3.4f) * 10;
    float hw = FeUi_TextWidth(word, size, FE_FONT_BLACK) / 2 + size * .9f;

    FeUi_Title(word, FE_ID, gFeUi.w / 2, y, size, .5f, alpha);
    for (int side = -1; side <= 1; side += 2)
        FeUi_Pokeball(FeUi_TRS(gFeUi.w / 2 + side * (hw + bob), y, Still() ? 0 : -side * t * 3, 1, 1), ball, alpha);
}

static float Outro(int screen)
{
    switch (screen)
    {
    case FE_BOARD_SAVED:
        return SAVED_LENGTH;
    case FE_BOARD_EVOLVING:
        return .25f;
    case FE_BOARD_CAUGHT:
        return CAUGHT_FLY + 1.3f;
    case FE_BOARD_EVO:
        return .7f;
    case FE_BOARD_BANNER:
        return BANNER_OUT;
    case FE_BOARD_TRAVEL:
        return TRAVEL_OUT;
    case FE_BOARD_BONUSASK:
        return BONUSASK_OUT;
    case FE_BOARD_TIMEUP:
        return TIMEUP_OUT;
    default:
        return 0;
    }
}

void FeBoard_NewGame(void)
{
    float clock = S.clock;
    uint16_t keys = S.lastKeys;
    NxGfxTexture *tex = S.panel.tex;

    memset(&S, 0, sizeof(S));
    S.clock = clock, S.lastKeys = keys;
    S.panel.tex = tex;
    S.pause.outT = -1; /* no pause has closed yet */
    S.goal = -1;
}

static void Start(int screen)
{
    S.screen = screen;
    S.t0 = S.clock;
    S.boughtT = S.closeT = S.shakeT = S.flyT = S.goneT = 0;
    S.drag = 0;
    S.goal = -1;
    S.multiplier = 0;
    S.lastPhase = -1;
    memset(S.phaseT, 0, sizeof(S.phaseT));
    memset(S.bursts, 0, sizeof(S.bursts));
    S.finger.down = false;
}

static bool IsCards(int screen)
{
    return screen == FE_BOARD_SHOP || screen == FE_BOARD_EVO;
}

/* The design space of the backglass: 1080 high, its 106 x 64 LEDs' shape. In an
 * upright picture it is no wider than the phone, and what is on it would be
 * half as large: a smaller space then, that three cards fill (the game's own
 * buttons, without a finger, take a row more). */
#define PANEL_H 1080.0f
#define PANEL_ASPECT (106 / 64.0f)

static float PanelHeight(void)
{
    if (!S.panel.large)
        return PANEL_H;
    if (S.screen == FE_BOARD_SHOP)
        return FeUi_ByTouch() ? 820 : 950;
    return FeUi_ByTouch() ? 690 : 780;
}
/* When the screen comes on for the cards, and when they come in, in seconds
 * (NxTable_FocusBackglass: the camera is on its way until about 1.1). */
#define PANEL_ON .55f
#define PANEL_CARDS .85f

/* The machine's own screen: the shop's or the evolution's cards, with the
 * camera in front of it. They are drawn as over the picture, on a picture of
 * its own that the table takes for its next frame. */
static void DrawPanel(float t)
{
    const int width = 1590, height = 960; /* (the backglass's shape) */
    float unit = S.unit;
    NxGfxTexture *tex;
    float w, h;

    if (!S.panel.cards)
    {
        S.panel.yes = S.panel.no = NULL;
        NxTable_SetBackglassScreen(NULL);
        return;
    }
    if (S.panel.tex == NULL)
        S.panel.tex = NxGfx_CreateTexture(width, height, NXG_RGBA8, 5, 0, NXG_SAMPLE_MIPMAPS, NXG_TEX_RENDER);
    tex = S.panel.tex;
    if (tex == NULL)
        return;
    S.panel.drawing = true;
    S.panel.yes = S.panel.no = NULL;
    S.panel.h = PanelHeight(), S.panel.w = S.panel.h * PANEL_ASPECT;
    S.unit = S.panel.unit = height / S.panel.h; /* (the size the cards' models are drawn at) */
    w = S.panel.w, h = S.panel.h;
    NxGfx_SetTarget(tex, NULL);
    NxGfx_ClearColour(0, 0, 0, 0);
    FeDraw_BeginOver(tex, width, height, w, h);
    FeUi_BeginFrame(w, h, S.panel.unit, S.clock, S.last.field);
    gFeUi.foot = 0; /* (the machine's screen, not the phone's) */
    bool evo = S.screen == FE_BOARD_EVO;
    FeCol top = evo ? FE_HEX(0x176049, 1) : FE_HEX(0x24407f, 1), bottom = evo ? FE_HEX(0x071f24, 1) : FE_HEX(0x0a1330, 1);
    /* The screen comes on as the camera nears it: a line of light that
     * opens; then the cards come in. */
    float line = Still() ? 1 : FeUi_OutCubic(FeUi_Tw(t, PANEL_ON, .18f)), open = Still() ? 1 : FeUi_InOut(FeUi_Tw(t, PANEL_ON + .14f, .34f));
    float half = fmaxf(5, h / 2 * open), wide = w / 2 * line, y = h / 2;

    if (line > 0)
    {
        FeDraw_Clip(open < 1, w / 2 - wide, y - half, w / 2 + wide, y + half);
        Scenery(Places(-1, S.last.field), top, .3f, 1);
        FeUi_Quad4(0, 0, w, 0, w, h, 0, h, FeUi_A(top, .45f), FeUi_A(top, .45f), FeUi_A(bottom, .93f),
                   FeUi_A(bottom, .93f));
        FeUi_Rect(0, 0, w, h, FE_HEX(0xdff2ff, 1 - open));
        FeUi_Flush(FE_ID, 1);
        FeDraw_Clip(false, 0, 0, 0, 0);
    }
    if (!Still())
        t -= PANEL_CARDS;
    if (S.screen == FE_BOARD_SHOP)
        Shop(t, &S.last);
    else
        Evo(t, &S.last);
    S.panel.drawing = false;
    S.unit = unit;
    NxGfx_GenerateMipmaps(tex);
    NxTable_SetBackglassScreen(tex);
}

void FeBoard_Draw(NxGfxTexture *out, int width, int height, const FeBoardState *st)
{
    float unit = fminf((float)width, (float)height) / 1080.0f, t;
    int screen = st != NULL ? st->screen : FE_BOARD_NONE;
    bool gone, demo = NxFrontend_DemoShown();

    if (S.clock == 0)
        S.pause.outT = -1; /* no pause has closed yet */
    S.clock += 1 / 60.0f;
    {
        uint16_t keys = NxPlatform_Keys();

        S.pressed = keys & ~S.lastKeys, S.lastKeys = keys;
    }
    if (st != NULL && st->paused)
    {
        if (!S.pause.on)
        {
            S.pause.on = true, S.pause.t0 = S.clock, S.pause.line = 0, S.pause.lineT = S.clock;
            S.pause.confirm = S.pause.chosen = false, S.pause.confirmOutT = 0, S.pause.action = FE_PAUSE_NONE;
            S.pause.quietUntil = 0;
        }
        S.pause.last = *st;
    }
    else if (S.pause.on)
        S.pause.on = false, S.pause.outT = S.clock, S.pause.action = FE_PAUSE_NONE;
    if (screen != FE_BOARD_NONE && (screen != S.screen || !S.showing))
    {
        Start(screen);
        if (screen == FE_BOARD_SHOP)
            S.pos = (float)st->shop.cursor, S.lastCursor = st->shop.cursor, S.coinsShown = (float)st->shop.coins;
        if (screen == FE_BOARD_EVO)
            S.pos = (float)st->evo.cursor, S.lastCursor = st->evo.cursor;
        S.panel.cards = IsCards(screen) && NxTable_HasBackglass();
    }
    S.showing = screen != FE_BOARD_NONE;
    gone = !S.showing;
    if (S.showing)
        S.last = *st;
    else if (S.screen != FE_BOARD_NONE)
    {
        /* The game moved on: a screen with an outro plays it from then. */
        if (S.goneT == 0)
            S.goneT = S.clock;
        if (S.screen == FE_BOARD_CAUGHT && S.flyT == 0)
            S.flyT = S.clock;
        if (S.screen == FE_BOARD_SAVED ? S.clock - S.t0 > SAVED_LENGTH : S.clock - S.goneT > Outro(S.screen))
            S.screen = FE_BOARD_NONE;
    }
    S.hitCount = 0;
    FollowClock(screen);
    t = S.clock - S.t0;
    S.unit = unit;
    /* (An option changed in the pause may take the backglass away.) */
    S.panel.cards = S.panel.cards && IsCards(S.screen) && NxTable_HasBackglass();
    /* The camera stays until the choice has been seen. */
    NxTable_FocusBackglass(S.panel.cards && S.showing
                           && (S.closeT == 0 || S.clock - S.closeT < (S.screen == FE_BOARD_EVO ? .9f : .2f)));
    if (S.panel.cards)
        FeCardModel_Prepare();
    S.panel.large = height > width;
    DrawPanel(t);
    if (S.panel.cards && !S.pause.on && S.clock - S.pause.outT > .25f)
    {
        /* (What can be tapped is the backglass's, and its floating buttons.) */
        if (S.panel.yes != NULL || S.panel.no != NULL)
        {
            FeDraw_BeginOver(out, width, height, width / unit, height / unit);
            FeUi_BeginFrame(width / unit, height / unit, unit, S.clock, S.last.field);
            /* (Upright, under the score's row, which the camera leaves about 480 below the middle.) */
            FeUi_AnswersFloat(S.panel.yes, S.panel.no, gFeUi.w / 2,
                              gFeUi.land ? gFeUi.h - 40 - gFeUi.foot
                                         : fminf(fmaxf(gFeUi.h * .79f, gFeUi.h / 2 + 560) - FeUi_AnswerH() / 2
                                                     + FeUi_AnswersH(2),
                                                 gFeUi.h - 24 - gFeUi.foot),
                              S.panel.floatAlpha);
        }
        return;
    }
    if (S.screen == FE_BOARD_NONE && !S.pause.on && S.clock - S.pause.outT > .25f && S.count.k <= 0 && !demo)
        return;
    if (!S.panel.cards)
        FeCardModel_Prepare();
    FeDraw_BeginOver(out, width, height, width / unit, height / unit);
    FeUi_BeginFrame(width / unit, height / unit, unit, S.clock, S.pause.on ? S.pause.last.field : S.last.field);
    DrawClock();
    switch (S.panel.cards ? FE_BOARD_NONE : S.screen)
    {
    case FE_BOARD_SHOP:
        Shop(t, &S.last);
        break;
    case FE_BOARD_EVO:
        Evo(t, &S.last);
        break;
    case FE_BOARD_EVOLVING:
        Evolving(t, &S.last, gone);
        break;
    case FE_BOARD_CAUGHT:
        Caught(t, &S.last, gone);
        break;
    case FE_BOARD_SAVED:
        Saved(t, S.last.field);
        break;
    case FE_BOARD_BONUS:
        Bonus(t, &S.last);
        break;
    case FE_BOARD_GAMEOVER:
        GameOver(t, &S.last);
        break;
    case FE_BOARD_BANNER:
        Banner(t, &S.last, gone);
        break;
    case FE_BOARD_TRAVEL:
        Travel(t, &S.last, gone);
        break;
    case FE_BOARD_BONUSEND:
        BonusEnd(t, &S.last);
        break;
    case FE_BOARD_TIMEUP:
        TimeUp(t, &S.last, gone);
        break;
    case FE_BOARD_BONUSASK:
        BonusAsk(t, &S.last, gone);
        break;
    default:
        break;
    }
    if (S.pause.on || S.clock - S.pause.outT < .25f)
    {
        /* Over the rest: its taps alone count. */
        S.hitCount = 0;
        if (S.pause.on)
            PauseKeys();
        Pause();
    }
    if (demo)
        DemoPrompt();
}

/* ---------- touch ---------- */

bool FeBoard_Showing(void)
{
    return S.screen != FE_BOARD_NONE || S.pause.on;
}

int FeBoard_CursorGoal(void)
{
    return FeBoard_TakesTouch() ? S.goal : -1;
}

/* (The game takes A and B a third of a second after it opens the shop, as its
 * own panel is in; on the backglass nothing is seen until the camera nears.) */
bool FeBoard_ChoiceSeen(void)
{
    return !S.showing || !S.panel.cards || Still() || S.clock - S.t0 > PANEL_CARDS + .25f;
}

bool FeBoard_TakesTouch(void)
{
    if (S.pause.on)
        return !FeOptions_IsOpen();
    return S.showing && (S.screen == FE_BOARD_SHOP || S.screen == FE_BOARD_EVO || S.screen == FE_BOARD_BONUS
                         || S.screen == FE_BOARD_GAMEOVER || (S.screen == FE_BOARD_TRAVEL && S.last.travel.asking)
                         || (S.screen == FE_BOARD_BONUSASK && !S.last.classic && S.last.step == 0)
                         || (S.screen == FE_BOARD_BONUSEND && S.last.end.kind == FE_END_SPHEAL && S.last.timer > 189));
}

static int Repeat(uint16_t key, int times, uint16_t *keys, int n, int max)
{
    while (times-- > 0 && n < max)
        keys[n++] = key;
    return n;
}

int FeBoard_Touch(int phase, float x, float y, uint16_t *keys, int max)
{
    float dx, dy, gap = gFeUi.land ? 430 : 400;
    bool carousel = S.screen == FE_BOARD_SHOP || S.screen == FE_BOARD_EVO;
    int count = S.screen == FE_BOARD_SHOP ? S.last.shop.count : S.last.evo.count;

    if (!FeBoard_TakesTouch() || S.unit <= 0)
        return 0;
    dx = x / S.unit, dy = y / S.unit;
    float hitX = x, hitY = y;
    if (S.panel.cards && !S.pause.on)
    {
        float u, v;

        /* The finger is on the backglass, at that place of its picture. */
        if (!NxTable_BackglassAt(x, y, &u, &v))
            return 0;
        dx = u * S.panel.w, dy = v * S.panel.h;
        if (S.panel.yes == NULL && S.panel.no == NULL)
            hitX = dx * S.panel.unit, hitY = dy * S.panel.unit;
        gap = 430;
    }
    if (S.pause.on)
    {
        /* The pause: its lines and its dialog's buttons, on release. */
        if (phase != 2 || S.pause.chosen)
            return 0;
        if (S.pause.confirm)
        {
            FeMenuHit hit = FeUi_HitTest(x, y);

            if (hit.kind == FE_HIT_BUTTON && (hit.index == FE_BTN_A || hit.index == FE_BTN_B))
                PauseConfirm(hit.index == FE_BTN_A);
            return 0;
        }
        for (int i = S.hitCount - 1; i >= 0; i--)
            if (S.hits[i].kind == HIT_PAUSE && dx >= S.hits[i].x0 && dx < S.hits[i].x1 && dy >= S.hits[i].y0
                && dy < S.hits[i].y1)
            {
                PauseChoose(S.hits[i].index);
                return 0;
            }
        {
            FeMenuHit hit = FeUi_HitTest(x, y);

            if (hit.kind == FE_HIT_BUTTON && (hit.index == FE_BTN_A || hit.index == FE_BTN_B))
                PauseChoose(hit.index == FE_BTN_A ? S.pause.line : 0);
        }
        return 0;
    }
    if (phase == 0)
    {
        S.finger.down = true, S.finger.moved = false;
        S.finger.x0 = S.finger.x = dx, S.finger.y0 = S.finger.y = dy;
        return 0;
    }
    if (!S.finger.down)
        return 0;
    S.finger.x = dx, S.finger.y = dy;
    if (hypotf(dx - S.finger.x0, dy - S.finger.y0) > 24)
        S.finger.moved = true;
    if (phase == 1)
    {
        /* The carousel follows the finger. */
        if (carousel && S.finger.moved && count > 1)
            S.drag = -(dx - S.finger.x0) / gap;
        return 0;
    }
    S.finger.down = false;
    if (carousel && S.finger.moved)
    {
        int steps = (int)lroundf(S.drag), cursor = S.goal >= 0 ? S.goal : S.lastCursor;

        /* The cards stay where the finger left them while the game walks
         * its cursor there. */
        S.pos += S.drag;
        S.drag = 0;
        if (steps != 0 && count > 1)
            S.goal = ((cursor + steps) % count + count) % count;
        return 0;
    }
    if (S.finger.moved)
        return 0;
    {
        /* A prompt first (its own hits, the last frame's). */
        FeMenuHit hit = FeUi_HitTest(hitX, hitY);

        if (hit.kind == FE_HIT_BUTTON)
        {
            static const uint16_t kKey[] = {[FE_BTN_A] = KEY_A, [FE_BTN_B] = KEY_B};
            if (hit.index == FE_BTN_A || hit.index == FE_BTN_B)
                return Repeat(kKey[hit.index], 1, keys, 0, max);
            if (hit.index == FE_BTN_UPDOWN)
                return Repeat(S.last.evo.chain < S.last.evo.chainMax ? KEY_UP : KEY_DOWN, 1, keys, 0, max);
            return 0;
        }
    }
    for (int i = S.hitCount - 1; i >= 0; i--)
        if (S.hits[i].kind == HIT_KEY && dx >= S.hits[i].x0 && dx < S.hits[i].x1 && dy >= S.hits[i].y0 && dy < S.hits[i].y1)
            return Repeat((uint16_t)S.hits[i].index, 1, keys, 0, max);
    /* (At the game's end only its button goes on: a tap beside the panel is
     * often one that came late.) */
    if (S.screen == FE_BOARD_TRAVEL || S.screen == FE_BOARD_BONUSASK || S.screen == FE_BOARD_GAMEOVER)
        return 0;
    if (!carousel)
        return Repeat(KEY_A, 1, keys, 0, max);
    for (int i = S.hitCount - 1; i >= 0; i--)
        if (dx >= S.hits[i].x0 && dx < S.hits[i].x1 && dy >= S.hits[i].y0 && dy < S.hits[i].y1)
        {
            int d = S.hits[i].index;

            /* The chosen card buys (or evolves); another is chosen. */
            if (d == 0 && S.goal < 0)
                return Repeat(KEY_A, 1, keys, 0, max);
            if (count > 0)
                S.goal = (((S.goal >= 0 ? S.goal : S.lastCursor) + d) % count + count) % count;
            return 0;
        }
    return 0;
}
