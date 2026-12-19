/*
 * The 3D table's view of the game (PLAN_SWITCH.md, phase 3): on a board, what
 * the table draws this frame (NxTableState) and the GBA memory its layers and
 * overlay come from (NxBoardFrame), read from the game's own state. Taken
 * from the 3DS port's bridge (3ds_port/bridge/3ds_game_bridge.c, its board
 * and table parts), with its sprite-group lists, the sandbox pass that runs
 * the entities' drawing for the whole board on a copy of the state, and the
 * GBA layout rules (parked groups, hidden sprites, shared palettes).
 */

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "global.h"
#include "main.h"
#include "m4a.h"
#include "gba/m4a_internal.h"
#include "constants/bg_music.h"
#include "constants/fields.h"
#include "constants/mem_layout/dusclops.h"
#include "constants/mem_layout/spheal.h"
#include "constants/mem_layout/ruby.h"
#include "constants/board/ruby_states.h"
#include "constants/sprite_groups.h"
#include "constants/palette_mappings.h"
#include "constants/board/center_screen_states.h"
#include "constants/board/main_board.h"
#include "constants/board/groudon_states.h"
#include "constants/board/spheal_states.h"
#include "platform/dma.h"
#include "platform/framedraw.h"
#include "nx_platform.h"
#include "nx_table.h"
#include "nx_settings.h"
#include "fe_board.h"
#include "nx_boss_models.h"
#include "nx_classic.h"

extern const u8 gRubyBoardRampPrize_Gfx[][SIZE_OF_VRAM_RAMP_PRIZE_TILES];
extern const u8 gRubyBoardHatchCave_Gfx[][SIZE_OF_VRAM_HATCH_CAVE_TILES];
extern const u8 gEggFrameTilesGfx[][SIZE_OF_VRAM_HATCH_EGG_TILES];
extern const u8 gRubyStageCyndaquil_Gfx[][SIZE_OF_VRAM_CYNDAQUIL_TILES];
extern const s16 gWailmerAnimFrameMap[][2];
extern const u8 gSpoinkEntity_Gfx[][SIZE_OF_VRAM_SPOINK_LAUNCHER_TILES];
extern const u8 gPichuSaverTilesGfx[];
extern const u8 gMonHatchSpriteGroup5_Gfx[];
extern const u8 gPikachuSaverTilesGfx[][SIZE_OF_VRAM_PIKA_MON_TILES];
extern const u8 gDxModePikachuObjTiles[];
extern const u8 gLinooneBumperGfx[][SIZE_OF_VRAM_RUBY_LINOONE_TILES];
extern const u8 gRubyStageNuzleaf_Gfx[][SIZE_OF_VRAM_NUZLEAF_RAW_TILES];
extern const u8 gRubyChikoritaEntity[][SIZE_OF_VRAM_CHIKORITA_TILES];
extern const u8 gRubyMakuhitaGfx[][SIZE_OF_VRAM_MAKUHITA_TILES];
extern const u8 gRubyStageGulpin_Gfx[][SIZE_OF_VRAM_GULPIN_TILES];
extern const u8 gRubyBoardSharpedo_Gfx[][SIZE_OF_VRAM_SHARPEDO_TILES];
extern const u8 gLotadBumper_Gfx[][SIZE_OF_VRAM_RUBY_BUMPER_TILES];
extern const u8 gChinchouBumper_Gfx[][SIZE_OF_VRAM_RUBY_BUMPER_TILES];
extern u8 gBoardBGTileBuffer[];
extern u8 gBoardBGTileBufferAlt[];
extern const struct SpriteSetTableEntry gFieldSpriteSets[];
extern const u16 gGroudonBgSpriteBaseTileNums[];
extern const s16 gGroudonBoulderBaseSpriteIndices[];
extern const u8 gSphealNetGfx[][SIZE_OF_VRAM_SPHEAL_NET_TILES];
extern const u16 gKyogreBgSpriteBaseTileNums[];
extern u8 gKecleonSpriteGroupOrderMap[24];
extern const struct SpriteSet *gKecleonSpriteSets[33];

// Board tile rows streamed into BG3's 22 wrapped VRAM rows (all_board_setup.c,
// UpdateScrollingBackgroundTiles): board row r lives in VRAM row (r + 10) % 22
// while rows [prevScrollYTileIx, prevScrollYTileIx + 21] are loaded. BG3's
// other tiles (up to 0x10000) are the same for every camera position.
#define BOARD_TILE_ROWS 64
#define STREAMED_ROWS 22
#define STREAMED_BASE 0x8000
#define FIXED_BASE (STREAMED_BASE + STREAMED_ROWS * 0x400)
#define FIXED_SIZE (0x10000 - FIXED_BASE)
#define FIXED_TILES (FIXED_SIZE / 32)

bool8 gPortWholeBoard;
bool8 gPortSandbox;

void UpdateFrameProcess0_DefaultSpriteState_RubyBoard(void);
void UpdateRubyBoardEntityRendering(void);
void UpdateFrameProcess0_DefaultSpriteState_SapphireBoard(void);
void UpdateSapphireBoardEntityRendering(void);
void DrawCatchMonBoardSprite(void);
void UpdateEvolutionItemAnimation(void);

// Per board: the sprite groups drawn in screen space (banners, texts, shop,
// portraits), the groups shown as sprites on the 3D table (the Pokémon,
// and, until they get models, things the play depends on), and for boards
// whose entities only run near the GBA camera, the functions the sandbox pass
// replays (CaptureWholeBoardActors). A NULL actor list means every group
// that is neither screen space nor drawn by the table itself.
typedef struct
{
    const u8 *screen;
    u8 screenCount;
    const u8 *actors;
    u8 actorCount;
    void (*sprites)(void);
    void (*entities)(void);
} BoardSprites;

// Not 3, 4 and 5, the ball saver's Latios, its arm and its banner: they
// carry the ball to the launcher, so they fly over the table, the banner
// lying on it under them (BallSaverAnimation places them with the ball,
// the GBA camera held at the bottom).
static const u8 sRubyScreen[] = {0, 1, 2, 6, 7, 8, 9, 15, 16, 17, 18, 19, 20, 21, 22, 26,
                                 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 80};
static const u8 sSapphireScreen[] = {0, 1, 2, 6, 7, 8, 9, 12, 13, 14, 15, 16, 17, 18, 19, 23,
                                     29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 84};
static const u8 sSapphireActors[] = {3, 4, 5, 24, 26, SG_SAPPHIRE_ZIGZAGOON_TRAIL_FX, 42,
                                     // The effects the two boards share.
                                     SG_SAPPHIRE_TILE_BREAK_FX, SG_SAPPHIRE_CENTER_HOLE_GRAVITY_FX, SG_SAPPHIRE_28,
                                     SG_SAPPHIRE_JIRACHI_STAR_TRAIL_FX_0, SG_SAPPHIRE_JIRACHI_STAR_TRAIL_FX_1,
                                     SG_SAPPHIRE_JIRACHI_STAR_TRAIL_FX_2, SG_SAPPHIRE_JIRACHI_STAR_TRAIL_FX_3,
                                     SG_SAPPHIRE_CATCH_CUTSCENE_BALL_ABSORB_MON_FX, SG_SAPPHIRE_EVO_ITEM,
                                     SG_SAPPHIRE_BALL_UPGRADE_FX, SG_SAPPHIRE_INITIAL_LOCATION_SELECTED_FX,
                                     SG_SAPPHIRE_CATCH_BURST_LIGHTNING_STRIKE_FX, SG_SAPPHIRE_CATCH_BURST_TILE_FLASH_FX,
                                     SG_SAPPHIRE_PANEL_ELECTRIFY_FX, SG_SAPPHIRE_PIKA_KICKBACK_LAUNCH_FX,
                                     SG_SAPPHIRE_COINS_COLLECTED, SG_SAPPHIRE_EVO_ITEM_SPAWN_FX,
                                     47, 48, 49, 50, 51, 52, 53, 55, 56, 57, 58, 59, 60, 61, 62,
                                     63, 64, 65, 66, 67, 68, 69, 70, 72, 75, SG_SAPPHIRE_MART_ELECTRICAL_GATE_FX, 86};
// Bonus boards: banners and the legendary catch texts and portrait.
static const u8 sBonusScreen[] = {0, 1, 2, 5, 6};
static const u8 sLegendaryScreen[] = {0, 1, 2, 5, 6, 7, 8, 9, 10};
static const u8 sSphealScreen[] = {0, 1, 2, 5, 6, 7, 8, 9, 10};

static const BoardSprites sBoardSprites[] = {
    [FIELD_RUBY] = {sRubyScreen, ARRAY_COUNT(sRubyScreen), NULL, 0, UpdateFrameProcess0_DefaultSpriteState_RubyBoard,
                    UpdateRubyBoardEntityRendering},
    [FIELD_SAPPHIRE] = {sSapphireScreen, ARRAY_COUNT(sSapphireScreen), sSapphireActors,
                        ARRAY_COUNT(sSapphireActors), UpdateFrameProcess0_DefaultSpriteState_SapphireBoard,
                        UpdateSapphireBoardEntityRendering},
    [FIELD_DUSCLOPS] = {sBonusScreen, ARRAY_COUNT(sBonusScreen)},
    [FIELD_KECLEON] = {sBonusScreen, ARRAY_COUNT(sBonusScreen)},
    [FIELD_KYOGRE] = {sLegendaryScreen, ARRAY_COUNT(sLegendaryScreen)},
    [FIELD_GROUDON] = {sLegendaryScreen, ARRAY_COUNT(sLegendaryScreen)},
    [FIELD_RAYQUAZA] = {sLegendaryScreen, ARRAY_COUNT(sLegendaryScreen)},
    [FIELD_SPHEAL] = {sSphealScreen, ARRAY_COUNT(sSphealScreen)},
};

static bool8 InList(const u8 *list, int count, int value);
static const BoardSprites *CurrentBoardSprites(void);

// Groups shown in the GBA screen's space (overlay), not on the board. The
// main boards' portrait (the display in the middle of the table) is on the
// board, except while the shop or the "was caught" banner shows it in the
// screen.
// The portrait's window on the board (UpdatePortraitSpritePositions: the
// picture rests at 96, 300; 48 x 32).
#define PORTRAIT_WINDOW_X 96
#define PORTRAIT_WINDOW_Y 300

static bool8 PortraitGroup(int group)
{
    int k;

    if (gMain.selectedField < MAIN_FIELD_COUNT)
        for (k = FIELD_SG_MAIN_BOARD_PORTRAIT_BORDERS; k <= FIELD_SG_PORTRAIT1; k++)
            if (gMain.fieldSpriteGroups[k] == &gMain.spriteGroups[group])
                return TRUE;
    return FALSE;
}

static bool8 ScreenGroup(int group)
{
    // The "was caught" banner (catch and evolution) shows the Pokémon's
    // picture over its black band: on the GBA the display's sprites sit above
    // BG0 there, so they go with the banner into the screen overlay.
    // The zone change's question too, while the frontend asks it anew.
    if (PortraitGroup(group))
        return gCurrentPinballGame->portraitDisplayState == PORTRAIT_DISPLAY_MODE_SHOP
               || gCurrentPinballGame->activeFxType == FX_MON_WAS_CAUGHT_CUTSCENE
               || (gCurrentPinballGame->boardState == MAIN_BOARD_STATE_TRAVEL_MODE
                   && gCurrentPinballGame->boardSubState == TRAVEL_SUBSTATE_CONFIRMATION_AND_TRAVEL_CUTSCENE
                   && gCurrentPinballGame->modeAnimTimer >= 145 && NxFrontend_BoardHidesScreen());
    return InList(CurrentBoardSprites()->screen, CurrentBoardSprites()->screenCount, group);
}

static const BoardSprites *CurrentBoardSprites(void)
{
    return &sBoardSprites[gMain.selectedField < ARRAY_COUNT(sBoardSprites) ? gMain.selectedField : 0];
}

static bool8 InList(const u8 *list, int count, int value);

// Groups the 3D table draws itself: the ball (and on the main boards its
// trails and the flippers), whatever the board calls them.
static bool8 TableDrawsGroup(int group)
{
    const struct SpriteGroup *g = &gMain.spriteGroups[group];
    bool8 main = gMain.selectedField < MAIN_FIELD_COUNT;
    int i;

    if (gMain.selectedField == FIELD_RAYQUAZA)
    {
        // The wider 3D view exposes parked sprites outside the GBA window.
        // The standing sprite already casts a shadow on the rooftop.
        if (group == SG_RAYQUAZA_ENTITY_SHADOW_FX
            || (group == SG_RAYQUAZA_ENTITY_ROAR_HEAD_EXTENSION && !g->baseX && !g->baseY)
            || (group == SG_RAYQUAZA_ENTITY_BOUNCING && gCurrentPinballGame->bossPositionY <= -768))
            return TRUE;
    }
    if (gMain.selectedField == FIELD_DUSCLOPS && group == SG_DUSCLOPS_PHASING_FX)
        return TRUE; // Applied to the boss tiles in MaskDusclops.
    // Kecleon reorders these slots by depth every frame. The sign
    // and boulder have solid geometry, and the renderer supplies the ball.
    if (gMain.selectedField == FIELD_KECLEON)
        return group == gKecleonSpriteGroupOrderMap[SG_KECLEON_BALL]
               || group == gKecleonSpriteGroupOrderMap[16] || group == gKecleonSpriteGroupOrderMap[17]
               || group == SG_BONUS_BOARD_LEFT_FLIPPER || group == SG_BONUS_BOARD_RIGHT_FLIPPER;
    for (i = 0; i < (main ? 3 : 1); i++)
        if (gMain.fieldSpriteGroups[i] == g)
            return TRUE;
    if (main)
        return group == SG_MAIN_BOARD_LEFT_FLIPPER || group == SG_MAIN_BOARD_RIGHT_FLIPPER;
    return group == SG_BONUS_BOARD_LEFT_FLIPPER || group == SG_BONUS_BOARD_RIGHT_FLIPPER;
}

static NxBoardFrame sBoardFrame;
static NxTableState sTable;
static bool sBoardShown;

// The 3D table draws the boards it knows; renderer.txt "board" picks the
// flat split-table experiment (M1) instead.
// The board's fade-in (FadeInScreen, the last step of its setup) lightens
// the whole picture from white.
static bool8 BoardFadingIn(void)
{
    return gMain.subState == 0 && (REG_BLDCNT & (3 << 6)) == BLDCNT_EFFECT_LIGHTEN
           && !(REG_DISPCNT & DISPCNT_FORCED_BLANK);
}

static bool8 BoardRendererActive(void)
{
    return gMain.mainState == STATE_GAME_MAIN && (gMain.subState == 1 || BoardFadingIn())
           && gMain.selectedField <= FIELD_SPHEAL;
}

// BG3 for the whole board (the main boards). The board's lights are tiles
// the game copies into BG3's tile memory every frame (Update*BoardAnimations,
// ruby_board_indicators.c and sapphire_board_indicators.c: arrows, lane and
// mode lights, digits, coin meter, hole indicators, the SAVER sign, the
// slingshots...), each copy gated by the GBA camera (hudSpriteBaseY): a light
// is drawn only while its board row is in the streamed window, and its tiles
// go to the VRAM row that board row has there. Several bands are looser than
// the GBA screen: the copy then lands in a streamed row holding another board
// row, harmless on the GBA, whose 22-row window is taller than its screen.
//
// The camera sweep: just before the frame's real call, from the same state,
// the drawing runs again in the sandbox for a few camera rows (sSweepCameras)
// that between them show the whole board. Each copy into the streamed rows
// goes to the board row the window of that camera has in that VRAM row, and
// is kept only when that board row is one this camera owns: one it shows on
// the GBA screen, the camera chosen for it being the one that shows it the
// furthest from the screen's edges (sRowOwner). Copies into BG3's other tiles
// (the slingshots, part of the SAVER sign) go to a copy of those tiles;
// everything else (sprite tiles and palettes, OAM, sounds, rumble) is dropped,
// and the state is put back after each camera. The table draws BG3's rows from
// this, never from VRAM: each row as the game draws it with its camera there,
// on this frame, from the frame's own state.
static u8 sSweepRows[BOARD_TILE_ROWS][0x400];
static u32 sSweepRowGen[BOARD_TILE_ROWS];
static u32 sSweepGen = 1;
static u8 sSweepFixed[FIXED_SIZE];
static u32 sSweepFixedMask[FIXED_TILES / 32];
static u32 sSweepFrame = ~0u;
static u8 sSweepField = 0xFF;
static u8 sFrameVram[VRAM_SIZE];

// The cameras (hudSpriteBaseY, the GBA screen's top board row in pixels; at
// rest the streamed window starts at its tile row), from the top to the
// lowest the GBA camera rests at (272 on both boards): every board row the
// GBA camera shows is shown by one of them at least four tile rows from the
// screen's edges, apart from the rows only the top or bottom camera shows.
// The game's bands draw every light the same for any camera showing it two
// or more tile rows inside the screen (PINBALL_BG_AUDIT); closer to the edges
// some are not drawn yet. Rows below the lowest camera's screen keep their art.
static const s16 sSweepCameras[] = {0, 96, 192, 272};
#define SWEEP_CAMERAS ARRAY_COUNT(sSweepCameras)
static s8 sRowOwner[BOARD_TILE_ROWS];

// Where a sandboxed copy lands.
typedef struct
{
    s16 windowFirst;       // the streamed window's first board row
    s16 ownFirst, ownLast; // the board rows taken from this camera
    u8 (*rows)[0x400];     // the board rows
    u32 *rowGen;           // rows filled from the pristine art this sweep (NULL: all are)
    u8 *fixed;             // BG3's other tiles
    u32 *fixedMask;        // their tiles written this sweep
    u32 dropped;           // copies across the window's wrap or an owned edge
} SweepTarget;
static SweepTarget sTarget;

static const u8 *PristineRow(int r)
{
    return r < 32 ? &gBoardBGTileBuffer[r * 0x400] : &gBoardBGTileBufferAlt[(r - 32) * 0x400];
}

static int VisibleFirst(int camera)
{
    return camera / 8;
}

static int VisibleLast(int camera)
{
    int last = (camera + DISPLAY_HEIGHT - 1) / 8;
    return last < BOARD_TILE_ROWS ? last : BOARD_TILE_ROWS - 1;
}

static void AssignRowOwners(void)
{
    static bool8 done;

    if (done)
        return;
    done = TRUE;
    for (int r = 0; r < BOARD_TILE_ROWS; r++)
    {
        int best = -1, margin = -1;

        for (unsigned i = 0; i < SWEEP_CAMERAS; i++)
        {
            int top = r - VisibleFirst(sSweepCameras[i]), bottom = VisibleLast(sSweepCameras[i]) - r;
            int m = top < bottom ? top : bottom;

            if (top >= 0 && bottom >= 0 && m > margin)
                best = i, margin = m;
        }
        sRowOwner[r] = best;
    }
}

static void *SweepRedirect(void *dst, u32 bytes)
{
    uintptr_t off = (uintptr_t)dst - (uintptr_t)VRAM_;

    if ((uintptr_t)dst < (uintptr_t)VRAM_ || off >= 0x10000 || bytes == 0 || off + bytes > 0x10000)
        return NULL;
    if (off >= STREAMED_BASE && off < FIXED_BASE)
    {
        unsigned slot = (off - STREAMED_BASE) / 0x400, last = (off - STREAMED_BASE + bytes - 1) / 0x400;
        int first = sTarget.windowFirst;
        int row = first + ((int)slot - (first + 10) % STREAMED_ROWS + STREAMED_ROWS) % STREAMED_ROWS;
        int lastRow = row + (int)(last - slot);

        if (last >= STREAMED_ROWS || lastRow >= first + STREAMED_ROWS)
        {
            sTarget.dropped++;
            return NULL;
        }
        if (row < sTarget.ownFirst || lastRow > sTarget.ownLast)
        {
            if (lastRow >= sTarget.ownFirst && row <= sTarget.ownLast)
                sTarget.dropped++;
            return NULL;
        }
        for (int r = row; r <= lastRow; r++)
            if (sTarget.rowGen != NULL && sTarget.rowGen[r] != sSweepGen)
            {
                memcpy(sTarget.rows[r], PristineRow(r), 0x400);
                sTarget.rowGen[r] = sSweepGen;
            }
        return sTarget.rows[row] + (off & 0x3FF);
    }
    if (off >= FIXED_BASE)
    {
        for (unsigned t = (off - FIXED_BASE) / 32; t <= (off - FIXED_BASE + bytes - 1) / 32; t++)
            if (!(sTarget.fixedMask[t / 32] & (1u << (t % 32))))
            {
                memcpy(sTarget.fixed + t * 32, VRAM_ + FIXED_BASE + t * 32, 32);
                sTarget.fixedMask[t / 32] |= 1u << (t % 32);
            }
        return sTarget.fixed + (off - FIXED_BASE);
    }
    return NULL;
}

// The board row as the sweep left it this frame.
static const u8 *SweepRow(int r)
{
    return sSweepRowGen[r] == sSweepGen ? sSweepRows[r] : PristineRow(r);
}

// The state put back after each camera: the board's (the drawing's timers
// and lights) and its sprite groups' switches (the ball upgrade's effect);
// nothing else in gMain is written there (PINBALL_BG_AUDIT checks it).
static struct PinballGame sSweepGame;
static bool8 sSweepGroupActive[NUM_SPRITE_GROUPS];
static int sSweepAudit = -1;

static void SweepCamera(void (*animate)(void), int camera)
{
    static struct Main before;

    if (sSweepAudit)
        memcpy(&before, &gMain, sizeof(before));
    sTarget.windowFirst = camera / 8;
    gCurrentPinballGame->hudSpriteBaseY = camera;
    animate();
    memcpy(gCurrentPinballGame, &sSweepGame, sizeof(sSweepGame));
    for (int i = 0; i < NUM_SPRITE_GROUPS; i++)
        gMain.spriteGroups[i].active = sSweepGroupActive[i];
    if (sSweepAudit && memcmp(&before, &gMain, sizeof(before)))
        NxLog_Write(NX_LOG_ERROR, "bg sweep: the drawing changed gMain (camera %d)", camera);
}

static void AuditSweep(void (*animate)(void));

static void SweepBoardAnimations(void (*animate)(void))
{
    AssignRowOwners();
    if (sSweepAudit < 0)
        sSweepAudit = getenv("PINBALL_BG_AUDIT") != NULL;
    memcpy(&sSweepGame, gCurrentPinballGame, sizeof(sSweepGame));
    for (int i = 0; i < NUM_SPRITE_GROUPS; i++)
        sSweepGroupActive[i] = gMain.spriteGroups[i].active;
    sSweepGen++;
    sSweepFrame = NxPlatform_FrameCount();
    sSweepField = gMain.selectedField;
    memset(sSweepFixedMask, 0, sizeof(sSweepFixedMask));
    sTarget.rows = sSweepRows;
    sTarget.rowGen = sSweepRowGen;
    sTarget.fixed = sSweepFixed;
    sTarget.fixedMask = sSweepFixedMask;
    gPortSandbox = TRUE;
    gPortSandboxRedirect = SweepRedirect;
    for (unsigned i = 0; i < SWEEP_CAMERAS; i++)
    {
        int r = 0;

        while (r < BOARD_TILE_ROWS && sRowOwner[r] != (int)i)
            r++;
        sTarget.ownFirst = r;
        while (r < BOARD_TILE_ROWS && sRowOwner[r] == (int)i)
            r++;
        sTarget.ownLast = r - 1;
        SweepCamera(animate, sSweepCameras[i]);
    }
    if (sSweepAudit)
        AuditSweep(animate);
    gPortSandboxRedirect = NULL;
    gPortSandbox = FALSE;
}

void __real_UpdateRubyBoardAnimations(void);
void __real_UpdateSapphireBoardAnimations(void);

// The game's calls (from the board's entity pass and the pause), wrapped by
// the linker (Makefile): the sweep, then the real drawing from the same state.
// PINBALL_BG_TIME=1 (debug): the sweep's cost, logged every 600 frames.
static void TimedSweep(void (*animate)(void))
{
    static int enabled = -1;
    static double total, worst;
    static unsigned count;
    struct timespec t0, t1;

    if (enabled < 0)
        enabled = getenv("PINBALL_BG_TIME") != NULL;
    if (!enabled)
    {
        SweepBoardAnimations(animate);
        return;
    }
    clock_gettime(CLOCK_MONOTONIC, &t0);
    SweepBoardAnimations(animate);
    clock_gettime(CLOCK_MONOTONIC, &t1);
    double us = (t1.tv_sec - t0.tv_sec) * 1e6 + (t1.tv_nsec - t0.tv_nsec) / 1e3;
    total += us, count++;
    worst = us > worst ? us : worst;
    if (count % 600 == 0)
        NxLog_Write(NX_LOG_INFO, "bg sweep: %.2f us average, %.2f us worst over %u calls", total / count, worst, count);
}

// BG3's other tiles the frame's own call drew as the sweep did: VRAM is
// right for them from here on (code later in the frame may change them).
// Those left are the ones the GBA camera's bands kept the call from drawing.
static void SettleSweptTiles(void)
{
    for (unsigned t = 0; t < FIXED_TILES; t++)
        if ((sSweepFixedMask[t / 32] & (1u << (t % 32)))
            && memcmp(sSweepFixed + t * 32, VRAM_ + FIXED_BASE + t * 32, 32) == 0)
            sSweepFixedMask[t / 32] &= ~(1u << (t % 32));
}

void __wrap_UpdateRubyBoardAnimations(void)
{
    if (gPortSandbox)
    {
        __real_UpdateRubyBoardAnimations();
        return;
    }
    TimedSweep(__real_UpdateRubyBoardAnimations);
    __real_UpdateRubyBoardAnimations();
    SettleSweptTiles();
}

void __wrap_UpdateSapphireBoardAnimations(void)
{
    if (gPortSandbox)
    {
        __real_UpdateSapphireBoardAnimations();
        return;
    }
    TimedSweep(__real_UpdateSapphireBoardAnimations);
    __real_UpdateSapphireBoardAnimations();
    SettleSweptTiles();
}

// PINBALL_BG_AUDIT=1 (debug): every camera row the GBA can have, each board
// row it shows compared with the sweep's; logged by the margin (tile rows from
// the screen's nearer edge) the row had there.
static u8 sAuditRows[BOARD_TILE_ROWS][0x400];
static u8 sAuditFixed[FIXED_SIZE];
static u32 sAuditFixedMask[FIXED_TILES / 32];
static u32 sAuditRowMismatch[12], sAuditRowCompared[12], sAuditFixedMismatch, sAuditLogged;
static u32 sAuditByRow[BOARD_TILE_ROWS], sAuditTilesByRow[BOARD_TILE_ROWS];
static s16 sAuditCamMin[BOARD_TILE_ROWS] = {[0 ... BOARD_TILE_ROWS - 1] = 999}, sAuditCamMax[BOARD_TILE_ROWS];

static void AuditSweep(void (*animate)(void))
{
    SweepTarget saved = sTarget;
    static int camMin = 9999, camMax = -9999, scrollMin = 9999, scrollMax = -9999;

    camMin = sSweepGame.hudSpriteBaseY < camMin ? sSweepGame.hudSpriteBaseY : camMin;
    camMax = sSweepGame.hudSpriteBaseY > camMax ? sSweepGame.hudSpriteBaseY : camMax;
    scrollMin = gMain.bgOffsets[3].yOffset < scrollMin ? gMain.bgOffsets[3].yOffset : scrollMin;
    scrollMax = gMain.bgOffsets[3].yOffset > scrollMax ? gMain.bgOffsets[3].yOffset : scrollMax;
    if (NxPlatform_FrameCount() % 300 == 0)
        NxLog_Write(NX_LOG_INFO, "bg audit: camera %d..%d, BG3 scroll %d..%d", camMin, camMax, scrollMin, scrollMax);

    sTarget.rows = sAuditRows;
    sTarget.rowGen = NULL;
    sTarget.fixed = sAuditFixed;
    sTarget.fixedMask = sAuditFixedMask;
    for (int camera = 0; camera <= 280; camera++)
    {
        for (int r = 0; r < BOARD_TILE_ROWS; r++)
            memcpy(sAuditRows[r], PristineRow(r), 0x400);
        memset(sAuditFixedMask, 0, sizeof(sAuditFixedMask));
        sTarget.ownFirst = VisibleFirst(camera);
        sTarget.ownLast = VisibleLast(camera);
        SweepCamera(animate, camera);
        for (int r = sTarget.ownFirst; r <= sTarget.ownLast; r++)
        {
            int top = r - sTarget.ownFirst, bottom = sTarget.ownLast - r, m = top < bottom ? top : bottom;
            const u8 *mine = SweepRow(r);

            m = m < 11 ? m : 11;
            sAuditRowCompared[m]++;
            if (memcmp(mine, sAuditRows[r], 0x400) == 0)
                continue;
            sAuditRowMismatch[m]++;
            u32 tiles = 0;
            for (int t = 0; t < 32; t++)
                tiles |= (u32)(memcmp(mine + t * 32, sAuditRows[r] + t * 32, 32) != 0) << t;
            sAuditByRow[r]++;
            sAuditTilesByRow[r] |= tiles;
            sAuditCamMin[r] = camera < sAuditCamMin[r] ? camera : sAuditCamMin[r];
            sAuditCamMax[r] = camera > sAuditCamMax[r] ? camera : sAuditCamMax[r];
            if (m >= 7 && sAuditLogged++ < 40)
            {
                NxLog_Write(NX_LOG_INFO, "bg audit: frame %lu camera %d row %d margin %d tiles %08x",
                            (unsigned long)NxPlatform_FrameCount(), camera, r, m, (unsigned)tiles);
            }
        }
        // BG3's other tiles: the same whichever camera writes them.
        for (unsigned t = 0; t < FIXED_TILES; t++)
            if ((sAuditFixedMask[t / 32] & sSweepFixedMask[t / 32] & (1u << (t % 32)))
                && memcmp(sAuditFixed + t * 32, sSweepFixed + t * 32, 32))
                sAuditFixedMismatch++;
    }
    sTarget = saved;
    if (NxPlatform_FrameCount() % 300 == 0)
    {
        char line[256];
        int n = 0;
        for (int m = 0; m < 12; m++)
            n += snprintf(line + n, sizeof(line) - n, " %u/%u", (unsigned)sAuditRowMismatch[m], (unsigned)sAuditRowCompared[m]);
        NxLog_Write(NX_LOG_INFO, "bg audit: mismatched/compared rows by margin 0..11+:%s; fixed tiles %u; dropped %u", line,
                    (unsigned)sAuditFixedMismatch, (unsigned)sTarget.dropped);
        for (int r = 0; r < BOARD_TILE_ROWS; r++)
            if (sAuditByRow[r])
                NxLog_Write(NX_LOG_INFO, "bg audit: row %d: %u mismatches, cameras %d..%d, tiles %08x", r,
                            (unsigned)sAuditByRow[r], sAuditCamMin[r], sAuditCamMax[r], (unsigned)sAuditTilesByRow[r]);
    }
}

// BG3's tiles other than the streamed rows, as the sweep drew them: VRAM
// itself unless the GBA camera's bands kept the frame from drawing some
// (SettleSweptTiles), and these still differ there.
static const u8 *SweepVram(void)
{
    bool8 differs = FALSE;

    for (unsigned t = 0; t < FIXED_TILES && !differs; t++)
        if (sSweepFixedMask[t / 32] & (1u << (t % 32)))
            differs = memcmp(sSweepFixed + t * 32, VRAM_ + FIXED_BASE + t * 32, 32) != 0;
    if (!differs)
        return VRAM_;
    memcpy(sFrameVram, VRAM_, VRAM_SIZE);
    for (unsigned t = 0; t < FIXED_TILES; t++)
        if (sSweepFixedMask[t / 32] & (1u << (t % 32)))
            memcpy(sFrameVram + FIXED_BASE + t * 32, sSweepFixed + t * 32, 32);
    return sFrameVram;
}

// PINBALL_BG_CHECK=1 (debug): the sweep's rows against VRAM's where the GBA
// screen shows them (two tile rows inside its edges, as the audit finds
// the game's own bands need) with the camera at rest; which tiles of each
// board row ever differ from the pristine art.
static void CheckSweep(void)
{
    static int enabled = -1;
    static u32 frames, rows, rowMismatches, fixedFrames, fixedMismatches, everDiffers[2][BOARD_TILE_ROWS];
    static u32 mismatchTiles[BOARD_TILE_ROWS];
    int scroll = gMain.bgOffsets[3].yOffset, first = gCurrentPinballGame->prevScrollYTileIx;

    if (enabled < 0)
        enabled = getenv("PINBALL_BG_CHECK") != NULL;
    if (!enabled || sSweepField != gMain.selectedField || gMain.selectedField >= MAIN_FIELD_COUNT)
        return;
    for (int r = 0; r < BOARD_TILE_ROWS; r++)
        for (int t = 0; t < 32; t++)
            if (memcmp(SweepRow(r) + t * 32, PristineRow(r) + t * 32, 32))
                everDiffers[gMain.selectedField][r] |= 1u << t;
    if (scroll >= 0 && scroll / 8 == first && gCurrentPinballGame->hudSpriteBaseY == scroll
        && sSweepFrame == NxPlatform_FrameCount() && !(gMain.modeChangeFlags & MODE_CHANGE_PAUSE))
    {
        frames++;
        for (int r = VisibleFirst(scroll) + 2; r <= VisibleLast(scroll) - 2; r++)
        {
            const u8 *vram = VRAM_ + STREAMED_BASE + ((r + 10) % STREAMED_ROWS) * 0x400;

            rows++;
            for (int t = 0; t < 32; t++)
                if (memcmp(vram + t * 32, SweepRow(r) + t * 32, 32))
                    mismatchTiles[r] |= 1u << t;
            if (memcmp(vram, SweepRow(r), 0x400) && rowMismatches++ < 20)
                NxLog_Write(NX_LOG_INFO, "bg check: frame %lu camera %d row %d differs from VRAM",
                            (unsigned long)NxPlatform_FrameCount(), scroll, r);
        }
        if (scroll >= 216)
        {
            fixedFrames++;
            for (unsigned t = 0; t < FIXED_TILES; t++)
                if ((sSweepFixedMask[t / 32] & (1u << (t % 32)))
                    && memcmp(sSweepFixed + t * 32, VRAM_ + FIXED_BASE + t * 32, 32) && fixedMismatches++ < 20)
                    NxLog_Write(NX_LOG_INFO, "bg check: frame %lu fixed tile %u differs from VRAM",
                                (unsigned long)NxPlatform_FrameCount(), t);
        }
    }
    if (NxPlatform_FrameCount() % 300 == 0)
    {
        NxLog_Write(NX_LOG_INFO, "bg check: %u frames at rest, %u/%u rows differ from VRAM; %u frames low, %u fixed tiles differ",
                    (unsigned)frames, (unsigned)rowMismatches, (unsigned)rows, (unsigned)fixedFrames, (unsigned)fixedMismatches);
        for (int r = 0; r < BOARD_TILE_ROWS; r++)
            if (mismatchTiles[r])
                NxLog_Write(NX_LOG_INFO, "bg check: row %d differs from VRAM in tiles %08x", r, (unsigned)mismatchTiles[r]);
        for (int r = 0; r < BOARD_TILE_ROWS; r++)
            if (everDiffers[gMain.selectedField][r])
                NxLog_Write(NX_LOG_INFO, "bg check: field %d row %d tiles drawn %08x", gMain.selectedField, r,
                            (unsigned)everDiffers[gMain.selectedField][r]);
    }
}

static void FillBoardFrame(void)
{
    NxBoardFrame *f = &sBoardFrame;
    const struct SpriteSetTableEntry *sets = &gFieldSpriteSets[gMain.selectedField];
    int r, i, j;

    f->entered = !sBoardShown;
    f->vram = VRAM_;
    f->palette = (const u16 *)PLTT;
    f->oam = (const u16 *)OAM;
    f->bgControl[0] = REG_BG0CNT;
    f->bgControl[1] = REG_BG1CNT;
    f->bgControl[2] = REG_BG2CNT;
    f->bgControl[3] = REG_BG3CNT;
    {
        // The frame's per-line register copies (the timeline pass has run).
        unsigned stride, size, line;
        const u8 *regs = GbaRender_LineRegs(&stride, &size);
        FeBoardClock clock;
        bool8 newClock = NxFrontend_BoardClock(&clock);

        for (line = 0; line < 160; line++)
        {
            const u16 *r = (const u16 *)(regs + line * stride);
            f->bg0Scroll[line][0] = r[REG_OFFSET_BG0HOFS / 2];
            f->bg0Scroll[line][1] = r[REG_OFFSET_BG0VOFS / 2];
            f->bg0Alpha[line] = 16;
            f->bg0Fade[line] = 0;
            if ((r[REG_OFFSET_BLDCNT / 2] & (BLDCNT_TGT1_BG0 | BLDCNT_TGT1_OBJ)) == BLDCNT_TGT1_BG0
                && ((r[REG_OFFSET_BLDCNT / 2] & (3 << 6)) == BLDCNT_EFFECT_LIGHTEN
                    || (r[REG_OFFSET_BLDCNT / 2] & (3 << 6)) == BLDCNT_EFFECT_DARKEN))
            {
                int amount = (r[REG_OFFSET_BLDY / 2] & 31) > 16 ? 16 : r[REG_OFFSET_BLDY / 2] & 31;
                f->bg0Fade[line] = (r[REG_OFFSET_BLDCNT / 2] & (3 << 6)) == BLDCNT_EFFECT_LIGHTEN ? amount : -amount;
            }
            if ((r[REG_OFFSET_BLDCNT / 2] & (BLDCNT_TGT1_BG0 | (3 << 6))) == (BLDCNT_TGT1_BG0 | BLDCNT_EFFECT_BLEND)
                && (r[REG_OFFSET_BLDALPHA / 2] & 31) < 16)
                f->bg0Alpha[line] = r[REG_OFFSET_BLDALPHA / 2] & 31;
            // The mode's countdown (BG0's rows 11 and 12): the frontend's own.
            if (newClock && ((line + f->bg0Scroll[line][1]) & 255) / 8 - 11 < 2)
                f->bg0Alpha[line] = 0;
        }
    }
    f->dispControl = REG_DISPCNT;
    // These bonus stages have complete tilemaps in VRAM.
    f->streamedTiles = (gMain.selectedField == FIELD_KECLEON || gMain.selectedField == FIELD_DUSCLOPS
                        || gMain.selectedField == FIELD_KYOGRE || gMain.selectedField == FIELD_GROUDON
                        || gMain.selectedField == FIELD_RAYQUAZA || gMain.selectedField == FIELD_SPHEAL) ? 0 : STREAMED_ROWS * 32;
    // The main boards' BG3 rows and tiles as the camera sweep drew them
    // (SweepBoardAnimations); the pristine art before it first runs on a board.
    if (f->entered && sSweepFrame != NxPlatform_FrameCount())
    {
        sSweepGen++;
        memset(sSweepFixedMask, 0, sizeof(sSweepFixedMask));
    }
    for (r = 0; r < BOARD_TILE_ROWS; r++)
    {
        f->rowTiles[r] = !f->streamedTiles ? NULL : sSweepField == gMain.selectedField ? SweepRow(r) : PristineRow(r);
        // The art as the board's setup left it, every lamp off: the game
        // only ever copies from these buffers.
        f->plainRows[r] = !f->streamedTiles ? NULL : PristineRow(r);
    }
    if (f->streamedTiles && sSweepField == gMain.selectedField)
        f->vram = SweepVram();
    CheckSweep();
    // The OAM the frame shows (f->oam) is the one the game copied at the last
    // frame boundary (DefaultMainCallback copies its buffer after this), in
    // step with the HUD layer's scroll: a frame older than the groups, whose
    // slots move whenever a group before them comes or goes. The slots that
    // go with it are the ones the groups had then (with this frame's, the
    // frame a banner's group came in showed the display's picture, then in
    // the banner's slots, over the screen).
    {
        static bool8 slots[128]; // the screen groups' slots at the last frame

        if (!f->entered)
            memcpy(f->screenSprite, slots, sizeof(f->screenSprite));
        memset(slots, 0, sizeof(slots));
        for (i = 0; i < sets->numSpriteSets && i < NUM_SPRITE_GROUPS; i++)
        {
            const struct SpriteGroup *group = &gMain.spriteGroups[i];

            if (!group->active || !ScreenGroup(i))
                continue;
            for (j = 0; j < sets->spriteSets[i]->count && j < MAX_SPRITES_IN_GROUP; j++)
            {
                u16 slot = group->oam[j].oamId;
                if (slot < 128)
                    slots[slot] = TRUE;
            }
        }
        if (f->entered)
            memcpy(f->screenSprite, slots, sizeof(f->screenSprite));
    }
}

static bool8 InList(const u8 *list, int count, int value)
{
    int i;

    for (i = 0; i < count; i++)
        if (list[i] == value)
            return TRUE;
    return FALSE;
}

// The game hides a group by parking it off the GBA screen at a fixed screen
// position (baseY 160/172/180/190/200/-60, baseX 240), not at a board position:
// in board space that would put it somewhere on the table. A group drawn at
// its board position can be at one of those values for some camera rows
// (Sharpedo at baseY 174 - camera): one that is where it was last seen
// unparked is not parked.
static bool8 GroupParked(int index, const struct SpriteGroup *group, int camX, int camY)
{
    // The kickback Pikachus: the free side's is parked 200 below the GBA
    // screen, where the other one stands when the GBA camera is at 180.
    if (gMain.selectedField < MAIN_FIELD_COUNT)
        for (int side = 0; side < 2; side++)
            if (group == gMain.fieldSpriteGroups[FIELD_SG_PIKACHU_KICKBACK + side])
                return !gCurrentPinballGame->kickbackOccupied[side];

    static s16 lastX[NUM_SPRITE_GROUPS], lastY[NUM_SPRITE_GROUPS];
    static bool8 seen[NUM_SPRITE_GROUPS];
    static u8 seenField = 0xFF;
    int x = group->baseX + camX, y = group->baseY + camY;
    bool8 parking;

    if (seenField != gMain.selectedField)
    {
        memset(seen, 0, sizeof(seen));
        seenField = gMain.selectedField;
    }
    switch (group->baseY)
    {
    case 160:
    case 172: // the portrait's borders, 8 above the portrait parked at 180
    case 180:
    case 190:
    case 200:
    case -60:
        parking = TRUE;
        break;
    default:
        parking = group->baseX == 240;
        break;
    }
    if (!parking)
    {
        lastX[index] = x;
        lastY[index] = y;
        seen[index] = TRUE;
        return FALSE;
    }
    return !(seen[index] && lastX[index] == x && lastY[index] == y);
}

// Whether the board's top layer (BG1) paints over a quarter or more of a
// board rectangle: tiles other than its commonest (blank) one.
static bool8 TopLayerCovers(int x0, int y0, int x1, int y1)
{
    const u16 *map = (const u16 *)(VRAM_ + ((REG_BG1CNT >> 8) & 31) * 0x800);
    static u16 blank;
    static u32 blankFrame = ~0u;
    int covered = 0, total = 0, tx, ty;

    if (blankFrame != NxPlatform_FrameCount())
    {
        // The commonest tile entry: most of the layer is empty.
        static u16 counts[1024];
        int best = 0, k;
        memset(counts, 0, sizeof(counts));
        for (k = 0; k < 2048; k++)
            counts[map[k] & 1023]++;
        for (k = 0; k < 1024; k++)
            if (counts[k] > counts[best])
                best = k;
        blank = best;
        blankFrame = NxPlatform_FrameCount();
    }
    for (ty = y0 / 8; ty <= (y1 - 1) / 8; ty++)
        for (tx = x0 / 8; tx <= (x1 - 1) / 8; tx++)
        {
            if (tx < 0 || tx >= 32 || ty < 0 || ty >= 64)
                continue;
            total++;
            covered += (map[(ty / 32) * 1024 + (ty % 32) * 32 + tx] & 1023) != blank;
        }
    return total > 0 && covered * 4 >= total;
}

// Board-space sprite groups as actors: anchored at the group's position on
// the board (its 16-bit base plus the camera), each sprite where the group's
// template puts it. Sprites the game moved away to hide them (OAM no longer
// at base + offset) are left out.
// The table actor drawn for Spoink this frame (SplitSharedPalette), or -1.
static int sSpoinkActor;

// Spoink's group: always at its board position (DrawSpoinkSprite), which
// can be a parking row's screen position when the camera is at the bottom.
static int SpoinkGroup(void)
{
    if (gMain.selectedField == FIELD_RUBY)
        return SG_RUBY_SPOINK_LAUNCHER;
    if (gMain.selectedField == FIELD_SAPPHIRE)
        return SG_SAPPHIRE_SPOINK_LAUNCHER;
    return -1;
}

// Surface underneath each board object. GBA priority also puts some
// characters in front of BG2, but that does not make them overlays in 3D.
static u8 RubySupport(int group)
{
    switch (group)
    {
    case SG_RUBY_NUZLEAF:
    case SG_RUBY_RAMP_PRIZE:
    case SG_RUBY_EVO_ITEM:
        return NX_SUPPORT_RAMP;
    case SG_RUBY_HATCH_EGG:
        return NX_SUPPORT_EGG;
    case SG_RUBY_SHARPEDO:
    case SG_RUBY_CHIKORITA:
    case SG_RUBY_MAKUHITA:
    case SG_RUBY_GULPIN_STACK:
        return NX_SUPPORT_RELIEF;
    case SG_RUBY_PIKACHU_KICKBACK_ENTITY:
    case SG_RUBY_PICHU_KICKBACK_ENTITY:
        return NX_SUPPORT_WELL;
    // The cave's rocks are the relief there: they stand on the floor, their
    // entrance (where Cyndaquil waits) at the floor's level.
    case SG_RUBY_HATCH_CAVE:
        return NX_SUPPORT_CAVE;
    case SG_RUBY_SPOINK_LAUNCHER:
    case SG_RUBY_PIKA_CHARGING_SPINNER:
    case SG_RUBY_CYNDAQUIL:
    case SG_RUBY_WHISCASH:
    case SG_RUBY_LINOONE_LEFT:
    case SG_RUBY_LINOONE_RIGHT:
        return NX_SUPPORT_FIELD;
    default:
        return NX_SUPPORT_DEFAULT;
    }
}

extern u8 gCatchSpriteGfxBuffer[3][SIZE_OF_VRAM_CATCH_MON_ENTITY_TILES];

// Use the tiles the game actually displayed. Sharpedo queues its next
// frame before this pass and the three Gulpin animate independently.
static u8 RubyTilePose(const u8 *tiles, const u8 *frames, unsigned size, unsigned count)
{
    for (unsigned i = 0; i < count; i++)
        if (!memcmp(tiles, frames + i * size, size))
            return i;
    return 0;
}

// The sprite group each actor was made from.
static const struct SpriteGroup *sActorGroup[NX_TABLE_MAX_ACTORS];

// RubyPondTriBumperHandleHitAndDraw reuses the group anchor for each
// pair. In single mode it ends up at the last hidden bumper, and OAM Y
// wraps modulo 256. Read the unwrapped position for each pair instead.
static void FillPondActors(const struct SpriteGroup *group)
{
    for (int b = 0; b < 3; b++)
    {
        const struct Vector16 *pos = &gCurrentPinballGame->rubyBumperLogicPosition[b];
        if (pos->y < 0)
            continue;
        if (sTable.actorCount >= NX_TABLE_MAX_ACTORS || sTable.spriteCount + 2 > NX_TABLE_MAX_SPRITES)
            break;

        NxTableActor *actor = &sTable.actors[sTable.actorCount];
        sActorGroup[sTable.actorCount] = group;
        *actor = (NxTableActor){.x = pos->x / 10 - 8, .y = pos->y / 10 - 4,
                                 .first = sTable.spriteCount, .kind = NX_ACTOR_UPRIGHT,
                                 .support = NX_SUPPORT_POND};
        // The entity pass can decrement the hit timer after choosing a pose.
        // Preserve the eight-frame water poses for classic playback.
        // The 3D pass interpolates the same dive from the game clock.
        if (gCurrentPinballGame->rubyPondContentsChanging)
            actor->pondChange = gCurrentPinballGame->rubyPondChangeTimer;
        actor->lotad = gCurrentPinballGame->rubyPondState == RUBY_POND_STATE_LOTAD;
        const u8 (*gfx)[SIZE_OF_VRAM_RUBY_BUMPER_TILES] = actor->lotad ? gLotadBumper_Gfx : gChinchouBumper_Gfx;
        static const u8 poses[] = {0, 1, 8, 9};
        const u8 *tiles = VRAM_ + (OBJ_VRAM_ADDR_RUBY_BUMPER(b) - VRAM);
        for (unsigned i = 0; i < (actor->lotad ? 3 : 4); i++)
            if (!memcmp(tiles, gfx[poses[i]], SIZE_OF_VRAM_RUBY_BUMPER_TILES))
            {
                actor->pondPose = poses[i] + 1;
                break;
            }
        for (int half = 0; half < 2; half++)
        {
            const struct OamDataSimple *part = &group->oam[2 * b + half];
            if (part->oamId >= 256)
                continue;
            const u16 *oam = (const u16 *)((uintptr_t)gOamBuffer + part->oamId * sizeof(struct OamData));
            if ((oam[0] & 0x300) == 0x200)
                continue;
            sTable.sprites[sTable.spriteCount++] = (NxTableSprite){
                oam[0], oam[1], oam[2], part->xOffset, part->yOffset};
            actor->count++;
        }
        if (actor->count)
            sTable.actorCount++;
    }
}

// The Pokémon hatched from the egg walks the board at (walkMonXPos,
// walkMonYPos) / 10; the game keeps its group's baseY within -30 .. 180 of the
// GBA camera (UpdateEggMode), parked at 180 below it: on the table it stands
// where it walks.
static bool8 HatchWalker(const struct SpriteGroup *group)
{
    return gMain.selectedField < MAIN_FIELD_COUNT && gCurrentPinballGame->boardState == MAIN_BOARD_STATE_EGG_HATCH_MODE
           && gCurrentPinballGame->boardSubState >= EGG_HATCH_SUBSTATE_SETUP_WANDERING
           && gCurrentPinballGame->boardSubState <= EGG_HATCH_SUBSTATE_WANDERING
           && group == gMain.fieldSpriteGroups[FIELD_SG_HATCH_MON_ENTITY];
}

// The GBA encodes the bounce height in the vertical screen coordinate.
// Raise a shot toward the hoop while keeping its horizontal physics intact.
static float BasketLift(int phase, float y)
{
    if (phase != SPHEAL_KNOCKDOWN_PHASE_VERTICAL_BOUNCE && phase != SPHEAL_KNOCKDOWN_PHASE_BOUNCE_TO_HOOP)
        return 0;
    return y < 132 ? (132 - y) * .75f : 0;
}

// The curve switches to manual physics before the ball actually reaches
// Sealeo. Keep rolling to the first nose contact (row 101). Only subsequent
// bounces encode height in Y. Blend into the hoop shot as X approaches 120.
static void SphealBallPose(const struct PinballGame *game, NxTableBall *ball)
{
    int phase = game->knockdownPhase[BALL_BOUNCING_IX];
    float y = ball->y;
    if (phase == SPHEAL_KNOCKDOWN_PHASE_VERTICAL_BOUNCE)
    {
        if (!game->knockdownBounceCount[BALL_BOUNCING_IX])
            return;
        ball->z = y < 101 ? 101 - y : 0;
        ball->y += ball->z;
    }
    else if (phase == SPHEAL_KNOCKDOWN_PHASE_BOUNCE_TO_HOOP)
    {
        float distance = ball->x < 120 ? 120 - ball->x : ball->x - 120;
        float t = distance < 30 ? 1 - distance / 30 : 0;
        t = t * t * (3 - 2 * t);
        float nose = y < 101 ? 101 - y : 0;
        float shot = BasketLift(phase, y);
        ball->z = nose + t * (shot - nose);
        ball->y += ball->z;
    }
}

static u8 RubyCatchActor(unsigned species)
{
    switch (species)
    {
    case SPECIES_ZIGZAGOON: return NX_MON_CATCH_ZIGZAGOON;
    case SPECIES_NUZLEAF: return NX_MON_CATCH_NUZLEAF;
    case SPECIES_PIKACHU: return NX_MON_CATCH_PIKACHU;
    case SPECIES_TORCHIC: return NX_MON_CATCH_TORCHIC;
    case SPECIES_TREECKO: return NX_MON_CATCH_TREECKO;
    case SPECIES_WAILMER: return NX_MON_CATCH_WAILMER;
    case SPECIES_POOCHYENA: return NX_MON_CATCH_POOCHYENA;
    case SPECIES_SILCOON: return NX_MON_CATCH_SILCOON;
    case SPECIES_CASCOON: return NX_MON_CATCH_CASCOON;
    default: return NX_MON_CATCH_ANY;
    }
}

static void FillActors(void)
{
    int minPriority, boxX0, boxY0, boxX1, boxY1;
    const struct SpriteSetTableEntry *sets = &gFieldSpriteSets[gMain.selectedField];
    int camX = (s16)gCurrentPinballGame->cameraXOffset, camY = (s16)gCurrentPinballGame->cameraYOffset;
    int i, j;
    int latiActors[2], latiLayer[2], latiCount = 0, latiFoot = 0;
    // The frontend's "ball saved" replaces the banner lying under Latios.
    bool newSaved = gMain.selectedField < MAIN_FIELD_COUNT && NxFrontend_BoardHidesScreen();

    // UpdateKickbackLogic parks the saver and bakes its replacement into
    // the launch FX. Keep the 3D Pikachu in its well through that handoff.
    const struct PinballGame *game = gCurrentPinballGame;
    int saver = gMain.selectedField == FIELD_SAPPHIRE ? SG_SAPPHIRE_PIKACHU_KICKBACK_ENTITY
                                                       : SG_RUBY_PIKACHU_KICKBACK_ENTITY;
    int launch = gMain.selectedField == FIELD_SAPPHIRE ? SG_SAPPHIRE_PIKA_KICKBACK_LAUNCH_FX
                                                        : SG_RUBY_PIKA_KICKBACK_LAUNCH_FX;
    bool8 firing = gMain.selectedField < MAIN_FIELD_COUNT && gNxSettings.pokemon3d && game->kickbackFiring
        && game->kickbackLaunchTimer < 100 && gMain.spriteGroups[launch].active
        && (game->outLaneSide == OUTLANE_LEFT || (game->outLaneSide == OUTLANE_RIGHT
            && (gMain.selectedField == FIELD_SAPPHIRE || game->outLanePikaPosition != PIKA_BOTH_SIDES)));
    int firingGroup = firing ? saver + game->outLaneSide - OUTLANE_LEFT : -1;

    sTable.actorCount = sTable.spriteCount = 0;
    sSpoinkActor = -1;
    for (i = 0; i < sets->numSpriteSets && i < NUM_SPRITE_GROUPS; i++)
    {
        const struct SpriteGroup *group = &gMain.spriteGroups[i];
        NxTableActor *actor;

        const BoardSprites *board = CurrentBoardSprites();

        if (gMain.selectedField == FIELD_RUBY && i == SG_RUBY_BUMPERS)
        {
            if (group->active && !gCurrentPinballGame->shouldProcessWhiscash)
                FillPondActors(group);
            continue;
        }
        if (!group->active || TableDrawsGroup(i) || ScreenGroup(i)
            || (newSaved && (i == SG_BALL_SAVE_BANNER || group == gMain.fieldSpriteGroups[FIELD_SG_MAIN_MODE_START_BANNER]))
            || (i != firingGroup && GroupParked(i, group, camX, camY) && i != SpoinkGroup() && !HatchWalker(group)))
            continue;
        if (board->actors != NULL && !InList(board->actors, board->actorCount, i) && !PortraitGroup(i))
            continue;
        if (sTable.actorCount >= NX_TABLE_MAX_ACTORS)
            break;
        actor = &sTable.actors[sTable.actorCount];
        sActorGroup[sTable.actorCount] = group;
        actor->pondPose = actor->pondChange = 0;
        actor->rubyMon = NX_MON_NONE;
        actor->catchDim = false;
        // Jirachi's own mode ends with the sprites of its wish, over it.
        if (((gMain.selectedField == FIELD_RUBY && i == SG_RUBY_CATCH_MON_ENTITY)
             || (gMain.selectedField == FIELD_SAPPHIRE && i == SG_SAPPHIRE_CATCH_MON_ENTITY))
            && (game->boardState == MAIN_BOARD_STATE_JIRACHI_CATCH_MODE
                ? game->boardSubState <= JIRACHI_CATCH_SUBSTATE_CATCH_HIT_PHASE
                : game->boardState == MAIN_BOARD_STATE_CATCH_EM_MODE
                  && (game->boardSubState != CATCH_EM_SUBSTATE_ANIMATE_MON_APPEAR || game->catchRevealFrameId > 2)))
        {
            actor->rubyMon = RubyCatchActor(game->currentSpecies);
            actor->catchSpecies = game->currentSpecies;
            actor->tilePose[0] = RubyTilePose(VRAM_ + (OBJ_VRAM_ADDR_CATCH_MON_ENTITY_TILES - VRAM),
                gCatchSpriteGfxBuffer[0], SIZE_OF_VRAM_CATCH_MON_ENTITY_TILES, 3);
            actor->tilePose[1] = gMain.fieldFrameCount % 50;
            // RunMonCaptureSequence keeps the target active for five six-frame beam phases.
            int phase = game->captureSequenceTimer;
            actor->tilePose[2] = game->captureState == MON_CAPTURE_SPECIAL_STATE_CAPTURE_CUTSCENE
                && phase >= 18 && phase <= 22 ? (phase - 18) * 6 + game->captureSequenceFrame + 1 : 0;
            // It puts on gCatchSpritePalettes[2] in phase 4 and takes it off in 11.
            actor->catchDim = game->captureState == MON_CAPTURE_SPECIAL_STATE_CAPTURE_CUTSCENE
                && phase >= 4 && phase <= 10;
        }
        else if (gMain.selectedField == FIELD_RUBY && i == SG_RUBY_GULPIN_STACK)
        {
            actor->rubyMon = NX_MON_GULPIN;
            const u8 *tiles = VRAM_ + (OBJ_VRAM_ADDR_GULPIN_1_TILES - VRAM);
            for (unsigned slot = 0; slot < 3; slot++)
                actor->tilePose[slot] = RubyTilePose(tiles + slot * SIZE_OF_VRAM_GULPIN_TILES,
                    gRubyStageGulpin_Gfx[0], SIZE_OF_VRAM_GULPIN_TILES, 6);
        }
        else if (gMain.selectedField == FIELD_RUBY && i == SG_RUBY_SHARPEDO)
        {
            actor->rubyMon = NX_MON_SHARPEDO;
            actor->tilePose[1] = gCurrentPinballGame->catchHoleAnimFrame;
            actor->tilePose[0] = RubyTilePose(VRAM_ + (OBJ_VRAM_ADDR_SHARPEDO_TILES - VRAM),
                gRubyBoardSharpedo_Gfx[0], SIZE_OF_VRAM_SHARPEDO_TILES, 3);
        }
        else if (gMain.selectedField < MAIN_FIELD_COUNT && group == gMain.fieldSpriteGroups[FIELD_SG_PIKA_CHARGING_SPINNER])
        {
            // Use the sub-frame phase, including the final coast to rest.
            actor->rubyMon = NX_MON_SPINNER;
            unsigned period = gCurrentPinballGame->pikaSpinMomentum ? gCurrentPinballGame->pikaSpinPeriod : 40;
            actor->tilePose[0] = gCurrentPinballGame->pikaSpinMomentum || gCurrentPinballGame->pikachuSpinFrame
                                ? gCurrentPinballGame->pikaSpinFrameCounter : 0;
            actor->tilePose[1] = period ? period : 40;
        }
        else if (gMain.selectedField == FIELD_RUBY && i == SG_RUBY_CHIKORITA)
        {
            actor->rubyMon = NX_MON_CHIKORITA;
            actor->tilePose[0] = RubyTilePose(VRAM_ + (OBJ_VRAM_ADDR_CHIKORITA_TILES - VRAM),
                gRubyChikoritaEntity[0], SIZE_OF_VRAM_CHIKORITA_TILES, 8);
        }
        else if (gMain.selectedField == FIELD_RUBY && i == SG_RUBY_MAKUHITA)
        {
            actor->rubyMon = NX_MON_MAKUHITA;
            actor->tilePose[0] = RubyTilePose(VRAM_ + (OBJ_VRAM_ADDR_MAKUHITA_TILES - VRAM),
                gRubyMakuhitaGfx[0], SIZE_OF_VRAM_MAKUHITA_TILES, 10);
        }
        else if (gMain.selectedField == FIELD_RUBY && (i == SG_RUBY_LINOONE_LEFT || i == SG_RUBY_LINOONE_RIGHT))
        {
            unsigned side = i - SG_RUBY_LINOONE_LEFT;
            actor->rubyMon = NX_MON_ZIGZAGOON;
            actor->tilePose[0] = RubyTilePose(VRAM_ + (OBJ_VRAM_ADDR_LINOONE_TILES_FOR_SIDE(side) - VRAM),
                gLinooneBumperGfx[0], SIZE_OF_VRAM_RUBY_LINOONE_TILES, 2);
            actor->tilePose[1] = side;
            actor->tilePose[2] = gCurrentPinballGame->linooneSideBumperExtensionOffset[side];
        }
        else if (gMain.selectedField == FIELD_RUBY && i == SG_RUBY_NUZLEAF)
        {
            // The game schedules the next tile after DMA. The visible frame
            // omits the blank twentieth tile, so compare only the copied bytes.
            const u8 *tiles = VRAM_ + (OBJ_VRAM_ADDR_NUZLEAF_TILES - VRAM);
            actor->rubyMon = NX_MON_NUZLEAF;
            actor->tilePose[0] = 0;
            for (unsigned frame = 0; frame < 19; frame++)
                if (!memcmp(tiles, gRubyStageNuzleaf_Gfx[frame], SIZE_OF_VRAM_NUZLEAF_TILES))
                {
                    actor->tilePose[0] = frame;
                    break;
                }
        }
        else if (gMain.selectedField < MAIN_FIELD_COUNT && (i == saver || i == saver + 1))
        {
            actor->tilePose[1] = i == firingGroup ? game->kickbackFrameId + 1 : 0;
            // The right lane also hosts Pikachu when only one saver is active.
            unsigned side = i - saver;
            const u8 *tiles = VRAM_ + (OBJ_VRAM_ADDR_PIKA_MON_AT_LEFT_SIDE_TILES - VRAM)
                              + side * SIZE_OF_VRAM_PIKA_MON_TILES;
            bool8 pair = gCurrentPinballGame->outLanePikaPosition == PIKA_BOTH_SIDES;
            if (side && pair)
            {
                actor->rubyMon = NX_MON_PICHU;
                actor->tilePose[0] = RubyTilePose(tiles, gPichuSaverTilesGfx, SIZE_OF_VRAM_PIKA_MON_TILES, 6);
            }
            else
            {
                actor->rubyMon = NX_MON_PIKACHU;
                actor->tilePose[0] = RubyTilePose(tiles, gPikachuSaverTilesGfx[0], SIZE_OF_VRAM_PIKA_MON_TILES, 3);
                for (unsigned f = 0; f < 6; f++)
                    if (!memcmp(tiles, gDxModePikachuObjTiles + f * SIZE_OF_VRAM_PIKA_MON_TILES,
                                SIZE_OF_VRAM_PIKA_MON_TILES))
                        actor->tilePose[0] = 3 + f;
            }
        }
        else if (gMain.selectedField < MAIN_FIELD_COUNT && group == gMain.fieldSpriteGroups[FIELD_SG_HATCH_MON_ENTITY]
                 && gCurrentPinballGame->pichuEntranceTimer > 0)
        {
            // The arrival and departure share the hatchling slot. Only take
            // over while its tiles are from Pichu's four walking directions.
            const u8 *tiles = VRAM_ + (OBJ_VRAM_ADDR_HATCH_MON_ENTITY_TILES - VRAM);
            for (unsigned f = 0; f < 12; f++)
                if (!memcmp(tiles, gMonHatchSpriteGroup5_Gfx + (32 + f) * SIZE_OF_VRAM_HATCH_MON_ENTITY_TILES,
                            SIZE_OF_VRAM_HATCH_MON_ENTITY_TILES))
                {
                    actor->rubyMon = NX_MON_PICHU_WALK;
                    actor->tilePose[0] = f / 3;
                    actor->tilePose[1] = (gMain.systemFrameCount % 24) / 3;
                    break;
                }
        }
        else if (i == SpoinkGroup())
        {
            actor->rubyMon = NX_MON_SPOINK;
            actor->tilePose[0] = RubyTilePose(VRAM_ + (OBJ_VRAM_ADDR_SPOINK_LAUNCHER_TILES - VRAM),
                gSpoinkEntity_Gfx[0], SIZE_OF_VRAM_SPOINK_LAUNCHER_TILES, 7);
        }
        else if (gMain.selectedField == FIELD_RUBY && i == SG_RUBY_RAMP_PRIZE)
        {
            actor->rubyMon = NX_MON_PRIZE;
            actor->tilePose[0] = RubyTilePose(VRAM_ + (OBJ_VRAM_ADDR_RAMP_PRIZE_TILES - VRAM),
                gRubyBoardRampPrize_Gfx[0], SIZE_OF_VRAM_RAMP_PRIZE_TILES, 8);
        }
        else if (gMain.selectedField == FIELD_RUBY && i == SG_RUBY_HATCH_CAVE)
            actor->tilePose[0] = RubyTilePose(VRAM_ + (OBJ_VRAM_ADDR_HATCH_CAVE_TILES - VRAM),
                gRubyBoardHatchCave_Gfx[0], SIZE_OF_VRAM_HATCH_CAVE_TILES, 6);
        else if ((gMain.selectedField == FIELD_RUBY && i == SG_RUBY_HATCH_EGG)
                 || (gMain.selectedField == FIELD_SAPPHIRE && i == SG_SAPPHIRE_HATCH_EGG))
            actor->tilePose[0] = RubyTilePose(VRAM_ + (OBJ_VRAM_ADDR_HATCH_EGG_TILES - VRAM),
                gEggFrameTilesGfx[0], SIZE_OF_VRAM_HATCH_EGG_TILES, 7);
        else if (gMain.selectedField == FIELD_RUBY && i == SG_RUBY_CYNDAQUIL)
        {
            // The entrance holds the unlit tiles after the frame counter resets.
            actor->rubyMon = NX_MON_CYNDAQUIL;
            actor->tilePose[0] = RubyTilePose(VRAM_ + (OBJ_VRAM_ADDR_CYNDAQUIL_TILES - VRAM),
                gRubyStageCyndaquil_Gfx[0], SIZE_OF_VRAM_CYNDAQUIL_TILES, 5);
        }
        actor->x = group->baseX + camX;
        actor->y = i == firingGroup ? gMain.spriteGroups[launch].baseY + camY
                                    : group->baseY + camY;
        if (HatchWalker(group))
            actor->y = gCurrentPinballGame->walkMonYPos / 10;
        actor->z = 0;
        actor->support = gMain.selectedField == FIELD_RUBY ? RubySupport(i) : NX_SUPPORT_DEFAULT;
        if (gMain.selectedField == FIELD_SAPPHIRE && i == SG_SAPPHIRE_HATCH_EGG)
            actor->support = NX_SUPPORT_EGG;
        actor->first = sTable.spriteCount;
        minPriority = 3;
        boxX0 = boxY0 = 9999;
        boxX1 = boxY1 = -9999;
        actor->count = 0;
        // The portrait is the display set in the playfield; the pictures
        // rolling through it show only in its window (on the GBA the board
        // covers the rest of the reel).
        // So is the centre hole's swirl (it lies over the Poké Ball).
        actor->kind = PortraitGroup(i) || i == SG_BALL_SAVE_BANNER || (gMain.selectedField < MAIN_FIELD_COUNT
                                           && group == gMain.fieldSpriteGroups[FIELD_SG_CENTER_HOLE_GRAVITY_FX])
                          ? NX_ACTOR_FLAT
                      : gMain.selectedField == FIELD_RUBY && i == SG_RUBY_MART_DOOR ? NX_ACTOR_DOOR
                                                                                    : NX_ACTOR_UPRIGHT;
        if (gMain.selectedField == FIELD_SPHEAL)
        {
            if (i == SG_SPHEAL_NET_FRONT || i == SG_SPHEAL_NET)
                actor->kind = NX_ACTOR_NET;
            if (i == SG_SPHEAL_ENTITY_REFLECTION_0 || i == SG_SPHEAL_ENTITY_REFLECTION_1)
                actor->kind = NX_ACTOR_FLAT;
            if (i == SG_SPHEAL_ENTITY_0 || i == SG_SPHEAL_ENTITY_1)
            {
                int slot = i - SG_SPHEAL_ENTITY_BASE;
                float lift = BasketLift(gCurrentPinballGame->knockdownPhase[slot], actor->y + 14);
                actor->y += lift;
                actor->z = lift > 0 ? lift + 5 : 0;
            }
        }
        if (gMain.selectedField == FIELD_SAPPHIRE)
        {
            if (i == SG_SAPPHIRE_WAILMER)
            {
                unsigned key = game->catchHoleAnimFrame;
                if (!key)
                    key = (game->globalAnimFrameCounter % 32) / 16;
                actor->rubyMon = NX_MON_SAPPHIRE_WAILMER;
                actor->tilePose[0] = gWailmerAnimFrameMap[key][1];
            }
            if (i == SG_SAPPHIRE_ZIGZAGOON)
            {
                actor->rubyMon = NX_MON_SAPPHIRE_ZIGZAGOON;
                actor->tilePose[0] = game->zigzagoonGfxFrame;
                actor->tilePose[1] = game->zigzagoonOamFrame;
            }
            if (i == SG_SAPPHIRE_SEEDOT_BASKET_BACK || i == SG_SAPPHIRE_SEEDOT_BASKET_FRONT)
                actor->kind = NX_ACTOR_NET;
            if (i >= SG_SAPPHIRE_SEEDOT_ENTITY_BASE && i <= SG_SAPPHIRE_SEEDOT_ENTITY_2)
                actor->support = NX_SUPPORT_BASKET;
        }
        if (gMain.selectedField == FIELD_SAPPHIRE && i == SG_SAPPHIRE_MART_SIGN)
            actor->kind = NX_ACTOR_SIGN;
        if (gMain.selectedField == FIELD_SAPPHIRE && i == SG_SAPPHIRE_MART_ELECTRICAL_GATE_FX)
            actor->kind = NX_ACTOR_GATE;
        if (gMain.selectedField == FIELD_RAYQUAZA
            && ((i >= SG_RAYQUAZA_INTRO_CLOUD_0 && i <= SG_RAYQUAZA_INTRO_CLOUD_2)
                || i == SG_RAYQUAZA_LIGHTNING_CHARGE_RING))
            actor->kind = NX_ACTOR_FLAT;
        if (gMain.selectedField == FIELD_GROUDON)
        {
            int rock = i - SG_GROUDON_BOULDER_BASE;
            if (i >= SG_GROUDON_CRYSTAL_BASE && rock < 0)
                actor->kind = NX_ACTOR_CRYSTAL;
            if (rock >= 0 && rock < 3 && sTable.boulders[rock].stage >= 0)
                actor->kind = NX_ACTOR_BOULDER;
            if (i == SG_GROUDON_SHOCKWAVE)
                actor->kind = NX_ACTOR_FLAT;
        }
        if (gMain.selectedField == FIELD_KYOGRE)
        {
            if (i >= SG_KYOGRE_CRYSTAL_BASE && i <= SG_KYOGRE_INTRO_CRYSTAL_GROUND)
                actor->kind = NX_ACTOR_CRYSTAL;
            if (i == SG_KYOGRE_WHIRLPOOL_0 || i == SG_KYOGRE_WHIRLPOOL_1 || i == SG_KYOGRE_SHOCKWAVE
                || i == SG_KYOGRE_SURFACING_FX)
                actor->kind = NX_ACTOR_FLAT;
        }
        // Its target is kept a turn of the GBA's 256 rows up the board.
        if (gMain.selectedField == FIELD_RAYQUAZA && i == SG_RAYQUAZA_LIGHTNING_STRIKE && actor->y < -64)
            actor->y += 256;
        actor->clipX0 = actor->clipX1 = 0;
        actor->planeFoot = 0;
        actor->planeLayer = 0;
        if (actor->support == NX_SUPPORT_BASKET)
            actor->planeLayer = i - SG_SAPPHIRE_SEEDOT_ENTITY_BASE;
        // The long flying sprite enters and exits through the viewport.
        // Its tail remains active outside it until the next phase.
        if (gMain.selectedField == FIELD_RAYQUAZA
            && (i == SG_RAYQUAZA_ENTITY_BACKGROUND_FLY_UP || i == SG_RAYQUAZA_ENTITY_BACKGROUND_FLY_DOWN))
        {
            actor->kind = NX_ACTOR_FLAT;
            actor->z = 18;
            actor->clipX0 = camX;
            actor->clipX1 = camX + DISPLAY_WIDTH;
            actor->clipY0 = camY;
            actor->clipY1 = camY + DISPLAY_HEIGHT;
        }
        if (PortraitGroup(i) && &gMain.spriteGroups[i] != gMain.fieldSpriteGroups[FIELD_SG_MAIN_BOARD_PORTRAIT_BORDERS])
        {
            actor->clipX0 = PORTRAIT_WINDOW_X;
            actor->clipY0 = PORTRAIT_WINDOW_Y;
            actor->clipX1 = PORTRAIT_WINDOW_X + 48;
            actor->clipY1 = PORTRAIT_WINDOW_Y + 32;
        }
        bool8 grove = gMain.selectedField == FIELD_KECLEON;
        const struct SpriteSet *set = grove && gKecleonSpriteSets[i] ? gKecleonSpriteSets[i] : sets->spriteSets[i];
        // Plants use a common origin at -128 and unsigned offsets up to
        // 280. Move the origin one OAM page forward before sign extension.
        if (grove && actor->y == -128)
            actor->y += 256;
        if (grove && i >= SG_KECLEON_BALL_RIPPLE_FX)
            actor->kind = NX_ACTOR_WATER;
        if (grove && i == SG_KECLEON_TREE_LEAVES)
        {
            actor->kind = NX_ACTOR_CANOPY;
            actor->z = 25;
        }
        if (grove && i >= SG_KECLEON_DRAW_ORDER_SPRITES_BASE && i < SG_KECLEON_SCOPE_ITEM
            && i != gKecleonSpriteGroupOrderMap[23] && group->baseY + camY == -128
            && group->oam[0].yOffset < 170)
            actor->support = NX_SUPPORT_FIELD; // grass rooted in the meadow below the rim
        for (j = 0; j < set->count && j < MAX_SPRITES_IN_GROUP; j++)
        {
            const struct OamDataSimple *simple = &group->oam[j];
            const u16 *oam;
            int ox, oy, dx, dy;
            NxTableSprite *sprite;

            // Slots past 128 run into IntrMain_Buffer, unused here: the
            // sandbox pass may load more sprites than the GBA could show.
            if (simple->oamId >= 256 || sTable.spriteCount >= NX_TABLE_MAX_SPRITES)
                continue;
            oam = (const u16 *)((uintptr_t)gOamBuffer + simple->oamId * sizeof(struct OamData));
            if (firing && i == launch)
            {
                // In frames 18..24 the upper two pieces are the bolt.
                // All other poses mix the original body into the sparks.
                if (game->kickbackFrameId < 18 || game->kickbackFrameId > 24 || j >= 2)
                    continue;
            }
            // The lid and cup share their palette with the absorption
            // beam. Skip only the two eight-tile shell images.
            if (sTable.ball.captureShell && group == gMain.fieldSpriteGroups[FIELD_SG_CAPTURE_MON_BALL_FX])
            {
                unsigned tile = oam[2] & 0x3ff;
                if (tile - TILE_INDEX(1, 9, 6) < 8 || tile - TILE_INDEX(1, 9, 27) < 8)
                    continue;
            }
            ox = simple->xOffset >= 256 ? simple->xOffset - 512 : simple->xOffset;
            oy = simple->yOffset >= 128 ? simple->yOffset - 256 : simple->yOffset;
            // A sprite the game placed itself, not at base + offset (pond
            // bumpers, parts that move within their group): where it is on
            // the GBA screen, unless it was moved away to hide it (y 180,
            // 190, 200; x past the screen). Off the GBA screen a sprite's y
            // wraps, so one at its board position can be at a hiding row: a
            // sprite where it was last seen shown is not hidden.
            dy = (s8)((oam[0] & 0xFF) - ((group->baseY + simple->yOffset) & 0xFF));
            // (C's % keeps the sign: the difference is made positive first.)
            dx = (((oam[1] & 0x1FF) - ((group->baseX + simple->xOffset) & 0x1FF)) + 512 + 256) % 512 - 256;
            ox += dx;
            oy += dy;
            // 128 down reads as 128 up (Groudon's shrinking fires).
            if (gMain.selectedField == FIELD_GROUDON && oy < -128)
                oy += 256, dy += 256;
            if (dx != 0 || dy != 0)
            {
                static s16 shownX[256], shownY[256];
                int sy = oam[0] & 0xFF, sx = oam[1] & 0x1FF;
                int bx = group->baseX + camX + ox, by = group->baseY + camY + oy;
                // A sprite moved there, not one a frame's offsets left a
                // pixel or two from where it would be (Sharpedo's bob: it
                // blinked as the camera took it over those rows).
                bool8 hiding = ((sy == 160 || sy == 180 || sy == 190 || sy == 200 || sy == 244) && (dy > 4 || dy < -4))
                               || (sx >= DISPLAY_WIDTH && sx < 512 - 64);

                // The display's tiles, doubled in size, fly over those rows.
                if (hiding && gMain.selectedField < MAIN_FIELD_COUNT
                    && group == gMain.fieldSpriteGroups[FIELD_SG_MAIN_TILE_BREAK])
                    hiding = sy == 160;

                if (hiding && !(shownX[simple->oamId] == bx && shownY[simple->oamId] == by))
                    continue;
                shownX[simple->oamId] = bx;
                shownY[simple->oamId] = by;
            }
            if (!(oam[0] & 0x100) && (oam[0] & 0x200))
                continue;
            // DrawSpoinkSprite positions all three pieces on the board.
            // Its right half starts beyond x=240 and is still visible on
            // the wider table, even when the GBA camera scrolls left.
            if (i != SpoinkGroup())
            {
                static const u8 widths[4][4] = {{8, 16, 32, 64}, {16, 32, 32, 64}, {8, 8, 16, 32}, {8, 16, 32, 64}};
                int sx = oam[1] & 0x1FF, w = widths[oam[0] >> 14][oam[1] >> 14];
                if ((oam[0] & 0x300) == 0x300)
                    w *= 2;
                // On the board: the GBA screen is 16 pixels narrower, its
                // camera moving across those; a sprite wholly in the strip
                // beyond 240 pixels from either edge is meant to be out of view.
                int bx = (sx >= 512 - 64 ? sx - 512 : sx) + camX;
                if ((sx >= DISPLAY_WIDTH && sx + w <= 512) || bx + w <= 256 - DISPLAY_WIDTH || bx >= DISPLAY_WIDTH)
                    continue;
            }
            if (((oam[2] >> 10) & 3) < minPriority)
                minPriority = (oam[2] >> 10) & 3;
            {
                static const u8 sizes[3][4][2] = {{{8, 8}, {16, 16}, {32, 32}, {64, 64}},
                                                  {{16, 8}, {32, 8}, {32, 16}, {64, 32}},
                                                  {{8, 16}, {8, 32}, {16, 32}, {32, 64}}};
                int shape = (oam[0] >> 14) == 3 ? 0 : oam[0] >> 14, size = oam[1] >> 14;
                boxX0 = ox < boxX0 ? ox : boxX0;
                boxY0 = oy < boxY0 ? oy : boxY0;
                boxX1 = ox + sizes[shape][size][0] > boxX1 ? ox + sizes[shape][size][0] : boxX1;
                boxY1 = oy + sizes[shape][size][1] > boxY1 ? oy + sizes[shape][size][1] : boxY1;
            }
            sprite = &sTable.sprites[sTable.spriteCount++];
            sprite->attr0 = oam[0];
            sprite->attr1 = oam[1];
            sprite->attr2 = oam[2];
            sprite->x = ox;
            sprite->y = oy;
            actor->count++;
        }
        // Behind the board's top layer (walls, guides) where that layer
        // paints over it on the GBA; over the ramps when its priority puts
        // it above their layer.
        actor->behind = actor->count > 0 && minPriority > (REG_BG1CNT & 3)
                        && TopLayerCovers((int)actor->x + boxX0, (int)actor->y + boxY0, (int)actor->x + boxX1,
                                          (int)actor->y + boxY1);
        actor->front = actor->count > 0 && minPriority < (REG_BG2CNT & 3);
        // The pillars can pass behind solid boulders as well as in front of Groudon.
        if (grove || gMain.selectedField == FIELD_SPHEAL || (gMain.selectedField == FIELD_GROUDON
                      && (i == SG_GROUDON_ENTITY
                          || (i >= SG_GROUDON_FILE_PILLAR_BASE && i < SG_GROUDON_FILE_PILLAR_BASE + 4))))
            actor->behind = actor->front = FALSE;
        // The roar is split across two groups. Project both on one plane.
        if (gMain.selectedField == FIELD_RAYQUAZA
            && (i == SG_RAYQUAZA_ENTITY_BOUNCING || i == SG_RAYQUAZA_ENTITY_ROAR_HEAD_EXTENSION))
        {
            actor->planeFoot = gCurrentPinballGame->bossPositionY / 10 + 148;
            actor->planeLayer = i == SG_RAYQUAZA_ENTITY_ROAR_HEAD_EXTENSION;
        }
        // The smoke a Pokémon to catch comes out of is in front of it, the
        // model's volume too.
        if (gMain.selectedField < MAIN_FIELD_COUNT && group == gMain.fieldSpriteGroups[FIELD_SG_18]
            && game->boardState == MAIN_BOARD_STATE_CATCH_EM_MODE
            && game->boardSubState == CATCH_EM_SUBSTATE_ANIMATE_MON_APPEAR)
        {
            actor->planeFoot = actor->y + boxY1;
            actor->planeLayer = 28;
            actor->behind = actor->front = FALSE;
        }
        if (actor->count > 0 && i == SpoinkGroup())
            sSpoinkActor = sTable.actorCount;
        if (actor->count > 0 && (i == SG_BALL_SAVE_LATI || i == SG_BALL_SAVE_LATI_ARM) && latiCount < 2)
        {
            latiLayer[latiCount] = i == SG_BALL_SAVE_LATI_ARM;
            latiActors[latiCount++] = sTable.actorCount;
            if ((int)actor->y + boxY1 > latiFoot)
                latiFoot = (int)actor->y + boxY1;
        }
        if (actor->count > 0)
            sTable.actorCount++;
        // The display's tiles fly apart over the whole board: a picture each.
        if (gMain.selectedField < MAIN_FIELD_COUNT && group == gMain.fieldSpriteGroups[FIELD_SG_MAIN_TILE_BREAK])
            for (; actor->count > 1 && sTable.actorCount < NX_TABLE_MAX_ACTORS; actor++, sTable.actorCount++)
            {
                actor[1] = actor[0];
                actor[1].first++;
                actor[1].count--;
                actor[0].count = 1;
                sActorGroup[sTable.actorCount] = group;
            }
    }
    // Latios and its arm are one picture on the GBA (the arm round the
    // ball): both stand on the lower of their foot lines.
    for (j = 0; j < latiCount; j++)
    {
        sTable.actors[latiActors[j]].planeFoot = latiFoot;
        sTable.actors[latiActors[j]].planeLayer = latiLayer[j];
    }
    // The affine matrices, in every fourth OAM entry's last halfword.
    for (i = 0; i < 32; i++)
        for (j = 0; j < 4; j++)
            sTable.affine[i][j] = ((const s16 *)gOamBuffer)[(i * 4 + j) * 4 + 3];
}

// The entities everywhere on the board, without changing the game: the
// frame's logic ran with the original camera bands; here their drawing runs
// again with every band on, on a copy of the state, and only the sprites it
// produces (and the sprite tiles it loads into VRAM) are kept.
static u16 sSandboxObjPalette[OBJ_PLTT_SIZE / 2];
static bool8 sSandboxPaletteValid;

// The hatch egg's cave and Spoink share an object palette, loaded for
// whichever of them the GBA camera shows (UpdateSpoinkAnimation); the table
// shows both, so Spoink gets its own in a bank nothing else uses this frame.
extern const Palette gFieldVariant_Pals[][6];

static void SplitSharedPalette(const u16 *gameOam)
{
    const NxTableActor *actor;
    const Palette *variants = gFieldVariant_Pals[gMain.selectedField];
    int dimming = gCurrentPinballGame->paletteDimmingIx;
    u32 used = 0;
    unsigned i;
    int bank;

    if (SpoinkGroup() < 0)
        return;
    memcpy(&sSandboxObjPalette[PAL_IX_HATCH_EGG * 16], variants[dimming * 2], sizeof(Palette));
    if (sSpoinkActor < 0)
        return;
    for (i = 0; i < sTable.spriteCount; i++)
        used |= 1u << (sTable.sprites[i].attr2 >> 12);
    for (i = 0; i < 128; i++)
        if ((gameOam[i * 4] & 0x300) != 0x200)
            used |= 1u << (gameOam[i * 4 + 2] >> 12);
    for (bank = 15; bank >= 0 && (used & (1u << bank)); bank--)
        ;
    if (bank < 0)
        return;
    memcpy(&sSandboxObjPalette[bank * 16], variants[dimming * 2 + 1], sizeof(Palette));
    actor = &sTable.actors[sSpoinkActor];
    for (i = 0; i < actor->count; i++)
    {
        NxTableSprite *sprite = &sTable.sprites[actor->first + i];

        if ((sprite->attr2 >> 12) == PAL_IX_SPOINK)
            sprite->attr2 = (sprite->attr2 & 0x0FFF) | (bank << 12);
    }
}

// The modes' Pokémon (the one to catch, the one out of the egg) are placed
// by the board state's update, which the sandbox pass doesn't replay:
// LoadSpriteSets leaves their sprites where its templates have them. Such a
// group takes the sprites the frame itself gave it.
static void KeepUndrawnGroups(const struct Main *real, const u8 *realOam)
{
    const struct SpriteSetTableEntry *sets = &gFieldSpriteSets[gMain.selectedField];
    int i, j;

    for (i = 0; i < sets->numSpriteSets && i < NUM_SPRITE_GROUPS; i++)
    {
        const struct SpriteGroup *group = &gMain.spriteGroups[i], *frame = &real->spriteGroups[i];
        int count = sets->spriteSets[i]->count < MAX_SPRITES_IN_GROUP ? sets->spriteSets[i]->count : MAX_SPRITES_IN_GROUP;
        bool8 untouched = count > 0;

        if (!group->active || !frame->active)
            continue;
        for (j = 0; j < count && untouched; j++)
        {
            const struct OamData *oam = &gOamBuffer[group->oam[j].oamId];

            untouched = group->oam[j].oamId < 256 && frame->oam[j].oamId < 128
                        && oam->x == group->oam[j].xOffset && oam->y == group->oam[j].yOffset;
        }
        if (!untouched)
            continue;
        for (j = 0; j < count; j++)
        {
            struct OamData *oam = &gOamBuffer[group->oam[j].oamId];

            memcpy(oam, realOam + frame->oam[j].oamId * sizeof(struct OamData), 6);
            // Its matrix with it: the display's broken tiles, left with an
            // empty one, filled their whole boxes with a single colour.
            if (oam->affineMode & 1) // normal or double size
                for (int k = 0; k < 4; k++)
                {
                    int slot = oam->matrixNum * 4 + k;

                    memcpy((u8 *)&gOamBuffer[slot] + 6, realOam + slot * sizeof(struct OamData) + 6, 2);
                }
        }
    }
}

static void ClassicSandbox(void); // nx_classic_bridge.h

static void CaptureWholeBoardActors(void)
{
    static struct PinballGame savedGame;
    static struct Main savedMain;
    static struct BoardConfig savedConfig;
    static u8 savedOam[256 * 8];
    static u8 savedPalette[PLTT_SIZE];

    memcpy(&savedGame, gCurrentPinballGame, sizeof(savedGame));
    memcpy(&savedMain, &gMain, sizeof(savedMain));
    memcpy(&savedConfig, &gBoardConfig, sizeof(savedConfig));
    // gOamBuffer and the IntrMain_Buffer after it (ram_symbols.s); the
    // compiler is not told where the pointer comes from.
    u8 *oamArea;

    __asm__("" : "=r"(oamArea) : "0"(gOamBuffer));

    memcpy(savedOam, oamArea, sizeof(savedOam));
    memcpy(savedPalette, PLTT, sizeof(savedPalette));

    gPortWholeBoard = TRUE;
    gPortSandbox = TRUE;
    CurrentBoardSprites()->sprites();
    CurrentBoardSprites()->entities();
    // The Pokémon to catch, where it stands even with the GBA camera far
    // (the frame parks it at y 200 then).
    if (gCurrentPinballGame->boardState == MAIN_BOARD_STATE_CATCH_EM_MODE
        && gCurrentPinballGame->boardSubState == CATCH_EM_SUBSTATE_CATCH_HIT_PHASE)
        DrawCatchMonBoardSprite();
    // So is the evolution's item to collect (the frame clamps it into the
    // GBA camera's view: it moved with the camera).
    if (gCurrentPinballGame->boardState == MAIN_BOARD_STATE_EVO_MODE
        && gCurrentPinballGame->boardSubState == EVOLUTION_SUBSTATE_SPAWN_EVO_ITEM_AND_CHECK_FOR_COLLECTION)
        UpdateEvolutionItemAnimation();
    KeepUndrawnGroups(&savedMain, savedOam);
    if (gNxClassic)
        ClassicSandbox();
    else
        FillActors();
    gPortSandbox = FALSE;
    gPortWholeBoard = FALSE;
    // The objects' palettes as the replay loaded them (entities away from
    // the GBA camera load their own): the table's sprites are drawn with
    // them (VBlankIntrWait).
    memcpy(sSandboxObjPalette, OBJ_PLTT, sizeof(sSandboxObjPalette));
    SplitSharedPalette((const u16 *)savedOam);
    sSandboxPaletteValid = TRUE;

    memcpy(gCurrentPinballGame, &savedGame, sizeof(savedGame));
    memcpy(&gMain, &savedMain, sizeof(savedMain));
    memcpy(&gBoardConfig, &savedConfig, sizeof(savedConfig));
    memcpy(oamArea, savedOam, sizeof(savedOam));
    memcpy(PLTT, savedPalette, sizeof(savedPalette));
}

extern const u8 *gRubySlingshotTilePointers[2][3][5];
extern const u8 *gSapphireSlingshotTilePtrs[2][3][5];

// Read the actual tiles copied by Animate*SlingshotHit. The timer has
// already decremented on the last lit frame and may have just been armed
// by collision processing before the first lit frame.
static void FillMechanisms(const struct PinballGame *game)
{
    sTable.sling[0] = sTable.sling[1] = 0;
    bool mainBoard = sTable.table == FIELD_RUBY || sTable.table == FIELD_SAPPHIRE;
    if (sBoardFrame.entered || !mainBoard)
        sTable.grip = sTable.pull = 0;
    if (!mainBoard)
        return;

    const u8 *(*tiles)[3][5] = sTable.table == FIELD_RUBY ? gRubySlingshotTilePointers : gSapphireSlingshotTilePtrs;
    // The slingshots' tiles as the table shows them (SweepVram).
    for (unsigned side = 0; side < 2; side++)
        if (memcmp(sBoardFrame.vram + (tiles[side][2][2] - VRAM_), tiles[side][1][2], 0x60) == 0)
            sTable.sling[side] = 1 + (game->slingshotHitAnimTimer < 4 ? game->slingshotHitAnimTimer : 3);

    // Advance on game frames only, never on a menu redraw. The launcher
    // stays compressed until the right flipper control is released.
    if (game->launcherCharging)
    {
        sTable.grip = sTable.grip < 0.9375f ? sTable.grip + 0.0625f : 1;
        if (sTable.grip == 1)
            sTable.pull = sTable.pull < 0.875f ? sTable.pull + 0.125f : 1;
    }
    else
    {
        sTable.grip = sTable.grip > 0.125f ? sTable.grip - 0.125f : 0;
        if (sTable.grip <= 0.75f)
            sTable.pull = sTable.pull > 0.5f ? sTable.pull - 0.5f : 0;
    }
}

static unsigned SpriteTiles(unsigned attr0, unsigned attr1)
{
    static const u8 tiles[4][4] = {{1, 4, 16, 64}, {2, 4, 8, 32}, {2, 4, 8, 32}, {1, 4, 16, 64}};

    return tiles[attr0 >> 14 & 3][attr1 >> 14 & 3];
}

#include "nx_boss_bridge.h"

// The table as the game's state has it this frame (nx_table.c).
static void FillTableState(void)
{
    const struct PinballGame *game = gCurrentPinballGame;
    const struct BallState *ball = game->ball;

    sTable.table = gMain.selectedField;
    if (gMain.selectedField == FIELD_SAPPHIRE)
        sTable.netFrame = gMain.spriteGroups[SG_SAPPHIRE_SEEDOT_BASKET_BACK].active ? game->basketBounceFrame : 255;
    if (gMain.selectedField == FIELD_RAYQUAZA)
    {
        // Remove the GBA viewport origin, preserving the two scroll rates.
        sTable.skyScroll = gMain.bgOffsets[3].yOffset - (s16)game->cameraYOffset;
        sTable.towerShift = 256 - game->bgScrollSpeed;
    }
    if (gMain.selectedField == FIELD_KECLEON)
    {
        // Read the original position before the sandbox replay advances the hit timer.
        const struct SpriteGroup *leaves = &gMain.spriteGroups[SG_KECLEON_TREE_LEAVES];
        sTable.canopyX = leaves->active ? leaves->baseX + (s16)game->cameraXOffset - 120 : 0;
    }
    sTable.cloudScroll = gMain.bgOffsets[3].xOffset - gMain.bgOffsets[2].xOffset;
    if (gMain.selectedField == FIELD_KYOGRE)
    {
        const struct SpriteGroup *crystal = &gMain.spriteGroups[SG_KYOGRE_CRYSTAL_BASE];
        // AnimateKyogreBackground selects one of three eight-tile clusters.
        int variant = (gOamBuffer[crystal->oam[0].oamId].tileNum - gKyogreBgSpriteBaseTileNums[0]) / 8;
        u16 highlight = ((const u16 *)OBJ_PLTT)[PAL_IX_5 * 16 + 10];
        sTable.crystalLight = ((highlight >> 10) & 31) / 31.0f * (1.05f + .15f * variant);
        sTable.shoreStep = game->bossLightFadeInCounter;
    }
    if (gMain.selectedField == FIELD_GROUDON)
    {
        const struct SpriteGroup *crystal = &gMain.spriteGroups[SG_GROUDON_CRYSTAL_BASE];
        int variant = (gOamBuffer[crystal->oam[0].oamId].tileNum - gGroudonBgSpriteBaseTileNums[0]) / 8;
        sTable.crystalLight = 1.05f + .15f * variant;
        // AnimateGroudonBackground changes both palettes. Sample the red
        // channel of each animated band relative to its brightest frame.
        const u16 *palette = (const u16 *)PLTT;
        sTable.lavaLight[0] = (palette[10] & 31) / 26.0f;
        sTable.lavaLight[1] = (palette[4 * 16 + 1] & 31) / 27.0f;
        for (int i = 0; i < 3; i++)
        {
            int frame = game->boulderSpriteFrame[i];
            sTable.boulders[i].stage = -1;
            // Shared frames 9..12 are fragments from the final hit.
            if (!gMain.spriteGroups[SG_GROUDON_BOULDER_BASE + i].active
                || game->boulderState[i] == GROUDON_BOULDER_STATE_SPAWN
                || game->boulderState[i] == GROUDON_BOULDER_STATE_CLEANUP || (frame >= 9 && frame <= 12))
                continue;
            int pose = frame - gGroudonBoulderBaseSpriteIndices[i];
            sTable.boulders[i].stage = pose >= 8 ? 2 : pose >= 5 ? 1 : 0;
            sTable.boulders[i].scale = pose == 1 || pose == 3 || pose == 6 ? .82f
                                       : pose == 2 || pose == 4 || pose == 7 ? 1.08f : 1;
            sTable.boulders[i].x = game->boulderGroundPosition[i].x / 10 + 20;
            sTable.boulders[i].y = game->boulderGroundPosition[i].y / 10 + 24;
            sTable.boulders[i].z = -game->boulderFallHeight[i] / 10.0f;
        }
    }
    FillMechanisms(game);
    // Only an accepted RUBY_TRIGGER_TARGET_SWITCH starts this timer.
    // Latch the same lane as ProcessRubyCollisionEvent before the rebound.
    unsigned timer = sTable.table == FIELD_RUBY ? game->mainBoardCountdownTimer : 0;
    if (timer > sTable.rubyTargetTimer)
        sTable.rubyTarget = ball->positionQ0.x > 131 ? 1 : ball->positionQ0.x > 91 ? 2 : 0;
    sTable.rubyTargetTimer = timer;
    sTable.bonusMultiplier = game->bonusMultTracker;
    sTable.shopDoorFrame = game->shopDoorCurrentFrame;
    sTable.rubyInserts = (game->evolutionShopActive ? 16 : 0);
    if (!game->hudBlinkPhase)
        sTable.rubyInserts |= (game->catchArrowPaletteActive ? 1 : 0)
                            | (game->evoArrowPaletteActive ? 2 : 0)
                            | (game->shopArrowActive ? 4 : 0)
                            | (game->catchProgressFlashing ? 8 : 0);
    sTable.ball.x = ball->positionQ8.x / 256.0f;
    sTable.ball.y = (ball->positionQ8.y + game->spoinkPullbackYDistance * 256) / 256.0f;
    sTable.ball.z = 0;
    // Carry the visible ball to the lip of the open jaw, then back
    // onto the water. The game still owns its position and hidden ticks.
    if (gMain.selectedField == FIELD_SAPPHIRE && gNxSettings.pokemon3d)
    {
        unsigned key = game->catchHoleAnimFrame;
        if (key == 2 || key == 3 || key == 10)
        {
            sTable.ball.y += key == 3 ? 9 : 5;
            sTable.ball.z = key == 3 ? 10 : 6;
        }
    }
    if (gMain.selectedField == FIELD_SPHEAL)
    {
        // Match the exact net pose loaded this frame, including frozen timers.
        const u8 *net = VRAM_ + (OBJ_VRAM_ADDR_SPHEAL_NET_TILES - VRAM);
        sTable.netFrame = 0;
        for (int pose = 1; pose <= 2; pose++)
            if (!memcmp(net, gSphealNetGfx[pose], SIZE_OF_VRAM_SPHEAL_NET_TILES))
                sTable.netFrame = pose;
        sTable.resultsTop = game->boardState >= SPHEAL_BOARD_STATE_SCORE_DISPLAY
                                ? 36 + game->bannerSlideYOffset : -80;
        SphealBallPose(game, &sTable.ball);
    }
    sTable.ball.scale = ball->scale / 256.0f;
    // Whiscash and Pelipper inherit the hidden half-size ball on bonus
    // return but never run the centre hole's grow animation. Keep the
    // original scale during capture and ejection, including the last
    // gravity tick before TRAP_CENTER_HOLE is set.
    if (gMain.selectedField < MAIN_FIELD_COUNT && ball->scale == 0x80
        && (game->bonusReturnState == BONUS_RETURN_LOCATION_WHISCASH
            || game->bonusReturnState == BONUS_RETURN_LOCATION_PELIPPER)
        && game->ballCatchState != TRAP_CENTER_HOLE && !game->collisionMapScrollY)
        sTable.ball.scale = 1.0f;
    sTable.ball.spin = ball->spinAngle * (2 * 3.14159265f / 65536.0f);
    sTable.ball.hidden = ball->ballHidden != 0;
    sTable.ball.upgrade = game->ballUpgradeType;
    sTable.ball.scriptedSpin = gMain.selectedField < MAIN_FIELD_COUNT
                               && game->captureState == MON_CAPTURE_SPECIAL_STATE_CAPTURE_CUTSCENE;
    sTable.ball.captureShell = FALSE;
    sTable.ball.opening = 0;
    if (gMain.selectedField < MAIN_FIELD_COUNT && gNxSettings.pokemon3d
        && game->captureState == MON_CAPTURE_SPECIAL_STATE_CAPTURE_CUTSCENE)
    {
        // RunMonCaptureSequence substitutes the open-ball FX for the
        // physical ball between the beam sound and the latch click.
        int phase = game->captureSequenceTimer;
        // Release the pose gradually into the original bouncing spin.
        if (phase == 29 || (phase == 30 && game->captureSequenceFrame < 18))
        {
            float weight = phase == 29 ? 1 : (18 - game->captureSequenceFrame) / 18.f;
            sTable.ball.spin += (2 * 3.14159265f * (1 - 0x7000 / 65536.f) - .63f) * weight;
        }
        if (phase >= 16 && phase <= 28)
        {
            sTable.ball.spin = -.63f;
            if (ball->ballHidden && gMain.fieldSpriteGroups[FIELD_SG_CAPTURE_MON_BALL_FX]->active)
            {
                float t = phase == 17 ? (game->captureSequenceFrame + 1) / 4.f
                        : phase == 28 ? (2 - game->captureSequenceFrame) / 3.f : 1;
                sTable.ball.captureShell = TRUE;
                sTable.ball.hidden = FALSE;
                sTable.ball.opening = t * t * (3 - 2 * t);
            }
        }
    }
    sTable.ball.layer = game->boardLayerDepth;
    sTable.flipper[0] = game->flipper[0].position;
    sTable.flipper[1] = game->flipper[1].position;
    sTable.flipperOriginX[0] = gBoardConfig.fieldLayout.leftFlipperOriginX;
    sTable.flipperOriginX[1] = gBoardConfig.fieldLayout.rightFlipperOriginX;
    sTable.flipperOriginY = gBoardConfig.fieldLayout.flipperOriginY;
    sTable.shakeX = -(s16)game->tiltXOffset - (s16)game->screenShakeX; // u16, -2 is 65534
    sTable.shakeY = -(s16)game->tiltYOffset;
    // The GBA's camera: the middle of the picture above its HUD.
    sTable.followY = (s16)game->cameraYOffset + 72;
    // Brightness effects on the playfield's layers (BG3, its first target).
    sTable.fade = 0;
    sTable.hideScreen = NxFrontend_BoardHidesScreen();
    sTable.fadeOverlay = (REG_BLDCNT & (BLDCNT_TGT1_BG0 | BLDCNT_TGT1_OBJ)) == (BLDCNT_TGT1_BG0 | BLDCNT_TGT1_OBJ);
    if (REG_BLDCNT & (BLDCNT_TGT1_BG3 | BLDCNT_TGT1_BD))
    {
        float amount = (REG_BLDY & 31) > 16 ? 1 : (REG_BLDY & 31) / 16.0f;

        if ((REG_BLDCNT & (3 << 6)) == BLDCNT_EFFECT_LIGHTEN)
            sTable.fade = amount;
        else if ((REG_BLDCNT & (3 << 6)) == BLDCNT_EFFECT_DARKEN)
            sTable.fade = -amount;
    }

    if (CurrentBoardSprites()->sprites != NULL)
        CaptureWholeBoardActors();
    else
    {
        FillActors();
        memcpy(sSandboxObjPalette, OBJ_PLTT, sizeof(sSandboxObjPalette));
    }
}

// The GBA blends a moving 64x96 striped object over the 64x64 boss.
// In 3D it would stand separately and hide the scenery. Punch its rows
// out of the sprite in the renderer's copy, leaving game VRAM untouched.
static void MaskDusclops(void)
{
    static u8 masked[VRAM_SIZE];
    const struct SpriteGroup *mask = &gMain.spriteGroups[SG_DUSCLOPS_PHASING_FX];
    const struct SpriteGroup *boss = &gMain.spriteGroups[SG_DUSCLOPS_ENTITY];

    if (!mask->active || !boss->active || !gCurrentPinballGame->bossAnimLoopCount)
        return;

    memcpy(masked, sBoardFrame.vram, sizeof(masked));
    u8 *tiles = masked + (OBJ_VRAM_ADDR_DUSCLOPS_TILES - VRAM);
    const u8 *lines = masked + (OBJ_VRAM_ADDR_DUSCLOPS_PHASING_FX_TILES - VRAM);
    for (int y = 0; y < 64; y++)
    {
        int row = y + boss->baseY - mask->baseY;
        // Both sprites use 1D 4bpp tiles. Each mask row is a single colour.
        if (row < 0 || row >= 96 || !lines[(row / 8) * 8 * TILE_SIZE_4BPP + (row % 8) * 4])
            continue;
        for (int x = 0; x < 8; x++)
            memset(tiles + ((y / 8) * 8 + x) * TILE_SIZE_4BPP + (y % 8) * 4, 0, 4);
    }
    sBoardFrame.vram = masked;
}

// The ball saver and the catch display's effects load their tiles and their
// palette in the same place: on the GBA, the smoke a Pokémon comes out of
// turns into pieces of the "ball save" banner when Latios comes for the ball
// meanwhile. In the renderer's copy the place is the saver's, and the
// effect's tiles go where no sprite of the frame has its own.
extern const u8 gCatchMonAppearFx_Gfx[], gCatchTile_RevealTilesGfx[], gCatchTile_BurstStart_Gfx[],
    gCatchTile_BurstStage2_Gfx[], gCatchTile_BurstStage3_Gfx[], gCatchTile_BurstStage4_Gfx[];
extern const Palette gCatchMonAppearFx_Pal, gCatchTile_Reveal_Pal, gCatchTile_BurstStart_Pal,
    gCatchTile_BurstStage2_Pal, gCatchTile_BurstStage3_Pal, gCatchTile_BurstStage4_Pal;
extern const u8 gMainBoardBallSave_Gfx[], gMainBoardBallSaveLatios_Gfx[], gMainBoardBallSaveLatiosArm_Gfx[];
extern const Palette gBallSaver_Ruby_Pal, gBallSaver_Sapphire_Pal;

static void SplitSaverTiles(void)
{
    enum { TILE_COUNT = 1024 };
    const unsigned FX_TILE = (OBJ_VRAM_ADDR_FX_BASE - OBJ_VRAM0) / TILE_SIZE_4BPP; // addresses: no constant for clang
    static u8 split[VRAM_SIZE];
    const struct PinballGame *game = gCurrentPinballGame;
    bool8 appear = game->boardState == MAIN_BOARD_STATE_CATCH_EM_MODE
                   && game->boardSubState == CATCH_EM_SUBSTATE_ANIMATE_MON_APPEAR;
    const struct {
        u8 group;
        const u8 *tiles;
        const Palette *palette;
    } effects[] = {
        {FIELD_SG_18, appear ? gCatchMonAppearFx_Gfx : gCatchTile_RevealTilesGfx,
         appear ? &gCatchMonAppearFx_Pal : &gCatchTile_Reveal_Pal},
        {FIELD_SG_CATCH_BURST_LIGHTNING_STRIKE, gCatchTile_BurstStart_Gfx, &gCatchTile_BurstStart_Pal},
        {FIELD_SG_CATCH_BURST_TILE_FLASH_FX, gCatchTile_BurstStage2_Gfx, &gCatchTile_BurstStage2_Pal},
        {FIELD_SG_MAIN_TILE_BREAK, gCatchTile_BurstStage3_Gfx, &gCatchTile_BurstStage3_Pal},
        {FIELD_SG_CATCH_BURST_PANEL_ELECTRIFY_FX, gCatchTile_BurstStage4_Gfx, &gCatchTile_BurstStage4_Pal},
    };
    const u8 *source = NULL;
    const Palette *palette = NULL;
    bool8 used[TILE_COUNT] = {FALSE}, moving[NX_TABLE_MAX_SPRITES] = {FALSE};
    u32 banks = 0;
    unsigned a, i, k, from = 1;
    int bank;

    if (!gMain.spriteGroups[SG_BALL_SAVE_LATI].active)
        return;
    for (a = 0; a < sTable.actorCount; a++)
        for (k = 0; k < ARRAY_COUNT(effects); k++)
            if (sActorGroup[a] == gMain.fieldSpriteGroups[effects[k].group])
            {
                source = effects[k].tiles;
                palette = effects[k].palette;
                for (i = 0; i < sTable.actors[a].count; i++)
                    moving[sTable.actors[a].first + i] = TRUE;
            }
    if (source == NULL)
        return;

    memcpy(split, sBoardFrame.vram, sizeof(split));
    memcpy(split + (OBJ_VRAM_ADDR_FX_BASE - VRAM), gMainBoardBallSave_Gfx, SIZE_OF_VRAM_BALL_SAVER_BANNER_AND_MON_TILES);
    if (gMain.selectedField == FIELD_RUBY)
    {
        memcpy(split + (OBJ_VRAM_ADDR_LATIOS_BALL_SAVER_TILES - VRAM), gMainBoardBallSaveLatios_Gfx,
               SIZE_OF_VRAM_LATIOS_BALL_SAVER_TILES);
        memcpy(split + (OBJ_VRAM_ADDR_LATIOS_ARM_TILES - VRAM), gMainBoardBallSaveLatiosArm_Gfx,
               SIZE_OF_VRAM_LATIOS_ARM_TILES);
    }
    for (i = 0; i < sTable.spriteCount; i++)
    {
        const NxTableSprite *sprite = &sTable.sprites[i];

        if (moving[i])
            continue;
        banks |= 1u << (sprite->attr2 >> 12);
        for (k = SpriteTiles(sprite->attr0, sprite->attr1); k-- > 0;)
            used[((sprite->attr2 & 1023) + k) % TILE_COUNT] = TRUE;
    }
    for (i = 0; i < 128; i++)
    {
        const u16 *oam = sBoardFrame.oam + i * 4;

        if (!sBoardFrame.screenSprite[i] || (oam[0] & 0x300) == 0x200)
            continue;
        banks |= 1u << (oam[2] >> 12);
        for (k = SpriteTiles(oam[0], oam[1]); k-- > 0;)
            used[((oam[2] & 1023) + k) % TILE_COUNT] = TRUE;
    }
    for (bank = 15; bank >= 0 && (banks & (1u << bank)); bank--)
        ;
    for (i = 0; i < sTable.spriteCount; i++)
    {
        NxTableSprite *sprite = &sTable.sprites[i];
        int tile = (sprite->attr2 & 1023) - FX_TILE;
        unsigned count = SpriteTiles(sprite->attr0, sprite->attr1), run = 0;

        if (!moving[i])
            continue;
        for (; from < TILE_COUNT && run < count; from++)
            run = used[from] ? 0 : run + 1;
        if (bank < 0 || run < count || tile < 0)
        {
            // No room: out of sight rather than in another's tiles.
            sprite->attr0 = (sprite->attr0 & ~0x300) | 0x200;
            continue;
        }
        memcpy(split + (OBJ_VRAM0 - VRAM) + (from - count) * TILE_SIZE_4BPP, source + tile * TILE_SIZE_4BPP,
               count * TILE_SIZE_4BPP);
        sprite->attr2 = (sprite->attr2 & 0x0C00) | (from - count) | (bank << 12);
    }
    if (bank >= 0)
        memcpy(&sSandboxObjPalette[bank * 16], *palette, sizeof(Palette));
    memcpy(&sSandboxObjPalette[PAL_IX_LATI_BALL_SAVER * 16],
           gMain.selectedField == FIELD_RUBY ? gBallSaver_Ruby_Pal : gBallSaver_Sapphire_Pal, sizeof(Palette));
    sBoardFrame.vram = split;
}

#include "nx_classic_bridge.h"

static bool8 OnBoard(void)
{
    return gMain.mainState == STATE_GAME_MAIN && gMain.selectedField <= FIELD_SPHEAL;
}

/* Called at the frame boundary, before the VBlank handler: hands the table
 * to the next present, or the GBA picture (black while a board loads or
 * closes: a board is never shown as the GBA draws it). */
/* The 3D table is drawn this frame, in place of the GBA picture. */
bool8 NxBoard_Active(void)
{
    return BoardRendererActive();
}

// The whole table of the classic game going on: 256 columns, 512 rows.
bool8 NxBoard_ClassicTable(u32 *out)
{
    if (!BoardRendererActive() || !gNxClassic)
        return FALSE;
    NxClassic_Table(&sClassicFrame, out);
    return TRUE;
}

void NxBoard_Update(void)
{
    if (BoardRendererActive() && gNxClassic)
    {
        FillBoardFrame();
        FillClassicFrame();
        NxVideo_SetBoardFrame(NULL, NULL);
        NxVideo_SetClassicFrame(&sClassicFrame);
        sBoardShown = TRUE;
    }
    else if (BoardRendererActive())
    {
        NxVideo_SetClassicFrame(NULL);
        FillBoardFrame();
        FillTableState();
        if (gMain.selectedField == FIELD_DUSCLOPS)
            MaskDusclops();
        if (gMain.selectedField < MAIN_FIELD_COUNT)
            SplitSaverTiles();
        FillBosses();
        sBoardFrame.objPalette = sSandboxObjPalette;
        sSandboxPaletteValid = FALSE;
        NxVideo_SetBoardFrame(&sBoardFrame, &sTable);
        sBoardShown = TRUE;
    }
    else
    {
        NxVideo_SetBoardFrame(NULL, NULL);
        NxVideo_SetClassicFrame(NULL);
        sBoardShown = FALSE;
    }
    NxVideo_SetBlank(!sBoardShown && OnBoard());
}

/* The sandbox pass replays the entities' drawing on a copy of the game
 * state: whatever sound it would start is not real. The game's calls into
 * the sound engine are wrapped by the linker (Makefile, SOUND_WRAPPED). */
#define SANDBOXED(ret, name, params, args) \
    ret __real_##name params;              \
    ret __wrap_##name params               \
    {                                      \
        if (gPortSandbox)                  \
            return (ret)0;                 \
        return __real_##name args;         \
    }

#define SANDBOXED_VOID(name, params, args) \
    void __real_##name params;             \
    void __wrap_##name params              \
    {                                      \
        if (gPortSandbox)                  \
            return;                        \
        __real_##name args;                \
    }

SANDBOXED_VOID(m4aSongNumStart, (u16 n), (n))
SANDBOXED_VOID(m4aSongNumStartOrChange, (u16 n), (n))
SANDBOXED_VOID(m4aSongNumStartOrContinue, (u16 n), (n))
SANDBOXED_VOID(m4aSongNumStop, (u16 n), (n))
SANDBOXED_VOID(m4aSongNumContinue, (u16 n), (n))
SANDBOXED_VOID(m4aMPlayAllStop, (void), ())
SANDBOXED_VOID(m4aMPlayAllContinue, (void), ())
SANDBOXED_VOID(m4aMPlayStop, (struct MusicPlayerInfo *info), (info))
SANDBOXED_VOID(m4aMPlayContinue, (struct MusicPlayerInfo *info), (info))
SANDBOXED_VOID(m4aMPlayFadeOut, (struct MusicPlayerInfo *info, u16 speed), (info, speed))
SANDBOXED_VOID(m4aMPlayFadeOutTemporarily, (struct MusicPlayerInfo *info, u16 speed), (info, speed))
SANDBOXED_VOID(m4aMPlayFadeIn, (struct MusicPlayerInfo *info, u16 speed), (info, speed))
SANDBOXED_VOID(m4aMPlayImmInit, (struct MusicPlayerInfo *info), (info))
SANDBOXED_VOID(m4aMPlayTempoControl, (struct MusicPlayerInfo *info, u16 tempo), (info, tempo))
SANDBOXED_VOID(m4aMPlayVolumeControl, (struct MusicPlayerInfo *info, u16 tracks, u16 volume), (info, tracks, volume))
SANDBOXED_VOID(m4aMPlayPitchControl, (struct MusicPlayerInfo *info, u16 tracks, s16 pitch), (info, tracks, pitch))
SANDBOXED_VOID(m4aMPlayPanpotControl, (struct MusicPlayerInfo *info, u16 tracks, s8 pan), (info, tracks, pan))
SANDBOXED_VOID(MPlayStart, (struct MusicPlayerInfo *info, struct SongHeader *header), (info, header))
SANDBOXED_VOID(MPlayContinue, (struct MusicPlayerInfo *info), (info))
SANDBOXED_VOID(MPlayFadeOut, (struct MusicPlayerInfo *info, u16 speed), (info, speed))
SANDBOXED_VOID(PlayRumble, (int pattern), (pattern))
SANDBOXED(struct MusicPlayerInfo *, SetPokemonCryTone, (struct ToneData *tone), (tone))
