/* What each button does on a table (nx_buttons.h). The game knows ten keys and
 * a recorded game keeps those and the button setup, so the
 * player's own setup, with any button, plays through one of the GBA's: there
 * each input has a key of its own, which only what the player set presses. */
#include "global.h"
#include "main.h"

#include "nx_buttons.h"
#include "nx_platform.h"
#include "nx_settings.h"

#define NO_BUTTON 0x10000 // a binding: the player gave its button to another input

static const u16 kOwnKeys[NX_BOARD_INPUTS] = {DPAD_LEFT, A_BUTTON, L_BUTTON, R_BUTTON, DPAD_UP};
// The type A's nudges, whose buttons are apart here: the keyboard's zoom, or a
// controller's with nothing to do, unless set to nudge (the setting of each).
static const u16 kShoulders[NX_BOARD_INPUTS] = {0, 0, L_BUTTON, R_BUTTON, L_BUTTON | R_BUTTON};
// The port's own, whatever the setup.
static const u16 kPort[NX_BOARD_INPUTS] = {NX_KEY_ZL, NX_KEY_ZR, NX_KEY_STICK_LEFT, NX_KEY_STICK_RIGHT, B_BUTTON};

static int *Shoulders(void)
{
    return NxPlatform_KeyboardLeads() ? &gNxSettings.shoulderKeys : &gNxSettings.shoulders;
}

static bool8 Own(void)
{
    return gMain_saveData.buttonConfigType == BUTTON_CONFIG_TYPE_EDIT;
}

static u16 GameKeysOf(int input)
{
    return (gMain.buttonConfigs[input][0] | gMain.buttonConfigs[input][1]) & KEYS_MASK;
}

static bool8 Valid(int keys)
{
    int count = 0;

    for (int i = 0; i < 16; i++)
        count += keys >> i & 1;
    return keys > 0 && keys <= 0xFFFF && count <= 2 && !(keys & START_BUTTON);
}

// The buttons the setup in use gives an input. The player's own are the
// port's setting where the game's save cannot hold them.
static u16 SetKeys(int input)
{
    if (!Own())
        return GameKeysOf(input);
    if (gNxSettings.bind[input] == NO_BUTTON)
        return 0;
    if (Valid(gNxSettings.bind[input]))
        return gNxSettings.bind[input];
    return (gMain_saveData.customButtonConfig[input][0] | gMain_saveData.customButtonConfig[input][1]) & KEYS_MASK;
}

static void Store(int input, int keys)
{
    u16 a = 0, b = 0, save = keys != NO_BUTTON && !(keys & ~KEYS_MASK) ? keys : kOwnKeys[input];

    gNxSettings.bind[input] = keys;
    for (int i = 0; i < 10; i++)
        if (save & 1 << i)
        {
            if (a == 0)
                a = 1 << i;
            else
                b = 1 << i;
        }
    gMain_saveData.customButtonConfig[input][0] = a;
    gMain_saveData.customButtonConfig[input][1] = b;
}

void NxButtons_Now(NxButtons *out, bool classic)
{
    bool8 nudge = !classic && *Shoulders();

    memset(out, 0, sizeof(*out));
    for (int i = 0; i < NX_BOARD_INPUTS; i++)
    {
        u16 keys = SetKeys(i);

        if (classic || keys != kShoulders[i])
            out->acts[i][0] = keys, out->used |= keys;
    }
    for (int i = 0; i < NX_BOARD_INPUTS; i++)
    {
        int n = out->acts[i][0] != 0;

        if (!(out->used & kPort[i]))
            out->acts[i][n++] = kPort[i];
        if (nudge && kShoulders[i] != 0 && !(out->used & kShoulders[i]))
            out->acts[i][n++] = kShoulders[i];
    }
    if (!classic)
    {
        out->zoom = nudge || !NxPlatform_KeyboardLeads() ? 0 : (L_BUTTON | R_BUTTON) & ~out->used;
        out->tilt = (DPAD_UP | DPAD_DOWN) & ~out->used;
    }
    out->skip = !(out->used & NX_KEY_X) ? NX_KEY_X : !(out->used & SELECT_BUTTON) ? SELECT_BUTTON : 0;
}

void NxButtons_StartOwn(void)
{
    if (Own())
        return;
    for (int i = 0; i < NX_BOARD_INPUTS; i++)
        Store(i, GameKeysOf(i));
    gMain_saveData.buttonConfigType = BUTTON_CONFIG_TYPE_EDIT;
    NxButtons_Follow();
    NxSettings_MarkChanged();
}

void NxButtons_Bind(int input, uint16_t keys)
{
    u16 old;

    if (input < 0 || input >= NX_BOARD_INPUTS || !Valid(keys))
        return;
    old = SetKeys(input);
    for (int i = 0; i < NX_BOARD_INPUTS; i++)
        if (i != input && SetKeys(i) == keys)
        {
            // (The type A's nudges, which may be only names, are not passed
            // on; the port's own button stays.)
            bool8 passed = old != 0 && old != kShoulders[input] && keys != kShoulders[i];

            Store(i, passed ? old : NO_BUTTON);
            if (passed && old == kShoulders[i])
                *Shoulders() = 1; // (as below)
        }
    Store(input, keys);
    // Set by hand to what the option gives: that option.
    if (keys == kShoulders[input])
        *Shoulders() = 1;
    NxSettings_MarkChanged();
}

void NxButtons_Follow(void)
{
    if (Own())
        for (int i = 0; i < NX_BOARD_INPUTS; i++)
            gMain.buttonConfigs[i][0] = kOwnKeys[i], gMain.buttonConfigs[i][1] = 0;
}

unsigned NxButtons_Inputs(uint16_t keys, uint16_t touch, bool classic)
{
    NxButtons now;
    u16 mine = keys & ~touch;
    unsigned out = 0;

    NxButtons_Now(&now, classic);
    for (int i = 0; i < NX_BOARD_INPUTS; i++)
    {
        bool8 pressed = (touch & kPort[i]) != 0;

        for (int j = 0; j < 3; j++)
            pressed |= now.acts[i][j] != 0 && (mine & now.acts[i][j]) == now.acts[i][j];
        out |= (unsigned)pressed << i;
    }
    return out;
}

uint16_t NxButtons_Board(uint16_t keys, uint16_t touch, bool classic)
{
    NxButtons now;
    u16 mine = keys & ~touch, setup = 0, out;
    unsigned inputs = NxButtons_Inputs(keys, touch, classic);

    NxButtons_Now(&now, classic);
    for (int i = 0; i < NX_BOARD_INPUTS; i++)
        setup |= GameKeysOf(i);
    // The keys that press no input go to the game as they are, but for the
    // port's and the camera's.
    out = ((mine & ~(setup | now.used)) | touch) & KEYS_MASK & ~B_BUTTON;
    if (!classic)
        out &= ~(L_BUTTON | R_BUTTON | DPAD_UP | DPAD_DOWN);
    for (int i = 0; i < NX_BOARD_INPUTS; i++)
        if (inputs >> i & 1)
            out |= GameKeysOf(i);
    return out;
}
