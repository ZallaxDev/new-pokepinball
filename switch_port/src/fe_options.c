/*
 * The options screen (fe_options.h): the game's options and the port's in
 * tabs.
 *
 * Rows are segmented choices, steppers, switches, sliders, a button
 * that restores the look, and the board's button bindings. The game's own (the button
 * configuration, its own buttons, the sound test) go through the bridge
 * (nx_frontend_bridge.c); the port's are nx_settings.h's and apply at once.
 * Sounds: the game's menu sounds where the original plays one (moving the
 * cursor, the sound test, the bindings), the frontend's (nx_sfx.h) for what
 * it has none for (tabs, switches, sliders).
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "fe_addon.h"
#include "fe_addgb.h"
#include "fe_credits.h"
#include "fe_update.h"
#include "fe_options.h"
#include "fe_ui.h"
#include "nx_classic.h"
#include "nx_models_get.h"
#include "nx_buttons.h"
#include "nx_platform.h"
#include "nx_settings.h"
#include "nx_table.h"
#include "village_option.h"
#include "nx_sfx.h"

/* GBA key bits, as NxPlatform_Keys gives them, and the port's above. */
#define KEY_A 0x001
#define KEY_B 0x002
#define KEY_SELECT 0x004
#define KEY_START 0x008
#define KEY_RIGHT 0x010
#define KEY_LEFT 0x020
#define KEY_UP 0x040
#define KEY_DOWN 0x080
#define KEY_R 0x100
#define KEY_L 0x200
#define KEY_Y 0x800
#define KEY_ZL 0x1000
#define KEY_ZR 0x2000

extern bool NxTouch_Enabled(void);
extern bool NxTouch_Optional(void);

/* ---------- the rows ---------- */

enum { OPT_HEAD, OPT_SEG, OPT_STEP, OPT_TOGGLE, OPT_SLIDER, OPT_RESET, OPT_BIND, OPT_CREDITS, OPT_UPDATE };
enum { UPDATES, NEWS, GAMEBOY }; /* what an OPT_UPDATE opens (arg) */
enum { TAG_NONE, TAG_GBA, TAG_NEW, TAG_PC };
enum { SPECIAL_NONE, SPECIAL_CONFIG, SPECIAL_BIND, SPECIAL_BGM, SPECIAL_SE, SPECIAL_SCREEN_MODE, SPECIAL_CLASSIC_SCALE,
       SPECIAL_LANGUAGE };
/* Shown on the title menu's screen only: the game runs on there (the sound
 * test plays through it). */
#define ONLY_SCREEN 1u
/* About a controller's buttons: left out while the finger plays. */
#define ONLY_PAD 2u
/* The camera of a kind of board: over a 3D game, only the one being played's. */
#define ONLY_MAIN 4u
#define ONLY_BONUS 8u
/* Not over a classic game. */
#define ONLY_3D 16u
/* While a controller plays, or while the keyboard does. */
#define ONLY_CONTROLLER 32u
#define ONLY_KEYS 64u

/* A choice's name: a text, or what is the same in every language. */
typedef struct
{
    int text;
    const char *as;
} Choice;

typedef struct
{
    int type;
    int label, help; /* TX_* */
    int *value;
    const Choice *choices; /* ended by an empty one */
    int min, max, step;
    void (*format)(char *out, int size, int n); /* the value, as it is shown */
    int special, arg, tag;
    unsigned flags;
} Opt;

static int sConfig, sBgm, sSe;

#define AS(s) {TX_NONE, s}
#define END {TX_NONE, NULL}
static const Choice kOffOn[] = {{TX_OPTIONS_OFF, NULL}, {TX_OPTIONS_ON, NULL}, END};
static const Choice kConfig[] = {AS("A"), AS("B"), AS("C"), AS("D"), {TX_OPT_SETUP_OWN, NULL}, END};
static const Choice kPokemon[] = {{TX_OPT_POKEMON_SPRITES, NULL}, {TX_OPT_POKEMON_3D, NULL}, END};
static const Choice kBoardArt[] = {{TX_OPT_BACKGROUNDS_ORIGINAL, NULL}, {TX_OPT_BACKGROUNDS_REMASTERED, NULL}, END};
#if defined(NX_FIXED_SCREEN) && !defined(__SWITCH__)
static const Choice kResolution[] = {{TX_OPT_RESOLUTION_AUTO, NULL}, AS("720p"), AS("900p"), AS("1080p"), END};
#elif !defined(NX_FIXED_SCREEN)
/* PC: the window's size, then the screen's modes (ListScreenModes); the
 * row works on sScreenMode, kept in step with NxSettings.screenWidth. */
static char sModeText[33][16];
static Choice sModes[34];
static int sScreenMode;
static const Choice kFullscreen[] = {{TX_OPT_DISPLAY_WINDOW, NULL}, {TX_OPT_DISPLAY_FULL, NULL}, END};
#endif
#if !defined(NX_PHONE) && !defined(__SWITCH__)
static const Choice kAa[] = {{TX_OPTIONS_OFF, NULL}, AS("4x"), END};
#endif
#ifdef __SWITCH__
static const Choice kOrientation[] = {{TX_OPT_ORIENTATION_AUTO, NULL}, {TX_OPT_ORIENTATION_LANDSCAPE, NULL},
                                      {TX_OPT_ORIENTATION_PORTRAIT, NULL}, END};
static const Choice kArt[] = {{TX_OPT_ART_SHARP, NULL}, {TX_OPT_ART_SMOOTH, NULL}, END};
#else
static const Choice kArt[] = {{TX_OPT_ART_SHARP, NULL}, {TX_OPT_ART_SMOOTH, NULL}, AS("HQ 4x"), {TX_OPT_ART_AUTO, NULL}, END};
#endif
static const Choice kView[] = {{TX_OPT_VIEW_PLAYFIELD, NULL}, {TX_OPT_VIEW_MACHINE, NULL}, END};
#ifndef __SWITCH__
static const Choice kShadows[] = {{TX_OPTIONS_OFF, NULL}, {TX_OPT_SHADOWS_SOFT, NULL}, {TX_OPT_SHADOWS_FAST, NULL}, END};
#endif
static const Choice kShoulders[] = {{TX_OPTIONS_OFF, NULL}, {TX_OPT_SHOULDERS_NUDGE, NULL}, END};
static const Choice kShoulderKeys[] = {{TX_OPT_SHOULDERS_ZOOM, NULL}, {TX_OPT_SHOULDERS_NUDGE, NULL}, END};
static const Choice kRumble[] = {{TX_OPTIONS_OFF, NULL}, {TX_OPT_RUMBLE_LOW, NULL}, {TX_OPT_RUMBLE_MEDIUM, NULL},
                                 {TX_OPT_RUMBLE_HIGH, NULL}, END};
#ifndef __SWITCH__
static const Choice kBloom[] = {{TX_OPTIONS_OFF, NULL}, {TX_OPT_BLOOM_LOW, NULL}, {TX_OPT_BLOOM_HIGH, NULL}, END};
static const Choice kBlur[] = {{TX_OPTIONS_OFF, NULL}, {TX_OPT_BLUR_SOFT, NULL}, {TX_OPT_BLUR_STRONG, NULL}, END};
#endif
/* (NX_TOUCH_*, in its order) */
static const Choice kTouchLook[] = {{TX_OPT_TOUCH_LOOK_FAINT, NULL}, {TX_OPT_TOUCH_LOOK_OUTLINED, NULL}, END};
static const Choice kGrade[] = {{TX_OPT_COLOUR_NEUTRAL, NULL}, {TX_OPT_COLOUR_VIVID, NULL}, {TX_OPT_COLOUR_WARM, NULL},
                                {TX_OPT_COLOUR_COOL, NULL}, END};
/* (nx_classic_look.h's, in its order) */
static const Choice kClassicBack[] = {{TX_OPT_CLASSIC_BACK_BALLS, NULL}, {TX_OPT_CLASSIC_BACK_BLUR, NULL},
                                      {TX_OPT_CLASSIC_BACK_PLAIN, NULL}, {TX_OPT_CLASSIC_BACK_BLACK, NULL}, END};
static const Choice kClassicFilter[] = {{TX_OPT_CLASSIC_FILTER_NONE, NULL}, {TX_OPT_CLASSIC_FILTER_GRID, NULL},
                                        {TX_OPT_CLASSIC_FILTER_LINES, NULL}, {TX_OPT_CLASSIC_FILTER_SMOOTH, NULL}, END};
static const Choice kClassicScale[] = {{TX_OPT_CLASSIC_SIZE_AUTO, NULL}, AS("x1"), AS("x2"), AS("x3"), AS("x4"), AS("x5"),
                                       AS("x6"), AS("x7"), AS("x8"), AS("x9"), AS("x10"), AS("x11"), AS("x12"), AS("x13"),
                                       AS("x14"), AS("x15"), AS("x16"), END};

static void Percent(char *out, int size, int n) { FeTextf(TX_FORMAT_PERCENT, out, size, n); }
static void Degrees(char *out, int size, int n) { FeTextf(TX_FORMAT_DEGREES, out, size, n); }
static void Plain(char *out, int size, int n) { snprintf(out, (size_t)size, "%d", n); }
/* (As the original's sound test calls them.) */
static void SongNumber(char *out, int size, int n) { snprintf(out, (size_t)size, "BGM %02d", n); }
static void SoundNumber(char *out, int size, int n) { snprintf(out, (size_t)size, "SE %03d", n); }

#define HEAD(text) HEAD_IF(text, 0)
#define HEAD_IF(text, flags) {OPT_HEAD, text, TX_NONE, NULL, NULL, 0, 0, 0, NULL, 0, 0, 0, flags}
#define CHOICE(type, text, help, field, choices, tag)                                                                \
    {type, text, help, &gNxSettings.field, choices, 0, 0, 0, NULL, SPECIAL_NONE, 0, tag, 0}
#define SEG(text, help, field, choices) CHOICE(OPT_SEG, text, help, field, choices, TAG_NONE)
#define TOGGLE(text, help, field, tag) CHOICE(OPT_TOGGLE, text, help, field, kOffOn, tag)
#define SLIDER(text, help, field, lo, hi, st, format, tag)                                                           \
    {OPT_SLIDER, text, help, &gNxSettings.field, NULL, lo, hi, st, format, SPECIAL_NONE, 0, tag, 0}
#define CAMERA(text, help, field, lo, hi, st, format, flags)                                                         \
    {OPT_SLIDER, text, help, &gNxSettings.field, NULL, lo, hi, st, format, SPECIAL_NONE, 0, TAG_NONE, flags}
#define BIND(text, i) {OPT_BIND, text, TX_OPT_BIND_HELP_FILLED, NULL, NULL, 0, 0, 0, NULL, SPECIAL_BIND, i, TAG_GBA, ONLY_PAD}

#if defined(NX_IOS) || defined(NX_MACOS) /* (it only says that there is one: nx_update.c) */
#define UPDATE_ROW_HELP TX_UPDATE_ROW_HELP_PAGE
#else
#define UPDATE_ROW_HELP TX_UPDATE_ROW_HELP
#endif
static const Opt kGame[] = {
    /* (A stepper when their names do not fit side by side.) */
    {FE_LANGUAGE_COUNT > 3 ? OPT_STEP : OPT_SEG, TX_OPT_LANGUAGE, TX_OPT_LANGUAGE_HELP, &gNxSettings.language, NULL, 0, 0, 0,
     NULL, SPECIAL_LANGUAGE, 0, TAG_NONE, 0},
    SEG(TX_OPT_POKEMON, TX_OPT_POKEMON_HELP, pokemon3d, kPokemon),
    SEG(TX_OPT_BACKGROUNDS, TX_OPT_BACKGROUNDS_HELP, remastered, kBoardArt),
    {OPT_TOGGLE, TX_OPT_HINTS, TX_OPT_HINTS_HELP, &gNxSettings.hints, kOffOn, 0, 0, 0, NULL, SPECIAL_NONE, 0, TAG_NEW,
     ONLY_PAD},
    TOGGLE(TX_OPT_MOTION, TX_OPT_MOTION_HELP, reduceMotion, TAG_NEW),
#ifdef ROM_IMPORT
    TOGGLE(TX_UPDATE_AUTO, TX_UPDATE_AUTO_HELP, updates, TAG_NONE),
    /* The updates' screen (fe_update.c), over this one. */
    {OPT_UPDATE, TX_UPDATE_ROW, UPDATE_ROW_HELP, NULL, NULL, 0, 0, 0, NULL, SPECIAL_NONE, 0, TAG_NONE, ONLY_SCREEN},
#endif
    /* The Game Boy tables, to add them (fe_addgb.c). */
    {OPT_UPDATE, TX_GAMEBOY_ROW, TX_GAMEBOY_ROW_HELP, NULL, NULL, 0, 0, 0, NULL, SPECIAL_NONE, GAMEBOY, TAG_NONE, ONLY_SCREEN},
    /* The last update's changes (fe_news.c), the same. */
    {OPT_UPDATE, TX_NEWS_ROW, TX_NEWS_ROW_HELP, NULL, NULL, 0, 0, 0, NULL, SPECIAL_NONE, NEWS, TAG_NONE, ONLY_SCREEN},
    /* A button that opens the credits (fe_credits.c) in the screen's place. */
    {OPT_CREDITS, TX_CREDITS_ROW, TX_CREDITS_ROW_HELP, NULL, NULL, 0, 0, 0, NULL, SPECIAL_NONE, 0, TAG_NONE, 0},
};

static const Opt kControls[] = {
    {OPT_SEG, TX_OPT_SETUP, TX_OPT_SETUP_HELP_FILLED, &sConfig, kConfig, 0, 0, 0, NULL, SPECIAL_CONFIG, 0, TAG_GBA, ONLY_PAD},
    BIND(TX_OPT_LEFT_FLIPPER, 0),
    BIND(TX_OPT_RIGHT_FLIPPER, 1),
    BIND(TX_OPT_NUDGE_LEFT, 2),
    BIND(TX_OPT_NUDGE_RIGHT, 3),
    BIND(TX_OPT_NUDGE_UP, 4),
    {OPT_SEG, TX_OPT_SHOULDERS_FILLED, TX_OPT_SHOULDERS_HELP_FILLED, &gNxSettings.shoulders, kShoulders, 0, 0, 0, NULL,
     SPECIAL_NONE, 0, TAG_NEW, ONLY_PAD | ONLY_3D | ONLY_CONTROLLER},
    {OPT_SEG, TX_OPT_SHOULDERS_FILLED, TX_OPT_SHOULDERS_KEYS, &gNxSettings.shoulderKeys, kShoulderKeys, 0, 0, 0, NULL,
     SPECIAL_NONE, 0, TAG_NEW, ONLY_PAD | ONLY_3D | ONLY_KEYS},
#ifndef __SWITCH__ /* (its buttons are where they say) */
    {OPT_TOGGLE, TX_OPT_SWAP, TX_OPT_SWAP_HELP_FILLED, &gNxSettings.swapButtons, kOffOn, 0, 0, 0, NULL, SPECIAL_NONE, 0,
     TAG_NONE, ONLY_PAD},
#endif
    TOGGLE(TX_OPT_TOUCH, TX_OPT_TOUCH_HELP, touch, TAG_NONE),
    CHOICE(OPT_SEG, TX_OPT_TOUCH_LOOK, TX_OPT_TOUCH_LOOK_HELP, touchLook, kTouchLook, TAG_NEW),
    SLIDER(TX_OPT_TOUCH_CLEAR, TX_OPT_TOUCH_CLEAR_HELP, touchClear, 0, NX_TOUCH_CLEAR_MAX, 10, Percent, TAG_NEW),
    CHOICE(OPT_SEG, TX_OPT_RUMBLE, TX_OPT_RUMBLE_HELP, rumble, kRumble, TAG_NEW),
};

static const Opt kSound[] = {
    SLIDER(TX_OPT_VOLUME, TX_OPT_VOLUME_HELP, volume, 0, 100, 10, Percent, TAG_NEW),
    SLIDER(TX_OPT_MENU_SOUNDS, TX_OPT_MENU_SOUNDS_HELP, uiVolume, 0, 100, 10, Percent, TAG_NEW),
    TOGGLE(TX_OPT_CLASSIC_MUSIC, TX_OPT_CLASSIC_MUSIC_HELP, classicMusic, TAG_NEW),
    {OPT_STEP, TX_OPT_MUSIC_TEST, TX_OPT_MUSIC_TEST_HELP_FILLED, &sBgm, NULL, 0, 0, 0, SongNumber, SPECIAL_BGM, 0, TAG_GBA,
     ONLY_SCREEN},
    {OPT_STEP, TX_OPT_SOUND_TEST, TX_OPT_SOUND_TEST_HELP_FILLED, &sSe, NULL, 0, 0, 0, SoundNumber, SPECIAL_SE, 0, TAG_GBA,
     ONLY_SCREEN},
};

static const Opt kPicture[] = {
    {OPT_RESET, TX_OPT_DEFAULT_LOOK, TX_OPT_DEFAULT_LOOK_HELP, NULL, NULL, 0, 0, 0, NULL, SPECIAL_NONE, 0, TAG_NONE, 0},
    HEAD(TX_OPT_HEAD_QUALITY),
#ifdef NX_FIXED_SCREEN
#ifndef __SWITCH__
    SEG(TX_OPT_RESOLUTION, TX_OPT_RESOLUTION_SCREEN_HELP, resolution, kResolution),
#else
    CHOICE(OPT_SEG, TX_OPT_ORIENTATION, TX_OPT_ORIENTATION_HELP, orientation, kOrientation, TAG_NEW),
#endif
#else
    {OPT_STEP, TX_OPT_RESOLUTION, TX_OPT_RESOLUTION_WINDOW_HELP, &sScreenMode, sModes, 0, 0, 0, NULL, SPECIAL_SCREEN_MODE, 0,
     TAG_PC, 0},
    CHOICE(OPT_SEG, TX_OPT_DISPLAY, TX_OPT_DISPLAY_HELP, fullscreen, kFullscreen, TAG_PC),
#endif
#if !defined(NX_PHONE) && !defined(__SWITCH__)
    SEG(TX_OPT_ANTIALIAS, TX_OPT_ANTIALIAS_HELP, antialias, kAa),
#endif
#ifdef __SWITCH__
    SEG(TX_OPT_ART, TX_OPT_ART_SWITCH_HELP, art, kArt),
#else
    SEG(TX_OPT_ART, TX_OPT_ART_HELP, art, kArt),
#endif
    HEAD(TX_OPT_HEAD_EFFECTS),
#ifndef __SWITCH__
    TOGGLE(TX_OPT_LIGHTS, TX_OPT_LIGHTS_HELP, lights, TAG_NONE),
    SEG(TX_OPT_BLOOM, TX_OPT_BLOOM_HELP, bloom, kBloom),
    SEG(TX_OPT_SHADOWS, TX_OPT_SHADOWS_HELP, shadows, kShadows),
#ifndef NX_PHONE
    TOGGLE(TX_OPT_OCCLUSION, TX_OPT_OCCLUSION_HELP, occlusion, TAG_NONE),
#endif
    TOGGLE(TX_OPT_REFLECTIONS, TX_OPT_REFLECTIONS_HELP, reflections, TAG_NONE),
#endif
    TOGGLE(TX_OPT_TRAIL, TX_OPT_TRAIL_HELP, trail, TAG_NONE),
#ifndef __SWITCH__
    TOGGLE(TX_OPT_GLASS, TX_OPT_GLASS_HELP, glass, TAG_NONE),
#endif
    TOGGLE(TX_OPT_VIGNETTE, TX_OPT_VIGNETTE_HELP, vignette, TAG_NONE),
    SEG(TX_OPT_COLOUR, TX_OPT_COLOUR_HELP, grade, kGrade),
    HEAD(TX_OPT_HEAD_CLASSIC),
    {OPT_STEP, TX_OPT_CLASSIC_SIZE, TX_OPT_CLASSIC_SIZE_HELP, &gNxSettings.classicScale, kClassicScale, 0, 0, 0, NULL,
     SPECIAL_CLASSIC_SCALE, 0, TAG_NONE, 0},
    CHOICE(OPT_STEP, TX_OPT_CLASSIC_BACK, TX_OPT_CLASSIC_BACK_HELP, classicBack, kClassicBack, TAG_NEW),
    CHOICE(OPT_STEP, TX_OPT_CLASSIC_FILTER, TX_OPT_CLASSIC_FILTER_HELP, classicFilter, kClassicFilter, TAG_NEW),
};

static const Opt kCamera[] = {
    SEG(TX_OPT_VIEW, TX_OPT_VIEW_HELP, view, kView),
    TOGGLE(TX_OPT_LAUNCH_CAMERA, TX_OPT_LAUNCH_CAMERA_HELP, launchCamera, TAG_NEW),
    TOGGLE(TX_OPT_FOLLOW_BALL, TX_OPT_FOLLOW_BALL_HELP, followBall, TAG_NEW),
    HEAD_IF(TX_OPT_HEAD_MAIN_TABLES, ONLY_MAIN),
    CAMERA(TX_OPT_TILT, TX_OPT_TILT_HELP, pitch, 5, 55, 1, Degrees, ONLY_MAIN),
    CAMERA(TX_OPT_ZOOM, TX_OPT_ZOOM_HELP_FILLED, zoom, NX_ZOOM_MIN, NX_ZOOM_MAX, 5, Percent, ONLY_MAIN),
    CAMERA(TX_OPT_HEIGHT, TX_OPT_HEIGHT_HELP, look, -100, 100, 10, Plain, ONLY_MAIN),
    HEAD_IF(TX_OPT_HEAD_BONUS_BOARDS, ONLY_BONUS),
    CAMERA(TX_OPT_TILT, TX_OPT_TILT_HELP, bonusPitch, 5, 55, 1, Degrees, ONLY_BONUS),
    CAMERA(TX_OPT_ZOOM, TX_OPT_ZOOM_HELP_FILLED, bonusZoom, NX_ZOOM_MIN, NX_ZOOM_MAX, 5, Percent, ONLY_BONUS),
    CAMERA(TX_OPT_HEIGHT, TX_OPT_HEIGHT_HELP, bonusLook, -100, 100, 10, Plain, ONLY_BONUS),
};

static const Opt kRoom[] = {
#ifndef __SWITCH__
    SEG(TX_OPT_BLUR, TX_OPT_BLUR_HELP, roomBlur, kBlur),
#endif
    TOGGLE(TX_OPT_BACKBOX, TX_OPT_BACKBOX_HELP, backbox, TAG_NONE),
    TOGGLE(TX_OPT_CABINET_SCREEN, TX_OPT_CABINET_SCREEN_HELP, cabinetScreen, TAG_NEW),
};

enum { ICON_GAME, ICON_PAD, ICON_SOUND, ICON_PICTURE, ICON_CAMERA, ICON_ROOM };

static const struct
{
    int name;
    const Opt *rows;
    int count, icon;
} kTabs[] = {
    {TX_OPTIONS_TAB_GAME, kGame, sizeof(kGame) / sizeof(kGame[0]), ICON_GAME},
    {TX_OPTIONS_TAB_CONTROLS, kControls, sizeof(kControls) / sizeof(kControls[0]), ICON_PAD},
    {TX_OPTIONS_TAB_SOUND, kSound, sizeof(kSound) / sizeof(kSound[0]), ICON_SOUND},
    {TX_OPTIONS_TAB_PICTURE, kPicture, sizeof(kPicture) / sizeof(kPicture[0]), ICON_PICTURE},
    {TX_OPTIONS_TAB_CAMERA, kCamera, sizeof(kCamera) / sizeof(kCamera[0]), ICON_CAMERA},
    {TX_OPTIONS_TAB_ROOM, kRoom, sizeof(kRoom) / sizeof(kRoom[0]), ICON_ROOM},
};
#define OWN_TABS (int)(sizeof(kTabs) / sizeof(kTabs[0]))
#define TAB_COUNT (OWN_TABS + FE_ADDON_TABS) /* (fe_addon.h) */
#define MAX_ROWS 32

/* ---------- state ---------- */

static struct
{
    bool open, overlay, built;
    bool byTouch; /* the rows are those for playing with the finger */
    bool byKeys;  /* or with the keyboard */
    int tab, row;              /* row: index into rows[] (never a heading) */
    const Opt *rows[MAX_ROWS]; /* the tab's rows shown here */
    int count;
    float tabT, helpT, flashT, enterT, lastDrawT, appearT;
    float tabX, tabW, tabXV, tabWV; /* the tab thumb (springs) */
    float selY, selV;               /* the selection (content units) */
    float scroll, scrollGoal;
    bool follow;
    float k[MAX_ROWS], kv[MAX_ROWS]; /* each row's control (springs) */
    float stepT[MAX_ROWS];
    int stepDir;
    int repeat;
    unsigned frame;
    /* A binding being captured: as src/options.c's, the buttons (any of them) pressed in the
     * ten frames after the first (two at most). */
    int bind, bindWindow, bindCount;
    unsigned bindStart;
    uint16_t bindMask;
    bool configChanged;
    int playing; /* the sound test row playing (-1 none) */
    float playT;
} S = {.row = -1, .bind = -1, .playing = -1, .follow = true, .flashT = -100};

/* What the last frame put where (design units), for the touch controls. */
enum { HIT_TAB, HIT_ROW, HIT_SEG, HIT_DEC, HIT_INC, HIT_PLAY, HIT_TOGGLE, HIT_TRACK, HIT_RESET, HIT_BIND, HIT_CLOSE, HIT_PANEL, HIT_LIST };
#define MAX_OPT_HITS 160
static struct
{
    int kind, row, arg;
    float x0, y0, x1, y1;
} sHits[MAX_OPT_HITS];
static int sHitCount;
static float sUnit = 1;
static float sAbove; /* gFeUi's, of the frame drawn */
/* While the list is drawn: its rows answer only between these (y1 > y0). */
static float sHitClipY0, sHitClipY1;

static void Hit(int kind, int row, int arg, float cx, float cy, float w, float h)
{
    float y0 = cy - h / 2, y1 = cy + h / 2;

    if (sHitClipY1 > sHitClipY0)
        y0 = fmaxf(y0, sHitClipY0), y1 = fminf(y1, sHitClipY1);
    if (sHitCount >= MAX_OPT_HITS || y1 <= y0)
        return;
    sHits[sHitCount].kind = kind, sHits[sHitCount].row = row, sHits[sHitCount].arg = arg;
    sHits[sHitCount].x0 = cx - w / 2, sHits[sHitCount].x1 = cx + w / 2;
    sHits[sHitCount].y0 = y0, sHits[sHitCount].y1 = y1;
    sHitCount++;
}

static int HitAt(float x, float y, int skipKind)
{
    for (int i = sHitCount - 1; i >= 0; i--)
        if (sHits[i].kind != skipKind && x >= sHits[i].x0 && x < sHits[i].x1 && y >= sHits[i].y0 && y < sHits[i].y1)
            return i;
    return -1;
}

/* ---------- values ---------- */

static int ChoiceCount(const Opt *o)
{
    int n = 0;

    if (o->special == SPECIAL_BGM || o->special == SPECIAL_SE)
        return NxFrontend_SoundTestCount(o->special == SPECIAL_SE);
    if (o->special == SPECIAL_LANGUAGE)
        return FE_LANGUAGE_COUNT;
    if (o->choices == NULL)
        return 0;
    while (o->choices[n].text != TX_NONE || o->choices[n].as != NULL)
        n++;
    /* Those that fit, and one saved for a larger screen. */
    if (o->special == SPECIAL_CLASSIC_SCALE)
    {
        int most = NxClassic_MaxScale((int)lroundf(gFeUi.w * gFeUi.unit), (int)lroundf(gFeUi.h * gFeUi.unit));

        most = most > *o->value ? most : *o->value;
        n = n < most + 1 ? n : most + 1;
    }
    return n;
}

static const char *ChoiceText(const Opt *o, int v)
{
    if (o->special == SPECIAL_LANGUAGE)
        return kFeLanguages[v].name;
    return o->choices[v].as != NULL ? o->choices[v].as : FeText(o->choices[v].text);
}

/* The touch controls while the finger is the only control (a phone with no
 * controller): shown on, as they are, and not to be turned off. The row
 * stays, dimmed, so that its help says how to free it, and so that the
 * controls tab is not left empty (a phone hides the controller's rows). */
static bool Locked(const Opt *o)
{
    return o->value == &gNxSettings.touch && !NxTouch_Optional();
}

static int Value(const Opt *o)
{
    if (Locked(o))
        return 1;
    return o->value != NULL ? *o->value : 0;
}

/* What a stepper shows now. */
static const char *StepText(const Opt *o, char *buf, int size)
{
    if (o->format == NULL)
        return ChoiceText(o, Value(o));
    o->format(buf, size, Value(o) + 1);
    return buf;
}

#ifndef NX_FIXED_SCREEN
static void ListScreenModes(void)
{
    int n = 0, w, h;

    sModes[0] = (Choice){TX_OPT_RESOLUTION_WINDOW, NULL};
    sScreenMode = 0;
    while (n < 32 && NxPlatform_DisplayMode(n, &w, &h))
    {
        snprintf(sModeText[n], sizeof(sModeText[n]), "%dx%d", w, h);
        sModes[n + 1] = (Choice)AS(sModeText[n]);
        if (w == gNxSettings.screenWidth && h == gNxSettings.screenHeight)
            sScreenMode = n + 1;
        n++;
    }
    /* A size saved that the screen no longer lists: shown as it is. */
    if (sScreenMode == 0 && gNxSettings.screenWidth > 0 && n < 32)
    {
        snprintf(sModeText[n], sizeof(sModeText[n]), "%dx%d", gNxSettings.screenWidth, gNxSettings.screenHeight);
        sModes[n + 1] = (Choice)AS(sModeText[n]);
        sScreenMode = ++n;
    }
    sModes[n + 1] = (Choice)END;
}

static void ApplyScreenMode(void)
{
    int w = 0, h = 0;

    if (sScreenMode > 0 && sscanf(sModeText[sScreenMode - 1], "%dx%d", &w, &h) != 2)
        w = h = 0;
    gNxSettings.screenWidth = w, gNxSettings.screenHeight = h;
}
#endif

/* Where a row's control rests: the segment, the switch, the slider's
 * fraction. */
static float Target(const Opt *o)
{
    if (o->type == OPT_SLIDER)
        return (float)(Value(o) - o->min) / (o->max - o->min);
    return (float)Value(o);
}

/* Over a classic game's board. */
static bool ClassicBoard(void)
{
    return S.overlay && gNxClassic && NxPlatform_InputContext() != NX_INPUT_SCREEN;
}

/* The keyboard's Tab, which opens and closes them; a controller's has nothing
 * to do with them. */
static uint16_t TabKey(void)
{
    return NxPlatform_KeyboardLeads() ? KEY_Y : 0;
}

static void BuildRows(void)
{
    /* (A classic game's board has no camera, and the title no board.) */
    bool onBoard = S.overlay && !gNxClassic && NxPlatform_InputContext() != NX_INPUT_SCREEN;

    S.count = 0;
    S.byTouch = FeUi_ByTouch(), S.byKeys = NxPlatform_KeyboardLeads();
    for (int i = 0; S.tab < OWN_TABS && i < kTabs[S.tab].count && S.count < MAX_ROWS; i++)
    {
        const Opt *o = &kTabs[S.tab].rows[i];
        if (((o->flags & ONLY_SCREEN) && S.overlay) || ((o->flags & ONLY_PAD) && S.byTouch) ||
            ((o->flags & ONLY_3D) && ClassicBoard()) || (o->flags & (S.byKeys ? ONLY_CONTROLLER : ONLY_KEYS)) ||
            (onBoard && (o->flags & (NxTable_BonusCamera() ? ONLY_MAIN : ONLY_BONUS))))
            continue;
        S.rows[S.count++] = o;
    }
    for (int i = 0; i < S.count; i++)
        S.k[i] = Target(S.rows[i]), S.kv[i] = 0, S.stepT[i] = -100;
    S.built = true;
}

static int FirstRow(void)
{
    for (int i = 0; i < S.count; i++)
        if (S.rows[i]->type != OPT_HEAD)
            return i;
    return 0;
}

static void SetTab(int tab, bool sound)
{
    S.tab = (tab + TAB_COUNT) % TAB_COUNT;
    BuildRows();
    S.row = FirstRow();
    S.scroll = S.scrollGoal = 0;
    S.follow = true;
    S.tabT = S.helpT = gFeUi.t;
    S.selY = -1; /* placed without moving */
    S.bind = -1;
    if (sound)
        NxSfx_Play(NX_SFX_TAB);
}

static void MenuSound(int which)
{
    /* Over a frozen game its sound engine does not run. */
    if (!S.overlay)
        NxFrontend_MenuSound(which);
}

static void Changed(const Opt *o)
{
    if (o->special == SPECIAL_CONFIG)
    {
        NxFrontend_SetButtonConfig(sConfig);
        S.configChanged = true;
        return;
    }
    if (o->special == SPECIAL_BGM || o->special == SPECIAL_SE)
        return;
#ifndef NX_FIXED_SCREEN
    if (o->special == SPECIAL_SCREEN_MODE)
        ApplyScreenMode();
#endif
    /* Turned on or to another level, it rumbles a moment at it, as the
     * original's option did. */
    if (o->value == &gNxSettings.rumble && gNxSettings.rumble)
        NxPlatform_RumbleTest();
    NxSettings_MarkChanged();
}

static void ResetLook(void)
{
    NxSettings keep = gNxSettings;
    NxSettings_Defaults(&gNxSettings);
    /* Everything that is not the look stays. */
    gNxSettings.language = keep.language, gNxSettings.view = keep.view;
    gNxSettings.pitch = keep.pitch, gNxSettings.zoom = keep.zoom;
    gNxSettings.look = keep.look, gNxSettings.bonusPitch = keep.bonusPitch;
    gNxSettings.bonusZoom = keep.bonusZoom, gNxSettings.bonusLook = keep.bonusLook;
    gNxSettings.followBall = keep.followBall;
    gNxSettings.resolution = keep.resolution;
    gNxSettings.screenWidth = keep.screenWidth, gNxSettings.screenHeight = keep.screenHeight;
    gNxSettings.fullscreen = keep.fullscreen, gNxSettings.orientation = keep.orientation;
    gNxSettings.touch = keep.touch, gNxSettings.touchLook = keep.touchLook;
    gNxSettings.touchClear = keep.touchClear, gNxSettings.rumble = keep.rumble;
    gNxSettings.classic = keep.classic, gNxSettings.classicScale = keep.classicScale;
    gNxSettings.volume = keep.volume, gNxSettings.uiVolume = keep.uiVolume;
    gNxSettings.classicMusic = keep.classicMusic;
    gNxSettings.hints = keep.hints, gNxSettings.reduceMotion = keep.reduceMotion;
    gNxSettings.launchCamera = keep.launchCamera, gNxSettings.hand = keep.hand;
    gNxSettings.guideSeen = keep.guideSeen, gNxSettings.swapButtons = keep.swapButtons;
    gNxSettings.shoulders = keep.shoulders, gNxSettings.shoulderKeys = keep.shoulderKeys;
    memcpy(gNxSettings.bind, keep.bind, sizeof(keep.bind));
    gNxSettings.updates = keep.updates, gNxSettings.updateAsked = keep.updateAsked;
    gNxSettings.versionPlayed = keep.versionPlayed, gNxSettings.gameboyAsked = keep.gameboyAsked;
    NxSettings_MarkChanged();
    NxSfx_Play(NX_SFX_TOGGLE_ON);
    S.flashT = gFeUi.t; /* the rows flash */
}

static void StartBind(int input)
{
    NxButtons_StartOwn(); /* (as the one in use) */
    sConfig = NxFrontend_ButtonConfig();
    S.bind = input;
    S.bindWindow = S.bindCount = 0;
    S.bindMask = 0;
    S.bindStart = S.frame;
    S.configChanged = true;
    MenuSound(1);
}

static void StepBind(uint16_t pressed, uint16_t held)
{
    if (pressed & KEY_START || S.frame - S.bindStart > 60 * 8)
    {
        S.bind = -1;
        MenuSound(2);
        return;
    }
    if (S.bindWindow == 0 && (pressed & ~KEY_START))
    {
        S.bindWindow = 10;
        MenuSound(1);
    }
    if (S.bindWindow == 0)
        return;
    for (int i = 0; i < 16 && S.bindCount < 2; i++)
    {
        uint16_t key = (uint16_t)(held & (1u << i));
        if (key && key != KEY_START && !(S.bindMask & key))
            S.bindMask |= key, S.bindCount++;
    }
    if (--S.bindWindow == 0)
    {
        if (S.bindMask != 0)
            NxButtons_Bind(S.bind, S.bindMask);
        S.bind = -1;
    }
}

/* d -1 / 1: left / right; viaA: A pressed on the row. */
static void Change(int row, int d, bool viaA)
{
    const Opt *o;
    int v, n;

    if (row < 0 || row >= S.count)
        return;
    o = S.rows[row];
    switch (o->type)
    {
    case OPT_SEG:
        n = ChoiceCount(o);
        v = viaA ? (Value(o) + 1) % n : Value(o) + d;
        if (v < 0 || v >= n || v == Value(o))
            return;
        *o->value = v;
        NxSfx_Play(NX_SFX_SLIDER);
        break;
    case OPT_STEP:
        if (viaA && (o->special == SPECIAL_BGM || o->special == SPECIAL_SE))
        {
            NxFrontend_SoundTest(o->special == SPECIAL_SE, Value(o));
            S.playing = row, S.playT = gFeUi.t;
            return;
        }
        n = ChoiceCount(o);
        if (n <= 1)
            return;
        v = (Value(o) + (d != 0 ? d : 1) + n) % n;
        *o->value = v;
        S.stepT[row] = gFeUi.t, S.stepDir = d < 0 ? -1 : 1;
        NxSfx_Play(NX_SFX_SLIDER);
        break;
    case OPT_TOGGLE:
        if (Locked(o))
            return;
        v = viaA ? !Value(o) : d > 0;
        if (v == Value(o))
            return;
        *o->value = v;
        NxSfx_Play(v ? NX_SFX_TOGGLE_ON : NX_SFX_TOGGLE_OFF);
        break;
    case OPT_SLIDER:
        if (viaA)
            return;
        v = Value(o) + d * o->step;
        if (v < o->min || v > o->max)
            return;
        *o->value = v;
        NxSfx_Play(NX_SFX_SLIDER);
        break;
    case OPT_RESET:
        if (viaA)
            ResetLook();
        return;
    case OPT_CREDITS:
        if (viaA)
            FeCredits_Open();
        return;
    case OPT_UPDATE:
        if (viaA && o->arg == NEWS)
            FeNews_Open();
        else if (viaA && o->arg == GAMEBOY)
            FeAddGb_Open(FE_ADDGB_OPTIONS);
#ifdef ROM_IMPORT
        else if (viaA)
            FeUpdate_Open();
#endif
        return;
    case OPT_BIND:
        if (viaA)
            StartBind(o->arg);
        return;
    default:
        return;
    }
    Changed(o);
}

static void SetSlider(int row, float k)
{
    const Opt *o = S.rows[row];
    int v = o->min + (int)lroundf(FeUi_Clamp01(k) * (o->max - o->min) / o->step) * o->step;

    if (v != *o->value)
    {
        *o->value = v;
        NxSfx_Play(NX_SFX_SLIDER);
        Changed(o);
    }
}

static void SelectRow(int row)
{
    if (row == S.row || row < 0 || row >= S.count || S.rows[row]->type == OPT_HEAD)
        return;
    S.row = row;
    S.follow = true;
    S.helpT = gFeUi.t;
}

static void Move(int d)
{
    int next = S.row;

    do
        next = (next + d + S.count) % S.count;
    while (S.rows[next]->type == OPT_HEAD && next != S.row);
    if (next == S.row)
        return;
    S.row = next;
    S.follow = true;
    S.helpT = gFeUi.t;
    if (S.overlay)
        NxSfx_Play(NX_SFX_SLIDER);
    else
        MenuSound(0);
}

/* ---------- opening and closing ---------- */

void FeOptions_Open(bool overlay)
{
    /* The title's options screen draws itself before the game takes its
     * keys (during the wipe): opening it then goes on from what shows. */
    bool shown = !overlay && !S.overlay && S.built && gFeUi.t - S.lastDrawT < .5f;

    if (S.open)
        return;
    S.open = true;
    S.overlay = overlay;
    sConfig = NxFrontend_ButtonConfig();
#ifndef NX_FIXED_SCREEN
    ListScreenModes();
#endif
    S.bind = -1, S.playing = -1;
    S.configChanged = false;
    FeCredits_Close();
    S.repeat = 0;
    S.appearT = -1; /* set by the first frame drawn */
    if (!shown)
    {
        int row = S.row;
        SetTab(S.tab, false);
        if (row > 0 && row < S.count && S.rows[row]->type != OPT_HEAD)
            S.row = row;
    }
}

bool FeOptions_IsOpen(void)
{
    return S.open;
}

bool FeOptions_Capturing(void)
{
    return S.open && S.bind >= 0;
}

bool FeOptions_Overlay(void)
{
    return S.open && S.overlay;
}

static void Close(void)
{
    S.open = false;
    S.bind = -1;
    FeCredits_Close();
    NxSettings_Save();
    /* On the title menu's screen the game writes the save as it leaves. */
    if (S.configChanged && S.overlay)
        NxFrontend_SaveOptions();
    S.configChanged = false;
}

/* A controller taken up, or put down: its rows come or go, before its first
 * press is for one of them. A row that has another in its place there (L and
 * R's) leaves the choice on it. */
static void FollowDevice(void)
{
    const Opt *chosen = S.row >= 0 && S.row < S.count ? S.rows[S.row] : NULL;
    int same = -1;

    if (!S.built || S.bind >= 0 || (S.byTouch == FeUi_ByTouch() && S.byKeys == NxPlatform_KeyboardLeads()))
        return;
    BuildRows();
    S.row = -1;
    for (int i = 0; i < S.count && chosen != NULL; i++)
    {
        if (S.rows[i] == chosen)
            S.row = i;
        else if (S.rows[i]->label == chosen->label)
            same = i;
    }
    if (S.row < 0)
        S.row = same >= 0 ? same : FirstRow();
    S.selY = -1, S.follow = true;
}

bool FeOptions_Update(uint16_t pressed, uint16_t held)
{
    uint16_t keys = pressed;

    if (!S.open)
        return false;
    FollowDevice();
    S.frame++;
    if (S.bind >= 0)
    {
        StepBind(pressed, held);
        return true;
    }
    if (FeCredits_IsOpen())
    {
        /* B goes back to the options; over a game the keys that close them
         * still do. */
        if (S.overlay && (pressed & (TabKey() | KEY_SELECT | KEY_START)))
            Close();
        else
            FeCredits_Update(pressed, held);
        return S.open;
    }
    if (FeAddon_IsOpen())
    {
        FeAddon_Update(pressed, held);
        return true;
    }
    /* Held directions repeat after a pause. */
    if (held & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT))
        S.repeat++;
    else
        S.repeat = 0;
    if (S.repeat > 18 && S.repeat % 5 == 0)
        keys |= held & (KEY_UP | KEY_DOWN | KEY_LEFT | KEY_RIGHT);
    if (S.tab >= OWN_TABS)
    {
        if (FeAddon_TabKeys(pressed, keys))
            return true;
        keys = 0;
    }
    if (keys & KEY_UP)
        Move(-1);
    else if (keys & KEY_DOWN)
        Move(1);
    if (pressed & (KEY_L | KEY_ZL))
        SetTab(S.tab - 1, true);
    else if (pressed & (KEY_R | KEY_ZR))
        SetTab(S.tab + 1, true);
    if (keys & KEY_LEFT)
        Change(S.row, -1, false);
    else if (keys & KEY_RIGHT)
        Change(S.row, 1, false);
    if ((pressed & KEY_A) && S.count > 0)
        Change(S.row, 0, true);
    if (pressed & (S.overlay ? (KEY_B | TabKey() | KEY_SELECT | KEY_START) : KEY_B))
        Close();
    return S.open;
}

/* ---------- drawing ---------- */

#define C_LINE FE_HEX(0xdde4f0, 1)
#define C_TRACK FE_HEX(0xe7edf7, 1)
#define C_GREY FE_HEX(0x6a7593, 1)
#define C_INK FE_HEX(0x47536f, 1)

/* A damped spring towards goal (a little overshoot), or there at once. */
static void Spring(float *x, float *v, float goal)
{
    float dt = fminf(gFeUi.dt, 1 / 30.0f);

    if (gNxSettings.reduceMotion || *x < -50)
    {
        *x = goal, *v = 0;
        return;
    }
    *v += (goal - *x) * 320 * dt;
    *v *= expf(-22 * dt);
    *x += *v * dt;
}

static void Chevron(float x, float y, float s, int dir, FeCol c, float alpha)
{
    /* dir: -1 left, 1 right, -2 up, 2 down. */
    float w = s * .16f;

    if (dir == -1 || dir == 1)
    {
        FeUi_Line(x - dir * s * .2f, y - s * .38f, x + dir * s * .2f, y, w, c);
        FeUi_Line(x + dir * s * .2f, y, x - dir * s * .2f, y + s * .38f, w, c);
    }
    else
    {
        int d = dir / 2;
        FeUi_Line(x - s * .38f, y - d * s * .2f, x, y + d * s * .2f, w, c);
        FeUi_Line(x, y + d * s * .2f, x + s * .38f, y - d * s * .2f, w, c);
    }
    FeUi_Flush(FE_ID, alpha);
}

static void Triangle(float x, float y, float s, int dir, FeCol c)
{
    /* A filled arrow head pointing dir (as Chevron), centred on (x, y). */
    float a = s * .5f, b = s * .43f;

    if (dir == 1)
        FeUi_V(x - b, y - a, c), FeUi_V(x + b, y, c), FeUi_V(x - b, y + a, c);
    else if (dir == -1)
        FeUi_V(x + b, y - a, c), FeUi_V(x - b, y, c), FeUi_V(x + b, y + a, c);
    else if (dir == -2)
        FeUi_V(x - a, y + b, c), FeUi_V(x, y - b, c), FeUi_V(x + a, y + b, c);
    else
        FeUi_V(x - a, y - b, c), FeUi_V(x, y + b, c), FeUi_V(x + a, y - b, c);
}

static void Icon(int icon, float x, float y, float s, FeCol c, float alpha)
{
    float w = s * .11f;
    FeCol none = FeUi_A(c, 0);

    switch (icon)
    {
    case ICON_GAME: /* a pokeball */
        FeUi_Ring(x, y, s * .4f, w, c);
        FeUi_Line(x - s * .4f, y, x - s * .13f, y, w, c);
        FeUi_Line(x + s * .13f, y, x + s * .4f, y, w, c);
        FeUi_Ring(x, y, s * .13f, w, c);
        break;
    case ICON_PAD:
        FeUi_Flush(FE_ID, alpha);
        FeUi_Box(FeUi_T(x, y), s * .92f, s * .56f, s * .28f, none, none, c, w, alpha);
        FeUi_Line(x - s * .3f, y, x - s * .1f, y, w, c);
        FeUi_Line(x - s * .2f, y - s * .1f, x - s * .2f, y + s * .1f, w, c);
        FeUi_Disc(x + s * .16f, y + s * .05f, s * .06f, c);
        FeUi_Disc(x + s * .27f, y - s * .06f, s * .06f, c);
        break;
    case ICON_SOUND:
        FeUi_Quad4(x - s * .38f, y - s * .12f, x - s * .2f, y - s * .12f, x - s * .2f, y + s * .12f, x - s * .38f,
                   y + s * .12f, c, c, c, c);
        FeUi_Quad4(x - s * .2f, y - s * .12f, x + s * .02f, y - s * .32f, x + s * .02f, y + s * .32f, x - s * .2f,
                   y + s * .12f, c, c, c, c);
        FeUi_Arc(x + s * .02f, y, s * .2f, w, FE_PI / 2 - .8f, FE_PI / 2 + .8f, c);
        FeUi_Arc(x + s * .02f, y, s * .36f, w, FE_PI / 2 - .8f, FE_PI / 2 + .8f, c);
        break;
    case ICON_PICTURE:
        FeUi_Flush(FE_ID, alpha);
        FeUi_Box(FeUi_T(x, y), s * .86f, s * .68f, s * .12f, none, none, c, w, alpha);
        FeUi_V(x - s * .3f, y + s * .22f, c), FeUi_V(x - s * .08f, y - s * .08f, c), FeUi_V(x + s * .12f, y + s * .22f, c);
        FeUi_V(x + s * .02f, y + s * .22f, c), FeUi_V(x + s * .16f, y + s * .02f, c), FeUi_V(x + s * .32f, y + s * .22f, c);
        FeUi_Disc(x + s * .18f, y - s * .13f, s * .07f, c);
        break;
    case ICON_CAMERA:
        FeUi_Flush(FE_ID, alpha);
        FeUi_Box(FeUi_T(x, y + s * .05f), s * .86f, s * .58f, s * .12f, none, none, c, w, alpha);
        FeUi_Rect(x - s * .16f, y - s * .33f, s * .32f, s * .12f, c);
        FeUi_Ring(x, y + s * .05f, s * .15f, w, c);
        break;
    default: /* the room: a house */
        FeUi_Line(x - s * .42f, y - s * .02f, x, y - s * .4f, w, c);
        FeUi_Line(x, y - s * .4f, x + s * .42f, y - s * .02f, w, c);
        FeUi_Line(x - s * .28f, y - s * .12f, x - s * .28f, y + s * .36f, w, c);
        FeUi_Line(x + s * .28f, y - s * .12f, x + s * .28f, y + s * .36f, w, c);
        FeUi_Line(x - s * .28f, y + s * .36f, x + s * .28f, y + s * .36f, w, c);
        FeUi_Rect(x - s * .08f, y + s * .1f, s * .16f, s * .26f, c);
        break;
    }
    FeUi_Flush(FE_ID, alpha);
}

/* Text broken into lines of at most width (FeUi_BreakLine); returns the
 * lines drawn. */
static int Wrapped(const char *s, float x, float y, float width, float size, float lineH, FeCol c, int maxLines,
                   float alpha)
{
    char line[256];
    int lines = 0;

    while (*s && lines < maxLines)
    {
        s = FeUi_BreakLine(s, width, size, FE_FONT_BOLD | FE_BREAK_SPACES, line, sizeof(line));
        FeUi_Text(line, FE_ID, x, y + lines++ * lineH, size, FE_FONT_BOLD, c, 0, alpha);
    }
    return lines;
}

static const int kTagText[] = {TX_NONE, TX_OPTIONS_TAG_GBA, TX_OPTIONS_TAG_NEW, TX_OPTIONS_TAG_PC};
#define TAG_MOST 150 /* (a language's longer words in smaller letters) */

static float TagWidth(int tag)
{
    return fminf(FeUi_TextWidth(FeText(kTagText[tag]), 16, FE_FONT_BLACK), TAG_MOST - 20) + 20;
}

/* What a tag takes beside its label (as much as before languages for the
 * English ones). */
static float TagRoom(int tag)
{
    return tag == TAG_NONE ? 0 : fmaxf(110, TagWidth(tag) + 14);
}

static void Tag(int tag, float x, float y, float alpha)
{
    FeCol c = tag == TAG_GBA ? FE_HEX(0xb07800, 1) : tag == TAG_NEW ? FE_HEX(0x0d8c45, 1) : C_GREY;
    FeCol b = tag == TAG_GBA ? FE_HEX(0xe0b240, 1) : tag == TAG_NEW ? FE_HEX(0x2fd36b, 1) : FE_HEX(0xa9b2c8, 1);
    const char *s = FeText(kTagText[tag]);
    float w = TagWidth(tag);

    FeUi_Box(FeUi_T(x + w / 2, y), w, 30, 8, FeUi_A(FE_WHITE, 0), FeUi_A(FE_WHITE, 0), b, 2.5f, alpha);
    FeUi_TextFit(s, FE_ID, x + w / 2, y, 16, FE_FONT_BLACK, c, .5f, alpha, w - 20);
}

typedef struct
{
    float x, y, w, h;
} Box;

typedef struct
{
    Box panel;   /* the overlay's panel (w 0: none) */
    float badgeY;
    Box tabs;    /* the tab bar's room */
    Box list;    /* the rows' viewport */
    Box help;
    Box preview; /* w 0: none */
    bool stacked; /* rows: the label above the control */
    float rowH, gap, headH;
} Layout;

static Layout MakeLayout(float appear)
{
    Layout L;
    float w = gFeUi.w, h = gFeUi.h;

    memset(&L, 0, sizeof(L));
    if (!S.overlay)
    {
        L.badgeY = gFeUi.land ? 76 : 110;
        if (gFeUi.land)
        {
            float pw = fminf(620, w * .3f), bottom = h - 130;
            L.tabs = (Box){80, 140, w - 160, 92};
            L.preview = (Box){w - 80 - pw, 262, pw, bottom - 262};
            L.list = (Box){80, 262, w - 160 - pw - 40, bottom - 262 - 150};
            L.help = (Box){80, bottom - 128, L.list.w, 128};
        }
        else
        {
            float bottom = h - 170;
            L.tabs = (Box){30, 186, w - 60, 92};
            L.list = (Box){30, 310, w - 60, bottom - 310 - 180};
            L.help = (Box){30, bottom - 160, w - 60, 160};
        }
    }
    else
    {
        float e = FeUi_OutCubic(appear);
        if (gFeUi.land)
        {
            float pw = fminf(1060, w * .55f), off = (1 - e) * -(pw + 80);
            L.panel = (Box){36 + off, 36, pw, h - 72};
        }
        else
        {
            float top = h * .34f - gFeUi.foot, off = (1 - e) * (h - top + 40);
            L.panel = (Box){24, top + off, w - 48, h - top - 24 - 130};
        }
        L.badgeY = L.panel.y + 64;
        L.tabs = (Box){L.panel.x + 24, L.panel.y + 118, L.panel.w - 48, 92};
        L.help = (Box){L.panel.x + 28, L.panel.y + L.panel.h - 28 - 128, L.panel.w - 56, 128};
        L.list = (Box){L.panel.x + 28, L.panel.y + 238, L.panel.w - 56, L.help.y - 22 - (L.panel.y + 238)};
    }
    L.stacked = L.list.w < 900;
    L.rowH = L.stacked ? 168 : 96;
    L.gap = 12;
    L.headH = 60;
    return L;
}

static float RowTop(const Layout *L, int row)
{
    float y = 0;

    for (int i = 0; i < row; i++)
        y += S.rows[i]->type == OPT_HEAD ? L->headH : L->rowH + L->gap;
    return y;
}

static float ContentHeight(const Layout *L)
{
    return RowTop(L, S.count);
}

static const char *TabName(int tab)
{
    return tab < OWN_TABS ? FeText(kTabs[tab].name) : FeAddon_TabName();
}

static void TabIcon(int tab, float x, float y, float s, FeCol c, float alpha)
{
    if (tab < OWN_TABS)
        Icon(kTabs[tab].icon, x, y, s, c, alpha);
    else
    {
        FeAddon_TabIcon(x, y, s, c.r, c.g, c.b);
        FeUi_Flush(FE_ID, alpha);
    }
}

static void Tabs(const Layout *L, float alpha)
{
    float iconS = 36, pad = 26, gap = 6, th = 76, font = 30;
    float widths[TAB_COUNT], total = 0, room = L->tabs.w - 2 * 74 - 20;
    bool compact = false;
    float x, cy = L->tabs.y + L->tabs.h / 2;

    for (int i = 0; i < TAB_COUNT; i++)
        total += widths[i] = pad * 2 + iconS + 12 + FeUi_TextWidth(TabName(i), font, FE_FONT_BLACK);
    total += gap * (TAB_COUNT - 1) + 20;
    if (total > room)
    {
        compact = true;
        total = 20 + gap * (TAB_COUNT - 1);
        for (int i = 0; i < TAB_COUNT; i++)
        {
            if (i != S.tab)
                widths[i] = pad * 2 + iconS;
            total += widths[i];
        }
    }
    x = L->tabs.x + L->tabs.w / 2 - total / 2 + 10;
    FeUi_Shadow(FeUi_T(L->tabs.x + L->tabs.w / 2, cy + 8), total, th + 20, (th + 20) / 2, 24, FE_HEX(0x101e46, .15f * alpha));
    FeUi_Box(FeUi_T(L->tabs.x + L->tabs.w / 2, cy), total, th + 20, (th + 20) / 2, FeUi_A(FE_WHITE, .8f),
             FeUi_A(FE_WHITE, .8f), FE_WHITE, 0, alpha);
    {
        /* The thumb springs to the tab. */
        float tx = x, goalX, goalW = widths[S.tab];

        for (int i = 0; i < S.tab; i++)
            tx += widths[i] + gap;
        goalX = tx + goalW / 2;
        if (S.tabW <= 0)
            S.tabX = goalX, S.tabW = goalW;
        Spring(&S.tabX, &S.tabXV, goalX);
        Spring(&S.tabW, &S.tabWV, goalW);
        FeUi_Shadow(FeUi_T(S.tabX, cy + 6), S.tabW, th, th / 2, 16, FE_HEX(0x2350a6, .4f * alpha));
        FeUi_Box(FeUi_T(S.tabX, cy), S.tabW, th, th / 2, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 0, alpha);
    }
    for (int i = 0; i < TAB_COUNT; i++)
    {
        float on = FeUi_Clamp01(1 - fabsf(S.tabX - (x + widths[i] / 2)) / fmaxf(widths[i], 1));
        FeCol c = FeUi_Mix(FE_NAVY, FE_WHITE, on);

        if (compact && i != S.tab)
            TabIcon(i, x + widths[i] / 2, cy, iconS, c, alpha);
        else
        {
            TabIcon(i, x + pad + iconS / 2, cy, iconS, c, alpha);
            FeUi_Text(TabName(i), FE_ID, x + pad + iconS + 12, cy, font, FE_FONT_BLACK, c, 0, alpha);
        }
        Hit(HIT_TAB, -1, i, x + widths[i] / 2, cy, widths[i] + gap, th + 20);
        x += widths[i] + gap;
    }
    FeUi_Glyph(FE_BTN_L, L->tabs.x + L->tabs.w / 2 - total / 2 - 46, cy, 44, alpha);
    FeUi_Glyph(FE_BTN_R, L->tabs.x + L->tabs.w / 2 + total / 2 + 46, cy, 44, alpha);
    if (FeUi_ByTouch())
        return;
    Hit(HIT_TAB, -1, (S.tab + TAB_COUNT - 1) % TAB_COUNT, L->tabs.x + L->tabs.w / 2 - total / 2 - 46, cy, 80, 80);
    Hit(HIT_TAB, -1, (S.tab + 1) % TAB_COUNT, L->tabs.x + L->tabs.w / 2 + total / 2 + 46, cy, 80, 80);
}

/* ---- the controls, right-aligned at rx (centred on cy); room: the width
 * they may take ---- */

static void Segmented(int row, const Opt *o, float rx, float cy, float room, bool full, float alpha)
{
    int n = ChoiceCount(o);
    float font = 26, ow = 110, h = 84, total, x0;

    for (int j = 0; j < n; j++)
        ow = fmaxf(ow, FeUi_TextWidth(ChoiceText(o, j), font, FE_FONT_BLACK) + 44);
    total = n * ow + 12;
    if (full || total > room)
    {
        float fit = full ? room : fminf(total, room);
        font *= fminf(1, (fit - 12) / n / ow);
        ow = (fit - 12) / n, total = fit;
    }
    x0 = rx - total;
    FeUi_Box(FeUi_T(x0 + total / 2, cy), total, h, h / 2, C_TRACK, C_TRACK, FE_WHITE, 0, alpha);
    {
        float tx = x0 + 6 + S.k[row] * ow + ow / 2;
        FeUi_Shadow(FeUi_T(tx, cy + 4), ow, h - 12, (h - 12) / 2, 12, FE_HEX(0x2350a6, .4f * alpha));
        FeUi_Box(FeUi_T(tx, cy), ow, h - 12, (h - 12) / 2, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 0, alpha);
    }
    for (int j = 0; j < n; j++)
    {
        float on = FeUi_Clamp01(1 - fabsf(S.k[row] - j));
        float cx = x0 + 6 + j * ow + ow / 2;

        FeUi_Text(ChoiceText(o, j), FE_ID, cx, cy, font, FE_FONT_BLACK, FeUi_Mix(C_INK, FE_WHITE, on), .5f, alpha);
        Hit(HIT_SEG, row, j, cx, cy, ow, h + 10);
    }
}

static void RoundButton(float x, float y, float r, FeCol fill, int dir, FeCol mark, float alpha)
{
    FeUi_Disc(x, y, r, fill);
    FeUi_Flush(FE_ID, alpha);
    if (dir == 0)
    {
        Triangle(x + r * .08f, y, r * .7f, 1, mark);
        FeUi_Flush(FE_ID, alpha);
    }
    else
        Chevron(x, y, r * .9f, dir, mark, alpha);
}

static void Stepper(int row, const Opt *o, float rx, float cy, float room, float alpha)
{
    bool play = o->special == SPECIAL_BGM || o->special == SPECIAL_SE;
    float r = 36, vw = 220, x;
    char buf[32];
    int n = ChoiceCount(o);

    for (int j = 0; j < n && o->format == NULL; j++)
        vw = fmaxf(vw, FeUi_TextWidth(ChoiceText(o, j), 28, FE_FONT_BLACK) + 30);
    vw = fminf(vw, room - 2 * (2 * r + 10) - (play ? 2 * r + 10 : 0));
    x = rx;
    if (play)
    {
        bool playing = S.playing == row && gFeUi.t - S.playT < (o->special == SPECIAL_SE ? 1.5f : 8);
        float s = playing ? 1 + .08f * sinf(gFeUi.t * 10) : 1;
        RoundButton(x - r, cy, r * s, playing ? FE_GREEN : FE_NAVY, 0, FE_WHITE, alpha);
        Hit(HIT_PLAY, row, 0, x - r, cy, 2 * r + 10, 2 * r + 10);
        x -= 2 * r + 10;
    }
    RoundButton(x - r, cy, r, C_TRACK, 1, FE_NAVY, alpha);
    Hit(HIT_INC, row, 0, x - r, cy, 2 * r + 10, 2 * r + 10);
    x -= 2 * r + 10;
    {
        float k = FeUi_OutCubic(FeUi_Tw(gFeUi.t, S.stepT[row], .28f));
        float cx = x - vw / 2, dy = (1 - k) * 34 * S.stepDir;
        const char *s = StepText(o, buf, sizeof(buf));
        float size = fminf(28, 28 * (vw - 10) / fmaxf(1, FeUi_TextWidth(s, 28, FE_FONT_BLACK)));

        FeUi_Text(s, FE_ID, cx, cy + dy, size, FE_FONT_BLACK, FE_NAVY, .5f, alpha * (gNxSettings.reduceMotion ? 1 : k));
        x -= vw;
    }
    RoundButton(x - 10 - r, cy, r, C_TRACK, -1, FE_NAVY, alpha);
    Hit(HIT_DEC, row, 0, x - 10 - r, cy, 2 * r + 10, 2 * r + 10);
}

static void Toggle(int row, float rx, float cy, float alpha)
{
    float w = 140, h = 74, k = S.k[row], kc = FeUi_Clamp01(k);
    float x0 = rx - w, kx = x0 + h / 2 + k * (w - h);
    FeCol track = FeUi_Mix(FE_HEX(0xc9d3e6, 1), FE_GREEN, kc);

    FeUi_Box(FeUi_T(x0 + w / 2, cy), w, h, h / 2, track, track, FE_WHITE, 0, alpha);
    FeUi_Disc(kx, cy + 4, h / 2 - 6, FE_HEX(0x000000, .18f));
    FeUi_Disc(kx, cy, h / 2 - 7, FE_WHITE);
    FeUi_Flush(FE_ID, alpha);
    Hit(HIT_TOGGLE, row, 0, x0 + w / 2, cy, w + 20, h + 20);
}

static void Slider(int row, const Opt *o, float rx, float cy, float room, float alpha)
{
    char buf[24];
    float vw = 120, tw = fminf(380, room - vw - 30), x1 = rx - vw - 24, x0 = x1 - tw, k = FeUi_Clamp01(S.k[row]);

    o->format(buf, sizeof(buf), Value(o));
    FeUi_Text(buf, FE_ID, rx, cy, 30, FE_FONT_BLACK, FE_NAVY, 1, alpha);
    FeUi_Box(FeUi_T(x0 + tw / 2, cy), tw, 18, 9, C_TRACK, C_TRACK, FE_WHITE, 0, alpha);
    if (k > 0)
        FeUi_Box(FeUi_T(x0 + tw * k / 2, cy), fmaxf(18, tw * k), 18, 9, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 0, alpha);
    FeUi_Disc(x0 + tw * k, cy + 4, 30, FE_HEX(0x000000, .15f));
    FeUi_Disc(x0 + tw * k, cy, 29, FE_BLUE_TOP);
    FeUi_Disc(x0 + tw * k, cy, 22, FE_WHITE);
    FeUi_Flush(FE_ID, alpha);
    /* The track and 30 units beyond each end (FeOptions_Touch). */
    Hit(HIT_TRACK, row, 0, x0 + tw / 2, cy, tw + 60, 80);
}

static void ResetButton(int row, float rx, float cy, bool sel, const char *word, float alpha)
{
    float size = FeUi_FitSize(word, 340, 28, FE_FONT_BLACK), h = 76, w = FeUi_TextWidth(word, size, FE_FONT_BLACK) + 68;
    float cx = rx - w / 2;

    if (sel)
        FeUi_Box(FeUi_T(cx, cy), w + 14, h + 14, (h + 14) / 2, FeUi_A(FE_WHITE, 0), FeUi_A(FE_WHITE, 0), FE_YELLOW, 5,
                 alpha);
    FeUi_Box(FeUi_T(cx, cy), w, h, h / 2, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 0, alpha);
    FeUi_Text(word, FE_ID, cx, cy, size, FE_FONT_BLACK, FE_WHITE, .5f, alpha);
    Hit(HIT_RESET, row, 0, cx, cy, w + 10, h + 10);
}

/* The buttons that press one of the board's inputs now, as they are set and by
 * themselves, as a text of glyphs. */
static const char *ActsText(int input)
{
    static char text[96];
    bool keyboard = gFeUi.glyphs == FE_GLYPHS_KEYBOARD;
    NxButtons now;
    size_t n = 0;

    NxButtons_Now(&now, ClassicBoard());
    text[0] = 0;
    for (int i = 0; i < 3; i++)
    {
        uint16_t keys = now.acts[input][i];
        const char *between = n > 0 ? " / " : "";

        if (keys == 0 || (keyboard && (keys & (NX_KEY_STICK_LEFT | NX_KEY_STICK_RIGHT)))) /* (it has no stick) */
            continue;
        for (int j = 0; j < 16; j++)
            if (keys & NxButtons_Nth(j))
            {
                n += (size_t)snprintf(text + n, sizeof(text) - n, "%s%s", between, FeUi_KeyIcon(NxButtons_Nth(j)));
                between = "+";
            }
    }
    return n > 0 ? text : "-";
}

static void Binding(int row, const Opt *o, float rx, float cy, float room, float alpha)
{
    float x = rx, h = 64;

    if (S.bind == o->arg)
    {
        const char *s = S.bindWindow > 0 ? "…" : FeText(TX_OPTIONS_PRESS_BUTTON);
        float size = FeUi_FitSize(s, 340, 26, FE_FONT_BLACK), blink = fmodf(gFeUi.t, .7f) < .45f ? 1 : .35f;
        float w = FeUi_TextWidth(s, size, FE_FONT_BLACK) + 50;

        FeUi_Box(FeUi_T(x - w / 2, cy + 5), w, h, 18, FE_BLUE_TOP, FE_BLUE_TOP, FE_BLUE_TOP, 0, alpha);
        FeUi_Box(FeUi_T(x - w / 2, cy), w, h, 18, FE_WHITE, FE_WHITE, FE_BLUE_TOP, 4, alpha);
        FeUi_Text(s, FE_ID, x - w / 2, cy, size, FE_FONT_BLACK, FE_BLUE_TOP, .5f, alpha * blink);
        Hit(HIT_BIND, row, 0, x - w / 2, cy, w, h + 20);
        return;
    }
    {
        const char *s = ActsText(o->arg);
        float size = FeUi_FitSize(s, room, 40, FE_FONT_BLACK);

        FeUi_Text(s, FE_ID, rx - 8, cy, size, FE_FONT_BLACK, FE_NAVY, 1, alpha);
        x = rx - 8 - fmaxf(80, FeUi_TextWidth(s, size, FE_FONT_BLACK));
    }
    Hit(HIT_BIND, row, 0, (x + rx) / 2, cy, rx - x + 20, h + 20);
}

static const char *KeysText(int id);

static void Row(const Layout *L, int row, float ry, float alpha)
{
    const Opt *o = S.rows[row];
    float rh = L->rowH, x = L->list.x, w = L->list.w, cy = ry + rh / 2;
    float labelY = L->stacked ? ry + 44 : cy, ctlY = L->stacked ? ry + rh - 58 : cy;
    float rx = x + w - (L->stacked ? 24 : 14), lw;
    bool sel = row == S.row;
    char label[128];
    float size = 32;

    snprintf(label, sizeof(label), "%s", KeysText(o->label));

    if (o->type == OPT_HEAD)
    {
        FeUi_Text(label, FE_ID, x + 30, ry + L->headH - 22, 22, FE_FONT_BLACK, C_GREY, 0, alpha);
        return;
    }
    FeUi_Box(FeUi_T(x + w / 2, cy), w, rh, L->stacked ? 40 : rh / 2, FeUi_A(FE_WHITE, .92f), FeUi_A(FE_WHITE, .92f),
             C_LINE, 3, alpha);
    {
        /* The default look just restored: the rows flash. */
        float flash = 1 - FeUi_Tw(gFeUi.t, S.flashT + row * .04f, .7f);
        if (flash > 0 && flash < 1)
            FeUi_Box(FeUi_T(x + w / 2, cy), w, rh, L->stacked ? 40 : rh / 2, FE_HEX(0xdbe8ff, 1), FE_HEX(0xdbe8ff, 1),
                     C_LINE, 0, alpha * flash);
    }
    Hit(HIT_ROW, row, 0, x + w / 2, cy, w, rh + L->gap);
    lw = FeUi_TextWidth(label, size, FE_FONT_BLACK);
    {
        /* Room the control leaves the label (side by side); choices and steps
         * keep at least 360 of it, whatever a language's label. */
        float ctlW = o->type == OPT_TOGGLE ? 140 : o->type == OPT_SLIDER ? 520 : o->type == OPT_BIND ? 300 : 360;
        float room = w - 40 - 30 - ctlW - TagRoom(o->tag);
        if (!L->stacked && lw > room)
            size *= room / lw, lw = room;
        else if (L->stacked && lw > w - 80 - TagRoom(o->tag))
            size *= (w - 80 - TagRoom(o->tag)) / lw, lw = w - 80 - TagRoom(o->tag);
    }
    FeUi_Text(label, FE_ID, x + 40, labelY, size, FE_FONT_BLACK, FE_NAVY, 0, alpha);
    if (o->tag != TAG_NONE)
        Tag(o->tag, x + 40 + lw + 14, labelY, alpha);
    {
        float labelEnd = x + 40 + lw + TagRoom(o->tag) + 30;
        float room = L->stacked ? w - 48 : rx - labelEnd;

        switch (o->type)
        {
        case OPT_SEG:
            Segmented(row, o, rx, ctlY, room, L->stacked, alpha);
            break;
        case OPT_STEP:
            Stepper(row, o, rx, ctlY, room, alpha);
            break;
        case OPT_TOGGLE:
            Toggle(row, rx, L->stacked ? labelY : ctlY, Locked(o) ? alpha * .45f : alpha);
            break;
        case OPT_SLIDER:
            Slider(row, o, rx, ctlY, room, alpha);
            break;
        case OPT_RESET:
            ResetButton(row, rx, ctlY, sel, FeText(TX_OPTIONS_RESTORE), alpha);
            break;
        case OPT_CREDITS:
            ResetButton(row, rx, ctlY, sel, FeText(TX_CREDITS_OPEN), alpha);
            break;
        case OPT_UPDATE:
            ResetButton(row, rx, ctlY, sel, FeText(o->arg != UPDATES ? TX_CREDITS_OPEN : TX_UPDATE_CHECK), alpha);
            break;
        case OPT_BIND:
            Binding(row, o, rx, L->stacked ? labelY : ctlY, rx - labelEnd, alpha);
            break;
        default:
            break;
        }
    }
}

static void List(const Layout *L, float alpha)
{
    float content = ContentHeight(L), maxScroll = fmaxf(0, content - L->list.h);
    float selTop = S.row >= 0 ? RowTop(L, S.row) : 0;

    /* The selected row in view (with its heading), unless a finger moved
     * the list since. */
    if (S.follow && S.row >= 0)
    {
        float top = selTop;
        if (S.row > 0 && S.rows[S.row - 1]->type == OPT_HEAD)
            top -= L->headH;
        if (top < S.scrollGoal)
            S.scrollGoal = top;
        if (selTop + L->rowH > S.scrollGoal + L->list.h)
            S.scrollGoal = selTop + L->rowH - L->list.h + 8;
    }
    S.scrollGoal = FeUi_Clamp(S.scrollGoal, 0, maxScroll);
    S.scroll = gNxSettings.reduceMotion ? S.scrollGoal : FeUi_Approach(S.scroll, S.scrollGoal, .09f);
    Hit(HIT_LIST, -1, 0, L->list.x + L->list.w / 2, L->list.y + L->list.h / 2, L->list.w, L->list.h);

    /* Each control eases to its value. */
    for (int i = 0; i < S.count; i++)
        Spring(&S.k[i], &S.kv[i], Target(S.rows[i]));
    if (S.selY < 0)
        S.selY = selTop, S.selV = 0;
    Spring(&S.selY, &S.selV, selTop);

    /* The rows stay in their room, a little over it for the selection's
     * ring and shadow: a row half scrolled out is cut there, not drawn over
     * the tabs or the help, nor tapped there. */
    FeDraw_Clip(true, L->list.x - 40, L->list.y - 8, L->list.x + L->list.w + 40, L->list.y + L->list.h + 16);
    sHitClipY0 = L->list.y, sHitClipY1 = L->list.y + L->list.h;
    for (int i = 0; i < S.count; i++)
    {
        float top = RowTop(L, i), ry = L->list.y + top - S.scroll;
        float h = S.rows[i]->type == OPT_HEAD ? L->headH : L->rowH, a = alpha;
        float enter = gNxSettings.reduceMotion ? 1 : FeUi_OutCubic(FeUi_Tw(gFeUi.t, S.tabT + i * .035f, .4f));

        /* A row going out of the room fades as it goes: whole while most of
         * it shows, gone when none does. */
        a *= FeUi_Clamp01((ry + h - L->list.y) / (h * .6f)) * FeUi_Clamp01((L->list.y + L->list.h - ry) / (h * .6f));
        if (a <= 0.01f)
            continue;
        if (i == S.row)
        {
            /* The selection: a halo that springs from row to row. */
            float sy = L->list.y + S.selY - S.scroll + L->rowH / 2, cx = L->list.x + L->list.w / 2;
            float r = L->stacked ? 40 : L->rowH / 2;
            FeUi_Shadow(FeUi_T(cx, sy + 12), L->list.w, L->rowH, r, 30, FE_HEX(0x2350a6, .3f * a));
        }
        Row(L, i, ry + (1 - enter) * 30, a * enter);
        if (i == S.row)
        {
            float sy = L->list.y + S.selY - S.scroll + L->rowH / 2, cx = L->list.x + L->list.w / 2;
            float r = L->stacked ? 40 : L->rowH / 2;
            FeUi_Box(FeUi_T(cx, sy), L->list.w + 10, L->rowH + 10, r + 5, FeUi_A(FE_WHITE, 0), FeUi_A(FE_WHITE, 0),
                     FE_WHITE, 5, a);
            FeUi_Box(FeUi_T(cx, sy), L->list.w, L->rowH, r, FeUi_A(FE_WHITE, 0), FeUi_A(FE_WHITE, 0), FE_BLUE_TOP, 6, a);
        }
    }
    FeDraw_Clip(false, 0, 0, 0, 0);
    sHitClipY0 = sHitClipY1 = 0;
    /* Scroll marks. */
    if (S.scroll > 4)
        Chevron(L->list.x + L->list.w / 2, L->list.y - 14, 26, -2, C_GREY, alpha * FeUi_Clamp01(S.scroll / 40));
    if (S.scroll < maxScroll - 4)
        Chevron(L->list.x + L->list.w / 2, L->list.y + L->list.h + 10, 26, 2, C_GREY,
                alpha * FeUi_Clamp01((maxScroll - S.scroll) / 40));
}

/* A text that names buttons, with the keyboard's keys when it plays
 * (nx_platform.c's KeyboardKeys); any other as it is. (A text with values
 * is known by its _FILLED id: FeTextf fills it.) */
static const char *KeysText(int id)
{
    static char text[512];
    char pair[24], sticks[24];
    NxButtons now;
    bool keys = gFeUi.glyphs == FE_GLYPHS_KEYBOARD;

    switch (id)
    {
    case TX_OPTIONS_CARD_PAD_FILLED:
        NxButtons_Now(&now, false);
        if (!keys || (now.used & KEY_Y)) /* (it does what the player set) */
            return FeText(TX_OPTIONS_CARD_TOUCH);
        FeTextf(TX_OPTIONS_CARD_PAD, text, sizeof(text), FeUi_ButtonIcon(FE_BTN_Y));
        return text;
    case TX_OPT_SETUP_HELP_FILLED:
        snprintf(pair, sizeof(pair), "%s%s", FeUi_KeyIcon(KEY_ZL), FeUi_KeyIcon(KEY_ZR));
        FeTextf(TX_OPT_SETUP_HELP, text, sizeof(text), pair, FeUi_KeyIcon(KEY_B));
        return text;
    case TX_OPT_BIND_HELP_FILLED:
        FeTextf(TX_OPT_BIND_HELP, text, sizeof(text), FeUi_ButtonIcon(FE_BTN_A), FeUi_ButtonIcon(FE_BTN_START));
        return text;
    case TX_OPT_SWAP_HELP_FILLED:
        FeTextf(TX_OPT_SWAP_HELP, text, sizeof(text), FeUi_ButtonIcon(FE_BTN_A), FeUi_ButtonIcon(FE_BTN_B));
        return text;
    case TX_OPT_MUSIC_TEST_HELP_FILLED:
        FeTextf(TX_OPT_MUSIC_TEST_HELP, text, sizeof(text), FeUi_ButtonIcon(FE_BTN_A));
        return text;
    case TX_OPT_SOUND_TEST_HELP_FILLED:
        FeTextf(TX_OPT_SOUND_TEST_HELP, text, sizeof(text), FeUi_ButtonIcon(FE_BTN_A));
        return text;
    case TX_OPT_SHOULDERS_FILLED:
        snprintf(pair, sizeof(pair), "%s%s", FeUi_KeyIcon(KEY_L), FeUi_KeyIcon(KEY_R));
        FeTextf(TX_OPT_SHOULDERS, text, sizeof(text), pair);
        return text;
    case TX_OPT_SHOULDERS_HELP_FILLED:
        snprintf(pair, sizeof(pair), "%s%s", FeUi_KeyIcon(KEY_L), FeUi_KeyIcon(KEY_R));
        snprintf(sticks, sizeof(sticks), "%s%s", FeUi_ButtonIcon(FE_BTN_L3), FeUi_ButtonIcon(FE_BTN_R3));
        FeTextf(TX_OPT_SHOULDERS_HELP, text, sizeof(text), pair, sticks);
        return text;
    case TX_OPT_ZOOM_HELP_FILLED:
        NxButtons_Now(&now, false);
        if (!keys)
        {
            snprintf(pair, sizeof(pair), "%s%s", FeUi_ButtonIcon(FE_BTN_L3), FeUi_ButtonIcon(FE_BTN_R3));
            FeTextf(TX_OPT_ZOOM_HELP, text, sizeof(text), pair);
            return text;
        }
        if (now.zoom == 0) /* (all set to something else) */
            return FeText(TX_OPT_ZOOM_PLAIN);
        snprintf(pair, sizeof(pair), "%s%s", now.zoom & KEY_L ? FeUi_KeyIcon(KEY_L) : "",
                 now.zoom & KEY_R ? FeUi_KeyIcon(KEY_R) : "");
        FeTextf(TX_OPT_ZOOM_HELP, text, sizeof(text), pair);
        return text;
    case TX_OPT_TILT_HELP:
        NxButtons_Now(&now, false);
        if (now.tilt != (KEY_UP | KEY_DOWN))
            return FeText(TX_OPT_TILT_PLAIN);
        return FeText(keys ? TX_OPT_TILT_KEYS : TX_OPT_TILT_HELP);
    case TX_OPT_HEIGHT_HELP:
        if (!keys)
            return FeText(TX_OPT_HEIGHT_HELP);
        snprintf(pair, sizeof(pair), "%s/%s", NxPlatform_KeyLabel('R'), NxPlatform_KeyLabel('F'));
        FeTextf(TX_OPT_HEIGHT_KEYS, text, sizeof(text), pair);
        return text;
    default:
        return FeText(id);
    }
}

/* A row's help; the camera's say how the finger does it while it plays. */
static const char *HelpText(const Opt *o)
{
    if (Locked(o))
        return FeText(TX_OPT_TOUCH_ONLY);
#ifdef __SWITCH__
    if (o->value == &gNxSettings.touch) /* handheld only: docked, it waits */
        return FeText(TX_OPT_TOUCH_HANDHELD);
#endif
#ifdef NX_PHONE
    if (o->value == &gNxSettings.rumble)
        return FeText(TX_OPT_RUMBLE_PHONE);
#endif
#ifdef NX_MACOS
    if (o->value == &gNxSettings.fullscreen) /* (F11 is macOS's: the Window menu's keys) */
    {
        static char text[256];
        const char *help = FeText(o->help), *key = strstr(help, "F11");

        if (key != NULL)
        {
            snprintf(text, sizeof(text), "%.*sCtrl+Cmd+F%s", (int)(key - help), help, key + 3);
            return text;
        }
    }
#endif
    if (FeUi_ByTouch())
    {
        if (o->value == &gNxSettings.pitch || o->value == &gNxSettings.bonusPitch)
            return FeText(TX_OPT_TILT_TOUCH);
        if (o->value == &gNxSettings.zoom || o->value == &gNxSettings.bonusZoom)
            return FeText(TX_OPT_ZOOM_TOUCH);
        if (o->value == &gNxSettings.look || o->value == &gNxSettings.bonusLook)
            return FeText(TX_OPT_HEIGHT_TOUCH);
        if (o->special == SPECIAL_BGM)
            return FeText(TX_OPT_MUSIC_TEST_TOUCH);
        if (o->special == SPECIAL_SE)
            return FeText(TX_OPT_SOUND_TEST_TOUCH);
    }
    if (o->help == TX_GAMEBOY_ROW_HELP && !NxModelsGet_Named(NX_PACK_GAMEBOY))
        return FeText(TX_GAMEBOY_ROW_HELP_ROM); /* (no models to be downloaded) */
    return KeysText(o->help);
}

static void Help(const Layout *L, float alpha)
{
    const Opt *o = S.row >= 0 && S.row < S.count ? S.rows[S.row] : NULL;
    float k = gNxSettings.reduceMotion ? 1 : FeUi_OutCubic(FeUi_Tw(gFeUi.t, S.helpT, .25f));
    float size = 28;

    FeUi_Box(FeUi_T(L->help.x + L->help.w / 2, L->help.y + L->help.h / 2), L->help.w, L->help.h, 34, FE_NAVY, FE_NAVY,
             FE_WHITE, 0, alpha);
    if (o == NULL || o->help == TX_NONE)
        return;
    /* (Smaller letters if a language's help needs more lines than there are.) */
    while (size > 18 && FeUi_CountLines(HelpText(o), L->help.w - 68, size, FE_FONT_BOLD | FE_BREAK_SPACES) >
                            (int)((L->help.h - 30) / (size * 1.35f)))
        size -= 1;
    Wrapped(HelpText(o), L->help.x + 34, L->help.y + 42, L->help.w - 68, size, size * 1.35f, FE_WHITE,
            (int)((L->help.h - 30) / (size * 1.35f)), alpha * k);
}

static void Eq(float x, float y, float w, float h, bool playing, float alpha)
{
    for (int i = 0; i < 16; i++)
    {
        float k = playing ? .15f + .7f * fabsf(sinf(gFeUi.t * 4.4f + i * 1.3f)) * (.6f + .4f * sinf(gFeUi.t * 2.3f + i))
                          : .12f;
        float bw = w / 16 * .62f, bx = x + (i + .5f) * w / 16, bh = fmaxf(bw, h * k);
        FeUi_Box(FeUi_T(bx, y + h - bh / 2), bw, bh, bw / 2, FE_BLUE_TOP, FE_BLUE_BOTTOM, FE_WHITE, 0, alpha);
    }
}

static void Preview(const Layout *L, float alpha)
{
    const Box *b = &L->preview;
    float cx = b->x + b->w / 2, x = b->x + 40, y = b->y + 56, k = FeUi_OutBack(FeUi_Tw(gFeUi.t, S.tabT, .5f), 1.2f);
    FeMat card = FeUi_T(cx + (1 - k) * 60, b->y + b->h / 2);

    if (b->w <= 0)
        return;
    FeUi_Shadow(FeUi_Mul(card, FeUi_T(0, 16)), b->w, b->h, 44, 36, FE_HEX(0x0a1a44, .2f * alpha));
    FeUi_Box(card, b->w, b->h, 44, FE_WHITE, FE_HEX(0xf4f7fc, 1), FE_HEX(0x2c63b9, .18f), 3, alpha);
    alpha *= FeUi_Clamp01(k);
    x += (1 - k) * 60;
    if (S.tab == 1)
    {
        static const int kInputs[] = {TX_CONTROLS_LEFT_FLIPPER, TX_CONTROLS_RIGHT_FLIPPER, TX_CONTROLS_NUDGE_LEFT,
                                      TX_CONTROLS_NUDGE_RIGHT, TX_CONTROLS_NUDGE_UP};
        char title[96];
        NxButtons now;
        struct
        {
            uint16_t keys;
            int text;
            bool sticks; /* pressed in */
        } port[4] = {{0}};
        int count = 0;

        if (FeUi_ByTouch())
        {
            static const int kTaps[][2] = {
                {TX_CONTROLS_FINGER_FLIPPERS, TX_CONTROLS_FLIPPERS}, {TX_CONTROLS_FINGER_NUDGE, TX_CONTROLS_NUDGE},
                {TX_CONTROLS_FINGER_LOOK, TX_CONTROLS_LOOK},         {TX_CONTROLS_FINGER_ZOOM, TX_CONTROLS_ZOOM},
                {TX_CONTROLS_FINGER_TILT, TX_CONTROLS_TILT},
            };

            FeUi_TextFit(FeText(TX_CONTROLS_FINGERS), FE_ID, x, y, 24, FE_FONT_BLACK, C_GREY, 0, alpha, b->w - 80);
            for (int i = 0; i < 5 && y + 112 + i * 96 < b->y + b->h - 16; i++)
            {
                FeUi_TextFit(FeText(kTaps[i][0]), FE_ID, x, y + 64 + i * 96, 28, FE_FONT_BLACK, FE_BLUE_BOTTOM, 0, alpha,
                             b->w - 80);
                FeUi_TextFit(FeText(kTaps[i][1]), FE_ID, x, y + 100 + i * 96, 26, FE_FONT_BOLD, FE_NAVY, 0, alpha,
                             b->w - 80);
            }
            return;
        }
        FeTextf(TX_CONTROLS_GBA_BUTTONS, title, sizeof(title), sConfig < 4 ? kConfig[sConfig].as : FeText(TX_CONTROLS_OWN));
        FeUi_TextFit(title, FE_ID, x, y, 24, FE_FONT_BLACK, C_GREY, 0, alpha, b->w - 80);
        for (int i = 0; i < 5; i++)
        {
            const char *s = ActsText(i), *name = FeText(kInputs[i]);
            float ry = y + 62 + i * 62, half = (b->w - 80) * .5f, size = FeUi_FitSize(s, half, 34, FE_FONT_BLACK);

            FeUi_Text(s, FE_ID, b->x + b->w - 40, ry, size, FE_FONT_BLACK, FE_NAVY, 1, alpha);
            FeUi_TextFit(name, FE_ID, x, ry, 28, FE_FONT_BLACK, FE_NAVY, 0, alpha,
                         b->w - 80 - 16 - FeUi_TextWidth(s, size, FE_FONT_BLACK));
        }
        y += 62 + 5 * 62 - 10;
        FeUi_Rect(x, y, b->w - 80, 3, C_LINE);
        FeUi_Flush(FE_ID, alpha);
        FeUi_TextFit(FeText(TX_CONTROLS_ON_THIS_PORT), FE_ID, x, y + 36, 24, FE_FONT_BLACK, C_GREY, 0, alpha, b->w - 80);
        NxButtons_Now(&now, ClassicBoard());
        if (!S.byKeys && !ClassicBoard())
            port[count].sticks = true, port[count++].text = TX_CONTROLS_ZOOM;
        else if (now.zoom != 0)
            port[count].keys = now.zoom, port[count++].text = TX_CONTROLS_ZOOM;
        if (now.tilt != 0)
            port[count].keys = now.tilt, port[count++].text = TX_CONTROLS_TILT;
        if (S.byKeys && !(now.used & KEY_Y))
            port[count].keys = KEY_Y, port[count++].text = TX_CONTROLS_OPTIONS;
        for (int i = 0; i < count && y + 84 + i * 48 < b->y + b->h - 24; i++)
        {
            float kx = x, ky = y + 84 + i * 48;

            if (port[i].sticks)
                for (int j = 0; j < 2; j++, kx += 48)
                    FeUi_Glyph(j ? FE_BTN_R3 : FE_BTN_L3, kx + 20, ky, 40, alpha);
            else if (port[i].keys == (KEY_UP | KEY_DOWN))
                FeUi_Glyph(FE_BTN_UPDOWN, kx + FeUi_GlyphWidth(FE_BTN_UPDOWN, 40) / 2, ky, 40, alpha);
            else
                for (int j = 0; j < 16; j++)
                    if (port[i].keys & NxButtons_Nth(j))
                        kx += FeUi_KeyGlyph(NxButtons_Nth(j), kx + FeUi_KeyGlyphWidth(NxButtons_Nth(j), 40) / 2, ky, 40,
                                            alpha) + 8;
            FeUi_TextFit(FeText(port[i].text), FE_ID, x + 150, ky, 26, FE_FONT_BOLD, FE_NAVY, 0, alpha, b->w - 80 - 150);
        }
        return;
    }
    if (S.tab == 2)
    {
        bool playing = S.playing >= 0 && S.playing < S.count &&
                       gFeUi.t - S.playT < (S.rows[S.playing]->special == SPECIAL_SE ? 1.5f : 8);
        char buf[48];

        FeUi_TextFit(FeText(TX_OPTIONS_SOUND_TEST), FE_ID, x, y, 24, FE_FONT_BLACK, C_GREY, 0, alpha, b->w - 80);
        Eq(x, y + 50, b->w - 80, fminf(260, b->h * .4f), playing, alpha);
        if (playing)
        {
            char name[24];
            const Opt *o = S.rows[S.playing];
            snprintf(buf, sizeof(buf), "%s", StepText(o, name, sizeof(name)));
            Triangle(cx - FeUi_TextWidth(buf, 34, FE_FONT_BLACK) / 2 - 30, y + 360, 26, 1, FE_GREEN);
            FeUi_Flush(FE_ID, alpha);
            FeUi_Text(buf, FE_ID, cx + 10, y + 360, 34, FE_FONT_BLACK, FE_NAVY, .5f, alpha);
        }
        else
        {
            const char *s = FeUi_ByTouch() ? FeText(TX_OPTIONS_SOUND_TAP)
                                           : FeText(TX_OPTIONS_SOUND_PICK);
            float size = FeUi_FitSize(s, b->w - 80 - FeUi_Beside(90), 28, FE_FONT_BOLD), tw = FeUi_TextWidth(s, size, FE_FONT_BOLD);

            FeUi_Text(s, FE_ID, cx - FeUi_Beside(30), y + 360, size, FE_FONT_BOLD, C_INK, .5f, alpha);
            FeUi_Glyph(FE_BTN_A, cx - 30 + tw / 2 + 34, y + 360, 44, alpha);
        }
        return;
    }
    {
        /* The table's own options: seen on the table itself. */
        float r = fminf(130, b->w * .22f), iy = b->y + b->h * .36f;
        FeUi_Disc(cx, iy, r, FE_HEX(0xe7edf7, 1));
        FeUi_Flush(FE_ID, alpha);
        Icon(kTabs[S.tab].icon, cx, iy, r * 1.1f, FE_BLUE_BOTTOM, alpha);
        Wrapped(S.tab == 0 ? FeText(TX_OPTIONS_CARD_GAME)
             : FeUi_ByTouch()
                 ? FeText(TX_OPTIONS_CARD_TOUCH)
                           : KeysText(TX_OPTIONS_CARD_PAD_FILLED),
                x, iy + r + 70, b->w - 80, 28, 40, C_INK, 6, alpha);
    }
}

static void Prompts(float alpha)
{
    const Opt *o = S.row >= 0 && S.row < S.count ? S.rows[S.row] : NULL;

    if (S.bind >= 0)
    {
        static const int kButtons[] = {FE_BTN_START};
        const char *words[] = {FeText(TX_HINT_CANCEL)};
        FeUi_Prompts(kButtons, words, 1, alpha);
        return;
    }
    {
        int buttons[4] = {FE_BTN_UPDOWN, FE_BTN_LEFTRIGHT, FE_BTN_A, FE_BTN_B}, n = 0;
        const char *words[4];
        int b[4];

        b[n] = buttons[0], words[n++] = FeText(TX_HINT_CHOOSE);
        if (o != NULL && o->type != OPT_BIND && o->type != OPT_RESET && o->type != OPT_CREDITS && o->type != OPT_UPDATE)
            b[n] = buttons[1], words[n++] = FeText(TX_OPTIONS_CHANGE);
        if (o != NULL && (o->type == OPT_BIND || o->type == OPT_RESET || o->type == OPT_CREDITS || o->type == OPT_UPDATE ||
                          o->special == SPECIAL_BGM || o->special == SPECIAL_SE))
            b[n] = buttons[2], words[n++] = o->type == OPT_BIND      ? FeText(TX_OPTIONS_SET)
                                          : o->type == OPT_RESET   ? FeText(TX_OPTIONS_RESTORE)
                                          : o->type == OPT_CREDITS ? FeText(TX_CREDITS_OPEN)
                                          : o->type == OPT_UPDATE  ? FeText(o->arg != UPDATES ? TX_CREDITS_OPEN : TX_UPDATE_CHECK)
                                                                   : FeText(TX_OPTIONS_PLAY);
        if (FeUi_ByTouch())
            n = 0; /* the rows are tapped where they are */
        b[n] = buttons[3], words[n++] = S.overlay ? FeText(TX_HINT_CLOSE) : FeText(TX_HINT_BACK);
        FeUi_Prompts(b, words, n, alpha);
    }
}

static void DrawBody(const Layout *L, float alpha)
{
    if (!S.built)
        SetTab(S.tab, false);
    FollowDevice();
    if (S.row < 0)
        S.row = FirstRow();
    if (FeCredits_IsOpen())
    {
        /* In the room of the tabs, the rows, their help and the preview. */
        FeCredits_Draw(L->tabs.x, L->tabs.y, L->tabs.w, L->help.y + L->help.h - L->tabs.y, alpha);
        return;
    }
    Tabs(L, alpha);
    if (S.tab >= OWN_TABS)
    {
        FeAddon_TabDraw((FeAddonBox){L->list.x, L->list.y, L->list.w, L->list.h},
                        (FeAddonBox){L->help.x, L->help.y, L->help.w, L->help.h},
                        (FeAddonBox){L->preview.x, L->preview.y, L->preview.w, L->preview.h}, S.tabT, S.overlay, alpha);
        return;
    }
    List(L, alpha);
    Help(L, alpha);
    Preview(L, alpha);
    Prompts(alpha);
}

void FeOptions_DrawScreen(void)
{
    Layout L;

    sHitCount = 0;
    sUnit = gFeUi.unit, sAbove = gFeUi.above;
    /* Drawn before it is opened: as the screen, not as the last overlay was. */
    if (!S.open && S.overlay)
        S.overlay = false, S.built = false;
    if (gFeUi.t - S.lastDrawT > .5f || S.enterT > gFeUi.t)
        S.enterT = S.tabT = gFeUi.t, S.tabW = 0;
    S.lastDrawT = gFeUi.t;
    L = MakeLayout(1);
    FeUi_MenuBackground(0);
    FeUi_Badge(FeText(FeCredits_IsOpen() ? TX_CREDITS_TITLE : TX_OPTIONS_TITLE), gFeUi.w / 2, L.badgeY,
               FeUi_Clamp01((gFeUi.t - S.enterT) * 3));
    DrawBody(&L, FeUi_Clamp01((gFeUi.t - S.enterT) * 4));
}

/* The overlay's clock, and how far in its panel is at a moment of it. */
static float sOverlayT;

static float Appear(float t)
{
    return gNxSettings.reduceMotion ? 1 : FeUi_Clamp01((t - S.appearT) / .35f);
}

bool FeOptions_Covers(int width, int height, float part[4])
{
    /* Within the panel's rounded corners (48) and its smooth edge. */
    const float inset = 16;
    float unit = fminf((float)width, (float)height) / 1080.0f;
    Layout L;

    if (!S.open || !S.overlay || S.appearT < 0)
        return false;
    if (gFeUi.w != width / unit || gFeUi.h != height / unit)
        return false; /* (the picture's size has just changed: next frame) */
    L = MakeLayout(Appear(sOverlayT + 1 / 60.0f));
    part[0] = fmaxf(0, (L.panel.x + inset) / gFeUi.w), part[1] = fmaxf(0, (L.panel.y + inset) / gFeUi.h);
    part[2] = fminf(1, (L.panel.x + L.panel.w - inset) / gFeUi.w);
    part[3] = fminf(1, (L.panel.y + L.panel.h - inset) / gFeUi.h);
    return part[0] < part[2] && part[1] < part[3];
}

void FeOptions_DrawOverlay(NxGfxTexture *out, int width, int height)
{
    float t;
    float unit = fminf((float)width, (float)height) / 1080.0f, appear;
    Layout L;

    if (!S.open || !S.overlay || FeAddon_Covers())
        return;
    t = sOverlayT += 1 / 60.0f;
    FeDraw_BeginOver(out, width, height, width / unit, height / unit);
    FeUi_BeginFrame(width / unit, height / unit, unit, t, 0);
    sHitCount = 0;
    sUnit = unit, sAbove = gFeUi.above;
    if (S.appearT < 0)
        S.appearT = t, S.tabT = t, S.tabW = 0;
    appear = Appear(t);
    L = MakeLayout(appear);
    /* The rest of the picture a little darker: the panel reads over it. */
    FeDraw_Fill(0.02f, 0.04f, 0.10f, 0.30f * appear);
    FeUi_Shadow(FeUi_T(L.panel.x + L.panel.w / 2, L.panel.y + L.panel.h / 2 + 20), L.panel.w, L.panel.h, 48, 50,
                FE_HEX(0x000000, .35f));
    FeUi_Box(FeUi_T(L.panel.x + L.panel.w / 2, L.panel.y + L.panel.h / 2), L.panel.w, L.panel.h, 48,
             FE_HEX(0xf6f9ff, 1), FE_HEX(0xe6eefb, 1), FE_WHITE, 4, 1);
    Hit(HIT_PANEL, -1, 0, L.panel.x + L.panel.w / 2, L.panel.y + L.panel.h / 2, L.panel.w, L.panel.h);
    FeUi_Badge(FeText(FeCredits_IsOpen() ? TX_CREDITS_TITLE : TX_OPTIONS_TITLE), L.panel.x + L.panel.w / 2, L.badgeY, 1);
    if (NxTouch_Enabled())
    {
        /* Close: a round button at the panel's top right. */
        float cx = L.panel.x + L.panel.w - 70, cy = L.panel.y + 64;
        FeUi_Disc(cx, cy, 34, FE_NAVY);
        FeUi_Line(cx - 12, cy - 12, cx + 12, cy + 12, 7, FE_WHITE);
        FeUi_Line(cx + 12, cy - 12, cx - 12, cy + 12, 7, FE_WHITE);
        FeUi_Flush(FE_ID, 1);
        Hit(HIT_CLOSE, -1, 0, cx, cy, 100, 100);
    }
    DrawBody(&L, 1);
}

/* ---------- touch ---------- */

static struct
{
    bool down, moved;
    float startX, startY, startScroll;
    int hit;        /* sHits index at the start, -1 none */
    int sliderRow;  /* a slider being dragged */
    float sliderX0, sliderW;
} sTouch = {.hit = -1, .sliderRow = -1};

void FeOptions_Touch(int phase, float px, float py)
{
    float x = px / sUnit, y = py / sUnit - sAbove;

    if (!S.open)
        return;
    if (FeCredits_IsOpen())
    {
        /* The card drags; a tap: Back, or the overlay's close button (back
         * to the options as well). */
        bool dragged = FeCredits_Touch(phase, x, y);
        if (phase == 2 && !dragged)
        {
            FeMenuHit prompt = FeUi_HitTest(px, py);
            int i = HitAt(x, y, -1);
            if ((prompt.kind == FE_HIT_BUTTON && prompt.index == FE_BTN_B) || (i >= 0 && sHits[i].kind == HIT_CLOSE))
                FeCredits_Close(), NxSfx_Play(NX_SFX_TAB);
        }
        sTouch.down = false;
        return;
    }
    if (phase == 0)
    {
        sTouch.down = true, sTouch.moved = false;
        sTouch.startX = x, sTouch.startY = y;
        sTouch.startScroll = S.scrollGoal;
        sTouch.hit = HitAt(x, y, -1);
        sTouch.sliderRow = -1;
        if (S.bind >= 0)
            return;
        if (sTouch.hit >= 0 && sHits[sTouch.hit].kind == HIT_TRACK)
        {
            int row = sHits[sTouch.hit].row;
            /* The track is the hit's middle part: 30 units each side. */
            sTouch.sliderRow = row;
            sTouch.sliderX0 = sHits[sTouch.hit].x0 + 30;
            sTouch.sliderW = sHits[sTouch.hit].x1 - sHits[sTouch.hit].x0 - 60;
            SelectRow(row);
            SetSlider(row, (x - sTouch.sliderX0) / sTouch.sliderW);
        }
        return;
    }
    if (!sTouch.down)
        return;
    if (phase == 1)
    {
        if (hypotf(x - sTouch.startX, y - sTouch.startY) > 24)
            sTouch.moved = true;
        if (sTouch.sliderRow >= 0 && sTouch.sliderRow < S.count)
            SetSlider(sTouch.sliderRow, (x - sTouch.sliderX0) / sTouch.sliderW);
        else if (sTouch.moved && sTouch.hit >= 0 && sHits[sTouch.hit].kind != HIT_TAB)
        {
            /* A drag on the list scrolls it. */
            S.scrollGoal = sTouch.startScroll - (y - sTouch.startY);
            S.follow = false;
        }
        return;
    }
    sTouch.down = false;
    if (sTouch.sliderRow >= 0 || sTouch.moved || S.bind >= 0)
        return;
    {
        FeMenuHit prompt = FeUi_HitTest(px, py);
        int i = HitAt(x, y, HIT_ROW);

        if (prompt.kind == FE_HIT_BUTTON)
        {
            if (prompt.index == FE_BTN_B)
                Close();
            else if (prompt.index == FE_BTN_A && S.count > 0)
                Change(S.row, 0, true);
            else if (prompt.index == FE_BTN_START)
                S.bind = -1;
            return;
        }
        if (i < 0 || sHits[i].kind == HIT_LIST || sHits[i].kind == HIT_PANEL)
        {
            int r = HitAt(x, y, -1);
            /* A row's empty part: picks it, again: as A. */
            if (r >= 0 && sHits[r].kind == HIT_ROW)
            {
                int row = sHits[r].row;
                if (row == S.row)
                    Change(row, 0, true);
                else
                    SelectRow(row), MenuSound(0);
                return;
            }
            if (i < 0 && S.overlay)
                Close(); /* beside the panel */
            return;
        }
        switch (sHits[i].kind)
        {
        case HIT_TAB:
            if (sHits[i].arg != S.tab)
                SetTab(sHits[i].arg, true);
            break;
        case HIT_CLOSE:
            Close();
            break;
        case HIT_SEG:
            SelectRow(sHits[i].row);
            if (*S.rows[sHits[i].row]->value != sHits[i].arg)
            {
                *S.rows[sHits[i].row]->value = sHits[i].arg;
                NxSfx_Play(NX_SFX_SLIDER);
                Changed(S.rows[sHits[i].row]);
            }
            break;
        case HIT_DEC:
        case HIT_INC:
            SelectRow(sHits[i].row);
            Change(sHits[i].row, sHits[i].kind == HIT_DEC ? -1 : 1, false);
            break;
        case HIT_PLAY:
        case HIT_TOGGLE:
        case HIT_RESET: /* (and the credits' button) */
        case HIT_BIND:
            SelectRow(sHits[i].row);
            Change(sHits[i].row, 0, true);
            break;
        default:
            break;
        }
    }
}
