#ifndef NX_BUTTONS_H
#define NX_BUTTONS_H
/*
 * What each button does on a table (nx_buttons_bridge.c): the board's five
 * inputs through the button setup (the GBA's four, or the player's own, with
 * any button of the controller), the port's own buttons (ZL and ZR flip, B
 * nudges, the right stick's sides nudge) and the camera's (up and down, and the
 * keyboard's L and R; a controller zooms with its sticks pressed in, which are
 * not buttons to set). What the player set wins over the other two.
 */
#include <stdbool.h>
#include <stdint.h>

/* The board's inputs, as the game numbers them. */
enum
{
    NX_BOARD_LEFT_FLIPPER,
    NX_BOARD_RIGHT_FLIPPER,
    NX_BOARD_NUDGE_LEFT,
    NX_BOARD_NUDGE_RIGHT,
    NX_BOARD_NUDGE_UP,
    NX_BOARD_INPUTS,
};

/* The buttons as they are named together: L before R, the shoulders first. */
static inline uint16_t NxButtons_Nth(int n)
{
    static const uint8_t kBits[16] = {9, 8, 12, 13, 5, 4, 6, 7, 0, 1, 10, 11, 2, 3, 14, 15};

    return (uint16_t)(1u << kBits[n]);
}

/* What the buttons do now (NX_KEY_*, nx_platform.h). */
typedef struct
{
    /* The ways to press each input, one or two buttons at once each; 0 after
     * the last. */
    uint16_t acts[NX_BOARD_INPUTS][3];
    uint16_t zoom, tilt; /* of the keyboard's L and R, of up and down: those that move the camera */
    uint16_t used;       /* every button the setup gives an input */
    uint16_t skip;       /* the guide's skip (0: none is free) */
} NxButtons;

/* classic: a classic game's, with no camera to move (there L and R, unless set
 * to something else, nudge as in the original). */
void NxButtons_Now(NxButtons *out, bool classic);
/* A button (or two) for one input of the player's own setup. An input that had
 * the same one is given this one's, or left with the port's own. */
void NxButtons_Bind(int input, uint16_t keys);
/* The player's own setup starts as the one in use. */
void NxButtons_StartOwn(void);

/* The board's keys, each frame: the GBA's that the game reads, from those held
 * and the ones of them that a finger's zones give (always the flippers' and
 * the nudge's). */
uint16_t NxButtons_Board(uint16_t keys, uint16_t touch, bool classic);
/* Which of the inputs they press: bit NX_BOARD_*. */
unsigned NxButtons_Inputs(uint16_t keys, uint16_t touch, bool classic);
/* The game's setup follows the player's own (each frame, before its keys). */
void NxButtons_Follow(void);

#endif
