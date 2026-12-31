/*
 * The game's side of the new frontend: the remastered intro (fe_intro.h)
 * runs in place of src/intro.c's, fed the game's sounds and keys, and
 * hands over to the title screen as the original does; the title screen
 * and field select (fe_menu.h) keep the game's logic and are drawn anew
 * from its state.
 *
 * PINBALL_INTRO=original keeps the game's own intro (and its Game Boy
 * Player screen), PINBALL_MENU=original the game's own menus, to compare.
 */
#include <stdlib.h>
#include <string.h>

#include "global.h"
#include "main.h"
#include "functions.h"
#include "m4a.h"
#include "variables.h"
#include "constants/bg_music.h"
#include "constants/score.h"
#include "constants/pinball_inputs.h"
#include "titlescreen.h"
#include "fe_intro.h"
#include "fe_gameboy.h"
#include "nx_gameboy.h"
#include "fe_menu.h"
#include "nx_gameboy_bridge.h"
#include "fe_collection.h"
#include "fe_ereader.h"
#include "fe_dex.h"
#include "fe_dex_gb.h"
#include "nx_sfx.h"
#include "nx_settings.h"
#include "fe_options.h"
#include "fe_board.h"
#include "fe_quit.h"
#include "fe_gb.h"
#include "nx_gb_species.h"
#include "nx_gb_cries.h"
#include "nx_gb_red.h"
#include "nx_classic.h"
#include "nx_buttons.h"
#include "nx_platform.h"
#include "constants/board/main_board.h"
#include "constants/board/center_screen_states.h"
#include "constants/board/prize_definitions.h"
#include "constants/fields.h"
#include "constants/areas.h"
#include "constants/species.h"
#include "constants/board/bonus_board.h"
#include "constants/board/dusclops_states.h"
#include "constants/board/kecleon_states.h"
#include "constants/board/spheal_states.h"
#include "nx_shop_bridge.h"
#include "nx_cheats_bridge.h"

extern const s16 gTitleRevealJingle[][10][2];

/* The game's own intro and menus for now, whatever is asked: the recordings
 * an import takes its pictures from (nx_rom_record.c). */
bool8 gNxFrontendOriginal;

bool8 NxFrontend_IntroRemastered(void)
{
    const char *mode = getenv("PINBALL_INTRO");

    if (gNxFrontendOriginal)
        return FALSE;
    return mode == NULL || strcmp(mode, "original") != 0;
}

/* The whole intro, one frame per VBlankIntrWait, then the title screen. */
void NxFrontend_RunIntro(void)
{
    static FeIntroConfig config;
    FeSound sounds[FE_INTRO_MAX_SOUNDS];
    int count;
    bool running;

    for (int i = 0; i < 10; i++)
    {
        /* The original's variant: gIntroJingleVariant is always 8. */
        config.jingle[i][0] = gTitleRevealJingle[8][i][0];
        config.jingle[i][1] = gTitleRevealJingle[8][i][1];
    }
    config.sparkle = SE_RAMP_PRIZE_COLLECTED;
    config.opening = MUS_OPENING;

    REG_DISPCNT = DISPCNT_FORCED_BLANK; /* the GBA picture is not shown */
    /* The sound engine's VBlank half (m4aSoundVSync, in VBlankIntr) runs
     * only with the interrupt on, as the original intro turns it on. */
    EnableVBlankInterrupts();
    FeIntro_Start(&config);
    do
    {
        u16 keys = ~REG_KEYINPUT & KEYS_MASK;
        gMain.newKeys = keys & (keys ^ gMain.heldKeys);
        gMain.heldKeys = keys;
        running = FeIntro_Step(gMain.newKeys, sounds, &count);
        for (int i = 0; i < count; i++)
        {
            switch (sounds[i].kind)
            {
            case FE_SOUND_SONG:
                m4aSongNumStart(sounds[i].arg);
                break;
            case FE_SOUND_BGM_VOLUME:
                m4aMPlayVolumeControl(&gMPlayInfo_BGM, TRACKS_ALL, sounds[i].arg);
                break;
            case FE_SOUND_STOP_ALL:
                m4aMPlayAllStop();
                break;
            default:
                break;
            }
        }
        m4aSoundMain();
        VBlankIntrWait();
    } while (running);

    /* As Intro_State4 leaves it for the title screen. */
    m4aMPlayAllStop();
    DisableVBlankInterrupts();
    ResetMainCallback();
    gAutoDisplayTitlescreenMenu = FALSE;
    SetMainGameState(STATE_TITLE);
}

extern struct TitlescreenStruct gTitlescreen;
extern u16 gPaletteFadeBuffers[3][BG_PLTT_SIZE];
extern void FieldSelect_PortState(s32 *out);
extern void FieldSelect_PortSetField(s32 field);
extern void FieldSelect_PortSetSpeed(s32 speed);
extern void HighScores_PortState(s32 *out);
extern bool8 HighScores_PortOfGameBoy(void);
extern void HighScores_PortSetChar(s32 c);
extern void HighScores_PortSetSlot(s32 slot);
extern struct HighScoreEntry gWorkingHighScores[MAIN_FIELD_COUNT][NUM_HIGH_SCORES];
/* src/pokedex.c */
extern s16 gPokedexFlags[];
extern s16 gPokedexSelectedMon, gPokedexListEntryCount;
extern s8 gPokedexShowPopupWindow, gPokedexPopupTypeIndex;
extern void Pokedex_PortSelect(s16 mon);
extern const u8 *gMonPortraitGroupGfx[];
extern const u16 gLocation_Pals[];
extern const u8 gLocationPortraitGfx[][0x300];
extern const Palette *gMonPortraitGroupPals[];

/* How white the game's palette fade has made the screen (src/display.c:
 * buffer 2 goes from 0 to 1 over 32 steps; one end all white). */
static float FadeWhite(void)
{
    const u16 *from = gPaletteFadeBuffers[0], *to = gPaletteFadeBuffers[1], *now = gPaletteFadeBuffers[2];
    bool toWhite = true, fromWhite = true;
    long done = 0, total = 0;

    for (int i = 0; i < PLTT_SIZE / 2; i++)
    {
        toWhite &= (to[i] & 0x7fff) == 0x7fff;
        fromWhite &= (from[i] & 0x7fff) == 0x7fff;
        for (int c = 0; c < 15; c += 5)
        {
            int a = (from[i] >> c) & 31, b = (to[i] >> c) & 31, n = (now[i] >> c) & 31;
            total += abs(b - a);
            done += abs(n - a);
        }
    }
    if (toWhite == fromWhite || total == 0)
        return toWhite && fromWhite ? 1.0f : 0.0f;
    return toWhite ? (float)done / total : 1.0f - (float)done / total;
}

/* How white the screens that fade by brightening (src/util.c FadeInScreen,
 * FadeOutScreen) are: forced blank counts as all white (it is while they
 * load, between the fades). */
static float BrightenWhite(void)
{
    if (REG_DISPCNT & DISPCNT_FORCED_BLANK)
        return 1;
    if (((REG_BLDCNT >> 6) & 3) == 2) /* BLDCNT_EFFECT_LIGHTEN */
        return (REG_BLDY & 31) >= 16 ? 1 : (REG_BLDY & 31) / 16.0f;
    return 0;
}

static uint64_t BestScore(int field)
{
    const struct HighScoreEntry *e = &gMain_saveData.highScores[field][0];

    return (uint64_t)e->data.parts.scoreHi * SCORE_HI_STEP + e->data.parts.scoreLo;
}

static bool MenusRemastered(void)
{
    static int enabled = -1;

    if (enabled < 0)
    {
        const char *mode = getenv("PINBALL_MENU");
        enabled = mode == NULL || strcmp(mode, "original") != 0;
    }
    return enabled && !gNxFrontendOriginal &&
           (gMain.mainState == STATE_TITLE || gMain.mainState == STATE_FIELD_SELECT ||
                       gMain.mainState == STATE_SCORES_MAIN || gMain.mainState == STATE_SCORES_IDLE ||
                       gMain.mainState == STATE_POKEDEX || gMain.mainState == STATE_OPTIONS);
}

bool8 FieldSelect_PortChangeMode(void)
{
    if (!MenusRemastered())
        return FALSE;
    gNxSettings.classic = !gNxSettings.classic;
    NxSettings_MarkChanged();
    return TRUE;
}

/* ── The title menu's COLLECTION and e-READER rows ───────────────────── */

static bool sOnCollection, sOnEreader; // one at most
static u16 sHeldBack; // pressed keys kept from the game until let go

void NxFrontend_HoldBack(uint16_t keys)
{
    sHeldBack |= keys;
}

bool NxFrontend_TitleMenuOpen(void)
{
    return MenusRemastered() && gMain.mainState == STATE_TITLE
           && (gMain.subState == FE_TITLE_MENU_INPUT || gMain.subState == FE_TITLE_MENU_INPUT_SAVED);
}

void NxFrontend_TitleSelect(int item)
{
    if (!NxFrontend_TitleMenuOpen())
        return;
    sOnCollection = item == FE_ITEM_COLLECTION;
    sOnEreader = item == FE_ITEM_EREADER;
    if (!sOnCollection && !sOnEreader && item >= 0 && item < (gTitlescreen.hasSavedGame ? 5 : 4))
        gTitlescreen.menuCursorIndex = item;
}

uint16_t NxFrontend_TitleKeys(uint16_t keys, uint16_t pressed)
{
    int dex = gTitlescreen.hasSavedGame ? 2 : 1, last = gTitlescreen.hasSavedGame ? 4 : 3, cursor = gTitlescreen.menuCursorIndex;
    bool input = NxFrontend_TitleMenuOpen();

    sHeldBack &= keys;
    if (!input)
        sOnCollection = sOnEreader = false;
    else if (sOnEreader)
    {
        if (pressed & (A_BUTTON | START_BUTTON))
        {
            sHeldBack |= pressed;
            m4aSongNumStart(SE_MENU_SELECT);
            FeEreader_Open();
        }
        else if (pressed & (DPAD_UP | DPAD_DOWN))
        {
            // Off it, the last row: to HI SCORE, or round to the first.
            gTitlescreen.menuCursorIndex = (pressed & DPAD_UP) ? last : 0;
            sOnEreader = false;
            sHeldBack |= pressed & (DPAD_UP | DPAD_DOWN);
            m4aSongNumStart(SE_MENU_MOVE);
        }
        else if (pressed & B_BUTTON)
            sOnEreader = false; // (the game closes its menu)
    }
    else if (!sOnCollection)
    {
        // Onto the last row: down from HI SCORE, up from the first.
        if (((pressed & DPAD_DOWN) && cursor == last) || ((pressed & DPAD_UP) && cursor == 0))
        {
            sOnEreader = true;
            sHeldBack |= pressed & (DPAD_UP | DPAD_DOWN);
            m4aSongNumStart(SE_MENU_MOVE);
        }
        // Onto it: down from POKéDEX, up from OPTIONS (the game's cursor stays).
        if (((pressed & DPAD_DOWN) && cursor == dex) || ((pressed & DPAD_UP) && cursor == dex + 1))
        {
            sOnCollection = true;
            sHeldBack |= pressed & (DPAD_UP | DPAD_DOWN);
            m4aSongNumStart(SE_MENU_MOVE);
        }
    }
    else if (pressed & (A_BUTTON | START_BUTTON))
    {
        sHeldBack |= pressed;
        m4aSongNumStart(SE_MENU_SELECT);
        FeCollection_Open();
    }
    else if (pressed & (DPAD_UP | DPAD_DOWN))
    {
        // Off it: to POKéDEX or OPTIONS, a move of the game's own where its
        // cursor is not there already.
        sOnCollection = false;
        if ((pressed & DPAD_UP) ? cursor == dex : cursor == dex + 1)
        {
            sHeldBack |= pressed & (DPAD_UP | DPAD_DOWN);
            m4aSongNumStart(SE_MENU_MOVE);
        }
    }
    else if (pressed & B_BUTTON)
        sOnCollection = false; // (the game closes its menu)
    return keys & ~sHeldBack;
}

/* ── Escape, and Android's Back ─────────────────────────────────────── */

uint16_t NxFrontend_BackKey(void)
{
    if (gMain.mainState == STATE_INTRO)
        return A_BUTTON; // (on to the title)
    if (gMain.mainState == STATE_TITLE && gMain.subState == FE_TITLE_WAIT_START)
        return 0;
    return B_BUTTON;
}

/* ── Back while a screen is coming in ───────────────────────────────── */

enum
{
    BACK_DROPPED, // nothing to keep one for
    BACK_LATER,   // coming in: a press is kept
    BACK_TAKEN,   // the screen reads it now
};

// src/high_scores.c's HIGH_SCORE_STATE_BROWSE_SCORES: where the records start
// when they are opened from the title.
#define HIGH_SCORE_BROWSE 3

/* Where the menu chosen on the title stands. The game reads no key while the
 * title fades out to it, nor while it loads and fades in (those run whole
 * inside one step: src/util.c), nor while a Pokédex entry slides in or out,
 * though the screen already shows its way back. */
static int BackPhase(void)
{
    static bool sOpening; // chosen on the title, not taking keys yet
    int sub = gMain.subState, ready;

    if (!MenusRemastered())
        return sOpening = false, BACK_DROPPED;
    if (gMain.mainState == STATE_TITLE)
    {
        int action = gTitlescreen.menuAction;

        // (The second row of a saved game's menu goes back to the board.)
        sOpening = sub == FE_TITLE_ITEM_CHOSEN
                   || (sub == FE_TITLE_ITEM_CHOSEN_SAVED && gTitlescreen.menuCursorIndex != 1)
                   || (sub == FE_TITLE_EXEC && action >= MENU_ACTION_TYPE_FIELD_SELECT
                       && action <= MENU_ACTION_TYPE_SCORES);
        return sOpening ? BACK_LATER : BACK_DROPPED;
    }
    if (gMain.mainState == STATE_POKEDEX)
    {
        // Sub-states 1: the list, 5: an entry; 2: the list scrolling with
        // SELECT, 3 and 4: an entry's window sliding in and out.
        if (sub == 1 || sub == 5)
            return sOpening = false, BACK_TAKEN;
        if (sOpening && sub == 0)
            return BACK_LATER;
        return sub >= 2 && sub <= 4 ? BACK_LATER : BACK_DROPPED;
    }
    if (gMain.mainState == STATE_OPTIONS || gMain.mainState == STATE_FIELD_SELECT)
        ready = 1;
    else if (gMain.mainState == STATE_SCORES_MAIN)
        ready = HIGH_SCORE_BROWSE;
    else
        return sOpening = false, BACK_DROPPED;
    if (sub == ready)
        return sOpening = false, BACK_TAKEN;
    if (sOpening && sub == 0)
        return BACK_LATER;
    return sOpening = false, BACK_DROPPED;
}

uint16_t NxFrontend_MenuBack(uint16_t keys, uint16_t *pressed)
{
    static bool sKept;
    static u16 sHeld; // B kept from the game until let go
    int phase = BackPhase();

    sHeld &= keys;
    if (phase == BACK_LATER)
    {
        sKept |= (*pressed & B_BUTTON) != 0;
        sHeld |= keys & B_BUTTON;
        return keys & ~sHeld;
    }
    if (phase == BACK_TAKEN && sKept)
    {
        // A new press for the game, which has seen none of it; still held,
        // it is kept from it again after this frame, to count once.
        sKept = false;
        sHeld |= keys & B_BUTTON;
        *pressed |= B_BUTTON;
        return keys | B_BUTTON;
    }
    sKept = false;
    return keys & ~sHeld;
}

/* ── The Pokédex's second collection (fe_dex_gb.h) ──────────────────── */

// src/pokedex.c's sub-states.
enum
{
    DEX_STATE_LOAD = 0,
    DEX_STATE_LIST = 1,
    DEX_STATE_ENTRY = 5,
};

static int sDexWanted = -1; // the collection asked for; -1: none
static int sDexCry;         // frames until the music is as loud as before

/* The list on screen is the second collection's. */
static void SecondDex(FeMenuState *out)
{
    memset(&out->dex, 0, sizeof(out->dex));
    out->dex.selected = FeDexGb_Selected();
    out->dex.count = FeDexGb_Count();
    out->dex.detail = FeDexGb_Reading();
    out->dex.popup = -1;
    for (int i = 0; i < FE_DEX_GB_COUNT; i++)
    {
        int flags = FeDexGb_Flags(i);

        out->dex.flags[i] = flags & 2 ? SPECIES_DEX_CAUGHT : flags != 0 ? SPECIES_DEX_SEEN : SPECIES_DEX_UNSEEN;
        out->dex.seen += flags != 0;
        out->dex.owned += (flags & 2) != 0;
    }
}

/* Its cry, the music lower meanwhile as Pokedex_InfoWindowSlideIn does it: this
 * game's for its own species, and the old game's for the rest. */
static void SecondDexCry(int index)
{
    int species = NxFrontend_GbInRuby(FE_GB_SPECIES + index);

    if (species < 0 && !NxGbCries_Play(NxGameBoy_Rom(), index + 1))
    {
        m4aSongNumStart(SE_DEX_INFO_FIELD_SELECT_MOVE);
        return;
    }
    sDexCry = 80;
    m4aMPlayVolumeControl(&gMPlayInfo_BGM, TRACKS_ALL, 0x40);
    if (species >= 0)
        PlayCry_NormalNoDucking(gSpeciesInfo[species].speciesIdRS, 0, 127, 10);
}

/* As the screen opens: the player's ROM, or none, and what both kinds of game
 * on its tables have met and caught, each in a save of its own. */
static void SecondDexSources(void)
{
    static const uint8_t *sRom;
    const uint8_t *rom = NxGameBoy_Rom();
    uint8_t classic[NX_GB_DEX], flags[GB_SPECIES_COUNT];

    // (None at first either: what PINBALL_GB_DEX gives stays.)
    if (rom != sRom)
        sRom = FeDexGb_SetRom(rom, rom != NULL ? NX_GB_ROM_SIZE : 0) ? rom : NULL; // (no memory: the next time)
    if (rom == NULL)
        return;
    NxGbCries_Load(rom);
    NxGameBoy_Dex(classic);
    GbSpecies_ReadDex(flags);
    for (int i = 0; i < GB_SPECIES_COUNT; i++)
        flags[i] |= classic[i];
    FeDexGb_SetFlags(flags);
}

static void EndDexCry(void)
{
    if (sDexCry > 0)
        m4aMPlayVolumeControl(&gMPlayInfo_BGM, TRACKS_ALL, 0x100);
    sDexCry = 0;
}

void NxFrontend_DexCollection(int collection)
{
    sDexWanted = collection;
}

/* given: the keys the game had the frame before. */
static u16 DexKeys(u16 keys, u16 pressed, u16 given)
{
    static u16 sHeld; // kept from the game until let go
    const u16 mine = KEYS_MASK | NX_KEY_ZL | NX_KEY_ZR, sides = NX_KEY_L | NX_KEY_ZL | NX_KEY_R | NX_KEY_ZR;
    int sub = gMain.subState;
    bool shown = FeDexGb_Shown(), quiet = !gPokedexShowPopupWindow && sub >= DEX_STATE_LIST && sub <= DEX_STATE_ENTRY;

    sHeld &= keys;
    if (gMain.mainState == STATE_POKEDEX && sub == DEX_STATE_LOAD)
        SecondDexSources();
    if (gMain.mainState != STATE_POKEDEX || !MenusRemastered() || !FeDexGb_Available())
    {
        sDexWanted = -1;
        EndDexCry();
        return keys & ~sHeld;
    }
    if (sub == DEX_STATE_LOAD)
        FeDexGb_Open();
    if (sDexCry == 1 && !NxGbCries_Playing()) // (some of the old game's last more)
        EndDexCry();
    else if (sDexCry > 1)
        sDexCry--;

    // (Not with LEFT held on the first one: that is the game's way to delete its Pokédex.)
    if ((pressed & sides) && quiet && (shown || !(keys & DPAD_LEFT)))
        sDexWanted = !shown;
    if (sDexWanted == shown || gPokedexShowPopupWindow || sub == DEX_STATE_LOAD || sub > DEX_STATE_ENTRY)
        sDexWanted = -1;
    if (sDexWanted >= 0)
    {
        sHeld |= keys & mine;
        // The game closes the entry it has open first: with a B that is new to
        // it, so not while it still has one the player holds.
        if (sub != DEX_STATE_LIST)
            return (keys & ~mine) | (sub == DEX_STATE_ENTRY && !(given & B_BUTTON) ? B_BUTTON : 0);
        EndDexCry();
        FeDexGb_Show(sDexWanted);
        sDexWanted = -1;
        NxSfx_Play(NX_SFX_TAB);
        return keys & ~mine;
    }
    if (!shown)
        return keys & ~sHeld;
    sHeld |= keys & mine; // (still held when the game takes them again: not new to it)
    if (sub != DEX_STATE_LIST)
        return keys & ~mine;
    switch (FeDexGb_Keys(pressed, keys))
    {
    case FE_DEX_GB_MOVED:
        m4aSongNumStart(SE_MENU_MOVE);
        break;
    case FE_DEX_GB_OPENED:
        SecondDexCry(FeDexGb_Selected());
        break;
    case FE_DEX_GB_CLOSED:
        m4aSongNumStart(SE_MENU_POPUP_CLOSE);
        EndDexCry();
        break;
    case FE_DEX_GB_REFUSED:
        m4aSongNumStart(SE_FAILURE);
        break;
    case FE_DEX_GB_LEAVE:
        return (keys & ~mine) | B_BUTTON; // the game leaves its screen
    }
    return keys & ~mine;
}

uint16_t NxFrontend_DexKeys(uint16_t keys, uint16_t pressed)
{
    static u16 sGiven;

    return sGiven = DexKeys(keys, pressed, sGiven);
}

bool NxFrontend_MenuState(FeMenuState *out)
{
    if (!MenusRemastered() || FeGameBoy_Active())
        return false;
    memset(out, 0, sizeof(*out));
    out->subState = gMain.subState;
    out->white = FadeWhite();
    if (gMain.mainState == STATE_TITLE)
    {
        out->screen = FE_MENU_TITLE;
        out->cursor = gTitlescreen.menuCursorIndex;
        out->hasSave = gTitlescreen.hasSavedGame;
        out->menuVisible = gTitlescreen.menuVisible;
        out->deleteWindow = gTitlescreen.deleteSaveWindowVisible;
        out->menuAction = gTitlescreen.menuAction;
        out->onCollection = sOnCollection;
        out->onEreader = sOnEreader;
        out->collectionNew = FeCollection_HasNew();
    }
    else if (gMain.mainState == STATE_SCORES_MAIN || gMain.mainState == STATE_SCORES_IDLE)
    {
        s32 h[10];

        HighScores_PortState(h);
        out->screen = FE_MENU_SCORES;
        out->white = BrightenWhite();
        out->hs.scroll = h[4] / 240.0f;
        out->hs.idle = gMain.mainState == STATE_SCORES_IDLE;
        // After a game the screen's first step is the new score's (the
        // banner or the flash), from the title the table itself.
        out->hs.afterGame = !out->hs.idle && h[9] != 3; // HIGH_SCORE_STATE_BROWSE_SCORES
        out->hs.field = h[0] & 1;
        out->hs.gb = HighScores_PortOfGameBoy() ? gGbTable : GB_TABLE_NONE;
        out->hs.newIndex = out->hs.afterGame ? h[1] : -1;
        out->hs.nameIndex = h[2];
        out->hs.nameChar = h[3];
        out->hs.popup = h[6] ? h[7] : -1;
        out->hs.banner = h[8];
        for (int f = 0; f < MAIN_FIELD_COUNT; f++)
            for (int i = 0; i < NUM_HIGH_SCORES; i++)
            {
                const struct HighScoreEntry *e = &gWorkingHighScores[f][i];

                for (int c = 0; c < HIGH_SCORE_NAME_LENGTH; c++)
                    out->hs.names[f][i][c] = (uint8_t)e->data.parts.name[c];
                out->hs.scores[f][i] = (uint64_t)e->data.parts.scoreHi * SCORE_HI_STEP + e->data.parts.scoreLo;
            }
    }
    else if (gMain.mainState == STATE_POKEDEX)
    {
        out->screen = FE_MENU_POKEDEX;
        out->white = BrightenWhite();
        out->dex.selected = gPokedexSelectedMon;
        out->dex.count = gPokedexListEntryCount;
        // Sub-state 3: the entry's window slides in, 5: it is read (4: it goes).
        out->dex.detail = gMain.subState == 3 || gMain.subState == 5;
        out->dex.popup = gPokedexShowPopupWindow ? gPokedexPopupTypeIndex : -1;
        for (int i = 0; i < FE_DEX_COUNT; i++)
        {
            out->dex.flags[i] = (uint8_t)gPokedexFlags[i];
            out->dex.seen += gPokedexFlags[i] != SPECIES_DEX_UNSEEN;
            out->dex.owned += gPokedexFlags[i] == SPECIES_DEX_CAUGHT;
        }
        if (FeDexGb_Shown())
            SecondDex(out);
    }
    else if (gMain.mainState == STATE_OPTIONS)
    {
        out->screen = FE_MENU_OPTIONS;
        out->white = BrightenWhite();
    }
    else
    {
        s32 f[5];

        FieldSelect_PortState(f);
        out->screen = FE_MENU_FIELD_SELECT;
        out->field = f[0];
        out->fieldState = f[1];
        out->ballSpeed = f[2];
        out->speedVisible = f[3];
        out->toTitle = f[4] == STATE_TITLE;
        out->best[0] = BestScore(0);
        out->best[1] = BestScore(1);
        NxGameBoyBridge_Menu(out);
    }
    return true;
}

void NxFrontend_SelectField(int field)
{
    if (gMain.mainState == STATE_FIELD_SELECT && !NxGameBoyBridge_SelectField(field))
        FieldSelect_PortSetField(field);
}

void NxFrontend_SelectSpeed(int speed)
{
    if (gMain.mainState == STATE_FIELD_SELECT && !NxGameBoyBridge_SelectSpeed(speed))
        FieldSelect_PortSetSpeed(speed);
}

void NxFrontend_SetNameSlot(int slot)
{
    if (gMain.mainState == STATE_SCORES_MAIN)
        HighScores_PortSetSlot(slot);
}

void NxFrontend_SetNameChar(int c)
{
    if (gMain.mainState == STATE_SCORES_MAIN)
        HighScores_PortSetChar(c);
}

void NxFrontend_DexSelect(int species)
{
    if (gMain.mainState != STATE_POKEDEX)
        return;
    if (!FeDexGb_Shown())
        Pokedex_PortSelect(species);
    else if (FeDexGb_Select(species))
        m4aSongNumStart(SE_MENU_MOVE);
}

bool NxFrontend_AreaPicture(int picture, uint8_t rgba[48 * 32 * 4])
{
    if (picture < 0 || picture >= FE_AREA_PICTURES)
        return false;
    // Tiles as a portrait's (NxFrontend_MonPortrait); no colour is clear.
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 48; x++)
        {
            int tile = ((y / 16) * 3 + x / 16) * 4 + ((y / 8) & 1) * 2 + ((x / 8) & 1);
            u8 b = gLocationPortraitGfx[picture][tile * 32 + (y % 8) * 4 + (x % 8) / 2];
            u16 v = gLocation_Pals[picture * 16 + (x & 1 ? b >> 4 : b & 15)];
            uint8_t *p = &rgba[(y * 48 + x) * 4];

            p[0] = (uint8_t)((v & 31) * 255 / 31);
            p[1] = (uint8_t)(((v >> 5) & 31) * 255 / 31);
            p[2] = (uint8_t)(((v >> 10) & 31) * 255 / 31);
            p[3] = 255;
        }
    return true;
}

bool NxFrontend_MonPortrait(int species, int flag, uint8_t rgba[48 * 32 * 4])
{
    const u8 *tiles;
    const u16 *pal;

    bool gb = gGbTable && species >= FE_GB_SPECIES && species < FE_GB_SPECIES_END;

    if (!gb && (species < 0 || species >= FE_DEX_COUNT))
        return false;
    // The palette as src/pokedex.c's LoadMonPortrait picks it: the shadow
    // one when only seen, darkened when known by link.
    if (flag == SPECIES_DEX_UNSEEN)
        return false;
    if (gb)
    {
        tiles = GbSpecies_PortraitGfx(species - FE_GB_SPECIES);
        pal = flag == SPECIES_DEX_SEEN ? GbSpecies_ShadowPal(species - FE_GB_SPECIES) : GbSpecies_PortraitPal(species - FE_GB_SPECIES);
    }
    else
    {
        tiles = gMonPortraitGroupGfx[species / 15] + (species % 15) * 0x300;
        pal = (const u16 *)(flag == SPECIES_DEX_SEEN ? &gMonPortraitGroupPals[0][15]
                                                     : &gMonPortraitGroupPals[species / 15][species % 15]);
    }
    // 4-bit tiles in blocks of 2 x 2 (16 x 16 pixels), 3 x 2 blocks row by
    // row, each block's tiles row by row; colour 0 is clear.
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 48; x++)
        {
            int block = (y / 16) * 3 + x / 16, tile = block * 4 + ((y / 8) & 1) * 2 + ((x / 8) & 1);
            u8 b = tiles[tile * 32 + (y % 8) * 4 + (x % 8) / 2];
            int c = x & 1 ? b >> 4 : b & 15;
            u16 v = pal[c];
            uint8_t *p = &rgba[(y * 48 + x) * 4];

            if (flag == SPECIES_DEX_SHARED || flag == SPECIES_DEX_SHARED_AND_SEEN)
            {
                // src/display.c's DarkenPalette(..., 0xE) towards black.
                int r = v & 31, g = (v >> 5) & 31, b = (v >> 10) & 31;

                r -= (r * 14) >> 5, g -= (g * 14) >> 5, b -= (b * 14) >> 5;
                v = (u16)(r | g << 5 | b << 10);
            }

            p[0] = (uint8_t)((v & 31) * 255 / 31);
            p[1] = (uint8_t)(((v >> 5) & 31) * 255 / 31);
            p[2] = (uint8_t)(((v >> 10) & 31) * 255 / 31);
            p[3] = c ? 255 : 0;
        }
    return true;
}

bool NxFrontend_DexPortrait(int species, uint8_t rgba[48 * 32 * 4])
{
    if (species < 0 || species >= FE_DEX_COUNT)
        return false;
    return NxFrontend_MonPortrait(species, gPokedexFlags[species], rgba);
}

/* ---- the options screen (fe_options.h) ---- */

/* src/options.c's sound test lists. */
extern const u16 gOptionsBGMList[];
extern const u16 gOptionsSEList[];
#define OPTIONS_BGM_COUNT 34
#define OPTIONS_SE_COUNT 184

bool NxFrontend_OptionsScreen(void)
{
    return MenusRemastered() && gMain.mainState == STATE_OPTIONS;
}

int NxFrontend_OptionsSubState(void)
{
    return gMain.subState;
}

int NxFrontend_ButtonConfig(void)
{
    return gMain_saveData.buttonConfigType;
}

// As src/options.c's A on a type, applied at once (it is on leaving there):
// the overlay changes it over a game.
void NxFrontend_SetButtonConfig(int type)
{
    if (type < BUTTON_CONFIG_TYPE_A || type > BUTTON_CONFIG_TYPE_EDIT)
        return;
    gMain_saveData.buttonConfigType = type;
    SetButtonConfigInputs(type);
    NxButtons_Follow();
}

void NxFrontend_SaveOptions(void)
{
    SaveFile_WriteToSram();
}

int NxFrontend_SoundTestCount(bool se)
{
    return se ? OPTIONS_SE_COUNT : OPTIONS_BGM_COUNT;
}

// As src/options.c's sound test plays one: everything else stops.
void NxFrontend_SoundTest(bool se, int index)
{
    m4aMPlayAllStop();
    if (index >= 0 && index < NxFrontend_SoundTestCount(se))
        m4aSongNumStart(se ? gOptionsSEList[index] : gOptionsBGMList[index]);
}

void NxFrontend_MenuSound(int which)
{
    static const u16 kSounds[] = {SE_MENU_MOVE, SE_MENU_SELECT, SE_MENU_CANCEL, MUS_PRIZE_AWARDED};

    if (which >= 0 && which < (int)ARRAY_COUNT(kSounds))
        m4aSongNumStart(kSounds[which]);
}

/* ---- the screens over the board (fe_board.h) ---- */

extern const u16 gShopItemData[][4];
extern const u16 gShopCursorToItemMap[];

/* The board shows the frontend's screens: in a game, and in the one the
 * title plays by itself (never paused). */
static bool PauseRemastered(void)
{
    static int enabled = -1;

    if (enabled < 0)
    {
        const char *mode = getenv("PINBALL_MENU");
        enabled = mode == NULL || strcmp(mode, "original") != 0;
    }
    return enabled && !gNxFrontendOriginal
           && (gMain.mainState == STATE_GAME_MAIN || gMain.mainState == STATE_GAME_IDLE) && gCurrentPinballGame != NULL;
}

bool NxFrontend_DemoShown(void)
{
    return gMain.mainState == STATE_GAME_IDLE && PauseRemastered();
}

/* A classic game's screens are the original's, but for the pause. */
static bool BoardRemastered(void)
{
    return PauseRemastered() && !gNxClassic;
}

bool NxFrontend_PauseShown(void)
{
    return PauseRemastered() && (gMain.modeChangeFlags & MODE_CHANGE_PAUSE);
}

/* What the shop's slot sells (src/main_board_catch_holes.c: the ball
 * upgrade is the next ball's; Sapphire's Spheal parcel is Pelipper's). */
static int ShopItem(int slot)
{
    int item = gShopCursorToItemMap[slot];

    if (item == PRIZE_BALL_UPGRADE_A)
        item = gCurrentPinballGame->ballUpgradeType <= BALL_UPGRADE_TYPE_ULTRA_BALL
                   ? PRIZE_BALL_UPGRADE_A + gCurrentPinballGame->ballUpgradeType
                   : PRIZE_BALL_UPGRADE_C;
    if (item == PRIZE_WISCASH_ACTIVE_SPHEAL_OPPORTUNITY && gMain.selectedField == FIELD_SAPPHIRE)
        item = PRIZE_PELIPPER_ACTIVE_SPHEAL_OPPORTUNITY;
    return item;
}

static int ShopPrice(int slot)
{
    struct PinballGame *g = gCurrentPinballGame;
    int item = gShopCursorToItemMap[slot];

    // The game's own test (UpdateShopEntryAnimation): these two are out.
    if (item == PRIZE_PICHU_SAVER && g->outLanePikaPosition == PIKA_BOTH_SIDES)
        return -1;
    if (item == PRIZE_EXTRA_BALL && g->shopExtraBallPreviouslyPurchased)
        return -1;
    return gShopItemData[item][3];
}

extern const s16 gAreaRouletteTable[][AREA_TABLE_SLOT_COUNT];

// The Game Boy tables' species and areas have their own numbers (fe_gb.h).
static int Species(int species) { return ON_GB_BOARD && species < GB_SPECIES_COUNT ? FE_GB_SPECIES + species : species; }
static int Area(int area) { return ON_GB_BOARD ? FE_GB_AREAS + area : area; }

// The travel's destination: chosen as the game will on A.
static int TravelTarget(const struct PinballGame *g)
{
    int slot;

    if (g->areaVisitCount >= 5)
        slot = ROULETTE_LAST_SLOT;
    else
        slot = g->travelRolloverTriggerHitZone == TRAVEL_ROLLOVER_TRIGGER_HIT_ZONE_LEFT ? g->areaRouletteNextSlot
                                                                                         : g->areaRouletteFarSlot;
    return ROULETTE_AREA(slot);
}

// The end of a bonus board: won (the game's "bonus stage clear" banner, its
// points going in), Spheal's results panel, or the time run out.
static bool BonusEnd(const struct PinballGame *g, FeBoardState *out)
{
    static const struct
    {
        u8 field;
        u8 species;
        u32 points;
    } kBoards[] = {
        {FIELD_KECLEON, SPECIES_KECLEON, SCORE_KECLEON_BONUS_COMPLETE},
        {FIELD_DUSCLOPS, SPECIES_DUSCLOPS, SCORE_DUSCLOPS_BONUS_COMPLETE},
        {FIELD_KYOGRE, SPECIES_KYOGRE, SCORE_KYOGRE_BONUS_COMPLETE},
        {FIELD_GROUDON, SPECIES_GROUDON, SCORE_GROUDON_BONUS_COMPLETE},
        {FIELD_RAYQUAZA, SPECIES_RAYQUAZA, SCORE_RAYQUAZA_BONUS_COMPLETE},
    };
    static bool sCaught, sExpired;
    int field = gMain.selectedField;

    out->end.multiplier = BALL_TIMES(g->ballUpgradeType);
    out->end.score = (uint64_t)g->scoreHi * SCORE_HI_STEP + g->scoreLo;
    out->step = g->boardState;
    out->timer = g->stageTimer;
    if (field == FIELD_SPHEAL)
    {
        out->end.species = SPECIES_SPHEAL;
        if (g->boardState >= SPHEAL_BOARD_STATE_SCORE_DISPLAY)
        {
            out->screen = FE_BOARD_BONUSEND;
            out->end.kind = FE_END_SPHEAL;
            for (int i = 0; i < 2; i++)
            {
                out->end.count[i] = g->sphealKnockdownCount[i];
                out->end.shown[i] = g->sphealKnockdownDisplayCount[i];
            }
            out->end.value[0] = SCORE_PER_SPHEAL_IN_NET;
            out->end.value[1] = SCORE_PER_BALL_IN_NET;
            out->end.points = (uint64_t)out->end.count[0] * SCORE_PER_SPHEAL_IN_NET
                              + (uint64_t)out->end.count[1] * SCORE_PER_BALL_IN_NET;
            out->end.closing = g->boardState > SPHEAL_BOARD_STATE_SCORE_DISPLAY;
        }
        else if (g->boardState == SPHEAL_BOARD_STATE_ENDING
                 || (g->boardState == SPHEAL_BOARD_STATE_ACTIVE_PHASE && g->eventTimer == 0))
            out->screen = FE_BOARD_TIMEUP;
        return out->screen != FE_BOARD_NONE;
    }
    for (size_t i = 0; i < sizeof(kBoards) / sizeof(kBoards[0]); i++)
        if (kBoards[i].field == field)
            out->end.species = kBoards[i].species, out->end.points = kBoards[i].points;
    if (ON_GB_BONUS) // (it gives nothing for the clearing: what was made on it)
        out->end.species = FE_GB_SPECIES + GbBonus_Species() - 1, out->end.points = gGbState.bonus.points;
    if (gMain.spriteGroups[SG_BONUS_COMPLETE_BANNER].active)
    {
        bool legendary = field == FIELD_KYOGRE || field == FIELD_GROUDON || field == FIELD_RAYQUAZA;

        // The legendaries' "finished" state follows either way: kept.
        if (legendary && g->boardState == LEGENDARY_BOARD_STATE_CATCH_SCORING)
            sCaught = true;
        else if (!legendary || g->boardState == LEGENDARY_BOARD_STATE_SUCCESS_SCORING)
            sCaught = false;
        out->screen = FE_BOARD_BONUSEND;
        out->end.kind = sCaught ? FE_END_CAUGHT : FE_END_CLEAR;
        out->end.closing = g->returnToMainBoardFlag;
    }
    else
    {
        // Out of time: until the board fades out (the flag goes as the ball drains).
        sExpired = (gMain.modeChangeFlags & MODE_CHANGE_EXPIRED_BONUS) || (sExpired && g->returnToMainBoardFlag);
        if (sExpired)
            out->screen = FE_BOARD_TIMEUP;
    }
    return out->screen != FE_BOARD_NONE;
}

// The centre hole has the ball and asks: into the next bonus stage (A) or
// not (B). After A the game stays in the same step until its warp is over.
static bool BonusStep(const struct PinballGame *g)
{
    return gMain.selectedField < MAIN_FIELD_COUNT && g->boardState == MAIN_BOARD_STATE_BOSS_HOLE_ACTIVE
           && g->boardSubState == BOSS_HOLE_SUBSTATE_AWAIT_CONFIRMATION;
}

static bool BonusQuestion(const struct PinballGame *g)
{
    return BonusStep(g) && g->modeAnimTimer >= 145;
}

static bool TravelQuestion(const struct PinballGame *g)
{
    return g->boardState == MAIN_BOARD_STATE_TRAVEL_MODE
           && g->boardSubState == TRAVEL_SUBSTATE_CONFIRMATION_AND_TRAVEL_CUTSCENE && g->modeAnimTimer >= 145;
}

bool NxFrontend_BoardState(FeBoardState *out)
{
    static int sTravelFrom = -1;
    static int sCaughtSpecies = -1;
    static bool sCaughtNew;
    // The Pokédex before the evolution (the game marks it as the cutscene starts).
    static u8 sDexBefore[NUM_SPECIES];
    struct PinballGame *g = gCurrentPinballGame;

    if (!BoardRemastered())
        sCaughtSpecies = -1;
    if (!PauseRemastered())
        return false;
    memset(out, 0, sizeof(*out));
    out->field = gMain.selectedField == FIELD_SAPPHIRE;
    // The pause, on any board: drawn over whatever shows.
    if (gMain.modeChangeFlags & MODE_CHANGE_PAUSE)
    {
        out->paused = true;
        out->pause.score = (uint64_t)g->scoreHi * SCORE_HI_STEP + g->scoreLo;
        out->pause.balls = g->numLives;
        out->pause.bonusField = gMain.selectedField >= MAIN_FIELD_COUNT;
        out->pause.dimmed = gNxClassic; // by the game
        out->pause.gb = gGbTable;
    }
    if (gNxClassic)
    {
        // The next bonus stage's question and the travel's, whose pictures
        // are laid out alike: the keyboard's keys or another maker's buttons
        // where they show the GBA's (Nintendo's controllers have those).
        out->classic = true;
        if (!out->paused && gMain.selectedField < MAIN_FIELD_COUNT && (BonusQuestion(g) || TravelQuestion(g))
            && (NxPlatform_KeyboardLeads() || NxPlatform_PadStyle() != NX_PAD_NINTENDO))
            out->screen = FE_BOARD_BONUSASK;
        return out->paused || out->screen != FE_BOARD_NONE;
    }
    if (gMain.selectedField >= MAIN_FIELD_COUNT)
        return BonusEnd(g, out) || out->paused;
    if (g->boardState != MAIN_BOARD_STATE_EVO_MODE || g->boardSubState < EVOLUTION_SUBSTATE_EVOLVE_CUTSCENE)
        memcpy(sDexBefore, DEX_FLAGS, sizeof(sDexBefore));
    // Whether the Pokémon being caught is new to the Pokédex, seen before
    // the game marks it caught (as the capture starts).
    if (g->captureState == MON_CAPTURE_SPECIAL_STATE_CAPTURE_CUTSCENE || g->activeFxType == FX_MON_WAS_CAUGHT_CUTSCENE)
    {
        if (sCaughtSpecies != g->currentSpecies)
        {
            sCaughtSpecies = g->currentSpecies;
            sCaughtNew = (g->captureState == MON_CAPTURE_SPECIAL_STATE_CAPTURE_CUTSCENE
                              ? DEX_FLAGS
                              : sDexBefore)[g->currentSpecies] != SPECIES_DEX_CAUGHT;
        }
    }
    else
        sCaughtSpecies = -1;

    if (gMain.modeChangeFlags & MODE_CHANGE_END_OF_GAME)
    {
        out->screen = FE_BOARD_GAMEOVER;
        out->timer = gMain.animationTimer;
        out->over.score = (uint64_t)g->scoreHi * SCORE_HI_STEP + g->scoreLo;
        out->over.caught = g->caughtMonCount;
        out->over.gb = gGbTable;
        out->over.rank = -1;
        out->over.cheats = NxCheats_Used();
        for (int i = NUM_HIGH_SCORES - 1; i >= 0 && !out->over.cheats; i--)
        {
            const struct HighScoreEntry *e = &(gGbTable ? GbTable_Scores() : gMain_saveData.highScores[gMain.selectedField])[i];

            if (out->over.score > (uint64_t)e->data.parts.scoreHi * SCORE_HI_STEP + e->data.parts.scoreLo)
                out->over.rank = i;
        }
    }
    else if (gMain.modeChangeFlags & MODE_CHANGE_END_OF_BALL)
    {
        int phase = g->bonusSummaryPhase;

        out->screen = FE_BOARD_BONUS;
        out->step = phase;
        out->timer = g->bonusSummaryTimer;
        out->bonus.lines = 5;
        out->bonus.count[0] = g->bonusCatchCount;
        out->bonus.count[1] = g->bonusMonEvoCount;
        out->bonus.count[2] = g->travelModeCompletionCount;
        out->bonus.count[3] = g->slotsPlayedCount;
        out->bonus.count[4] = g->bonusPikaSaverCount;
        out->bonus.value[0] = SCORE_BONUS_PER_CATCH;
        out->bonus.value[1] = SCORE_BONUS_PER_EVO;
        out->bonus.value[2] = SCORE_BONUS_PER_TRAVEL;
        out->bonus.value[3] = SCORE_BONUS_PER_SLOTS_PLAYED;
        out->bonus.value[4] = SCORE_BONUS_PER_PIKA_SAVER;
        for (int i = 0; i < 5; i++)
        {
            out->bonus.kind[i] = i;
            out->bonus.subtotal += (uint64_t)out->bonus.count[i] * out->bonus.value[i];
        }
        // The game spends its multiplier as it multiplies (phase 6); the
        // frontend keeps the one it had.
        out->bonus.multiplier = g->endOfBallBonusMultiplier;
        out->bonus.total = (uint64_t)g->bonusTotalScoreHi * SCORE_HI_STEP + g->bonusTotalScoreLo;
        out->bonus.score = (uint64_t)g->scoreHi * SCORE_HI_STEP + g->scoreLo;
        out->bonus.complete = g->bonusSummaryComplete;
        out->bonus.closing = gMain.animationTimer < 21 && g->bonusSummaryTimer == 0;
        out->bonus.ball = g->numLives;
    }
    else if (gMain.modeChangeFlags & MODE_CHANGE_BALL_SAVER)
    {
        out->screen = FE_BOARD_SAVED;
        out->timer = gMain.animationTimer;
    }
    else if (g->portraitDisplayState == PORTRAIT_DISPLAY_MODE_SHOP && !IsEvolutionChoice(g))
    {
        out->screen = FE_BOARD_SHOP;
        out->timer = g->shopEntryTimer;
        out->shop.cursor = g->shopItemCursor;
        out->shop.coins = g->coins;
        out->shop.count = FE_SHOP_ITEMS;
        for (int i = 0; i < FE_SHOP_ITEMS; i++)
        {
            out->shop.item[i] = ShopItem(i);
            out->shop.price[i] = ShopPrice(i);
        }
        out->shop.ballLevel = g->ballUpgradeType;
        out->shop.bought = g->prizeSelected;
        out->shop.boughtFrame = g->outcomeFrameCounter;
        out->shop.closing = g->catchModeEventTimer != 0;
        out->shop.ready = gMain.shopPanelSlideOffset > 19;
    }
    else if (g->portraitDisplayState == PORTRAIT_DISPLAY_MODE_SHOP)
    {
        out->screen = FE_BOARD_EVO;
        out->evo.cursor = g->evolvingPartyIndex;
        out->evo.count = g->evolvablePartySize > FE_EVO_MAX ? FE_EVO_MAX : g->evolvablePartySize;
        out->evo.chain = g->evoChainPosition;
        out->evo.chainMax = g->evoChainMaxStage;
        out->evo.preview = Species(g->evoTargetSpecies);
        out->evo.previewFlag = DEX_FLAGS[g->evoTargetSpecies];
        for (int i = 0; i < out->evo.count; i++)
        {
            int sp = g->evolvablePartySpecies[i], to = SPECIES_INFO(sp).evolutionTarget;

            out->evo.species[i] = (int16_t)Species(sp);
            out->evo.evolvesTo[i] = (int16_t)(to < SPECIES_NONE ? Species(to) : -1);
            out->evo.flag[i] = to < SPECIES_NONE ? DEX_FLAGS[to] : 0;
        }
        out->evo.closing = g->catchModeEventTimer != 0;
        out->evo.ready = gMain.shopPanelSlideOffset > 19;
    }
    else if (g->boardState == MAIN_BOARD_STATE_EVO_MODE
             && ((g->boardSubState == EVOLUTION_SUBSTATE_EVOLVE_CUTSCENE && g->stageTimer > 0)
                 || (g->boardSubState == EVOLUTION_SUBSTATE_SHOWCASE_EVOLVED_FORM && g->stageTimer == 0
                     && g->modeAnimTimer > 100)))
    {
        // RunEvolutionCutscene, up to the "was caught" banner's first frame.
        static int sTimer;

        if (g->boardSubState == EVOLUTION_SUBSTATE_EVOLVE_CUTSCENE)
            sTimer = g->stageTimer;
        out->screen = FE_BOARD_EVOLVING;
        out->timer = sTimer;
        out->evolving.from = Species(g->preEvoSpecies);
        out->evolving.to = Species(g->postEvoSpecies);
    }
    else if (g->activeFxType == FX_MON_WAS_CAUGHT_CUTSCENE)
    {
        out->screen = FE_BOARD_CAUGHT;
        out->timer = g->nameRevealAnimFrame;
        out->caught.species = Species(g->currentSpecies);
        out->caught.evolution = g->captureState != MON_CAPTURE_SPECIAL_STATE_CAPTURE_CUTSCENE;
        out->caught.newInDex = sCaughtSpecies == g->currentSpecies && sCaughtNew;
        out->caught.caughtCount = g->caughtMonCount;
    }
    else if (g->boardState == MAIN_BOARD_STATE_TRAVEL_MODE
             && g->boardSubState == TRAVEL_SUBSTATE_CONFIRMATION_AND_TRAVEL_CUTSCENE)
    {
        out->screen = FE_BOARD_TRAVEL;
        out->travel.asking = g->modeAnimTimer >= 145;
        out->step = out->travel.asking ? 0 : 1;
        out->timer = g->stageTimer;
        if (out->travel.asking)
        {
            sTravelFrom = Area(g->area);
            out->travel.to = Area(TravelTarget(g));
        }
        else
            out->travel.to = Area(ROULETTE_AREA(g->areaRouletteSlotIndex));
        out->travel.from = sTravelFrom >= 0 ? sTravelFrom : Area(g->area);
        out->travel.arrived = !out->travel.asking && Area(g->area) == out->travel.to && out->travel.from != out->travel.to;
    }
    else if (BonusStep(g))
    {
        // The next bonus stage: A enters, B cancels (the game's keys); then
        // its warp (step 1), the table's centre screen still without the
        // GBA's question.
        out->screen = FE_BOARD_BONUSASK;
        out->step = BonusQuestion(g) ? 0 : 1;
    }
    else if ((gMain.modeChangeFlags & MODE_CHANGE_BANNER) && g->bannerActive && g->bannerGfxIndex != BANNER_MODE_NONE
             && !(g->bannerGfxIndex == BANNER_MODE_TRAVEL && g->bannerDelayTimer != 0))
    {
        int kind = g->bannerGfxIndex;

        out->screen = FE_BOARD_BANNER;
        out->banner.kind = kind;
        out->banner.evolvesTo = -1;
        out->banner.species = kind == BANNER_MODE_CHINCHOU_CATCH_BURST    ? SPECIES_CHINCHOU
                              : kind == BANNER_MODE_LOTAD_CATCH_BURST     ? SPECIES_LOTAD
                              : kind == BANNER_MODE_SHROOMISH_CATCH_BURST ? SPECIES_SHROOMISH
                              : kind == BANNER_MODE_CATCH_EM              ? SPECIES_PIKACHU
                              : kind == BANNER_MODE_JIRACHI               ? SPECIES_JIRACHI
                              : kind == BANNER_MODE_TRAVEL ? (gMain.selectedField == FIELD_SAPPHIRE ? SPECIES_MUDKIP : SPECIES_TORCHIC)
                                                           : -1;
        if (ON_GB_BOARD && (kind == BANNER_MODE_CHINCHOU_CATCH_BURST || kind == BANNER_MODE_TRAVEL))
        {
            // The table's own: Poliwag, or Psyduck at the right, and Shellder; Diglett and Voltorb.
            int calls = gGbTable == GB_TABLE_RED ? 50 : gGbState.travelSide == 2 ? 54 : 60;

            out->banner.species = Species((kind == BANNER_MODE_TRAVEL ? calls : gGbTable == GB_TABLE_BLUE ? 90 : 100) - 1);
            out->banner.whole = true; // (their portraits show one eye, or a corner)
            if (kind == BANNER_MODE_TRAVEL)
                out->banner.side = gGbState.travelSide;
        }
        if (kind == BANNER_MODE_EVOLUTION && g->evolvablePartySize > 0)
        {
            int sp = g->evolvablePartySpecies[0], to = SPECIES_INFO(sp).evolutionTarget;

            out->banner.species = Species(sp);
            if (to < SPECIES_NONE)
            {
                out->banner.evolvesTo = Species(to);
                out->banner.flag = DEX_FLAGS[to];
            }
        }
    }
    else
        return out->paused;
    return true;
}

bool NxFrontend_BoardClock(FeBoardClock *out)
{
    const struct PinballGame *g = gCurrentPinballGame;

    // As ProcessEventTimer shows it (its colours from 30 and 15 seconds).
    if (!BoardRemastered() || g->eventTimerType == EVENT_TIMER_MODE_NONE
        || g->eventTimerType == EVENT_TIMER_MODE_COMPLETED || g->eventTimer <= 0)
        return false;
    out->seconds = g->eventTimer / TICKS_FOR_TIME(0, 1);
    out->tenths = g->eventTimer % TICKS_FOR_TIME(0, 1) * 10 / TICKS_FOR_TIME(0, 1);
    out->level = g->eventTimer <= TICKS_FOR_TIME(0, 15) ? 2 : g->eventTimer <= TICKS_FOR_TIME(0, 30) ? 1 : 0;
    return true;
}

/* The board's GBA screen parts the frontend draws anew (nx_board_bridge.c). */
bool NxFrontend_BoardHidesScreen(void)
{
    FeBoardState st;

    return BoardRemastered() && NxFrontend_BoardState(&st);
}
