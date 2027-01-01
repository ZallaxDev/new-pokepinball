#ifndef NX_SCREEN_ROTATION_H
#define NX_SCREEN_ROTATION_H

/* Clockwise quarter turns in top-left pixel coordinates. A desktop cabinet
 * can have its panel mounted in either direction. Keep the logical picture,
 * presentation matrix and inverse input transform in agreement. */
static inline void NxScreenRotation_Size(int turns, int width, int height, int *outWidth, int *outHeight)
{
    *outWidth = (turns & 1) ? height : width;
    *outHeight = (turns & 1) ? width : height;
}

static inline void NxScreenRotation_Matrix(int turns, int width, int height, float x, float y, float scale, float m[6])
{
    switch (turns)
    {
    case 1:
        m[0] = 0, m[1] = scale, m[2] = -scale, m[3] = 0, m[4] = x + height * scale, m[5] = y;
        break;
    case 2:
        m[0] = -scale, m[1] = 0, m[2] = 0, m[3] = -scale, m[4] = x + width * scale, m[5] = y + height * scale;
        break;
    case 3:
        m[0] = 0, m[1] = -scale, m[2] = scale, m[3] = 0, m[4] = x, m[5] = y + width * scale;
        break;
    default:
        m[0] = scale, m[1] = 0, m[2] = 0, m[3] = scale, m[4] = x, m[5] = y;
        break;
    }
}

static inline void NxScreenRotation_ToPicture(int turns, int width, int height, float x, float y, float scale,
                                               float sx, float sy, float *px, float *py)
{
    float bx = (sx - x) / scale, by = (sy - y) / scale;

    switch (turns)
    {
    case 1:
        *px = by, *py = height - bx;
        break;
    case 2:
        *px = width - bx, *py = height - by;
        break;
    case 3:
        *px = width - by, *py = bx;
        break;
    default:
        *px = bx, *py = by;
        break;
    }
}

/* Only the first controller on a handheld Switch is attached to the screen.
 * Desktop rotation changes presentation and pointer coordinates, never the
 * independent controller's D-pad or analog sticks. A docked Switch has zero
 * turns; preserve the existing handheld quarter-turn behavior. */
static inline void NxScreenRotation_PadDirection(int turns, int index, int *x, int *y)
{
#ifdef __SWITCH__
    if (index == 0)
    {
        int sx = *x, sy = *y;
        if (turns == 1)
            *x = sy, *y = -sx;
        else if (turns == 3)
            *x = -sy, *y = sx;
    }
#else
    (void)turns;
    (void)index;
    (void)x;
    (void)y;
#endif
}

#endif
