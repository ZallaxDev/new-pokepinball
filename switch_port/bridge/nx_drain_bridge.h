/* The ball past the drain's edge. The game holds it there, where its screen
 * ended; in 3D it goes on down under the front wall (src/nx_drain.h), at the
 * speed it came with, until something brings it back. Only the renderer's
 * ball moves. */
enum { DRAIN_HIDDEN = 14, DRAIN_LOST_BACK = 10, DRAIN_RISE_FROM = 198, DRAIN_RISE_TO = 174 };

static struct
{
    float x, y, vx, vy; // the last place in play, and its step there
    unsigned tick, frame;
} sDrain = {120, 444, 0, 4, 0, 0};

static void FillDrain(void)
{
    NxTableBall *ball = &sTable.ball;
    float edge = gBoardConfig.fieldLayout.ballDrainY;
    bool8 ticked = sDrain.frame != gMain.fieldFrameCount;

    ball->fallX = ball->fallY = ball->lift = 0;
    if ((gMain.selectedField >= MAIN_FIELD_COUNT && !ON_GB_BONUS) || !gNxSettings.pokemon3d)
        return;
    sDrain.frame = gMain.fieldFrameCount;
    if (gMain.modeChangeFlags & MODE_CHANGE_BALL_SAVER && gMain.animationTimer < 203)
        return; // FillBallSaver
    if (ball->y < edge)
    {
        float dx = ball->x - sDrain.x, dy = ball->y - sDrain.y;
        if (ticked)
        {
            bool8 falling = dy > 0 && dy < 30 && dx > -30 && dx < 30;
            sDrain.vx = falling ? dx : 0;
            sDrain.vy = falling ? dy : 4;
            sDrain.x = ball->x;
            sDrain.y = ball->y;
            sDrain.tick = 0;
        }
        return;
    }
    if (ticked || !sDrain.tick)
    {
        if (!sDrain.tick++)
        {
            sDrain.x = ball->x - sDrain.vx;
            sDrain.y = max(sDrain.y, edge - sDrain.vy);
        }
    }
    // The gap's own slope hurries a slow one.
    float t = sDrain.tick, y = sDrain.y + sDrain.vy * t + .15f * t * t;
    float side = ON_GB_BONUS ? 29 : 13.5f; // the gap's half width, less the ball
    float x = min(max(sDrain.x + sDrain.vx * t, 120 - side), 120 + side);
    if (ball->lostTick >= DRAIN_LOST_BACK && !gNxSettings.reduceMotion)
        return; // it rises where the game has it (LostLift)
    ball->fallX = x - ball->x;
    ball->fallY = y - ball->y;
    if (ball->fallY > DRAIN_HIDDEN)
        ball->hidden = TRUE;
}

// Out of the gap and into the hands, wherever these are by then.
static void RiseFromDrain(int timer)
{
    NxTableBall *ball = &sTable.ball;
    float u = (float)(DRAIN_RISE_FROM - timer) / (DRAIN_RISE_FROM - DRAIN_RISE_TO);

    if (u >= 1)
        return;
    if (u <= 0)
    {
        ball->hidden = TRUE;
        return;
    }
    // Along the gap to its lip, up over the walls, then across.
    float x = min(max(sDrain.x, 106.5f), 133.5f);
    float out = min(u / .35f, 1), up = min(max(u - .15f, 0) / .5f, 1), over = max(u - .3f, 0) / .7f;
    up = up * up * (3 - 2 * up);
    over = over * over * (3 - 2 * over);
    ball->lift = ball->z * up;
    ball->z = 0;
    ball->x = x + (ball->x - x) * over;
    float y = 462 - 26 * out * (2 - out);
    ball->y = y + (ball->y - y) * over;
}
