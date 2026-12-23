/* The ball lost for good on the two main tables: it rises out of the drain in
 * a light of its own colour and comes apart into sparks that climb away, while
 * the game waits to count the bonus. All of it goes by the game's own count,
 * so that a pause holds it still. Its pose: LostLift, BallScale, BallFade. */
enum { LOST_MOTES = 44, LOST_LIFE = 26 };

static unsigned LostTint(unsigned upgrade)
{
    static const unsigned tint[] = {0xff2f4b, 0x2f78ff, 0xffb210, 0xa63cff};
    return tint[upgrade < 4 ? upgrade : 0];
}

/* How much the ball shines, over its own colours. */
static float LostShine(const NxTableBall *ball)
{
    return ball->lostTick && !gNxSettings.reduceMotion ? 1 + .45f * LostRamp(ball->lostTick, 10, 50) : 1;
}

static void DrawLostBall(const NxTableState *state)
{
    int tick = state->ball.lostTick;
    float p[3], base;

    if (!tick || !sCapture.vertices)
        return;
    BallPosition(state, p, &base);
    /* The effects stay at the edge while it falls past it. */
    if (DrainOpen() && !LostBack(&state->ball))
    {
        p[0] = state->ball.x + state->shakeX;
        p[1] = state->ball.y + state->shakeY;
        p[2] = BALL_RADIUS + LostLift(tick);
        base = 0;
    }
    unsigned tint = LostTint(state->ball.upgrade);
    float x = p[0], y = p[1], z = p[2], c = cosf(CAMERA_PITCH), s = sinf(CAMERA_PITCH);
    bool still = gNxSettings.reduceMotion;
    CaptureLutInit();
    sCapture.vertexCount = sCapture.indexCount = 0;

    /* The floor darkens round it, for the light to be seen over the sand:
     * discs over one another, for a soft edge. */
    float dark = still ? sinf(LostRamp(tick, 0, 70) * (float)M_PI) : LostRamp(tick, 0, 14) * (1 - LostRamp(tick, 54, 72));
    Textured(sWhite);
    SetLight(false);
    sU.alphaRef = 0;
    sState.depth = NXG_DEPTH_TEST_ONLY;
    Material((tint >> 16) / 1600.f, (tint >> 8 & 255) / 1600.f, (tint & 255) / 1300.f, .055f * dark);
    for (int j = 1; j <= 18; j++)
    {
        Mat4 place = Translation(x, y - 6, base + .6f), size = Scaling(.42f * j, .34f * j, 1);
        place = Multiply(&place, &size);
        Model(&place);
        DrawMesh(&sShadow);
    }

    /* Its sparks: each leaves the ball where it was then, and climbs in a
     * widening turn. */
    for (int j = 0; j < LOST_MOTES && !still; j++)
    {
        float born = 8 + 37 * (j / (float)LOST_MOTES), age = (tick - born) / LOST_LIFE;
        if (age <= 0 || age >= 1)
            continue;
        float a = j * 2.39996f + 3.2f * age, r = 5 + (12 + j % 7 * 2) * sqrtf(age);
        float h = base + BALL_RADIUS + LostLift(born) + (30 + j % 5 * 7) * age;
        float size = sinf(sqrtf(age) * (float)M_PI) * (j % 3 ? 1.5f : 3.8f);
        EffectStar(&sCapture, x + r * cosf(a), y + .7f * r * sinf(a), h, size, c, s, j % 4 == 1 ? 0xfff0b0 : tint, j % 3 == 0);
    }
    unsigned solid = sCapture.indexCount;

    /* The light: round the ball, a ring that opens on the floor as it leaves,
     * and another with a last star where it goes out. */
    if (still)
        EffectStar(&sCapture, x, y, z, BALL_RADIUS * 2.2f * dark, c, s, 0, false);
    else
    {
        float glow = LostRamp(tick, 4, 40) * (1 - LostRamp(tick, 54, 66));
        float open = LostRamp(tick, 1, 30), burst = (tick - 51) / 20.f;
        EffectStar(&sCapture, x, y, z, BALL_RADIUS * 2.2f * glow, c, s, 0, false);
        if (tick < 32)
            CaptureRing(x, y - 4, base + 1, 6 + 36 * open, 3.2f, 1 - open, tint);
        if (burst > 0 && burst < 1)
        {
            CaptureRing(x, y, z, 4 + 28 * sqrtf(burst), 2.4f, 1 - burst, tint);
            /* Before what is left of the ball. */
            EffectStar(&sCapture, x, y + 12 * s, z + 12 * c, 17 * sinf(sqrtf(burst) * (float)M_PI), c, s, tint, true);
        }
    }
    Colour(255, 255, 255);
    Upload(&sCapture, true);

    Mat4 origin = Identity();
    Model(&origin);
    Material(1, 1, 1, 1);
    Mesh part = MeshRange(&sCapture, 0, solid);
    DrawMesh(&part);
    if (sCapture.indexCount > solid)
    {
        part = MeshRange(&sCapture, solid, sCapture.indexCount);
        sState.blend = NXG_BLEND_ADD_ALPHA;
        Material(.35f + .65f * (tint >> 16) / 255, .35f + .65f * (tint >> 8 & 255) / 255,
                 .35f + .65f * (tint & 255) / 255, .62f);
        DrawMesh(&part);
        sState.blend = NXG_BLEND_ALPHA;
    }
    sState.depth = NXG_DEPTH_LEQUAL;
    sU.alphaRef = .25f;
    SetLight(true);
    Material(1, 1, 1, 1);
}
