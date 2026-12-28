/*
 * The high score table and the name entry after a game, drawn anew from
 * src/high_scores.c's state (the game runs the screen: its input, sounds,
 * saving).
 *
 * Browse: the Ruby and Sapphire tables slide as the game scrolls between
 * its two pages; rows spring in one after another and their scores count
 * up. After a game the new row is marked and pulses; in the name entry the
 * four letters are big slots (the one being entered raised, with arrows),
 * an on-screen keyboard for touch, and the table beside it updating as the
 * name is entered.
 */
#include <stdio.h>
#include <string.h>

#include "fe_addon.h"
#include "fe_ui.h"
#include "fe_scores.h"
#include "nx_touch.h"

/* src/high_scores.c's sub-states. */
enum
{
    HS_INIT,
    HS_BANNER,
    HS_FLASH,
    HS_BROWSE,
    HS_NAME,
    HS_RESET_CONFIRM = 10,
};

#define NAME_CHARS 42

static struct
{
    int sub;
    float enterT;   /* the screen came up */
    float pageT[2]; /* each table's rows came in */
    int page;
    float nameT, letterT;
    int nameIndex, nameChar;
    float popupK;
    int popup;
    uint8_t gb; /* the first table is the Game Boy's Red, and the only one */
} S = {.sub = -1};

/* One character of a name (the game's numbering) as text; ♥ is drawn. */
static const char *CharText(int c)
{
    static const char *const kOther[] = {"·", ".", "", "!", "-", " "};
    static char one[2];

    if (c >= 0 && c < 26)
        one[0] = (char)('A' + c), one[1] = 0;
    else if (c >= 26 && c < 36)
        one[0] = (char)('0' + c - 26), one[1] = 0;
    else if (c >= 36 && c < 42)
        return kOther[c - 36];
    else
        return "-";
    return one;
}

/* A name's characters centred on (x, y), each `step` apart. */
static void Name(const uint8_t name[4], float x, float y, float size, float step, FeCol c, float alpha)
{
    for (int i = 0; i < 4; i++)
    {
        float cx = x + (i - 1.5f) * step;

        if (name[i] == 38)
        {
            FeUi_Heart(cx, y, size * .34f, FeUi_A(FE_RED, c.a));
            FeUi_Flush(FE_ID, alpha);
        }
        else
            FeUi_Text(CharText(name[i]), FE_ID, cx, y, size, FE_FONT_BLACK, c, .5f, alpha);
    }
}

static const char *FieldName(int f)
{
    return FeText(f ? TX_TABLE_SAPPHIRE : S.gb == 2 ? TX_GAMEBOY_BLUE : S.gb ? TX_GAMEBOY_RED : TX_TABLE_RUBY);
}

/* A medal with the rank (1 gold, 2 silver, 3 bronze, others plain). */
static void Medal(int rank, float x, float y, float r, float alpha)
{
    static const uint32_t kLight[3] = {0xfff6b8, 0xffffff, 0xffe1c4}, kMid[3] = {0xffcf1f, 0xc9d1de, 0xd98b4a},
                          kDark[3] = {0xd49a00, 0x8c97ab, 0x9c5a24};
    char s[4];

    snprintf(s, sizeof(s), "%d", rank);
    if (rank <= 3)
    {
        FeUi_Shadow(FeUi_T(x, y + 5), r * 2, r * 2, r, 10, FE_HEX(0x000000, .2f * alpha));
        FeUi_Box(FeUi_T(x, y), r * 2, r * 2, r, FE_HEX(kLight[rank - 1], 1), FE_HEX(kDark[rank - 1], 1),
                 rank == 1 ? FE_WHITE : FE_HEX(kMid[rank - 1], 1), rank == 1 ? 5 : 0, alpha);
        FeUi_Text(s, FE_ID, x, y, r * 1.0f, FE_FONT_BLACK, rank == 3 ? FE_WHITE : FE_NAVY, .5f, alpha);
    }
    else
    {
        FeUi_Disc(x, y, r, FE_HEX(0xe3e9f4, 1));
        FeUi_Flush(FE_ID, alpha);
        FeUi_Text(s, FE_ID, x, y, r * 1.0f, FE_FONT_BLACK, FE_NAVY, .5f, alpha);
    }
}

/* The name to show in row i of field f (the entry's letter as it is). */
static void RowName(const FeMenuState *st, int f, int i, uint8_t out[4])
{
    memcpy(out, st->hs.names[f][i], 4);
    if (st->subState == HS_NAME && f == st->hs.field && i == st->hs.newIndex && st->hs.nameIndex < 4)
        out[st->hs.nameIndex] = (uint8_t)st->hs.nameChar;
}

/* ---------- the table ---------- */

static void Table(const FeMenuState *st, int f, float cx, const FeAddonScores *place, float w, float slide, float alpha)
{
    float top = place->top, rowH = place->rowH, firstH = place->firstH, gap = 6, pad = 24, x0, y;
    float h = pad * 2 + firstH + 7 * rowH + 7 * gap, t = gFeUi.t - S.pageT[f];
    FeMat card = FeUi_T(cx + slide, top + h / 2);

    if (alpha <= 0)
        return;
    FeUi_Shadow(FeUi_Mul(card, FeUi_T(0, 16)), w, h, 40, 36, FE_HEX(0x0a1a44, .22f * alpha));
    FeUi_Box(card, w, h, 40, FE_WHITE, FE_HEX(0xf4f7fc, 1), FE_HEX(0x2c63b9, .18f), 3, alpha);
    x0 = cx + slide - w / 2 + pad;
    y = top + pad;
    for (int i = 0; i < 8; i++)
    {
        float rh = i == 0 ? firstH : rowH, rw = w - pad * 2, ry = y + rh / 2;
        float k = FeUi_Spring(t - .08f - i * .055f, .55f), a = alpha * FeUi_Clamp01(k * 3);
        float dx = (1 - k) * 120 * (S.page >= f ? 1 : -1), size = i == 0 ? (gFeUi.land ? 52 : 58) : (gFeUi.land ? 38 : 44);
        bool me = (st->hs.afterGame || st->subState == HS_NAME) && f == st->hs.field && i == st->hs.newIndex;
        float count = FeUi_OutCubic(FeUi_Tw(t, .15f + i * .055f, .9f));
        FeMat row = FeUi_T(x0 + rw / 2 + dx, ry);
        uint8_t name[4];
        char score[40];

        if (i == 0)
        {
            FeUi_Box(row, rw, rh, rh / 2, FE_HEX(0xfff6cf, 1), FE_HEX(0xffffff, 1), FE_YELLOW, 4, a);
            /* A sheen crossing the first row every few seconds. */
            {
                float p = fmodf(gFeUi.t * .33f, 1.4f) - .2f, sx = x0 + dx + p * rw;

                if (p > 0 && p < 1)
                {
                    FeUi_Quad4(sx, ry - rh / 2 + 4, sx + 70, ry - rh / 2 + 4, sx + 40, ry + rh / 2 - 4,
                               sx - 30, ry + rh / 2 - 4, FE_HEX(0xffffff, .7f), FE_HEX(0xffffff, .7f),
                               FE_HEX(0xffffff, .7f), FE_HEX(0xffffff, .7f));
                    FeUi_Flush(FE_ID, a * sinf(p * FE_PI));
                }
            }
        }
        else if (i % 2 == 0)
            FeUi_Box(row, rw, rh, rh / 2, FE_HEX(0xf1f5fb, 1), FE_HEX(0xf1f5fb, 1), FE_WHITE, 0, a);
        if (me)
        {
            float pulse = .5f + .5f * sinf(gFeUi.t * 6);

            FeUi_Box(row, rw + 10 * pulse, rh + 6 * pulse, (rh + 6 * pulse) / 2, FE_HEX(0x3f82ea, 0),
                     FE_HEX(0x3f82ea, 0), FE_BLUE_TOP, 5, a);
        }
        Medal(i + 1, x0 + dx + (i == 0 ? 60 : 44), ry, i == 0 ? 42 : 28, a);
        RowName(st, f, i, name);
        Name(name, x0 + dx + (i == 0 ? 230 : 200), ry, size, size * .95f, FE_NAVY, a);
        if (me)
        {
            const char *you = FeText(TX_SCORES_YOU);
            float yw = FeUi_TextWidth(you, 22, FE_FONT_BLACK) + 30, yx = x0 + dx + (i == 0 ? 230 : 200) + size * 2 + yw / 2 + 8;

            FeUi_Box(FeUi_T(yx, ry), yw, 36, 12, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 0, a);
            FeUi_Text(you, FE_ID, yx, ry, 22, FE_FONT_BLACK, FE_WHITE, .5f, a);
        }
        FeText_Number(score, sizeof(score), (uint64_t)(st->hs.scores[f][i] * (double)count));
        FeUi_Text(score, FE_ID, x0 + dx + rw - 30, ry, size, FE_FONT_BLACK, FE_NAVY, 1, a);
        FeUi_Hit(FE_HIT_TAB, f, x0 + rw / 2, ry, rw, rh);
        y += rh + gap;
    }
}

/* Whose the tab f is: 0 Ruby, 1 Sapphire, 2 Red, 3 Blue. */
static int TabBoard(const FeAddonScores *place, int f)
{
    return S.gb ? S.gb + 1 : f < 2 ? f : place->board[f - 2 < place->more ? f - 2 : 0];
}

/* Ruby / Sapphire tabs between the shoulder buttons, and those the add-on puts after them; or a Game Boy table's, alone. */
static void Tabs(const FeAddonScores *place, float scroll, float alpha)
{
    float cx = place->tabsX, y = place->tabsY, tw = place->tabW, th = 84, gap = 22;
    int tabs = S.gb ? 1 : 2 + place->more;

    scroll += place->on;
    for (int f = 0; f < tabs; f++)
    {
        int board = TabBoard(place, f);
        float on = fmaxf(0, 1 - fabsf(scroll - f)), x = cx + (f - (tabs - 1) / 2.0f) * (tw + gap);
        float s = .92f + .13f * FeUi_Spring(on, 1) * on;
        FeMat m = FeUi_Mul(FeUi_T(x, y), FeUi_TRS(0, 0, 0, s, s));

        FeUi_Shadow(FeUi_Mul(m, FeUi_T(0, 10)), tw, th, th / 2, 20, FE_HEX(0x000000, (.15f + .15f * on) * alpha));
        FeUi_Box(m, tw, th, th / 2, FeUi_Board(board, false), FeUi_Board(board, true), FE_WHITE, 6, alpha * (.5f + .5f * on));
        FeUi_TextFit(board == 2 ? FeText(TX_GAMEBOY_RED) : board == 3 ? FeText(TX_GAMEBOY_BLUE) : FieldName(f), m, 0, 0, 42, FE_FONT_BLACK, FE_WHITE, .5f, alpha * (.6f + .4f * on), tw - 50);
        if (!place->more)
            FeUi_Hit(FE_HIT_TAB, f, x, y, tw, th);
    }
    if (S.gb)
        return;
    FeUi_Glyph(FE_BTN_L, cx - (tw + gap) * tabs / 2 + gap / 2 - 60, y, 50, alpha);
    FeUi_Glyph(FE_BTN_R, cx + (tw + gap) * tabs / 2 - gap / 2 + 60, y, 50, alpha);
}

/* ---------- the name entry ---------- */

/* The keyboard's keys: the characters in the game's order, then space,
 * delete and done; each with its grid cell and width. */
static void Keyboard(const FeMenuState *st, float x0, float y0, float w, float alpha)
{
    float cols = 10, gap = 10, kw = (w - gap * (cols - 1)) / cols, kh = 74;

    for (int k = 0; k < NAME_CHARS + 2; k++)
    {
        int code, col, row, span = 1;
        FeCol bg = FE_HEX(0xffffff, .12f);
        float x, y, ww;
        bool sel;

        if (k < 40)
            code = k, col = k % 10, row = k / 10;
        else if (k == 40)
            code = 40, col = 0, row = 4; /* - */
        else if (k == 41)
            code = 41, col = 1, row = 4, span = 3; /* space */
        else if (k == 42)
            code = -1, col = 4, row = 4, span = 3, bg = FE_HEX(0x5b2030, 1);
        else
            code = -2, col = 7, row = 4, span = 3, bg = FE_HEX(0x0d8c45, 1);
        ww = kw * span + gap * (span - 1);
        x = x0 + col * (kw + gap) + ww / 2, y = y0 + row * (kh + gap) + kh / 2;
        sel = code == st->hs.nameChar;
        if (sel)
            bg = FE_BLUE_TOP;
        FeUi_Box(FeUi_T(x, y), ww, kh, 18, bg, bg, FE_WHITE, 0, alpha);
        if (code == 38)
        {
            FeUi_Heart(x, y, 15, FE_HEX(0xff7b8f, 1));
            FeUi_Flush(FE_ID, alpha);
        }
        else
            FeUi_TextFit(code == -1   ? FeText(TX_SCORES_KEY_DELETE)
                      : code == -2 ? FeText(TX_SCORES_KEY_OK)
                      : code == 41 ? FeText(TX_SCORES_KEY_SPACE)
                                   : CharText(code),
                      FE_ID, x, y, code == 41 || code == -1 ? 24 : 32, FE_FONT_BLACK, FE_WHITE, .5f, alpha, ww - 14);
        FeUi_Hit(FE_HIT_KEY, code, x, y, ww + gap, kh + gap);
    }
}

/* The name entry and the ranking side by side: their centres and the
 * ranking's width. A 16:9 picture or wider has room to spare; a narrower one
 * (4:3) has them closer and the ranking narrower, or they would leave it. */
static void NamingColumns(float *entryX, float *rankX, float *rankW)
{
    float w = gFeUi.w, left;

    if (w >= 1560)
    {
        *entryX = w / 2 - 325, *rankX = w / 2 + 435, *rankW = 600;
        return;
    }
    *rankW = fminf(600, w - 940);
    left = (w - (820 + 40 + *rankW)) / 2;
    *entryX = left + 410, *rankX = left + 860 + *rankW / 2;
}

static void NameEntry(const FeMenuState *st, float alpha)
{
    bool land = gFeUi.land, touch = FeUi_ByTouch();
    float t = gFeUi.t - S.nameT, pw = land ? 820 : 980, ph = touch ? 820 : 560;
    float px = gFeUi.w / 2, py = land ? 170 + ph / 2 : 200 + ph / 2;
    float k = FeUi_Spring(t, .6f), a = alpha * FeUi_Clamp01(t * 4);
    FeMat panel = FeUi_T(px, py + (1 - k) * 120);
    char sub[160];
    uint8_t name[4];

    if (land)
    {
        float rankX, rankW;

        NamingColumns(&px, &rankX, &rankW);
        panel = FeUi_T(px, py + (1 - k) * 120);
    }
    FeUi_Panel(panel, pw, ph, a);
    FeUi_Title(FeText(TX_SCORES_NEW), FE_ID, px, py - ph / 2 + 70 + (1 - k) * 120,
               FeUi_FitSize(FeText(TX_SCORES_NEW), pw - 80, 54, FE_FONT_BLACK), .5f, a);
    FeTextf(TX_SCORES_ENTER_NAME, sub, sizeof(sub), st->hs.newIndex + 1, FieldName(st->hs.field));
    FeUi_TextFit(sub, FE_ID, px, py - ph / 2 + 130 + (1 - k) * 120, 28, FE_FONT_BOLD, FE_HEX(0x9fb0d8, 1), .5f, a,
                 pw - 80);
    RowName(st, st->hs.field, st->hs.newIndex, name);
    for (int i = 0; i < 4; i++)
    {
        bool cur = i == st->hs.nameIndex;
        float sx = px + (i - 1.5f) * 152, sy = py - ph / 2 + 270 + (1 - k) * 120 - (cur ? 8 : 0);
        float pop = cur ? FeUi_Spring(gFeUi.t - S.letterT, .3f) : 1;
        FeMat m = FeUi_T(sx, sy);

        if (cur)
            FeUi_Shadow(m, 130, 170, 28, 30, FE_HEX(0xffcf1f, .35f * a));
        FeUi_Box(m, 130, 170, 28, FE_HEX(0xffffff, .08f), FE_HEX(0xffffff, .08f),
                 cur ? FE_YELLOW : FE_HEX(0xffffff, .2f), 5, a);
        if (name[i] == 38)
        {
            FeUi_Heart(sx, sy, 34 * pop, FE_HEX(0xff7b8f, 1));
            FeUi_Flush(FE_ID, a);
        }
        else
            FeUi_Text(CharText(name[i]), FeUi_ScaleAt(sx, sy, .6f + .4f * pop), sx, sy, 100, FE_FONT_BLACK, FE_WHITE,
                      .5f, a);
        if (cur)
        {
            FeUi_V(sx, sy - 76, FE_YELLOW), FeUi_V(sx + 13, sy - 62, FE_YELLOW), FeUi_V(sx - 13, sy - 62, FE_YELLOW);
            FeUi_V(sx, sy + 76, FE_YELLOW), FeUi_V(sx - 13, sy + 62, FE_YELLOW), FeUi_V(sx + 13, sy + 62, FE_YELLOW);
            FeUi_Flush(FE_ID, a);
        }
        FeUi_Hit(FE_HIT_SLOT, i, sx, sy, 140, 180);
    }
    if (touch)
        Keyboard(st, px - pw / 2 + 44, py - ph / 2 + 390 + (1 - k) * 120, pw - 88, a);
    else
    {
        /* Three buttons and their words, as far apart as the English's
         * (x - 300, 220 apart) when they fit, closer and smaller if not. */
        static const int kButtons[] = {FE_BTN_UPDOWN, FE_BTN_LEFTRIGHT, FE_BTN_A};
        const char *words[] = {FeText(TX_SCORES_LETTER), FeText(TX_SCORES_MOVE), FeText(TX_SCORES_NEXT)};
        float hy = py + ph / 2 - 80 + (1 - k) * 120, size = 28, total = 0, room = pw - 100, x, step = 220;

        for (int i = 0; i < 3; i++)
            total += FeUi_TextWidth(words[i], size, FE_FONT_BOLD);
        if (total + 3 * 64 > room)
            size *= (room - 3 * 64) / total, total = room - 3 * 64;
        for (int i = 0; i < 3; i++)
            step = fmaxf(step, FeUi_TextWidth(words[i], size, FE_FONT_BOLD) + 64);
        /* (Evenly apart, step each, as the English when step is 220.) */
        x = step * 3 > room ? px - (total + 3 * 64) / 2 + 22 : px - 300 - (step - 220) * 1.5f;
        FeUi_GlyphLight(true);
        for (int i = 0; i < 3; i++)
        {
            FeUi_Glyph(kButtons[i], x, hy, 44, a);
            FeUi_Text(words[i], FE_ID, x + 34, hy, size, FE_FONT_BOLD, FE_HEX(0xc9d6f2, 1), 0, a);
            x += step * 3 > room ? FeUi_TextWidth(words[i], size, FE_FONT_BOLD) + 64 : step;
        }
        FeUi_GlyphLight(false);
    }
}

/* The field's ranking beside the name entry, the new row in blue. */
static void Ranking(const FeMenuState *st, float alpha)
{
    bool land = gFeUi.land;
    float t = gFeUi.t - S.nameT, w = 980, rowH = land ? 74 : 70, h;
    float cx = gFeUi.w / 2, entryX;
    float top = land ? 170 : 200 + (FeUi_ByTouch() ? 820 : 560) + 30, k = FeUi_Spring(t - .1f, .6f);
    float a = alpha * FeUi_Clamp01((t - .1f) * 4);
    int f = st->hs.field, rows = 8, first = 0;

    if (land)
        NamingColumns(&entryX, &cx, &w);
    else
    {
        /* Down to the buttons' hints: the rows closer where they do not fit,
         * and then fewer, those around the new one. */
        float room = gFeUi.h - (FeUi_ByTouch() ? 30 : 120) - top - 60;

        if (rows * rowH > room)
        {
            rowH = fmaxf(58, room / rows);
            rows = (int)fminf(8, fmaxf(3, floorf(room / rowH + .001f)));
            first = st->hs.newIndex - rows / 2;
            first = first < 0 ? 0 : first > 8 - rows ? 8 - rows : first;
        }
    }
    h = 60 + rows * rowH;
    FeUi_Panel(FeUi_T(cx, top + h / 2 + (1 - k) * 120), w, h, a);
    for (int i = first; i < first + rows; i++)
    {
        float y = top + 30 + rowH * (i - first + .5f) + (1 - k) * 120, x0 = cx - w / 2 + 30;
        bool me = i == st->hs.newIndex;
        uint8_t name[4];
        char rank[8], score[40];

        if (me)
        {
            FeUi_Shadow(FeUi_T(cx, y), w - 40, rowH - 6, 20, 30, FE_HEX(0x3f82ea, .6f * a));
            FeUi_Box(FeUi_T(cx, y), w - 40, rowH - 6, 20, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 4, a);
        }
        snprintf(rank, sizeof(rank), "%d", i + 1);
        FeUi_Text(rank, FE_ID, x0 + 30, y, 32, FE_FONT_BLACK, me ? FE_YELLOW : FE_HEX(0x9fb0d8, 1), .5f, a);
        RowName(st, f, i, name);
        Name(name, x0 + 150, y, 32, 30, FE_WHITE, a);
        FeText_Number(score, sizeof(score), st->hs.scores[f][i]);
        FeUi_Text(score, FE_ID, cx + w / 2 - 50, y, 32, FE_FONT_BLACK, FE_WHITE, 1, a);
    }
}

/* ---------- the screen ---------- */

static void Follow(const FeMenuState *st)
{
    int page = st->hs.scroll >= .5f;

    S.gb = st->hs.gb;
    if (S.sub < 0)
    {
        S.enterT = gFeUi.t;
        S.pageT[0] = S.pageT[1] = gFeUi.t;
        S.page = page;
        S.popup = -1;
    }
    if (page != S.page)
        S.page = page, S.pageT[page] = gFeUi.t - .1f;
    if (st->subState == HS_NAME && S.sub != HS_NAME)
        S.nameT = gFeUi.t;
    if (st->hs.nameIndex != S.nameIndex || st->hs.nameChar != S.nameChar)
        S.letterT = gFeUi.t;
    S.nameIndex = st->hs.nameIndex, S.nameChar = st->hs.nameChar;
    S.sub = st->subState;
    if (st->hs.popup >= 0)
        S.popup = st->hs.popup;
    S.popupK = FeUi_Clamp01(S.popupK + (st->hs.popup >= 0 ? gFeUi.dt / .3f : -gFeUi.dt / .2f));
}

void FeScores_Reset(void)
{
    S.sub = -1;
}

void FeScores_Draw(const FeMenuState *st)
{
    float alpha = 1, cw = gFeUi.land ? 1240 : 980;
    bool naming = st->subState == HS_NAME;
    /* (A 3:4 picture: under the title, not on it.) */
    float top = gFeUi.land ? 270 : fmaxf(gFeUi.h / 2 - 470, 300), blue, fade = 1;
    FeAddonScores place = {.tabsX = gFeUi.w / 2, .tabsY = top - 70, .tabW = gFeUi.land ? 330 : 360, .top = top,
                           .rowH = gFeUi.land ? 66 : 104, .firstH = gFeUi.land ? 100 : 130};

    Follow(st);
    if (!naming)
        FeAddon_ScoresPlace(st, &place);
    /* The colour is the table's on the screen, not the one it was opened with; between a red one and a blue one it fades out. */
    if (S.gb)
        blue = S.gb - 1;
    else if (naming)
        blue = st->hs.field;
    else
    {
        float at = st->hs.scroll + place.on, part = at - floorf(at);
        float from = TabBoard(&place, (int)at) & 1, to = TabBoard(&place, (int)ceilf(at)) & 1;

        blue = from + (to - from) * part;
        fade = fabsf(1 - 2 * blue);
    }
    if (S.gb || !naming)
        gFeUi.field = blue >= .5f;
    FeUi_MenuBackground((.5f + .5f * blue) * fade);
    FeUi_Badge(naming ? FeText(TX_SCORES_TITLE_NEW) : FeText(TX_SCORES_TITLE), gFeUi.w / 2,
               gFeUi.land ? 76 : 110, FeUi_Clamp01((gFeUi.t - S.enterT) * 3));
    if (naming)
    {
        NameEntry(st, alpha);
        Ranking(st, alpha);
        {
            static const int kButtons[] = {FE_BTN_A, FE_BTN_B};
            const char *words[] = {FeText(TX_SCORES_NEXT), FeText(TX_SCORES_PREVIOUS)};
            if (!FeUi_ByTouch()) /* (its keyboard has them) */
                FeUi_Prompts(kButtons, words, 2, alpha);
        }
    }
    else
    {
        bool ribbon = st->hs.afterGame && st->subState == HS_FLASH && st->hs.newIndex >= 0;

        Tabs(&place, st->hs.scroll, alpha * (ribbon ? .15f : 1));
        FeAddon_ScoresDraw(st, &place, alpha);
        for (int f = 0; f < 2 && !place.theirs; f++)
        {
            float d = f - st->hs.scroll;
            Table(st, f, gFeUi.w / 2, &place, cw, d * cw * .6f, alpha * FeUi_Clamp01(1 - fabsf(d) * 1.6f));
        }
        if (ribbon)
        {
            /* The ribbon over the table while the new row flashes. */
            float k = FeUi_Spring(gFeUi.t - S.enterT - .3f, .5f), y = top - 70;
            const char *s = st->hs.newIndex == 0 ? FeText(TX_SCORES_BEST) : FeText(TX_SCORES_NEW);
            float size = FeUi_FitSize(s, gFeUi.w - 240, 48, FE_FONT_BLACK), w = FeUi_TextWidth(s, size, FE_FONT_BLACK) + 120;
            FeMat m = FeUi_Mul(FeUi_T(gFeUi.w / 2, y), FeUi_TRS(0, 0, -.04f, .6f + .4f * k, .6f + .4f * k));

            FeUi_Box(m, w, 92, 20, FE_RED, FE_HEX(0xb3122b, 1), FE_WHITE, 6, FeUi_Clamp01(k * 2));
            FeUi_Text(s, m, 0, 0, size, FE_FONT_BLACK, FE_WHITE, .5f, FeUi_Clamp01(k * 2));
        }
        if (st->hs.idle)
        {
            static const int kButtons[] = {FE_BTN_START};
            const char *words[] = {FeUi_ByTouch() ? FeText(TX_SCORES_TAP) : FeText(TX_SCORES_PRESS_START)};
            FeUi_Prompts(kButtons, words, 1, .6f + .4f * sinf(gFeUi.t * 4));
        }
        else if (st->subState == HS_BROWSE)
        {
            static const int kButtons[] = {FE_BTN_LEFTRIGHT, FE_BTN_B};
            const char *words[] = {FeText(TX_SCORES_BOARD), FeText(TX_HINT_BACK)};
            if (!FeAddon_ScoresPrompts(st, alpha))
                FeUi_Prompts(kButtons + (S.gb != 0), words + (S.gb != 0), 2 - (S.gb != 0), alpha);
        }
        else if (st->subState == HS_FLASH || st->subState == HS_BANNER)
        {
            static const int kButtons[] = {FE_BTN_A};
            const char *words[] = {FeText(TX_HINT_CONTINUE)};
            FeUi_Prompts(kButtons, words, 1, alpha);
        }
    }
    if (st->hs.banner)
        FeUi_Dialog(FeText(TX_SCORES_DEX_COMPLETE), FeText(TX_SCORES_DEX_COMPLETE_TEXT),
                    FeText(TX_SCORES_DEX_COMPLETE_OK), NULL, false, 1);
    if (S.popupK > 0)
    {
        if (S.popup == 4)
            FeUi_Dialog(FeText(TX_SCORES_DELETE), FeText(TX_SCORES_DELETE_TEXT), FeText(TX_HINT_DELETE),
                        FeText(TX_HINT_CANCEL), true, S.popupK);
        else
            FeUi_Dialog(FeText(TX_LINK_TITLE), S.popup == 2 ? FeText(TX_LINK_NO_PARTNER) : FeText(TX_LINK_NO_SCORES),
                        NULL, FeText(TX_HINT_BACK), false, S.popupK);
    }
}
