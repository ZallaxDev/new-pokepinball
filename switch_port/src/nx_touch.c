/*
 * Touch controls (nx_touch.h): fingers to keys, camera moves and taps on
 * the menus, and the buttons drawn for them. Platform code: no game headers;
 * what the game is doing comes from the bridge (NxPlatform_InputContext,
 * NxFrontend_MenuState) and the frontend (FeIntro_Active, FeMenu_HitTest).
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "fe_addon.h"
#include "fe_intro.h"
#include "fe_menu.h"
#include "fe_collection.h"
#include "fe_dex_gb.h"
#include "fe_draw.h"
#include "fe_unlock.h"
#include "fe_first_run.h"
#include "fe_update.h"
#include "fe_quit.h"
#include "fe_guide.h"
#include "fe_options.h"
#include "fe_board.h"
#include "fe_ui.h"
#include "nx_classic.h"
#include "nx_platform.h"
#include "nx_settings.h"
#include "nx_table.h"
#include "nx_touch.h"

/* NxPlatform_Keys' bits (GBA KEYINPUT order, then the port's own). */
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
    KEY_ZL = 1 << 12,
    KEY_ZR = 1 << 13,
};

/* What a finger does, decided where it went down. */
enum
{
    ROLE_NONE,
    ROLE_BUTTON,       /* on the pause button: acts when lifted on it */
    ROLE_FLIPPER_LEFT, /* held: that flipper */
    ROLE_FLIPPER_RIGHT,
    ROLE_CENTRE, /* a board's middle: a tap nudges, a drag moves the camera */
    ROLE_PAD,    /* the on-screen pad: whatever it is over */
    ROLE_CLASSIC, /* a classic game's buttons: the one it is over */
    ROLE_TAP,    /* the intro, the menus: a tap on lifting */
    ROLE_MENU,   /* the options screen (FeOptions_Touch) */
    ROLE_BOARD_UI, /* a screen over the board (FeBoard_Touch) */
    ROLE_ADDON,    /* FeAddon_Touch took it */
    ROLE_GUIDE,    /* the first game's guide's skip button: acts when lifted on it */
};

enum
{
    BUTTON_NONE,
    BUTTON_PAUSE,
};

#define MAX_FINGERS 10

typedef struct
{
    bool down;
    int64_t id;
    int role, button;
    float x, y, startX, startY, lastX, lastY;
    uint32_t startFrame;
    bool moved; /* past the tap distance */
    uint16_t padKeys;
    int dragFrom; /* a list dragged: its selection when the finger went down */
} Finger;

static Finger sFingers[MAX_FINGERS];
static int sWidth = 1280, sHeight = 720;
static float sPpi = 160;
static uint32_t sFrame;
static float sPinchDistance, sPinchMidY; /* two fingers on a board's middle */

/* Presses made from taps: each held a few frames, then a gap, so the game
 * sees every one as new. */
#define PULSE_HOLD 3
#define PULSE_GAP 3
static uint16_t sQueue[8];
static unsigned sQueueCount, sPulseFrames;
static unsigned sPadFrames; /* the pad has been wanted for these */
static unsigned sClassicFrames; /* and a classic game's buttons */

/* A tap on the remastered menus: what was tapped is marked and chosen as
 * soon as the screen takes it (the high scores' pages turn by their keys). */
static struct
{
    int kind, index; /* FE_HIT_*; FE_HIT_NONE when idle */
    uint32_t frames;
} sGoal;

/* ── Layout ───────────────────────────────────────────────────────────── */

static float MinSide(void)
{
    return (float)(sWidth < sHeight ? sWidth : sHeight);
}

/* The pause button: about a quarter inch, small below the table. */
static float ButtonSize(void)
{
    float s = 0.26f * sPpi, m = MinSide();
    return fminf(fmaxf(s, 0.06f * m), 0.11f * m);
}

/* At the bottom centre, between the flippers' zones, below the drain: a
 * little above the edge, where a swipe brings up the system's bar. (The
 * options are in the pause menu.) */
static void ButtonPlace(int button, float *cx, float *cy)
{
    float s = ButtonSize(), margin = fmaxf(s * 0.35f, 0.2f * sPpi);

    (void)button;
    *cx = sWidth / 2.0f;
    *cy = sHeight - margin - s / 2;
    {
        /* Held like a book: not on the fold. */
        float middle, half;

        if (NxFold_Upright(&middle, &half) && fabsf(*cx - middle) < half + s)
            *cx = middle + half + s;
    }
}

/* Nothing in a corner now: what made room for the buttons stays where it
 * would be without them. */
void NxTouch_CornerSize(float *width, float *height)
{
    *width = *height = 0;
}

static int Context(void)
{
    return NxPlatform_InputContext();
}

static bool OnBoard(void)
{
    return Context() == NX_INPUT_BOARD;
}

/* The menus, and an add-on's screen, that take taps on their own drawing (no pad). */
static bool OnRemasteredScreen(void)
{
    FeMenuState st;

    if (Context() != NX_INPUT_SCREEN)
        return false;
    return FeFirstRun_Active() || FeIntro_Active() || NxFrontend_DemoShown() || FeAddon_IsOpen()
           || NxFrontend_MenuState(&st);
}

/* A classic game: the original's keys its screen waits for now (0: none, the
 * ball is being played). */
static uint16_t ClassicButtons(void)
{
    return gNxClassic && !FeOptions_IsOpen() && Context() != NX_INPUT_SCREEN ? NxClassic_Buttons() : 0;
}

static bool ShowsPad(void)
{
    return !NxFold_Deck(NULL) && !FeOptions_IsOpen() && !FeBoard_TakesTouch()
           && (Context() == NX_INPUT_PAUSED || (Context() == NX_INPUT_SCREEN && !OnRemasteredScreen()));
}

#ifdef NX_PHONE
#define FINGER_FIRST true
#else
#define FINGER_FIRST false /* a PC has a keyboard, the Switch its pads */
#endif
static bool sLeads = FINGER_FIRST;

/* On a board, playing. Not while paused (the menu has its own way back),
 * nor over a screen with buttons of its own along the bottom (the shop,
 * the evolution, a classic game's pad): they take its place. A phone or
 * Switch shows it only while the finger leads: a tap brings it, a button
 * takes it away, as the menus' own glyphs change (a Switch is played with
 * its Joy-Cons until the screen is touched). A PC with touch on keeps it. */
#if defined(NX_PHONE) || defined(__SWITCH__)
#define PAUSE_FOLLOWS_LEAD true
#else
#define PAUSE_FOLLOWS_LEAD false
#endif
static bool ShowsPause(void)
{
    return !NxFold_Deck(NULL) && Context() == NX_INPUT_BOARD && !FeBoard_TakesTouch() && ClassicButtons() == 0
           && (sLeads || !PAUSE_FOLLOWS_LEAD);
}

static int ButtonAt(float x, float y)
{
    float r = ButtonSize() * 0.75f;

    float cx, cy;

    if (!ShowsPause())
        return BUTTON_NONE;
    ButtonPlace(BUTTON_PAUSE, &cx, &cy);
    return hypotf(x - cx, y - cy) < r ? BUTTON_PAUSE : BUTTON_NONE;
}

/* The pad: a D-pad bottom left, A and B bottom right, START and SELECT
 * between them. Sizes in inches, kept on the screen. */
typedef struct
{
    float dx, dy, dr;           /* D-pad centre and radius */
    float ax, ay, bx, by, br;   /* A, B centres and radius */
    float sx, sy, ex, ey, pw, ph; /* START, SELECT centres, pill size */
} PadLayout;

static PadLayout Pad(void)
{
    PadLayout p;
    float m = MinSide(), dr = fminf(0.55f * sPpi, 0.2f * m), br = fminf(0.26f * sPpi, 0.085f * m);
    float edge = 0.04f * m;

    p.dr = dr;
    p.dx = edge + dr, p.dy = sHeight - edge - dr;
    p.br = br;
    p.ax = sWidth - edge - br, p.ay = sHeight - edge - dr - br * 0.6f;
    p.bx = p.ax - br * 2.3f, p.by = p.ay + br * 1.2f;
    p.pw = br * 2.2f, p.ph = br * 0.9f;
    p.sx = sWidth / 2 + p.pw * 0.7f, p.sy = sHeight - edge - p.ph / 2;
    p.ex = sWidth / 2 - p.pw * 0.7f, p.ey = p.sy;
    return p;
}

static uint16_t PadKeysAt(float x, float y)
{
    PadLayout p = Pad();
    float dx = x - p.dx, dy = y - p.dy, d = hypotf(dx, dy);
    uint16_t keys = 0;

    if (d < p.dr * 1.25f && d > p.dr * 0.18f)
    {
        /* Eight ways: a diagonal holds both of its directions. */
        float a = atan2f(dy, dx) * (180 / 3.14159265f); /* 0 right, 90 down */
        if (a > -67.5f && a < 67.5f)
            keys |= KEY_RIGHT;
        if (a > 112.5f || a < -112.5f)
            keys |= KEY_LEFT;
        if (a > 22.5f && a < 157.5f)
            keys |= KEY_DOWN;
        if (a < -22.5f && a > -157.5f)
            keys |= KEY_UP;
        return keys;
    }
    if (hypotf(x - p.ax, y - p.ay) < p.br * 1.3f)
        return KEY_A;
    if (hypotf(x - p.bx, y - p.by) < p.br * 1.3f)
        return KEY_B;
    if (fabsf(x - p.sx) < p.pw * 0.6f && fabsf(y - p.sy) < p.ph * 1.2f)
        return KEY_START;
    if (fabsf(x - p.ex) < p.pw * 0.6f && fabsf(y - p.ey) < p.ph * 1.2f)
        return KEY_SELECT;
    return 0;
}

/* A classic game's buttons, over the filling where there is some: the D-pad
 * in the bottom left corner, A and B in the right one. With left and right
 * alone, as in the shop, the cross is laid as low as it can be. */
typedef struct
{
    float dx, dy, arm;          /* the cross: its centre, half its length */
    float ax, ay, bx, by, r;    /* A, B */
} ClassicLayout;

static ClassicLayout ClassicPad(uint16_t buttons)
{
    ClassicLayout p;
    float m = MinSide(), edge = 0.045f * m;
    bool flat = !(buttons & (KEY_UP | KEY_DOWN));

    p.arm = fminf(0.5f * sPpi, 0.17f * m);
    /* Upright, the cross goes in what is left below the table: not over the
     * score, unless it would be too small for a thumb. */
    if (!flat && sHeight > sWidth)
        p.arm = fminf(p.arm, fmaxf((NxClassic_Below() - 1.4f * edge) / 2, 0.12f * m));
    p.r = fminf(0.24f * sPpi, 0.08f * m);
    p.dx = edge + p.arm, p.dy = sHeight - edge - (flat ? p.r : p.arm);
    p.ax = sWidth - edge - p.r, p.ay = sHeight - edge - p.r * (flat ? 1 : 1.6f);
    if (buttons & KEY_B && flat)
        p.ay -= p.r * 0.5f;
    p.bx = p.ax - p.r * 2.4f, p.by = p.ay + p.r * 0.5f;
    return p;
}

static uint16_t ClassicKeysAt(float x, float y)
{
    uint16_t buttons = ClassicButtons(), keys = 0;
    ClassicLayout p = ClassicPad(buttons);
    float dx = x - p.dx, dy = y - p.dy;

    if (buttons == KEY_A) /* the only thing to do: a tap anywhere */
        return KEY_A;
    if (fabsf(dx) < p.arm * 1.3f && fabsf(dy) < p.arm * 1.3f && hypotf(dx, dy) > p.arm * 0.15f)
    {
        /* One way at a time: the original's screens have no diagonals. */
        bool across = fabsf(dx) > fabsf(dy);

        if (!(buttons & (KEY_UP | KEY_DOWN)))
            across = true;
        else if (!(buttons & (KEY_LEFT | KEY_RIGHT)))
            across = false;
        keys = across ? dx < 0 ? KEY_LEFT : KEY_RIGHT : dy < 0 ? KEY_UP : KEY_DOWN;
    }
    else if (hypotf(x - p.ax, y - p.ay) < p.r * 1.2f)
        keys = KEY_A;
    else if (hypotf(x - p.bx, y - p.by) < p.r * 1.2f)
        keys = KEY_B;
    return keys & buttons;
}

static void StepNudgeLights(void);

/* ── Fingers ──────────────────────────────────────────────────────────── */

/* A controller is connected (Android: the count of real ones). */
static bool sPadConnected;

bool NxTouch_Optional(void)
{
#ifdef NX_PHONE
    return sPadConnected; /* the finger alone: turning it off leaves nothing */
#else
    return true; /* a PC has a keyboard, the Switch its pads */
#endif
}

/* A docked Switch has none: the TV is not a touch screen. */
static bool sHasScreen = true;

void NxTouch_SetHasScreen(bool hasScreen)
{
    if (hasScreen == sHasScreen)
        return;
    sHasScreen = hasScreen;
    if (!hasScreen)
    {
        NxTouch_Reset();  /* a finger held while it went into the dock */
        sLeads = false; /* the menus show the controller's buttons again */
    }
}

bool NxTouch_Enabled(void)
{
    return sHasScreen && (gNxSettings.touch != 0 || !NxTouch_Optional());
}

bool NxTouch_Leads(void)
{
    return NxTouch_Enabled() && sLeads;
}

void NxTouch_OtherInput(void)
{
    sLeads = false;
}

void NxTouch_PadArrived(void)
{
    sLeads = false;
    sPadConnected = true;
}

void NxTouch_PadsGone(void)
{
    sLeads = FINGER_FIRST;
    sPadConnected = false;
}

void NxTouch_SetScreen(int width, int height, float pixelsPerInch)
{
    if (width > 0 && height > 0)
        sWidth = width, sHeight = height;
    if (pixelsPerInch > 20)
        sPpi = pixelsPerInch;
}

static void Pulse(uint16_t keys)
{
    if (keys == 0)
        return;
    if (sQueueCount < sizeof(sQueue) / sizeof(sQueue[0]))
        sQueue[sQueueCount++] = keys;
}

static Finger *Find(int64_t id)
{
    for (int i = 0; i < MAX_FINGERS; i++)
        if (sFingers[i].down && sFingers[i].id == id)
            return &sFingers[i];
    return NULL;
}

static int CountRole(int role, Finger **first, Finger **second)
{
    int n = 0;

    for (int i = 0; i < MAX_FINGERS; i++)
        if (sFingers[i].down && sFingers[i].role == role)
        {
            if (n == 0 && first)
                *first = &sFingers[i];
            if (n == 1 && second)
                *second = &sFingers[i];
            n++;
        }
    return n;
}

static void StartPinch(void)
{
    Finger *a = NULL, *b = NULL;

    if (CountRole(ROLE_CENTRE, &a, &b) >= 2)
    {
        sPinchDistance = hypotf(a->x - b->x, a->y - b->y);
        sPinchMidY = (a->y + b->y) / 2;
    }
}

/* Where the flippers' zones start: only the bottom of the screen's sides,
 * the rest being the camera's. */
static float FlipperTop(void)
{
    return NxTouch_FlipperTop((float)sWidth, (float)sHeight);
}

/* The part of the width (nx_touch.h): -1 the left side, 1 the right, 0 the
 * middle. */
static int SideAt(float x)
{
    return x < sWidth * NX_TOUCH_SIDE ? -1 : x > sWidth * (1 - NX_TOUCH_SIDE) ? 1 : 0;
}

/* A finger on one of the port's own screens over the game. */
static void MenuTouch(int phase, float x, float y)
{
    if (FeUnlock_Active())
        FeUnlock_Touch(phase, x, y);
    else if (FeCollection_IsOpen())
        FeCollection_Touch(phase, x, y);
    else
        FeOptions_Touch(phase, x, y);
}

static int RoleAt(Finger *f)
{
    float x = f->x, y = f->y;

    /* (Also over a board: the one an import takes its pictures from, unseen.) */
    if (FeNews_IsOpen())
        FeNews_Wheel(0); /* a list going by itself stops */
    if (FeFirstRun_Active() || FeUpdate_IsOpen() || FeQuit_IsOpen())
        return ROLE_TAP;
    if (!FeUnlock_Active() && FeAddon_Touch(NX_TOUCH_DOWN, x, y))
        return ROLE_ADDON;
    if (FeOptions_IsOpen() || FeCollection_IsOpen() || FeUnlock_Active())
        return ROLE_MENU;
    if ((f->button = ButtonAt(x, y)) != BUTTON_NONE)
        return ROLE_BUTTON;
    if (OnBoard() && FeGuide_SkipAt(x, y))
        return ROLE_GUIDE;
    if ((OnBoard() || Context() == NX_INPUT_PAUSED) && FeBoard_TakesTouch())
        return ROLE_BOARD_UI;
    if (ClassicButtons() != 0)
        return ROLE_CLASSIC;
    if (OnBoard())
    {
        if (y > FlipperTop() && SideAt(x) < 0)
            return ROLE_FLIPPER_LEFT;
        if (y > FlipperTop() && SideAt(x) > 0)
            return ROLE_FLIPPER_RIGHT;
        return ROLE_CENTRE;
    }
    if (ShowsPad())
        return ROLE_PAD;
    return ROLE_TAP;
}

/* A tap on the remastered menus: what it means where it landed. */
static void MenuTap(float x, float y)
{
    FeMenuState st;
    FeMenuHit hit;

    if (FeFirstRun_Active() || FeUpdate_IsOpen() || FeQuit_IsOpen())
    {
        hit = FeUi_HitTest(x, y);
        if (hit.kind == FE_HIT_BUTTON && (hit.index == FE_BTN_A || hit.index == FE_BTN_B))
            Pulse(hit.index == FE_BTN_A ? KEY_A : KEY_B);
        else if (hit.kind == FE_HIT_ROW && FeLanguage_Active())
            FeLanguage_Pick(hit.index);
        else if (hit.kind == FE_HIT_ROW && FeRom_Active())
            FeRom_Pick(hit.index);
        return;
    }
    if (FeIntro_Active() || NxFrontend_DemoShown())
    {
        Pulse(KEY_A);
        return;
    }
    if (!NxFrontend_MenuState(&st))
        return;
    hit = FeMenu_HitTest(x, y);
    if (st.screen == FE_MENU_TITLE && st.subState <= FE_TITLE_WAIT_START)
    {
        /* PRESS START (and the logo still building: it skips ahead). */
        Pulse(KEY_START);
        return;
    }
    if (hit.kind == FE_HIT_A || hit.kind == FE_HIT_B)
    {
        Pulse(hit.kind == FE_HIT_A ? KEY_A : KEY_B);
        return;
    }
    if (hit.kind == FE_HIT_BUTTON)
    {
        /* A prompt or a dialog's answer: its key (the D-pad's left and
         * right ones turn the page, as the screen's L / R do). */
        static const uint16_t kKeys[] = {KEY_A, KEY_B, 0, 0, KEY_L, KEY_R, KEY_START};
        uint16_t key = hit.index >= 0 && hit.index < (int)(sizeof(kKeys) / sizeof(kKeys[0])) ? kKeys[hit.index] : 0;

        if (hit.index == FE_BTN_LEFTRIGHT && st.screen == FE_MENU_SCORES)
            key = st.hs.scroll >= .5f ? KEY_LEFT : KEY_RIGHT;
        if (key != 0)
            Pulse(key);
        return;
    }
    if (hit.kind == FE_HIT_ROW && st.screen == FE_MENU_POKEDEX)
    {
        /* A Pokédex row: chosen at once; the chosen one again opens it. */
        if (hit.index == st.dex.selected)
            Pulse(KEY_A);
        else
            NxFrontend_DexSelect(hit.index);
        return;
    }
    if (hit.kind == FE_HIT_TAB && st.screen == FE_MENU_POKEDEX)
    {
        NxFrontend_DexCollection(hit.index);
        return;
    }
    if (hit.kind != FE_HIT_NONE)
        sGoal.kind = hit.kind, sGoal.index = hit.index, sGoal.frames = 0;
}

/* A step towards a high score screen goal (0: the goal is reached or gone). */
static uint16_t ScoresGoal(const FeMenuState *st)
{
    enum { HS_BROWSE = 3, HS_NAME = 4 };
    int page = st->hs.scroll >= .5f;

    if (st->screen != FE_MENU_SCORES)
        return 0;
    switch (sGoal.kind)
    {
    case FE_HIT_TAB:
        if (st->subState != HS_BROWSE || st->hs.popup >= 0)
            return 0;
        if (st->hs.scroll > 0 && st->hs.scroll < 1)
            return 0xffff; /* sliding: wait */
        return sGoal.index > page ? KEY_RIGHT : sGoal.index < page ? KEY_LEFT : 0;
    case FE_HIT_SLOT:
        if (st->subState != HS_NAME)
            return 0;
        NxFrontend_SetNameSlot(sGoal.index);
        return 0;
    case FE_HIT_KEY:
        if (st->subState != HS_NAME)
            return 0;
        if (sGoal.index == -1)
        {
            sGoal.kind = FE_HIT_NONE; /* one step back */
            return KEY_B;
        }
        if (sGoal.index == -2)
            return KEY_A; /* each letter taken until the name is saved */
        if (st->hs.nameChar != sGoal.index)
        {
            NxFrontend_SetNameChar(sGoal.index);
            return 0xffff; /* seen set next frame */
        }
        /* The letter is set: on to the next slot; the last one waits for OK. */
        if (st->hs.nameIndex < 3)
        {
            sGoal.kind = FE_HIT_NONE;
            return KEY_RIGHT;
        }
        return 0;
    default:
        return 0;
    }
}

/* A finger dragged over the Pokédex's list moves the selection with it,
 * one entry a row's height (the list follows the selection). */
static void DragList(Finger *f)
{
    FeMenuState st;
    float row = 84 * FeMenu_Unit();
    int to;

    if (FeNews_IsOpen())
    {
        if (f->moved)
            FeNews_Drag((f->y - f->startY) / gFeUi.unit, f->dragFrom < 0), f->dragFrom = 0;
        return;
    }
    if (f->moved && FeRom_Active())
    {
        FeRom_Drag((f->y - f->startY) / gFeUi.unit, f->dragFrom < 0);
        f->dragFrom = 0;
        return;
    }
    if (!f->moved || row <= 0 || !NxFrontend_MenuState(&st) || st.screen != FE_MENU_POKEDEX || st.dex.detail)
        return;
    if (f->dragFrom < 0)
    {
        FeMenuHit hit = FeMenu_HitTest(f->startX, f->startY);

        if (hit.kind != FE_HIT_ROW)
        {
            f->dragFrom = -2; /* not on the list: nothing */
            return;
        }
        f->dragFrom = st.dex.selected;
    }
    if (f->dragFrom == -2)
        return;
    to = f->dragFrom - (int)lroundf((f->y - f->startY) / row);
    to = to < 0 ? 0 : to >= st.dex.count ? st.dex.count - 1 : to;
    if (to != st.dex.selected)
        NxFrontend_DexSelect(to);
}

/* One step towards the menu's goal, when no press is under way. */
static void StepGoal(void)
{
    FeMenuState st;
    uint16_t key = 0;

    if (sGoal.kind == FE_HIT_NONE || sQueueCount > 0 || sPulseFrames > 0)
        return;
    if (++sGoal.frames > 240 || !NxFrontend_MenuState(&st))
    {
        sGoal.kind = FE_HIT_NONE;
        return;
    }
    switch (sGoal.kind)
    {
    case FE_HIT_ITEM:
        if (st.screen != FE_MENU_TITLE)
            break;
        if (st.subState != FE_TITLE_MENU_INPUT && st.subState != FE_TITLE_MENU_INPUT_SAVED)
            return; /* still opening: wait */
        /* Straight to it, however far: no steps, no moving sounds. */
        NxFrontend_TitleSelect(sGoal.index);
        FeMenu_CursorJump();
        key = KEY_A;
        break;
    case FE_HIT_CARD:
        if (st.screen != FE_MENU_FIELD_SELECT || sGoal.index / 2 != st.page) /* (one on its way out) */
            break;
        if (st.fieldState != FE_FIELD_CHOOSE && st.fieldState != FE_FIELD_BALL_SPEED)
            return;
        /* With the drawer out, the chosen card confirms and the other one
         * takes the drawer. */
        NxFrontend_SelectField(sGoal.index);
        key = KEY_A;
        break;
    case FE_HIT_TAB:
    case FE_HIT_SLOT:
    case FE_HIT_KEY:
    {
        uint16_t step = ScoresGoal(&st);

        if (step == 0xffff)
            return;
        if (step == 0)
        {
            sGoal.kind = FE_HIT_NONE;
            return;
        }
        Pulse(step);
        return;
    }
    case FE_HIT_MODE:
        if (st.screen == FE_MENU_FIELD_SELECT && st.fieldState != FE_FIELD_CONFIRMED && gNxSettings.classic != sGoal.index)
            key = KEY_DOWN;
        break;
    case FE_HIT_PAGE:
        if (st.screen == FE_MENU_FIELD_SELECT)
            NxFrontend_SelectPage(sGoal.index);
        break;
    case FE_HIT_SPEED:
        if (st.screen != FE_MENU_FIELD_SELECT || st.fieldState != FE_FIELD_BALL_SPEED)
            break;
        NxFrontend_SelectSpeed(sGoal.index);
        key = KEY_A;
        break;
    default:
        break;
    }
    if (key == 0)
    {
        sGoal.kind = FE_HIT_NONE;
        return;
    }
    Pulse(key);
    if (key == KEY_A)
        sGoal.kind = FE_HIT_NONE;
}

static void Lifted(Finger *f)
{
    bool tap = !f->moved && sFrame - f->startFrame < 30;

    switch (f->role)
    {
    case ROLE_BUTTON:
        if (ButtonAt(f->x, f->y) == f->button)
            Pulse(KEY_START);
        break;
    case ROLE_GUIDE:
        if (FeGuide_SkipAt(f->x, f->y))
            FeGuide_Skip();
        break;
    case ROLE_CENTRE:
        /* A quick tap that did not move: a nudge, by where it went down. The
         * sides' are the port's own keys and the middle's B (the game's
         * L+R): whatever the button setup (nx_buttons_bridge.c). */
        if (tap)
        {
            int side = SideAt(f->startX);

            Pulse(side < 0 ? NX_KEY_STICK_LEFT : side > 0 ? NX_KEY_STICK_RIGHT : KEY_B);
        }
        break;
    case ROLE_TAP:
        if (tap)
            MenuTap(f->x, f->y);
        else if (FeNews_IsOpen())
            FeNews_LetGo();
        break;
    case ROLE_MENU:
        MenuTouch(2, f->x, f->y);
        break;
    case ROLE_ADDON:
        FeAddon_Touch(NX_TOUCH_UP, f->x, f->y);
        break;
    case ROLE_BOARD_UI:
    {
        uint16_t keys[16];
        int n = FeBoard_Touch(2, f->x, f->y, keys, 16);

        for (int i = 0; i < n; i++)
            Pulse(keys[i]);
        break;
    }
    default:
        break;
    }
    f->down = false;
    StartPinch();
}

void NxTouch_Finger(int64_t id, int phase, float x, float y)
{
    Finger *f = Find(id);
    float tapDistance = fmaxf(0.08f * sPpi, 0.02f * MinSide());

    /* (The first run's screens answer whatever the setting, still unknown.) */
    if (!NxTouch_Enabled() && !FeFirstRun_Active())
        return;
    if (phase == NX_TOUCH_DOWN)
    {
        if (f == NULL)
            for (int i = 0; i < MAX_FINGERS && f == NULL; i++)
                if (!sFingers[i].down)
                    f = &sFingers[i];
        if (f == NULL)
            return;
        memset(f, 0, sizeof(*f));
        f->down = true, f->id = id;
        f->x = f->startX = f->lastX = x, f->y = f->startY = f->lastY = y;
        f->startFrame = sFrame;
        f->role = RoleAt(f);
        if (f->role == ROLE_PAD)
            f->padKeys = PadKeysAt(x, y);
        if (f->role == ROLE_CLASSIC)
            f->padKeys = ClassicKeysAt(x, y);
        if (f->role == ROLE_MENU)
            MenuTouch(0, x, y);
        if (f->role == ROLE_BOARD_UI)
            FeBoard_Touch(0, x, y, NULL, 0);
        f->dragFrom = -1;
        /* The intro skips as soon as it is touched, and the title's
         * demonstration ends. */
        if (f->role == ROLE_TAP && (FeIntro_Active() || NxFrontend_DemoShown()))
        {
            Pulse(KEY_A);
            f->role = ROLE_NONE;
        }
        StartPinch();
        return;
    }
    if (f == NULL)
        return;
    f->lastX = f->x, f->lastY = f->y;
    f->x = x, f->y = y;
    if (hypotf(x - f->startX, y - f->startY) > tapDistance)
        f->moved = true;
    if (phase == NX_TOUCH_UP)
    {
        Lifted(f);
        /* Only now: the screens change with it, and this tap was aimed at
         * what they showed. */
        sLeads = true;
        return;
    }
    switch (f->role)
    {
    case ROLE_PAD:
        f->padKeys = PadKeysAt(x, y);
        break;
    case ROLE_CLASSIC:
        /* The thumb slides from left to right on the cross, not off it. */
        f->padKeys = ClassicKeysAt(x, y);
        break;
    case ROLE_MENU:
        MenuTouch(1, x, y);
        break;
    case ROLE_ADDON:
        FeAddon_Touch(NX_TOUCH_MOVE, x, y);
        break;
    case ROLE_BOARD_UI:
        FeBoard_Touch(1, x, y, NULL, 0);
        break;
    case ROLE_TAP:
        DragList(f);
        break;
    case ROLE_CENTRE:
        if (!OnBoard() || !f->moved || gNxClassic) /* the classic camera is the game's */
            break;
        {
            Finger *a = NULL, *b = NULL;
            int n = CountRole(ROLE_CENTRE, &a, &b);

            if (n == 1)
            {
                /* Dragging the table down looks further up it. */
                NxTable_AdjustLook(-(y - f->lastY) / sHeight * 2.2f);
            }
            else if (n >= 2 && a != NULL && b != NULL)
            {
                float d = hypotf(a->x - b->x, a->y - b->y), mid = (a->y + b->y) / 2;

                if (sPinchDistance > 1 && d > 1)
                    NxTable_AdjustZoom(d / sPinchDistance);
                /* Both fingers up: a lower, longer view (as map apps tilt). */
                NxTable_AdjustPitch(-(mid - sPinchMidY) / sHeight * 70);
                sPinchDistance = d, sPinchMidY = mid;
            }
        }
        break;
    default:
        break;
    }
}

/* ── The deck (a screen half folded) ──────────────────────────────────── */

/* What is under a finger there. Nudges and the pause act when touched, as
 * buttons do; the flippers and the pad while held. */
enum
{
    DECK_NONE,
    DECK_FLIPPER_LEFT,
    DECK_FLIPPER_RIGHT,
    DECK_NUDGE_LEFT,
    DECK_NUDGE_UP,
    DECK_NUDGE_RIGHT,
    DECK_PAUSE,
    DECK_PAD, /* `keys` */
};

typedef struct
{
    float w, h, ppi, edge;
    /* A board's. */
    float flipperW, flipperTop, nudgeR, nudgeY, nudgeX, pauseR, pauseY;
    /* The pad's: the cross, A and B, START and SELECT. */
    float dx, dy, dr, ax, ay, bx, by, br, pw, ph, sx, ex, sy;
} DeckLayout;

static DeckLayout Deck(float w, float h, float ppi)
{
    DeckLayout d = {.w = w, .h = h, .ppi = ppi};
    float m = w < h ? w : h, inch = ppi > 20 ? ppi : 460;

    d.edge = 0.05f * m;
    /* The nudges in a row along the fold, out of the resting thumbs' way. */
    d.nudgeR = fminf(0.23f * inch, 0.085f * m);
    d.nudgeY = d.edge + d.nudgeR;
    d.nudgeX = fminf(0.9f * inch, 0.24f * w);
    d.flipperTop = d.nudgeY + d.nudgeR + d.edge;
    d.flipperW = 0.38f * w;
    d.pauseR = fminf(0.2f * inch, 0.075f * m);
    d.pauseY = (d.flipperTop + h) / 2;
    d.dr = fminf(0.62f * inch, 0.27f * m);
    d.br = fminf(0.30f * inch, 0.115f * m);
    d.dx = d.edge * 1.6f + d.dr, d.dy = h * 0.50f;
    d.ax = w - d.edge * 1.6f - d.br, d.ay = h * 0.50f - d.br * 0.65f;
    d.bx = d.ax - d.br * 2.35f, d.by = d.ay + d.br * 1.3f;
    d.pw = d.br * 2.1f, d.ph = d.br * 0.85f;
    d.sx = w / 2 + d.pw * 0.65f, d.ex = w / 2 - d.pw * 0.65f;
    d.sy = h - d.edge - fmaxf(d.ph / 2, 0.12f * inch);
    return d;
}

static struct
{
    bool down;
    int64_t id;
    int role;
    uint16_t keys;
    bool board; /* it went down on a board */
} sDeckFingers[MAX_FINGERS];

/* A board being played: the deck has the flippers. */
static bool DeckOnBoard(void)
{
    return OnBoard() && !FeOptions_IsOpen() && !FeCollection_IsOpen() && !FeUnlock_Active() && !FeUpdate_IsOpen()
           && !FeBoard_TakesTouch() && ClassicButtons() == 0;
}

static uint16_t DeckPadKeys(const DeckLayout *d, float x, float y)
{
    float dx = x - d->dx, dy = y - d->dy, far = hypotf(dx, dy);
    uint16_t keys = 0;

    if (far < d->dr * 1.35f)
    {
        float a = atan2f(dy, dx) * (180 / 3.14159265f); /* 0 right, 90 down */

        if (far < d->dr * 0.2f)
            return 0;
        /* A menu has no diagonals: the way it leans most. */
        keys = a > -45 && a <= 45 ? KEY_RIGHT : a > 45 && a <= 135 ? KEY_DOWN : a > -135 && a <= -45 ? KEY_UP : KEY_LEFT;
        return keys;
    }
    if (hypotf(x - d->ax, y - d->ay) < d->br * 1.25f)
        return KEY_A;
    if (hypotf(x - d->bx, y - d->by) < d->br * 1.25f)
        return KEY_B;
    if (fabsf(y - d->sy) < d->ph * 1.3f && fabsf(x - d->sx) < d->pw * 0.6f)
        return KEY_START;
    if (fabsf(y - d->sy) < d->ph * 1.3f && fabsf(x - d->ex) < d->pw * 0.6f)
        return KEY_SELECT;
    return 0;
}

static int DeckBoardRole(const DeckLayout *d, float x, float y)
{
    if (y < d->flipperTop)
    {
        float reach = d->nudgeR * 1.6f;

        if (fabsf(y - d->nudgeY) > reach)
            return DECK_NONE;
        for (int i = -1; i <= 1; i++)
            if (fabsf(x - (d->w / 2 + i * d->nudgeX)) < reach)
                return DECK_NUDGE_UP + i;
        return DECK_NONE;
    }
    if (hypotf(x - d->w / 2, y - d->pauseY) < d->pauseR * 1.5f)
        return DECK_PAUSE;
    return x < d->w / 2 ? DECK_FLIPPER_LEFT : DECK_FLIPPER_RIGHT;
}

bool NxTouch_DeckFinger(int64_t id, int phase, float x, float y, int width, int height, float ppi)
{
    DeckLayout d = Deck((float)width, (float)height, ppi);
    int at = -1, free_ = -1;

    if (!NxTouch_Enabled() && !FeFirstRun_Active())
        return false;
    for (int i = 0; i < MAX_FINGERS; i++)
        if (sDeckFingers[i].down && sDeckFingers[i].id == id)
            at = i;
        else if (!sDeckFingers[i].down && free_ < 0)
            free_ = i;
    if (phase == NX_TOUCH_DOWN)
    {
        if (y < 0 || Find(id) != NULL)
            return false; /* the picture's, or the fold itself */
        if (at < 0 && (at = free_) < 0)
            return true;
        memset(&sDeckFingers[at], 0, sizeof(sDeckFingers[at]));
        sDeckFingers[at].down = true, sDeckFingers[at].id = id;
        sDeckFingers[at].board = DeckOnBoard();
        sLeads = true;
        if (!sDeckFingers[at].board)
        {
            sDeckFingers[at].role = DECK_PAD;
            sDeckFingers[at].keys = DeckPadKeys(&d, x, y);
            if (FeFirstRun_Active()) /* (those screens take presses, not held keys) */
                Pulse(sDeckFingers[at].keys), sDeckFingers[at].keys = 0;
            return true;
        }
        sDeckFingers[at].role = DeckBoardRole(&d, x, y);
        switch (sDeckFingers[at].role)
        {
        case DECK_NUDGE_LEFT:
            Pulse(NX_KEY_STICK_LEFT);
            break;
        case DECK_NUDGE_RIGHT:
            Pulse(NX_KEY_STICK_RIGHT);
            break;
        case DECK_NUDGE_UP:
            Pulse(KEY_B);
            break;
        case DECK_PAUSE:
            Pulse(KEY_START);
            break;
        }
        return true;
    }
    if (at < 0)
        return false;
    if (phase == NX_TOUCH_UP)
        sDeckFingers[at].down = false;
    else if (sDeckFingers[at].role == DECK_PAD && !FeFirstRun_Active())
        sDeckFingers[at].keys = DeckPadKeys(&d, x, y);
    return true;
}

static uint16_t DeckKeys(void)
{
    uint16_t keys = 0;
    bool board = DeckOnBoard();

    for (int i = 0; i < MAX_FINGERS; i++)
    {
        /* What was held as the screen changed is not the next one's. */
        if (!sDeckFingers[i].down || sDeckFingers[i].board != board)
            continue;
        if (sDeckFingers[i].role == DECK_FLIPPER_LEFT)
            keys |= KEY_ZL;
        else if (sDeckFingers[i].role == DECK_FLIPPER_RIGHT)
            keys |= KEY_ZR;
        else if (sDeckFingers[i].role == DECK_PAD)
            keys |= sDeckFingers[i].keys;
    }
    return keys;
}

static bool DeckHeld(int role, uint16_t keys)
{
    for (int i = 0; i < MAX_FINGERS; i++)
        if (sDeckFingers[i].down && sDeckFingers[i].role == role && (role != DECK_PAD || (sDeckFingers[i].keys & keys)))
            return true;
    return false;
}

void NxTouch_Click(float x, float y)
{
    MenuTap(x, y);
}

void NxTouch_Reset(void)
{
    memset(sFingers, 0, sizeof(sFingers));
    memset(sDeckFingers, 0, sizeof(sDeckFingers));
    sQueueCount = 0, sPulseFrames = 0;
    sGoal.kind = FE_HIT_NONE;
}

void NxTouch_Forget(void)
{
    memset(sFingers, 0, sizeof(sFingers));
    memset(sDeckFingers, 0, sizeof(sDeckFingers));
}

void NxTouch_Frame(void)
{
    sFrame++;
    if (!NxFold_Deck(NULL)) /* opened flat, or closed, with fingers on it */
        memset(sDeckFingers, 0, sizeof(sDeckFingers));
    if (!NxTouch_Enabled() && !FeFirstRun_Active())
    {
        NxTouch_Reset();
        return;
    }
    /* Leaving a board lets go of its fingers' roles (a flipper held on
     * into a menu would hold a key there). */
    for (int i = 0; i < MAX_FINGERS; i++)
    {
        Finger *f = &sFingers[i];
        if (!f->down)
            continue;
        if ((f->role == ROLE_FLIPPER_LEFT || f->role == ROLE_FLIPPER_RIGHT || f->role == ROLE_CENTRE) && !OnBoard())
            f->role = ROLE_NONE;
        if (f->role == ROLE_PAD && !ShowsPad())
            f->role = ROLE_NONE;
        /* A screen's button is lifted before it is one of the next's; a
         * flipper held as a screen opens is no button. */
        if (f->role == ROLE_CLASSIC)
            f->padKeys &= ClassicButtons();
        if (f->role >= ROLE_FLIPPER_LEFT && f->role <= ROLE_CENTRE && ClassicButtons() != 0)
            f->role = ROLE_NONE;
        if (f->role == ROLE_MENU && !FeOptions_IsOpen() && !FeCollection_IsOpen() && !FeUnlock_Active())
            f->role = ROLE_NONE;
        if (f->role == ROLE_BOARD_UI && !FeBoard_TakesTouch())
            f->role = ROLE_NONE;
    }
    if (CountRole(ROLE_CENTRE, NULL, NULL) > 0)
        NxTable_HoldLook();
    StepNudgeLights();
    if (sPulseFrames > 0)
    {
        sPulseFrames--;
        if (sPulseFrames == PULSE_GAP)
        {
            /* The press ends: the next one waits out the gap. */
            memmove(sQueue, sQueue + 1, (sQueueCount - 1) * sizeof(sQueue[0]));
            sQueueCount--;
        }
    }
    /* Between two screens the pad would flash. */
    sClassicFrames = ClassicButtons() != 0 && sLeads ? sClassicFrames + 1 : 0;
    sPadFrames = ShowsPad() && sLeads ? sPadFrames + 1 : 0;
    StepGoal();
    if (sPulseFrames == 0 && sQueueCount > 0)
        sPulseFrames = PULSE_HOLD + PULSE_GAP;
}

uint16_t NxTouch_Keys(void)
{
    uint16_t keys = 0;

    if (!NxTouch_Enabled() && !FeFirstRun_Active())
        return 0;
    for (int i = 0; i < MAX_FINGERS; i++)
    {
        const Finger *f = &sFingers[i];
        if (!f->down)
            continue;
        if (f->role == ROLE_FLIPPER_LEFT)
            keys |= KEY_ZL;
        else if (f->role == ROLE_FLIPPER_RIGHT)
            keys |= KEY_ZR;
        else if (f->role == ROLE_PAD || f->role == ROLE_CLASSIC)
            keys |= f->padKeys;
    }
    if (NxFold_Deck(NULL))
        keys |= DeckKeys();
    if (sPulseFrames > PULSE_GAP && sQueueCount > 0)
        keys |= sQueue[0];
    return keys;
}

/* ── Drawing ──────────────────────────────────────────────────────────── */

static void Circle(float cx, float cy, float r, const float colour[4])
{
    NxUi_Box(cx - r, cy - r, 2 * r, 2 * r, r, colour);
}

static void Label(float cx, float cy, float size, const char *text, const float colour[4])
{
    NxUi_Text(cx - NxUi_TextWidth(text, size) / 2, cy - size * 0.6f, size, text, colour);
}

static bool Held(int role, int button, uint16_t padKeys)
{
    for (int i = 0; i < MAX_FINGERS; i++)
        if (sFingers[i].down && sFingers[i].role == role &&
            (role != ROLE_BUTTON || sFingers[i].button == button) &&
            ((role != ROLE_PAD && role != ROLE_CLASSIC) || (sFingers[i].padKeys & padKeys)))
            return true;
    return false;
}

static void DrawButton(int button)
{
    static const float kIcon[4] = {1, 1, 1, 0.55f};
    float cx, cy, s = ButtonSize(), bar = s * 0.075f;
    float back[4] = {0.05f, 0.06f, 0.12f, Held(ROLE_BUTTON, button, 0) ? 0.55f : 0.28f};

    ButtonPlace(button, &cx, &cy);
    Circle(cx, cy, s / 2, back);
    for (int i = -1; i <= 1; i += 2) /* two bars: pause */
        NxUi_Box(cx + i * s * 0.09f - bar * 0.7f, cy - s * 0.18f, bar * 1.4f, s * 0.36f, bar / 2, kIcon);
}

static void DrawPad(void)
{
    static const float kFace[4] = {1, 1, 1, 0.16f}, kPressed[4] = {1, 1, 1, 0.38f}, kText[4] = {1, 1, 1, 0.75f};
    static const float kRing[4] = {0.05f, 0.06f, 0.12f, 0.30f};
    PadLayout p = Pad();
    static const struct
    {
        uint16_t key;
        float ax, ay;
        const char *arrow;
    } kDirs[] = {{KEY_UP, 0, -1, "↑"}, {KEY_DOWN, 0, 1, "↓"}, {KEY_LEFT, -1, 0, "←"}, {KEY_RIGHT, 1, 0, "→"}};

    Circle(p.dx, p.dy, p.dr, kRing);
    for (unsigned i = 0; i < 4; i++)
    {
        float cx = p.dx + kDirs[i].ax * p.dr * 0.58f, cy = p.dy + kDirs[i].ay * p.dr * 0.58f, r = p.dr * 0.3f;
        Circle(cx, cy, r, Held(ROLE_PAD, 0, kDirs[i].key) ? kPressed : kFace);
        Label(cx, cy, r * 1.1f, kDirs[i].arrow, kText);
    }
    Circle(p.ax, p.ay, p.br, Held(ROLE_PAD, 0, KEY_A) ? kPressed : kFace);
    Label(p.ax, p.ay, p.br, "A", kText);
    Circle(p.bx, p.by, p.br, Held(ROLE_PAD, 0, KEY_B) ? kPressed : kFace);
    Label(p.bx, p.by, p.br, "B", kText);
    NxUi_Box(p.sx - p.pw / 2, p.sy - p.ph / 2, p.pw, p.ph, p.ph / 2, Held(ROLE_PAD, 0, KEY_START) ? kPressed : kFace);
    Label(p.sx, p.sy, p.ph * 0.5f, "START", kText);
    NxUi_Box(p.ex - p.pw / 2, p.ey - p.ph / 2, p.pw, p.ph, p.ph / 2, Held(ROLE_PAD, 0, KEY_SELECT) ? kPressed : kFace);
    Label(p.ex, p.ey, p.ph * 0.5f, "SELECT", kText);
}

/* The console's: a cross of one piece, with only the arms in use, and round
 * buttons, each with its shadow below. */
static void DrawClassicPad(void)
{
    static const float kShadow[4] = {0.09f, 0.09f, 0.14f, 1}, kFace[4] = {0.23f, 0.24f, 0.31f, 1};
    static const float kPressed[4] = {0.45f, 0.47f, 0.58f, 1}, kMark[4] = {0.86f, 0.88f, 0.95f, 0.9f};
    static const struct
    {
        uint16_t key;
        float ax, ay;
        const char *arrow;
    } kDirs[] = {{KEY_UP, 0, -1, "↑"}, {KEY_DOWN, 0, 1, "↓"}, {KEY_LEFT, -1, 0, "←"}, {KEY_RIGHT, 1, 0, "→"}};
    uint16_t buttons = ClassicButtons();
    ClassicLayout p = ClassicPad(buttons);
    float half = p.arm * 0.34f, drop = p.arm * 0.07f, round = p.arm * 0.09f;

    for (int pass = 0; pass < 2 && (buttons & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT)); pass++)
    {
        float y = p.dy + (pass == 0 ? drop : 0);

        /* Two bars across each other, as long as the arms in use. */
        for (int k = 0; k < 2; k++)
        {
            float from = buttons & kDirs[2 * k].key ? p.arm : half, to = buttons & kDirs[2 * k + 1].key ? p.arm : half;

            if (k == 0)
                NxUi_Box(p.dx - half, y - from, 2 * half, from + to, round, pass == 0 ? kShadow : kFace);
            else
                NxUi_Box(p.dx - from, y - half, from + to, 2 * half, round, pass == 0 ? kShadow : kFace);
        }
        for (int i = 0; i < 4 && pass == 1; i++)
        {
            float cx = p.dx + kDirs[i].ax * p.arm * 0.68f, cy = y + kDirs[i].ay * p.arm * 0.68f, r = p.arm * 0.32f;

            if (!(buttons & kDirs[i].key))
                continue;
            if (Held(ROLE_CLASSIC, 0, kDirs[i].key))
                NxUi_Box(cx - r, cy - r, 2 * r, 2 * r, round, kPressed);
            Label(cx, cy, half * 1.2f, kDirs[i].arrow, kMark);
        }
    }
    for (int i = 0; i < 2; i++)
    {
        uint16_t key = i == 0 ? KEY_A : KEY_B;
        float cx = i == 0 ? p.ax : p.bx, cy = i == 0 ? p.ay : p.by;

        if (!(buttons & key))
            continue;
        Circle(cx, cy + drop, p.r, kShadow);
        Circle(cx, cy, p.r, Held(ROLE_CLASSIC, 0, key) ? kPressed : kFace);
        Label(cx, cy, p.r, i == 0 ? "A" : "B", kMark);
    }
}

/* While a flipper zone is held, a faint glow along its side shows it. */
static void DrawZones(void)
{
    static const float kGlow[4] = {1, 1, 1, 0.07f};
    float top = FlipperTop();

    if (Held(ROLE_FLIPPER_LEFT, 0, 0))
        NxUi_Box(0, top, sWidth * NX_TOUCH_SIDE, sHeight - top, MinSide() * 0.04f, kGlow);
    if (Held(ROLE_FLIPPER_RIGHT, 0, 0))
        NxUi_Box(sWidth * (1 - NX_TOUCH_SIDE), top, sWidth * NX_TOUCH_SIDE, sHeight - top, MinSide() * 0.04f, kGlow);
}

/* ── The buttons that show (the option touchLook, NX_TOUCH_OUTLINED) ───── */

/* In design units, 1080 across the shorter side, as the first game's guide:
 * the nudges are its rectangles (fe_guide.c, Nudge), with the arrow alone. */
#define NUDGE_HEIGHT 300
#define LIT_FRAMES 14 /* a nudge's tap is short: its light stays this long */
static unsigned sNudgeLit[3]; /* left, up, right */

static void StepNudgeLights(void)
{
    Finger *f = NULL;

    for (int i = 0; i < 3; i++)
        sNudgeLit[i] -= sNudgeLit[i] > 0;
    if (OnBoard() && CountRole(ROLE_CENTRE, &f, NULL) == 1 && !f->moved && sFrame - f->startFrame < 30)
        sNudgeLit[SideAt(f->startX) + 1] = LIT_FRAMES;
}

/* A box with a white line, dark outside it, to be seen on any table. */
static void Framed(float x, float y, float w, float h, float r, FeCol face, float line)
{
    FeMat m = FeUi_T(x + w / 2, y + h / 2);

    FeUi_Box(m, w + line, h + line, r + line / 2, face, face, FeUi_A(FE_NAVY, .75f), line * 2, 1);
    FeUi_Box(m, w, h, r, FeUi_A(FE_WHITE, 0), FeUi_A(FE_WHITE, 0), FeUi_A(FE_WHITE, .95f), line, 1);
}

static void FramedDisc(float x, float y, float r, FeCol face, float line)
{
    Framed(x - r, y - r, 2 * r, 2 * r, r, face, line);
}

/* An arrow of length s centred on (x, y), the way (dx, dy) goes. */
static void DrawArrow(float x, float y, float dx, float dy, float s, FeCol c, FeCol under)
{
    for (int pass = 0; pass < 2; pass++)
    {
        float width = s * (pass == 0 ? .30f : .15f), ex = x + dx * s / 2, ey = y + dy * s / 2, k = s * .36f;
        FeCol col = pass == 0 ? under : c;

        FeUi_Line(x - dx * s / 2, y - dy * s / 2, ex, ey, width, col);
        FeUi_Line(ex, ey, ex - dx * k - dy * k, ey - dy * k + dx * k, width, col);
        FeUi_Line(ex, ey, ex - dx * k + dy * k, ey - dy * k - dx * k, width, col);
        for (int i = -1; i <= 1; i++) /* round ends */
            FeUi_Disc(ex - (i != 0) * dx * k + i * dy * k, ey - (i != 0) * dy * k - i * dx * k, width / 2, col);
        FeUi_Disc(x - dx * s / 2, y - dy * s / 2, width / 2, col);
        FeUi_Flush(FE_ID, 1);
    }
}

static void DrawFlippers(float w, float h)
{
    float side = w * NX_TOUCH_SIDE, top = NxTouch_FlipperTop(w, h);

    for (int i = 0; i < 2; i++)
    {
        bool held = Held(i == 0 ? ROLE_FLIPPER_LEFT : ROLE_FLIPPER_RIGHT, 0, 0);
        float x = i == 0 ? 0 : w - side;

        Framed(x + 14, top + 14, side - 28, h - top - 28, 48, held ? FeUi_A(FE_WHITE, .42f) : FeUi_A(FE_NAVY, .12f), 6);
        FeUi_Title(i == 0 ? "L" : "R", FE_ID, x + side / 2, h - 110, 84, .5f, 1);
    }
}

static void DrawNudges(float w, float h)
{
    static const float kWay[3][2] = {{-1, 0}, {0, -1}, {1, 0}};
    float side = w * NX_TOUCH_SIDE, top = NxTouch_FlipperTop(w, h) - NUDGE_HEIGHT;

    for (int i = 0; i < 3; i++)
    {
        float x = i == 0 ? 0 : i == 1 ? side : w - side, zone = i == 1 ? w - 2 * side : side;

        Framed(x + 14, top + 14, zone - 28, NUDGE_HEIGHT - 28, 48,
               sNudgeLit[i] > 0 ? FeUi_A(FE_WHITE, .42f) : FeUi_A(FE_NAVY, .06f), 5);
        DrawArrow(x + zone / 2, top + NUDGE_HEIGHT / 2.0f, kWay[i][0], kWay[i][1], 90, FE_WHITE, FeUi_A(FE_NAVY, 1));
    }
}

static void DrawPause(float unit)
{
    float cx, cy, r = ButtonSize() * .65f / unit;
    bool held = Held(ROLE_BUTTON, BUTTON_PAUSE, 0);

    ButtonPlace(BUTTON_PAUSE, &cx, &cy);
    cx /= unit, cy /= unit;
    FramedDisc(cx, cy, r, held ? FE_BLUE_TOP : FeUi_A(FE_NAVY, .85f), 6);
    for (int i = -1; i <= 1; i += 2)
        FeUi_Rect(cx + i * r * .27f - r * .13f, cy - r * .42f, r * .26f, r * .84f, FE_WHITE);
    FeUi_Flush(FE_ID, 1);
}

static void PadKey(float cx, float cy, float w, float h, uint16_t key, FeCol face, const char *name, float size)
{
    Framed(cx - w / 2, cy - h / 2, w, h, h / 2, Held(ROLE_PAD, 0, key) ? FE_BLUE_TOP : face, 5);
    if (name != NULL)
        FeUi_Text(name, FE_ID, cx, cy, size, FE_FONT_BLACK, FE_WHITE, .5f, 1);
}

static void DrawPadBright(float unit)
{
    static const uint16_t kKeys[4] = {KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT};
    static const float kWay[4][2] = {{0, -1}, {0, 1}, {-1, 0}, {1, 0}};
    PadLayout p = Pad();
    float dr = p.dr / unit, br = 2 * p.br / unit, pw = p.pw / unit, ph = p.ph / unit;

    for (int i = 0; i < 4; i++)
    {
        float x = p.dx / unit + kWay[i][0] * dr * .62f, y = p.dy / unit + kWay[i][1] * dr * .62f;

        PadKey(x, y, dr * .66f, dr * .66f, kKeys[i], FeUi_A(FE_NAVY, .85f), NULL, 0);
        DrawArrow(x, y, kWay[i][0], kWay[i][1], dr * .28f, FE_WHITE, FeUi_A(FE_NAVY, 1));
    }
    PadKey(p.ax / unit, p.ay / unit, br, br, KEY_A, FeUi_A(FE_GREEN, .9f), "A", br * .5f);
    PadKey(p.bx / unit, p.by / unit, br, br, KEY_B, FeUi_A(FE_RED, .9f), "B", br * .5f);
    PadKey(p.sx / unit, p.sy / unit, pw, ph, KEY_START, FeUi_A(FE_NAVY, .85f), "START", ph * .42f);
    PadKey(p.ex / unit, p.ey / unit, pw, ph, KEY_SELECT, FeUi_A(FE_NAVY, .85f), "SELECT", ph * .42f);
}

/* The table's, and the pad. The guide's own marks take their place. The
 * table's fade as one picture (the option touchClear). */
static void DrawBright(NxGfxTexture *out)
{
    float unit = MinSide() / 1080, w = sWidth / unit, h = sHeight / unit;
    bool pause = ShowsPause(), pad = sPadFrames > 30, clear = pause && gNxSettings.touchClear > 0;

    if (!pause && !pad)
        return;
    FeDraw_BeginOver(out, sWidth, sHeight, w, h);
    if (clear)
        FeDraw_BeginGroupIn(0, NxTouch_FlipperTop(w, h) - NUDGE_HEIGHT, w, h);
    if (pause && !FeGuide_Shows())
    {
        DrawFlippers(w, h);
        DrawNudges(w, h);
    }
    if (pause)
        DrawPause(unit);
    if (clear)
        FeDraw_EndGroup(1 - gNxSettings.touchClear / 100.0f);
    if (pad)
        DrawPadBright(unit);
}

void NxTouch_Draw(NxGfxTexture *out, int width, int height)
{
    int look = gNxSettings.touchLook;

    if (!NxTouch_Enabled() || FeOptions_IsOpen() || FeCollection_IsOpen() || FeUnlock_Active())
        return;
    sWidth = width, sHeight = height;
    if (OnBoard() && (look == NX_TOUCH_FAINT || FeGuide_Shows()))
        DrawZones();
    if (sPadFrames > 30 && look == NX_TOUCH_FAINT)
        DrawPad();
    if (sClassicFrames > 0 && !NxFold_Deck(NULL))
        DrawClassicPad();
    if (ShowsPause() && look == NX_TOUCH_FAINT)
        DrawButton(BUTTON_PAUSE);
    NxUi_Flush(width, height);
    if (look != NX_TOUCH_FAINT)
        DrawBright(out);
}

/* A raised button: its shadow, its rim and its face. */
static void DeckKey(float x, float y, float w, float h, float r, const float face[3], bool held)
{
    static const float kShadow[4] = {0, 0, 0, 0.55f};
    float drop = held ? r * 0.04f : r * 0.14f, sink = held ? r * 0.08f : 0, light = held ? 1.25f : 1;
    float rim[4] = {face[0] * 0.45f, face[1] * 0.45f, face[2] * 0.45f, 1};
    float top[4] = {fminf(1, face[0] * light), fminf(1, face[1] * light), fminf(1, face[2] * light), 1};
    float line = fmaxf(2, r * 0.05f);

    y += sink;
    NxUi_Box(x, y + drop, w, h, r, kShadow);
    NxUi_Box(x, y, w, h, r, rim);
    NxUi_Box(x + line, y + line, w - 2 * line, h - 2 * line, r - line, top);
    {
        /* A dish in the middle, a little darker, as a worn button's. */
        float in = fminf(w, h) * 0.09f + line, dish[4] = {0, 0, 0, held ? 0.05f : 0.13f};

        NxUi_Box(x + in, y + in, w - 2 * in, h - 2 * in, fmaxf(r - in, 0), dish);
    }
}

static void DeckRound(float cx, float cy, float r, const float face[3], bool held, const char *label, float size)
{
    static const float kText[4] = {1, 1, 1, 0.92f};

    DeckKey(cx - r, cy - r, 2 * r, 2 * r, r, face, held);
    if (label != NULL)
        Label(cx, cy + (held ? r * 0.08f : 0), size, label, kText);
}

void NxTouch_DrawDeck(const NxFoldRect *deck, int screenWidth, int screenHeight, float ppi)
{
    static const float kBack[4] = {0.055f, 0.06f, 0.085f, 1}, kFold[4] = {0, 0, 0, 1};
    static const float kGrey[3] = {0.20f, 0.215f, 0.27f}, kRed[3] = {0.80f, 0.13f, 0.17f}, kBlue[3] = {0.12f, 0.33f, 0.80f};
    static const float kGreen[3] = {0.13f, 0.52f, 0.32f}, kMark[4] = {1, 1, 1, 0.92f};
    DeckLayout d = Deck((float)deck->width, (float)deck->height, ppi);
    float x0 = (float)deck->x, y0 = (float)deck->y, w = d.w, h = d.h;
    NxFoldRect picture = NxFold_Picture();

    NxUi_Box(0, (float)picture.height, (float)screenWidth, y0 - picture.height + 1, 0, kFold);
    NxUi_Box(x0, y0, w, h, 0, kBack);
    if (DeckOnBoard())
    {
        static const char *const kArrows[3] = {"←", "↑", "→"};
        float gap = d.edge * 0.5f, fh = h - d.flipperTop - d.edge, r = fminf(fh, d.flipperW) * 0.22f;

        for (int i = -1; i <= 1; i++)
            DeckRound(x0 + w / 2 + i * d.nudgeX, y0 + d.nudgeY, d.nudgeR, kGrey, DeckHeld(DECK_NUDGE_UP + i, 0),
                      kArrows[i + 1], d.nudgeR);
        DeckKey(x0 + gap, y0 + d.flipperTop, d.flipperW, fh, r, kRed, DeckHeld(DECK_FLIPPER_LEFT, 0));
        DeckKey(x0 + w - gap - d.flipperW, y0 + d.flipperTop, d.flipperW, fh, r, kBlue, DeckHeld(DECK_FLIPPER_RIGHT, 0));
        {
            static const float kFaint[4] = {1, 1, 1, 0.55f};
            float size = fminf(fh, d.flipperW) * 0.34f;

            Label(x0 + gap + d.flipperW / 2, y0 + d.flipperTop + fh / 2, size, "L", kFaint);
            Label(x0 + w - gap - d.flipperW / 2, y0 + d.flipperTop + fh / 2, size, "R", kFaint);
        }
        /* The pause: two bars. */
        DeckRound(x0 + w / 2, y0 + d.pauseY, d.pauseR, kGrey, DeckHeld(DECK_PAUSE, 0), NULL, 0);
        for (int i = -1; i <= 1; i += 2)
        {
            float bar = d.pauseR * 0.2f;
            NxUi_Box(x0 + w / 2 + i * d.pauseR * 0.24f - bar / 2, y0 + d.pauseY - d.pauseR * 0.38f, bar,
                     d.pauseR * 0.76f, bar * 0.3f, kMark);
        }
    }
    else
    {
        static const struct
        {
            uint16_t key;
            float ax, ay;
            const char *arrow;
        } kDirs[] = {{KEY_UP, 0, -1, "↑"}, {KEY_DOWN, 0, 1, "↓"}, {KEY_LEFT, -1, 0, "←"}, {KEY_RIGHT, 1, 0, "→"}};
        float arm = d.dr * 0.36f;

        {
            /* The cross, of one piece: its shadow, its rim, its face. */
            static const float kShadow[4] = {0, 0, 0, 0.55f};
            const float rim[4] = {kGrey[0] * 0.45f, kGrey[1] * 0.45f, kGrey[2] * 0.45f, 1};
            const float face[4] = {kGrey[0], kGrey[1], kGrey[2], 1};
            float line = fmaxf(2, arm * 0.05f), cx = x0 + d.dx, cy = y0 + d.dy;

            for (int pass = 0; pass < 3; pass++)
            {
                float in = pass == 2 ? line : 0, y = cy + (pass == 0 ? arm * 0.16f : 0), r = arm * 0.3f - in;
                const float *colour = pass == 0 ? kShadow : pass == 1 ? rim : face;

                NxUi_Box(cx - arm + in, y - d.dr + in, 2 * (arm - in), 2 * (d.dr - in), r, colour);
                NxUi_Box(cx - d.dr + in, y - arm + in, 2 * (d.dr - in), 2 * (arm - in), r, colour);
            }
        }
        for (int i = 0; i < 4; i++)
        {
            static const float kLit[4] = {1, 1, 1, 0.22f};
            float cx = x0 + d.dx + kDirs[i].ax * d.dr * 0.68f, cy = y0 + d.dy + kDirs[i].ay * d.dr * 0.68f;

            if (DeckHeld(DECK_PAD, kDirs[i].key))
                NxUi_Box(cx - arm * 0.85f, cy - arm * 0.85f, arm * 1.7f, arm * 1.7f, arm * 0.3f, kLit);
            Label(cx, cy, arm * 0.95f, kDirs[i].arrow, kMark);
        }
        DeckRound(x0 + d.ax, y0 + d.ay, d.br, kGreen, DeckHeld(DECK_PAD, KEY_A), "A", d.br);
        DeckRound(x0 + d.bx, y0 + d.by, d.br, kRed, DeckHeld(DECK_PAD, KEY_B), "B", d.br);
        DeckKey(x0 + d.sx - d.pw / 2, y0 + d.sy - d.ph / 2, d.pw, d.ph, d.ph / 2, kGrey, DeckHeld(DECK_PAD, KEY_START));
        Label(x0 + d.sx, y0 + d.sy, d.ph * 0.46f, "START", kMark);
        DeckKey(x0 + d.ex - d.pw / 2, y0 + d.sy - d.ph / 2, d.pw, d.ph, d.ph / 2, kGrey, DeckHeld(DECK_PAD, KEY_SELECT));
        Label(x0 + d.ex, y0 + d.sy, d.ph * 0.46f, "SELECT", kMark);
    }
    NxUi_Flush(screenWidth, screenHeight);
}
