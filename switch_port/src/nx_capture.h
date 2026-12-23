/* Capture on the two main tables. Coordinates relative to the moving ball.
 * The beam narrows towards the hinge, following the Pokémon up from the
 * table. All motion comes from the game's sequence, including pauses. */
enum
{
    CAPTURE_SIDES = 48, CAPTURE_RINGS = 4, CAPTURE_MOTES = 48,
    CAPTURE_RAYS = 12, CAPTURE_STEPS = 12, CAPTURE_TINT = 0xf53786,
    CAPTURE_VERTICES = (3 * CAPTURE_RINGS + 2) * CAPTURE_SIDES
                     + CAPTURE_MOTES * 9 + CAPTURE_RAYS * 2 * (CAPTURE_STEPS + 1),
    CAPTURE_INDICES = (2 * CAPTURE_RINGS + 1) * CAPTURE_SIDES * 6
                    + CAPTURE_MOTES * 24 + CAPTURE_RAYS * CAPTURE_STEPS * 6
};

static float sCaptureCos[CAPTURE_SIDES], sCaptureSin[CAPTURE_SIDES];
static bool sCaptureLutReady;

static void CaptureLutInit(void)
{
    if (sCaptureLutReady)
        return;
    for (int j = 0; j < CAPTURE_SIDES; j++)
    {
        float a = j * (2 * (float)M_PI / CAPTURE_SIDES);
        sCaptureCos[j] = cosf(a);
        sCaptureSin[j] = sinf(a);
    }
    sCaptureLutReady = true;
}

/* Black edges disappear in the additive pass. */
static void CaptureRing(float x, float y, float z, float radius, float width, float energy, unsigned tint)
{
    unsigned start = sCapture.vertexCount;
    for (int j = 0; j < CAPTURE_SIDES; j++)
    {
        float c = sCaptureCos[j], s = sCaptureSin[j];
        for (int k = -1; k <= 1; k++)
        {
            float r = radius + k * width;
            float light = k ? 0 : energy;
            Colour((tint >> 16) * light, (tint >> 8 & 255) * light, (tint & 255) * light);
            Vert(&sCapture, x + r * c, y + r * s, z, 0, 0, 0, 0, 1);
        }
    }
    for (int j = 0; j < CAPTURE_SIDES; j++)
        for (int k = 0; k < 2; k++)
            EffectStrip(&sCapture, start + 3 * j + k, start + 3 * ((j + 1) % CAPTURE_SIDES) + k);
}

static void DrawCapture(const NxTableState *state)
{
    int tick = state->ball.captureTick;
    float p[3], base;
    if (!tick || !sCapture.vertices || !BallPosition(state, p, &base))
        return;

    bool charge = tick < 0, still = gNxSettings.reduceMotion;
    float clock = still ? 0 : abs(tick) / 30.f;
    float fade = charge ? sinf(-tick * ((float)M_PI / 28))
                        : fminf(1, fminf(tick / 6.f, (62 - tick) / 8.f));
    if (fade <= 0)
        return;

    // The target vanishes at phase 23. Draw the remaining energy up
    // through the mouth before the latch closes.
    float length = charge ? 0 : fminf(1, fminf(tick / 7.f, (59 - tick) / 25.f));
    length = fmaxf(0, length);
    float x = -2 * length, y = 53 * length, z = (base + 2 - p[2]) * length;
    float radius = charge ? 10 + 12 * fade : 3 + 17 * length;
    CaptureLutInit();
    sCapture.vertexCount = sCapture.indexCount = 0;
    if (length > 0)
    {
        for (int j = 0; j < CAPTURE_SIDES; j++)
        {
            float c = sCaptureCos[j], s = sCaptureSin[j];
            Colour(85, 7, 18);
            Vert(&sCapture, 2 * c, 2 * s, 0, 0, 0, 0, 0, 1);
            Colour(30, 2, 8);
            Vert(&sCapture, x + radius * c, y + radius * s, z, 0, 0, 0, 0, 1);
        }
        for (int j = 0; j < CAPTURE_SIDES; j++)
            EffectStrip(&sCapture, 2 * j, 2 * ((j + 1) % CAPTURE_SIDES));

        for (int j = 0; j < CAPTURE_RAYS; j++)
        {
            unsigned start = sCapture.vertexCount;
            for (int k = 0; k <= CAPTURE_STEPS; k++)
            {
                float t = k / (float)CAPTURE_STEPS;
                float a = j * (2 * (float)M_PI / CAPTURE_RAYS) + 1.6f * t + clock * 3;
                float r = 2 + (radius - 2) * t;
                float w = (.22f + .56f * t) * (j % 3 ? .55f : 1);
                Colour(155 - 70 * t, 42 - 36 * t, 76 - 50 * t);
                for (int side = -1; side <= 1; side += 2)
                    Vert(&sCapture, x*t + r*cosf(a) + side*w, y*t + r*sinf(a), z*t, 0, 0, 0, 0, 1);
                if (k)
                    EffectStrip(&sCapture, start + 2*k - 2, start + 2*k);
            }
        }
        for (int j = 0; j < 3; j++)
        {
            float t = j / 3.f + 1 - clock * 1.4f;
            t -= floorf(t);
            CaptureRing(x*t, y*t, z*t, 2 + (radius - 2)*t, 1.5f, .85f*sinf(t*(float)M_PI), CAPTURE_TINT);
        }
    }
    CaptureRing(x, y, z, radius, 2.35f, 1, CAPTURE_TINT);
    float c = cosf(CAMERA_PITCH), s = sinf(CAMERA_PITCH);
    for (int j = 0; j < CAPTURE_MOTES; j++)
    {
        float u = clock + j * .618034f;
        u -= floorf(u);
        float t = 1 - u*u;
        float a = j * 2.13f + 4 * u;
        float r = charge ? radius * (.6f + .55f*t) : 2 + (radius + j % 9) * t;
        float h = charge ? (u - .5f) * 22 : j % 9;
        float size = sinf(u*(float)M_PI) * (j % 4 ? 1.18f : 3.6f);
        EffectStar(&sCapture, x*t + r*cosf(a), y*t + r*sinf(a), z*t + h*t,
                   size, c, s, j % 3 ? 0xff2671 : 0xffbb39, j % 4 == 0);
    }
    Colour(255, 255, 255);
    Upload(&sCapture, true);
    Mat4 origin = Translation(p[0], p[1], p[2]);
    Model(&origin);
    Textured(sWhite);
    SetLight(false);
    sU.alphaRef = 0;
    sState.depth = NXG_DEPTH_TEST_ONLY;
    sState.blend = NXG_BLEND_ADD_ALPHA;
    Material(1.18f, .98f, 1.15f, (charge ? .92f : .8f) * fade);
    DrawMesh(&sCapture);
    sState.blend = NXG_BLEND_ALPHA;
    sState.depth = NXG_DEPTH_LEQUAL;
    sU.alphaRef = .25f;
    SetLight(true);
    Material(1, 1, 1, 1);
}
