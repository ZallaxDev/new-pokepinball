#ifndef NX_SETTINGS_H
#define NX_SETTINGS_H

#include <stdbool.h>
#include <stdint.h>

/*
 * The port's own options (not the game's): how the 3D table looks, kept in
 * settings.txt in the data folder and changed in the options menu
 * (fe_options.c). Every effect can be turned off.
 */

/* The picture is always the whole screen (no window, no display modes to
 * pick): the Switch and Android. The resolution setting then sizes the 3D
 * scene (Auto: the screen's). */
#if defined(__SWITCH__) || defined(NX_PHONE)
#define NX_FIXED_SCREEN 1
#endif

enum { NX_RES_AUTO, NX_RES_720, NX_RES_900, NX_RES_1080, NX_RES_COUNT };
enum { NX_AA_OFF, NX_AA_4X, NX_AA_COUNT };
/* Auto: HQ on a big screen (docked, PC), smooth on the Switch's own. */
enum { NX_ART_SHARP, NX_ART_SMOOTH, NX_ART_HQ, NX_ART_AUTO, NX_ART_COUNT };
enum { NX_VIEW_PLAYFIELD, NX_VIEW_MACHINE, NX_VIEW_COUNT };
enum { NX_SHADOWS_OFF, NX_SHADOWS_SOFT, NX_SHADOWS_FAST, NX_SHADOWS_COUNT };
enum { NX_BLOOM_OFF, NX_BLOOM_LOW, NX_BLOOM_HIGH, NX_BLOOM_COUNT };
enum { NX_RUMBLE_OFF, NX_RUMBLE_LOW, NX_RUMBLE_MEDIUM, NX_RUMBLE_HIGH, NX_RUMBLE_COUNT };
enum { NX_BG_BLACK, NX_BG_ARCADE, NX_BG_BEACH, NX_BG_NIGHT, NX_BG_NEON, NX_BG_TRAINER,
       NX_BG_MANOR, NX_BG_SAFARI, NX_BG_ICE, NX_BG_TRENCH, NX_BG_VOLCANO, NX_BG_SKY_PILLAR, NX_BG_HALL_OF_FAME,
       NX_BG_LITTLEROOT, NX_BG_COUNT };
enum { NX_BLUR_OFF, NX_BLUR_SOFT, NX_BLUR_STRONG, NX_BLUR_COUNT };
/* The Switch in handheld: the picture turns with the console (Auto), or not. */
enum { NX_ORIENT_AUTO, NX_ORIENT_LANDSCAPE, NX_ORIENT_PORTRAIT, NX_ORIENT_COUNT };
enum { NX_TOUCH_FAINT, NX_TOUCH_OUTLINED, NX_TOUCH_LOOK_COUNT };
#define NX_TOUCH_CLEAR_MAX 90 /* some of them always shows */
enum { NX_GRADE_NEUTRAL, NX_GRADE_VIVID, NX_GRADE_WARM, NX_GRADE_COOL, NX_GRADE_COUNT };

typedef struct
{
    /* Display */
    int resolution, antialias, art, remastered, pokemon3d;
    int language; /* a line of texts/languages.txt (fe_text.h) */
    /* PC: the picture's size (0 by 0: the window's, whatever it is; else
     * one of the screen's modes, scaled to the window) and full screen. */
    int screenWidth, screenHeight, fullscreen;
    /* The Switch in handheld: portrait, landscape or following the motion
     * sensor (NX_ORIENT_*); docked, always landscape. */
    int orientation;
    /* Camera */
    int view;
    /* The two main tables', and the six bonus boards' own: the tilt in
     * degrees, the zoom in percent, and looking up (-100) or down (100). */
    int pitch, zoom, look;
    int bonusPitch, bonusZoom, bonusLook;
    /* The view goes up and down with the ball when the zoom leaves part of
     * the board out of the picture. */
    int followBall;
    /* Lighting */
    int lights, bloom, shadows, occlusion;
    /* Ball */
    int reflections, trail;
    /* Scene */
    int background, roomBlur, backbox, cabinetScreen, glass, vignette, grade;
    /* Touch controls (nx_touch.c): on by default on Android; on a PC the
     * mouse then acts as a finger. And how its buttons show on a table, and
     * how transparent, in % (not NX_TOUCH_FAINT's). */
    int touch, touchLook, touchClear;
    /* A controller whose A and B, X and Y come the other way round: a console
     * laid out as Nintendo's that names its buttons by their letters. */
    int swapButtons;
    /* L and R on a table: 1 nudges to their side, both together upwards; 0
     * nothing on a controller, the camera's zoom on the keyboard, which has a
     * setting of its own (nx_buttons.h; a classic game's always nudge). */
    int shoulders, shoulderKeys;
    /* The player's own button setup, each input's buttons (NX_KEY_*): 0 what
     * the game's save has, 0x10000 none. */
    int bind[5];
    /* Rumble on the controllers, or the phone with the finger (nx_rumble.c),
     * as the original's on the Game Boy Player: NX_RUMBLE_*, how strong. */
    int rumble;
    /* Classic mode (nx_classic.c): whether the next new game is one, and its
     * screen pixels per pixel of the game (0: what suits the screen). */
    int classic, classicScale;
    /* What is around its picture, and a filter over it (nx_classic_look.h). */
    int classicBack, classicFilter;
    /* Sound: the whole mix and the frontend's own sounds (nx_sfx.c), in
     * percent. */
    int volume, uiVolume;
    /* The original music in place of the remastered songs (nx_music.h),
     * in a 3D game and the menus too; a classic game always has it. */
    int classicMusic;
    /* The frontend: the button hints at the bottom of its screens (kept
     * while touch is on: they are buttons then), and plain fades in place
     * of the pokeball wipe. */
    int hints, reduceMotion;
    /* While launching: the hand at the plunger and the camera that pulls
     * back to show it (nx_table.c). Off, only the plunger moves. */
    int launchCamera;
    int hand; /* the one that pulls the plunger (NX_HAND_*, nx_profile.h) */
    /* The first game's guide (fe_guide.c) seen to its end, or skipped, on
     * either table: 0 not yet. (A bit for each once, Ruby's 1, Sapphire's 2:
     * a file with only one of them counts as seen.) */
#define NX_GUIDE_SEEN 3
    int guideSeen;
    /* The collection (fe_collection.c): a bit per item already looked at,
     * backgrounds and hands; -1 until it is first opened. */
    int collectionSeen[2];
    /* The game's own updates (nx_update.h): whether it looks for one as it
     * starts, and the version code last told of, which does not open the
     * screen by itself again. */
    int updates, updateAsked;
    /* The first run has offered to add the Game Boy tables (fe_addgb.h). */
    int gameboyAsked;
    /* The last version played, as NxSettings_ThisVersion writes it, for the news of
     * the next (fe_news.h); 0: settings from before it was kept (0.9.0). */
    int versionPlayed;
} NxSettings;

/* The zooms' range, in percent: the least shows a portrait phone a whole
 * board with room around it. */
#define NX_ZOOM_MIN 40
#define NX_ZOOM_MAX 200

extern NxSettings gNxSettings;

/* Little memory to work with (the Switch's applet mode, homebrew opened from
 * the Album): the costliest options are held down where they are used
 * (scene at 720p without MSAA, smooth art instead of HQ, no shadow map),
 * the saved settings kept as they are. */
extern bool gNxLowMemory;
/* The picture goes to a big screen: docked, or not a Switch (set each
 * frame by the platform). */
extern bool gNxBigScreen;
/* The art drawn now: Sharp, Smooth or HQ (Auto resolved). */
int NxSettings_Art(void);
int NxSettings_Shadows(void);
/* The scene's size following the machine (nx_settings.c): the scale the 3D
 * scene is drawn at now (asked once a frame the table is drawn), each
 * presented frame's time, and the switch (on for Android). */
float NxSettings_SceneScale(void);
void NxSettings_AdaptFrame(unsigned micros);
void NxSettings_Adaptive(bool on);

void NxSettings_Defaults(NxSettings *settings);
/* What the field select's pictures of the boards are drawn with, the same on
 * every machine as far as it can: a PC's defaults. */
void NxSettings_Pictures(NxSettings *settings);
void NxSettings_Load(void);
/* Written only when something changed since the last save. */
void NxSettings_Save(void);
/* A setting set by name for this run only (command line): true when the
 * key and value are valid. Once one is, settings are no longer saved. */
bool NxSettings_Override(const char *key, int value);
void NxSettings_MarkChanged(void);
/* The system's language, as language numbers them; -1: the game lacks it. */
int NxSettings_SystemLanguage(void);
/* Whether the language is the settings file's or the command line's, or only
 * the system's: then the first run asks (fe_language.h). Known: no need to. */
bool NxSettings_LanguageAsked(void);
void NxSettings_LanguageKnown(void);
/* The player has chosen it: to the file, also in a run with arguments, whose
 * other settings are not saved. */
void NxSettings_KeepLanguage(void);
/* This program's version as a number that grows: 1.2.3 is 1002003. */
int NxSettings_ThisVersion(void);
/* This version has been played: to the file, also in a run with arguments. */
void NxSettings_KeepVersion(void);
/* Bumped on every change: users compare it to rebuild what depends on it. */
unsigned NxSettings_Generation(void);

/* The small UI font and boxes (nx_menu.c), for the touch controls' marks;
 * the options screen itself is the frontend's (fe_options.h). */
bool NxMenu_Init(void);
void NxMenu_Shutdown(void);

/* Drawing for overlays (nx_touch.c): rounded boxes and
 * text from the same font, batched until NxUi_Flush, in pixels of a
 * width x height picture (y down). */
void NxUi_Box(float x, float y, float w, float h, float radius, const float colour[4]);
void NxUi_Text(float x, float y, float size, const char *text, const float colour[4]);
float NxUi_TextWidth(const char *text, float size);
void NxUi_Flush(int width, int height);

#endif
