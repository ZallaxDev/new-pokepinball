#ifndef FE_CREDITS_H
#define FE_CREDITS_H
/*
 * The credits (fe_credits.c): who made the game, the decompilation, the port,
 * the 3D models, the libraries, fonts and sounds, and the licence texts that
 * go with the game. A screen of the options (fe_options.c), drawn in its
 * place; its lines are made by the build from the project's notices
 * (scripts/credits.py).
 */
#include <stdbool.h>
#include <stdint.h>

enum
{
    FE_CREDIT_TITLE,   /* the project's name */
    FE_CREDIT_SECTION, /* a heading: a key of texts' section credits */
    FE_CREDIT_SAY,     /* a sentence in the player's language: such a key */
    FE_CREDIT_NAME,    /* who or what */
    FE_CREDIT_DETAIL,  /* about the name above: licence, platforms, ... */
    FE_CREDIT_PARA,    /* a paragraph */
    FE_CREDIT_LICENCE, /* a licence text's title */
    FE_CREDIT_SMALL,   /* a paragraph of a licence text */
};

typedef struct
{
    int kind;
    const char *text;
} FeCreditLine;

extern const FeCreditLine kFeCredits[];
extern const int kFeCreditCount;

/* The screen, inside the options' frame (fe_ui.h's design space). */
void FeCredits_Open(void);
bool FeCredits_IsOpen(void);
void FeCredits_Close(void);
/* One frame of input (GBA key bits, as FeOptions_Update): false once closed. */
bool FeCredits_Update(uint16_t pressed, uint16_t held);
/* Into the box x, y, w, h (design units), with its prompts. */
void FeCredits_Draw(float x, float y, float w, float h, float alpha);
/* A finger, in design units (fe_options.c's sTouch): phase 0 down, 1 moved,
 * 2 up; returns true if the touch was the credits'. */
bool FeCredits_Touch(int phase, float x, float y);

#endif
