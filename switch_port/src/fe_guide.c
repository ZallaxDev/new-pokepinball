/* The first game's guide: see fe_guide.h. */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "fe_board.h"
#include "fe_draw.h"
#include "fe_guide.h"
#include "fe_options.h"
#include "fe_text.h"
#include "fe_ui.h"
#include "nx_platform.h"
#include "nx_settings.h"
#include "nx_sfx.h"
#include "nx_table.h"

/* The GBA's keys (KEYINPUT bits), as the button setup names them. */
enum
{
    KEY_A = 1 << 0,
    KEY_B = 1 << 1,
    KEY_SELECT = 1 << 2,
    KEY_START = 1 << 3,
    KEY_RIGHT = 1 << 4,
    KEY_LEFT = 1 << 5,
    KEY_UP = 1 << 6,
    KEY_DOWN = 1 << 7,
    KEY_R = 1 << 8,
    KEY_L = 1 << 9,
};

enum
{
    STEP_LAUNCH,
    STEP_FLIPPERS,
    STEP_NUDGE,
    STEP_CAMERA,
    STEP_DONE,
};

/* Free play between two steps, frames: the player has the table a while. */
#define FLIPPERS_AFTER 30
#define NUDGE_AFTER 240
#define CAMERA_AFTER 240
/* And after the game's pause, before a step left for it comes back: the
 * pause's own words take a moment to leave the board. */
#define PAUSE_AFTER 45

static struct
{
    bool inGame;  /* a board of the game it follows */
    int step;     /* STEP_* */
    bool showing; /* the step's card is up */
    bool holding; /* and the game waits for it */
    bool atPlunger; /* the ball was seen waiting there */
    unsigned free;  /* frames of free play since the last step */
    unsigned wait;  /* frames of free play still due after a pause */
    unsigned last;  /* the inputs pressed the frame before (FE_GUIDE_*) */
    bool lastKnown;
    float goal[3];   /* the camera's when its step began: look, zoom, tilt */
    bool tried[3];
    float doneT;     /* the camera's three tried: closes a moment later */
    FeGuideGame game;
    float clock, inT, outT;
    int outStep; /* the step whose card is leaving */
    float unit;  /* the frontend's unit in pixels, as last drawn */
    bool skipShown; /* the skip button, as last drawn (the finger) */
    float skipX0, skipY0, skipX1, skipY1;
} G = {.outT = -10};

/* ── The steps ───────────────────────────────────────────────────────── */

static int Steps(void)
{
    return G.game.classic ? 3 : 4;
}

static const char *const kStepNames[] = {"launch", "flippers", "nudge", "camera", "done"};

/* In the log, for the tests: what the guide did, with the step's name. */
static void Note(const char *what)
{
    NxLog_Write(NX_LOG_INFO, "guide (frame %lu, field %d): %s %s", (unsigned long)NxPlatform_FrameCount(), G.game.field,
                kStepNames[G.step], what);
}

static void Show(bool hold)
{
    Note("shown");
    G.showing = true, G.holding = hold;
    G.inT = G.clock, G.lastKnown = false;
    if (G.step == STEP_CAMERA)
    {
        NxTable_CameraGoals(&G.goal[0], &G.goal[1], &G.goal[2]);
        memset(G.tried, 0, sizeof(G.tried));
        G.doneT = 0;
    }
}

/* The card leaves; the step stays (a pause) or the next comes. */
static void Hide(void)
{
    G.outStep = G.step, G.outT = G.clock;
    G.showing = G.holding = false;
}

static void Seen(void)
{
    Note(G.step == STEP_DONE ? "(seen to the end)" : "skipped");
    G.step = STEP_DONE;
    gNxSettings.guideSeen |= 1 << G.game.field;
    NxSettings_MarkChanged();
    NxSettings_Save();
}

static void Next(void)
{
    Note("done");
    Hide();
    G.free = 0;
    G.step++;
    if (G.step == STEP_CAMERA && G.game.classic) /* (the game's own camera) */
        G.step++;
    if (G.step == STEP_DONE)
        Seen();
}

void FeGuide_Skip(void)
{
    if (!G.showing || G.step == STEP_DONE)
        return;
    Hide();
    Seen();
    NxSfx_Play(NX_SFX_TOGGLE_OFF);
}

bool FeGuide_SkipAt(float x, float y)
{
    if (!G.showing || !G.skipShown || G.unit <= 0)
        return false;
    x /= G.unit, y /= G.unit;
    return x >= G.skipX0 && x < G.skipX1 && y >= G.skipY0 && y < G.skipY1;
}

/* The ball coming down to the flippers, between them. */
static bool NearFlippers(const FeGuideGame *g)
{
    return g->ballVy > 0 && g->ballY > g->flipperY - 40 && g->ballY < g->flipperY + 12 && g->ballX > g->flipperX[0]
        && g->ballX < g->flipperX[1] + 48;
}

/* High on the table: a pause there costs no ball. */
static bool FarFromFlippers(const FeGuideGame *g)
{
    return g->ballY < g->flipperY - 120;
}

void FeGuide_Frame(const FeGuideGame *game)
{
    bool quiet;

    if (!game->board)
    {
        G.showing = G.holding = false;
        return;
    }
    if (!G.inGame || game->game != G.game.game || game->field != G.game.field)
    {
        G.inGame = true;
        G.step = gNxSettings.guideSeen & (1 << game->field) ? STEP_DONE : STEP_LAUNCH;
        G.atPlunger = false, G.free = G.wait = 0;
    }
    G.game = *game;
    if (G.step == STEP_DONE)
        return;
    quiet = !game->busy && !FeBoard_Showing() && !FeOptions_IsOpen();
    switch (G.step)
    {
    case STEP_LAUNCH:
        /* No wait: the ball waits at the plunger by itself. */
        G.showing = game->atPlunger && quiet;
        if (G.showing && !G.atPlunger)
        {
            Note("shown");
            G.inT = G.clock;
        }
        G.atPlunger |= G.showing;
        if (G.atPlunger && !game->atPlunger)
            Next();
        break;
    case STEP_FLIPPERS:
        if (quiet && game->ballFree && G.free > FLIPPERS_AFTER && G.wait == 0 && NearFlippers(game))
            Show(true);
        break;
    case STEP_NUDGE:
        if (quiet && game->ballFree && G.free > NUDGE_AFTER && G.wait == 0 && FarFromFlippers(game))
            Show(true);
        break;
    case STEP_CAMERA:
        if (quiet && game->ballFree && G.free > CAMERA_AFTER && G.wait == 0 && FarFromFlippers(game))
            Show(true);
        break;
    default:
        break;
    }
    if (quiet && game->ballFree)
    {
        G.free++;
        G.wait -= G.wait > 0;
    }
}

void FeGuide_Setup(const uint16_t setup[5][2])
{
    memcpy(G.game.setup, setup, sizeof(G.game.setup));
}

bool FeGuide_Holds(void)
{
    return G.holding;
}

void FeGuide_Pressed(unsigned inputs)
{
    unsigned pressed = G.lastKnown ? inputs & ~G.last : 0;

    G.last = inputs, G.lastKnown = true;
    if (!G.showing)
        return;
    if (pressed & FE_GUIDE_SKIP)
    {
        FeGuide_Skip();
        return;
    }
    if (!G.holding)
        return;
    /* The game's own pause, which it opens with this Start: the step shows
     * again when the game goes on and the ball is where it asks. */
    if (pressed & FE_GUIDE_PAUSE)
    {
        Note("left for the pause");
        Hide();
        G.wait = PAUSE_AFTER;
        return;
    }
    switch (G.step)
    {
    case STEP_FLIPPERS:
        if (pressed & (FE_GUIDE_LEFT | FE_GUIDE_RIGHT))
            Next();
        break;
    case STEP_NUDGE:
        if (pressed & FE_GUIDE_NUDGE)
            Next();
        break;
    case STEP_CAMERA:
    {
        float now[3];

        NxTable_CameraGoals(&now[0], &now[1], &now[2]);
        G.tried[0] |= fabsf(now[0] - G.goal[0]) > .08f;
        G.tried[1] |= fabsf(now[1] / fmaxf(G.goal[1], .01f) - 1) > .06f;
        G.tried[2] |= fabsf(now[2] - G.goal[2]) > 3;
        if (G.tried[0] && G.tried[1] && G.tried[2])
        {
            if (G.doneT == 0)
                G.doneT = G.clock;
            else if (G.clock - G.doneT > .6f)
                Next();
        }
        break;
    }
    default:
        break;
    }
}

/* ── Drawing ─────────────────────────────────────────────────────────── */

enum
{
    BY_TOUCH,
    BY_PAD,
    BY_KEYS,
};

static int sBy;
static const FeCol kNavy = FE_HEX(0x14234f, 1), kBlue = FE_HEX(0x2350a6, 1), kGrey = FE_HEX(0x8792b0, 1);
static const FeCol kKeyEdge = FE_HEX(0x9fb0cf, 1), kYellow = FE_HEX(0xffd640, 1);

/* What a glyph shows. */
enum
{
    G_GBA,   /* a key of the GBA (the button setup's): key */
    G_PILL,  /* a shoulder button: label */
    G_KEY,   /* a key of the keyboard: label */
    G_STICK, /* the right stick: arrows (1 up and down, 2 left and right) */
    G_DPAD,  /* the D-pad's up and down */
    G_UP,    /* the keyboard's arrows */
    G_DOWN,
    G_WORD,  /* between them: label */
    G_BTN,   /* a button of the controller (fe_ui.h): key, FE_BTN_* */
};

typedef struct
{
    int kind;
    uint16_t key;
    const char *label;
} Glyph;

static const char *KeyboardName(uint16_t key)
{
    switch (key)
    {
    case KEY_A:
        return NxPlatform_KeyLabel('X');
    case KEY_B:
        return NxPlatform_KeyLabel('Z');
    case KEY_SELECT:
        return "Bksp";
    case KEY_START:
        return "Enter";
    case KEY_R:
        return NxPlatform_KeyLabel('W');
    case KEY_L:
        return NxPlatform_KeyLabel('Q');
    default:
        return NULL; /* an arrow */
    }
}

static float KeyWidth(const char *label, float s)
{
    return label != NULL && label[0] != 0 ? fmaxf(s * 1.1f, FeUi_TextWidth(label, s * .44f, FE_FONT_BLACK) + s * .6f)
                                          : s * 1.1f;
}

static float GlyphWidth(const Glyph *g, float s)
{
    switch (g->kind)
    {
    case G_GBA:
        if (sBy == BY_KEYS)
            return KeyWidth(KeyboardName(g->key), s);
        return g->key & (KEY_L | KEY_R | KEY_START | KEY_SELECT) ? s * 1.35f : s;
    case G_PILL:
        return s * 1.7f;
    case G_KEY:
    case G_UP:
    case G_DOWN:
        return KeyWidth(g->label, s);
    case G_STICK:
        return s * 1.5f;
    case G_DPAD:
        return s;
    case G_WORD:
        return FeUi_TextWidth(g->label, s * .5f, FE_FONT_BLACK);
    case G_BTN:
        return FeUi_GlyphWidth(g->key, s);
    default:
        return 0;
    }
}

static void Triangle(float x, float y, float r, float dx, float dy, FeCol c)
{
    /* Pointing along (dx, dy), a unit vector. */
    FeUi_V(x + dx * r, y + dy * r, c);
    FeUi_V(x - dx * r * .55f - dy * r * .8f, y - dy * r * .55f + dx * r * .8f, c);
    FeUi_V(x - dx * r * .55f + dy * r * .8f, y - dy * r * .55f - dx * r * .8f, c);
}

static void Key(const char *label, float x, float y, float w, float s, int arrow, float alpha)
{
    FeUi_Keycap(x, y, w, s, kKeyEdge, alpha);
    if (arrow != 0)
    {
        Triangle(x, y, s * .2f, 0, (float)arrow, kNavy);
        FeUi_Flush(FE_ID, alpha);
    }
    else
        FeUi_Text(label, FE_ID, x, y, s * .44f, FE_FONT_BLACK, kNavy, .5f, alpha);
}

static void Pill(const char *label, float x, float y, float w, float s, float alpha)
{
    FeUi_Box(FeUi_T(x, y), w, s * .86f, s * .3f, FeUi_A(kNavy, .92f), FeUi_A(kNavy, .92f), FeUi_A(kNavy, .92f), 0, alpha);
    FeUi_Text(label, FE_ID, x, y, s * .5f, FE_FONT_BLACK, FE_WHITE, .5f, alpha);
}

static void Stick(float x, float y, float s, int arrows, float alpha)
{
    FeCol c = FeUi_A(kNavy, .92f);

    FeUi_Disc(x, y, s * .5f, c);
    FeUi_Ring(x, y, s * .3f, s * .06f, FE_WHITE);
    for (int d = -1; d <= 1; d += 2)
    {
        if (arrows == 1)
            Triangle(x, y + d * s * .68f, s * .16f, 0, (float)d, kNavy);
        else
            Triangle(x + d * s * .68f, y, s * .16f, (float)d, 0, kNavy);
    }
    FeUi_Flush(FE_ID, alpha);
    FeUi_Text("R", FE_ID, x, y, s * .32f, FE_FONT_BLACK, FE_WHITE, .5f, alpha);
}

static void Dpad(float x, float y, float s, uint16_t arms, float alpha)
{
    float a = s * .34f, l = s / 2;
    FeCol on = kNavy, off = FeUi_A(kNavy, .3f);

    FeUi_Rect(x - a / 2, y - l, a, l - a / 2, arms & KEY_UP ? on : off);
    FeUi_Rect(x - a / 2, y + a / 2, a, l - a / 2, arms & KEY_DOWN ? on : off);
    FeUi_Rect(x - l, y - a / 2, l - a / 2, a, arms & KEY_LEFT ? on : off);
    FeUi_Rect(x + a / 2, y - a / 2, l - a / 2, a, arms & KEY_RIGHT ? on : off);
    FeUi_Rect(x - a / 2, y - a / 2, a, a, on);
    FeUi_Flush(FE_ID, alpha);
}

static void DrawGlyph(const Glyph *g, float x, float y, float s, float alpha)
{
    float w = GlyphWidth(g, s);

    switch (g->kind)
    {
    case G_GBA:
        if (sBy == BY_KEYS)
        {
            const char *name = KeyboardName(g->key);
            int arrow = g->key == KEY_UP ? -1 : g->key == KEY_DOWN ? 1 : 0;

            if (name == NULL && (g->key == KEY_LEFT || g->key == KEY_RIGHT))
            {
                FeUi_Keycap(x, y, w, s, kKeyEdge, alpha);
                Triangle(x, y, s * .2f, g->key == KEY_LEFT ? -1.0f : 1.0f, 0, kNavy);
                FeUi_Flush(FE_ID, alpha);
            }
            else
                Key(name, x, y, w, s, arrow, alpha);
        }
        else if (g->key & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT))
            Dpad(x, y, s, g->key, alpha);
        else if (g->key == KEY_SELECT)
            Pill("-", x, y, w, s, alpha);
        else
            FeUi_Glyph(g->key == KEY_A ? FE_BTN_A : g->key == KEY_B ? FE_BTN_B : g->key == KEY_L ? FE_BTN_L
                       : g->key == KEY_R ? FE_BTN_R : FE_BTN_START,
                       x, y, s, alpha);
        break;
    case G_PILL:
        Pill(g->label, x, y, w, s, alpha);
        break;
    case G_KEY:
        Key(g->label, x, y, w, s, 0, alpha);
        break;
    case G_UP:
    case G_DOWN:
        Key("", x, y, w, s, g->kind == G_UP ? -1 : 1, alpha);
        break;
    case G_STICK:
        Stick(x, y, s, g->key, alpha);
        break;
    case G_DPAD:
        Dpad(x, y, s, KEY_UP | KEY_DOWN, alpha);
        break;
    case G_WORD:
        FeUi_Text(g->label, FE_ID, x, y, s * .5f, FE_FONT_BLACK, kNavy, .5f, alpha);
        break;
    case G_BTN:
        FeUi_Glyph(g->key, x, y, s, alpha);
        break;
    default:
        break;
    }
}

#define GAP(s) ((s) * .2f)

static float GlyphsWidth(const Glyph *g, int n, float s)
{
    float w = 0;

    for (int i = 0; i < n; i++)
        w += GlyphWidth(&g[i], s) + (i > 0 ? GAP(s) : 0);
    return w;
}

/* From x, centred on y; returns the width. */
static float DrawGlyphs(const Glyph *g, int n, float x, float y, float s, float alpha)
{
    float x0 = x;

    for (int i = 0; i < n; i++)
    {
        float w = GlyphWidth(&g[i], s);

        DrawGlyph(&g[i], x + w / 2, y, s, alpha);
        x += w + GAP(s);
    }
    return x - x0 - GAP(s);
}

/* What presses an input now: the port's own button, then the button setup's
 * (as it is set, whatever it is). input: 0 left, 1 right flipper, 4 nudge up. */
static int InputGlyphs(int input, Glyph *out)
{
    int n = 0;
    const uint16_t *setup = G.game.setup[input];

    if (input == 0)
        out[n++] = sBy == BY_KEYS ? (Glyph){G_KEY, 0, NxPlatform_KeyLabel('A')} : (Glyph){G_PILL, 0, "ZL"};
    else if (input == 1)
        out[n++] = sBy == BY_KEYS ? (Glyph){G_KEY, 0, NxPlatform_KeyLabel('S')} : (Glyph){G_PILL, 0, "ZR"};
    else if (input == 4)
        out[n++] = sBy == BY_KEYS ? (Glyph){G_KEY, 0, NxPlatform_KeyLabel('Z')} : (Glyph){G_GBA, KEY_B, NULL};
    if (setup[0] != 0)
    {
        out[n++] = (Glyph){G_WORD, 0, "/"};
        out[n++] = (Glyph){G_GBA, setup[0], NULL};
        if (setup[1] != 0)
        {
            out[n++] = (Glyph){G_WORD, 0, "+"};
            out[n++] = (Glyph){G_GBA, setup[1], NULL};
        }
    }
    return n;
}

/* ── Marks on the table ──────────────────────────────────────────────── */

/* A finger resting there, its rings going out. */
static void Finger(float x, float y, float s, float alpha)
{
    float k = fmodf(G.clock * .8f, 1);

    for (int i = 0; i < 2; i++)
    {
        float f = fmodf(k + i * .5f, 1);
        FeUi_Ring(x, y, s * (.55f + .7f * f), s * .06f, FeUi_A(FE_WHITE, .8f * (1 - f)));
    }
    FeUi_Disc(x, y, s * .5f, FeUi_A(FE_WHITE, .9f));
    FeUi_Ring(x, y, s * .5f, s * .08f, FE_BLUE_TOP);
    FeUi_Flush(FE_ID, alpha);
}

static void Arrow(float ax, float ay, float bx, float by, float s, FeCol c, float alpha)
{
    float l = hypotf(bx - ax, by - ay), dx = (bx - ax) / l, dy = (by - ay) / l;

    FeUi_Line(ax, ay, bx - dx * s * .3f, by - dy * s * .3f, s * .14f, c);
    Triangle(bx - dx * s * .15f, by - dy * s * .15f, s * .3f, dx, dy, c);
    FeUi_Flush(FE_ID, alpha);
}

static void Zone(float x, float y, float w, float h, float alpha)
{
    FeUi_Box(FeUi_T(x + w / 2, y + h / 2), w - 8, h - 8, 34, FeUi_A(FE_WHITE, .16f), FeUi_A(FE_WHITE, .10f),
             FeUi_A(FE_WHITE, .85f), 5, alpha);
}

static void Label(const char *s, float x, float y, float alpha)
{
    FeUi_Title(s, FE_ID, x, y, 30, .5f, alpha);
}

static void Mark(float x, float y, float r, float alpha)
{
    FeUi_Ring(x, y, r, 6, kYellow);
    FeUi_Flush(FE_ID, alpha);
}

static void Dashes(float ax, float ay, float bx, float by, float alpha)
{
    float l = hypotf(bx - ax, by - ay);
    int n = (int)(l / 16);

    for (int i = 0; i + 1 < n; i += 2)
        FeUi_Line(ax + (bx - ax) * i / n, ay + (by - ay) * i / n, ax + (bx - ax) * (i + 1) / n,
                  ay + (by - ay) * (i + 1) / n, 5, FeUi_A(FE_WHITE, .9f));
    FeUi_Flush(FE_ID, alpha);
}

/* A point of the board where it is on the screen, in the frontend's units;
 * false in classic mode or off the table. */
static bool OnScreen(float x, float y, float *sx, float *sy)
{
    if (G.game.classic || !NxTable_BoardToScreen(x, y, 4, sx, sy))
        return false;
    *sx /= gFeUi.unit, *sy /= gFeUi.unit;
    return true;
}

/* Glyphs on the table near a point, joined to it by dashes, kept on the
 * screen. */
static void GlyphsAt(const Glyph *g, int n, float px, float py, float gx, float gy, float alpha)
{
    float s = 76, w = GlyphsWidth(g, n, s), m = 30;
    float x = FeUi_Clamp(gx, m + w / 2, gFeUi.w - m - w / 2), y = FeUi_Clamp(gy, m + s, gFeUi.h - m - s / 2);

    Dashes(px, py, x, y, alpha);
    FeUi_Box(FeUi_T(x, y), w + 36, s + 28, (s + 28) / 2, FeUi_A(FE_WHITE, .94f), FeUi_A(FE_WHITE, .94f),
             FeUi_A(kBlue, .35f), 3, alpha);
    DrawGlyphs(g, n, x - w / 2, y, s, alpha);
}

/* The finger's zones, as nx_touch.c makes them. */
static float ZoneTop(void)
{
    return gFeUi.h * (gFeUi.h > gFeUi.w ? .70f : .60f);
}

/* ── The card ────────────────────────────────────────────────────────── */

typedef struct
{
    int kind; /* 0 glyphs, 1 drag, 2 pinch, 3 two fingers */
    Glyph glyphs[6];
    int count;
    const char *text, *sub;
    int tried; /* -1: no tick; 0, 1 */
} Row;

static float Wrapped(const char *text, float x, float y, float width, float size, FeCol c, float alpha, bool draw)
{
    char line[256];
    const char *p = text;
    float h = 0;

    while (p != NULL && *p != 0)
    {
        p = FeUi_BreakLine(p, width, size, FE_FONT_BOLD, line, sizeof(line));
        if (draw)
            FeUi_Text(line, FE_ID, x, y + h + size * .5f, size, FE_FONT_BOLD, c, 0, alpha);
        h += size * 1.38f;
    }
    return h;
}

static void TouchIcon(int kind, float x, float y, float s, float alpha)
{
    FeCol c = kBlue;

    if (kind == 1)
    {
        FeUi_Disc(x, y, s * .2f, c);
        FeUi_Flush(FE_ID, alpha);
        Arrow(x, y - s * .2f, x, y - s * .6f, s * .5f, c, alpha);
        Arrow(x, y + s * .2f, x, y + s * .6f, s * .5f, c, alpha);
    }
    else if (kind == 2)
        for (int d = -1; d <= 1; d += 2)
        {
            FeUi_Disc(x + d * s * .16f, y + d * s * .16f, s * .16f, c);
            FeUi_Flush(FE_ID, alpha);
            Arrow(x + d * s * .2f, y + d * s * .2f, x + d * s * .6f, y + d * s * .6f, s * .45f, c, alpha);
        }
    else
        for (int d = -1; d <= 1; d += 2)
        {
            FeUi_Disc(x + d * s * .22f, y + s * .22f, s * .16f, c);
            FeUi_Flush(FE_ID, alpha);
            Arrow(x + d * s * .22f, y + s * .05f, x + d * s * .22f, y - s * .55f, s * .45f, c, alpha);
        }
}

static void Tick(float x, float y, bool done, float alpha)
{
    if (done)
    {
        FeUi_Disc(x, y, 22, FE_GREEN);
        FeUi_Line(x - 11, y + 1, x - 3, y + 9, 6, FE_WHITE);
        FeUi_Line(x - 3, y + 9, x + 12, y - 8, 6, FE_WHITE);
    }
    else
        FeUi_Ring(x, y, 20, 4, FE_HEX(0x9fb0cf, 1));
    FeUi_Flush(FE_ID, alpha);
}

/* The card's foot, the guide's skip with a controller or keys (SkipFoot):
 * its height. The finger's is a button at the card's top (SkipButton),
 * above the flippers' zones, whatever the card's height. */
#define SKIP_HEIGHT(touch) ((touch) ? 0.0f : 58.0f)
static void SkipFoot(float x, float y, float cw, float pad, float alpha);
static void SkipButton(float right, float cy, float room, float alpha);

/* where: 0 the side (landscape left), 1 the other side (landscape right);
 * in portrait 0 high, 1 lower, as the ball leaves room. */
static void Card(int step, int title, const char *text, const Row *rows, int count, int where, float alpha, float in)
{
    bool land = gFeUi.land;
    /* (Wider with rows: their words beside the buttons.) */
    float cw = land ? fminf(count > 0 ? 580 : 470, gFeUi.w * .34f) : fminf(940, gFeUi.w - 80), pad = land ? 34 : 44;
    float textW = cw - 2 * pad, size = land ? 30 : 34, rowH = 74, ch, x, y, top;
    char steps[32];
    int n = step == STEP_CAMERA ? 4 : step + 1;

    if (G.game.classic && step > STEP_CAMERA)
        n = 3;
    ch = pad + 34 + 64 + Wrapped(text, 0, 0, textW, size, kNavy, 0, false) + (count > 0 ? 14 + count * rowH : 0)
         + SKIP_HEIGHT(sBy == BY_TOUCH) + pad * .7f;
    if (land)
    {
        x = where == 0 ? 40 : gFeUi.w - 40 - cw;
        y = fmaxf(170, (where == 0 ? gFeUi.h * .42f : gFeUi.h * .56f) - ch / 2);
    }
    else
    {
        x = (gFeUi.w - cw) / 2;
        y = where == 0 ? gFeUi.h * .17f : gFeUi.h * .47f;
    }
    y += (1 - in) * 40;
    FeUi_Shadow(FeUi_T(x + cw / 2, y + ch / 2 + 14), cw, ch, 40, 30, FE_HEX(0x0a1a44, .28f * alpha));
    FeUi_Box(FeUi_T(x + cw / 2, y + ch / 2), cw, ch, 40, FE_WHITE, FE_HEX(0xf4f7fc, 1), FE_HEX(0x2c63b9, .2f), 3, alpha);
    top = y + pad;
    for (int i = 0; i < Steps(); i++)
    {
        int k = i + 1;
        FeCol c = k == n ? FE_BLUE_TOP : k < n ? kBlue : FE_HEX(0xc3cde0, 1);
        FeUi_Disc(x + pad + 12 + i * 34, top + 12, k == n ? 12 : 9, c);
    }
    FeUi_Flush(FE_ID, alpha);
    if (sBy == BY_TOUCH) /* (the dots say how far it is) */
        SkipButton(x + cw - pad + 10, top + 10, cw - 2 * pad - Steps() * 34, alpha);
    else
    {
        FeTextf(TX_GUIDE_STEP, steps, sizeof(steps), n, Steps());
        FeUi_Text(steps, FE_ID, x + cw - pad, top + 12, 24, FE_FONT_BLACK, kGrey, 1, alpha);
    }
    top += 34;
    FeUi_TextFit(FeText(title), FE_ID, x + pad, top + 30, 50, FE_FONT_BLACK, kBlue, 0, alpha, textW);
    top += 64;
    top += Wrapped(text, x + pad, top, textW, size, kNavy, alpha, true);
    if (count > 0)
        top += 14;
    for (int i = 0; i < count; i++)
    {
        const Row *r = &rows[i];
        float cy = top + rowH / 2, gs = land ? 46 : 52, col, tx, room;

        if (r->kind == 0)
            col = DrawGlyphs(r->glyphs, r->count, x + pad, cy, gs, alpha);
        else
        {
            TouchIcon(r->kind, x + pad + 30, cy, 56, alpha);
            col = 60;
        }
        /* The words line up after the widest glyphs. */
        for (int j = 0; j < count; j++)
            if (rows[j].kind == 0)
                col = fmaxf(col, GlyphsWidth(rows[j].glyphs, rows[j].count, gs));
            else
                col = fmaxf(col, 60);
        tx = x + pad + col + 22;
        room = x + cw - pad - (r->tried >= 0 ? 56 : 0) - tx;
        if (r->sub != NULL)
        {
            FeUi_TextFit(r->text, FE_ID, tx, cy - 14, 28, FE_FONT_BLACK, r->tried == 1 ? kGrey : kNavy, 0, alpha, room);
            FeUi_TextFit(r->sub, FE_ID, tx, cy + 18, 24, FE_FONT_BOLD, kGrey, 0, alpha, room);
        }
        else
            FeUi_TextFit(r->text, FE_ID, tx, cy, 30, FE_FONT_BOLD, r->tried == 1 ? kGrey : kNavy, 0, alpha, room);
        if (r->tried >= 0)
            Tick(x + cw - pad - 22, cy, r->tried == 1, alpha);
        top += rowH;
    }
    SkipFoot(x, top, cw, pad, alpha);
}

/* The way out of the whole guide, at the card's foot: X (the keyboard's E)
 * beside its words, or a button of its own for the finger. */
static void SkipButton(float right, float cy, float room, float alpha)
{
    const char *s = FeText(TX_GUIDE_SKIP);
    float size = FeUi_FitSize(s, room - 48, 26, FE_FONT_BLACK), h = 58;
    float w = FeUi_TextWidth(s, size, FE_FONT_BLACK) + 48, cx = right - w / 2;

    FeUi_Box(FeUi_T(cx, cy), w, h, h / 2, FE_WHITE, FE_HEX(0xeef2fa, 1), FeUi_A(kBlue, .6f), 3, alpha);
    FeUi_Text(s, FE_ID, cx, cy, size, FE_FONT_BLACK, kBlue, .5f, alpha);
    if (G.showing)
    {
        /* (Larger than it looks: a finger's width.) */
        G.skipShown = true;
        G.skipX0 = cx - w / 2 - 14, G.skipX1 = cx + w / 2 + 14;
        G.skipY0 = cy - h / 2 - 14, G.skipY1 = cy + h / 2 + 14;
    }
}

static void SkipFoot(float x, float y, float cw, float pad, float alpha)
{
    const char *s = FeText(TX_GUIDE_SKIP);
    float right = x + cw - pad;

    if (sBy == BY_TOUCH)
        return;
    {
        float gs = 40, cy = y + SKIP_HEIGHT(false) / 2, room = cw - 2 * pad, tw, gw;
        Glyph g = sBy == BY_KEYS ? (Glyph){G_KEY, 0, NxPlatform_KeyLabel('E')} : (Glyph){G_BTN, FE_BTN_X, NULL};

        gw = GlyphWidth(&g, gs);
        tw = fminf(FeUi_TextWidth(s, 26, FE_FONT_BLACK), room - gw - 14);
        DrawGlyph(&g, right - tw - 14 - gw / 2, cy, gs, alpha);
        FeUi_TextFit(s, FE_ID, right - tw, cy, 26, FE_FONT_BLACK, kGrey, 0, alpha, tw);
    }
}

static void PausedTag(float alpha)
{
    const char *s = FeText(TX_GUIDE_PAUSED);
    float w = FeUi_TextWidth(s, 24, FE_FONT_BLACK) + 44, y = gFeUi.land ? 140 : gFeUi.h * .118f;

    FeUi_Box(FeUi_T(40 + w / 2, y), w, 50, 25, FeUi_A(kNavy, .85f), FeUi_A(kNavy, .85f), FeUi_A(FE_WHITE, .3f), 2,
             alpha);
    FeUi_Text(s, FE_ID, 40 + w / 2, y, 24, FE_FONT_BLACK, FE_WHITE, .5f, alpha);
}

/* ── Each step ───────────────────────────────────────────────────────── */

static void Launch(float alpha, float in)
{
    float top = ZoneTop(), px, py;
    Glyph g[6];
    int n;

    if (sBy == BY_TOUCH)
    {
        float x = gFeUi.w * .65f, w = gFeUi.w * .35f;

        Zone(x, top, w, gFeUi.h - top, alpha);
        Finger(x + w / 2, top + (gFeUi.h - top) / 2, 90, alpha);
        Label(FeText(TX_GUIDE_HOLD), x + w / 2, top + (gFeUi.h - top) / 2 + 110, alpha);
        Card(STEP_LAUNCH, TX_GUIDE_LAUNCH, FeText(TX_GUIDE_LAUNCH_TOUCH), NULL, 0, 0, alpha, in);
        return;
    }
    n = InputGlyphs(1, g);
    if (OnScreen(G.game.ballX, G.game.ballY, &px, &py))
    {
        bool shown = px > 20 && px < gFeUi.w - 20 && py > 20 && py < gFeUi.h - 20;

        px = FeUi_Clamp(px, 30, gFeUi.w - 30), py = FeUi_Clamp(py, 30, gFeUi.h - 30);
        if (shown)
            Mark(px, py, 44, alpha);
        GlyphsAt(g, n, px, py, gFeUi.land ? px + 190 : px - 200, gFeUi.land ? py : py + 160, alpha);
    }
    else
        GlyphsAt(g, n, gFeUi.w * .8f, gFeUi.h * .78f, gFeUi.w * .8f, gFeUi.h * .78f, alpha);
    Card(STEP_LAUNCH, TX_GUIDE_LAUNCH, FeText(sBy == BY_KEYS ? TX_GUIDE_LAUNCH_KEYS : TX_GUIDE_LAUNCH_BUTTONS), NULL, 0,
         0, alpha, in);
}

static void BallMark(float alpha);

static void Flippers(float alpha, float in)
{
    float top = ZoneTop();

    BallMark(alpha);
    if (sBy == BY_TOUCH)
    {
        float w = gFeUi.w * .35f, h = gFeUi.h - top;

        Zone(0, top, w, h, alpha);
        Zone(gFeUi.w - w, top, w, h, alpha);
        Finger(w / 2, top + h / 2, 90, alpha);
        Finger(gFeUi.w - w / 2, top + h / 2, 90, alpha);
        Card(STEP_FLIPPERS, TX_GUIDE_FLIPPERS, FeText(TX_GUIDE_FLIPPERS_TOUCH), NULL, 0, 0, alpha, in);
        return;
    }
    for (int side = 0; side < 2; side++)
    {
        Glyph g[6];
        int n = InputGlyphs(side, g);
        float px, py, d = side == 0 ? -1.0f : 1.0f;

        if (!OnScreen(G.game.flipperX[side] + 24, G.game.flipperY + 24, &px, &py))
            px = gFeUi.w * (side == 0 ? .3f : .7f), py = gFeUi.h * .78f;
        GlyphsAt(g, n, px, py + 20, px + d * 110, py + 170, alpha);
    }
    Card(STEP_FLIPPERS, TX_GUIDE_FLIPPERS, FeText(sBy == BY_KEYS ? TX_GUIDE_FLIPPERS_KEYS : TX_GUIDE_FLIPPERS_BUTTONS),
         NULL, 0, 0, alpha, in);
}

static int BallPlace(void)
{
    float px, py;

    /* Portrait: the card under the ball when the ball is high. */
    return !gFeUi.land && OnScreen(G.game.ballX, G.game.ballY, &px, &py) && py < gFeUi.h * .45f ? 1 : 0;
}

static void BallMark(float alpha)
{
    float px, py;

    if (OnScreen(G.game.ballX, G.game.ballY, &px, &py))
        Mark(px, py, 40, alpha);
}

static void Nudge(float alpha, float in)
{
    Row rows[5];
    int count = 0;

    BallMark(alpha);
    if (sBy == BY_TOUCH)
    {
        float x = gFeUi.w / 2, y = ZoneTop() - (gFeUi.land ? 200 : 300);

        Finger(x, y, 90, alpha);
        Label(FeText(TX_GUIDE_TAP), x, y + 110, alpha);
        Card(STEP_NUDGE, TX_GUIDE_NUDGE, FeText(TX_GUIDE_NUDGE_TOUCH), NULL, 0, BallPlace(), alpha, in);
        return;
    }
    memset(rows, 0, sizeof(rows));
    rows[count].count = InputGlyphs(4, rows[count].glyphs);
    rows[count].text = FeText(TX_CONTROLS_NUDGE_UP), rows[count++].tried = -1;
    if (sBy == BY_PAD)
    {
        rows[count].glyphs[0] = (Glyph){G_STICK, 2, NULL}, rows[count].count = 1;
        rows[count].text = FeText(TX_GUIDE_NUDGE_SIDES), rows[count++].tried = -1;
    }
    /* The button setup's own nudges to the sides, when it has some that act. */
    for (int i = 2; i <= 3; i++)
        if (G.game.setup[i][0] != 0)
        {
            Row *r = &rows[count++];

            r->glyphs[r->count++] = (Glyph){G_GBA, G.game.setup[i][0], NULL};
            if (G.game.setup[i][1] != 0)
            {
                r->glyphs[r->count++] = (Glyph){G_WORD, 0, "+"};
                r->glyphs[r->count++] = (Glyph){G_GBA, G.game.setup[i][1], NULL};
            }
            r->text = FeText(i == 2 ? TX_CONTROLS_NUDGE_LEFT : TX_CONTROLS_NUDGE_RIGHT), r->tried = -1;
        }
    Card(STEP_NUDGE, TX_GUIDE_NUDGE, FeText(TX_GUIDE_NUDGE_BUTTONS), rows, count, BallPlace(), alpha, in);
}

static void Camera(float alpha, float in)
{
    Row rows[3];

    memset(rows, 0, sizeof(rows));
    for (int i = 0; i < 3; i++)
        rows[i].tried = G.tried[i];
    rows[0].text = FeText(TX_CONTROLS_LOOK), rows[1].text = FeText(TX_CONTROLS_ZOOM),
    rows[2].text = FeText(TX_CONTROLS_TILT);
    if (sBy == BY_TOUCH)
    {
        float x = gFeUi.w / 2, y = ZoneTop() - (gFeUi.land ? 260 : 420), d = gFeUi.land ? 150 : 200;

        /* Drag on one side of the middle, pinch on the other. */
        Finger(x - d, y, 70, alpha);
        Arrow(x - d, y - 60, x - d, y - 170, 60, FE_WHITE, alpha);
        Arrow(x - d, y + 60, x - d, y + 170, 60, FE_WHITE, alpha);
        for (int s = -1; s <= 1; s += 2)
        {
            FeUi_Disc(x + d + s * 40, y + s * 40, 30, FeUi_A(FE_WHITE, .9f));
            FeUi_Flush(FE_ID, alpha);
            Arrow(x + d + s * 70, y + s * 70, x + d + s * 150, y + s * 150, 55, FE_WHITE, alpha);
        }
        for (int i = 0; i < 3; i++)
        {
            rows[i].kind = i + 1;
            rows[i].sub = rows[i].text;
        }
        rows[0].text = FeText(TX_CONTROLS_FINGER_LOOK), rows[1].text = FeText(TX_CONTROLS_FINGER_ZOOM),
        rows[2].text = FeText(TX_CONTROLS_FINGER_TILT);
    }
    else if (sBy == BY_PAD)
    {
        rows[0].glyphs[0] = (Glyph){G_STICK, 1, NULL}, rows[0].count = 1;
        rows[1].glyphs[0] = (Glyph){G_GBA, KEY_L, NULL}, rows[1].glyphs[1] = (Glyph){G_WORD, 0, "/"};
        rows[1].glyphs[2] = (Glyph){G_GBA, KEY_R, NULL}, rows[1].count = 3;
        rows[2].glyphs[0] = (Glyph){G_DPAD, 0, NULL}, rows[2].count = 1;
    }
    else
    {
        rows[0].glyphs[0] = (Glyph){G_KEY, 0, NxPlatform_KeyLabel('R')};
        rows[0].glyphs[1] = (Glyph){G_KEY, 0, NxPlatform_KeyLabel('F')}, rows[0].count = 2;
        rows[1].glyphs[0] = (Glyph){G_KEY, 0, NxPlatform_KeyLabel('Q')};
        rows[1].glyphs[1] = (Glyph){G_KEY, 0, NxPlatform_KeyLabel('W')}, rows[1].count = 2;
        rows[2].glyphs[0] = (Glyph){G_UP, 0, ""}, rows[2].glyphs[1] = (Glyph){G_DOWN, 0, ""}, rows[2].count = 2;
    }
    Card(STEP_CAMERA, TX_GUIDE_CAMERA, FeText(TX_GUIDE_CAMERA_TEXT), rows, 3, 1, alpha, in);
}

void FeGuide_Draw(NxGfxTexture *out, int width, int height)
{
    float unit = fminf((float)width, (float)height) / 1080.0f, alpha, in;
    int step;

    G.clock += 1 / 60.0f;
    G.skipShown = false;
    G.unit = unit;
    /* (Nor over the game's pause as a step's card leaves for it.) */
    if (!G.inGame || (!G.showing && (G.clock - G.outT > .25f || FeBoard_Showing())) || FeOptions_IsOpen())
        return;
    step = G.showing ? G.step : G.outStep;
    alpha = G.showing ? FeUi_Clamp01((G.clock - G.inT) / .25f) : 1 - FeUi_Clamp01((G.clock - G.outT) / .2f);
    in = gNxSettings.reduceMotion ? 1 : FeUi_OutCubic(FeUi_Clamp01((G.clock - G.inT) / .35f));
    FeDraw_BeginOver(out, width, height, width / unit, height / unit);
    FeUi_BeginFrame(width / unit, height / unit, unit, G.clock, G.game.field);
    sBy = FeUi_ByTouch() ? BY_TOUCH : NxPlatform_KeyboardLeads() ? BY_KEYS : BY_PAD;
    if (G.holding || (!G.showing && step != STEP_LAUNCH))
    {
        FeDraw_Fill(0.02f, 0.04f, 0.10f, 0.32f * alpha);
        PausedTag(alpha);
    }
    switch (step)
    {
    case STEP_LAUNCH:
        Launch(alpha, in);
        break;
    case STEP_FLIPPERS:
        Flippers(alpha, in);
        break;
    case STEP_NUDGE:
        Nudge(alpha, in);
        break;
    case STEP_CAMERA:
        Camera(alpha, in);
        break;
    default:
        break;
    }
}
