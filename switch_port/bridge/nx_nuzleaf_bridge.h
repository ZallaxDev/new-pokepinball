// Ruby's Nuzleaf, on its ramp (UpdateNuzleafEntity). Included by
// nx_board_bridge.c, whose place in the sandbox's pass it runs at.
//
// The game moves it from one place to another in a single frame: from where
// it sits after the first hit to the lane's end, and from the bridge it makes
// over the gap back to its lower place. And while its camera is away it stops
// it, half thrown or half fallen (AllBoardProcess_3 calls it for the camera's
// upper rows only). The whole table shows all that. Here its model goes all
// the way, by a clock of its own. Only the picture: where and when the ball
// hits it are the game's.

enum { NUZLEAF_STANDS, NUZLEAF_THROWN, NUZLEAF_TEETERS, NUZLEAF_LIES, NUZLEAF_RETURNS };

// The middle of its feet along the lane, in the sprites' pixels.
#define NUZLEAF_LOWER_X 44
#define NUZLEAF_UPPER_X 80
#define NUZLEAF_LIP_X 88

// The way back, in game frames: it gets up, then two hops down the lane. It is
// over long before the ball, which has just left the ramp, can come back to it.
#define NUZLEAF_RISE 14
#define NUZLEAF_HOP 15
#define NUZLEAF_RETURN (NUZLEAF_RISE + 2 * NUZLEAF_HOP)
// The game's own times: thrown, sat, and the fall over the gap's edge.
#define NUZLEAF_THROW 24
#define NUZLEAF_SIT 35
#define NUZLEAF_FALL 16
// Hit in the middle of a movement, the new one starts from where it is.
#define NUZLEAF_CATCH_UP 8

static struct
{
    int phase;
    unsigned drawn;       // the system's frame it was last drawn at
    unsigned tick, since; // its own clock, and the phase's start by it
    unsigned change;      // the frame that the drawn movement changed at
    unsigned fall;        // frames since it leans over the edge, 0 before
    float x, lift, tip;   // as last drawn
    float offX, offLift, offTip; // from the new phase's own start
} sNuzleaf;

static float NuzleafEase(float t)
{
    t = t < 0 ? 0 : t > 1 ? 1 : t;
    return t * t * (3 - 2 * t);
}

static void MoveNuzleaf(const struct PinballGame *game)
{
    // gNuzleafAnimFrameData's pictures from the first hit's to the bridge's:
    // 0 .. 5 thrown (4 frames each), 6 sat, 7 .. 15 teetering (8 each), 16 and
    // 17 leaning over the gap (8 each), 18 .. 23 lying (31, then 5 each).
    static const uint8_t thrown[] = {2, 3, 3, 3, 4, 4};
    int state = game->nuzleafEntityState, index = game->nuzleafFrameIndex, timer = game->nuzleafFrameTimer;
    unsigned missed = gMain.systemFrameCount - sNuzleaf.drawn;
    // Another board, or frames not drawn: no movement to go on with.
    bool fresh = sBoardFrame.entered || missed > 4;

    sNuzleaf.drawn = gMain.systemFrameCount;
    // Its clock stops in the pause only: the board's own frame count also does
    // under the banners and the ball saver, while the game goes on moving it.
    if (!fresh && (gMain.modeChangeFlags & MODE_CHANGE_PAUSE))
        return;

    unsigned tick = sNuzleaf.tick + (missed > 0);
    int phase = NUZLEAF_STANDS, begun = 0; // how long ago, for the game
    unsigned pose = (gMain.systemFrameCount % 36) / 18;
    float x = game->nuzleafPositionIndex == 1 ? NUZLEAF_UPPER_X : NUZLEAF_LOWER_X, lift = 0, tip = 0;

    switch (state)
    {
    case NUZLEAF_STATE_KNOCKED_BACK:
        begun = index < 6 ? index * 4 + timer : NUZLEAF_THROW + timer;
        // fall through
    case NUZLEAF_STATE_HIT_ON_RAMP:
        phase = NUZLEAF_THROWN;
        break;
    case NUZLEAF_STATE_TEETERING:
        begun = (index - 7) * 8 + timer;
        // fall through
    case NUZLEAF_STATE_HIT_AT_EDGE:
        phase = NUZLEAF_TEETERS;
        break;
    case NUZLEAF_STATE_HANGS_OVER_GAP:
    case NUZLEAF_STATE_READY_TO_RESET:
        phase = NUZLEAF_LIES;
        begun = index == 18 ? timer : 0;
        break;
    default:
        if (!fresh && game->nuzleafPositionIndex == 0
            && (sNuzleaf.phase == NUZLEAF_LIES
                || (sNuzleaf.phase == NUZLEAF_RETURNS && tick - sNuzleaf.since < NUZLEAF_RETURN)))
            phase = NUZLEAF_RETURNS;
    }
    bool changed = fresh || phase != sNuzleaf.phase;
    if (changed)
    {
        sNuzleaf.since = tick - begun;
        sNuzleaf.fall = 0;
    }
    int t = tick - sNuzleaf.since;

    switch (phase)
    {
    case NUZLEAF_THROWN:
    {
        // Up the lane to its new place, where it sits a while.
        float way = t < NUZLEAF_THROW ? t / (float)NUZLEAF_THROW : 1;

        x = NUZLEAF_LOWER_X + (NUZLEAF_UPPER_X - NUZLEAF_LOWER_X) * way;
        if (t < NUZLEAF_THROW + NUZLEAF_SIT)
        {
            lift = 36 * way * (1 - way) - 3 * way; // sat, 3 lower
            pose = t < NUZLEAF_THROW ? thrown[t / 4] : 5;
        }
        break;
    }
    case NUZLEAF_TEETERS:
        // On one foot, then over, to lie there when the game says so.
        x = NUZLEAF_UPPER_X + 4 + (NUZLEAF_LIP_X - NUZLEAF_UPPER_X - 4) * NuzleafEase(t / 24.f);
        pose = t / 8 % 2 ? 6 : 7;
        if (state == NUZLEAF_STATE_TEETERING && index >= 16)
        {
            sNuzleaf.fall = changed ? (unsigned)((index - 16) * 8 + timer + 1) : sNuzleaf.fall + tick - sNuzleaf.tick;
            float over = sNuzleaf.fall < NUZLEAF_FALL ? sNuzleaf.fall / (float)NUZLEAF_FALL : 1;

            tip = over * over * over;
            pose = tip == 1 ? 10 : sNuzleaf.fall <= NUZLEAF_FALL / 2 ? 8 : 9;
        }
        break;
    case NUZLEAF_LIES:
        x = NUZLEAF_LIP_X;
        tip = 1;
        pose = t < 31 ? 10 : 10 + (t - 31) / 5 % 2;
        break;
    case NUZLEAF_RETURNS:
    {
        float hop = (t - NUZLEAF_RISE) / (float)NUZLEAF_HOP;

        x = NUZLEAF_LIP_X;
        tip = 1 - NuzleafEase(t / (float)NUZLEAF_RISE);
        pose = 0;
        if (hop > 0)
        {
            float part = hop < 1 ? hop : hop - 1;

            x += (NUZLEAF_LOWER_X - NUZLEAF_LIP_X) * hop / 2;
            lift = 36 * part * (1 - part);
        }
        break;
    }
    }

    if (changed)
    {
        sNuzleaf.offX = fresh ? 0 : sNuzleaf.x - x;
        sNuzleaf.offLift = fresh ? 0 : sNuzleaf.lift - lift;
        sNuzleaf.offTip = fresh ? 0 : sNuzleaf.tip - tip;
        sNuzleaf.change = tick;
    }
    float left = 1 - NuzleafEase((tick - sNuzleaf.change) / (float)NUZLEAF_CATCH_UP);

    sNuzleaf.phase = phase;
    sNuzleaf.tick = tick;
    sTable.nuzleaf.x = sNuzleaf.x = x + sNuzleaf.offX * left;
    sTable.nuzleaf.lift = sNuzleaf.lift = lift + sNuzleaf.offLift * left;
    sTable.nuzleaf.tip = sNuzleaf.tip = tip + sNuzleaf.offTip * left;
    sTable.nuzleaf.pose = pose;
}
