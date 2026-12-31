/* Keeps profile.dat (nx_profile.h) up with the game: what it counts is read
 * from the game's state once a frame, nothing in the game changed. Called by
 * nx_game_bridge.c, not while it records the import's pictures. */
#include <stdlib.h>
#include <string.h>

#include "global.h"
#include "main.h"
#include "constants/fields.h"
#include "constants/board/bonus_board.h"
#include "constants/board/dusclops_states.h"
#include "constants/board/kecleon_states.h"
#include "constants/board/spheal_states.h"
#include "constants/ereader.h"
#include "gb_table.h"
#include "nx_cheats_bridge.h"
#include "nx_classic.h"
#include "nx_platform.h"
#include "nx_profile.h"

extern const u8 gSaveFileSignature[];
extern const struct HighScoreEntry gDefaultHighScores[2][NUM_HIGH_SCORES];

/* Debug actions or an input script: this run's games do not count, and the
 * profile is not written. PINBALL_PROFILE_TEST=1 (tests only) counts them,
 * to check what is counted with PINBALL_DEBUG's forced situations. */
static bool Counts(void)
{
    const char *debug = getenv("PINBALL_DEBUG"), *test = getenv("PINBALL_PROFILE_TEST");

    if (test != NULL && atoi(test) != 0)
        return true;
    return (debug == NULL || *debug == 0) && !NxPlatform_Scripted();
}

/* The game has read the save (or made a new one): before that its data is
 * still zeros. */
static bool SaveRead(void)
{
    return memcmp(gMain_saveData.signature, gSaveFileSignature, sizeof(gMain_saveData.signature)) == 0;
}

static uint64_t Score(u32 hi, u32 lo)
{
    return (uint64_t)hi * 100000000u + lo;
}

/* One of the game's own starting high scores (100,000,000 down to 1,000,000
 * under a blank name), wherever the player's have pushed it to. */
static bool DefaultScore(const struct HighScoreEntry *entry)
{
    for (int field = 0; field < 2; field++)
        for (int i = 0; i < NUM_HIGH_SCORES; i++)
            if (memcmp(entry, &gDefaultHighScores[field][i], sizeof(*entry)) == 0)
                return true;
    return false;
}

/* What the save already has: its caught species, and the player's best
 * score on each table. */
static void Import(void)
{
    NxProfileImport save;

    memset(&save, 0, sizeof(save));
    for (int i = 0; i < NUM_SPECIES; i++)
        if (gMain_saveData.pokedexFlags[i] == SPECIES_DEX_CAUGHT)
            save.caught[i >> 3] |= 1u << (i & 7);
    for (int field = 0; field < 2; field++)
        for (int i = 0; i < NUM_HIGH_SCORES; i++)
        {
            const struct HighScoreEntry *entry = &gMain_saveData.highScores[field][i];
            uint64_t score = Score(entry->data.parts.scoreHi, entry->data.parts.scoreLo);

            if (!DefaultScore(entry) && score > save.best[field])
                save.best[field] = score;
        }
    NxProfile_Import(&save);
}

/* The bonus board just cleared, if any: its state goes into the one that
 * follows the clearing's scores (a time out never gets there). */
static int ClearedBonus(u8 board, u8 before)
{
    if (board == before || gGbTable)
        return -1;
    switch (gMain.selectedField)
    {
    case FIELD_DUSCLOPS:
        return board == DUSCLOPS_BOARD_STATE_SCORE_COUNTING_FINISHED ? NX_BONUS_DUSCLOPS : -1;
    case FIELD_KECLEON:
        return board == KECLEON_BOARD_STATE_SCORE_COUNTING_FINISHED ? NX_BONUS_KECLEON : -1;
    case FIELD_KYOGRE:
    case FIELD_GROUDON:
    case FIELD_RAYQUAZA:
        if (board != LEGENDARY_BOARD_STATE_SCORE_COUNTING_FINISHED)
            return -1;
        return gMain.selectedField == FIELD_KYOGRE ? NX_BONUS_KYOGRE
             : gMain.selectedField == FIELD_GROUDON ? NX_BONUS_GROUDON : NX_BONUS_RAYQUAZA;
    }
    return -1;
}

void NxProfileBridge_Frame(void)
{
    static bool sStarted, sCounts, sPlaying, sCounted;
    static u8 sDex[NUM_SPECIES], sField, sBoard;
    bool playing;

    if (!sStarted)
    {
        if (!SaveRead())
            return;
        sStarted = true;
        sCounts = Counts();
        if (!sCounts)
            NxProfile_ReadOnly(); /* (read: the collection shows it) */
        if (!NxProfile_Load())
            Import();
        memcpy(sDex, gMain_saveData.pokedexFlags, sizeof(sDex));
        if (!sCounts)
            NxLog_Write(NX_LOG_INFO, "profile: debug actions or a script, this run does not count");
        return;
    }
    if (!sCounts)
        return;

    /* Species: caught in a game (either kind; the save's own Pokédex). */
    if (memcmp(sDex, gMain_saveData.pokedexFlags, sizeof(sDex)) != 0)
        for (int i = 0; i < NUM_SPECIES; i++)
        {
            u8 now = gMain_saveData.pokedexFlags[i];

            if (now == SPECIES_DEX_CAUGHT && sDex[i] != now && gMain.mainState == STATE_GAME_MAIN)
                NxProfile_AddSpecies(i);
            sDex[i] = now;
        }

    /* A game of the tables: started on Ruby or Sapphire (not practice on a
     * bonus board from its own menu, nor the Game Boy's tables), being played. */
    playing = gMain.mainState == STATE_GAME_MAIN && gCurrentPinballGame != NULL && gMain.subState == 1 && !gGbTable
           && (gMain.selectedField < MAIN_FIELD_COUNT || gMain.tempField < MAIN_FIELD_COUNT);
    if (playing)
    {
        struct PinballGame *game = gCurrentPinballGame;
        int table = NxCheats_Used() ? -1 /* (its score counts for none) */
                  : gMain.selectedField < MAIN_FIELD_COUNT ? gMain.selectedField : gMain.tempField, bonus;

        /* (Its score counts as the high scores have it: not with these cards.) */
        if (game->fadeSubState == 1 && !gMain.eReaderBonuses[EREADER_DX_MODE_CARD] && !gMain.eReaderBonuses[EREADER_RUIN_AREA_CARD])
            NxProfile_Score(table, Score(game->scoreHi, game->scoreLo));
        if (gMain.selectedField == sField)
        {
            if ((bonus = ClearedBonus(game->boardState, sBoard)) >= 0)
                NxProfile_ClearBonus(bonus);
            if (gMain.selectedField == FIELD_SPHEAL && game->boardState == SPHEAL_BOARD_STATE_SCORE_DISPLAY
                && sBoard != SPHEAL_BOARD_STATE_SCORE_DISPLAY)
                NxProfile_SphealResults(game->sphealKnockdownCount[0], game->sphealKnockdownCount[1]);
        }
        sField = gMain.selectedField, sBoard = game->boardState;
        /* Over (all balls lost; not closed to go on later). */
        if (gMain.gameExitState == 0 && (gMain.modeChangeFlags & MODE_CHANGE_END_OF_GAME) && !sCounted)
        {
            sCounted = true;
            NxProfile_GameOver(gNxClassic);
        }
        if (gMain.modeChangeFlags & MODE_CHANGE_PAUSE)
            NxProfile_Flush(true);
    }
    else
    {
        sField = 0xFF, sCounted = false;
        if (sPlaying)
            NxProfile_Flush(true); /* the game's end: its best score too */
    }
    sPlaying = playing;
    NxProfile_Playing(playing);
}
