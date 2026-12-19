/* Which way the screen is held, from gravity: nx_orient.h. */
#include <math.h>
#include "nx_orient.h"

/* The filter's time constant, the hold before a turn, and the gates. */
#define FILTER_US 80000.0f
#define HOLD_US 500000u
#define SHAKE_G 0.25f  /* a sample this far from 1 g: the console is moving */
#define FLAT_G 0.5f    /* gravity across the screen under this: lying nearly flat (under 30 degrees) */
#define SIDE_COS 0.82f /* cos 35 degrees: gravity this close to a side picks it */

void NxOrient_Reset(NxOrient *o)
{
    o->x = o->z = 0, o->y = 1;
    o->last = o->since = 0;
    o->candidate = -1;
    o->turn = 0;
}

int NxOrient_Feed(NxOrient *o, float x, float y, float z, uint64_t micros)
{
    float length = sqrtf(x * x + y * y + z * z), across, k;
    int candidate = -1;

    if (o->last == 0 || micros <= o->last || micros - o->last > 4 * HOLD_US)
        o->x = x, o->y = y, o->z = z; /* the first sample, or after a gap: taken as it is */
    else
    {
        k = (float)(micros - o->last) / FILTER_US;
        k = k > 1 ? 1 : k;
        o->x += (x - o->x) * k, o->y += (y - o->y) * k, o->z += (z - o->z) * k;
    }
    o->last = micros;
    if (fabsf(length - 1) > SHAKE_G)
    {
        /* Moving: what was held is held no longer. */
        o->since = 0, o->candidate = -1;
        return o->turn;
    }
    across = sqrtf(o->x * o->x + o->y * o->y);
    if (across >= FLAT_G)
    {
        if (o->y > SIDE_COS * across)
            candidate = 0; /* the bottom edge down */
        else if (-o->x > SIDE_COS * across)
            candidate = 1; /* the left edge down: the right one up */
        else if (o->x > SIDE_COS * across)
            candidate = 3;
    }
    if (candidate < 0 || candidate == o->turn)
    {
        o->since = 0, o->candidate = -1;
        return o->turn;
    }
    if (candidate != o->candidate)
        o->candidate = candidate, o->since = micros;
    else if (micros - o->since >= HOLD_US)
    {
        o->turn = candidate;
        o->since = 0, o->candidate = -1;
    }
    return o->turn;
}
