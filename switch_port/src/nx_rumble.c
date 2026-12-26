/*
 * Rumble: the motor the game drove through the Game Boy Player
 * (src/gbplayer.c), on the controllers. The game tells its state every frame
 * a board runs (Platform_Rumble in bridge/nx_game_bridge.c, through
 * NxPlatform_Rumble); each presented frame it goes out here, if the setting
 * lets it. A frame it was not told (a menu, the options over a frozen game,
 * the game gone) the motor stops.
 *
 * The original's motor is on or off, nothing between, in steps of two frames
 * (100 ms for a bumper's pattern 7). The setting chooses how strong it is
 * (off, low, medium, high; low by default); each machine has its own
 * strengths for the three (kLevels):
 *   PC, and the few controllers SDL drives itself on Android
 *     (SDL_GameControllerRumble): the heavy motor and the light one.
 *   Switch (hid, both Joy-Cons, handheld included, and the Pro Controller):
 *     the low band at 100 Hz and the high one at 200 Hz, with strengths
 *     chosen by hand on the console. At 160 and 320 Hz, the usual ones, the
 *     motors answer most, and even a little was too strong. SDL's own Switch
 *     rumble is not used: it gives amplitudes past their range and only one
 *     Joy-Con of a pair.
 *   Android (Rumble.java): a knock when the motor starts and every 100 ms
 *     while it runs, on the device's vibrator with the finger, and with a
 *     controller on that one's, since SDL's Android driver has no rumble; on
 *     the device's too when the controller is part of it (a handheld
 *     console) or has no vibrator. What a knock is, there. The log says
 *     where it goes ("rumble: goes to").
 *
 * rumblelog=1: every change in the log, and a count at the end.
 */

#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#ifdef __SWITCH__
#include <switch.h>
#endif

#ifdef __ANDROID__
#include "nx_android.h"
#endif
#include "nx_platform.h"
#include "nx_rumble.h"
#include "nx_settings.h"

/* The strengths of each level, 0 being off. */
#define LEVELS 4
static const struct
{
    const char *name;
    uint16_t sdlLow, sdlHigh; /* SDL: the heavy motor, the light one (of 0xFFFF) */
    float switchLow, switchHigh; /* hid: the low band, the high one (of 1) */
    int phone; /* Android's vibrators, of 255 */
} kLevels[LEVELS] = {
    {"off", 0, 0, 0, 0, 0},
    {"low", 0x6666, 0x3D71, 0.015f, 0.009f, 100},    /* 40 % and 24 % */
    {"medium", 0xA000, 0x6000, 0.045f, 0.027f, 170}, /* 62 % and 37 % */
    {"high", 0xFFFF, 0x999A, 0.100f, 0.060f, 255},   /* 100 % and 60 % */
};

#define SWITCH_LOW_HZ 100
#define SWITCH_HIGH_HZ 200

#define SDL_MS 100 /* renewed every frame it is on: a stalled game stops it */
/* Android's: a knock (a one-shot lasts PHONE_MS), again every PHONE_RENEW
 * frames while the motor runs on: a thud is about 100 ms long. */
#define PHONE_MS 110
#define PHONE_RENEW 6 /* frames */
/* The options' test when it is turned on: as long as the original's
 * (pattern 11, twenty steps of two frames). */
#define TEST_FRAMES 40

static struct
{
    bool quiet; /* no devices: headless */
    bool log;
    bool told, wanted; /* the game, since the last presented frame */
    bool on;           /* what the controllers were last given */
    int level;         /* and how strong */
    int loggedLevel;   /* the strengths last named in the log, +1 */
    int test;          /* frames of the options' test left */
    uint32_t onFrame;
    unsigned gamePulses, gameFrames; /* the game's motor */
    unsigned pulses, frames;         /* what went out */
    bool gameOn;
#ifdef __ANDROID__
    int phoneKind; /* NxAndroid_RumbleKind */
    int route;     /* the controllers' (NxAndroid_RumbleRoute) */
    int to;        /* where it goes now: NX_RUMBLE_*, TO_SDL; -1 not known yet */
    uint32_t phonePlayed;
#endif
} R;

/* What a level sends here, for the log. */
static const char *Strengths(int level)
{
    static char text[96];

#if defined(__SWITCH__)
    snprintf(text, sizeof(text), "%s: hid %.3f at %d Hz, %.3f at %d Hz", kLevels[level].name,
             (double)kLevels[level].switchLow, SWITCH_LOW_HZ, (double)kLevels[level].switchHigh, SWITCH_HIGH_HZ);
#elif defined(__ANDROID__)
    snprintf(text, sizeof(text), "%s: SDL 0x%04X and 0x%04X, Android's vibrators %d of 255", kLevels[level].name,
             kLevels[level].sdlLow, kLevels[level].sdlHigh, kLevels[level].phone);
#else
    snprintf(text, sizeof(text), "%s: controllers 0x%04X and 0x%04X", kLevels[level].name, kLevels[level].sdlLow,
             kLevels[level].sdlHigh);
#endif
    return text;
}

static int Level(void)
{
    int level = gNxSettings.rumble;

    return level < 0 ? 0 : level >= LEVELS ? LEVELS - 1 : level;
}

void NxPlatform_Rumble(bool on)
{
    R.told = true;
    R.wanted = on;
}

void NxPlatform_RumbleTest(void)
{
    R.test = TEST_FRAMES;
}

void NxRumble_Init(bool log, bool quiet)
{
    #ifdef __ANDROID__
    static const char *const kKinds[] = {"none", "on and off only", "with its strength", "its own knocks, with their strength",
                                         "clicks of the maker's own"};
    char name[96];
#endif

    R.log = log;
    R.quiet = quiet;
#ifdef __ANDROID__
    R.to = -1;
    /* The vibrator found now, not at the first knock (it asks Java). */
    if (!quiet)
    {
        R.phoneKind = NxAndroid_RumbleKind();
        if (R.phoneKind < 0 || R.phoneKind >= (int)(sizeof(kKinds) / sizeof(kKinds[0])))
            R.phoneKind = 0;
        NxAndroid_RumbleDevice(name, sizeof(name));
        NxLog_Write(NX_LOG_INFO, "rumble: the vibrator of this %s: %s", name, kKinds[R.phoneKind]);
        NxRumble_ControllersChanged();
    }
#endif
    if (log)
        NxLog_Write(NX_LOG_INFO, "rumble: level %s", Strengths(Level()));
}

/* ── Switch: hid ─────────────────────────────────────────────────────── */

#ifdef __SWITCH__
static const HidNpadIdType kNpads[] = {HidNpadIdType_Handheld, HidNpadIdType_No1, HidNpadIdType_No2,
                                       HidNpadIdType_No3,      HidNpadIdType_No4, HidNpadIdType_No5,
                                       HidNpadIdType_No6,      HidNpadIdType_No7, HidNpadIdType_No8};
#define NPADS (int)(sizeof(kNpads) / sizeof(kNpads[0]))

static struct
{
    u32 style; /* the style the handles were made for (0: none) */
    int count;
    HidVibrationDeviceHandle handles[2];
} sNpad[NPADS];

/* The style vibration is set up for, and how many devices it has: a pair
 * (handheld, two Joy-Cons held together, the Pro Controller's two sides)
 * or one (a Joy-Con alone). */
static u32 NpadStyle(HidNpadIdType id, int *count)
{
    u32 set = hidGetNpadStyleSet(id);

    *count = 2;
    if (set & HidNpadStyleTag_NpadHandheld)
        return HidNpadStyleTag_NpadHandheld;
    if (set & HidNpadStyleTag_NpadJoyDual)
        return HidNpadStyleTag_NpadJoyDual;
    if (set & HidNpadStyleTag_NpadFullKey) /* the Pro Controller: two motors */
        return HidNpadStyleTag_NpadFullKey;
    *count = 1;
    if (set & HidNpadStyleTag_NpadJoyLeft)
        return HidNpadStyleTag_NpadJoyLeft;
    if (set & HidNpadStyleTag_NpadJoyRight)
        return HidNpadStyleTag_NpadJoyRight;
    return 0;
}

static void SendNpad(int i, bool on, int level)
{
    HidVibrationValue v[2];

    for (int k = 0; k < 2; k++)
    {
        v[k].amp_low = on ? kLevels[level].switchLow : 0;
        v[k].freq_low = SWITCH_LOW_HZ;
        v[k].amp_high = on ? kLevels[level].switchHigh : 0;
        v[k].freq_high = SWITCH_HIGH_HZ;
    }
    hidSendVibrationValues(sNpad[i].handles, v, sNpad[i].count);
}

/* While on, it is sent again now and then: hid keeps the last value, and
 * one may have been lost (back from the HOME menu). */
#define SWITCH_RESEND 15

static void SwitchRumble(bool on, bool changed, uint32_t frame, int level)
{
    if (on && frame % SWITCH_RESEND == 0)
        changed = true;
    for (int i = 0; i < NPADS; i++)
    {
        int count;
        u32 style = NpadStyle(kNpads[i], &count);

        if (style != sNpad[i].style)
        {
            /* Connected, changed or gone: set up again, given the state. */
            sNpad[i].style = 0;
            if (style != 0 && R_SUCCEEDED(hidInitializeVibrationDevices(sNpad[i].handles, count, kNpads[i], style)))
            {
                sNpad[i].style = style, sNpad[i].count = count;
                if (on)
                    SendNpad(i, true, level);
            }
        }
        else if (changed && style != 0)
            SendNpad(i, on, level);
    }
}
#endif

/* ── SDL's controllers, and Android's vibrators ──────────────────────── */

#ifndef __SWITCH__
static void PadsRumble(SDL_GameController *const *pads, int count, bool on, bool changed, int level)
{
    for (int i = 0; i < count; i++)
    {
        if (pads[i] == NULL)
            continue;
        if (on) /* (the same values: renewed) */
            SDL_GameControllerRumble(pads[i], kLevels[level].sdlLow, kLevels[level].sdlHigh, SDL_MS);
        else if (changed)
            SDL_GameControllerRumble(pads[i], 0, 0, 0);
    }
}
#endif

#ifdef __ANDROID__
#define TO_SDL 4 /* (with NX_RUMBLE_DEVICE and NX_RUMBLE_PADS) */

void NxRumble_ControllersChanged(void)
{
    char pads[256];

    if (R.quiet)
        return;
    R.route = NxAndroid_RumbleRoute(pads, sizeof(pads));
    if (pads[0] != 0)
        NxLog_Write(NX_LOG_INFO, "rumble: controllers: %s", pads);
}

/* Where it goes: with the finger, to the device; to the controllers SDL can
 * rumble, through it; to the others, as Java says. */
static int Where(SDL_GameController *const *pads, int count, bool finger)
{
    static const char *const kNames[] = {"nowhere", "the device's vibrator", "the controllers' vibrators",
                                         "the controllers' vibrators and the device's", "the controllers, by SDL",
                                         "the controllers, by SDL, and the device's vibrator"};
    int to = finger || R.route == 0 ? NX_RUMBLE_DEVICE : R.route;

    if (!finger)
        for (int i = 0; i < count; i++)
            if (pads[i] != NULL && SDL_GameControllerHasRumble(pads[i]))
            {
                to = TO_SDL | (R.route == (NX_RUMBLE_DEVICE | NX_RUMBLE_PADS) ? NX_RUMBLE_DEVICE : 0);
                break;
            }
    if (to != R.to)
        NxLog_Write(NX_LOG_INFO, "rumble: goes to %s", kNames[to]);
    return to;
}

/* hard: at once (pause, quitting, the setting off, another way to go);
 * otherwise the game's motor stopped, and a knock may play out. */
static void AndroidRumble(int to, bool on, bool changed, uint32_t frame, int level, bool hard)
{
    to &= NX_RUMBLE_DEVICE | NX_RUMBLE_PADS;
    if (to == 0)
        return;
    if (!on)
    {
        if (changed && hard)
            NxAndroid_RumbleStop();
        else if (changed)
            NxAndroid_RumbleEnd();
    }
    else if (changed || frame - R.phonePlayed >= PHONE_RENEW)
    {
        NxAndroid_RumbleStart(to, PHONE_MS, kLevels[level].phone, level);
        R.phonePlayed = frame;
    }
}
#endif

/* ── Each frame ──────────────────────────────────────────────────────── */

static void Send(SDL_GameController *const *pads, int count, bool finger, bool on, bool changed, uint32_t frame,
                 int level, bool hard)
{
    if (R.quiet)
        return;
#if defined(__SWITCH__)
    (void)pads, (void)count, (void)finger, (void)hard;
    SwitchRumble(on, changed, frame, level);
#elif defined(__ANDROID__)
    int to = Where(pads, count, finger);

    if (to != R.to && R.on) /* (changing over, the one left stops) */
    {
        AndroidRumble(NX_RUMBLE_DEVICE, false, true, frame, level, true);
        PadsRumble(pads, count, false, true, level);
        changed = true;
    }
    R.to = to;
    if (to & TO_SDL)
        PadsRumble(pads, count, on, changed, level);
    AndroidRumble(to, on, changed, frame, level, level == 0 || hard);
#else
    (void)finger, (void)frame, (void)hard;
    PadsRumble(pads, count, on, changed, level);
#endif
}

void NxRumble_Frame(SDL_GameController *const *pads, int count, bool finger, uint32_t frame)
{
    bool game = R.told && R.wanted;
    int level = Level();
    bool on = level > 0 && (game || R.test > 0);
    /* (Another level while it runs: sent again at the new one.) */
    bool changed = on != R.on || (on && level != R.level);

    R.told = false;
    if (R.test > 0)
        R.test--;
    if (game != R.gameOn)
    {
        R.gameOn = game;
        R.gamePulses += game;
    }
    R.gameFrames += game;
    if (changed && R.log)
    {
        if (on)
        {
            NxLog_Write(NX_LOG_INFO, "rumble on at frame %lu, %s%s", (unsigned long)frame,
                        level + 1 != R.loggedLevel ? Strengths(level) : kLevels[level].name, game ? "" : " (test)");
            R.loggedLevel = level + 1;
        }
        else
            NxLog_Write(NX_LOG_INFO, "rumble off at frame %lu, after %lu", (unsigned long)frame,
                        (unsigned long)(frame - R.onFrame));
    }
    if (changed && on && !R.on)
    {
        R.onFrame = frame;
        R.pulses++;
    }
    R.frames += on;
    Send(pads, count, finger, on, changed, frame, level, false);
    R.on = on;
    R.level = level;
}

void NxRumble_Stop(SDL_GameController *const *pads, int count)
{
    if (!R.on)
        return;
    if (R.log)
        NxLog_Write(NX_LOG_INFO, "rumble stopped: the app is going to the background");
    Send(pads, count, false, false, true, 0, R.level, true);
#ifdef __ANDROID__
    AndroidRumble(NX_RUMBLE_DEVICE, false, true, 0, R.level, true);
#endif
    R.on = false;
}

void NxRumble_Shutdown(SDL_GameController *const *pads, int count)
{
    if (R.on)
    {
        R.test = 0;
        R.told = false;
        Send(pads, count, false, false, true, 0, R.level, true);
#ifdef __ANDROID__
        AndroidRumble(NX_RUMBLE_DEVICE, false, true, 0, R.level, true);
#endif
        R.on = false;
    }
    if (R.log)
        NxLog_Write(NX_LOG_INFO, "rumble: the game's motor ran %u times (%u frames); sent %u times (%u frames)",
                    R.gamePulses, R.gameFrames, R.pulses, R.frames);
}
