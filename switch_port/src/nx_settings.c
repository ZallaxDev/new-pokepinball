/* The port's options (nx_settings.h), as "key value" lines in settings.txt. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fe_text.h"
#include "nx_platform.h"
#include "nx_product.h"
#include "nx_profile.h"
#include "nx_settings.h"
#include "nx_classic_look.h"
#include "village_option.h"

NxSettings gNxSettings;
bool gNxLowMemory;
bool gNxBigScreen = true;

int NxSettings_Art(void)
{
    int art = gNxSettings.art;

#ifdef __SWITCH__
    /* Two-way user choice on Switch (Sharp vs Smooth): Smooth maps to HQ 4x
     * docked and Smooth handheld to hold locked 60 fps in both modes. */
    if (art != NX_ART_SHARP)
        art = NX_ART_AUTO;
#endif
    if (art == NX_ART_AUTO)
        art = gNxBigScreen ? NX_ART_HQ : NX_ART_SMOOTH;
    return gNxLowMemory && art == NX_ART_HQ ? NX_ART_SMOOTH : art;
}

/* ── The scene's size following the machine ───────────────────────────────
 *
 * A phone's GPU is not known beforehand, and it slows down as it heats. With
 * the table on the screen the frames are watched: when they stop coming at
 * 60 a second the 3D scene is drawn smaller (the settings' size is the most
 * it gets; the HUD and the menus stay at the screen's), level by level, and
 * the shadows go last. When they have come on time for a while, a level up
 * is tried; if it does not hold, the next try waits twice as long. */

static const float kAdaptScale[] = {1, 0.85f, 0.72f, 0.6f, 0.5f};
#define ADAPT_SCALES ((int)(sizeof(kAdaptScale) / sizeof(kAdaptScale[0])))
#define ADAPT_LEVELS (ADAPT_SCALES + 1) /* the last one: without shadows too */
#define ADAPT_WINDOW 120                /* frames judged together */
#define ADAPT_SLOW_MICROS 21000         /* a frame that missed its refresh at 60 Hz */
#define ADAPT_SLOW_FRAMES 10            /* so many in a window: a level down */
#define ADAPT_UP_WAIT 5                 /* calm windows before a level up is tried */
#define ADAPT_UP_WAIT_MAX 160
#define ADAPT_PROBE 4                   /* windows a level up has to hold */

static struct
{
#ifdef NX_PHONE
#define ADAPT_DEFAULT true
#else
#define ADAPT_DEFAULT false /* adaptive=1 turns it on (a test there) */
#endif
    bool on, scene;
    int level;
    unsigned frames, slow; /* in this window */
    unsigned calm;         /* windows on time since the last change */
    unsigned upWait;       /* ...needed before a level up */
    unsigned probe;        /* windows left in which a level up is on trial */
    unsigned skip;         /* frames not judged (the targets are made anew) */
} sAdapt = {.on = ADAPT_DEFAULT, .upWait = ADAPT_UP_WAIT};

void NxSettings_Adaptive(bool on)
{
    sAdapt.on = on;
    if (!on)
        sAdapt.level = 0;
}

static void AdaptTo(int level, const char *why)
{
    sAdapt.level = level;
    sAdapt.frames = sAdapt.slow = sAdapt.calm = 0;
    sAdapt.skip = 30;
    NxLog_Write(NX_LOG_VIDEO, "adaptive: level %d of %d (scene x%.2f%s), %s", level, ADAPT_LEVELS - 1,
                (double)kAdaptScale[level < ADAPT_SCALES ? level : ADAPT_SCALES - 1],
                level >= ADAPT_SCALES ? ", no shadows" : "", why);
}

float NxSettings_SceneScale(void)
{
    sAdapt.scene = true;
    return sAdapt.on ? kAdaptScale[sAdapt.level < ADAPT_SCALES ? sAdapt.level : ADAPT_SCALES - 1] : 1;
}

void NxSettings_AdaptFrame(unsigned micros)
{
    bool scene = sAdapt.scene;

    sAdapt.scene = false;
    if (!sAdapt.on)
        return;
    if (!scene)
    {
        /* Not the table: nothing learnt from these frames. */
        sAdapt.frames = sAdapt.slow = 0;
        return;
    }
    if (sAdapt.skip != 0)
    {
        sAdapt.skip--;
        return;
    }
    sAdapt.slow += micros > ADAPT_SLOW_MICROS;
    if (++sAdapt.frames < ADAPT_WINDOW)
        return;
    if (sAdapt.slow >= ADAPT_SLOW_FRAMES)
    {
        if (sAdapt.probe != 0 && sAdapt.upWait < ADAPT_UP_WAIT_MAX)
            sAdapt.upWait *= 2; /* the level just tried did not hold */
        sAdapt.probe = 0;
        if (sAdapt.level < ADAPT_LEVELS - 1)
            AdaptTo(sAdapt.level + 1, "frames late");
    }
    else
    {
        if (sAdapt.probe != 0)
            sAdapt.probe--;
        sAdapt.calm = sAdapt.slow <= 1 ? sAdapt.calm + 1 : 0;
        if (sAdapt.level > 0 && sAdapt.calm >= sAdapt.upWait)
        {
            AdaptTo(sAdapt.level - 1, "trying more");
            sAdapt.probe = ADAPT_PROBE;
        }
    }
    sAdapt.frames = sAdapt.slow = 0;
}

static bool sChanged, sOverridden;
#ifdef __SWITCH__
static bool sShadowsOverridden;
#endif

int NxSettings_Shadows(void)
{
    if (sAdapt.on && sAdapt.level >= ADAPT_SCALES)
        return 0;
#ifdef __SWITCH__
    if (!sShadowsOverridden)
        return gNxLowMemory ? 0 : (gNxBigScreen ? NX_SHADOWS_SOFT : NX_SHADOWS_FAST);
#endif
    return gNxLowMemory ? 0 : gNxSettings.shadows;
}
static bool sLanguageKnown; /* chosen: by the player, or for this run */
static unsigned sGeneration = 1;

typedef struct
{
    const char *key;
    int *value;
    int min, max;
} Field;

static const Field kFields[] = {
    {"resolution", &gNxSettings.resolution, 0, NX_RES_COUNT - 1},
#ifndef NX_PHONE /* no anti-aliasing there: always off (Defaults) */
    {"antialias", &gNxSettings.antialias, 0, NX_AA_COUNT - 1},
#endif
#ifndef NX_FIXED_SCREEN
    {"screen_width", &gNxSettings.screenWidth, 0, 16384},
    {"screen_height", &gNxSettings.screenHeight, 0, 16384},
    {"fullscreen", &gNxSettings.fullscreen, 0, 1},
#endif
#ifdef __SWITCH__
    {"orientation", &gNxSettings.orientation, 0, NX_ORIENT_COUNT - 1},
#endif
    {"art", &gNxSettings.art, 0, NX_ART_COUNT - 1},
    {"remastered", &gNxSettings.remastered, 0, 1},
    {"pokemon_3d", &gNxSettings.pokemon3d, 0, 1},
    {"language", &gNxSettings.language, 0, FE_LANGUAGE_COUNT - 1},
    {"view", &gNxSettings.view, 0, NX_VIEW_COUNT - 1},
    {"pitch", &gNxSettings.pitch, 5, 55},
    {"zoom", &gNxSettings.zoom, NX_ZOOM_MIN, NX_ZOOM_MAX},
    {"look", &gNxSettings.look, -100, 100},
    {"bonus_pitch", &gNxSettings.bonusPitch, 5, 55},
    {"bonus_zoom", &gNxSettings.bonusZoom, NX_ZOOM_MIN, NX_ZOOM_MAX},
    {"bonus_look", &gNxSettings.bonusLook, -100, 100},
    {"follow_ball", &gNxSettings.followBall, 0, 1},
    {"lights", &gNxSettings.lights, 0, 1},
    {"bloom", &gNxSettings.bloom, 0, NX_BLOOM_COUNT - 1},
    {"shadows", &gNxSettings.shadows, 0, NX_SHADOWS_COUNT - 1},
#ifndef NX_PHONE /* no ambient occlusion there: always off (Defaults) */
    {"occlusion", &gNxSettings.occlusion, 0, 1},
#endif
    {"reflections", &gNxSettings.reflections, 0, 1},
    {"trail", &gNxSettings.trail, 0, 1},
#if NX_HAS_VILLAGE
    {"background", &gNxSettings.background, 0, NX_BG_COUNT - 1},
#else
    {"background", &gNxSettings.background, 0, NX_BG_LITTLEROOT - 1},
#endif
    {"room_blur", &gNxSettings.roomBlur, 0, NX_BLUR_COUNT - 1},
    {"backbox", &gNxSettings.backbox, 0, 1},
    {"cabinet_screen", &gNxSettings.cabinetScreen, 0, 1},
    {"glass", &gNxSettings.glass, 0, 1},
    {"cheat_balls", &gNxSettings.cheatBalls, 0, 1},
    {"cheat_saver", &gNxSettings.cheatSaver, 0, 1},
    {"cheat_coins", &gNxSettings.cheatCoins, 0, 1},
    {"cheat_master", &gNxSettings.cheatMaster, 0, 1},
    {"cheat_timer", &gNxSettings.cheatTimer, 0, 1},
    {"cheat_charge", &gNxSettings.cheatCharge, 0, 1},
    {"cheat_stage", &gNxSettings.cheatStage, 0, 1},
    {"cheat_bonus", &gNxSettings.cheatBonus, 0, 1},
    {"vignette", &gNxSettings.vignette, 0, 1},
    {"grade", &gNxSettings.grade, 0, NX_GRADE_COUNT - 1},
    {"touch", &gNxSettings.touch, 0, 1},
#ifndef __SWITCH__ /* its layout is its own */
    {"swap_buttons", &gNxSettings.swapButtons, 0, 1},
#endif
    {"shoulders", &gNxSettings.shoulders, 0, 1},
    {"shoulder_keys", &gNxSettings.shoulderKeys, 0, 1},
    {"bind_left_flipper", &gNxSettings.bind[0], 0, 0x10000},
    {"bind_right_flipper", &gNxSettings.bind[1], 0, 0x10000},
    {"bind_nudge_left", &gNxSettings.bind[2], 0, 0x10000},
    {"bind_nudge_right", &gNxSettings.bind[3], 0, 0x10000},
    {"bind_nudge_up", &gNxSettings.bind[4], 0, 0x10000},
    {"rumble", &gNxSettings.rumble, 0, NX_RUMBLE_COUNT - 1}, /* (an older file's 1, on, is low) */
    {"classic", &gNxSettings.classic, 0, 1},
    {"classic_scale", &gNxSettings.classicScale, 0, 16},
    {"classic_back", &gNxSettings.classicBack, 0, NX_BACKS - 1},
    {"classic_filter", &gNxSettings.classicFilter, 0, NX_FILTERS - 1},
    {"volume", &gNxSettings.volume, 0, 100},
    {"ui_volume", &gNxSettings.uiVolume, 0, 100},
    {"classic_music", &gNxSettings.classicMusic, 0, 1},
    {"hints", &gNxSettings.hints, 0, 1},
    {"reduce_motion", &gNxSettings.reduceMotion, 0, 1},
    {"launch_camera", &gNxSettings.launchCamera, 0, 1},
    {"hand", &gNxSettings.hand, 0, NX_HAND_COUNT - 1},
    {"guide_seen", &gNxSettings.guideSeen, 0, NX_GUIDE_SEEN},
    {"collection_seen_backgrounds", &gNxSettings.collectionSeen[0], -1, (1 << 14) - 1},
    {"collection_seen_hands", &gNxSettings.collectionSeen[1], -1, (1 << 10) - 1},
    {"updates", &gNxSettings.updates, 0, 1},
    {"update_asked", &gNxSettings.updateAsked, 0, 999999999},
    {"gameboy_asked", &gNxSettings.gameboyAsked, 0, 1},
    {"version_played", &gNxSettings.versionPlayed, 0, 999999999},
};

void NxSettings_Defaults(NxSettings *s)
{
#ifdef NX_PHONE
#ifdef NX_IOS
    s->resolution = NX_RES_1080; /* (their GPUs do; the scene gets smaller by itself if one does not) */
#else
    s->resolution = NX_RES_720; /* the scene's shorter side; Auto draws phones' 1440p screens whole */
#endif
    s->touch = 1;
#else
    s->resolution = NX_RES_AUTO;
    s->touch = 0;
#endif
    s->remastered = 1;
    s->pokemon3d = 1;
    s->screenWidth = s->screenHeight = 0;
    s->fullscreen = 0;
    s->orientation = NX_ORIENT_AUTO;
    s->rumble = NX_RUMBLE_LOW;
#if defined(__SWITCH__)
    s->antialias = NX_AA_OFF; /* about 5.6 ms a frame there, hardly seen */
#elif defined(NX_PHONE)
    s->antialias = NX_AA_OFF; /* not offered there */
#else
    s->antialias = NX_AA_4X;
#endif
#ifdef __SWITCH__
    s->art = NX_ART_SMOOTH; /* 2-way choice (Sharp/Smooth); Smooth upgrades to HQ 4x docked */
#else
    s->art = NX_ART_HQ;
#endif
    s->view = NX_VIEW_PLAYFIELD;
    s->pitch = s->bonusPitch = 42;
    s->zoom = s->bonusZoom = 100;
    s->look = s->bonusLook = 0;
    s->followBall = 1;
    s->lights = 1;
    s->bloom = NX_BLOOM_LOW;
#ifdef NX_PHONE
    /* Phones: hard-edged shadows, and no ambient occlusion (not offered). */
#ifdef NX_IOS
    s->shadows = NX_SHADOWS_SOFT;
#else
    s->shadows = NX_SHADOWS_FAST;
#endif
    s->occlusion = 0;
#else
    s->shadows = NX_SHADOWS_SOFT;
    s->occlusion = 1;
#endif
    s->reflections = 1;
    s->trail = 1;
    s->background = NX_BG_ARCADE;
    s->roomBlur = NX_BLUR_SOFT;
    s->backbox = 1;
    s->cabinetScreen = 1;
    s->glass = 1;
    s->vignette = 1;
    s->grade = NX_GRADE_NEUTRAL;
    s->volume = 100;
    s->uiVolume = 100;
    s->classicMusic = 0;
    s->classic = s->classicScale = 0;
    s->classicBack = NX_BACK_BALLS, s->classicFilter = NX_FILTER_NONE;
    s->hints = 1;
    s->reduceMotion = 0;
    s->launchCamera = 1;
    s->hand = NX_HAND_TODAY;
    s->guideSeen = 0;
    s->swapButtons = 0;
    s->shoulders = 1; /* the original's (its type A) */
    s->shoulderKeys = 0;
    memset(s->bind, 0, sizeof(s->bind));
    s->collectionSeen[0] = s->collectionSeen[1] = -1;
    s->cheatBalls = s->cheatSaver = s->cheatCoins = s->cheatMaster = 0;
    s->cheatTimer = s->cheatCharge = s->cheatStage = s->cheatBonus = 0;
    s->updates = 1;
    s->updateAsked = 0;
    s->versionPlayed = NxSettings_ThisVersion(); /* (a first start has nothing older) */
}

int NxSettings_ThisVersion(void)
{
    static const int v[] = {NX_GAME_VERSION_NUMBERS};

    return v[0] * 1000000 + v[1] * 1000 + v[2];
}

void NxSettings_Pictures(NxSettings *s)
{
    NxSettings_Defaults(s);
    s->resolution = NX_RES_AUTO;
    s->touch = 0;
#ifndef NX_PHONE /* not offered there */
    s->antialias = NX_AA_4X;
#endif
}

int NxSettings_SystemLanguage(void)
{
#if defined(__SWITCH__) || defined(NX_PHONE) || defined(_WIN32) || defined(NX_MACOS)
    char code[16]; /* (a longer one keeps its language: "es-ES") */

    NxPlatform_SystemLanguage(code, sizeof(code));
    return FeText_FindLanguage(code);
#else
    return FeText_FindLanguage(getenv("LANG"));
#endif
}

static FILE *Open(const char *mode)
{
    char path[512];

    snprintf(path, sizeof(path), "%s/settings.txt", NxPlatform_DataDir());
    return fopen(path, mode);
}

void NxSettings_Load(void)
{
    char key[64];
    int value;
    bool hasBackgroundChoice = false, hasGuide = false, hasBonusPitch = false, hasBonusLook = false;
    FILE *file;

    NxSettings_Defaults(&gNxSettings);
    /* The system's language picks the menu's at first start. */
    if ((gNxSettings.language = NxSettings_SystemLanguage()) < 0)
        gNxSettings.language = 0;
    if ((file = Open("r")) == NULL)
        return;
    gNxSettings.versionPlayed = 0; /* (unless the file says it) */
    while (fscanf(file, "%63s %d", key, &value) == 2)
        for (unsigned i = 0; i < sizeof(kFields) / sizeof(kFields[0]); i++)
            if (strcmp(key, kFields[i].key) == 0 && value >= kFields[i].min && value <= kFields[i].max)
            {
                *kFields[i].value = value;
                if (kFields[i].value == &gNxSettings.remastered)
                    hasBackgroundChoice = true;
                if (kFields[i].value == &gNxSettings.language)
                    sLanguageKnown = true;
                if (kFields[i].value == &gNxSettings.guideSeen)
                    hasGuide = true;
                if (kFields[i].value == &gNxSettings.bonusPitch)
                    hasBonusPitch = true;
                if (kFields[i].value == &gNxSettings.bonusLook)
                    hasBonusLook = true;
            }
    fclose(file);
    /* (Without a language nobody has played: left at the first run's list, or a
     * test's few lines.) */
    if (gNxSettings.versionPlayed == 0 && !sLanguageKnown)
        gNxSettings.versionPlayed = NxSettings_ThisVersion();
    /* Settings from when every board shared the tilt and the look: the bonus
     * boards go on as they were left. */
    if (!hasBonusPitch)
        gNxSettings.bonusPitch = gNxSettings.pitch;
    if (!hasBonusLook)
        gNxSettings.bonusLook = gNxSettings.look;
    /* Settings from before the guide: whoever wrote them has played. */
    if (!hasGuide)
        gNxSettings.guideSeen = NX_GUIDE_SEEN;
    /* Preserve the original look of pre-selector settings files. */
    if (!hasBackgroundChoice && gNxSettings.art == NX_ART_SHARP)
        gNxSettings.remastered = 0;
#ifdef __SWITCH__
    /* Graphics quality on Switch is fixed to the tuned handheld/docked profile
     * (not user-configurable); ignore stale quality values in settings.txt. */
    gNxSettings.resolution = NX_RES_AUTO;
    gNxSettings.antialias = NX_AA_OFF;
    gNxSettings.lights = 1;
    gNxSettings.bloom = NX_BLOOM_LOW;
    gNxSettings.shadows = NX_SHADOWS_SOFT;
    gNxSettings.occlusion = 1;
    gNxSettings.reflections = 1;
    gNxSettings.glass = 1;
    gNxSettings.roomBlur = NX_BLUR_SOFT;
    if (gNxSettings.art != NX_ART_SHARP)
        gNxSettings.art = NX_ART_SMOOTH;
#endif
}

void NxSettings_Save(void)
{
    FILE *file;

    if (!sChanged || sOverridden || (file = Open("w")) == NULL)
        return;
    for (unsigned i = 0; i < sizeof(kFields) / sizeof(kFields[0]); i++)
    {
#ifdef ROM_IMPORT
        /* (Left on the first run's list: to be asked the next time.) */
        if (kFields[i].value == &gNxSettings.language && !sLanguageKnown)
            continue;
#endif
        fprintf(file, "%s %d\n", kFields[i].key, *kFields[i].value);
    }
    fclose(file);
    sChanged = false;
}

bool NxSettings_Override(const char *key, int value)
{
    for (unsigned i = 0; i < sizeof(kFields) / sizeof(kFields[0]); i++)
        if (strcmp(key, kFields[i].key) == 0 && value >= kFields[i].min && value <= kFields[i].max)
        {
            *kFields[i].value = value;
            sOverridden = true;
#ifdef __SWITCH__
            if (kFields[i].value == &gNxSettings.shadows)
                sShadowsOverridden = true;
            if (kFields[i].value == &gNxSettings.art && gNxSettings.art != NX_ART_SHARP)
                gNxSettings.art = NX_ART_SMOOTH;
#endif
            if (kFields[i].value == &gNxSettings.language)
                sLanguageKnown = true;
            NxSettings_MarkChanged();
            return true;
        }
    return false;
}

bool NxSettings_LanguageAsked(void)
{
    return sLanguageKnown;
}

void NxSettings_LanguageKnown(void)
{
    sLanguageKnown = true;
}

void NxSettings_KeepLanguage(void)
{
    NxSettings defaults;
    FILE *file;
    bool first;

    sLanguageKnown = true;
    NxSettings_MarkChanged();
    if (!sOverridden)
    {
        NxSettings_Save();
        return;
    }
    /* The rest is this run's only. (A file without "remastered" is an old
     * one to NxSettings_Load.) */
    first = (file = Open("r")) == NULL;
    if (file != NULL)
        fclose(file);
    if ((file = Open("a")) == NULL)
        return;
    NxSettings_Defaults(&defaults);
    if (first)
        fprintf(file, "remastered %d\nversion_played %d", defaults.remastered, defaults.versionPlayed);
    fprintf(file, "\nlanguage %d\n", gNxSettings.language);
    fclose(file);
}

void NxSettings_KeepVersion(void)
{
    FILE *file;

    gNxSettings.versionPlayed = NxSettings_ThisVersion();
    NxSettings_MarkChanged();
    if (!sOverridden)
        NxSettings_Save();
    else if ((file = Open("a")) != NULL)
    {
        /* (The last line with a key is the one that counts.) */
        fprintf(file, "\nversion_played %d\n", gNxSettings.versionPlayed);
        fclose(file);
    }
}

void NxSettings_MarkChanged(void)
{
    sChanged = true;
    sGeneration++;
}

unsigned NxSettings_Generation(void)
{
    return sGeneration;
}
