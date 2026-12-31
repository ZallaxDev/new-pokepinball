/* What the e-Reader's cards do (nx_ereader.h). The original's game has all of
 * it still: a flag for each card, which only its own e-Reader screen set (it
 * waits for a link cable). */
#include "global.h"
#include "main.h"
#include "m4a.h"
#include "constants/ereader.h"
#include "constants/fields.h"
#include "nx_ereader.h"
#include "nx_ereader_bridge.h"

extern struct SpriteGroup *const gMainFieldSpriteGroups[][60];

/* A flag set by a card, not by the game: past its first round of bonus boards
 * that sets the Encounter Rate UP card's itself (to TRUE), and keeps it until
 * the program is closed. Any but 0 is on for the game, and a saved game has
 * the number too. */
#define FROM_CARD 2

static const u8 kFlags[FE_ER_CARDS] = {
    [FE_ER_BONUS_STAGE] = EREADER_BONUS_STAGE_CARD, [FE_ER_SPECIAL_GUESTS] = EREADER_SPECIAL_GUESTS_CARD,
    [FE_ER_RUINS] = EREADER_RUIN_AREA_CARD,         [FE_ER_DX_MODE] = EREADER_DX_MODE_CARD,
    [FE_ER_RATE_UP] = EREADER_ENCOUNTER_RATE_UP_CARD,
};

static int sCard = -1;
static bool8 sGuest; /* the game being played still has its guest to come */

int NxEreader_Card(void)
{
    return sCard;
}

void NxEreader_Insert(int card)
{
    sCard = card >= 0 && card < FE_ER_CARDS && card != FE_ER_BONUS_STAGE ? card : -1;
}

void NxEreader_PlayBonus(void)
{
    m4aMPlayAllStop();
    DisableVBlankInterrupts();
    SetMainGameState(STATE_BONUS_FIELD_SELECT);
}

void NxEreader_Frame(void)
{
    const bool8 guest = gMain.eReaderBonuses[EREADER_SPECIAL_GUESTS_CARD] != FALSE;

    if (gMain.mainState == STATE_GAME_MAIN)
    {
        /* The guest has come: the card is used up. */
        if (sGuest && !guest && sCard == FE_ER_SPECIAL_GUESTS)
            sCard = -1;
        sGuest = guest;
        return;
    }
    sGuest = FALSE;
    /* The game is over, or left. The next new one gets the card there is
     * then, which may be another. */
    for (int i = 0; i < NUM_EREADER_CARDS; i++)
        if (gMain.eReaderBonuses[i] == FROM_CARD)
            gMain.eReaderBonuses[i] = FALSE;
}

void NxEreader_NewGame(void)
{
    if (sCard < 0 || gMain.selectedField >= MAIN_FIELD_COUNT)
        return;
    if (!gMain.eReaderBonuses[kFlags[sCard]])
        gMain.eReaderBonuses[kFlags[sCard]] = FROM_CARD;
    /* (InitPinballGameState writes to one of the board's sprites for this card,
     * before it has them: on the GBA, at address 0, that does nothing.) */
    if (sCard == FE_ER_DX_MODE)
        gMain.fieldSpriteGroups = gMainFieldSpriteGroups[gMain.selectedField];
}
