/*
 * The game's view of the hardware on Switch (and the Linux test build):
 * compiled with the game's headers, it implements the BIOS calls and
 * interrupt lines the portable layer leaves to the platform, and turns
 * VBlankIntrWait into the frame boundary. Adapted from
 * 3ds_port/bridge/3ds_game_bridge.c; the 3D table's part is in
 * nx_board_bridge.c.
 */

#include <setjmp.h>
#include <stdlib.h>

#include "global.h"
#include "main.h"
#include "agb_sram.h"
#include "m4a.h"
#include "platform.h"
#include "constants/board/main_board.h"
#include "constants/board/center_screen_states.h"
#include "constants/board/ruby_states.h"
#include "constants/board/sapphire_states.h"
#include "constants/board/dusclops_states.h"
#include "constants/board/kecleon_states.h"
#include "constants/board/kyogre_states.h"
#include "constants/board/groudon_states.h"
#include "constants/board/rayquaza_states.h"
#include "constants/board/spheal_states.h"
#include "constants/board/bonus_board.h"
#include "constants/bg_music.h"
#include "constants/pinball_inputs.h"
#include "platform/dma.h"
#include "platform/framedraw.h"
#include "fe_addon.h"
#include "fe_intro.h"
#include "fe_menu.h"
#include "fe_collection.h"
#include "fe_ereader.h"
#include "fe_dex_gb.h"
#include "fe_update.h"
#include "fe_options.h"
#include "fe_board.h"
#include "fe_guide.h"
#include "fe_unlock.h"
#include "fe_quit.h"
#include "nx_classic.h"
#ifdef ONLINE
#include "online_run.h"
#endif
#include "nx_music.h"
#include "nx_gb_music.h"
#include "nx_buttons.h"
#include "nx_platform.h"
#include "nx_profile.h"
#include "nx_rom.h"
#include "nx_settings.h"
#include "nx_table.h"
#include "nx_shop_bridge.h"

unsigned char SRAM_[NX_SRAM_SIZE] __attribute__((aligned(4)));

_Static_assert(FRAME_STRIDE == NX_FRAME_STRIDE, "renderer and video disagree on the frame layout");
_Static_assert(sizeof(void *) == 8, "the Switch port is LP64");

static jmp_buf sExit;
static jmp_buf sReset;
static u16 sFrame[FRAME_STRIDE * DISPLAY_HEIGHT];

#ifdef ROM_IMPORT
/* bridge/nx_rom_record.c: the recordings an import is finished with. */
bool8 NxRomRecord_Run(void (*play)(void));
bool8 NxRomRecord_Frame(void); // false: it has what it wanted
#endif
static bool8 sRecording;

static bool8 IntrEnabled(u16 flag)
{
    return (REG_IME & 1) && (REG_IE & flag);
}

void Platform_RaiseVCountIntr(void)
{
    if (IntrEnabled(INTR_FLAG_VCOUNT) && (REG_DISPSTAT & DISPSTAT_VCOUNT_INTR))
        gIntrTable[4]();
}

void Platform_RaiseHBlankIntr(void)
{
    if (IntrEnabled(INTR_FLAG_HBLANK) && (REG_DISPSTAT & DISPSTAT_HBLANK_INTR))
        gIntrTable[3]();
}

static void ResetHardware(void)
{
    memset(REG_BASE, 0, 0x400);
    memset(PLTT, 0, PLTT_SIZE);
    memset(VRAM_, 0, VRAM_SIZE);
    memset(OAM, 0, OAM_SIZE);
    REG_KEYINPUT = KEYS_MASK;
    INTR_CHECK = 0;
    INTR_VECTOR = NULL;
}

void NxBoard_Update(void);
bool8 NxBoard_Active(void);
void NxIntroRef_Frame(void);
void NxProfileBridge_Frame(void);

// The keys the game sees. The keyboard's Tab opens the port's options anywhere.
// On a board, unless the player set them to something else (nx_buttons.h):
// ZL and ZR are the flippers (as the GBA's Left and A in type A, which still flip),
// a controller's sticks pressed in, or the keyboard's L and R, zoom the 3D
// table's camera and the D-pad's up/down tilt it, both
// smoothly for as long as they are held; B nudges the table up (the GBA's
// L+R) and the right stick left or right (the GBA's L and R); the right
// stick up or down moves the view up or down the table, where it stays.
// Everything else, and every other screen, keeps the GBA's buttons.
static float sDebugLook; // the "lookup" and "lookdown" debug actions: the stick held

// The title menu's options screen is the frontend's (fe_options.h): src/
// options.c runs on underneath without the keys, and sees B once the screen
// closes, to leave as it does.
#define CHOICE_WAIT_MOST 180 // frames; the cards take 66

/* A card chosen by touch (fe_board.c): the cursor walks there, a press each
 * time the game takes one (its slide between items done). */
static u16 ShopKeys(u16 keys)
{
    static bool8 sStep;
    struct PinballGame *g = gCurrentPinballGame;
    bool8 evolution = IsEvolutionChoice(g);
    int goal = FeBoard_CursorGoal(), cursor, count, d;
    static u16 sEarly; // pressed before the cards could be seen: not until let go
    static u32 sLast, sOpen; // the last frame here, and how many in a row

    sOpen = NxPlatform_FrameCount() == sLast + 1 ? sOpen + 1 : 0;
    sLast = NxPlatform_FrameCount();
    // (Whatever the cards do, after a while the keys are the player's: the game waits for them.)
    if (!FeBoard_ChoiceSeen() && sOpen < CHOICE_WAIT_MOST)
        sEarly = keys & (A_BUTTON | B_BUTTON | DPAD_ANY);
    sEarly &= keys;
    keys &= ~sEarly;
    if (goal < 0)
        return keys;
    cursor = evolution ? g->evolvingPartyIndex : g->shopItemCursor;
    count = evolution ? g->evolvablePartySize : 8;
    if (count <= 1 || cursor == goal || IsShopDone(g))
        return keys;
    if (g->shopAnimSlideTimer > 0 || gMain.shopPanelSlideOffset <= 19)
    {
        sStep = FALSE;
        return keys;
    }
    // Pressed every other frame: each a new press.
    sStep = !sStep;
    if (!sStep)
        return keys;
    d = ((goal - cursor) % count + count) % count;
    return keys | (d <= count / 2 ? DPAD_RIGHT : DPAD_LEFT);
}

static u16 OptionsScreenKeys(u16 keys, u16 pressed)
{
    static int sLeaving; // frames B is still held for the game
    static bool8 sOpen;  // the frontend's screen was opened for this one

    NxPlatform_SetInputContext(NX_INPUT_SCREEN);
    if (NxFrontend_OptionsSubState() != 1) // Options_HandleInput
    {
        sLeaving = 0;
        sOpen = FALSE;
        return 0;
    }
    if (sLeaving > 0)
    {
        sLeaving--;
        return B_BUTTON;
    }
    if (!sOpen)
        FeOptions_Open(false);
    sOpen = TRUE;
    if (FeOptions_Overlay())
        return 0;
    // (A finger on Back has closed it already: false too.)
    if (!FeOptions_Update(pressed, keys))
    {
        sOpen = FALSE;
        sLeaving = 2;
        return B_BUTTON;
    }
    return 0;
}

// The keys of one of the board's inputs in the button setup chosen (the
// GBA's or the player's own: src/options.c).
static u16 InputKeys(int input)
{
    return (gMain.buttonConfigs[input][0] | gMain.buttonConfigs[input][1]) & KEYS_MASK;
}

// The frontend's pause screen (fe_board.c) chooses; the game's own pause
// does it: B continues, its "save" (A on the first line) saves and leaves,
// and its reset keys held leave without saving.
static u16 PauseKeys(u16 keys, int *quitFrames)
{
    switch (FeBoard_PauseAction())
    {
    case FE_PAUSE_CONTINUE:
        // (The press that chose it is not the table's: B nudges there, and A
        // would answer a question the pause was over.)
        NxPlatform_MaskKeys(A_BUTTON | B_BUTTON);
        return B_BUTTON;
    case FE_PAUSE_SAVE_QUIT:
        gCurrentPinballGame->pauseMenuCursorIndex = 0;
        return A_BUTTON;
    case FE_PAUSE_QUIT:
        *quitFrames = 10;
        return RESTART_GAME_BUTTONS;
    default:
        return keys & START_BUTTON; // START still resumes
    }
}

#include "nx_classic_keys.h"
#include "nx_cheats_bridge.h"
#include "nx_gb_red.h"
#include "nx_gb_walls.h"

#include "nx_gameboy_bridge.h"
#include "nx_ereader_bridge.h"

// The saved game's mode, in a byte of the save the game does not use (its
// saves hold 0xFF there: new).
#define SAVED_CLASSIC SRAM_[0x7FFF]

void Platform_GameSaved(void)
{
    if (gGbTable) // (saved apart: this byte is still Ruby's or Sapphire's game's)
        GbRed_GameSaved();
    else
        SAVED_CLASSIC = gNxClassic;
}

// A game starts in the mode chosen, or goes on in the one it was saved in.
static bool8 sSavedGame; // the game on the board was taken up again from a save
static unsigned sGameNumber; // one more for each game started (the guide's FeGuideGame.game)

static bool8 sContinue; // the game forgets it as it loads the board

// A game started after this frame's ChooseMode (the Game Boy page's own).
void NxGame_Starts(bool8 continued)
{
    sContinue = continued;
}

static void ChooseMode(void)
{
    static u16 sState;

    if (gMain.mainState != STATE_GAME_MAIN)
        sContinue = gMain.continueFromSave;
    else if (sState != STATE_GAME_MAIN)
    {
        sSavedGame = sContinue || gMain.continueFromSave;
        sGameNumber++;
        NxCheats_NewGame(sSavedGame);
        FeBoard_NewGame();
        gNxClassic = sSavedGame ? SAVED_CLASSIC == 1 : gNxSettings.classic;
        if (gGbTable && getenv("PINBALL_GB_CLASSIC") == NULL) // (its own classic mode is the emulator's; a test may ask for a plain picture of it)
            gNxClassic = FALSE;
    }
    if (gMain.mainState == STATE_GAME_IDLE) // the title's demonstration
        gNxClassic = FALSE;
    if (gMain.mainState == STATE_GAME_IDLE && sState != STATE_GAME_IDLE)
        FeBoard_NewGame(); // (it plays on a board too)
    // The mode chosen is kept even if the game is then closed at once.
    if (sState == STATE_FIELD_SELECT && gMain.mainState != STATE_FIELD_SELECT && !sRecording)
        NxSettings_Save();
    sState = gMain.mainState;
}

// The title's demonstration: the original leaves it with any key but L and R,
// held as its frame reads them; here any key pressed does (the flippers' and
// the port's own too), even while the board still fades in.
static u16 DemoKeys(u16 keys, u16 pressed)
{
    static u32 sLast;
    static bool8 sLeave;
    u32 frame = NxPlatform_FrameCount();

    if (frame > sLast + 1) // another demonstration
        sLeave = FALSE;
    sLast = frame;
    if (pressed & ~(NX_KEY_STICK_LEFT | NX_KEY_STICK_RIGHT))
        sLeave = TRUE;
    return (keys & KEYS_MASK) | (sLeave ? START_BUTTON : 0);
}

// The controllers' buttons are the table's, by their place, while the ball is
// played; the menus' (A accepts, B goes back, as the controller has them)
// everywhere else, and for what a board asks or shows: its pause, its
// questions, the shop, the bonuses' count.
static bool8 TableButtons(void)
{
    const struct PinballGame *g = gCurrentPinballGame;

    if (FeOptions_Capturing()) // (one to set)
        return TRUE;
    return gMain.mainState == STATE_GAME_MAIN && g != NULL
           && !(gMain.modeChangeFlags & (MODE_CHANGE_PAUSE | MODE_CHANGE_END_OF_BALL | MODE_CHANGE_END_OF_GAME))
           && g->portraitDisplayState != PORTRAIT_DISPLAY_MODE_SHOP && !OnQuestion(g) && !OnSphealResults(g)
           && !FeUpdate_IsOpen() && !FeUnlock_Active() && !FeCollection_IsOpen() && !FeEreader_IsOpen() && !FeAddon_IsOpen();
}

static u16 GameKeys(void)
{
    static u16 sPrevious;
    static int sQuitFrames;
    u16 keys, pressed;
    bool8 table;
    NxButtons buttons;
    float look = sRecording ? 0 : NxPlatform_RightStickY(); // (an import's pictures: not the player's)
    int sticks = sRecording ? 0 : NxPlatform_SticksIn();

    NxButtons_Follow();
    table = TableButtons();
    NxPlatform_SetTableButtons(table && !sRecording); // (an import's pictures: the player is on its screen)
    keys = NxPlatform_Keys(), pressed = keys & ~sPrevious;
    sPrevious = keys;
    // From a board to the title's menu: keys still held (the quit's A+B+START+
    // SELECT among them, which the menu takes as a restart) are kept from it.
    static u16 sState;
    if (gMain.mainState == STATE_TITLE && sState == STATE_GAME_MAIN)
        NxFrontend_HoldBack(keys & KEYS_MASK);
    sState = gMain.mainState;
    if (sQuitFrames > 0 && gMain.mainState == STATE_GAME_MAIN)
    {
        sQuitFrames--;
        return RESTART_GAME_BUTTONS;
    }
    sQuitFrames = 0;
    keys = NxFrontend_MenuBack(keys, &pressed);
    keys = NxFrontend_DexKeys(keys, pressed);
    // The updates' screen, over the title menu or the options.
    if (FeUpdate_IsOpen())
    {
        NxPlatform_SetInputContext(NX_INPUT_SCREEN);
        if (!FeUpdate_Update(pressed, keys))
            NxFrontend_HoldBack(keys & KEYS_MASK);
        return 0;
    }
    if (NxFrontend_OptionsScreen())
        return OptionsScreenKeys(keys, pressed);
    // What the game won, over its end: the game waits without the keys
    // (ShowUnlocks keeps those still held from it as it closes).
    if (FeUnlock_Active())
    {
        NxPlatform_SetInputContext(NX_INPUT_SCREEN);
        FeUnlock_Update(pressed, keys);
        return 0;
    }
    // The collection over the title menu: the game waits without the keys,
    // and gets none still held as it closes.
    if (FeCollection_IsOpen())
    {
        NxPlatform_SetInputContext(NX_INPUT_SCREEN);
        if (!FeCollection_Update(pressed, keys))
            NxFrontend_HoldBack(keys & KEYS_MASK);
        return 0;
    }
    if (FeEreader_IsOpen()) // (the same)
    {
        NxPlatform_SetInputContext(NX_INPUT_SCREEN);
        if (!FeEreader_Update(pressed, keys))
            NxFrontend_HoldBack(keys & KEYS_MASK);
        return 0;
    }
    if (!sRecording && FeAddon_Keys(&keys, &pressed)) // (fe_addon.h: nothing in a build without one)
    {
        NxPlatform_SetInputContext(NX_INPUT_SCREEN);
        return 0;
    }
    if (gMain.mainState == STATE_TITLE)
    {
        u16 game;

        if (!sRecording && NxFrontend_TitleMenuOpen() && FeUpdate_Offer())
            return 0;
        game = NxFrontend_TitleKeys(keys & KEYS_MASK, pressed & KEYS_MASK);
        keys = (keys & ~KEYS_MASK) | game;
        if (FeCollection_IsOpen())
            return 0;
    }
    if (gMain.mainState == STATE_GAME_IDLE && !FeOptions_IsOpen())
    {
        NxPlatform_SetInputContext(NX_INPUT_SCREEN);
        return DemoKeys(keys, pressed);
    }
    if (!sRecording)
        NxGameBoyBridge_Keys(&keys, pressed);
    NxButtons_Now(&buttons, gNxClassic);
    // The keyboard's Tab. (Never a controller's button, which is that key too:
    // it has the pause's line and the title menu's.)
    if ((pressed & NX_KEY_Y) && NxPlatform_KeyboardLeads() && !(table && (buttons.used & NX_KEY_Y)))
        FeOptions_Open(true);
    // The touch controls follow this (nx_touch.c): flippers on a board, a pad
    // on paused boards and the game's own screens.
    NxPlatform_SetInputContext(gMain.mainState != STATE_GAME_MAIN       ? NX_INPUT_SCREEN
                               : (gMain.modeChangeFlags & MODE_CHANGE_PAUSE) ? NX_INPUT_PAUSED
                                                                            : NX_INPUT_BOARD);
    NxClassic_SetButtons(ClassicButtons());
    if (gMain.mainState == STATE_GAME_MAIN && (gMain.modeChangeFlags & MODE_CHANGE_PAUSE) && FeBoard_PauseShown())
        return PauseKeys(keys, &sQuitFrames);
    if (gMain.mainState != STATE_GAME_MAIN || (gMain.modeChangeFlags & MODE_CHANGE_PAUSE))
    {
        return (keys | (keys & NX_KEY_ZL ? L_BUTTON : 0) | (keys & NX_KEY_ZR ? R_BUTTON : 0)) & KEYS_MASK;
    }
    if (gNxClassic)
        return ClassicKeys(keys, NxClassic_Buttons());
    // The zone change's question: A travels, B stays (the game's keys), START
    // pauses as anywhere else.
    if (gCurrentPinballGame != NULL && gCurrentPinballGame->boardState == MAIN_BOARD_STATE_TRAVEL_MODE
        && gCurrentPinballGame->boardSubState == TRAVEL_SUBSTATE_CONFIRMATION_AND_TRAVEL_CUTSCENE
        && gCurrentPinballGame->modeAnimTimer >= 145)
        return keys & (A_BUTTON | B_BUTTON | START_BUTTON);
    // The next bonus stage's question, the same (B would nudge otherwise).
    if (gCurrentPinballGame != NULL && gCurrentPinballGame->boardState == MAIN_BOARD_STATE_BOSS_HOLE_ACTIVE
        && gCurrentPinballGame->boardSubState == BOSS_HOLE_SUBSTATE_AWAIT_CONFIRMATION
        && gCurrentPinballGame->modeAnimTimer >= 145)
        return keys & (A_BUTTON | B_BUTTON | START_BUTTON);
    // The shop (and the evolution choice) take the D-pad and B, as on the GBA.
    if (gCurrentPinballGame != NULL && gCurrentPinballGame->portraitDisplayState == PORTRAIT_DISPLAY_MODE_SHOP)
        return ShopKeys(keys) & KEYS_MASK & ~(L_BUTTON | R_BUTTON);
    // Faster the further the stick is pushed: the whole range in about a second.
    NxTable_AdjustLook((look != 0 ? look : sDebugLook) * (1.0f / 45));
    if (keys & buttons.tilt & DPAD_UP)
        NxTable_AdjustPitch(-0.5f);
    if (keys & buttons.tilt & DPAD_DOWN)
        NxTable_AdjustPitch(0.5f);
    if ((keys & buttons.zoom & R_BUTTON) || sticks > 0)
        NxTable_AdjustZoom(1.008f);
    if ((keys & buttons.zoom & L_BUTTON) || sticks < 0)
        NxTable_AdjustZoom(1 / 1.008f);
    // (A goes on from what a board shows, whatever the setup.)
    return NxButtons_Board(keys, NxPlatform_TouchKeys(), false) | (table ? 0 : keys & A_BUTTON);
}

/* The collection's items a game won (fe_unlock.h), shown as it leaves its
 * board for the screens after it (the end of the game, or closing it), before
 * the game takes another step. sUnlockDemo: a debug action's, at once. */
static bool8 sUnlockDemo;

static bool8 ShowUnlocks(void)
{
    static u16 sState = 0xFFFF;
    int kinds[NX_COLL_BG_COUNT + NX_HAND_COUNT], items[NX_COLL_BG_COUNT + NX_HAND_COUNT], count = 0;
    bool8 left = sState == STATE_GAME_MAIN && gMain.mainState != STATE_GAME_MAIN;

    sState = gMain.mainState;
    if (sUnlockDemo)
    {
        static const int kKinds[] = {NX_COLL_BACKGROUND, NX_COLL_BACKGROUND, NX_COLL_HAND};
        static const int kItems[] = {NX_COLL_BG_NEON, NX_COLL_BG_TRENCH, NX_HAND_GEN4};

        sUnlockDemo = FALSE;
        FeUnlock_Start(kKinds, kItems, 3);
    }
    else if (left)
    {
        while (count < (int)(sizeof(items) / sizeof(items[0])) && NxProfile_TakeUnlock(&kinds[count], &items[count]))
            count++;
        FeUnlock_Start(kinds, items, count);
    }
    if (!FeUnlock_Active())
        return FALSE;
    while (FeUnlock_Active())
    {
        // The game waits, but its sound goes on, for the screen's own (as
        // the frontend's intro plays the game's: nx_frontend_bridge.c).
        m4aSoundMain();
        m4aSoundVSync();
        if (!NxPlatform_EndFrame(sFrame))
            longjmp(sExit, 1);
        GameKeys();
    }
    NxProfile_Flush(true); // (what was shown is not shown again)
    NxPlatform_MaskHeldKeys(); // (the press that closed it is not the next screen's)
    return TRUE;
}

/* "Close the game?" (fe_quit.h): the title waits with its music, as above,
 * and no key of it is the title's. */
static bool8 AskToClose(void)
{
    u16 previous = 0xFFFF;

    if (!FeQuit_IsOpen())
        return FALSE;
    NxPlatform_SetTableButtons(false);
    NxPlatform_SetInputContext(NX_INPUT_SCREEN);
    while (FeQuit_IsOpen())
    {
        u16 keys;

        m4aSoundMain();
        m4aSoundVSync();
        if (!NxPlatform_EndFrame(sFrame))
            longjmp(sExit, 1);
        keys = NxPlatform_Keys();
        if (FeQuit_Update(keys & ~previous))
            longjmp(sExit, 1);
        previous = keys;
    }
    NxPlatform_MaskHeldKeys();
    return TRUE;
}

static bool8 ShowGameBoy(void)
{
    return NxPlatform_EndFrame(sFrame);
}

/* PINBALL_SONGS="FRAME:SONG,...": songs or sound effects started at those
 * frames (testing one sound alone, e.g. with wav=1). */
static void PlayTestSongs(void)
{
    static const char *next;
    static bool parsed;

    if (!parsed)
    {
        parsed = true;
        next = getenv("PINBALL_SONGS");
    }
    while (next != NULL && *next != 0)
    {
        char *end;
        unsigned long frame = strtoul(next, &end, 0), song;

        if (*end != ':' || frame > NxPlatform_FrameCount())
            return;
        song = strtoul(end + 1, &end, 0);
        if (frame == NxPlatform_FrameCount())
            m4aSongNumStart((u16)song);
        next = *end == ',' ? end + 1 : NULL;
    }
}

/* PINBALL_DEBUG="FRAME:ACTION,...": board situations forced at those frames,
 * to look at them without playing there (Ruby or Sapphire board):
 *   shop catch egg center  the ball into that hole, as if it had rolled in
 *   catchmode hatchmode    the catch or egg hatching mode started
 *   banner1 .. banner7     a mode's banner alone (BANNER_MODE_*)
 *   travel                 the travel mode's banner (it starts the mode)
 *   travelmode             the travel mode started, without its banner
 *   travelleft travelright a travel lane taken (then "center": the
 *                          confirmation, A: the painter, the new area)
 *   evomode                the evolution mode (Wurmple's) started
 *   bonushole              the centre hole open to the slot (its swirl)
 *   bosshole               the centre hole open to the next bonus board
 *   sync                   chance and clock set, as gba_ref does on the ROM (any screen)
 *   kecleon dusclops kyogre groudon rayquaza spheal  enter the corresponding bonus board
 *   nextkecleon ... nextspheal  that board the next bonus (bosshole, center: entered as in play)
 *   KEY=N                  a setting, or a test switch of the table's (NxTable_Option),
 *                          for this run (any screen but the options over a
 *                          board, which hold the game: it would be missed)
 * and on a bonus board:
 *   timeup                 its time runs out
 *   bonuswin bosscatch     won (a legendary beaten, or caught); Spheal: its results
 *   ballsaved              the ball drains with its saver on
 *   bossbeaten bosstaken   the last hit on a legendary: it leaves, or is caught
 *                          (Dusclops too; Kecleon, knocked over before by kecleonhit)
 *   dusclopsnow            Dusclops: the Duskull go and it appears
 *   kecleonscope           Kecleon: the Scope taken, its ten seconds of vision begin
 *   sphealnets             Spheal: three Spheal and five balls in the net
 *   hudmax hud10           the HUD row at its widest (score, coins, balls, the charge
 *                          full), or a ten-digit score
 *   saver, saverend,       the ball saver lit for a minute, in its last
 *   nosaver                seconds, or out
 *   drain drainleft        the ball dropped into the drain, or by one side of it
 *   drainright
 *   catchzigzagoon,
 *   catchnuzleaf,
 *   catchpikachu,
 *   catchtorchic,
 *   catchtreecko,
 *   catchpoochyena,
 *   catchsilcoon,
 *   catchcascoon,
 *   catchwailmer,
 *   jirachi                Jirachi's catch mode; again: it comes out (then catchhit, caught)
 *   mewdue                 a Game Boy table's catch mode where Mew may come (1 in 16)
 *   gbleft gbright         a Game Boy table: a blow on that side's Diglett (or Poliwag, Psyduck)
 *   gbevo gbget gbnone     its three evolution arrows, its three catch ones, or none of the six
 *   gbcaughtN              its species N caught
 *   gbupgrade gblife       the three lanes lit: a better ball; an extra ball
 *   gbentriesN gbslot      N entries of this ball counted; the slot won, as with its four lights
 *   gbprizeN               the slot, while it turns: that prize (prize_definitions.h)
 *   gbwild                 how many times each comes in 1,600 catches (the log)
 *   gblog                  its state (the log)
 *   catchidN               set the preview encounter (species ID N) before revealing the tiles
 *   lift                   Sapphire: raise a new egg in the hatch machine
 *   hatchidN               the egg breaks and species N (an egg one) comes out
 *   egghit                 the ball on the hatchling (twice: caught)
 *   ballhold               the ball held still above the drain
 *   catchhit               hit the revealed target through its collision bitmap
 *   reveal                 the catch mode's picture whole (the Pokémon appears)
 *   idlevariant            the 1 in 25 games where the catch target's two idle
 *                          frames alternate (the game draws it once, at the start)
 *   caught                 the Pokémon caught (after reveal, once it stands there)
 *   pichuwalk pichuexit    walk Pichu to or from the right outlane
 *   pikaright pikapair pikacharge   switch, double or charge the savers
 *   kickleft kickright            fire the charged outlane saver
 *   checkkick                     log the active saver and discharge frame
 *   minun plusle wallready   Sapphire: hit a target or reset the gate
 *   prizeN                 the slot, while it turns, stops at that prize (prize_definitions.h)
 *   slotlog                its state (the log)
 *   evoready evoover       unlock an evolution or lose it (the shop's sign turns)
 *   shroomish seedot       Sapphire: hit the three bumpers or drop one Seedot
 *   seedotleave wailmer    Sapphire: expire a Seedot or swallow the ball without a mode banner
 *   zigready zigstop       Sapphire: prime Zigzagoon and signal the roulette stop
 *   spinner                       spin the charge paddle and let it coast
 *   chargeup               the same, hit as hard as fills a third of the charge
 *   leaf punch jab         Ruby: Chikorita attack and Makuhita punches
 *   gulpin                 Ruby: add one Gulpin to the travel stack
 *   lotad                  Ruby: show the Lotad bumpers
 *   aerodactyl totodile    Ruby: enter the empty egg cave
 *   whiscash               Ruby: bring Whiscash up on the next pond change
 *   pelwatch pelopen pelcatch  Sapphire: watch the ramp, open the beak, take the ball to Spheal
 *   fishhit fishcatch      Ruby: hit Whiscash or enter its mouth
 *   pondhit                Ruby: trigger the first pond bumper animation
 *   midguard highguard cave hatch  Ruby: move Cyndaquil towards the egg cave
 *   prizelife prizeoff     show the extra life or collect the ramp prize
 *   pokeball greatball ultraball masterball   compare shells in the open lane
 *   bumperhit            Ruby: hit the left side bumper and retract both
 *   leafhit pondswitch bonushit   Ruby: operate the three target switches
 *   balltop                the ball dropped at the board's top
 *   ballX.Y.VX.VY          the ball at that place of the board (pixels), at that speed
 *                          (256 to a pixel, may be negative): ball119.250.0.300;
 *                          a fifth number, its layer: 2, on the ramps
 *   nuzleaf nuzleafedge    Ruby: Nuzleaf hit on the ramp, or at its edge
 *   lookup lookdown        the right stick held up or down; lookoff releases it
 *   coins                  99 coins
 *   evoitemK.P             (after evomode) the item K (0 to 9) appears at the board's
 *                          place P (0 to 7)
 *   evowell                (after evomode) its items skipped: the centre hole opens
 *   evoidN                 as evomode, with species N
 *   evolve                 (after evomode) the evolution itself, its items skipped
 *   party                  five Pokémon that can evolve and the evolution
 *                          arrows lit (then "shop": the evolution choice) */
static int DebugSpecies(const char *digits, size_t length)
{
    int species = 0;
    for (size_t i = 0; i < length; i++)
    {
        if (digits[i] < '0' || digits[i] > '9')
            return -1;
        species = species * 10 + digits[i] - '0';
    }
    return species < NUM_SPECIES ? species : -1;
}

static int DebugCatchSpecies(const char *name, size_t length)
{
    static const struct { const char *action; u16 species; } encounters[] = {
        {"catchzigzagoon", SPECIES_ZIGZAGOON},
        {"catchnuzleaf", SPECIES_NUZLEAF},
        {"catchpikachu", SPECIES_PIKACHU},
        {"catchtorchic", SPECIES_TORCHIC},
        {"catchtreecko", SPECIES_TREECKO},
        {"catchwailmer", SPECIES_WAILMER},
        {"catchpoochyena", SPECIES_POOCHYENA},
        {"catchsilcoon", SPECIES_SILCOON},
        {"catchcascoon", SPECIES_CASCOON},
    };
    unsigned i;

    for (i = 0; i < sizeof(encounters) / sizeof(encounters[0]); i++)
        if (length == strlen(encounters[i].action) && memcmp(name, encounters[i].action, length) == 0)
            return encounters[i].species;
    if (length > 7 && length < 11 && memcmp(name, "catchid", 7) == 0)
        return DebugSpecies(name + 7, length - 7);
    return -1;
}

static void RunDebugAction(const char *name, size_t length)
{
    struct PinballGame *game = gCurrentPinballGame;
    int catchSpecies = DebugCatchSpecies(name, length);
    int hatchling = length > 7 && length < 11 && memcmp(name, "hatchid", 7) == 0 ? DebugSpecies(name + 7, length - 7) : -1;

#ifdef ONLINE
    OnlineRun_Debugged();
#endif
#define IS(s) (length == sizeof(s) - 1 && memcmp(name, s, length) == 0)
    const char *equals = memchr(name, '=', length);

    if (equals != NULL && equals - name < 32)
    {
        char key[32];
        int value = atoi(equals + 1);

        memcpy(key, name, equals - name);
        key[equals - name] = 0;
        if (!NxSettings_Override(key, value))
            NxTable_Option(key, value);
        NxLog_Write(NX_LOG_INFO, "debug: %s=%d", key, value);
        return;
    }
    if (IS("dexdemo")) // the saved Pokédex filled with every state (any screen; seen when it opens)
    {
        for (int i = 0; i < NUM_SPECIES; i++)
            gMain_saveData.pokedexFlags[i] = i < 12 ? SPECIES_DEX_CAUGHT : (i * 7) % 5 == 0 ? SPECIES_DEX_UNSEEN
                                             : (i * 7) % 5 == 1                          ? SPECIES_DEX_SEEN
                                             : (i * 7) % 5 == 2                          ? SPECIES_DEX_SHARED
                                                                                         : SPECIES_DEX_CAUGHT;
        return;
    }
    if (IS("sync")) // the chance and the clock as 3ds_port/tests/scripts/sync_ruby.txt sets them on the ROM (gba_ref)
    {
        gMain.rngValue = 0x2468ACE1;
        gMain.systemFrameCount = 1590;
        return;
    }
    if (IS("unlockdemo")) // the unlock animation with three items (any screen)
    {
        sUnlockDemo = TRUE;
        return;
    }
    if (IS("dexall")) // every one caught
    {
        for (int i = 0; i < NUM_SPECIES; i++)
            gMain_saveData.pokedexFlags[i] = SPECIES_DEX_CAUGHT;
        return;
    }
    if (gMain.mainState != STATE_GAME_MAIN || game == NULL
        || (gMain.selectedField >= MAIN_FIELD_COUNT && !IS("timeup") && !IS("lowtime") && !IS("bonuswin") && !IS("bosscatch")
            && !IS("sphealnets") && !IS("dusclopsnow") && !IS("kecleonhit") && !IS("kecleonscope") && !IS("bossbeaten") && !IS("bosstaken")
            && !IS("gbstrike") && !IS("gbnearly") && !IS("gblog") && !(ON_GB_BONUS && strncmp(name, "ball", 4) == 0)))
        return;
    NxLog_Write(NX_LOG_INFO, "debug action %.*s", (int)length, name);
    if ((IS("aerodactyl") || IS("totodile")) && gMain.selectedField == FIELD_RUBY)
    {
        game->rubyEggDeliveryState = 1;
        game->activeFxType = FX_NONE;
        game->eggAnimationPhase = EGG_ANIM_PHASE_OFF_BOARD;
        game->cyndaquilPosition = CYNDAQUIL_POSITION_LOW_GUARD;
        game->scoreHi = IS("totodile") ? 1 : 0;
        if (IS("totodile"))
            game->rubyPondState = RUBY_POND_STATE_LOTAD;
        game->ballCatchState = TRAP_EGG_HOLE;
        DispatchRubyCatchModeInit();
    }
    else if (IS("shop") || IS("catch") || IS("egg") || IS("center"))
    {
        game->ballCatchState = IS("shop") ? TRAP_EVO_SHOP_HOLE
                               : IS("catch") ? TRAP_CATCH_HOLE
                               : IS("egg")   ? TRAP_EGG_HOLE
                                             : TRAP_CENTER_HOLE;
        if (IS("catch"))
            game->catchArrowProgress = 2;
        // Ruby's shop is at the end of a ramp: from the playfield's layer the
        // ball would come out of it behind the ramp's wall, off the table.
        if (IS("shop") && gMain.selectedField == FIELD_RUBY)
            game->boardLayerDepth = 2;
        if (gMain.selectedField == FIELD_RUBY)
            DispatchRubyCatchModeInit();
        else
            DispatchSapphireCatchModeInit();
    }
    else if (IS("nextkecleon") || IS("nextdusclops") || IS("nextkyogre") || IS("nextgroudon") || IS("nextrayquaza")
             || IS("nextspheal"))
        game->nextBonusField = IS("nextspheal") ? FIELD_SPHEAL : IS("nextrayquaza") ? FIELD_RAYQUAZA
                               : IS("nextgroudon") ? FIELD_GROUDON : IS("nextkyogre") ? FIELD_KYOGRE
                               : IS("nextdusclops") ? FIELD_DUSCLOPS : FIELD_KECLEON;
    else if (IS("kecleon") || IS("dusclops") || IS("kyogre") || IS("groudon") || IS("rayquaza") || IS("spheal"))
    {
        game->nextBonusField = IS("spheal") ? FIELD_SPHEAL : IS("rayquaza") ? FIELD_RAYQUAZA
                               : IS("groudon") ? FIELD_GROUDON : IS("kyogre") ? FIELD_KYOGRE
                               : IS("dusclops") ? FIELD_DUSCLOPS : FIELD_KECLEON;
        TransitionToBonusField();
    }
    else if (IS("catchmode"))
        RequestBoardStateTransition(MAIN_BOARD_STATE_CATCH_EM_MODE);
    else if (IS("mewdue") && gGbTable) // a Game Boy table's catch mode, with all that Mew asks for but the luck
    {
        gGbState.mewtwoWins = 2;
        game->area = GbSpecies_RouletteArea(7);
        game->catchArrowProgress = 3; // (what the mode takes its arrows from)
        RequestBoardStateTransition(MAIN_BOARD_STATE_CATCH_EM_MODE);
    }
    else if (IS("jirachi")) // Jirachi's catch mode; again: it comes out, without the banner
    {
        if (game->boardState != MAIN_BOARD_STATE_JIRACHI_CATCH_MODE)
            RequestBoardStateTransition(MAIN_BOARD_STATE_JIRACHI_CATCH_MODE);
        else
            game->boardSubState = JIRACHI_CATCH_SUBSTATE_SETUP_CATCH_HIT_COUNT;
    }
    else if (IS("bonushole")) // the centre hole open to the slot (its swirl)
        RequestBoardStateTransition(MAIN_BOARD_STATE_BONUS_HOLE_ACTIVE);
    else if (IS("bosshole")) // the centre hole open to the next bonus board (Ruby: Kecleon first)
        RequestBoardStateTransition(MAIN_BOARD_STATE_BOSS_HOLE_ACTIVE);
    else if (IS("lift") && gMain.selectedField == FIELD_SAPPHIRE)
    {
        game->sapphireHatchMachineState = HATCH_MACHINE_STATE_EMPTY;
        game->sapphireReadyForNewEgg = TRUE;
        game->hatchMachineProgressTickSignaled = TRUE;
    }
    else if (IS("hatchmode"))
        RequestBoardStateTransition(MAIN_BOARD_STATE_EGG_HATCH_MODE);
    else if (hatchling >= 0) // the egg breaks and that one comes out
    {
        game->currentSpecies = hatchling;
        LoadMonFieldSpriteGraphics();
        if (game->boardState != MAIN_BOARD_STATE_DEFAULT) // before the first area is chosen too
            RequestBoardStateTransition(MAIN_BOARD_STATE_DEFAULT);
        if (gMain.selectedField == FIELD_SAPPHIRE)
        {
            game->sapphireHatchMachineState = HATCH_MACHINE_STATE_MON_HATCHED;
            game->sapphireHatchMachineFrameIx = 0;
        }
        game->eggAnimationPhase = EGG_ANIM_PHASE_HATCH_SHAKES;
        game->eggAnimFrameIndex = 20;
        game->eggFrameTimer = 0;
    }
    else if (IS("ballhold")) // still, above the drain, whatever else goes on
    {
        game->ball->velocity.x = game->ball->velocity.y = 0;
        game->ball->spinSpeed = 0;
        game->ballPhysicsState = BALL_PHYSICS_MANUAL;
        game->ball->positionQ0.x = 120;
        game->ball->positionQ0.y = 350;
        game->ball->positionQ1.x = 240;
        game->ball->positionQ1.y = 700;
        game->ball->positionQ8.x = 120 << 8;
        game->ball->positionQ8.y = 350 << 8;
    }
    else if (IS("egghit") && game->boardState == MAIN_BOARD_STATE_EGG_HATCH_MODE
             && game->boardSubState == EGG_HATCH_SUBSTATE_WANDERING) // the ball where it walks
    {
        game->ball->positionQ0.x = game->walkMonXPos / 10 + 12;
        game->ball->positionQ0.y = game->walkMonYPos / 10 + 14;
        game->ball->positionQ1.x = game->ball->positionQ0.x * 2;
        game->ball->positionQ1.y = game->ball->positionQ0.y * 2;
        game->ball->positionQ8.x = game->ball->positionQ0.x << 8;
        game->ball->positionQ8.y = game->ball->positionQ0.y << 8;
        game->creatureHitCooldown = 0;
    }
    else if (length == 7 && memcmp(name, "banner", 6) == 0 && name[6] >= '1' && name[6] <= '7')
    {
        // A mode's banner (BANNER_MODE_*: 1 Chinchou, 2 catch, 3 evolution,
        // 4 travel, 5 Jirachi, 6 Lotad, 7 Shroomish), as the catch mode's starts it.
        int index = name[6] - '0';

        gMain.modeChangeFlags |= MODE_CHANGE_BANNER;
        game->bannerDelayTimer = 0;
        game->bannerDisplayTimer = 120;
        game->cameraYScrollTarget = 0;
        game->cameraYAdjust = 0;
        game->cameraYScrollSpeed = 0;
        game->bannerGfxIndex = index;
        game->bannerActive = TRUE;
        game->holdCameraLockAfterBanner = FALSE;
        game->bannerDisplayDuration = index == BANNER_MODE_TRAVEL ? 120 : 80;
        game->bannerSlidePosition = index == BANNER_MODE_TRAVEL ? 0 : -2500;
        game->bannerSlideTimer = 50;
        game->bannerSlideVelocity = 0;
        DmaCopy16(3, gModeBannerTilemaps[index], (void *)(OBJ_VRAM_ADDR_FX_BASE), SIZE_OF_VRAM_MODE_BANNER_LOAD_TILES);
        DmaCopy16(3, gModeBanner_Pals[index], (void *)(OBJ_PLTT_SLOT(PAL_IX_BANNER)), PLTT_SLOT_SIZE);
        gMain.blendControl = 0xCE;
    }
    else if (IS("travel")) // the travel mode's banner, as the third Gulpin (Ruby) or Seedot (Sapphire) starts it
        game->travelModeStartDelay = 1;
    else if (IS("travelmode"))
        RequestBoardStateTransition(MAIN_BOARD_STATE_TRAVEL_MODE);
    else if (IS("travelleft") || IS("travelright")) // a travel lane taken: the next area, or the one after
        game->travelRolloverTriggerHitZone = IS("travelleft") ? TRAVEL_ROLLOVER_TRIGGER_HIT_ZONE_LEFT : TRAVEL_ROLLOVER_TRIGGER_HIT_ZONE_RIGHT;
    else if (IS("evomode") || (length > 5 && length < 9 && memcmp(name, "evoid", 5) == 0)) // an evolution (Wurmple's, or that one's): its items to collect
    {
        int evolving = IS("evomode") ? SPECIES_WURMPLE : DebugSpecies(name + 5, length - 5);

        if (evolving < 0)
            return;
        game->currentSpecies = evolving;
        RequestBoardStateTransition(MAIN_BOARD_STATE_EVO_MODE);
    }
    else if (length == 10 && memcmp(name, "evoitem", 7) == 0 && name[7] >= '0' && name[7] <= '9' && name[8] == '.'
             && name[9] >= '0' && name[9] <= '7' && game->boardState == MAIN_BOARD_STATE_EVO_MODE)
    {
        gMain.fieldSpriteGroups[FIELD_SG_EVO_ITEM]->active = FALSE;
        game->evoItemGfxIndex = name[7] - '0';
        game->evoItemsCaught = 0;
        game->evoShuffledSlots[0] = game->evoShuffledSlots[1] = game->evoShuffledSlots[2] = name[9] - '0';
        game->boardSubState = EVOLUTION_SUBSTATE_PREP_SPAWN_EVO_ITEM;
    }
    else if (IS("evowell") && game->boardState == MAIN_BOARD_STATE_EVO_MODE)
    {
        game->boardSubState = EVOLUTION_SUBSTATE_OPEN_TRAP_DOOR;
        game->stageTimer = 0;
    }
    else if (IS("evolve") && game->boardState == MAIN_BOARD_STATE_EVO_MODE) // (after evomode) the ball in the centre hole: it evolves
    {
        game->evolvablePartySpecies[0] = game->currentSpecies;
        game->evolvingPartyIndex = 0;
        game->evolvablePartySize = 1;
        game->boardSubState = EVOLUTION_SUBSTATE_GRAVITY_WELL;
        game->stageTimer = 0;
        game->ballCatchState = TRAP_CENTER_HOLE;
        if (gMain.selectedField == FIELD_RUBY)
            DispatchRubyCatchModeInit();
        else
            DispatchSapphireCatchModeInit();
    }
    else if (IS("hudmax")) // the HUD row at its widest: every digit of the score, the counters full
    {
        game->scoreHi = SCORE_HIGH_MAX;
        game->scoreLo = SCORE_LO_MAX;
        game->coins = 99;
        game->numLives = 9;
        game->caughtMonCount = 999;
        game->chargeFillValue = 13;
    }
    else if (IS("hud10")) // a ten-digit score
    {
        game->scoreHi = 12;
        game->scoreLo = 34567890;
    }
    else if (IS("saver"))
    {
        game->saverTimeRemaining = 3600;
        game->saverLit = TRUE;
    }
    else if (IS("saverend")) // the saver's last seconds (its sign flashing)
        game->saverTimeRemaining = 300;
    else if (IS("nosaver"))
        game->saverTimeRemaining = 0;
    else if (IS("pokeball") || IS("greatball") || IS("ultraball") || IS("masterball"))
    {
        game->ballUpgradeType = IS("masterball") ? BALL_UPGRADE_TYPE_MASTER_BALL
                              : IS("ultraball") ? BALL_UPGRADE_TYPE_ULTRA_BALL
                              : IS("greatball") ? BALL_UPGRADE_TYPE_GREAT_BALL : BALL_UPGRADE_TYPE_POKE_BALL;
        game->ballUpgradeTimer = 3600;
        game->ball->positionQ0.x = 120;
        game->ball->positionQ0.y = 308;
        game->ball->positionQ1.x = 240;
        game->ball->positionQ1.y = 616;
        game->ball->positionQ8.x = 120 << 8;
        game->ball->positionQ8.y = 308 << 8;
        game->ball->velocity.x = game->ball->velocity.y = 0;
        game->ball->spinAngle = game->ball->spinSpeed = 0;
        game->boardLayerDepth = 0;
    }
    else if ((IS("leafhit") || IS("pondswitch") || IS("bonushit")) && gMain.selectedField == FIELD_RUBY)
    {
        s16 impact = 0;
        u16 angle = 0;
        int x = IS("leafhit") ? 74 : IS("pondswitch") ? 113 : 157;
        game->ball->positionQ0.x = x;
        game->ball->positionQ1.x = x * 2;
        game->ball->positionQ8.x = x << 8;
        ProcessRubyCollisionEvent(RUBY_TRIGGER_TARGET_SWITCH, &impact, &angle);
    }
    else if (length > 4 && memcmp(name, "ball", 4) == 0 && name[4] >= '0' && name[4] <= '9')
    {
        int value[5] = {0};
        const char *p = name + 4;
        for (unsigned i = 0; i < 5; i++)
        {
            char *end;
            value[i] = (int)strtol(p, &end, 10);
            p = *end == '.' ? end + 1 : end;
        }
        game->ball->positionQ0.x = value[0];
        game->ball->positionQ0.y = value[1];
        game->ball->positionQ1.x = value[0] * 2;
        game->ball->positionQ1.y = value[1] * 2;
        game->ball->positionQ8.x = value[0] << 8;
        game->ball->positionQ8.y = value[1] << 8;
        game->ball->velocity.x = value[2];
        game->ball->velocity.y = value[3];
        game->boardLayerDepth = value[4];
    }
    else if (IS("balltop")) // the ball dropped at the board's top (the GBA camera goes up)
    {
        game->ball->positionQ0.x = 150;
        game->ball->positionQ0.y = 80;
        game->ball->positionQ1.x = 300;
        game->ball->positionQ1.y = 160;
        game->ball->positionQ8.x = 150 << 8;
        game->ball->positionQ8.y = 80 << 8;
        game->ball->velocity.x = 0;
        game->ball->velocity.y = 0;
        game->boardLayerDepth = 0;
    }
    else if (IS("drain") || IS("drainleft") || IS("drainright"))
    {
        int x = IS("drainleft") ? 109 : IS("drainright") ? 131 : 120;
        game->ball->positionQ0.x = x;
        game->ball->positionQ0.y = 400;
        game->ball->positionQ1.x = x * 2;
        game->ball->positionQ1.y = 800;
        game->ball->positionQ8.x = x << 8;
        game->ball->positionQ8.y = 400 << 8;
        game->ball->velocity.x = 0;
        game->ball->velocity.y = 0x100;
    }
    else if (catchSpecies >= 0 && (gMain.selectedField == FIELD_RUBY || gMain.selectedField == FIELD_SAPPHIRE)
             && game->boardState == MAIN_BOARD_STATE_CATCH_EM_MODE)
    {
        game->currentSpecies = catchSpecies;
        LoadCatchSpriteGraphics();
        LoadPortraitGraphics(PORTRAIT_STATE_POKEMON_DISPLAY, PORTRAIT_MAIN_SLOT);
    }
    else if (IS("catchhit") && (game->boardState == MAIN_BOARD_STATE_CATCH_EM_MODE
                 || game->boardState == MAIN_BOARD_STATE_JIRACHI_CATCH_MODE) && game->catchMonCollisionEnabled)
    {
        struct Vector16 point = {2 * (game->jirachiCenterX + 24), 2 * (game->jirachiCenterY + 40)};
        u16 angle;
        CheckCatchTargetCollision(&point, &angle);
        NxLog_Write(NX_LOG_GAME, "catch hit %d, species %d", game->creatureHitCount, game->currentSpecies);
    }
    else if (IS("idlevariant"))
        game->randomSpriteVariantSeed = 5;
    else if (IS("reveal")) // the catch mode's picture whole: the Pokémon comes out
        game->catchTilesBumperAcknowledgedCount = game->catchTilesBoardAcknowledged + 6;
    else if (IS("prizelife") || IS("prizeoff"))
        game->rampPrizeType = IS("prizelife") ? 1 : 0;
    else if (IS("caught")) // the Pokémon on the board caught (after reveal)
    {
        game->creatureHitCount = 3;
        game->boardLayerDepth = 0; // a hit comes from the playfield, never a ramp
        game->captureState = MON_CAPTURE_SPECIAL_STATE_CAPTURE_CUTSCENE;
        game->captureSequenceFrame = 0;
    }
    else if (IS("lookup") || IS("lookdown") || IS("lookoff")) // the right stick held up, down, released
        sDebugLook = IS("lookup") ? -1 : IS("lookdown") ? 1 : 0;
    else if (IS("nuzleaf")) // Ruby: Nuzleaf hit on the left ramp
        game->nuzleafEntityState = NUZLEAF_STATE_HIT_ON_RAMP;
    else if (IS("nuzleafedge")) // Ruby: Nuzleaf hit at the ramp's edge
        game->nuzleafEntityState = NUZLEAF_STATE_HIT_AT_EDGE;
    else if ((IS("pichuwalk") || IS("pichuexit")) && gMain.selectedField < MAIN_FIELD_COUNT)
    {
        game->pichuWalkMode = IS("pichuwalk") ? 1 : 2;
        game->pichuEntranceTimer = 800;
        game->outLanePikaPosition = PIKA_LEFT_SIDE;
    }
    else if ((IS("minun") || IS("plusle")) && gMain.selectedField == FIELD_SAPPHIRE)
    {
        int side = IS("minun") ? MINUN_TARGET_BUTTON_IX : PLUSLE_TARGET_BUTTON_IX;
        game->shopGuardianAnimFrames[side] = 4;
        game->shopGuardianAnimFrameTimer[side] = 0;
        game->shopGuardianState[side] = SHOP_GAURDIAN_STATE_KNOCKED_DOWN;
    }
    else if (IS("martopen") && gMain.selectedField == FIELD_RUBY) // the Mart's doors opened by its hits
        game->shopDoorOpenLevel = 3;
    else if (IS("wallready") && gMain.selectedField == FIELD_SAPPHIRE)
        game->shopGuardianReadyCountdown = 1;
    else if (IS("evoready"))
    {
        game->evoArrowProgress = 3;
        game->evolvablePartySpecies[0] = SPECIES_WURMPLE;
        game->evolvablePartySize = 1;
    }
    else if (IS("evoover")) // the evolution lost: the shop's sign turns back
        game->evoArrowProgress = 0;
    else if (IS("shroomish") && gMain.selectedField == FIELD_SAPPHIRE)
    {
        for (int i = 0; i < 3; i++)
            game->pondBumperStates[i] = 6;
        game->bumperHitCountdown = 2;
    }
    else if (IS("seedot") && gMain.selectedField == FIELD_SAPPHIRE)
        game->seedotCollisionTrigger = TRUE;
    else if (IS("seedotleave") && gMain.selectedField == FIELD_SAPPHIRE)
        game->seedotDecayTimer = 1;
    else if (IS("wailmer") && gMain.selectedField == FIELD_SAPPHIRE)
    {
        game->catchArrowProgress = 0;
        game->ballCatchState = TRAP_CATCH_HOLE;
        DispatchSapphireCatchModeInit();
    }
    else if (IS("zigready") && gMain.selectedField == FIELD_SAPPHIRE)
    {
        game->ballCatchState = TRAP_CENTER_HOLE;
        game->modeAnimTimer = 120; // Hold the ball in the centre until the stop.
        game->zigzagoonState = ZIGZAGOON_STATE_PRIMED;
        game->zigzagoonShockWallActive = TRUE;
    }
    else if (IS("zigstop") && gMain.selectedField == FIELD_SAPPHIRE)
    {
        game->ballCatchState = NOT_TRAPPED;
        game->modeAnimTimer = 0;
        game->zigzagoonState = ZIGZAGOON_STATE_SIGNALED;
    }
    else if (IS("pikaright"))
        game->outLanePikaPosition = PIKA_RIGHT_SIDE;
    else if (IS("pikapair"))
        game->outLanePikaPosition = PIKA_BOTH_SIDES;
    else if (IS("pikacharge"))
        game->pikaChargeTarget = game->pikaChargeProgress = 168;
    else if (IS("checkkick"))
        NxLog_Write(NX_LOG_GAME, "kickback side %d, firing %d, frame %d",
                    game->outLaneSide, game->kickbackFiring, game->kickbackFrameId);
    else if (IS("kickleft") || IS("kickright"))
    {
        bool8 right = IS("kickright");
        int x = right ? 209 : 32;
        if (game->outLanePikaPosition != PIKA_BOTH_SIDES)
            game->outLanePikaPosition = right ? PIKA_RIGHT_SIDE : PIKA_LEFT_SIDE;
        game->boardLayerDepth = 0;
        game->outLaneSide = right ? OUTLANE_RIGHT : OUTLANE_LEFT;
        game->ball->positionQ0.x = x;
        game->ball->positionQ0.y = 371;
        game->ball->positionQ1.x = x * 2;
        game->ball->positionQ1.y = 742;
        game->ball->positionQ8.x = x << 8;
        game->ball->positionQ8.y = 371 << 8;
        game->pikaKickbackTimer = 120;
    }
    else if (IS("spinner") && gMain.selectedField < MAIN_FIELD_COUNT)
    {
        game->pikaSpinMomentum = 300;
        game->pikaSpinPeriod = 15;
        game->pikaSpinFrameCounter = 0;
    }
    else if (IS("chargeup") && gMain.selectedField < MAIN_FIELD_COUNT) // (as the ball's hit on it: *_collision.c)
    {
        game->pikaSpinMomentum = 168;
        game->pikaChargeTarget = game->pikaChargeTarget > 168 - 56 ? 168 : game->pikaChargeTarget + 56;
    }
    else if (IS("bumperhit") && gMain.selectedField == FIELD_RUBY)
        game->linooneSideBumperHitFlag = SIDE_COLLISION_LEFT;
    else if (IS("pondhit") && gMain.selectedField == FIELD_RUBY) // one of the pond's bumpers (or a Voltorb) struck
        game->bumperHitCountdown = 2;
    else if (IS("leaf") && gMain.selectedField == FIELD_RUBY)
    {
        game->chikoritaFlashActive = TRUE;
        game->chikoritaFlashTimer = 0;
    }
    else if ((IS("punch") || IS("jab")) && gMain.selectedField == FIELD_RUBY)
    {
        game->makuhitaState = IS("punch") ? MAKUHITA_STATE_LEFT_PUNCH : MAKUHITA_STATE_RIGHT_PUNCH;
        game->makuhitaAnimCounter = 0;
    }
    else if (IS("gulpin") && gMain.selectedField == FIELD_RUBY && game->travelTrackerCount < 3)
    {
        game->gulpinAnimFrameIndex = 12 * game->travelTrackerCount++;
        game->gulpinAnimFrameTimer = 0;
    }
    else if (IS("lotad") && gMain.selectedField == FIELD_RUBY)
        game->rubyPondState = RUBY_POND_STATE_LOTAD;
    else if (IS("pelwatch") && gMain.selectedField == FIELD_SAPPHIRE)
    {
        game->pelipperState = PELIPPER_STATE_WATCHING_RAMP;
        game->pelipperFrameTimer = 150;
    }
    else if (IS("pelopen") && gMain.selectedField == FIELD_SAPPHIRE)
        game->pelipperState = PELIPPER_STATE_OPENED_MOUTH;
    else if (IS("pelcatch") && gMain.selectedField == FIELD_SAPPHIRE)
    {
        game->bumperHitsSinceReset = 100;
        game->pelipperState = PELIPPER_STATE_CLOSING_MOUTH;
        game->pelipperFrameTimer = 0;
    }
    else if (IS("whiscash") && gMain.selectedField == FIELD_RUBY)
        game->forcePondToWhiscash = TRUE;
    else if ((IS("fishhit") || IS("fishcatch")) && gMain.selectedField == FIELD_RUBY
             && game->shouldProcessWhiscash && game->whiscashState == WHISCASH_STATE_SITTING)
    {
        game->whiscashState = IS("fishhit") ? WHISCASH_STATE_HIT : WHISCASH_STATE_ABSORB_ZONE_HIT;
        if (IS("fishcatch"))
            game->ballPhysicsState = BALL_PHYSICS_MANUAL;
    }
    else if (IS("pondhit") && gMain.selectedField == FIELD_RUBY)
        game->pondBumperStates[0] = 107;
    else if (IS("midguard") && gMain.selectedField == FIELD_RUBY)
        game->cyndaquilPosition = CYNDAQUIL_POSITION_MID_GUARD;
    else if (IS("highguard") && gMain.selectedField == FIELD_RUBY)
        game->cyndaquilPosition = CYNDAQUIL_POSITION_HIGH_GUARD;
    else if (IS("cave") && gMain.selectedField == FIELD_RUBY)
        game->cyndaquilPosition = CYNDAQUIL_POSITION_CAVE_ENTRANCE;
    else if (IS("hatch") && gMain.selectedField == FIELD_RUBY)
        game->cyndaquilPosition = CYNDAQUIL_POSITION_IN_CAVE;
    else if (IS("coins"))
        game->coins = 99;
    else if (IS("coinwin")) // five coins won (as from the coin bumper's lit rewards)
    {
        game->coinRewardAmount = 5;
        game->coinRewardTimer = 0;
    }
    else if (IS("party")) // five Pokémon that can evolve, the evolution arrows lit (then "shop")
    {
        static const u8 kParty[] = {SPECIES_ZIGZAGOON, SPECIES_LOTAD, SPECIES_WURMPLE, SPECIES_SHROOMISH, SPECIES_ARON};

        static const u8 kGbParty[ARRAY_COUNT(kParty)] = {4 - 1, 133 - 1, 25 - 1, 16 - 1, 1 - 1}; // Charmander, Eevee, Pikachu, Pidgey, Bulbasaur

        for (unsigned i = 0; i < ARRAY_COUNT(kParty); i++)
            game->evolvablePartySpecies[i] = ON_GB_BOARD ? kGbParty[i] : kParty[i];
        game->evolvablePartySize = ARRAY_COUNT(kParty);
        game->evoArrowProgress = 3;
        game->evolutionShopActive = TRUE;
    }
    else if (IS("lastball")) // this ball the last: draining it ends the game
        game->numLives = 0, game->saverTimeRemaining = 0;
    else if (IS("bigscore")) // a score at the top of the high score table
        game->scoreHi = 1, game->scoreLo = 23456789;
    else if (IS("ballsaved")) // the ball drains with its saver on
    {
        game->saverTimeRemaining = 600;
        game->ball->positionQ0.y = gBoardConfig.fieldLayout.ballDrainY;
    }
    else if (IS("timeup")) // a bonus board's time runs out
        game->eventTimer = 1;
    else if (IS("dusclopsnow")) // Dusclops' board: the Duskull are beaten, it comes out
    {
        if (gMain.selectedField == FIELD_DUSCLOPS && game->boardState <= DUSCLOPS_BOARD_STATE_1_DUSKULL_PHASE)
        {
            for (int i = SG_DUSKULL_ENTITY_0; i <= SG_DUSKULL_ENTITY_2; i++)
                gMain.spriteGroups[i].active = FALSE;
            game->boardState = DUSCLOPS_BOARD_STATE_2_INIT_DUSCLOPS_PHASE;
        }
    }
    else if (IS("kecleonhit"))
        game->bossEntityState = KECLEON_ENTITY_STATE_HIT_WHILE_STANDING;
    else if (IS("kecleonscope")) // as UpdateKecleonScopeItem does when the ball takes it
    {
        if (gMain.selectedField == FIELD_KECLEON)
            game->kecleonBoardHitState = 0, game->kecleonTargetActive = TRUE, game->kecleonAnimTimer = 0;
    }
    else if (IS("bossbeaten") || IS("bosstaken")) // the last hit on a legendary: it leaves, or is caught
    {
        game->numCompletedBonusStages = !IS("bosstaken") ? 0
            : gMain.selectedField == FIELD_RAYQUAZA ? BONUS_STAGE_LOOP_COUNT + BONUS_STAGE_LOOP_SECOND_BOSS_CLEARED
            : BONUS_STAGE_LOOP_SECOND_SIMPLE_CLEARED;
        game->bonusModeHitCount = game->legendaryHitsRequired - 1;
        if (gMain.selectedField == FIELD_KECLEON)
        {
            game->bonusModeHitCount = 9;
            game->bossEntityState = KECLEON_ENTITY_STATE_HIT_WHILE_DOWN;
        }
        else if (gMain.selectedField == FIELD_DUSCLOPS)
        {
            game->bonusModeHitCount = 4;
            game->bossFrameTimer = 0;
            game->bossEntityState = DUSCLOPS_ENTITY_STATE_HIT;
        }
        else
            game->bossHitFlashTimer = gMain.selectedField == FIELD_GROUDON ? 39 : gMain.selectedField == FIELD_KYOGRE ? 8 : 9;
    }
    else if (length == 8 && strncmp(name, "gbbonus", 7) == 0 && gGbTable // on a Game Boy table: that bonus board
             && name[7] >= '0' && name[7] < '0' + GB_BONUS_COUNT)
    {
        gGbState.nextBonus = name[7] - '0';
        game->nextBonusField = FIELD_DUSCLOPS;
        TransitionToBonusField();
    }
    else if (IS("gbstrike") && ON_GB_BONUS)
        GbBonus_Strike();
    else if (IS("gbnearly") && ON_GB_BONUS)
        GbBonus_Nearly();
    else if (IS("gblog"))
        ON_GB_BOARD ? GbRed_Log() : GbBonus_Log();
    else if ((IS("gbleft") || IS("gbright")) && ON_GB_BOARD)
        GbRed_StrikeDiglett(IS("gbright"));
    else if ((IS("gbevo") || IS("gbget") || IS("gbnone")) && ON_GB_BOARD)
        game->evoArrowProgress = IS("gbevo") ? 3 : 0, game->catchArrowProgress = IS("gbget") ? 3 : 0;
    else if (length > 8 && length < 12 && memcmp(name, "gbcaught", 8) == 0 && ON_GB_BOARD)
    {
        game->currentSpecies = DebugSpecies(name + 8, length - 8);
        RegisterCaptureOrEvolution(0);
    }
    else if (IS("gbupgrade") && ON_GB_BOARD)
        game->ballPowerUpAnimActive = TRUE, game->gBallUpgradeFxTimer = 60;
    else if (length > 9 && length < 13 && memcmp(name, "gbentries", 9) == 0 && ON_GB_BOARD)
        gGbState.entries = atoi(name + 9) % 101;
    else if (IS("gbslot") && ON_GB_BOARD)
        game->allHolesLit = TRUE, game->allHolesLitBlinkTimer = 126;
    else if (IS("gblife") && ON_GB_BOARD)
        game->oneUpAnimTimer = 90;
    else if (length > 7 && length < 10 && memcmp(name, "gbprize", 7) == 0 && ON_GB_BOARD)
        game->prizeId = atoi(name + 7), game->outcomeFrameCounter = 100, game->prizeSelected = TRUE;
    else if (length > 5 && length < 8 && memcmp(name, "prize", 5) == 0 && name[5] >= '0' && name[5] <= '9'
             && game->boardState == MAIN_BOARD_STATE_BONUS_HOLE_ACTIVE
             && game->boardSubState == BONUS_HOLE_SUBSTATE_RUN_ROULETTE) // the slot stops at that prize, as RunRouletteWheel does
    {
        for (unsigned i = 0; i < ARRAY_COUNT(game->rouletteSlotValues); i++)
            game->rouletteSlotValues[i] = atoi(name + 5);
        game->modeOutcomeValues[0] = game->modeOutcomeValues[1] = atoi(name + 5);
        game->rouletteStopRequested = TRUE;
    }
    else if (IS("slotlog")) // the slot and what it gave (the log)
        NxLog_Write(NX_LOG_INFO, "slot: frame %u state %d.%d next %d prize %d outcome %d entry %d evo %d of %d keys %x screen %d", (unsigned)NxPlatform_FrameCount(),
                       game->boardState, game->boardSubState, game->nextBoardState, game->prizeId, game->outcomeFrameCounter, game->shopEntryTimer,
                       game->evolutionShopActive, game->evolvablePartySize, gMain.newKeys, game->portraitDisplayState);
    else if (IS("gbwild") && ON_GB_BOARD)
        GbRed_LogWild();
    else if (IS("lowtime")) // the mode's countdown about to run low
        game->eventTimer = TICKS_FOR_TIME(0, 31);
    else if (IS("sphealnets")) // Spheal's board: three Spheal and five balls in the net
        game->sphealKnockdownCount[0] = 3, game->sphealKnockdownCount[1] = 5;
    else if (IS("bonuswin") || IS("bosscatch")) // a bonus board won (a legendary caught)
    {
        game->stageTimer = 0;
        if (gMain.selectedField == FIELD_KECLEON)
            game->boardState = KECLEON_BOARD_STATE_ENDING_BANNER;
        else if (gMain.selectedField == FIELD_DUSCLOPS)
            game->boardState = DUSCLOPS_BOARD_STATE_4_INIT_SCORE_PHASE;
        else if (gMain.selectedField == FIELD_SPHEAL)
            game->eventTimer = 0;
        else
            game->boardState = IS("bosscatch") ? LEGENDARY_BOARD_STATE_CATCH_BANNER : LEGENDARY_BOARD_STATE_SUCCESS_BANNER;
    }
#undef IS
}

static void RunDebugActions(void)
{
    static const char *next;
    static bool parsed;

    if (!parsed)
    {
        parsed = true;
        next = getenv("PINBALL_DEBUG");
    }
    while (next != NULL && *next != 0)
    {
        char *end;
        unsigned long frame = strtoul(next, &end, 0);
        const char *name = end + 1, *stop;

        if (*end != ':' || frame > NxPlatform_FrameCount())
            return;
        stop = strchr(name, ',');
        if (stop == NULL)
            stop = name + strlen(name);
        if (frame == NxPlatform_FrameCount())
            RunDebugAction(name, (size_t)(stop - name));
        next = *stop == ',' ? stop + 1 : NULL;
    }
}

// The first game's guide (fe_guide.h): the game as it sees it.
static void GuideGame(FeGuideGame *out)
{
    static s16 sLastX, sLastY;
    const struct PinballGame *g = gCurrentPinballGame;
    const struct BallState *ball;
    bool8 moved, waiting;

    memset(out, 0, sizeof(*out));
    if (!NxPlatform_GuideAllowed() || gMain.mainState != STATE_GAME_MAIN || sSavedGame || g == NULL
        || gMain.selectedField >= MAIN_FIELD_COUNT || gMain.gameExitState != 0)
        return;
    ball = g->ball;
    moved = ball->positionQ0.x != sLastX || ball->positionQ0.y != sLastY;
    sLastX = ball->positionQ0.x, sLastY = ball->positionQ0.y;
    out->board = TRUE;
    out->game = sGameNumber;
    out->field = gMain.selectedField == FIELD_SAPPHIRE;
    out->classic = gNxClassic;
    // (The first ball is launched from the board's opening, as it waits.)
    waiting = g->boardState != MAIN_BOARD_STATE_BOARD_INTRO
              || g->boardSubState >= BOARD_INTRO_SUBSTATE_WAIT_FOR_LAUNCH;
    out->busy = gMain.modeChangeFlags != MODE_CHANGE_NONE || !waiting;
    out->atPlunger = g->ballInLaunchChute && waiting;
    out->ballFree = !ball->ballHidden && g->ballCatchState == 0 && !g->ballInLaunchChute && moved;
    out->ballX = ball->positionQ8.x / 256.0f;
    out->ballY = ball->positionQ8.y / 256.0f;
    out->ballVy = ball->velocity.y;
    out->flipperX[0] = gBoardConfig.fieldLayout.leftFlipperOriginX;
    out->flipperX[1] = gBoardConfig.fieldLayout.rightFlipperOriginX;
    out->flipperY = gBoardConfig.fieldLayout.flipperOriginY;
    NxButtons_Now(&out->buttons, gNxClassic);
}

// The board's inputs the game would see pressed with these keys.
static unsigned GuideInputs(u16 keys)
{
    unsigned inputs = 0;

    for (int i = 0; i < NUM_PINBALL_INPUTS; i++)
    {
        u16 need = InputKeys(i);

        if (need != 0 && (keys & need) == need)
            inputs |= i == PINBALL_INPUT_LEFT_FLIPPER    ? FE_GUIDE_LEFT
                      : i == PINBALL_INPUT_RIGHT_FLIPPER ? FE_GUIDE_RIGHT
                                                         : FE_GUIDE_NUDGE;
    }
    return inputs;
}

// What the guide reads of this frame's keys: the board's inputs, Start (the
// game's pause) and the guide's skip (X, unless it is set to play with).
static unsigned GuideKeys(u16 keys)
{
    NxButtons buttons;

    NxButtons_Now(&buttons, gNxClassic);
    return GuideInputs(keys) | (keys & START_BUTTON ? FE_GUIDE_PAUSE : 0)
           | (NxPlatform_Keys() & buttons.skip ? FE_GUIDE_SKIP : 0);
}

// For the checks (check_touch.sh): what an input script's presses give the
// game on a board, a line as each key goes down.
static void LogBoardKeys(u16 keys)
{
    static u16 sLast;
    u16 pressed = keys & KEYS_MASK & ~sLast;

    sLast = keys;
    if (pressed != 0 && NxPlatform_Scripted() && gMain.mainState == STATE_GAME_MAIN
        && !(gMain.modeChangeFlags & MODE_CHANGE_PAUSE))
        NxLog_Write(NX_LOG_GAME, "board keys 0x%03X at frame %lu%s", pressed, (unsigned long)NxPlatform_FrameCount(),
                    gNxClassic ? " classic" : "");
}

// The GBA picture is what this frame shows (or a frame dump wants it): not
// replaced by the 3D table or the remastered intro and menus.
static bool GbaPictureWanted(void)
{
    FeMenuState menu;

    if (sRecording)
        return false; // nobody sees it
    if (NxPlatform_FrameDumpDue())
        return true; // frame dumps compare it with the original
    return !NxBoard_Active() && !FeIntro_Active() && !NxFrontend_MenuState(&menu);
}

void VBlankIntrWait(void)
{
    u16 keys;

    // The frame's timeline always (interrupts, DMAs, the registers line by
    // line: the game and the 3D table read them); its pixels only when
    // they are shown. Drawing them unseen took over half of a frame's CPU
    // time on a board and in the menus.
    NxIntroRef_Frame();
    DrawFrameTimeline();
    if (GbaPictureWanted())
        DrawFrameLines(sFrame);
    ChooseMode(); // before the board's first frame
    NxEreader_Frame();
    if (!sRecording)
    {
        NxCheats_Frame();
        NxProfileBridge_Frame();
    }
    NxBoard_Update();

    REG_VCOUNT = DISPLAY_HEIGHT;
    REG_DISPSTAT |= DISPSTAT_VBLANK;
    REG_IF |= INTR_FLAG_VBLANK;
    RunDMAs(DMA_VBLANK);
    if (IntrEnabled(INTR_FLAG_VBLANK) && (REG_DISPSTAT & DISPSTAT_VBLANK_INTR))
        gIntrTable[2]();
    REG_DISPSTAT &= ~DISPSTAT_VBLANK;
    REG_IF &= ~INTR_FLAG_VBLANK;
    REG_VCOUNT = 0;

#ifdef ROM_IMPORT
    if (sRecording && !NxRomRecord_Frame())
        longjmp(sExit, 1);
#endif
    if (!NxPlatform_EndFrame(sFrame))
        longjmp(sExit, 1);
    if (NxPlatform_FrameCount() % 300 == 0)
        NxLog_Write(NX_LOG_GAME, "frame %lu main %d sub %d field %d", (unsigned long)NxPlatform_FrameCount(),
                    gMain.mainState, gMain.subState, gMain.selectedField);
    keys = GameKeys();
    if (!sRecording)
    {
        FeGuideGame guide;

        bool8 closed;

        if (AskToClose())
            keys = GameKeys();
        if (ShowUnlocks())
            keys = GameKeys();
        // The Red and Blue tables, from the field select: the game waits there.
        if (NxGameBoyBridge_Run(ShowGameBoy, &closed))
        {
            if (closed)
                longjmp(sExit, 1);
            keys = GameKeys();
        }

        GuideGame(&guide);
        FeGuide_Frame(&guide);
        FeGuide_Pressed(GuideKeys(keys));
        // A step of the guide on screen: the game waits for what it asks.
        // Start leaves the wait with the key held, and the game pauses.
        while (FeGuide_Holds())
        {
            if (!NxPlatform_HoldFrame(sFrame))
                longjmp(sExit, 1);
            keys = GameKeys();
            GuideGame(&guide);
            FeGuide_Buttons(&guide.buttons);
            FeGuide_Pressed(GuideKeys(keys));
        }
    }
    REG_KEYINPUT = ~keys & KEYS_MASK;
    if (sRecording)
        return;
    LogBoardKeys(keys);
    PlayTestSongs();
    RunDebugActions();
}

void RegisterRamReset(u32 flags)
{
    // EWRAM and IWRAM are the program's own globals here: never cleared.
    if (flags & RESET_PALETTE)
        memset(PLTT, 0, PLTT_SIZE);
    if (flags & RESET_VRAM)
        memset(VRAM_, 0, VRAM_SIZE);
    if (flags & RESET_OAM)
        memset(OAM, 0, OAM_SIZE);
    if (flags & RESET_REGS)
    {
        memset(REG_BASE, 0, 0x400);
        REG_KEYINPUT = ~GameKeys() & KEYS_MASK;
    }
}

void SoftReset(u32 flags)
{
    (void)flags;
    longjmp(sReset, 1);
}

int MultiBoot(struct MultiBootParam *mp)
{
    (void)mp;
    return 1;
}

void Platform_QueueAudio(s32 *samples, s32 bytes)
{
    // One mixer frame per VBlank: two s32 samples (stereo) per frame.
    NxAudio_Queue((const int32_t *)samples, bytes / (s32)(2 * sizeof(s32)));
}

/* The remastered soundtrack (nx_music.h): the music player as it follows it.
 * A classic game keeps the original music, from its start to its end. */
void NxBridge_MusicBgm(NxMusicBgm *out)
{
    struct PlatformBgm bgm;

    Platform_GetBgm(&bgm);
    out->song = bgm.song;
    out->table = GbMusic_Song(bgm.song);
    out->starts = bgm.starts;
    out->playing = bgm.playing;
    out->paused = bgm.paused;
    out->volume = bgm.volume;
    out->classic = gNxClassic && gMain.mainState == STATE_GAME_MAIN;
    out->blends = bgm.song == MUS_TABLE_SELECT; // (its two pages: nx_gb_music.c)
}

bool8 Platform_BgmMuted(void)
{
    NxMusicBgm bgm;

    NxBridge_MusicBgm(&bgm);
    return NxMusic_Replaces(&bgm);
}

void Platform_Rumble(bool8 on)
{
    /* (An import's recordings play unseen, and unfelt.) */
    NxPlatform_Rumble(on && !sRecording);
}

void Platform_AudioEvent(int kind, int a, int b, int c)
{
    static const char *const kKinds[] = {"song 0x%02X on player %d: %s", "note on Game Boy channel %d dropped: "
                                         "it plays priority %d, the note has %d", "note (Game Boy %d) priority %d: no channel free%.0d"};

    if (!NxPlatform_AudioLog())
        return;
    if (kind == PLATFORM_AUDIO_SONG)
        NxLog_Write(NX_LOG_AUDIO, kKinds[0], a, b, c ? "started" : "refused (a higher priority song plays)");
    else
        NxLog_Write(NX_LOG_AUDIO, kKinds[kind], a, b, c);
}

void Platform_RunParallel(void (*job)(int thread), int threads)
{
    for (int i = 0; i < threads; i++)
        job(i);
}

void Platform_SramWritten(void)
{
    NxSave_MarkDirty();
}

static void Play(void)
{
    if (setjmp(sExit))
        return;
    setjmp(sReset);
    ResetHardware();
    REG_KEYINPUT = ~GameKeys() & KEYS_MASK;
    AgbMain();
}

void NxGame_Run(void)
{
#ifdef ROM_IMPORT
    if (NxPlatform_PicturesLeft())
    {
        bool8 done;

        sRecording = TRUE;
        done = NxRomRecord_Run(Play);
        sRecording = FALSE;
        if (!done)
            return;
    }
#endif
    NxSave_Load(SRAM_, sizeof(SRAM_));
    Play();
}
