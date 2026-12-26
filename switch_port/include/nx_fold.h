#ifndef NX_FOLD_H
#define NX_FOLD_H
/*
 * Screens that fold (the iPhone Duo's inner one) and what covers their edges
 * (the camera's hole, rounded corners, the system's bar). The platform tells
 * this module, each frame, where the fold is while the device is half open;
 * it answers which part of the screen the picture takes, and where the
 * controls' deck goes.
 *
 *   closed, or open flat     the picture is the whole screen, either way up
 *   half open, fold across   (stood on a table like a laptop) the picture on
 *                            the upper half; the lower one is the controls'
 *   half open, fold upright  (held like a book) the whole screen, with
 *                            nothing to press on the fold
 *
 * Everything is in the screen's pixels, rows from the top.
 */
#include <stdbool.h>

typedef struct
{
    int x, y, width, height;
} NxFoldRect;

typedef struct
{
    float top, bottom, left, right;
} NxFoldInsets;

/* Told by the platform: the fold's band while half open (active false, or no
 * band: there is none), and the screen's covered edges. */
void NxFold_Set(bool active, float x, float y, float width, float height);
void NxFold_SetInsets(float top, float bottom, float left, float right);
/* Each frame, with the screen's size, before anything asks. controls: whether
 * what is shown has a use for the deck (the first run's screens are touched
 * themselves, and come before the deck's letters are there). */
void NxFold_Frame(int screenWidth, int screenHeight, bool controls);

/* The picture's part of the screen. */
NxFoldRect NxFold_Picture(void);
/* The deck's part, or false when there is none. */
bool NxFold_Deck(NxFoldRect *deck);
/* What is covered of the picture, in the screen's pixels. */
NxFoldInsets NxFold_PictureInsets(void);
/* Half open with the fold upright: its middle and half its width across the
 * picture, for the buttons there to keep off it. */
bool NxFold_Upright(float *middle, float *half);

#endif
