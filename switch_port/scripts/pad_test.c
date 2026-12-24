/*
 * Controllers that are not there, to try the game with (check_pad.sh). Loaded
 * before SDL (LD_PRELOAD) in a run with a window, offscreen or not:
 *
 *   PAD_KINDS=ps5,xbox,...  the controllers connected at the start: ps4 ps5
 *                           xbox nintendo unknown
 *   PAD_SCRIPT=FILE         lines "FRAME PAD +NAME" (pressed) or "-NAME" (let
 *                           go), with SDL's names of the buttons, done as that
 *                           frame is shown; leftx, lefty, rightx or righty:
 *                           that stick leaning most of the way; tab: the
 *                           keyboard's, only its events, as a tap that is
 *                           over before the keyboard is read
 *   PAD_TAPS=FRAME:NAME:COUNT:HOLD:EVERY  from that frame on, a button of the
 *                           first one tapped COUNT times from another thread,
 *                           held HOLD ms every EVERY ms, as Android gives them:
 *                           at any moment of a frame
 *   PAD_SLOW=FRAME:MS       from that frame on, each that much longer
 */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <SDL.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_PADS 4
#define MAX_STEPS 4096

static const struct
{
    const char *kind, *name;
    Uint16 vendor, product;
    SDL_GameControllerType type; /* (SDL's own for one of these: virtual) */
} kKinds[] = {
    {"ps4", "PS4 Controller", 0x054c, 0x09cc, SDL_CONTROLLER_TYPE_PS4},
    {"ps5", "DualSense Wireless Controller", 0x054c, 0x0ce6, SDL_CONTROLLER_TYPE_PS5},
    {"xbox", "Xbox Series X Controller", 0x045e, 0x0b12, SDL_CONTROLLER_TYPE_XBOXONE},
    {"nintendo", "Nintendo Switch Pro Controller", 0x057e, 0x2009, SDL_CONTROLLER_TYPE_NINTENDO_SWITCH_PRO},
    {"unknown", "Generic Pad", 0x1234, 0x5678, SDL_CONTROLLER_TYPE_UNKNOWN},
};

static SDL_Joystick *sPads[MAX_PADS];
static int sPadCount, sSteps, sNext;
static struct
{
    unsigned frame;
    int pad, button, down;
} sStep[MAX_STEPS];
static unsigned sFrame, sTapFrame, sSlowFrame, sSlow;
static int sTapButton, sTapCount, sTapHold, sTapEvery;

static void Set(int pad, int button, int down)
{
    if (pad < 0 || pad >= sPadCount)
        return;
    if (button == 300) /* the keyboard */
    {
        SDL_Event e = {.key = {.type = down ? SDL_KEYDOWN : SDL_KEYUP, .timestamp = SDL_GetTicks(),
                               .state = down ? SDL_PRESSED : SDL_RELEASED,
                               .keysym = {.scancode = SDL_SCANCODE_TAB, .sym = SDLK_TAB}}};

        SDL_PushEvent(&e);
    }
    else if (button >= 200) /* the sticks */
        SDL_JoystickSetVirtualAxis(sPads[pad], button - 200, down ? 26000 : 0);
    else if (button >= 100) /* the triggers */
        SDL_JoystickSetVirtualAxis(sPads[pad], button - 100, down ? 32767 : -32768);
    else
        SDL_JoystickSetVirtualButton(sPads[pad], button, down ? 1 : 0);
}

static int Button(const char *name)
{
    if (strcmp(name, "lefttrigger") == 0)
        return 100 + SDL_CONTROLLER_AXIS_TRIGGERLEFT;
    if (strcmp(name, "righttrigger") == 0)
        return 100 + SDL_CONTROLLER_AXIS_TRIGGERRIGHT;
    if (strcmp(name, "tab") == 0)
        return 300;
    for (int i = SDL_CONTROLLER_AXIS_LEFTX; i <= SDL_CONTROLLER_AXIS_RIGHTY; i++)
        if (strcmp(name, SDL_GameControllerGetStringForAxis((SDL_GameControllerAxis)i)) == 0)
            return 200 + i;
    return SDL_GameControllerGetButtonFromString(name);
}

static int Taps(void *unused)
{
    (void)unused;
    for (int i = 0; i < sTapCount; i++)
    {
        for (int down = 1; down >= 0; down--)
        {
            Set(0, sTapButton, down);
            SDL_JoystickUpdate(); /* (the state and its event, from this thread) */
            SDL_Delay((Uint32)(down ? sTapHold : sTapEvery - sTapHold));
        }
    }
    fprintf(stderr, "[pad] %d taps given\n", sTapCount);
    return 0;
}

int SDL_Init(Uint32 flags)
{
    int (*init)(Uint32) = (int (*)(Uint32))dlsym(RTLD_NEXT, "SDL_Init"), result;
    char kinds[128], name[32], sign;
    FILE *file;

    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    result = init(flags);
    if (result != 0 || !(flags & SDL_INIT_GAMECONTROLLER))
        return result;
    snprintf(kinds, sizeof(kinds), "%s", getenv("PAD_KINDS") != NULL ? getenv("PAD_KINDS") : "unknown");
    for (char *k = strtok(kinds, ","); k != NULL; k = strtok(NULL, ","))
        for (unsigned i = 0; i < sizeof(kKinds) / sizeof(kKinds[0]); i++)
            if (strcmp(k, kKinds[i].kind) == 0 && sPadCount < MAX_PADS)
            {
                SDL_VirtualJoystickDesc desc = {.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION,
                                                .type = SDL_JOYSTICK_TYPE_GAMECONTROLLER,
                                                .naxes = SDL_CONTROLLER_AXIS_MAX,
                                                .nbuttons = SDL_CONTROLLER_BUTTON_MAX,
                                                .vendor_id = kKinds[i].vendor,
                                                .product_id = kKinds[i].product,
                                                .name = kKinds[i].name};
                int index = SDL_JoystickAttachVirtualEx(&desc);

                if (index < 0 || (sPads[sPadCount] = SDL_JoystickOpen(index)) == NULL)
                    fprintf(stderr, "[pad] %s: %s\n", k, SDL_GetError());
                else
                {
                    sPadCount++;
                    Set(sPadCount - 1, 100 + SDL_CONTROLLER_AXIS_TRIGGERLEFT, 0);
                    Set(sPadCount - 1, 100 + SDL_CONTROLLER_AXIS_TRIGGERRIGHT, 0);
                }
            }
    if (getenv("PAD_SCRIPT") != NULL && (file = fopen(getenv("PAD_SCRIPT"), "r")) != NULL)
    {
        while (sSteps < MAX_STEPS
               && fscanf(file, "%u %d %c%31s", &sStep[sSteps].frame, &sStep[sSteps].pad, &sign, name) == 4)
            sStep[sSteps].button = Button(name), sStep[sSteps++].down = sign == '+';
        fclose(file);
    }
    if (getenv("PAD_TAPS") != NULL
        && sscanf(getenv("PAD_TAPS"), "%u:%31[^:]:%d:%d:%d", &sTapFrame, name, &sTapCount, &sTapHold, &sTapEvery) == 5)
        sTapButton = Button(name);
    if (getenv("PAD_SLOW") != NULL)
        sscanf(getenv("PAD_SLOW"), "%u:%u", &sSlowFrame, &sSlow);
    return result;
}

SDL_GameControllerType SDL_GameControllerGetType(SDL_GameController *pad)
{
    Uint16 vendor = SDL_GameControllerGetVendor(pad), product = SDL_GameControllerGetProduct(pad);

    for (unsigned i = 0; i < sizeof(kKinds) / sizeof(kKinds[0]); i++)
        if (kKinds[i].vendor == vendor && kKinds[i].product == product)
            return kKinds[i].type;
    return SDL_CONTROLLER_TYPE_UNKNOWN;
}

void SDL_GL_SwapWindow(SDL_Window *window)
{
    static void (*swap)(SDL_Window *);

    if (swap == NULL)
        swap = (void (*)(SDL_Window *))dlsym(RTLD_NEXT, "SDL_GL_SwapWindow");
    if (sSlowFrame != 0 && sFrame >= sSlowFrame)
        SDL_Delay(sSlow);
    swap(window);
    sFrame++;
    while (sNext < sSteps && sStep[sNext].frame <= sFrame)
        Set(sStep[sNext].pad, sStep[sNext].button, sStep[sNext].down), sNext++;
    if (sTapFrame != 0 && sFrame == sTapFrame)
        SDL_DetachThread(SDL_CreateThread(Taps, "taps", NULL));
}
