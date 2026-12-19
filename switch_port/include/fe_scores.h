#ifndef FE_SCORES_H
#define FE_SCORES_H
/*
 * The high score table and the name entry (fe_scores.c), drawn by
 * fe_menu.c's frame (fe_ui.h's design space) from the game's state.
 */
#include "fe_menu.h"

/* The screen came up again (its animations start over). */
void FeScores_Reset(void);
void FeScores_Draw(const FeMenuState *state);

#endif
