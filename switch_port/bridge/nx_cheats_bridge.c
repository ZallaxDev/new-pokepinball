/* The cheats of the extras' own page (fe_cheats.h, nx_settings.h), in a game of any of the
 * tables. Called by nx_game_bridge.c once a frame, before the profile counts.
 *
 * A game that had one on, even for a moment, sets no high score. Its mark is
 * also in a byte of the game's state that the original does not use: it is
 * saved with the game, and so holds when it is taken up again. */
#include "global.h"
#include "main.h"
#include "constants/board/main_board.h"
#include "constants/fields.h"
#include "gb_table.h"
#include "nx_cheats_bridge.h"
#include "nx_settings.h"

#define SAVED_MARK(g) (g)->filler1105[0]
#define MARK 0xC5 /* (the original leaves a 0 there) */
#define SAVER_TIME 3600
#define UPGRADE_TIME 3600
#define FULL_CHARGE 168

static bool8 sUsed;

static bool8 AnyOn(void)
{
    const NxSettings *s = &gNxSettings;

    return s->cheatBalls || s->cheatSaver || s->cheatCoins || s->cheatMaster || s->cheatTimer
        || s->cheatCharge || s->cheatStage || s->cheatBonus;
}

bool8 NxCheats_Used(void)
{
    return sUsed;
}

/* src/high_scores.c, as a game's score looks for its place. */
bool8 Platform_NoHighScore(void)
{
    return NxCheats_Used();
}

void NxCheats_NewGame(bool8 saved)
{
    sUsed = FALSE;
    if (!saved && gCurrentPinballGame != NULL)
        SAVED_MARK(gCurrentPinballGame) = 0;
}

/* A mode's time stands still: what the frame took off is given back. Not on
 * Spheal's board, which only its time ends. */
static void HoldTimer(struct PinballGame *g)
{
    static u16 sTimer;

    if (gNxSettings.cheatTimer && gMain.selectedField != FIELD_SPHEAL && g->eventTimer > 1
        && g->eventTimer + 1 == sTimer)
        g->eventTimer = sTimer;
    sTimer = g->eventTimer;
}

/* A catch or an evolution lights the three lamps that open the hole to the
 * bonus board, not one or two of them. */
static void FillLamps(struct PinballGame *g)
{
    if (g->monProgressTowardsBonusCount < 1 || g->monProgressTowardsBonusCount > 2)
        return;
    g->monProgressTowardsBonusCount = 3;
    for (int i = 0; i < 3; i++)
        g->modeProgressLights[i] = MODE_PROGRESS_LAMP_BALL_LIT;
}

void NxCheats_Frame(void)
{
    struct PinballGame *g = gCurrentPinballGame;

    if (gMain.mainState != STATE_GAME_MAIN || g == NULL)
        return;

    if (AnyOn() || SAVED_MARK(g) == MARK) /* (a saved game brings its own) */
        sUsed = TRUE;
    if (sUsed)
        SAVED_MARK(g) = MARK;

    if (gMain.subState != 1 || g->fadeSubState != 1)
        return;
    if (gNxSettings.cheatBalls)
        g->numLives = MOST_BALLS;
    if (gNxSettings.cheatSaver)
        g->saverTimeRemaining = SAVER_TIME;
    if (gNxSettings.cheatCoins && !gGbTable)
        g->coins = 99;
    if (!gGbTable)
    {
        HoldTimer(g);
        if (gMain.selectedField < MAIN_FIELD_COUNT)
        {
            if (gNxSettings.cheatCharge && g->pikaChargeTarget < FULL_CHARGE)
                g->pikaChargeTarget = FULL_CHARGE; /* (the charge's own code fills it up) */
            if (gNxSettings.cheatStage)
                FillLamps(g);
            if (gNxSettings.cheatBonus)
                g->bonusMultTracker = 99;
        }
    }
    if (gNxSettings.cheatMaster)
    {
        if (g->ballUpgradeType != BALL_UPGRADE_TYPE_MASTER_BALL)
        {
            g->ballUpgradeType = BALL_UPGRADE_TYPE_MASTER_BALL;
            DmaCopy16(3, gBall_Pals[g->ballUpgradeType], OBJ_PLTT_SLOT(PAL_IX_BALL), PLTT_SLOT_SIZE);
        }
        g->ballUpgradeTimer = UPGRADE_TIME;
    }
}
