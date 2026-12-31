/*
 * The Pokédex drawn anew from src/pokedex.c's state (the game runs the
 * screen: list, cursor keys, the entry window, its cry, link and delete
 * popups).
 *
 * A viewer (number, name, status, the Pokémon on a stage, height, weight,
 * category, the entry's text when it is opened) and the list beside it,
 * centred on the selection as it scrolls. On the stage the species' 3D model
 * (fe_dex_model.h) stands turning: in colour when caught, darkened when known
 * by link, a silhouette when only seen, a question mark when unseen. With the
 * 3D Pokémon off, or without its model, the game's portrait, its edges as
 * the option Pixel art says (fe_smooth) and floating, in the same four ways.
 *
 * With the Game Boy's ROM there is a second collection (fe_dex_gb.h): a
 * selector chooses the one the list and the viewer show, FeMenuState holding
 * that one's list. Its Pokémon stand as models too, or as that ROM's pictures
 * where the pack has none (they can be a download of their own).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fe_draw.h"
#include "fe_gb.h"
#include "fe_smooth.h"
#include "fe_ui.h"
#include "fe_dex.h"
#include "fe_dex_gb.h"
#include "fe_dex_model.h"
#include "fe_board.h"
#include "nx_gfx.h"
#include "nx_settings.h"

#ifdef ROM_IMPORT
/* The entries are made from the player's ROM (FeDex_Import, game.pack's
 * "dex") and read the first time one is asked for. */
#include "nx_platform.h"
#include "nx_rom.h"
#include "nx_rom_texts.h"

bool FeDex_Import(const uint8_t *rom)
{
    NxRomDex *dex = NxRomDex_Make(rom);
    bool good = dex != NULL && NxRom_Add("dex", dex, dex->size);

    free(dex);
    return good;
}

static const FeDexEntry *Entries(void)
{
    static FeDexEntry entries[FE_DEX_COUNT];
    static NxRomDex *dex;
    size_t size;

    if (dex != NULL)
        return entries;
    dex = NxRom_Load("dex", &size);
    if (dex == NULL || !NxRomDex_Valid(dex, size))
        NxRom_LoadFailed();
    for (int i = 0; i < FE_DEX_COUNT; i++)
    {
        const NxRomDexEntry *e = &dex->entries[i];

        entries[i] = (FeDexEntry){NxRomDex_String(dex, e->name), NxRomDex_String(dex, e->category),
                                  NxRomDex_String(dex, e->number), e->feet, e->inches, e->pounds10,
                                  NxRomDex_String(dex, e->text)};
    }
    return entries;
}
#define kFeDex (Entries())
#else
#include "fe_dex_data.h"
#endif

enum
{
    DEX_UNSEEN,
    DEX_SEEN,
    DEX_SHARED,
    DEX_SHARED_AND_SEEN,
    DEX_CAUGHT,
};

#define SMOOTH 8 /* the portrait's 48 x 32 pixels, each 8 x 8 */

#define TURN 9.0f  /* seconds the model takes to turn round once */
#define LEAVE .12f /* the model shown before shrinks away; then the next is read */
#define FOOT .2f   /* where on its picture it stands, from the bottom */

#define GB_KEY 1000 /* the second collection's, where the screen remembers one */

static float sListRows = 7; /* how many rows the list shows */

static struct
{
    bool on;
    float enterT, swapT, detailK, popupK, scroll;
    /* The second collection is the one shown; since when this one has been
     * (its list comes in then); the selector's light, 0 the first .. 1. */
    bool gb;
    float listT, side;
    /* (Of the species: + GB_KEY in the second collection.) */
    int selected, popup;
    /* The portrait shown (and the one leaving, for the swap). */
    NxGfxTexture *picture[2];
    int portrait[2];
    /* The model: the species on the stage, since when, the one its pack has
     * not; the picture the next frame starts with (FeDex_Prepare). */
    int model, noModel, modelFlag;
    bool picture2d; /* the portrait instead */
    float modelT;
    int pictureW, pictureH;
} S = {.portrait = {-1, -1}, .selected = -1, .model = -1, .noModel = -1};

static void FreePortrait(int i)
{
    NxGfx_DestroyTexture(&S.picture[i]);
    S.portrait[i] = -1;
}

/* Slot 0 holds the species' portrait, made larger as the option Pixel art
 * says (the old one moves to 1); in the second collection, that ROM's picture
 * of it. Keyed by what is known of it too: the game colours it by that. */
static void LoadPortrait(int species, int flag)
{
    uint8_t rgba[48 * 32 * 4];
    uint32_t palette[256];
    uint8_t *big, *pixels;
    bool sharp = NxSettings_Art() == NX_ART_SHARP;
    int colours, key = ((species + (S.gb ? GB_KEY : 0)) * 8 + flag) * 2 + sharp, n = 48 * SMOOTH * 32 * SMOOTH;

    if (S.portrait[0] == key)
        return;
    FreePortrait(1);
    S.picture[1] = S.picture[0], S.portrait[1] = S.portrait[0];
    S.picture[0] = NULL, S.portrait[0] = -1;
    if (S.gb)
        FeDexGb_Portrait(species, flag == DEX_SEEN, rgba);
    else if (!NxFrontend_DexPortrait(species, rgba))
        return;
    memset(palette, 0, sizeof(palette));
    big = sharp ? FeSmooth_Enlarge(rgba, 48, 32, SMOOTH, palette, &colours)
                : FeSmooth_Upscale(rgba, 48, 32, SMOOTH, false, palette, &colours);
    pixels = malloc((size_t)n * 4);
    if (big != NULL && pixels != NULL)
    {
        /* Over a soft backdrop of the frame's (lighter at the top). */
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
        S.picture[0] = NxGfx_CreateTexture(48 * SMOOTH, 32 * SMOOTH, NXG_RGBA8, 1, 0, NXG_SAMPLE_LINEAR, 0);
        if (S.picture[0] != NULL)
        {
            NxGfx_Upload(S.picture[0], 0, 0, 0, 48 * SMOOTH, 32 * SMOOTH, pixels, 0);
            S.portrait[0] = key;
        }
    }
    free(big);
    free(pixels);
}

/* (texts.py writes the Pokédex's texts for its DEX_COUNT species) */
_Static_assert(FE_DEX_TEXTS == FE_DEX_COUNT, "scripts/texts.py's DEX_COUNT is not FE_DEX_COUNT");

int FeDex_Number(int species)
{
    if (species >= FE_GB_SPECIES && species < FE_GB_SPECIES_END)
        return species - FE_GB_SPECIES + 1;
    return species >= 0 && species < FE_DEX_COUNT ? atoi(kFeDex[species].number) : 0;
}

const char *FeDex_Name(int species)
{
    /* (In the player's language, as the Pokédex has them.) */
    if (species >= FE_GB_SPECIES && species < FE_GB_SPECIES_END)
        return FeText_DexGb(species - FE_GB_SPECIES, FE_DEX_NAME, NxFrontend_GbName(species));
    return species >= 0 && species < FE_DEX_COUNT ? FeText_Dex(species, FE_DEX_NAME, kFeDex[species].name) : "";
}

_Static_assert(FE_DEX_GB_TEXTS == FE_DEX_GB_COUNT, "scripts/texts.py's species of texts/dex_gb");

void FeDex_Reset(void)
{
    S.on = false;
}

void FeDex_Shutdown(void)
{
    FeDexModel_Shutdown();
    S.model = S.noModel = -1;
    FreePortrait(0);
    FreePortrait(1);
}

/* ---------- pieces ---------- */

static const FeDexEntry *Entry(int species)
{
    return S.gb ? FeDexGb_Entry(species) : &kFeDex[species];
}

static const char *Text(int species, int field, const char *game)
{
    return S.gb ? FeText_DexGb(species, field, game) : FeText_Dex(species, field, game);
}

static const char *Number(int species, char buf[8])
{
    const char *n = Entry(species)->number;

    if (n[0] == 0)
        return "---";
    snprintf(buf, 8, "%03d", atoi(n));
    return buf;
}

static const char *Name(int species, int flag)
{
    return flag == DEX_UNSEEN ? "?????" : Text(species, FE_DEX_NAME, Entry(species)->name);
}

/* Text wrapped into lines of at most width (FeUi_BreakLine); the lines drawn
 * from y down. */
static float Wrapped(const char *s, float x, float y, float width, float size, int font, FeCol c, float lineH,
                     float alpha)
{
    char line[256];
    int n = 0;

    while (*s != 0)
    {
        s = FeUi_BreakLine(s, width, size, font, line, sizeof(line));
        FeUi_Text(line, FE_ID, x, y + n++ * lineH, size, font, c, 0, alpha);
    }
    return n * lineH;
}

/* A small ball for a row: caught (red), seen or known (grey), unseen (a dashed ring). */
static void RowBall(float x, float y, float r, int flag, float alpha)
{
    if (flag == DEX_CAUGHT)
    {
        FeUi_Pokeball(FeUi_T(x, y), r, alpha);
        return;
    }
    if (flag == DEX_UNSEEN)
    {
        for (int i = 0; i < 10; i++)
            FeUi_Arc(x, y, r * .8f, r * .2f, i * FE_PI / 5, i * FE_PI / 5 + FE_PI / 9, FE_HEX(0xc3c9d8, 1));
        FeUi_Flush(FE_ID, alpha);
        return;
    }
    FeUi_Disc(x, y, r, FE_HEX(0xc3c9d8, 1));
    FeUi_Rect(x - r, y - r * .1f, r * 2, r * .2f, FE_WHITE);
    FeUi_Disc(x, y, r * .34f, FE_WHITE);
    FeUi_Disc(x, y, r * .2f, FE_HEX(0xc3c9d8, 1));
    FeUi_Flush(FE_ID, alpha);
}

/* The status pill, its right end at right; returns its width. */
static float Status(int flag, float right, float y, float alpha)
{
    const char *s = flag == DEX_CAUGHT                                    ? FeText(TX_DEX_CAUGHT)
                    : flag == DEX_SHARED || flag == DEX_SHARED_AND_SEEN ? FeText(TX_DEX_BY_LINK)
                    : flag == DEX_SEEN                                    ? FeText(TX_DEX_SEEN)
                                                                          : FeText(TX_DEX_UNSEEN);
    FeCol bg = flag == DEX_CAUGHT ? FE_GREEN : flag >= DEX_SHARED ? FE_BLUE_TOP : flag == DEX_SEEN ? FE_HEX(0x8a93ad, 1) : FE_HEX(0xc3c9d8, 1);
    float size = FeUi_FitSize(s, 300, 26, FE_FONT_BLACK);
    float w = FeUi_TextWidth(s, size, FE_FONT_BLACK) + 44 + (flag == DEX_CAUGHT ? 34 : 0);
    float x = right - w / 2;

    FeUi_Box(FeUi_T(x, y), w, 52, 26, bg, bg, FE_WHITE, 0, alpha);
    if (flag == DEX_CAUGHT)
    {
        FeUi_Pokeball(FeUi_T(x - w / 2 + 34, y), 15, alpha);
        x += 17;
    }
    FeUi_Text(s, FE_ID, x, y, size, FE_FONT_BLACK, FE_WHITE, .5f, alpha);
    return w;
}

/* One portrait framed on the stage, centred at (cx, cy), w wide; k 0..1
 * its entrance. (The game's portraits are close-ups on a backdrop, so they
 * are shown as pictures.) */
static void Portrait(int slot, float cx, float cy, float w, float k, float alpha)
{
    float h = w * 32 / 48, s = .7f + .3f * k, bob = sinf(gFeUi.t * 1.6f) * w * .01f;
    float tilt = sinf(gFeUi.t * .9f) * .012f + (1 - k) * .08f;
    FeMat m = FeUi_Mul(FeUi_T(cx, cy + bob), FeUi_TRS(0, 0, tilt, s, s));
    FeBox box = {0};

    if (S.picture[slot] == NULL || alpha <= 0)
        return;
    FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 18)), w, h, 34, 30, FE_HEX(0x0a1a44, .28f * alpha));
    box.picture = S.picture[slot];
    box.uv[0] = 0, box.uv[1] = 0, box.uv[2] = 1, box.uv[3] = 1;
    box.radius = 34, box.borderWidth = 8;
    box.border[0] = box.border[1] = box.border[2] = box.border[3] = 1;
    FeDraw_Box(m.m, w, h, &box, alpha);
}

/* The model on the stage, w x h design units, standing at (cx, y); up 0..1:
 * smaller, to stand on the entry's panel. Its picture is the one drawn
 * before this frame (FeDex_Prepare). */
static void Model(float cx, float y, float w, float h, float up, float alpha)
{
    NxGfxTexture *picture = FeDexModel_Picture();
    bool leaving = S.model != S.selected, still = gNxSettings.reduceMotion;
    float t = leaving ? gFeUi.t - S.swapT : gFeUi.t - S.modelT;
    float k = still ? 1 : leaving ? 1 - FeUi_Clamp01(t / LEAVE) : FeUi_Spring(t, .45f);
    float fade = leaving ? 1 - FeUi_Clamp01(t / LEAVE) : FeUi_Clamp01(t * 8);

    S.pictureW = (int)(w * gFeUi.unit + .5f), S.pictureH = (int)(h * gFeUi.unit + .5f);
    if (S.model < 0 || picture == NULL || alpha * fade <= 0)
        return;
    k = (.6f + .4f * k) * (1 - .58f * up);
    /* The picture's first row is its bottom one. */
    FeDraw_Sprite(picture, FeUi_Mul(FeUi_T(cx, y), FeUi_TRS(0, 0, 0, k, -k)).m, -w / 2, -h * FOOT, w, h,
                  (FeTint){{1, 1, 1}, 0, alpha * fade, {0, 0, 0, 0}});
}

void FeDex_Prepare(void)
{
    float t = gFeUi.t - S.modelT;

    if (!S.on || S.model < 0 || S.pictureW == 0)
        return;
    FeDexModel_Draw(S.pictureW, S.pictureH, FOOT, gNxSettings.reduceMotion ? -.45f : t * 2 * FE_PI / TURN - .45f,
                    S.modelFlag == DEX_SEEN, S.modelFlag == DEX_CAUGHT ? 1 : .55f);
}

/* ---------- the viewer ---------- */

static void Viewer(const FeMenuState *st, float x, float y, float w, float h, float alpha)
{
    int sp = st->dex.selected, flag = st->dex.flags[sp];
    float k = FeUi_Spring(gFeUi.t - S.enterT, .6f), a = alpha * FeUi_Clamp01((gFeUi.t - S.enterT) * 3);
    float sw = FeUi_Spring(gFeUi.t - S.swapT, .45f), fade = FeUi_Clamp01((gFeUi.t - S.swapT) * 5);
    float cx = x + w / 2 - (1 - k) * 200, pad = 40, top = y + pad;
    float stageTop = top + 80, factsH = 110, textH = 70;
    float stageH = h - pad * 2 - 80 - factsH - textH - 20, stageCy = stageTop + stageH / 2;
    /* A short stage, a 3:4 picture: the entry's panel goes down over the facts
     * too, or its letters would have to be tiny. */
    bool low = !gFeUi.land && stageH < 360;
    const FeDexEntry *e = Entry(sp);
    char num[8], buf[160];
    FeMat card = FeUi_T(cx, y + h / 2);

    FeUi_Shadow(FeUi_Mul(card, FeUi_T(0, 16)), w, h, 44, 36, FE_HEX(0x0a1a44, .2f * a));
    FeUi_Box(card, w, h, 44, FE_WHITE, FE_HEX(0xf4f7fc, 1), FE_HEX(0x2c63b9, .18f), 3, a);
    x = cx - w / 2;

    /* Head: number, name, status. */
    snprintf(buf, sizeof(buf), "%s", Number(sp, num));
    FeUi_Box(FeUi_T(x + pad + 64, top + 30), 128, 60, 30, FE_NAVY, FE_NAVY, FE_WHITE, 0, a);
    FeUi_Text(buf, FE_ID, x + pad + 64, top + 30, 34, FE_FONT_BLACK, FE_WHITE, .5f, a);
    {
        float statusW = Status(flag, x + w - pad, top + 30, a);

        FeUi_TextFit(Name(sp, flag), FE_ID, x + pad + 150 + (1 - fade) * 30, top + 30, 60, FE_FONT_BLACK, FE_NAVY, 0,
                     a * fade, w - pad * 2 - 150 - statusW - 20);
    }

    /* The stage: a glow, a pedestal, the Pokémon. */
    {
        float pw = w * .5f, py = stageCy + stageH * .36f;

        for (int i = 6; i >= 1; i--)
            FeUi_Disc(cx, stageCy, stageH * .08f * i, FE_HEX(0x3f82ea, .025f));
        FeUi_Flush(FE_ID, a);
        FeUi_Disc(0, 0, pw / 2, FE_HEX(0xdfe7f4, 1));
        FeUi_Ring(0, 0, pw / 2 - 4, 8, FE_HEX(0xc6d3ea, 1));
        FeUi_Disc(0, 0, pw / 2 * .8f * (1 - .06f * sinf(gFeUi.t * 1.6f)), FE_HEX(0xb7c5df, .5f));
        FeUi_Flush(FeUi_Mul(FeUi_T(cx, py), FeUi_TRS(0, 0, 0, 1, .22f)), a);
        if (flag == DEX_UNSEEN)
        {
            float q = FeUi_OutBack(FeUi_Clamp01((gFeUi.t - S.swapT) * 3), 1.6f);

            FeUi_Disc(cx, stageCy, stageH * .25f * q, FE_HEX(0xe3e9f4, 1));
            FeUi_Flush(FE_ID, a);
            FeUi_Text("?", FE_ID, cx, stageCy, stageH * .3f * q, FE_FONT_BLACK, FE_HEX(0xb3bacb, 1), .5f, a);
        }
        else if (!S.picture2d)
        {
            /* Above the entry's panel (below) when it is open. */
            float up = FeUi_OutCubic(S.detailK), over = stageTop + stageH * .38f - 34;

            Model(cx, FeUi_Lerp(py, over, up), w - 12, stageH * .84f / (1 - FOOT), up, a);
        }
        else
        {
            float pwid = fminf(w * .66f, stageH * 1.3f);

            /* (A model before it, in the second collection.) */
            if (S.gb && gNxSettings.pokemon3d && S.model >= 0 && S.model != S.selected)
                Model(cx, py, w - 12, stageH * .84f / (1 - FOOT), 0, a);
            Portrait(1, cx - sw * 120, stageCy - stageH * .04f, pwid, 1, a * (1 - fade));
            Portrait(0, cx, stageCy - stageH * .04f, pwid, sw, a * fade);
        }
    }

    /* Facts: height, weight, category. */
    {
        float fy = stageTop + stageH + 10 + factsH / 2, fw = (w - pad * 2 - 28) / 3;
        bool known = flag >= DEX_SHARED;
        const char *labels[3] = {FeText(TX_DEX_HEIGHT), FeText(TX_DEX_WEIGHT), FeText(TX_DEX_CATEGORY)};
        char values[3][64];
        float fa = a * (low && flag >= DEX_SHARED ? 1 - FeUi_Clamp01(S.detailK) : 1);

        if (!known)
            for (int i = 0; i < 3; i++)
                snprintf(values[i], sizeof(values[i]), "—");
        else if (FeText_Metric())
        {
            int dm = (int)((e->feet * 12 + e->inches) * .254f + .5f), hg = (int)(e->pounds10 * 4.5359f + 5) / 10;
            char number[16];

            FeText_Tenths(number, sizeof(number), (unsigned)dm);
            FeTextf(TX_FORMAT_METRES, values[0], sizeof(values[0]), number);
            FeText_Tenths(number, sizeof(number), (unsigned)hg);
            FeTextf(TX_FORMAT_KILOGRAMS, values[1], sizeof(values[1]), number);
        }
        else
        {
            char number[16];

            FeTextf(TX_FORMAT_FEET_INCHES, values[0], sizeof(values[0]), e->feet, e->inches);
            /* (The Game Boy's are whole pounds, but the lightest.) */
            if (S.gb && e->pounds10 % 10 == 0)
                snprintf(number, sizeof(number), "%d", e->pounds10 / 10);
            else
                FeText_Tenths(number, sizeof(number), e->pounds10);
            FeTextf(TX_FORMAT_POUNDS, values[1], sizeof(values[1]), number);
        }
        if (known)
            snprintf(values[2], sizeof(values[2]), "%s", Text(sp, FE_DEX_CATEGORY, e->category));
        for (int i = 0; i < 3; i++)
        {
            float fx = x + pad + fw / 2 + i * (fw + 14);

            FeUi_Box(FeUi_T(fx, fy), fw, factsH - 10, 22, FE_HEX(0xeef3fb, 1), FE_HEX(0xeef3fb, 1), FE_WHITE, 0, fa);
            FeUi_TextFit(labels[i], FE_ID, fx - fw / 2 + 20, fy - 22, 22, FE_FONT_BOLD, FE_HEX(0x6a7593, 1), 0, fa, fw - 36);
            FeUi_TextFit(values[i], FE_ID, fx - fw / 2 + 20, fy + 16, i == 2 ? 28 : 32, FE_FONT_BLACK, FE_NAVY, 0,
                         fa * fade, fw - 36);
        }
    }

    /* The entry's text (opened with A) or what is missing. */
    {
        float ty = stageTop + stageH + 10 + factsH + 16, tx = x + pad;
        const char *hint = flag == DEX_UNSEEN  ? FeText(TX_DEX_NOT_SEEN)
                           : flag == DEX_SEEN ? FeText(TX_DEX_NOT_CAUGHT)
                                              : NULL;

        if (hint != NULL)
            FeUi_TextFit(hint, FE_ID, tx, ty + 24, 28, FE_FONT_BOLD, FE_HEX(0x8a93ad, 1), 0, a * fade, w - pad * 2);
        else if (S.detailK < 1)
        {
            float hx = tx + 24, ha = a * fade * (1 - S.detailK);
            const char *read = FeText(TX_DEX_READ);

            if (FeUi_ByTouch())
            {
                float size = FeUi_FitSize(read, w - pad * 2 - 64, 28, FE_FONT_BLACK);
                float bw = FeUi_TextWidth(read, size, FE_FONT_BLACK) + 64;

                FeUi_Box(FeUi_T(tx + bw / 2, ty + 30), bw, 68, 34, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 0, ha);
                FeUi_Text(read, FE_ID, tx + bw / 2, ty + 30, size, FE_FONT_BLACK, FE_WHITE, .5f, ha);
                FeUi_Hit(FE_HIT_BUTTON, FE_BTN_A, tx + bw / 2, ty + 30, bw + 20, 88);
            }
            else
            {
                FeUi_Glyph(FE_BTN_A, hx, ty + 24, 44, ha);
                FeUi_TextFit(read, FE_ID, hx + 34, ty + 24, 28, FE_FONT_BOLD, FE_HEX(0x3b4665, 1), 0, ha, w - pad * 2 - 58);
                FeUi_Hit(FE_HIT_BUTTON, FE_BTN_A, hx + 120, ty + 24, 300, 70);
            }
        }
    }

    /* The entry: a panel rising over the stage while the game shows it. */
    if (S.detailK > 0 && flag >= DEX_SHARED)
    {
        float dk = FeUi_OutCubic(S.detailK), ph = stageH * .62f + (low ? factsH + 10 : 0);
        float py = stageTop + stageH + (low ? factsH + 10 : -10) - ph / 2 + (1 - dk) * 80;
        FeMat m = FeUi_T(cx, py);

        float size = gFeUi.land ? 30 : 32, lineH = gFeUi.land ? 42 : 46;
        const char *text = Text(sp, FE_DEX_TEXT, e->text);

        /* (Smaller letters if a language's text needs more lines than the panel has.) */
        while (size > 20 && (FeUi_CountLines(text, w - pad * 2 - 68, size, FE_FONT_BOLD) - 1) * lineH > ph - 100)
            lineH *= (size - 1) / size, size -= 1;
        FeUi_Panel(m, w - pad * 2, ph, a * dk);
        Wrapped(text, x + pad + 34, py - ph / 2 + 50, w - pad * 2 - 68, size, FE_FONT_BOLD, FE_WHITE, lineH, a * dk);
        FeUi_Hit(FE_HIT_BUTTON, FE_BTN_B, cx, py, w - pad * 2, ph);
    }
}

/* ---------- the list ---------- */

static void List(const FeMenuState *st, float x, float y, float w, float h, float alpha)
{
    float k = FeUi_Spring(gFeUi.t - S.enterT - .05f, .6f), a = alpha * FeUi_Clamp01((gFeUi.t - S.enterT - .05f) * 3);
    float cx = x + w / 2 + (1 - k) * 200, pad = 26, rowH = 78, step = 84;
    float progH = 70, listTop = y + pad + progH, listH = h - pad * 2 - progH;
    FeMat card = FeUi_T(cx, y + h / 2);
    char buf[160];

    FeUi_Shadow(FeUi_Mul(card, FeUi_T(0, 16)), w, h, 44, 36, FE_HEX(0x0a1a44, .2f * a));
    FeUi_Box(card, w, h, 44, FE_WHITE, FE_HEX(0xf4f7fc, 1), FE_HEX(0x2c63b9, .18f), 3, a);
    x = cx - w / 2;

    /* Seen and caught, as bars filling up. */
    {
        float py = y + pad + 28, fill = FeUi_OutCubic(FeUi_Tw(gFeUi.t - S.listT, .2f, 1.2f));
        float lw, rw, bx0, bx1;

        /* (Each in half the card at most: the bar goes if there is no room.) */
        float half = (w - pad * 2 - 20) / 2 - 12, size;

        FeTextf(TX_DEX_SEEN_COUNT, buf, sizeof(buf), st->dex.seen);
        size = FeUi_FitSize(buf, half, 28, FE_FONT_BLACK);
        lw = FeUi_TextWidth(buf, size, FE_FONT_BLACK);
        FeUi_Text(buf, FE_ID, x + pad + 10, py, size, FE_FONT_BLACK, FE_NAVY, 0, a);
        FeTextf(TX_DEX_CAUGHT_COUNT, buf, sizeof(buf), st->dex.owned, st->dex.count);
        size = FeUi_FitSize(buf, half, 28, FE_FONT_BLACK);
        rw = FeUi_TextWidth(buf, size, FE_FONT_BLACK);
        FeUi_Text(buf, FE_ID, x + w - pad - 10, py, size, FE_FONT_BLACK, FE_NAVY, 1, a);
        bx0 = x + pad + 10 + lw + 24, bx1 = x + w - pad - 10 - rw - 24;
        if (bx1 > bx0 + 40)
        {
            float bw = bx1 - bx0, n = (float)(st->dex.count > 0 ? st->dex.count : 1);

            FeUi_Box(FeUi_T((bx0 + bx1) / 2, py), bw, 22, 11, FE_HEX(0xe3e9f4, 1), FE_HEX(0xe3e9f4, 1), FE_WHITE, 0, a);
            if (st->dex.seen > 0)
                FeUi_Box(FeUi_T(bx0 + bw * fill * st->dex.seen / n / 2, py), bw * fill * st->dex.seen / n, 22, 11,
                         FE_HEX(0xa9c4f2, 1), FE_HEX(0xa9c4f2, 1), FE_WHITE, 0, a);
            if (st->dex.owned > 0)
                FeUi_Box(FeUi_T(bx0 + bw * fill * st->dex.owned / n / 2, py), bw * fill * st->dex.owned / n, 22, 11,
                         FE_GREEN, FE_HEX(0x0d8c45, 1), FE_WHITE, 0, a);
        }
    }

    /* The rows, centred on the selection, fading at the ends. */
    {
        float mid = listTop + listH / 2, edge = 70;

        sListRows = floorf(listH / step);
        int first = (int)floorf(S.scroll - listH / step / 2) - 1, last = (int)ceilf(S.scroll + listH / step / 2) + 1;

        for (int i = first < 0 ? 0 : first; i <= last && i < st->dex.count; i++)
        {
            float ry = mid + (i - S.scroll) * step, rx = x + pad + 6, rw = w - pad * 2 - 12;
            float fadeTop = FeUi_Clamp01((ry - rowH / 2 - listTop) / edge + .3f);
            float fadeBottom = FeUi_Clamp01((listTop + listH - ry - rowH / 2) / edge + .3f);
            float ra = a * fminf(fadeTop, fadeBottom);
            float in = FeUi_Spring(gFeUi.t - S.listT - .1f - FeUi_Clamp01((ry - listTop) / listH) * .35f, .5f);
            bool sel = i == st->dex.selected;
            int flag = st->dex.flags[i];
            char num[8];

            if (ra <= 0.01f)
                continue;
            rx += (1 - in) * 60, ra *= FeUi_Clamp01(in * 2);
            if (sel)
            {
                FeMat m = FeUi_Mul(FeUi_T(rx + rw / 2, ry), FeUi_TRS(0, 0, 0, 1.02f, 1.02f));

                FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 8)), rw, rowH, rowH / 2, 20, FE_HEX(0x2350a6, .35f * ra));
                FeUi_Box(m, rw, rowH, rowH / 2, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 5, ra);
            }
            FeUi_Text(Number(i, num), FE_ID, rx + 30, ry, 26, FE_FONT_BLACK, sel ? FE_HEX(0xcfe0ff, 1) : FE_HEX(0x8a93ad, 1),
                      0, ra);
            RowBall(rx + 128, ry, 21, flag, ra);
            FeUi_TextFit(Name(i, flag), FE_ID, rx + 172, ry, 32, FE_FONT_BLACK,
                         sel ? FE_WHITE : flag == DEX_UNSEEN ? FE_HEX(0xb3bacb, 1) : FE_NAVY, 0, ra, rw - 172 - 24);
            if (fminf(fadeTop, fadeBottom) > .5f)
                FeUi_Hit(FE_HIT_ROW, i, rx + rw / 2, ry, rw, step);
        }
    }
}

/* ---------- the selector ---------- */

/* Which collection the screen shows, its two names side by side between L and
 * R: no wider than width, centred on (cx, cy). */
static void Selector(float cx, float cy, float width, float alpha)
{
    const char *names[2] = {FeText(TX_DEX_RUBY_SAPPHIRE), FeText(TX_DEX_RED_BLUE)};
    float glyphs = FeUi_ByTouch() ? 0 : 76, room = width - 2 * glyphs - 20 - 8 - 4 * 30, size = 30, h = 68, widths[2], total, x;

    total = FeUi_TextWidth(names[0], size, FE_FONT_BLACK) + FeUi_TextWidth(names[1], size, FE_FONT_BLACK);
    if (total > room)
        size *= room / total;
    for (int i = 0; i < 2; i++)
        widths[i] = FeUi_TextWidth(names[i], size, FE_FONT_BLACK) + 60;
    total = widths[0] + widths[1] + 28;
    x = cx - total / 2 + 10;
    S.side = gNxSettings.reduceMotion ? S.gb : FeUi_Approach(S.side, S.gb, .06f);
    FeUi_Shadow(FeUi_T(cx, cy + 8), total, h + 20, (h + 20) / 2, 24, FE_HEX(0x0a1a44, .2f * alpha));
    FeUi_Box(FeUi_T(cx, cy), total, h + 20, (h + 20) / 2, FE_WHITE, FE_WHITE, FE_WHITE, 0, alpha);
    {
        float w = FeUi_Lerp(widths[0], widths[1], S.side);
        float mx = FeUi_Lerp(x + widths[0] / 2, x + widths[0] + 8 + widths[1] / 2, S.side);

        FeUi_Box(FeUi_T(mx, cy), w, h, h / 2, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 0, alpha);
    }
    for (int i = 0; i < 2; i++)
    {
        FeUi_Text(names[i], FE_ID, x + widths[i] / 2, cy, size, FE_FONT_BLACK,
                  FeUi_Mix(FE_NAVY, FE_WHITE, i ? S.side : 1 - S.side), .5f, alpha);
        FeUi_Hit(FE_HIT_TAB, i, x + widths[i] / 2, cy, widths[i] + 8, h + 20);
        x += widths[i] + 8;
    }
    FeUi_Glyph(FE_BTN_L, cx - total / 2 - 42, cy, 44, alpha);
    FeUi_Glyph(FE_BTN_R, cx + total / 2 + 42, cy, 44, alpha);
}

/* ---------- the screen ---------- */

/* The list's row in its middle: the selection, held back at the ends so
 * the list stays full. */
static float ScrollGoal(const FeMenuState *st)
{
    float half = (sListRows - 1) / 2;

    return FeUi_Clamp((float)st->dex.selected, half, fmaxf(half, st->dex.count - 1 - half));
}

static void Follow(const FeMenuState *st)
{
    bool gb = FeDexGb_Shown(), other = gb != S.gb;
    int sel = st->dex.selected, key = sel + (gb ? GB_KEY : 0), species = gb ? FE_GB_SPECIES + sel : sel;

    S.gb = gb;
    if (!S.on)
    {
        S.on = true;
        S.enterT = S.listT = gFeUi.t;
        S.side = gb;
        S.swapT = gFeUi.t - 1;
        S.scroll = ScrollGoal(st);
        S.selected = key;
        S.detailK = S.popupK = 0;
        S.popup = -1;
        FreePortrait(1);
    }
    else if (other)
    {
        S.listT = gFeUi.t;
        S.scroll = ScrollGoal(st);
        S.detailK = 0;
    }
    if (key != S.selected)
    {
        S.selected = key;
        S.swapT = gFeUi.t;
    }
    if (st->dex.flags[sel] != DEX_UNSEEN)
    {
        /* Read once the list rests on it: not while it runs past. */
        if (gNxSettings.pokemon3d && S.model != key && S.noModel != key && gFeUi.t - S.swapT >= LEAVE)
        {
            FeDexModelState state = FeDexModel_Load(species);

            if (state == FE_DEX_MODEL_READY)
                S.model = key, S.modelT = gFeUi.t;
            else if (state == FE_DEX_MODEL_NONE)
                S.model = -1, S.noModel = key;
        }
        /* (One leaving from the other collection stays as it was.) */
        if (S.model < 0 || (S.model >= GB_KEY) == gb)
            S.modelFlag = st->dex.flags[S.model >= 0 ? S.model % GB_KEY : sel];
        S.picture2d = !gNxSettings.pokemon3d || S.noModel == key || (gb && !FeDexModel_Has(species));
        if (!S.picture2d && S.portrait[0] >= 0 && FeDexGb_Available())
            FreePortrait(0), FreePortrait(1); /* (a picture before it: not the one that leaves next) */
        if (S.picture2d)
            LoadPortrait(sel, st->dex.flags[sel]);
    }
    /* Scrolling follows the selection (a jump across the list's ends at once). */
    if (fabsf(S.scroll - ScrollGoal(st)) > 30)
        S.scroll = ScrollGoal(st);
    S.scroll = FeUi_Approach(S.scroll, ScrollGoal(st), .07f);
    S.detailK = FeUi_Clamp01(S.detailK + (st->dex.detail ? gFeUi.dt / .25f : -gFeUi.dt / .18f));
    if (st->dex.popup >= 0)
        S.popup = st->dex.popup;
    S.popupK = FeUi_Clamp01(S.popupK + (st->dex.popup >= 0 ? gFeUi.dt / .3f : -gFeUi.dt / .2f));
}

void FeDex_Draw(const FeMenuState *st)
{
    bool land = gFeUi.land, both;
    float w = gFeUi.w, h = gFeUi.h;

    if (st->dex.selected < 0 || st->dex.selected >= FE_DEX_COUNT)
        return;
    Follow(st);
    FeUi_MenuBackground(0);
    both = FeDexGb_Available();
    if (!both)
        FeUi_Badge(FeText(TX_DEX_TITLE), w / 2, land ? 76 : 110, FeUi_Clamp01((gFeUi.t - S.enterT) * 3));
    if (land)
    {
        float top = 160, bottom = h - 130, vw = fminf(860, w * .46f);

        if (both)
        {
            /* The title over the viewer, the selector over the list. */
            float in = FeUi_Clamp01((gFeUi.t - S.enterT) * 3);

            FeUi_BadgeFit(FeText(TX_DEX_TITLE), 60 + vw / 2, 76, in, vw);
            Selector((60 + vw + 36 + w - 60) / 2, 76, w - 120 - vw - 36, in);
        }
        Viewer(st, 60, top, vw, bottom - top, 1);
        List(st, 60 + vw + 36, top, w - 120 - vw - 36, bottom - top, 1);
    }
    else
    {
        /* Half the height, and less where the list under it would be left
         * with no rows (a 3:4 picture). */
        float top = 200, vh = fminf(h * .5f, h - 820);

        if (both)
        {
            float in = FeUi_Clamp01((gFeUi.t - S.enterT) * 3);

            FeUi_Badge(FeText(TX_DEX_TITLE), w / 2, 94, in);
            Selector(w / 2, 208, w - 80, in);
            top = 276, vh -= 40;
        }
        Viewer(st, 40, top, w - 80, vh, 1);
        List(st, 40, top + vh + 26, w - 80, h - 170 - top - vh - 26, 1);
    }
    if (S.detailK > .5f)
    {
        static const int kButton = FE_BTN_B;
        const char *word = FeText(TX_HINT_BACK);
        FeUi_Prompts(&kButton, &word, 1, 1);
    }
    else
    {
        static const int kButtons[] = {FE_BTN_UPDOWN, FE_BTN_LEFTRIGHT, FE_BTN_A, FE_BTN_B};
        const char *words[] = {FeText(TX_HINT_CHOOSE), FeText(TX_DEX_PAGE), FeText(TX_DEX_ENTRY), FeText(TX_HINT_BACK)};
        if (FeUi_ByTouch())
            FeUi_TapButtons(kButtons + 3, words + 3, 1, 1);
        else
            FeUi_Prompts(kButtons, words, 4, 1);
    }
    if (S.popupK > 0)
    {
        if (S.popup == 4)
            FeUi_Dialog(FeText(TX_DEX_DELETE), FeText(TX_DEX_DELETE_TEXT), FeText(TX_HINT_DELETE),
                        FeText(TX_HINT_CANCEL), S.popupK);
        else
            FeUi_Dialog(FeText(TX_LINK_TITLE), FeText(TX_LINK_NO_DEX), NULL, FeText(TX_HINT_BACK), S.popupK);
    }
}
