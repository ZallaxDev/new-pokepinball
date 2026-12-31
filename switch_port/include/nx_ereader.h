#ifndef NX_EREADER_H
#define NX_EREADER_H
/*
 * What the e-Reader's cards do in the game (bridge/nx_ereader_bridge.c), for
 * their menu (fe_ereader.h).
 *
 * As in the original, a card swiped is for every new game on Ruby or Sapphire
 * until another is swiped, it is turned off, or the program is closed; the
 * Special Guests one only until its guest has come. A saved game keeps the one
 * it began with. The Bonus Stage card is not kept: it opens the original's own
 * menu of the bonus boards at once.
 */

enum
{
    FE_ER_BONUS_STAGE,
    FE_ER_SPECIAL_GUESTS,
    FE_ER_RUINS,
    FE_ER_DX_MODE,
    FE_ER_RATE_UP,
    FE_ER_CARDS
};

/* The card in the reader, or -1. */
int NxEreader_Card(void);
/* A card has been read; -1 takes out the one there. */
void NxEreader_Insert(int card);
/* From the title to the menu of the bonus boards. The screen is all white. */
void NxEreader_PlayBonus(void);

#endif
