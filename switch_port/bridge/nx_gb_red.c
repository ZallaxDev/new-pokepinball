/*
 * The Red and Blue tables of the Game Boy game in Ruby and Sapphire's engine
 * (include/gb_table.h). Their walls, and where each thing is,
 * are the old tables'; what each thing does is what its counterpart does on the
 * Ruby board, by the same code:
 *
 *   Red's                    Blue's
 *   the three Voltorb        the three Shellder     the pond's bumpers (they uncover the Pokémon: a sixth
 *                                                   each blow, as on the old tables)
 *   Bellsprout               Cloyster               Sharpedo's hole (it starts the catch)
 *   the hole behind Ditto    Slowpoke               the shop's door, for evolution only
 *   the Digletts             Poliwag and Psyduck    the left side bumper (the travel)
 *   the left and right alleys                       the evolution's and the catch's arrows
 *   the lanes over the bumpers                      the ball's upgrade
 *   the CAVE lights and the slot                    the HOLE lights and the centre hole
 *   the spinner and Pikachu                         the same
 *   the rails over the travel's Pokémon             the bonus multiplier's button
 *
 * Red's Staryu opens and closes the roof over the Voltorb, and Blue's field
 * throws the ball to where something waits for it, as on the old tables.
 */
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include "global.h"
#include "main.h"
#include "m4a.h"
#include "agb_sram.h"
#include "functions.h"
#include "functions_ruby.h"
#include "constants/bg_music.h"
#include "constants/collision.h"
#include "constants/board/main_board.h"
#include "constants/board/prize_definitions.h"
#include "constants/board/ruby_states.h"
#include "nx_gameboy.h"
#include "nx_platform.h"
#include "nx_gb_mons.h"
#include "nx_ereader_bridge.h"
#include "nx_gb_red.h"
#include "nx_gb_species.h"
#include "nx_gb_walls.h"
#include "nx_gb_work.h"
#include "nx_sha1.h"

extern void ProcessRubyCollisionEvent(u8 triggerType, s16 *hasCollisionImpact, u16 *collisionAngle);
extern void DispatchRubyCatchModeInit(void);
extern void UpdateRubyCatchModeAnimation(void);
extern void DrawPikachuSpinner(void);
extern const struct HighScoreEntry gDefaultHighScores[MAIN_FIELD_COUNT][NUM_HIGH_SCORES];

u8 gGbTable;

// The old game's wall states (wStageCollisionState): bit 0, the roof over the
// Voltorb open; the rest, the launcher's lane open (0) or closed.
#define STATE_ROOF_OPEN 1
#define STATE_LANE_CLOSED 4
#define STATE_EVO_OPEN 2 // with the lane closed: Ditto, small
#define BLUE_LANE_CLOSED 1
#define STARYU_DELAY 20 // ticks from its hit to the roof's change, the old game's

static const u8 *sRom;
static GbWalls *sWalls[2][GB_WALLS_STATES]; // by table; under GB_WALLS_TOP_H, only the first one's
static GbDigletts *sDigletts; // Red's walls about them for the ball that has come down an alley
static u16 *sPictures[2][GB_WALLS_STATES];
static const u8 sStates[2][6] = {
    {0, STATE_ROOF_OPEN, STATE_LANE_CLOSED, STATE_LANE_CLOSED | STATE_ROOF_OPEN, STATE_LANE_CLOSED | STATE_EVO_OPEN,
     STATE_LANE_CLOSED | STATE_EVO_OPEN | STATE_ROOF_OPEN},
    {0, BLUE_LANE_CLOSED},
};
static const u8 sStateCount[2] = {6, 2};
#define ON_BLUE (gGbTable == GB_TABLE_BLUE)
#define WALLS sWalls[ON_BLUE]
struct GbTableState gGbState;
#define DIGLETT_REST 40
#define BLOW_TICKS 480 // a count drops by one: the old game's MAP_MOVE_FRAMES_COUNTER
#define FIELD_TICKS 300 // from one turn of the field to the next
#define FIELD_AFTER_BLOW (3 * 60 + 3)

// ── Places ──────────────────────────────────────────────────────────────
// The old game's object lists (*_stage_game_object_collision.asm): centre
// and half sizes, in its pixels; the lower half's are 136 rows down.

enum Spot
{
    SPOT_LEFT_TOP,     // the left alley's two ends at the top
    SPOT_LEFT_BOTTOM,
    SPOT_RIGHT_TOP,
    SPOT_RIGHT_BOTTOM,
    SPOT_STARYU_ALLEY, // the short one beside the left
    SPOT_STARYU_TOP,
    SPOT_UPGRADE_LEFT,
    SPOT_UPGRADE_CENTER,
    SPOT_UPGRADE_RIGHT,
    SPOT_SPINNER,
    SPOT_CATCH, // Bellsprout, Cloyster
    SPOT_EVO,   // behind Ditto, Slowpoke
    SPOT_CAVE_C,
    SPOT_CAVE_A,
    SPOT_CAVE_V,
    SPOT_CAVE_E,
    SPOT_PIKACHU_LEFT,
    SPOT_PIKACHU_RIGHT,
};

#define LOWER(y) (136 + (y))

typedef struct { u8 spot, x; s16 y; u8 w, h; } Spot;

#define SPOTS_BELOW \
    {SPOT_CAVE_C, 0x0E, LOWER(0x65), 5, 3}, \
    {SPOT_CAVE_A, 0x1E, LOWER(0x65), 5, 3}, \
    {SPOT_CAVE_V, 0x82, LOWER(0x65), 5, 3}, \
    {SPOT_CAVE_E, 0x92, LOWER(0x65), 5, 3}, \
    {SPOT_PIKACHU_LEFT, 0x0E, LOWER(0x7C), 3, 5}, \
    {SPOT_PIKACHU_RIGHT, 0x92, LOWER(0x7C), 3, 5}

static const Spot sRedSpots[] = {
    {SPOT_LEFT_TOP, 0x1C, 0x3C, 9, 9},
    {SPOT_LEFT_TOP, 0x2A, 0x44, 9, 9},
    {SPOT_LEFT_BOTTOM, 0x12, 0x7A, 9, 9},
    {SPOT_STARYU_ALLEY, 0x26, 0x84, 9, 9},
    {SPOT_STARYU_TOP, 0x25, 0x63, 9, 9},
    {SPOT_RIGHT_TOP, 0x7C, 0x44, 9, 9},
    {SPOT_RIGHT_TOP, 0x7F, 0x39, 9, 9},
    {SPOT_RIGHT_BOTTOM, 0x8E, 0x7A, 9, 9},
    {SPOT_UPGRADE_LEFT, 0x3A, 0x53, 6, 5},
    {SPOT_UPGRADE_CENTER, 0x50, 0x48, 6, 5},
    {SPOT_UPGRADE_RIGHT, 0x66, 0x49, 6, 5},
    {SPOT_SPINNER, 0x90, 0x6C, 8, 4},
    {SPOT_CATCH, 0x7B, 0x76, 6, 5},
    {SPOT_EVO, 0x12, 0x24, 3, 3},
    SPOTS_BELOW,
};

static const Spot sBlueSpots[] = {
    {SPOT_LEFT_TOP, 0x15, 0x43, 9, 9},
    {SPOT_LEFT_BOTTOM, 0x10, 0x8C, 9, 9},
    {SPOT_RIGHT_TOP, 0x8B, 0x43, 9, 9},
    {SPOT_RIGHT_BOTTOM, 0x8F, 0x8C, 9, 9},
    {SPOT_UPGRADE_LEFT, 0x37, 0x34, 6, 5},
    {SPOT_UPGRADE_CENTER, 0x4F, 0x2F, 6, 5},
    {SPOT_UPGRADE_RIGHT, 0x67, 0x35, 6, 5},
    {SPOT_SPINNER, 0x92, 0x6A, 8, 4},
    {SPOT_CATCH, 0x73, 0x78, 6, 5},
    {SPOT_EVO, 0x2C, 0x78, 6, 5},
    SPOTS_BELOW,
};

// What differs of the two: places in this one's pixels, speeds in 256ths of
// one for each of the ball's four steps in a frame.
static const struct
{
    const Spot *spots;
    u8 spotCount;
    struct { u8 x, y; } bumper[3];      // Voltorb, Shellder: the old game's
    s16 holeX, holeY;                   // from Ruby's Sharpedo to the hole that starts the catch
    s16 spitX, spitY, spitVX, spitVY;   // where it throws the ball
    s16 spinnerX, spinnerY;             // from Ruby's spinner to this one's
    s16 evoX, evoY, evoVX, evoVY;       // the hole where evolution starts, and how the ball leaves it
    // The evolution's items: eight of the old game's places (*EvolutionTrinketCoords), in its
    // pixels. (Ruby's draw is of eight: the first evolutions' items are in the first five.)
    u8 item[8][2];
} sTables[2] = {
    {sRedSpots, ARRAY_COUNT(sRedSpots), {{0x42, 0x66}, {0x5A, 0x5C}, {0x55, 0x78}}, -15, -37, 181, 181, 0, 179, -6, -17,
     32, 62, 0, 160, 
     {{0x16, 0x3E}, {0x77, 0x3E}, {0x06, 0x6D}, {0x83, 0x6D}, {0x51, 0x82}, {0x69, 0x82}, {0x29, LOWER(0x1F)}, {0x5F, LOWER(0x1F)}}},
    {sBlueSpots, ARRAY_COUNT(sBlueSpots), {{0x3A, 0x56}, {0x4F, 0x45}, {0x64, 0x56}}, -26, -40, 168, 181, -62, 0, -3, -19,
     71, 181, 62, 0, 
     {{0x05, 0x48}, {0x83, 0x48}, {0x44, 0x11}, {0x02, 0x6E}, {0x85, 0x6E}, {0x44, 0x88}, {0x29, LOWER(0x1F)}, {0x5F, LOWER(0x1F)}}},
};
#define TABLE sTables[ON_BLUE]

// ── The board ───────────────────────────────────────────────────────────

static int CurrentState(void)
{
    if (ON_BLUE)
        return gGbState.laneClosed ? BLUE_LANE_CLOSED : 0;
    if (gGbState.laneClosed && gGbState.evoOpen)
        return STATE_LANE_CLOSED | STATE_EVO_OPEN | (gGbState.roofOpen ? STATE_ROOF_OPEN : 0);
    return (gGbState.laneClosed ? STATE_LANE_CLOSED : 0) | (gGbState.roofOpen ? STATE_ROOF_OPEN : 0);
}

#ifdef NX_NO_TEST_ROM
// (A program that is to do the same whatever is around it.)
static const char *TestRom(void)
{
    return NULL;
}

static bool8 IsRedAndBlue(const u8 *rom)
{
    return FALSE;
}
#else
static const char *TestRom(void)
{
    const char *path = getenv("PINBALL_GB_ROM");

    return path != NULL && *path != 0 ? path : NULL;
}

// Whether it is the game, byte by byte, as the import asks of the player's
// (nx_gameboy.c): the walls and the lists are read from where that one has them.
static bool8 IsRedAndBlue(const u8 *rom)
{
    char hex[41];

    NxSha1_Hex(rom, GB_ROM_SIZE, hex, NULL);
    return strcmp(hex, "9402014d14969432142abfde728c6f1a10ee4dac") == 0;
}
#endif

// The ROM that the player added (nx_gameboy.h). For the tests that begin on the
// original's table select, where there is no choosing this table (the posing
// scripts, a game played on another platform): the one that PINBALL_GB_ROM names, read once.
static bool8 HaveRom(void)
{
    static u8 *sTest;
    const char *path = TestRom();
    FILE *file;

    if (NxGameBoy_Rom() != NULL)
        return (sRom = NxGameBoy_Rom()) != NULL;
    if (path == NULL)
        return FALSE;
    if (sTest == NULL)
    {
        sTest = malloc(GB_ROM_SIZE);
        file = fopen(path, "rb");
        if (sTest == NULL || file == NULL || fread(sTest, 1, GB_ROM_SIZE, file) != GB_ROM_SIZE
            || !IsRedAndBlue(sTest))
        {
            NxLog_Write(NX_LOG_ERROR, "gb: %s is not the Game Boy game, or cannot be read", path);
            free(sTest), sTest = NULL;
        }
        if (file != NULL)
            fclose(file);
    }
    return (sRom = sTest) != NULL;
}

// ── What is saved of it ─────────────────────────────────────────────────
#define PUSHES 5 // the ways that a ball at rest is pushed (GbRed_FreeBall)

// A game and the high scores, in parts of the save memory that the original
// leaves unused (nx_gb_species.c has another): Ruby's and Sapphire's are as
// they were, and a version without this table does not touch them.

#define RUBY_GAME_AT 0x544
#define GAME_AT 0x2000 // its size is the original's, 0x1410
#define STATE_AT 0x3410 // after it, the saved game's gGbState
#define SCORES_AT 0x3500
#define BLUE_AT 0x2000 // all of the Blue table's is that much further on
#define AT(table, place) ((place) + ((table) == GB_TABLE_BLUE ? BLUE_AT : 0))

struct SavedScores
{
    u8 mark[4];
    struct HighScoreEntry top[NUM_HIGH_SCORES];
    u32 sum; // with the others, 0
};

struct SavedState
{
    u8 mark[4];
    struct GbTableState state;
};

_Static_assert(STATE_AT + sizeof(struct SavedState) <= SCORES_AT, "it goes over the scores");

#define MOST_ENTRIES 100 // as the old game counts them

static const u8 sStateMark[4] = {'G', 'B', 'T', '9'};
static const u8 sMark[4] = {'G', 'B', 'S', '1'};
static struct SavedScores sScores;
static int sScoresOf; // the table

u32 GbTable_SavedGameAt(void)
{
    return gGbTable ? AT(gGbTable, GAME_AT) : RUBY_GAME_AT;
}

void GbRed_GameSaved(void)
{
    struct SavedState saved;

    memset(&saved, 0, sizeof(saved));
    memcpy(saved.mark, sStateMark, sizeof(saved.mark));
    saved.state = gGbState;
    WriteAndVerifySramFast((const u8 *)&saved, &SRAM_[AT(gGbTable, STATE_AT)], sizeof(saved));
}

// What was saved of a table's state, if it is this version's and whole: a
// number out of its table (a damaged file) would pick from beyond it.
static bool8 SavedState(int table, struct GbTableState *state)
{
    const u8 *saved = &SRAM_[AT(table, STATE_AT)];

    if (memcmp(saved, sStateMark, sizeof(sStateMark)) != 0)
        return FALSE;
    memcpy(state, saved + offsetof(struct SavedState, state), sizeof(*state));
    return state->nextBonus < GB_BONUS_COUNT && state->field <= GB_FIELD_LEFT && state->fieldBefore <= GB_FIELD_LEFT
        && state->blowSide < 2 && state->blows[0] <= 3 && state->blows[1] <= 3 && state->travelSide <= 2
        && state->downAlley <= (table == GB_TABLE_RED) && state->entries <= MOST_ENTRIES
        && state->lastCaught <= GB_SPECIES_COUNT && state->pushes < PUSHES
        && GbBonus_IsSound(&state->bonus);
}

bool8 GbRed_HasSavedGame(int table)
{
    struct GbTableState state;
    u32 valid;

    memcpy(&valid, &SRAM_[AT(table, GAME_AT)], sizeof(valid));
    // (With another state's mark, a test version's: there would be nothing on its board.)
    return valid == TRUE && SavedState(table, &state);
}

static u32 ScoresSum(void)
{
    u32 words[sizeof(sScores) / 4], sum = 0;

    memcpy(words, &sScores, sizeof(words));
    for (unsigned i = 0; i < ARRAY_COUNT(words); i++)
        sum += words[i];
    return sum;
}

struct HighScoreEntry *GbRed_Scores(int table)
{
    sScoresOf = table;
    memcpy(&sScores, &SRAM_[AT(table, SCORES_AT)], sizeof(sScores));
    if (memcmp(sScores.mark, sMark, sizeof(sMark)) != 0 || ScoresSum() != 0)
    {
        memcpy(sScores.mark, sMark, sizeof(sMark));
        memcpy(sScores.top, gDefaultHighScores[FIELD_RUBY], sizeof(sScores.top)); // (as every table's at first)
    }
    return sScores.top;
}

struct HighScoreEntry *GbTable_Scores(void)
{
    return gGbTable ? GbRed_Scores(gGbTable) : NULL;
}

void GbTable_KeepScores(void)
{
    sScores.sum = 0;
    sScores.sum = -ScoresSum();
    WriteAndVerifySramFast((const u8 *)&sScores, &SRAM_[AT(sScoresOf, SCORES_AT)], sizeof(sScores));
}

// The versions before this table was in the menu kept its game in Ruby's place,
// told by its mode's byte (nx_game_bridge.c): as Ruby's, its Pokémon would be
// others, and go into Ruby's Pokédex.
bool8 GbTable_CanContinue(void)
{
    return SRAM_[0x7FFF] != 2 && SRAM_[0x7FFF] != 3;
}

// ── Which table ─────────────────────────────────────────────────────────

static u8 sAsked;

void GbRed_Ask(int table)
{
    sAsked = table;
}

GbRedStart GbRed_MayStart(int table, bool8 first, bool8 fresh, bool8 slow)
{
    return GB_RED_GO;
}

int GbRed_Table(void)
{
    return sAsked ? sAsked : gGbTable;
}

bool8 GbRed_Playing(void)
{
    return GbRed_Table() != GB_TABLE_NONE;
}

// The next game is on the table that the menu asked for (GbRed_Ask). For
// tests, with PINBALL_GB_ROM, so is every new one on the Ruby board (Blue with
// PINBALL_GB_TABLE=blue). (The title's demonstration is one taken up again
// too, a recorded one.)
u8 GbTable_Next(bool8 saved)
{
    int asked = sAsked;

    if (!asked && !saved && gMain.selectedField == FIELD_RUBY && TestRom() != NULL)
    {
        const char *test = getenv("PINBALL_GB_TABLE");

        asked = test != NULL && strcmp(test, "blue") == 0 ? GB_TABLE_BLUE : GB_TABLE_RED;
    }
    return asked && gMain.mainState != STATE_GAME_IDLE && HaveRom() ? asked : GB_TABLE_NONE;
}

void GbTable_Choose(bool8 saved)
{
    gGbTable = GbTable_Next(saved);
    sAsked = GB_TABLE_NONE;
    if (!gGbTable)
    {
        if (!saved)
            NxEreader_NewGame();
        return;
    }
    GbSpecies_Load(sRom);
    memset(&gGbState, 0, sizeof(gGbState));
    gGbState.nextBonus = ON_BLUE ? GB_BONUS_MEOWTH : GB_BONUS_DIGLETT;
    if (saved)
        GbTable_Restore();
}

void GbTable_Restore(void)
{
    struct GbTableState state;

    if (gGbTable && SavedState(gGbTable, &state))
        gGbState = state;
}

const u8 *GbRed_Rom(void)
{
    return sRom;
}

// A table or a bonus board without its walls is no game: it ends here, with
// the reason.
void GbRed_NoMemory(const char *what)
{
    NxPlatform_Fatal(what);
}

// The i'th state of a table, if it is not made. FALSE: it has no more.
static bool8 MakeTable(const u8 *rom, int blue, int i)
{
    int state;
    GbWalls *walls;
    u16 *picture;

    if (i >= sStateCount[blue])
        return FALSE;
    state = sStates[blue][i];
    if (sWalls[blue][state] != NULL)
        return TRUE;
    walls = calloc(1, sizeof(GbWalls)), picture = calloc(256 * 512, sizeof(u16));
    if (!blue && sDigletts == NULL)
        sDigletts = malloc(sizeof(GbDigletts));
    if (walls == NULL || picture == NULL || (!blue && sDigletts == NULL))
    {
        free(walls), free(picture); // (GbRed_LoadBoard says it)
        return TRUE;
    }
    GbWalls_Table(rom, blue, state, i > 0 ? sWalls[blue][0] : NULL, walls);
    GbPicture_Table(rom, blue, state, picture);
    if (!blue && i == 0)
        GbWalls_DiglettsBack(rom, walls, sDigletts);
    sWalls[blue][state] = walls, sPictures[blue][state] = picture;
    return TRUE;
}

#ifndef NX_GB_NO_THREAD
// Everything of the two tables in turn, on another thread.
static bool MakeNext(int number)
{
    const u8 *rom = NxGameBoy_Rom();

    if (rom == NULL)
        return FALSE;
    for (int blue = 0; blue < 2; number -= sStateCount[blue++])
        if (number < sStateCount[blue])
            return MakeTable(rom, blue, number);
    return GbBonus_Make(rom, number);
}

void GbRed_Prepare(void)
{
    if (NxGameBoy_Rom() != NULL)
        NxGbWork_Start(MakeNext);
}
#endif

// The engine loads the Ruby board: its layout serves (the flippers, the
// launcher, the camera and the drain are in the same places), its walls do not.
void GbRed_LoadBoard(void)
{
    NxGbWork_Lock();
    for (int i = 0; MakeTable(sRom, ON_BLUE, i); i++)
        if (WALLS[sStates[ON_BLUE][i]] == NULL)
            GbRed_NoMemory("gb: no memory for the table"); // (without its walls there is no game on it)
    NxGbWork_Unlock();
    gGbState.laneClosed = FALSE;
}

void GbRed_SetCollisionConfig(s16 closed)
{
    gGbState.laneClosed = closed != 0;
}

// ── Collisions ──────────────────────────────────────────────────────────

// What Ruby's own code does with one of its triggers, as if the ball were at
// that column of its board: there it tells which of the things of a kind it is.
static void RubyEvent(u8 trigger, s16 x, bool8 lower, s16 *impact, u16 *angle)
{
    struct PinballGame *g = gCurrentPinballGame;
    s16 ballX = g->ball->positionQ0.x;
    u8 half = g->ballInLowerHalf;

    g->ball->positionQ0.x = x, g->ballInLowerHalf = lower;
    ProcessRubyCollisionEvent(trigger, impact, angle);
    g->ball->positionQ0.x = ballX, g->ballInLowerHalf = half;
}

static void CloseLane(void)
{
    if (gGbState.laneClosed)
        return;
    SetBoardCollisionConfig(1);
    gCurrentPinballGame->boardCollisionConfigChanged = TRUE;
}

static void PointField(int way)
{
    gGbState.field = way;
    if (way == GB_FIELD_LEFT || way == GB_FIELD_RIGHT)
        gGbState.fieldBefore = way;
}

// The ball is in a hole: at rest there.
static void Trap(int trap, s16 *impact)
{
    struct PinballGame *g = gCurrentPinballGame;

    g->ballCatchState = trap;
    g->collisionResolutionState = COLLISION_RESOLUTION_STATE_STOP_BALL;
    *impact = TRUE;
    gGbState.fieldDown = TRUE, gGbState.fieldTicks = 0;
    PointField(GB_FIELD_DOWN);
}

// Slowpoke swallows the ball at any time, and Ditto lets it by only for this:
// with the three arrows, whoever has been caught.
#define EVO_READY (gCurrentPinballGame->evoArrowProgress > 2 && (BoardNotInActivityMode))
#define SWALLOW_TICKS 60 // with nothing caught, or not ready

// The old game's evolution is of any of those caught. Ruby's shows those that
// can evolve; with none of them, the last one, who only gives a bonus.
static bool8 EvoStarts(void)
{
    struct PinballGame *g = gCurrentPinballGame;

    if (!EVO_READY)
        return FALSE;
    if (g->evolvablePartySize <= 0 && gGbState.lastCaught != 0)
    {
        g->evolvablePartySpecies[0] = gGbState.lastCaught - 1;
        g->evolvablePartySize = 1;
    }
    return g->evolvablePartySize > 0;
}

// (Among those that can evolve there is no other that does not.)
static bool8 IsNobody(void)
{
    return gCurrentPinballGame->evolvablePartySize == 1
        && GbSpecies_Info(gCurrentPinballGame->evolvablePartySpecies[0])->evolutionTarget >= SPECIES_NONE;
}

// (By their names, in GB_FLAT_...'s order: a script reads them here.)
#define NOBODY_POINTS 1000000
#define TOP_UPGRADE_POINTS 1000000
#define TOP_EXTRA_BALL_POINTS 10000000
static const u32 sFlat[GB_FLAT_COUNT] = {NOBODY_POINTS, TOP_UPGRADE_POINTS, TOP_EXTRA_BALL_POINTS};

void GbRed_GiveFlat(int kind)
{
    if (gGbTable)
        gGbState.flat |= 1 << kind;
}

static int NextFlat(void)
{
    if (gGbTable && gCurrentPinballGame->scoreAddedInFrame == 0)
        for (int i = 0; i < GB_FLAT_COUNT; i++)
            if (gGbState.flat >> i & 1)
                return i;
    return -1;
}

u32 GbRed_NextFlat(void)
{
    int kind = NextFlat();

    return kind < 0 ? 0 : sFlat[kind];
}

u32 GbRed_TakeFlat(void)
{
    int kind = NextFlat();

    if (kind < 0)
        return 0;
    gGbState.flat &= ~(1 << kind);
    return sFlat[kind];
}

bool8 GbRed_NobodyEvolves(void)
{
    struct PinballGame *g = gCurrentPinballGame;

    if (!IsNobody())
        return FALSE;
    g->eventTimerType = EVENT_TIMER_MODE_COMPLETED;
    GbRed_GiveFlat(GB_FLAT_NOBODY);
    m4aSongNumStart(MUS_SUCCESS2);
    g->stageTimer = 280; // (what comes once the evolved one has been shown)
    g->boardSubState = EVOLUTION_SUBSTATE_SHOWCASE_EVOLVED_FORM;
    return TRUE;
}

// He leaves the ones that can evolve once it is over, however it was.
static void EndNobody(void)
{
    struct PinballGame *g = gCurrentPinballGame;

    if (!IsNobody() || g->ballCatchState == TRAP_EVO_SHOP_HOLE || g->boardState == MAIN_BOARD_STATE_EVO_MODE
        || g->nextBoardState == MAIN_BOARD_STATE_EVO_MODE)
        return;
    g->evolvablePartySize = 0;
}

#define SLOWPOKE_POINTS 10000

// The ways of a travel: the left alley, Staryu's and Slowpoke are the left one's,
// the right alley, Bellsprout and Cloyster the right one's; the other's do not
// count (map_move.asm). A way taken opens the cave, which has to be entered.
_Static_assert(TRAVEL_ROLLOVER_TRIGGER_HIT_ZONE_LEFT == 1 && TRAVEL_ROLLOVER_TRIGGER_HIT_ZONE_RIGHT == 2, "travelSide's");

static void TakeWay(int side)
{
    if (gCurrentPinballGame->boardState == MAIN_BOARD_STATE_TRAVEL_MODE && (gGbState.travelSide == side || gGbState.travelSide == 0))
        gCurrentPinballGame->travelRolloverTriggerHitZone = side;
}

_Static_assert((int)GB_ALLEY_LEFT == TRAVEL_ROLLOVER_TRIGGER_HIT_ZONE_LEFT && (int)GB_ALLEY_RIGHT == TRAVEL_ROLLOVER_TRIGGER_HIT_ZONE_RIGHT, "sides");

// An alley counts from its lower end to its upper one, wherever the ball has been
// between them (wLeftAlleyTrigger and the other two). Ruby's own event asks for
// the last place that it touched: it is told the alley's end, or none.
static void TouchAlleyTop(int side, s16 *impact, u16 *angle)
{
    s8 way = gCurrentPinballGame->travelRolloverTriggerHitZone;

    gCurrentPinballGame->ballCollisionZone = gGbState.alley != side ? RUBY_ZONE_COIN_LANE_TOP
        : side == GB_ALLEY_LEFT ? RUBY_ZONE_EVO_LANE_BOTTOM : RUBY_ZONE_GET_LANE_BOTTOM;
    if (gGbState.alley == side)
        gGbState.alley = GB_ALLEY_NONE;
    RubyEvent(RUBY_TRIGGER_UPPER_LANE_ROLLOVER, side == TRAVEL_ROLLOVER_TRIGGER_HIT_ZONE_LEFT ? 40 : 210, FALSE, impact, angle);
    if (gGbState.travelSide != 0 && gGbState.travelSide != side)
        gCurrentPinballGame->travelRolloverTriggerHitZone = way;
}

// An upgrade lane counts as the ball comes onto it, and none does while they
// blink. Red's, only with the roof over the Voltorbs open, and a light stays;
// on Blue one that is lit goes out, for the same points.
#define UPGRADE_NOW 0x80
static void TouchUpgrade(int lane, s16 *impact, u16 *angle)
{
    struct PinballGame *g = gCurrentPinballGame;
    bool8 enters = (gGbState.upgradeLane & ~UPGRADE_NOW) != lane + 1;

    gGbState.upgradeLane = (lane + 1) | UPGRADE_NOW;
    if (!enters || g->ballPowerUpAnimActive || (!ON_BLUE && !gGbState.roofOpen))
        return;
    gGbState.alley = GB_ALLEY_NONE;
    if (ON_BLUE && g->ballPowerUpLight[lane])
    {
        g->ballPowerUpLight[lane] = FALSE;
        g->ballCollisionZone = RUBY_ZONE_LEFT_BALL_UPGRADE_LANE + lane;
        g->scoreAddedInFrame = SCORE_BALL_UPGRADE_LIGHT_ACTIVATED;
    }
    else
        RubyEvent(RUBY_TRIGGER_UPPER_LANE_ROLLOVER, 117 + lane * 21, FALSE, impact, angle);
}

// The ball that comes down one of Red's side alleys goes by the Diglett, as in
// the old game; any other finds it where the old game has it.
static void ComesDownAlley(void)
{
    if (!ON_BLUE && gCurrentPinballGame->ball->velocity.y > 0)
        gGbState.downAlley = TRUE;
}

// Until it is under the Diglett, or away from the alley's side, or goes up again;
// and is not where the Diglett will be.
static void UpdateDownAlley(void)
{
    const struct BallState *ball = gCurrentPinballGame->ball;
    int x = ball->positionQ1.x, y = ball->positionQ1.y;

    if (!gGbState.downAlley || (y < GB_DIGLETTS_TOP + GB_DIGLETTS_H && ball->velocity.y >= 0 && (x < GB_TO_X(60) || x > GB_TO_X(99))))
        return;
    if (x < 0 || x >= GB_WALLS_W || y < GB_DIGLETTS_TOP || y >= GB_DIGLETTS_TOP + GB_DIGLETTS_H
        || WALLS[0] == NULL || WALLS[0]->cell[y][x] == 0)
        gGbState.downAlley = FALSE;
}

// The ball goes into Bellsprout, or into Slowpoke or Cloyster, which share one
// count (the old game's own slip): every 25 with the same ball, an extra one.
static void CountEntry(void)
{
    if (gGbState.entries < MOST_ENTRIES && ++gGbState.entries % 25 == 0)
        gCurrentPinballGame->oneUpAnimTimer = 90;
}

void GbRed_BallLost(void)
{
    gGbState.entries = 0;
}

static void TouchSpot(int spot, s16 *impact, u16 *angle)
{
    struct PinballGame *g = gCurrentPinballGame;

    switch (spot)
    {
    case SPOT_LEFT_TOP:
        TouchAlleyTop(TRAVEL_ROLLOVER_TRIGGER_HIT_ZONE_LEFT, impact, angle);
        break;
    case SPOT_LEFT_BOTTOM:
        CloseLane();
        ComesDownAlley();
        gGbState.alley = GB_ALLEY_LEFT;
        RubyEvent(RUBY_TRIGGER_LOWER_LANE_ROLLOVER, 40, FALSE, impact, angle);
        break;
    case SPOT_STARYU_ALLEY:
        CloseLane();
        gGbState.alley = GB_ALLEY_STARYU;
        g->ballCollisionZone = RUBY_ZONE_COIN_LANE_BOTTOM;
        break;
    case SPOT_STARYU_TOP:
        if (gGbState.alley == GB_ALLEY_STARYU)
            TakeWay(TRAVEL_ROLLOVER_TRIGGER_HIT_ZONE_LEFT), gGbState.alley = GB_ALLEY_NONE;
        g->ballCollisionZone = RUBY_ZONE_COIN_LANE_TOP;
        break;
    case SPOT_RIGHT_TOP:
        TouchAlleyTop(TRAVEL_ROLLOVER_TRIGGER_HIT_ZONE_RIGHT, impact, angle);
        break;
    case SPOT_RIGHT_BOTTOM:
        CloseLane();
        ComesDownAlley();
        gGbState.alley = GB_ALLEY_RIGHT;
        RubyEvent(RUBY_TRIGGER_LOWER_LANE_ROLLOVER, 210, FALSE, impact, angle);
        break;
    case SPOT_UPGRADE_LEFT:
    case SPOT_UPGRADE_CENTER:
    case SPOT_UPGRADE_RIGHT:
        TouchUpgrade(spot - SPOT_UPGRADE_LEFT, impact, angle);
        break;
    case SPOT_SPINNER:
        RubyEvent(RUBY_TRIGGER_PIKA_CHARGE_SPINNER, 216, FALSE, impact, angle);
        break;
    case SPOT_CAVE_C:
        RubyEvent(RUBY_TRIGGER_HOLE_ROLLOVER, 32, TRUE, impact, angle);
        break;
    case SPOT_CAVE_A:
        RubyEvent(RUBY_TRIGGER_HOLE_ROLLOVER, 58, TRUE, impact, angle);
        break;
    case SPOT_CAVE_V:
        RubyEvent(RUBY_TRIGGER_HOLE_ROLLOVER, 180, TRUE, impact, angle);
        break;
    case SPOT_CAVE_E:
        RubyEvent(RUBY_TRIGGER_HOLE_ROLLOVER, 205, TRUE, impact, angle);
        break;
    case SPOT_PIKACHU_LEFT:
        RubyEvent(RUBY_TRIGGER_CONDITIONAL_ACTIVATION, 34, TRUE, impact, angle);
        break;
    case SPOT_PIKACHU_RIGHT:
        RubyEvent(RUBY_TRIGGER_CONDITIONAL_ACTIVATION, 205, TRUE, impact, angle);
        break;
    case SPOT_CATCH:
        if (g->collisionCooldownTimer == 0 && g->ballCatchState == NOT_TRAPPED)
        {
            Trap(TRAP_CATCH_HOLE, impact), DispatchRubyCatchModeInit(), TakeWay(TRAVEL_ROLLOVER_TRIGGER_HIT_ZONE_RIGHT);
            CountEntry();
            gGbState.slotCatch = 0; // (a catch from here is by the arrows, even had the slot's not started)
        }
        break;
    case SPOT_EVO:
        if (g->collisionCooldownTimer != 0 || g->ballCatchState != NOT_TRAPPED || gMain.modeChangeFlags != MODE_CHANGE_NONE
            || (!ON_BLUE && CurrentState() < (STATE_LANE_CLOSED | STATE_EVO_OPEN)))
            break;
        gGbState.evoStarts = EvoStarts();
        // (Not one that finds the three arrows and starts nothing: nobody to evolve, or a catch or a travel going on,
        // which keeps them aside.)
        if (ON_BLUE && (gGbState.evoStarts
                        || (g->boardState < MAIN_BOARD_STATE_ACTIVITY_BASE ? g->evoArrowProgress : g->arrowProgressPreserved) < 3))
            CountEntry();
        Trap(TRAP_EVO_SHOP_HOLE, impact);
        TakeWay(TRAVEL_ROLLOVER_TRIGGER_HIT_ZONE_LEFT); // (Slowpoke: Ditto is there in a travel)
        m4aSongNumStart(SE_SHARPEDO_BITE);
        PlayRumble(8);
        if (gGbState.evoStarts)
        {
            g->evolutionShopActive = TRUE; // (there is no sign to turn)
            DispatchRubyCatchModeInit();
        }
        else
        {
            g->modeAnimTimer = SWALLOW_TICKS;
            g->ballUpgradeTimerPaused = TRUE;
            g->scoreAddedInFrame = SLOWPOKE_POINTS;
        }
        break;
    }
}

// The old game's wheel has as many turns, one for each time that the slot is
// entered, and goes round from the same one (SlotRewardSets). For each place of
// coins, of its prizes at that turn the one that this wheel has fewest of and
// not beside it.
int GbRed_SlotPrize(int level, int slot, int prize)
{
    static const u8 instead[] = {
        PRIZE_PICHU_SAVER, PRIZE_START_CATCH_MODE, PRIZE_RANDOM_BONUS_MULTIPLIER, PRIZE_START_EVO_MODE,
        PRIZE_60_SEC_BALL_SAVER, PRIZE_RANDOM_BONUS_MULTIPLIER, PRIZE_RANDOM_BONUS_MULTIPLIER, PRIZE_RANDOM_BONUS_MULTIPLIER,
        PRIZE_START_EVO_MODE, PRIZE_BALL_UPGRADE_BASE, PRIZE_RANDOM_BONUS_MULTIPLIER, PRIZE_60_SEC_BALL_SAVER,
        PRIZE_RANDOM_BONUS_MULTIPLIER, PRIZE_START_EVO_MODE, PRIZE_BIG_POINT_BONUS, PRIZE_PICHU_SAVER,
        PRIZE_60_SEC_BALL_SAVER, PRIZE_RANDOM_BONUS_MULTIPLIER, PRIZE_60_SEC_BALL_SAVER, PRIZE_BALL_UPGRADE_BASE,
        PRIZE_RANDOM_BONUS_MULTIPLIER, PRIZE_60_SEC_BALL_SAVER, PRIZE_RANDOM_BONUS_MULTIPLIER, PRIZE_60_SEC_BALL_SAVER,
        PRIZE_60_SEC_BALL_SAVER,
    };
    _Static_assert(ARRAY_COUNT(instead) == 25, "a turn each");

    if (prize < PRIZE_10_COINS || prize > PRIZE_50_COINS)
        return prize;
    // (Two turns have coins twice.)
    if (level == 4 && slot == 0)
        return PRIZE_START_BONUS_MODE_ANY;
    if (level == 13 && slot == 1)
        return PRIZE_60_SEC_BALL_SAVER;
    return instead[level];
}

static bool8 TravelCalled(void)
{
    return gGbState.blows[0] == 3 || gGbState.blows[1] == 3;
}

// The engine has one count, Gulpin's: it is lent the count of the one struck,
// to add to it by its own rules (GbRed_UpdateEntityLogic). While a travel lasts
// they are down, both, and there is nothing to strike (UpdateMapMove_RedField).
static void StrikeDiglett(int side)
{
    struct PinballGame *g = gCurrentPinballGame;

    if (g->boardState == MAIN_BOARD_STATE_TRAVEL_MODE)
        return;
    if (gGbState.diglettTimer[side] == 0)
    {
        g->linooneSideBumperHitFlag = SIDE_COLLISION_LEFT;
        gGbState.blowSide = side;
        gGbState.blowTicks[side] = BLOW_TICKS;
        if (!TravelCalled())
            g->travelTrackerCount = g->gulpinDisplayedLevel = gGbState.blows[side];
    }
    gGbState.diglettTimer[side] = DIGLETT_REST;
}

// Without another blow each count goes down, by one every eight seconds; the
// one that called the travel stays until the ball has taken a way.
static void UpdateBlows(void)
{
    for (int side = 0; side < 2; side++)
    {
        if (gGbState.diglettTimer[side] != 0)
            gGbState.diglettTimer[side]--;
        if (gGbState.blows[side] == 3)
        {
            if (gCurrentPinballGame->travelTrackerCount == 0)
                gGbState.blows[side] = 0;
        }
        else if (gGbState.blows[side] != 0 && --gGbState.blowTicks[side] == 0)
            gGbState.blows[side]--, gGbState.blowTicks[side] = BLOW_TICKS;
    }
}

// ── For the tests (nx_game_bridge.c) ────────────────────────────────────

void GbRed_StrikeDiglett(int side)
{
    StrikeDiglett(side);
}

void GbRed_Log(void)
{
    const struct PinballGame *g = gCurrentPinballGame;

    NxLog_Write(NX_LOG_INFO, "gb table %d: board %d.%d, ball %d,%d trap %d, arrows %d %d, party %d, ditto %d, field %d, blows %d %d, way %d,"
        " tiles %d, cave %d, lights %d%d%d roof %d, species %d, area %d, balls %d, score %u, type %d, lives %d, entries %d, slot %d",
        gGbTable, g->boardState, g->boardSubState, g->ball->positionQ0.x, g->ball->positionQ0.y, g->ballCatchState, g->evoArrowProgress,
        g->catchArrowProgress, g->evolvablePartySize, gGbState.evoOpen, gGbState.field, gGbState.blows[0], gGbState.blows[1],
        g->travelRolloverTriggerHitZone, g->travelArrowTiles[0], g->trapAnimState, g->ballPowerUpLight[0], g->ballPowerUpLight[1],
        g->ballPowerUpLight[2], gGbState.roofOpen, g->currentSpecies, g->area, g->monProgressTowardsBonusCount, g->scoreLo,
        g->ballUpgradeType, g->numLives, gGbState.entries, g->allHolesLit);
}

void GbRed_LogWild(void)
{
    static u16 times[SPECIES_NONE + 1];
    struct PinballGame *g = gCurrentPinballGame;
    char line[600];

    for (int arrows = 1; arrows <= 3; arrows++) // (1: the slot's)
    {
        int at = 0;

        memset(times, 0, sizeof(times));
        for (int i = 0; i < 1600; i++)
        {
            g->catchModeArrows = arrows;
            if (arrows == 1)
                GbSpecies_SlotCatch();
            BuildSpeciesWeightsForCatchEmMode();
            PickSpeciesForCatchEmMode();
            times[g->currentSpecies]++;
        }
        for (int i = 0; i < SPECIES_NONE && at < (int)sizeof(line) - 16; i++)
            if (times[i] != 0)
                at += snprintf(line + at, sizeof(line) - at, " %d:%d", i + 1, times[i]);
        NxLog_Write(NX_LOG_INFO, "gb wild: area %d, %d arrows (1, the slot):%s", g->area, arrows, at != 0 ? line : "");
    }
}

static void TouchObject(int object, const struct Vector16 *at, s16 *impact, u16 *angle)
{
    struct PinballGame *g = gCurrentPinballGame;

    switch (object)
    {
    case GB_OBJECT_VOLTORB:
    {
        int nearest = 0, distance = 0x7FFFFFFF;

        for (int i = 0; i < 3; i++)
        {
            int dx = at->x - GB_TO_X(TABLE.bumper[i].x), dy = at->y - GB_TO_Y(TABLE.bumper[i].y);

            if (dx * dx + dy * dy < distance)
                distance = dx * dx + dy * dy, nearest = i;
        }
        g->pondBumperStates[nearest] = 107;
        if (g->bumperHitCountdown <= 0)
            g->bumperHitCountdown = 2;
        if (!gGbState.fieldDown)
        {
            gGbState.fieldDown = TRUE;
            if (gGbState.field == GB_FIELD_UP)
                PointField(GB_FIELD_DOWN), gGbState.fieldTicks = FIELD_AFTER_BLOW;
        }
        break;
    }
    case GB_OBJECT_DIGLETT:
        StrikeDiglett(g->ball->positionQ0.x > 120);
        break;
    case GB_OBJECT_MULTIPLIER:
        RubyEvent(RUBY_TRIGGER_TARGET_SWITCH, 150, FALSE, impact, angle);
        break;
    case GB_OBJECT_STARYU:
        if (gGbState.staryuTimer != 0)
            break;
        gGbState.staryuTimer = STARYU_DELAY;
        g->scoreAddedInFrame = SCORE_RUBY_POND_CHANGE_BUTTON;
        m4aSongNumStart(SE_TRIGGER_BUTTON_HIT);
        break;
    }
}

// What the ball does at a cell of nx_gb_walls.h, as CollisionCheck_Ruby has it.
s16 GbRed_Bounce(u16 cell, u16 *collisionAngle)
{
    struct PinballGame *g = gCurrentPinballGame;
    u16 kind = cell & COLLISION_TYPE_MASK;

    if (kind == BOARD_COLLISION_TYPE_NONE)
        return FALSE;
    g->collisionBounceBehaviorType = kind - 1;
    *collisionAngle = cell & COLLISION_ANGLE_MASK;
    if (kind != BOARD_COLLISION_TYPE_NORMAL && kind != BOARD_COLLISION_TYPE_OUTER_WALL)
    {
        g->collisionResolutionState = COLLISION_RESOLUTION_STATE_PIXEL_WALK_ONE_STEP;
        return TRUE;
    }
    g->collisionResolutionState = COLLISION_RESOLUTION_STATE_PIXEL_WALK_CONTINUING;
    // On flat ground the ball does not stay still, but at the launcher.
    if (*collisionAngle >= ANGLE_UP_RANGE_MIN && *collisionAngle <= ANGLE_UP_RANGE_MAX
        && (g->ball->positionQ0.x < gBoardConfig.fieldLayout.ballSpawnX - 8
            || g->ball->positionQ0.y < gBoardConfig.fieldLayout.ballSpawnY - 8))
    {
        if (g->ball->spinSpeed == 0)
        {
            bool8 right = gMain.systemFrameCount & 1;

            g->ball->spinAcceleration = right ? ANGLE_UP_RIGHT_SPIN_BOOST : ANGLE_UP_LEFT_SPIN_BOOST;
            g->ball->spinSpeed = right ? 1 : -1;
        }
        *collisionAngle = g->ball->spinSpeed > 0 ? ANGLE_UP_RIGHT_BOUNCE : ANGLE_UP_LEFT_BOUNCE;
    }
    return TRUE;
}

// CollisionCheck_Ruby on this table's walls.
s16 CollisionCheck_GbRed(struct Vector16 *at, u16 *collisionAngle)
{
    const GbWalls *walls = WALLS[at->y < GB_WALLS_TOP_H ? CurrentState() : 0];
    const u16 *cells;
    const u8 *objects;
    s16 impact;

    gCurrentPinballGame->ball->spinAcceleration = SPIN_BOOST_NONE;
    if (walls == NULL || at->x < 0 || at->x >= GB_WALLS_W || at->y < 0 || at->y >= GB_WALLS_H)
        return FALSE;
    cells = walls->cell[at->y], objects = walls->object[at->y];
    if (gGbState.downAlley && at->y >= GB_DIGLETTS_TOP && at->y < GB_DIGLETTS_TOP + GB_DIGLETTS_H)
        cells = sDigletts->cell[at->y - GB_DIGLETTS_TOP], objects = sDigletts->object[at->y - GB_DIGLETTS_TOP];
    impact = GbRed_Bounce(cells[at->x], collisionAngle);
    if (impact)
        TouchObject(objects[at->x], at, &impact, collisionAngle);
    if (at->x >= GB_LANE_X && at->y >= GB_LANE_FOOT - 2)
    {
        gGbState.alley = GB_ALLEY_NONE;
        RubyEvent(RUBY_TRIGGER_BALL_LAUNCH_POSITION, 242, TRUE, &impact, collisionAngle);
    }
    for (const Spot *s = TABLE.spots; s < TABLE.spots + TABLE.spotCount; s++)
        if (abs(at->x - GB_TO_X(s->x)) * 10 < s->w * GB_SCALE_10 && abs(at->y - GB_TO_Y(s->y)) * 10 < s->h * GB_SCALE_10)
            TouchSpot(s->spot, &impact, collisionAngle);
    return impact;
}

// ── The Blue table's field ──────────────────────────────────────────────

// What it gives the ball in one of the engine's steps. Against its gravity it
// is as strong as against the old game's: 3 in the four steps of a frame, that
// had 11 in one.
void GbRed_Pull(void)
{
    struct BallState *ball = gCurrentPinballGame->ball;
    int x, y;

    if (!ON_BLUE || gCurrentPinballGame->ballPhysicsState != BALL_PHYSICS_NORMAL
        || !GbWalls_Field(sRom, gGbState.field, (ball->positionQ1.x * 10 - GB_AXIS_X10) / GB_SCALE_10 + 80,
                          (ball->positionQ1.y - GB_PIVOT_Y) * 10 / GB_SCALE_10 + 276 - 16, &x, &y))
        return;
    ball->velocity.x += x * 3 / 44, ball->velocity.y += y * 3 / 44;
}

// UpdateForceFieldDirection: it turns to whoever is waiting for the ball, by
// turns if both are, and between one time and the next it is at rest, up (or
// down). Evolution's items are on both sides; a travel's good way, on one.
static void UpdateField(void)
{
    struct PinballGame *g = gCurrentPinballGame;
    bool8 aside = gGbState.field == GB_FIELD_LEFT || gGbState.field == GB_FIELD_RIGHT;
    bool8 left, right;

    if (g->boardState == MAIN_BOARD_STATE_TRAVEL_MODE)
        left = gGbState.travelSide == 1, right = gGbState.travelSide == 2;
    else if (g->boardState == MAIN_BOARD_STATE_EVO_MODE)
        left = right = TRUE;
    else
        left = EVO_READY, right = g->catchArrowProgress >= 2 && (BoardNotInActivityMode);

    if (g->ball->positionQ1.y > GB_WALLS_TOP_H && gGbState.fieldDown) // (its screen was made anew)
    {
        gGbState.fieldDown = FALSE;
        if (gGbState.field == GB_FIELD_DOWN)
            gGbState.field = GB_FIELD_UP;
    }
    if (++gGbState.fieldTicks < FIELD_TICKS)
        return;
    gGbState.fieldTicks = 0;
    if (!left || !right)
        gGbState.fieldBefore = GB_FIELD_UP;
    if (!aside && right && !(left && gGbState.fieldBefore == GB_FIELD_RIGHT))
        PointField(GB_FIELD_RIGHT);
    else if (!aside && left)
        PointField(GB_FIELD_LEFT);
    else
        PointField(gGbState.fieldDown ? GB_FIELD_DOWN : GB_FIELD_UP);
}

// ── What is on it ───────────────────────────────────────────────────────

// Ruby's own that this table does not have.
void GbRed_HideSprites(void)
{
    static const u8 groups[] = {
        SG_RUBY_HATCH_EGG, SG_RUBY_CYNDAQUIL, SG_RUBY_HATCH_CAVE, SG_RUBY_CHIKORITA, SG_RUBY_GULPIN_STACK, SG_RUBY_MAKUHITA,
        SG_RUBY_LINOONE_LEFT, SG_RUBY_LINOONE_RIGHT, SG_RUBY_WHISCASH, SG_RUBY_MART_DOOR, SG_RUBY_RAMP_PRIZE, SG_RUBY_NUZLEAF,
        SG_RUBY_BUMPERS, SG_RUBY_SHARPEDO, SG_RUBY_SPOINK_LAUNCHER, // (this table's own: LookOfRed)
    };

    for (unsigned i = 0; i < ARRAY_COUNT(groups); i++)
        gMain.spriteGroups[groups[i]].active = FALSE;
}

// A thing of Ruby's drawn that much away from where it is there.
static void DrawAway(void (*draw)(void), s16 dx, s16 dy)
{
    gCurrentPinballGame->cameraXOffset -= dx, gCurrentPinballGame->cameraYOffset -= dy;
    draw();
    gCurrentPinballGame->cameraXOffset += dx, gCurrentPinballGame->cameraYOffset += dy;
}

static void PlaceBumpers(void)
{
    // (A bumper's place is 8 and 9 pixels up and left of its centre.)
    for (int i = 0; i < 3; i++)
    {
        gCurrentPinballGame->rubyBumperLogicPosition[i].x = (GB_TO_X(TABLE.bumper[i].x) / 2 - 8) * 10;
        gCurrentPinballGame->rubyBumperLogicPosition[i].y = (GB_TO_Y(TABLE.bumper[i].y) / 2 - 9) * 10;
    }
}

// InitFrameProcess3_BoardLogic_RubyBoard, with what this table has of it.
void GbRed_InitBoardLogic(void)
{
    struct PinballGame *g = gCurrentPinballGame;

    g->catchModeArrows = 2;
    g->lastCatchSpecies = SPECIES_NONE; // (0 is Bulbasaur)
    PlaceBumpers();
    g->pondBumperStates[0] = g->pondBumperStates[1] = g->pondBumperStates[2] = 0;
    g->rubyPondState = RUBY_POND_STATE_CHINCHOU_STAGGERED;
    RubyPondTriBumperHandleHitAndDraw();

    g->pikachuSpinFrame = 0;
    g->pikachuSpinPrevFrame = TRUE;
    UpdatePikachuChargeCounter();
    ProcessChargeIndicator();
    DrawAway(DrawPikachuSpinner, TABLE.spinnerX, TABLE.spinnerY);
    g->chargeIndicatorScaleX = 256;
    g->chargeIndicatorScaleY = 256;
    DrawBoardEdgeBanner();
}

// UpdateRubyBoardEntityRendering.
void GbRed_UpdateEntityRendering(void)
{
    struct PinballGame *g = gCurrentPinballGame;

    ProcessBannerCameraTransition();
    AnimateOneUpSprite();
    if (CAMERA_BAND(g->cameraYViewport < 220))
    {
        PlaceBumpers();
        RubyPondTriBumperHandleHitAndDraw();
        DrawAway(DrawPikachuSpinner, TABLE.spinnerX, TABLE.spinnerY);
    }
    DrawRubySideBumperSprites(); // (only the travel's banner: they are hidden)
    UpdateGulpinBossState(); // (the Digletts' count, and the travel's start)
    UpdateSpoinkAnimation();
    if (CAMERA_BAND(g->cameraYViewport > 168))
        DrawSpoinkSprite();
    UpdateKickbackLogic();
    ProcessChargeIndicator();
    UpdateRubyBoardAnimations();
    UpdatePortraitSpritePositions();
    DrawBoardEdgeBanner();
    if (g->coinRewardAmount != 0) // (the roulette's)
        AnimateCoinReward();
    BonusStage_HandleModeChangeFlags();
    if (g->altBallCameraTimer != 0 && --g->altBallCameraTimer == 0)
        g->cameraBall = g->ballStates;
}

// The ball takes an item within 24 of the old game's pixels, right of its place
// and under it (PinballCollidesWithPoints); there it is seen at about their middle.
#define ITEM_SIZE 24

void GbRed_EvoItemPlace(int slot, s16 *x, s16 *y)
{
    const u8 *item = TABLE.item[slot & 7];

    // (The engine's place is 8 pixels up and left of the item's middle.)
    *x = (GB_TO_X(item[0] + ITEM_SIZE / 2) + GB_TO_X(item[0] + ITEM_SIZE / 2 + 1)) / 4 - 8;
    *y = (GB_TO_Y(item[1] + ITEM_SIZE / 2) + GB_TO_Y(item[1] + ITEM_SIZE / 2 + 1)) / 4 - 8;
}

bool8 GbRed_TakesEvoItem(int slot)
{
    const struct Vector16 *at = &gCurrentPinballGame->ball->positionQ1;
    const u8 *item = TABLE.item[slot & 7];

    // (Half a pixel before the first and after the last.)
    return at->x * 2 > GB_TO_X(item[0]) + GB_TO_X(item[0] + 1) && at->x * 2 < GB_TO_X(item[0] + ITEM_SIZE) + GB_TO_X(item[0] + ITEM_SIZE + 1)
           && at->y * 2 > GB_TO_Y(item[1]) + GB_TO_Y(item[1] + 1) && at->y * 2 < GB_TO_Y(item[1] + ITEM_SIZE) + GB_TO_Y(item[1] + ITEM_SIZE + 1);
}

static bool8 OnWall(const struct BallState *ball)
{
    int x = ball->positionQ1.x, y = ball->positionQ1.y;

    return x >= 0 && x < GB_WALLS_W && y >= 0 && y < GB_WALLS_TOP_H && WALLS[CurrentState()] != NULL
           && WALLS[CurrentState()]->cell[y][x] != 0;
}

static void PutBall(int x, int y, int vx, int vy)
{
    struct BallState *ball = gCurrentPinballGame->ball;

    ball->positionQ0.x = x, ball->positionQ0.y = y;
    ball->positionQ1.x = x * 2, ball->positionQ1.y = y * 2;
    ball->prevPositionQ1 = ball->positionQ1;
    ball->positionQ8.x = x << 8, ball->positionQ8.y = y << 8;
    ball->velocity.x = vx, ball->velocity.y = vy;
}

// Ruby's hole moves the ball about its own place. Once it is out (modeAnimTimer
// 16) it falls by the physics.
static void UpdateCatchHole(void)
{
    struct PinballGame *g = gCurrentPinballGame;
    struct BallState *ball = g->ball;

    ball->positionQ0.x -= TABLE.holeX, ball->positionQ0.y -= TABLE.holeY;
    UpdateRubyCatchModeAnimation();
    if (g->modeAnimTimer <= 18)
        PutBall(TABLE.spitX, TABLE.spitY, TABLE.spitVX, TABLE.spitVY);
    else if (g->modeAnimTimer <= 20)
        PutBall(TABLE.spitX, TABLE.spitY, ball->velocity.x, ball->velocity.y);
    else if (ball->ballHidden) // (the banner's end lets it go too soon)
        PutBall(197 + TABLE.holeX, 219 + TABLE.holeY, 0, 0);
    else
        PutBall(ball->positionQ0.x + TABLE.holeX, ball->positionQ0.y + TABLE.holeY, ball->velocity.x, ball->velocity.y);
}

// While its mouth closes, the ball is falling. Ruby's animation puts it on a whole
// pixel at every frame, always up and to the left, which a ball as slow as these
// shows: it went askew, or hung, and then all at once fell as it should.
static void UpdateBallLetGo(void)
{
    struct BallState *ball = gCurrentPinballGame->ball;
    struct BallState was = *ball;

    UpdateRubyCatchModeAnimation();
    ball->positionQ0 = was.positionQ0, ball->positionQ1 = was.positionQ1;
    ball->prevPositionQ1 = was.prevPositionQ1, ball->positionQ8 = was.positionQ8;
}

// The hole where evolution starts, by the shop's own sequence (its door and its
// place are not on these tables); with nothing to evolve, the ball comes out again.
static void UpdateEvoHole(void)
{
    struct PinballGame *g = gCurrentPinballGame;

    if (gGbState.evoStarts)
        UpdateRubyCatchModeAnimation();
    else if (g->modeAnimTimer != 0)
    {
        g->modeAnimTimer--;
        g->ball->ballHidden = g->modeAnimTimer < SWALLOW_TICKS - 6;
        g->ballPhysicsState = BALL_PHYSICS_MANUAL;
    }
    else
    {
        g->ball->ballHidden = FALSE;
        g->ballPhysicsState = BALL_PHYSICS_NORMAL;
        g->collisionCooldownTimer = 60;
        g->ballUpgradeTimerPaused = FALSE;
        g->ballCatchState = NOT_TRAPPED;
        m4aSongNumStart(SE_SHARPEDO_BALL_EJECT);
    }
    g->ball->spinSpeed = 0;
    if (g->ballCatchState == TRAP_EVO_SHOP_HOLE)
        PutBall(TABLE.evoX, TABLE.evoY, 0, 0);
    else
        PutBall(TABLE.evoX, TABLE.evoY, TABLE.evoVX, TABLE.evoVY), PlayRumble(7), gGbState.evoStarts = FALSE;
}

// Red's Ditto leaves the hole as evolution can start, and covers it again; never over the ball.
static void UpdateDitto(void)
{
    bool8 open = EVO_READY || gCurrentPinballGame->ballCatchState == TRAP_EVO_SHOP_HOLE;

    if (ON_BLUE || !gGbState.laneClosed || open == gGbState.evoOpen)
        return;
    gGbState.evoOpen = open;
    if (OnWall(gCurrentPinballGame->ball))
        gGbState.evoOpen = !open;
}

// A ball that does not leave its place, at rest or going from a Voltorb to the
// wall beside it for ever, is pushed: each time another way, until it goes.
// (Not above the flippers, where the player may hold it. On a bonus board also
// once its time is over, which only ends as the ball goes down.)
#define REST_REACH 24 // in the walls' pixels
#define REST_TICKS 120
void GbRed_FreeBall(void)
{
    static const s16 ways[PUSHES][2] = {{60, -300}, {-40, 300}, {-60, -300}, {300, -80}, {-300, -80}};
    struct PinballGame *g = gCurrentPinballGame;
    struct BallState *ball = g->ball;

    if (g->ballCatchState != NOT_TRAPPED || g->ballPhysicsState != BALL_PHYSICS_NORMAL || ball->ballHidden || g->ballInLaunchChute
        || gMain.modeChangeFlags & ~MODE_CHANGE_EXPIRED_BONUS
        || (ON_GB_BONUS ? g->ballRespawnState != BALL_SPAWN_STATE_LIVE_BALL : ball->positionQ1.x >= GB_LANE_X)
        || ball->positionQ0.y >= gBoardConfig.fieldLayout.flipperOriginY - 16
        || abs(ball->positionQ1.x - gGbState.restX) > REST_REACH || abs(ball->positionQ1.y - gGbState.restY) > REST_REACH)
    {
        gGbState.restX = ball->positionQ1.x, gGbState.restY = ball->positionQ1.y;
        gGbState.restTicks = 0;
    }
    else if (++gGbState.restTicks >= REST_TICKS)
    {
        gGbState.restTicks = 0;
        ball->velocity.x = ways[gGbState.pushes][0], ball->velocity.y = ways[gGbState.pushes][1];
        gGbState.pushes = (gGbState.pushes + 1) % PUSHES;
    }
}

// UpdateRubyBoardEntityLogic.
void GbRed_UpdateEntityLogic(void)
{
    struct PinballGame *g = gCurrentPinballGame;
    struct BallState *ball = g->ball;

    UpdateBlows();
    UpdateDownAlley();
    if (gGbState.staryuTimer != 0 && --gGbState.staryuTimer == 0)
    {
        gGbState.roofOpen = !gGbState.roofOpen;
        if (OnWall(ball)) // the roof does not close over the ball
            gGbState.roofOpen = !gGbState.roofOpen, gGbState.staryuTimer = 1;
    }

    GbRed_FreeBall();
    if (gGbState.blows[0] == 3 || gGbState.blows[1] == 3)
        gGbState.travelSide = gGbState.blows[0] == 3 ? 1 : 2;
    else if (g->boardState != MAIN_BOARD_STATE_TRAVEL_MODE)
        gGbState.travelSide = 0;
    gGbState.upgradeLane = gGbState.upgradeLane & UPGRADE_NOW ? gGbState.upgradeLane & ~UPGRADE_NOW : 0;
    EndNobody();
    UpdateDitto();
    if (ON_BLUE)
        UpdateField();

    if (g->ballCatchState == TRAP_CATCH_HOLE && g->modeAnimTimer > 17)
        UpdateCatchHole();
    else if (g->ballCatchState == TRAP_CATCH_HOLE && g->modeAnimTimer != 0)
        UpdateBallLetGo();
    else if (g->ballCatchState == TRAP_EVO_SHOP_HOLE)
        UpdateEvoHole();
    else
        UpdateRubyCatchModeAnimation();
    UpdatePikachuChargeCounter();
    if (g->linooneSideBumperHitFlag) // (the engine counts it, or not: up to two during a mode)
    {
        UpdateLinooneSideBumpers();
        if (!TravelCalled())
            gGbState.blows[gGbState.blowSide] = g->travelTrackerCount;
        if (TravelCalled()) // (now: its banner says the side, and nothing runs under it)
            gGbState.travelSide = gGbState.blows[0] == 3 ? 1 : 2;
    }
    else
        UpdateLinooneSideBumpers();
    if (g->mainBoardCountdownTimer != 0)
        g->mainBoardCountdownTimer--;
}

// ── The stand-in for its 3D table ───────────────────────────────────────

static u16 sPicture[256 * 512];

// The frame that an animation of the old game's is in: {ticks, frame}, over and over.
static int Frame(const u8 (*steps)[2], int count, unsigned tick)
{
    unsigned total = 0;
    int i;

    for (i = 0; i < count; i++)
        total += steps[i][0];
    for (tick %= total, i = 0; tick >= steps[i][0]; i++)
        tick -= steps[i][0];
    return steps[i][1];
}

// How its Pokémon are now, with the old game's own animations.
static GbRedLook LookOfRed(void)
{
    static const u8 voltorb[][2] = {{255, GB_LOOK_STILL}, {30, GB_LOOK_STILL}, {2, GB_LOOK_SHAKE}, {3, GB_LOOK_STILL},
                                    {2, GB_LOOK_SHAKE}, {3, GB_LOOK_STILL}, {2, GB_LOOK_SHAKE}};
    static const u8 staryu[][2] = {{20, 0}, {19, 1}, {21, 0}, {18, 1}, {20, 0}, {19, 1}, {22, 0}, {19, 1}};
    static const u8 bellsprout[][2] = {{41, 0}, {40, 1}, {42, 0}, {39, 1}, {41, 0}, {40, 1}, {43, 0}};
    static const u8 mouth[] = {1, 2, 3, 2}; // (Sharpedo's frames 6 to 9)
    const struct PinballGame *g = gCurrentPinballGame;
    unsigned tick = gMain.fieldFrameCount;
    int frame = g->catchHoleAnimFrame;
    GbRedLook look;

    memset(&look, 0, sizeof(look));
    for (int i = 0; i < 3; i++)
        look.voltorb[i] = g->pondBumperStates[i] > 100 ? GB_LOOK_HIT : Frame(voltorb, ARRAY_COUNT(voltorb), tick + 97 * i);
    look.staryu = Frame(staryu, ARRAY_COUNT(staryu), tick);
    look.bellsprout = frame >= 6 && frame <= 9 ? mouth[frame - 6] : Frame(bellsprout, ARRAY_COUNT(bellsprout), tick);
    look.ditto = gGbState.laneClosed ? gGbState.evoOpen ? GB_DITTO_SMALL : GB_DITTO_LARGE : GB_DITTO_MEDIUM;
    return look;
}

// The table with its Pokémon, made again only when one of them changes.
static const u16 *TableNow(void)
{
    static u16 drawn[256 * 512];
    static GbRedLook drawnLook;
    static int drawnState = -1;
    GbRedLook look;

    if (ON_BLUE)
    {
        const struct PinballGame *g = gCurrentPinballGame;
        GbBlueLook blue = {0};

        for (int i = 0; i < 3; i++)
            blue.shellder |= (g->pondBumperStates[i] > 100) << i;
        blue.slowpoke = g->ballCatchState == TRAP_EVO_SHOP_HOLE ? 2 : gMain.fieldFrameCount / 25 & 1;
        blue.cloyster = g->ballCatchState == TRAP_CATCH_HOLE ? 2 : gMain.fieldFrameCount / 25 & 1;
        memcpy(drawn, sPictures[1][CurrentState()], sizeof(drawn));
        GbPicture_BluePokemon(sRom, &blue, drawn);
        drawnState = -1;
        return drawn;
    }
    look = LookOfRed();
    if (drawnState != CurrentState() || memcmp(&look, &drawnLook, sizeof(look)) != 0)
    {
        drawnState = CurrentState(), drawnLook = look;
        memcpy(drawn, sPictures[0][drawnState], sizeof(drawn));
        GbPicture_RedPokemon(sRom, &look, drawn);
    }
    return drawn;
}

static void Dot(int x, int y, int radius, u16 colour)
{
    for (int j = -radius; j <= radius; j++)
        for (int i = -radius; i <= radius; i++)
            if (i * i + j * j <= radius * radius + 1 && x + i >= 0 && x + i < 256 && y + j >= 0 && y + j < 512)
                sPicture[(y + j) * 256 + x + i] = colour | 0x8000;
}

// The arrows of a travel's good way, that run as Ruby's.
bool8 GbRed_WayLit(int side, int arrow)
{
    return (gGbState.travelSide == side || gGbState.travelSide == 0) && gCurrentPinballGame->travelArrowTiles[arrow] >= 2;
}

// Its picture under the slot: Ruby's, two open doors with an arrow at each, 48 x 32
// in blocks of 2 x 2 tiles. Here one side is the good one, so the other's arrow goes,
// with the door behind it drawn on to its foot: each row over it as the last above it.
#define ARROW_TOP 10
#define ARROW_BOTTOM 20
#define ARROW_REACH 17 // from the picture's side
static u8 *CardByte(u8 *tiles, int x, int y)
{
    return &tiles[(((y >> 4) * 3 + (x >> 4)) * 4 + (y >> 3 & 1) * 2 + (x >> 3 & 1)) * 32 + (y & 7) * 4 + ((x & 7) >> 1)];
}

static int CardDot(u8 *tiles, int x, int y)
{
    return *CardByte(tiles, x, y) >> (x & 1) * 4 & 15;
}

static void PutCardDot(u8 *tiles, int x, int y, int colour)
{
    u8 *byte = CardByte(tiles, x, y);

    *byte = x & 1 ? (*byte & 0x0F) | colour << 4 : (*byte & 0xF0) | colour;
}

void GbRed_PointTravelCard(u8 *tiles)
{
    enum { LINE = 15, FRAME = 1 };
    int side = gGbState.travelSide;

    if (side == 0)
        return;
    for (int y = ARROW_TOP; y < ARROW_BOTTOM; y++)
        for (int i = 0; i < ARROW_REACH; i++)
        {
            int x = side == 1 ? 47 - i : i, colour = CardDot(tiles, x, ARROW_TOP - 1);

            if (i == ARROW_REACH - 1) // (the arrow's line over the street)
                colour = CardDot(tiles, side == 1 ? x - 1 : x + 1, y);
            else if (y == ARROW_BOTTOM - 1 && i > 0) // the door's foot, and the floor
                colour = FRAME;
            else if (y == ARROW_BOTTOM - 2 && i > 1 && i < ARROW_REACH - 2)
                colour = LINE;
            PutCardDot(tiles, x, y, colour);
        }
}

const u16 *GbRed_Picture(void)
{
    static const u16 lit = RGB5(31, 26, 0), unlit = RGB5(18, 18, 18), get = RGB5(31, 6, 0), evo = RGB5(0, 18, 31);
    const struct PinballGame *g = gCurrentPinballGame;

    if (!gGbTable || gMain.selectedField != FIELD_RUBY || sPictures[ON_BLUE][CurrentState()] == NULL)
        return NULL;
    memcpy(sPicture, TableNow(), sizeof(sPicture));
    for (const Spot *s = TABLE.spots; s < TABLE.spots + TABLE.spotCount; s++)
    {
        int spot = s->spot, x = GB_TO_X(s->x) / 2, y = GB_TO_Y(s->y) / 2;

        if (spot >= SPOT_CAVE_C && spot <= SPOT_CAVE_E)
            Dot(x, y - 14, 5, g->holeIndicators[spot - SPOT_CAVE_C] ? lit : unlit);
        else if (spot >= SPOT_UPGRADE_LEFT && spot <= SPOT_UPGRADE_RIGHT)
            Dot(x, y, 3, g->ballPowerUpLight[spot - SPOT_UPGRADE_LEFT] ? lit : unlit);
    }
    for (int i = 0; i < 3; i++)
    {
        Dot(68 - 8 * i, 278 - 13 * i, 4, i < g->evoArrowProgress || GbRed_WayLit(1, i) ? evo : unlit);
        Dot(171 + 8 * i, 278 - 13 * i, 4, i < g->catchArrowProgress || GbRed_WayLit(2, i) ? get : unlit);
        Dot(96 + 24 * i, 262, 4, i < g->travelTrackerCount ? lit : unlit);
    }
    if (g->trapAnimState != 0)
        Dot(120, CENTER_HOLE_Y, 9, RGB5(2, 2, 4));
    return sPicture;
}
