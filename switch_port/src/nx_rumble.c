/*
 * Rumble: the motor the game drove through the Game Boy Player
 * (src/gbplayer.c), on the controllers. The game tells its state every frame
 * a board runs (Platform_Rumble in bridge/nx_game_bridge.c, through
 * NxPlatform_Rumble); each presented frame it goes out here, if the setting
 * lets it. A frame it was not told (a menu, the options over a frozen game,
 * the game gone) the motor stops.
 *
 * The original's motor is on or off, nothing between, in steps of two frames
 * (100 ms for a bumper's pattern 7). Each machine gives it one fixed
 * strength, chosen so that a two-frame pulse is felt and a long one is not
 * harsh:
 *   PC, and controllers on Android (SDL_GameControllerRumble): the heavy
 *     motor at 62 %, the light one at 37 %.
 *   Switch (hid, both Joy-Cons, handheld included, and the Pro Controller):
 *     0.5 at 160 Hz and 0.3 at 320 Hz, the usual frequencies of the two
 *     bands. SDL's own Switch rumble is not used: it gives amplitudes past
 *     their range and only one Joy-Con of a pair.
 *   Android with the finger (no controller): the phone's vibrator, through
 *     SDL's haptic device, at 60 %.
 *
 * rumblelog=1: every change in the log, and a count at the end.
 */

#include <SDL.h>
#include <stdbool.h>
#include <stdint.h>
#ifdef __SWITCH__
#include <switch.h>
#endif

#include "nx_platform.h"
#include "nx_rumble.h"
#include "nx_settings.h"

#define SDL_LOW 0xA000
#define SDL_HIGH 0x6000
#define SDL_MS 100 /* renewed every frame it is on: a stalled game stops it */
#define PHONE_STRENGTH 0.6f
#define PHONE_MS 1500 /* played again before it ends, while on */
/* The options' test when it is turned on: as long as the original's
 * (pattern 11, twenty steps of two frames). */
#define TEST_FRAMES 40

static struct
{
    bool quiet; /* no devices: headless */
    bool log;
    bool told, wanted; /* the game, since the last presented frame */
    bool on;           /* what the controllers were last given */
    int test;          /* frames of the options' test left */
    uint32_t onFrame;
    unsigned gamePulses, gameFrames; /* the game's motor */
    unsigned pulses, frames;         /* what went out */
    bool gameOn;
#ifdef __ANDROID__
    SDL_Haptic *phone;
    bool phoneTried;
    uint32_t phonePlayed;
#endif
} R;

void NxPlatform_Rumble(bool on)
{
    R.told = true;
    R.wanted = on;
}

void NxPlatform_RumbleTest(void)
{
    R.test = TEST_FRAMES;
}

#ifdef __ANDROID__
static SDL_Haptic *Phone(void);
#endif

void NxRumble_Init(bool log, bool quiet)
{
    R.log = log;
    R.quiet = quiet;
#ifdef __ANDROID__
    /* The vibrator found now, not at the first knock (it asks Java). */
    if (!quiet)
        Phone();
#endif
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

static void SendNpad(int i, bool on)
{
    HidVibrationValue v[2];

    for (int k = 0; k < 2; k++)
    {
        v[k].amp_low = on ? 0.5f : 0;
        v[k].freq_low = 160;
        v[k].amp_high = on ? 0.3f : 0;
        v[k].freq_high = 320;
    }
    hidSendVibrationValues(sNpad[i].handles, v, sNpad[i].count);
}

/* While on, it is sent again now and then: hid keeps the last value, and
 * one may have been lost (back from the HOME menu). */
#define SWITCH_RESEND 15

static void SwitchRumble(bool on, bool changed, uint32_t frame)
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
                    SendNpad(i, true);
            }
        }
        else if (changed && style != 0)
            SendNpad(i, on);
    }
}
#endif

/* ── SDL: controllers, and the phone's vibrator ──────────────────────── */

#ifndef __SWITCH__
static void PadsRumble(SDL_GameController *const *pads, int count, bool on, bool changed)
{
    for (int i = 0; i < count; i++)
    {
        if (pads[i] == NULL)
            continue;
        if (on)
            SDL_GameControllerRumble(pads[i], SDL_LOW, SDL_HIGH, SDL_MS); /* (the same values: renewed) */
        else if (changed)
            SDL_GameControllerRumble(pads[i], 0, 0, 0);
    }
}
#endif

#ifdef __ANDROID__
/* SDL lists the phone's own vibrator among its haptic devices. */
static SDL_Haptic *Phone(void)
{
    if (R.phoneTried)
        return R.phone;
    R.phoneTried = true;
    if (SDL_InitSubSystem(SDL_INIT_HAPTIC) != 0)
    {
        NxLog_Write(NX_LOG_ERROR, "rumble: no haptic devices (%s)", SDL_GetError());
        return NULL;
    }
    for (int i = 0; i < SDL_NumHaptics() && R.phone == NULL; i++)
    {
        const char *name = SDL_HapticName(i);

        if (name != NULL && SDL_strcmp(name, "VIBRATOR_SERVICE") == 0)
        {
            R.phone = SDL_HapticOpen(i);
            if (R.phone != NULL && SDL_HapticRumbleInit(R.phone) != 0)
            {
                SDL_HapticClose(R.phone);
                R.phone = NULL;
            }
        }
    }
    NxLog_Write(NX_LOG_INFO, "rumble: the phone's vibrator %s", R.phone != NULL ? "found" : "not found");
    return R.phone;
}

static void PhoneRumble(bool on, bool changed, uint32_t frame)
{
    SDL_Haptic *phone;

    if (!on && !changed)
        return;
    phone = Phone();
    if (phone == NULL)
        return;
    if (!on)
        SDL_HapticRumbleStop(phone);
    else if (changed || frame - R.phonePlayed >= PHONE_MS * 60 / 1000 - 15)
    {
        SDL_HapticRumblePlay(phone, PHONE_STRENGTH, PHONE_MS);
        R.phonePlayed = frame;
    }
}
#endif

/* ── Each frame ──────────────────────────────────────────────────────── */

static void Send(SDL_GameController *const *pads, int count, bool finger, bool on, bool changed, uint32_t frame)
{
    if (R.quiet)
        return;
#if defined(__SWITCH__)
    (void)pads, (void)count, (void)finger;
    SwitchRumble(on, changed, frame);
#elif defined(__ANDROID__)
    /* Playing with the finger: the phone; with a controller: the
     * controller. Changing over, the one left stops. */
    static bool fingerWas;

    if (finger != fingerWas && R.on)
    {
        if (fingerWas)
            PhoneRumble(false, true, frame);
        else
            PadsRumble(pads, count, false, true);
        changed = true;
    }
    fingerWas = finger;
    if (finger)
        PhoneRumble(on, changed, frame);
    else
        PadsRumble(pads, count, on, changed);
#else
    (void)finger, (void)frame;
    PadsRumble(pads, count, on, changed);
#endif
}

void NxRumble_Frame(SDL_GameController *const *pads, int count, bool finger, uint32_t frame)
{
    bool game = R.told && R.wanted;
    bool on = gNxSettings.rumble && (game || R.test > 0);
    bool changed = on != R.on;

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
            NxLog_Write(NX_LOG_INFO, "rumble on at frame %lu%s", (unsigned long)frame, game ? "" : " (test)");
        else
            NxLog_Write(NX_LOG_INFO, "rumble off at frame %lu, after %lu", (unsigned long)frame,
                        (unsigned long)(frame - R.onFrame));
    }
    if (changed && on)
    {
        R.onFrame = frame;
        R.pulses++;
    }
    R.frames += on;
    Send(pads, count, finger, on, changed, frame);
    R.on = on;
}

void NxRumble_Shutdown(SDL_GameController *const *pads, int count)
{
    if (R.on)
    {
        R.test = 0;
        R.told = false;
        Send(pads, count, false, false, true, 0);
#ifdef __ANDROID__
        PhoneRumble(false, true, 0);
#endif
        R.on = false;
    }
#ifdef __ANDROID__
    if (R.phone != NULL)
        SDL_HapticClose(R.phone);
    R.phone = NULL;
#endif
    if (R.log)
        NxLog_Write(NX_LOG_INFO, "rumble: the game's motor ran %u times (%u frames); sent %u times (%u frames)",
                    R.gamePulses, R.gameFrames, R.pulses, R.frames);
}
