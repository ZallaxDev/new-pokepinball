#ifndef FE_STEP_H
#define FE_STEP_H
/* What the first run's screens (fe_first_run.h) have in common: what a frame
 * of one says, and the card they are drawn on. */
#include <stdbool.h>
#include <stdint.h>

#include "fe_ui.h"
#include "nx_gfx.h"

typedef enum
{
    FE_STEP_GOING,
    FE_STEP_DONE, /* on to what follows */
    FE_STEP_BACK, /* to what came before */
    FE_STEP_QUIT, /* the player leaves */
} FeStepResult;

/* NxPlatform_Keys' bits. */
enum
{
    FE_STEP_A = 1 << 0,
    FE_STEP_B = 1 << 1,
    FE_STEP_START = 1 << 3,
    FE_STEP_UP = 1 << 6,
    FE_STEP_DOWN = 1 << 7,
};

typedef struct
{
    float cx, cy, cw, ch, top, bottom;
} FeStepCard;

/* A screen's frame around draw(), its buttons named as what is played with. */
void FeStep_Frame(NxGfxTexture *out, int width, int height, unsigned frame, void (*draw)(void));
/* The background, the title's badge, the steps (the one now and its name; 0:
 * it is not one of them) and the card, of that height; upright, what stays free
 * under it (0: a row of buttons). */
FeStepCard FeStep_Card(const char *badge, int step, const char *name, float landHeight, float portHeight, float below);

typedef enum
{
    FE_HEAD_BALL, /* turning while turn is not 0 */
    FE_HEAD_GAME, /* a cartridge */
    FE_HEAD_WARNING,
    FE_HEAD_ERROR,
    FE_HEAD_DONE,
} FeStepHead;

/* The round picture at the card's head, and how much there is round it;
 * returns where the title goes. */
float FeStep_Head(const FeStepCard *c, FeStepHead head, float part, float turn);
/* One centred line, smaller if it needs more than the room. */
void FeStep_Line(const char *text, float cx, float y, float size, int font, FeCol c, float room);
/* The progress bar and what is said under it. */
void FeStep_Bar(const FeStepCard *c, float y, float part, const char *left, bool done);
/* The card's button, A. */
void FeStep_Button(const char *word, float cx, float cy, float room);
/* A quieter one under it, B: for what may be left undone. */
void FeStep_Other(const char *word, float cx, float cy, float room);
/* For the finger, both at the card's foot (FeUi_Answers; either may be NULL);
 * returns where they begin. */
float FeStep_Answers(const FeStepCard *c, const char *yes, const char *no);
/* The same under the card, which must leave the room for them. */
void FeStep_Foot(const char *yes, const char *no);
/* Bytes as megabytes with a tenth, into out; returns it. */
const char *FeStep_Megabytes(char out[24], uint64_t bytes);

#define FE_STEP_GREY FE_HEX(0x51607f, 1)
#define FE_STEP_PALE FE_HEX(0x8592ad, 1)

#endif
