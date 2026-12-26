/* The Red and Blue tables in the field select: see nx_gameboy_bridge.h. */
#include "global.h"
#include "main.h"
#include "m4a.h"
#include "variables.h"
#include "constants/bg_music.h"
#include "constants/fields.h"
#include "constants/score.h"

#include "fe_addgb.h"
#include "fe_gameboy.h"
#include "fe_options.h"
#include "fe_update.h"
#include "nx_buttons.h"
#include "nx_classic.h"
#include "nx_gameboy.h"
#include "nx_gameboy_bridge.h"
#include "nx_gb_red.h"
#include "nx_models.h"
#include "nx_platform.h"
#include "nx_settings.h"

void FieldSelect_PortState(s32 *out);
bool8 FieldSelect_PortChangeMode(void);

enum
{
    GO_FRAMES = 54,   /* the card grows and the screen goes white */
    BACK_FRAMES = 18, /* and comes back from it */
};

enum
{
    DRAWER_NONE,
    DRAWER_SAVED, /* its saved game or a new one */
    DRAWER_SPEED, /* the ball's, for a new one on this game's engine */
};

static struct
{
    bool8 page; // Red and Blue are on show
    u8 table;   // of theirs, the chosen one
    u8 drawer;
    u8 pick;      // in the drawer, the chosen one of the two
    bool8 fresh;  // a new one
    bool8 engine; // on this game's engine
    bool8 asked;  // whether it may start
    u8 go, back;
} S;

#define GB_TABLE(table) ((table) == NX_GB_BLUE ? GB_TABLE_BLUE : GB_TABLE_RED)

// Whether the tables have the new mode to choose: it stands on their 3D
// Pokémon, which have to be here or to be had.
static bool8 HasNew(void)
{
    return NxModels_HasGameBoy() || FeAddGb_HasModelsToGet();
}

// Which of the two the table's next game is.
static bool8 OnEngine(void)
{
    return HasNew() && !gNxSettings.classic;
}

static bool8 OnFieldSelect(s32 state[5])
{
    if (gMain.mainState != STATE_FIELD_SELECT)
        return FALSE;
    FieldSelect_PortState(state);
    return gMain.subState == 1;
}

static void Page(bool8 page)
{
    S.page = page, S.drawer = DRAWER_NONE;
    m4aSongNumStart(SE_DEX_INFO_FIELD_SELECT_MOVE);
}

static void Choose(void)
{
    m4aSongNumStart(SE_MENU_SELECT);
    if (!NxGameBoy_Have())
    {
        FeAddGb_Open(FE_ADDGB_ROM);
        return;
    }
    S.engine = OnEngine();
    if (S.engine && !NxModels_HasGameBoy())
    {
        FeAddGb_Open(FE_ADDGB_MODELS);
        return;
    }
    switch (S.drawer)
    {
    case DRAWER_NONE:
        S.fresh = TRUE;
        if (S.engine ? GbRed_HasSavedGame(GB_TABLE(S.table)) : NxGameBoy_Saved(S.table))
        {
            S.drawer = DRAWER_SAVED, S.pick = 0;
            return;
        }
        break;
    case DRAWER_SAVED:
        S.fresh = S.pick;
        break;
    case DRAWER_SPEED:
        gMain_saveData.ballSpeed = S.pick;
        SaveFile_WriteToSram();
        S.go = 1;
        return;
    }
    if (S.engine && S.fresh)
        S.drawer = DRAWER_SPEED, S.pick = gMain_saveData.ballSpeed;
    else
        S.go = 1;
}

void NxGameBoyBridge_Keys(u16 *keys, u16 pressed)
{
    s32 f[5];
    FeMenuState menu;
    u16 held = *keys;

    if (gMain.mainState != STATE_FIELD_SELECT)
    {
        memset(&S, 0, sizeof(S));
        if (gMain.mainState != STATE_GAME_MAIN)
            GbRed_Ask(GB_TABLE_NONE); // (left before it began)
    }
    // (Not on the original's own menu, which cannot show them.)
    if (!OnFieldSelect(f) || !NxFrontend_MenuState(&menu))
        return;
    if (!S.page)
    {
        // On to them from Sapphire (also as its card still turns).
        if ((pressed & DPAD_RIGHT) && f[0] == FIELD_SAPPHIRE && f[1] <= FE_FIELD_CHANGING)
        {
            Page(TRUE);
            S.table = NX_GB_RED;
            *keys &= ~KEYS_MASK;
        }
        return;
    }
    *keys &= ~KEYS_MASK;
    if (S.go > 0)
        return;
    // New or classic, as src/field_select.c takes it.
    if ((pressed & (DPAD_UP | DPAD_DOWN)) && !(held & (DPAD_LEFT | DPAD_RIGHT)) && HasNew() && NxGameBoy_Have()
        && FieldSelect_PortChangeMode())
    {
        S.drawer = DRAWER_NONE; // (the other has its own saved game)
        m4aSongNumStart(SE_MENU_MOVE);
        return;
    }
    if (S.drawer)
    {
        if (pressed & (DPAD_LEFT | DPAD_RIGHT))
        {
            S.pick = !S.pick;
            m4aSongNumStart(SE_MENU_MOVE);
        }
        else if (pressed & A_BUTTON)
            Choose();
        else if (pressed & B_BUTTON)
        {
            S.drawer = DRAWER_NONE;
            m4aSongNumStart(SE_MENU_CANCEL);
        }
        return;
    }
    if (pressed & DPAD_LEFT)
    {
        if (S.table == NX_GB_RED)
        {
            Page(FALSE);
            NxFrontend_HoldBack(DPAD_LEFT); // (Ruby is one more press away)
        }
        else
        {
            S.table = NX_GB_RED;
            m4aSongNumStart(SE_DEX_INFO_FIELD_SELECT_MOVE);
        }
    }
    else if ((pressed & DPAD_RIGHT) && S.table == NX_GB_RED)
    {
        S.table = NX_GB_BLUE;
        m4aSongNumStart(SE_DEX_INFO_FIELD_SELECT_MOVE);
    }
    else if (pressed & A_BUTTON)
        Choose();
    else if (pressed & B_BUTTON)
        *keys |= B_BUTTON; // to the title, as from the others
}

void NxGameBoyBridge_Menu(FeMenuState *out)
{
    float white = S.go > GO_FRAMES - 18 ? (S.go - (GO_FRAMES - 18)) / 18.0f : (float)S.back / BACK_FRAMES;
    NxGameBoyScore best;

    if (gMain.mainState != STATE_FIELD_SELECT)
        return;
    out->gbNew = HasNew();
    for (int i = 0; i < NX_GB_TABLES; i++)
        if (NxGameBoy_Score(i, 0, &best))
            out->best[2 + i] = best.score;
    if (HasNew() && !gNxSettings.classic)
        for (int i = 0; i < NX_GB_TABLES; i++)
        {
            const struct HighScoreEntry *top = GbRed_Scores(GB_TABLE(i));

            out->best[2 + i] = (uint64_t)top->data.parts.scoreHi * SCORE_HI_STEP + top->data.parts.scoreLo;
        }
    if (!S.page)
        return;
    if (OnEngine())
        GbRed_Prepare();
    out->page = 1;
    out->field = 2 + S.table;
    out->noRom = !NxGameBoy_Have();
    out->unsaved = NxGameBoy_Unwritten();
    if (out->unsaved && NxPlatform_FrameCount() % 300 == 0)
        NxGameBoy_Flush(); // (there may be room now)
    out->fieldState = S.go > 0 ? FE_FIELD_CONFIRMED : S.drawer ? FE_FIELD_BALL_SPEED : FE_FIELD_CHOOSE;
    out->onlyClassic = out->noRom || !HasNew();
    out->speedVisible = S.drawer != DRAWER_NONE;
    out->savedDrawer = S.drawer == DRAWER_SAVED;
    out->ballSpeed = S.pick;
    if (white > out->white)
        out->white = white > 1 ? 1 : white;
}

/* Taps: chosen at once. (nx_frontend_bridge.c has the game's own tables'.) */
void NxFrontend_SelectPage(int page)
{
    s32 f[5];

    if (OnFieldSelect(f) && S.go == 0 && f[1] <= FE_FIELD_CHANGING && page != S.page)
    {
        Page(page != 0);
        S.table = NX_GB_RED;
    }
}

bool8 NxGameBoyBridge_SelectField(int field)
{
    if (!S.page || field < 2)
        return S.page;
    if (S.go == 0 && S.table != field - 2)
        S.table = field - 2, S.drawer = DRAWER_NONE;
    return TRUE;
}

bool8 NxGameBoyBridge_SelectSpeed(int speed)
{
    if (S.page && S.drawer)
        S.pick = speed;
    return S.page;
}

/* ---- the ROM's and its models' screens (fe_addgb.h) ---- */

static bool8 Add(bool8 (*show)(void))
{
    bool8 going = TRUE;
    u16 previous = 0xFFFF;
    unsigned repeat = 0;

    NxPlatform_SetTableButtons(false);
    NxPlatform_StayAwake(true);
    while (going)
    {
        u16 keys, held, pressed;

        // The menu's song goes on (as under fe_unlock.h's screen).
        m4aSoundMain();
        m4aSoundVSync();
        NxPlatform_SetInputContext(NX_INPUT_SCREEN);
        if (!show())
        {
            FeAddGb_Close();
            break;
        }
        keys = NxPlatform_Keys(), pressed = keys & ~previous, held = keys & (DPAD_UP | DPAD_DOWN);
        repeat = held != 0 && held == (previous & (DPAD_UP | DPAD_DOWN)) ? repeat + 1 : 0;
        if (repeat > 24 && repeat % 4 == 0)
            pressed |= held;
        previous = keys;
        going = FeAddGb_Update(pressed);
    }
    NxPlatform_StayAwake(false);
    return !going;
}

/* ---- a game ---- */

/* The board's inputs as the Game Boy's keys: nx_gameboy.c sets the game's own
 * buttons to match. */
static unsigned TableKeys(u16 keys)
{
    static const u8 kKeys[NX_BOARD_INPUTS] = {DPAD_LEFT, A_BUTTON, DPAD_DOWN, B_BUTTON, SELECT_BUTTON};
    unsigned inputs = NxButtons_Inputs(keys, NxPlatform_TouchKeys(), true), out = 0;

    for (int i = 0; i < NX_BOARD_INPUTS; i++)
        if (inputs >> i & 1)
            out |= kKeys[i];
    return out;
}

static bool8 Play(bool8 (*show)(void))
{
    const bool classic = gNxClassic;
    u16 previous = 0xFFFF;
    bool8 open = TRUE;
    NxButtons buttons;

    m4aMPlayAllStop();
    gNxClassic = true; // (for the options: no camera, and the picture's size)
    FeGameBoy_Open(S.table, !S.fresh);
    while (open && FeGameBoy_Active())
    {
        bool8 table = FeGameBoy_OnTable();
        u16 keys, pressed;

        NxButtons_Follow();
        NxPlatform_SetTableButtons(table);
        NxPlatform_SetInputContext(FeGameBoy_Paused() ? NX_INPUT_PAUSED : NX_INPUT_BOARD);
        NxClassic_SetButtons(FeGameBoy_Asks());
        keys = NxPlatform_Keys(), pressed = keys & ~previous;
        if (previous == 0xFFFF)
            NxPlatform_MaskHeldKeys(), keys = 0; // (the press that began it)
        previous = keys;
        NxButtons_Now(&buttons, true);
        // (Tab, unless it is one of the table's.)
        if ((pressed & NX_KEY_Y) && NxPlatform_KeyboardLeads() && !FeGameBoy_Asks() && !(table && (buttons.used & NX_KEY_Y)))
            FeOptions_Open(true);
        FeGameBoy_Frame(table ? TableKeys(keys) : 0, keys & KEYS_MASK, pressed & KEYS_MASK);
        open = show();
    }
    FeGameBoy_Close();
    NxClassic_SetButtons(0);
    NxPlatform_SetTableButtons(false);
    NxPlatform_SetInputContext(NX_INPUT_SCREEN);
    gNxClassic = classic;
    if (!open)
        return FALSE;
    // To the title with its menu open, as a game of Ruby's ends. But a save that
    // is not in its files goes back to the page of its table, which says so.
    if (NxGameBoy_Unwritten())
        m4aSongNumStart(MUS_TABLE_SELECT);
    else
    {
        DisableVBlankInterrupts();
        gAutoDisplayTitlescreenMenu = TRUE;
        SetMainGameState(STATE_TITLE);
    }
    return TRUE;
}

// A table on this game's engine: the game goes on to it by itself, as
// src/field_select.c leaves for a table (its screen is all white by now).
static void Start(void)
{
    m4aMPlayAllStop();
    DisableVBlankInterrupts();
    gAutoDisplayTitlescreenMenu = TRUE;
    gMain.selectedField = gMain.tempField = FIELD_RUBY;
    gMain.isBonusField = FALSE;
    gMain.continueFromSave = !S.fresh;
    GbRed_Ask(GB_TABLE(S.table));
    NxGame_Starts(gMain.continueFromSave);
    SetMainGameState(STATE_GAME_MAIN);
}

bool8 NxGameBoyBridge_Run(bool8 (*show)(void), bool8 *closed)
{
    *closed = FALSE;
    if (S.back > 0)
        S.back--;
    if (S.go == 1 && S.engine) // (before its fade)
    {
        GbRedStart may = GbRed_MayStart(GB_TABLE(S.table), !S.asked, S.fresh, S.fresh && gMain_saveData.ballSpeed != 0);

        S.asked = may == GB_RED_HOLD;
        if (S.asked)
            return FALSE;
        if (may == GB_RED_BACK)
            S.go = S.drawer = 0;
    }
    if (S.go > 0 && ++S.go > GO_FRAMES + 1)
    {
        if (S.engine)
            Start();
        else
            *closed = !Play(show);
        S.go = S.drawer = 0, S.back = BACK_FRAMES;
    }
    else if (FeAddGb_IsOpen())
        *closed = !Add(show);
    else
        return FALSE;
    NxPlatform_MaskHeldKeys();
    return TRUE;
}
