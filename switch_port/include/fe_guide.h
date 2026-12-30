#ifndef FE_GUIDE_H
#define FE_GUIDE_H
/*
 * The first game's guide (fe_guide.c): on the player's first game, on
 * whichever table, the basic controls, one at a time, shown where they are
 * pressed with what is in use (the finger's zones, the controller's buttons
 * or the keys, as the button setup has them): launching, the flippers,
 * nudging and the camera (not in classic mode, whose camera is the game's).
 * Launching is shown while the ball waits at the plunger; for the others the
 * game waits (the bridge holds it, nx_game_bridge.c) until the player does
 * what is asked. It shows on the main boards alone, never in the title's
 * demonstration, a saved game taken up again, or a recorded game
 * (NxPlatform_GuideAllowed). Seen to the end, or skipped (X, the keyboard's
 * E, or the card's button with the finger), it is not shown again on either
 * table (NxSettings.guideSeen); left half way, it starts over in the next
 * game, on whichever is played. Start, while a step holds the game, opens
 * the game's pause: the step comes back after it.
 */
#include <stdbool.h>
#include <stdint.h>

#include "nx_buttons.h"

typedef struct NxGfxTexture NxGfxTexture; /* nx_gfx.h */

/* The game as the guide needs it, each frame (NxFrontend_Guide). */
typedef struct
{
    bool board;    /* a new game's main board, in play (no demonstration, no saved game) */
    unsigned game; /* which game: another number is a new one (off its board, a bonus
                    * board, the guide goes on where it was) */
    int field;     /* 0 Ruby, 1 Sapphire */
    bool classic;
    bool busy;     /* the game has something else on: a mode change, a cutscene */
    bool atPlunger; /* the ball waits in the launcher, play started */
    bool ballFree;  /* the ball rolls on the playfield (not held, hidden or in a hole) */
    float ballX, ballY, ballVy; /* board pixels; down is positive */
    float flipperX[2], flipperY; /* the flippers' boxes, top left (48 pixels square) */
    NxButtons buttons; /* what each button does now */
} FeGuideGame;

/* The game's inputs as the keys of the frame make them (FeGuide_Pressed). */
enum
{
    FE_GUIDE_LEFT = 1 << 0,
    FE_GUIDE_RIGHT = 1 << 1,
    FE_GUIDE_NUDGE = 1 << 2, /* any of the three */
    FE_GUIDE_PAUSE = 1 << 3, /* Start: the game's pause, the step kept for after */
    FE_GUIDE_SKIP = 1 << 4,  /* X (NxButtons.skip): the whole guide left, as seen */
};

/* Once a game frame, before its keys: may start holding the game. */
void FeGuide_Frame(const FeGuideGame *game);
/* The game waits for the player (a step on screen). */
bool FeGuide_Holds(void);
/* A card of it is on the screen, with its own marks for the finger. */
bool FeGuide_Shows(void);
/* Each game frame after FeGuide_Frame, and each frame it holds: the inputs
 * the keys of this frame press (FE_GUIDE_*). */
void FeGuide_Pressed(unsigned inputs);
/* The whole guide left, as seen (while a step shows). */
void FeGuide_Skip(void);
/* The card's skip button is at (x, y), the screen's pixels (the finger). */
bool FeGuide_SkipAt(float x, float y);
/* While it holds: what the buttons do now. */
void FeGuide_Buttons(const NxButtons *buttons);
/* Over the board's picture (after the frontend's screens). */
void FeGuide_Draw(NxGfxTexture *out, int width, int height);

#endif
