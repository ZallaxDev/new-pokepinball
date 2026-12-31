#ifndef FE_EREADER_CARDS_H
#define FE_EREADER_CARDS_H
/*
 * The e-Reader menu's cards: five of our own, after the ones the original
 * had, each a picture (front at the left, back at the right) for the model
 * (fe_ereader_model.h) to put on its card.
 */
#include <stdbool.h>
#include "nx_ereader.h" /* which cards there are */
#include "nx_gfx.h"

const char *FeEreaderCards_Name(int card);
/* What it gives. */
const char *FeEreaderCards_Help(int card);
/* The card's picture, drawn when it is first asked for, outside a FeDraw
 * frame. NULL: no room. */
NxGfxTexture *FeEreaderCards_Picture(int card);
/* Its front alone, smaller, for a row of them. */
NxGfxTexture *FeEreaderCards_Front(int card);
void FeEreaderCards_Shutdown(void);

#endif
