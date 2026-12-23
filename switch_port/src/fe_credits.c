/*
 * The credits (fe_credits.h): a long card that scrolls, inside the options'
 * frame. Its lines come from the build (scripts/credits.py, from the
 * project's notices); headings and the sentences around the names are texts
 * in the player's language (texts/, section credits).
 *
 * It rolls on by itself, slowly, until the player takes it: up and down
 * scroll (faster held), left and right (or L and R) go to the previous or
 * next heading, a finger drags and flings it, B goes back to the options.
 * The lines are broken once for the card's width and language, and only
 * those in view are drawn.
 */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "fe_credits.h"
#include "fe_ui.h"
#include "nx_settings.h"
#include "nx_sfx.h"

#define KEY_A 0x001
#define KEY_B 0x002
#define KEY_RIGHT 0x010
#define KEY_LEFT 0x020
#define KEY_UP 0x040
#define KEY_DOWN 0x080
#define KEY_R 0x100
#define KEY_L 0x200
#define KEY_ZL 0x1000
#define KEY_ZR 0x2000

#define C_INK FE_HEX(0x47536f, 1)
#define C_GREY FE_HEX(0x6a7593, 1)
#define C_LINE FE_HEX(0xdde4f0, 1)

/* The texts a line can name (credits.py's keys). */
static const struct
{
    const char *key;
    int text;
} kSay[] = {
    {"fan_port", TX_CREDITS_FAN_PORT},
    {"head_game", TX_CREDITS_HEAD_GAME},
    {"game_makers", TX_CREDITS_GAME_MAKERS},
    {"head_port", TX_CREDITS_HEAD_PORT},
    {"port_licence", TX_CREDITS_PORT_LICENCE},
    {"ai", TX_CREDITS_AI},
    {"head_decomp", TX_CREDITS_HEAD_DECOMP},
    {"decomp", TX_CREDITS_DECOMP},
    {"sound_engine", TX_CREDITS_SOUND_ENGINE},
    {"head_models", TX_CREDITS_HEAD_MODELS},
    {"models", TX_CREDITS_MODELS},
    {"models_missing", TX_CREDITS_MODELS_MISSING},
    {"head_scenery", TX_CREDITS_HEAD_SCENERY},
    {"scenery", TX_CREDITS_SCENERY},
    {"head_libraries", TX_CREDITS_HEAD_LIBRARIES},
    {"head_fonts", TX_CREDITS_HEAD_FONTS},
    {"head_tools", TX_CREDITS_HEAD_TOOLS},
    {"head_sounds", TX_CREDITS_HEAD_SOUNDS},
    {"sounds_rest", TX_CREDITS_SOUNDS_REST},
    {"music", TX_CREDITS_MUSIC},
    {"sounds_rest_remastered", TX_CREDITS_SOUNDS_REST_REMASTERED},
    {"head_texts", TX_CREDITS_HEAD_TEXTS},
    {"texts", TX_CREDITS_TEXTS},
};

static const char *Words(const FeCreditLine *c)
{
    if (c->kind != FE_CREDIT_SECTION && c->kind != FE_CREDIT_SAY)
        return c->text;
    for (unsigned i = 0; i < sizeof(kSay) / sizeof(kSay[0]); i++)
        if (strcmp(kSay[i].key, c->text) == 0)
            return FeText(kSay[i].text);
    return c->text;
}

/* How each kind of line looks: size, font, colour, alignment, room before
 * and after it. */
typedef struct
{
    float size;
    int font;
    FeCol c;
    float align, before, after;
} Look;

static Look LookOf(int kind)
{
    switch (kind)
    {
    case FE_CREDIT_TITLE: return (Look){52, FE_FONT_BLACK, FE_NAVY, .5f, 0, 18};
    case FE_CREDIT_SECTION: return (Look){40, FE_FONT_BLACK, FE_BLUE_BOTTOM, .5f, 84, 30};
    case FE_CREDIT_SAY: return (Look){27, FE_FONT_BOLD, C_INK, .5f, 12, 8};
    case FE_CREDIT_NAME: return (Look){33, FE_FONT_BLACK, FE_NAVY, .5f, 26, 4};
    case FE_CREDIT_DETAIL: return (Look){25, FE_FONT_BOLD, C_GREY, .5f, 2, 2};
    case FE_CREDIT_PARA: return (Look){25, FE_FONT_BOLD, C_INK, .5f, 10, 6};
    case FE_CREDIT_LICENCE: return (Look){31, FE_FONT_BLACK, FE_NAVY, 0, 64, 16};
    default: return (Look){23, FE_FONT_BOLD, C_INK, 0, 12, 0};
    }
}

/* ---------- the lines, broken for the card ---------- */

typedef struct
{
    int kind;
    float y;     /* its middle, from the card's top */
    int at;      /* in sText */
} Laid;

static Laid *sLaid;
static int sLaidCount, sLaidRoom;
static char *sText;
static int sTextUsed, sTextRoom;
static float sContentH, sLaidWidth = -1;
static int sLaidLanguage = -1;
static float sSections[32];
static int sSectionCount;

static void Keep(int kind, float y, const char *s)
{
    int n = (int)strlen(s) + 1;

    if (sLaidCount == sLaidRoom)
    {
        int room = sLaidRoom ? sLaidRoom * 2 : 1024;
        Laid *more = realloc(sLaid, (size_t)room * sizeof(*sLaid));
        if (more == NULL)
            return; /* (the rest left out) */
        sLaid = more, sLaidRoom = room;
    }
    while (sTextUsed + n > sTextRoom)
    {
        int room = sTextRoom ? sTextRoom * 2 : 65536;
        char *more = realloc(sText, (size_t)room);
        if (more == NULL)
            return;
        sText = more, sTextRoom = room;
    }
    memcpy(sText + sTextUsed, s, (size_t)n);
    sLaid[sLaidCount++] = (Laid){kind, y, sTextUsed};
    sTextUsed += n;
}

static void Lay(float width)
{
    float y = 0;
    char line[512];

    sLaidCount = sTextUsed = sSectionCount = 0;
    for (int i = 0; i < kFeCreditCount; i++)
    {
        const FeCreditLine *c = &kFeCredits[i];
        Look k = LookOf(c->kind);
        const char *s = Words(c);
        float lineH = k.size * 1.34f;

        /* (No room above the first line, nor between a heading and its first.) */
        if (i > 0 && !(kFeCredits[i - 1].kind == FE_CREDIT_SECTION || kFeCredits[i - 1].kind == FE_CREDIT_LICENCE))
            y += k.before;
        if (c->kind == FE_CREDIT_SECTION && sSectionCount < (int)(sizeof(sSections) / sizeof(sSections[0])))
            sSections[sSectionCount++] = y;
        while (*s)
        {
            s = FeUi_BreakLine(s, width, k.size, k.font, line, sizeof(line));
            Keep(c->kind, y + lineH / 2, line);
            y += lineH;
        }
        y += k.after;
    }
    sContentH = y;
    sLaidWidth = width;
    sLaidLanguage = gNxSettings.language;
}

/* ---------- state ---------- */

static struct
{
    bool open;
    float openT;
    float scroll, goal, velocity; /* design units; velocity: a fling's, per second */
    float boxH, maxScroll;
    bool rolling; /* by itself, until the player takes it */
    int held;     /* frames a direction has been held */
    bool dragging;
    float dragY, dragStartY, dragStartGoal, dragLastY, dragLastT, dragV;
    bool dragMoved;
} S;

void FeCredits_Open(void)
{
    memset(&S, 0, sizeof(S));
    S.open = true;
    S.openT = gFeUi.t;
    S.rolling = !gNxSettings.reduceMotion;
    NxSfx_Play(NX_SFX_TAB);
}

bool FeCredits_IsOpen(void)
{
    return S.open;
}

void FeCredits_Close(void)
{
    S.open = false;
    S.dragging = false;
}

static void TakeOver(void)
{
    S.rolling = false;
    S.velocity = 0;
}

static void ToSection(int d)
{
    float at = S.goal + 1;
    int i;

    if (d > 0)
    {
        for (i = 0; i < sSectionCount && sSections[i] - 20 <= at; i++)
            ;
        if (i < sSectionCount)
            S.goal = sSections[i] - 20;
        else
            S.goal = S.maxScroll;
    }
    else
    {
        for (i = sSectionCount - 1; i >= 0 && sSections[i] - 20 >= S.goal - 1; i--)
            ;
        S.goal = i >= 0 ? sSections[i] - 20 : 0;
    }
    NxSfx_Play(NX_SFX_SLIDER);
}

bool FeCredits_Update(uint16_t pressed, uint16_t held)
{
    if (!S.open)
        return false;
    if (pressed)
        TakeOver();
    if (pressed & KEY_B)
    {
        FeCredits_Close();
        NxSfx_Play(NX_SFX_TAB);
        return false;
    }
    if (held & (KEY_UP | KEY_DOWN))
    {
        float speed = S.held < 30 ? 9 : S.held < 90 ? 22 : 48;
        S.held++;
        S.goal += held & KEY_UP ? -speed : speed;
        TakeOver();
    }
    else
        S.held = 0;
    if (pressed & (KEY_LEFT | KEY_L | KEY_ZL))
        ToSection(-1);
    else if (pressed & (KEY_RIGHT | KEY_R | KEY_ZR))
        ToSection(1);
    /* A: rolls on by itself again. */
    if (pressed & KEY_A)
        S.rolling = !gNxSettings.reduceMotion;
    return true;
}

bool FeCredits_Touch(int phase, float x, float y)
{
    (void)x;
    if (!S.open)
        return false;
    if (phase == 0)
    {
        S.dragging = true, S.dragMoved = false;
        S.dragStartY = S.dragLastY = S.dragY = y;
        S.dragStartGoal = S.scroll;
        S.dragLastT = gFeUi.t;
        S.dragV = 0;
        return true;
    }
    if (!S.dragging)
        return false;
    if (phase == 1)
    {
        if (fabsf(y - S.dragStartY) > 24 && !S.dragMoved)
            S.dragMoved = true, TakeOver();
        if (S.dragMoved)
        {
            /* Per second, over the time since the last move (smoothed). */
            float dt = fmaxf(gFeUi.t - S.dragLastT, 1 / 120.0f);
            S.dragV = S.dragV * .5f + (S.dragLastY - y) / dt * .5f;
            S.dragLastY = y, S.dragLastT = gFeUi.t;
            S.goal = S.scroll = S.dragStartGoal - (y - S.dragStartY);
        }
        return true;
    }
    S.dragging = false;
    if (S.dragMoved)
        S.velocity = gNxSettings.reduceMotion ? 0 : S.dragV;
    return S.dragMoved;
}

/* ---------- drawing ---------- */

static void Chevron(float x, float y, float s, int dir, FeCol c, float alpha)
{
    float w = s * .16f;
    FeUi_Line(x - s * .38f, y - dir * s * .2f, x, y + dir * s * .2f, w, c);
    FeUi_Line(x, y + dir * s * .2f, x + s * .38f, y - dir * s * .2f, w, c);
    FeUi_Flush(FE_ID, alpha);
}

static void Prompts(float alpha)
{
    int b[3], n = 0;
    const char *words[3];

    if (!FeUi_ByTouch())
    {
        b[n] = FE_BTN_UPDOWN, words[n++] = FeText(TX_CREDITS_SCROLL);
        b[n] = FE_BTN_LEFTRIGHT, words[n++] = FeText(TX_CREDITS_SECTION);
    }
    b[n] = FE_BTN_B, words[n++] = FeText(TX_HINT_BACK);
    FeUi_Prompts(b, words, n, alpha);
}

void FeCredits_Draw(float bx, float by, float bw, float bh, float alpha)
{
    float pad = gFeUi.land ? 60 : 40, cw = fminf(bw - 2 * pad, 1100), cx = bx + bw / 2;
    float top = by + 34, viewH = bh - 68, dt = fminf(gFeUi.dt, 1 / 20.0f);
    float enter = gNxSettings.reduceMotion ? 1 : FeUi_OutCubic(FeUi_Tw(gFeUi.t, S.openT, .35f));
    int first;

    if (!S.open)
        return;
    if (cw != sLaidWidth || gNxSettings.language != sLaidLanguage)
    {
        /* (Where it was, kept as a share of the whole.) */
        float share = sContentH > 0 ? S.scroll / sContentH : 0;
        Lay(cw);
        S.scroll = S.goal = share * sContentH;
    }
    S.boxH = viewH;
    S.maxScroll = fmaxf(0, sContentH - viewH + 40);
    S.scroll = FeUi_Clamp(S.scroll, 0, S.maxScroll);

    /* Rolling, a fling dying away, or easing to where the keys sent it. */
    if (S.rolling && gFeUi.t - S.openT > 1.5f)
        S.goal += 46 * dt;
    if (S.velocity != 0 && !S.dragging)
    {
        S.goal += S.velocity * dt;
        S.velocity *= expf(-3.5f * dt);
        if (fabsf(S.velocity) < 5)
            S.velocity = 0;
    }
    S.goal = FeUi_Clamp(S.goal, 0, S.maxScroll);
    if (S.goal >= S.maxScroll)
        S.rolling = false;
    if (S.dragging || gNxSettings.reduceMotion || S.rolling || S.velocity != 0)
        S.scroll = S.goal;
    else
        S.scroll = FeUi_Approach(S.scroll, S.goal, .08f);

    /* The card. */
    FeUi_Shadow(FeUi_T(cx, by + bh / 2 + 14), bw, bh, 40, 30, FE_HEX(0x0a1a44, .16f * alpha * enter));
    FeUi_Box(FeUi_T(cx, by + bh / 2), bw, bh, 40, FeUi_A(FE_WHITE, .96f), FE_HEX(0xf4f7fc, .96f), C_LINE, 3,
             alpha * enter);

    /* The lines in view: from the first whose bottom is below the top. */
    {
        int lo = 0, hi = sLaidCount;
        while (lo < hi)
        {
            int mid = (lo + hi) / 2;
            if (sLaid[mid].y + 40 < S.scroll)
                lo = mid + 1;
            else
                hi = mid;
        }
        first = lo;
    }
    for (int i = first; i < sLaidCount; i++)
    {
        const Laid *l = &sLaid[i];
        Look k = LookOf(l->kind);
        float y = top + l->y - S.scroll + (1 - enter) * 40, a;
        float x = k.align == 0 ? cx - cw / 2 : cx;

        if (y > top + viewH + 30)
            break;
        /* Faded at the card's edges. */
        a = alpha * enter * FeUi_Clamp01((y - top + 10) / 40) * FeUi_Clamp01((top + viewH - y + 10) / 40);
        if (a <= .01f)
            continue;
        FeUi_Text(sText + l->at, FE_ID, x, y, k.size, k.font, k.c, k.align, a);
        if (l->kind == FE_CREDIT_SECTION && (i + 1 >= sLaidCount || sLaid[i + 1].kind != FE_CREDIT_SECTION))
        {
            /* A short yellow bar under a heading. */
            FeUi_Box(FeUi_T(cx, y + k.size * .9f), 90, 8, 4, FE_YELLOW, FE_YELLOW, FE_WHITE, 0, a);
        }
    }

    /* Where in the whole: a thin bar at the right, marks above and below. */
    if (S.maxScroll > 0)
    {
        float trackH = viewH - 20, thumbH = fmaxf(60, trackH * viewH / (sContentH + 40));
        float ty = top + 10 + (trackH - thumbH) * (S.scroll / S.maxScroll), tx = bx + bw - 22;

        FeUi_Box(FeUi_T(tx, top + 10 + trackH / 2), 8, trackH, 4, C_LINE, C_LINE, FE_WHITE, 0, alpha * enter);
        FeUi_Box(FeUi_T(tx, ty + thumbH / 2), 8, thumbH, 4, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 0, alpha * enter);
        if (S.scroll > 4)
            Chevron(cx, by + 18, 24, -1, C_GREY, alpha * enter * FeUi_Clamp01(S.scroll / 40));
        if (S.scroll < S.maxScroll - 4)
            Chevron(cx, by + bh - 18, 24, 1, C_GREY, alpha * enter * FeUi_Clamp01((S.maxScroll - S.scroll) / 40));
    }
    Prompts(alpha);
}
