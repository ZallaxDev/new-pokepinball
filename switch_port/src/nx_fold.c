/* Folding screens: nx_fold.h. */
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "nx_fold.h"
#include "nx_platform.h"

static struct
{
    bool active;
    float x, y, width, height;
    NxFoldInsets insets;
    NxFoldRect picture, deck;
    bool hasDeck, upright;
    int screenWidth, screenHeight;
} F;

void NxFold_Set(bool active, float x, float y, float width, float height)
{
    F.active = active;
    F.x = x, F.y = y, F.width = width, F.height = height;
}

void NxFold_SetInsets(float top, float bottom, float left, float right)
{
    F.insets = (NxFoldInsets){top, bottom, left, right};
}

void NxFold_Frame(int w, int h, bool controls)
{
    bool had = F.hasDeck;

#ifdef NX_PHONE_HOST
    /* A test: PINBALL_FOLD=across or upright, in the middle of the screen. */
    {
        const char *fold = getenv("PINBALL_FOLD");

        if (fold != NULL && strcmp(fold, "across") == 0)
            NxFold_Set(true, 0, h * 0.49f, (float)w, h * 0.02f);
        else if (fold != NULL && strcmp(fold, "upright") == 0)
            NxFold_Set(true, w * 0.49f, 0, w * 0.02f, (float)h);
        else
            NxFold_Set(false, 0, 0, 0, 0);
        if (getenv("PINBALL_INSET_TOP") != NULL)
            NxFold_SetInsets((float)atof(getenv("PINBALL_INSET_TOP")), 0, 0, 0);
    }
#endif
    F.screenWidth = w, F.screenHeight = h;
    F.picture = (NxFoldRect){0, 0, w, h};
    F.hasDeck = F.upright = false;
    if (F.active && (F.width > 0 || F.height > 0))
    {
        if (F.width >= F.height)
        {
            /* Across: each side must be worth using (a fold near an edge,
             * as in a split view, divides nothing). */
            int above = (int)floorf(F.y), below = (int)ceilf(F.y + F.height);

            above &= ~1;
            if (controls && above > h / 4 && h - below > h / 4)
            {
                F.picture.height = above;
                F.deck = (NxFoldRect){0, below, w, h - below};
                F.hasDeck = true;
            }
        }
        else if (F.x > w / 4.0f && F.x + F.width < w * 0.75f)
            F.upright = true;
    }
    if (F.hasDeck != had)
        NxLog_Write(NX_LOG_VIDEO, "fold: %s", F.hasDeck ? "picture above, controls below" : "whole screen");
}

NxFoldRect NxFold_Picture(void)
{
    return F.picture;
}

bool NxFold_Deck(NxFoldRect *deck)
{
    if (F.hasDeck && deck != NULL)
        *deck = F.deck;
    return F.hasDeck;
}

NxFoldInsets NxFold_PictureInsets(void)
{
    NxFoldInsets insets = F.insets;

    if (F.hasDeck)
        insets.bottom = 0;
    return insets;
}

bool NxFold_Upright(float *middle, float *half)
{
    if (!F.upright)
        return false;
    *middle = F.x + F.width / 2;
    *half = F.width / 2;
    return true;
}
