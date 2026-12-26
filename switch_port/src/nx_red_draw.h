/* The Game Boy's Red and Blue tables in 3D (included by nx_table.c, whose
 * meshes and matrices it uses). The machine, the walls and the floor are their
 * models (3ds_port/tools/board/blender/gb_red.py, gb_blue.py); here is what
 * moves on them and their lights. What is the same on both is in Red's. */

#include "nx_boss_models.h"

static void Textured(NxGfxTexture *texture);
static void SetLight(bool lit);
static void Material(float r, float g, float b, float a);
static void BoardOutline(const Mesh *mesh, float width);

/* Light around a lit lamp, on what it is let into: a disc, 25 vertices and 72 indices. */
static void GlowDisc(Mesh *mesh, float x, float y, float z, float r, const float rgb[3], float level)
{
    enum { N = 24 };
    unsigned middle, ring;

    Colour(rgb[0] * level, rgb[1] * level, rgb[2] * level);
    middle = Vert(mesh, x, y, z, 0, 0, 0, 0, 1);
    Colour(0, 0, 0);
    ring = mesh->vertexCount;
    for (unsigned i = 0; i < N; i++)
        Vert(mesh, x + r * cosf(i * 2 * (float)M_PI / N), y + r * sinf(i * 2 * (float)M_PI / N), z, 0, 0, 0, 0, 1);
    for (unsigned i = 0; i < N; i++)
        Tri(mesh, middle, ring + i, ring + (i + 1) % N);
}

static float GbEase(float t)
{
    return t * t * (3 - 2 * t);
}

#if defined(GBRED_MODEL_MACHINE) && defined(GBBLUE_MODEL_MACHINE)
enum { GB_SHUTTER0, GB_SHUTTER1, GB_SHUTTER2, GB_FLAP, GB_LANE, GB_GOO_MIDDLE, GB_GOO_LARGE, GB_PLUNGER, GB_SPRING, GB_BUTTON, GB_SLOT_UP, GB_SLOT_DOWN, GB_FRAME, GB_PARTS };
static Mesh sGbParts[GB_PARTS], sGbLights, sGbGlow;
/* How far each part that comes and goes is up, 0 .. 1. */
static float sGbUp[GB_PARTS];
enum { GB_LAMPS = GBRED_LAMPS > GBBLUE_LAMPS ? GBRED_LAMPS : GBBLUE_LAMPS };
static float sGbLamp[GB_LAMPS]; /* each lamp's light, 0 .. 1 */
static float sGbField;  /* Blue's arrow, as it turns, radians */
static float sGbFigure[2][3]; /* Blue's 1 2 3 at the sides, each one's light */
static bool sGbNew;
static float sGbLid; /* how far the slot's lids are shut, 0 .. 1 */
static float sGbPlunger, sGbRecoil, sGbSwing; /* where it is, and how it swings as it is let go */
static float sGbStruck[4]; /* the flash under a bumper, 0 .. 1 */

/* Where a table has its lamps (the first of each group) and its dials. */
typedef struct
{
    const float (*lamps)[4];
    unsigned count, upgrade, swtch, orbit, left, cave, lane, caught, saver, again, field;
    const float (*digits)[3];
    float dialX, dialY;
} GbPlan;
#define GB_PLAN(Name, NAME, Field)                                                                                             \
    {k##Name##Lamps, NAME##_LAMPS, NAME##_LAMP_UPGRADE, NAME##_LAMP_SWITCH, NAME##_LAMP_ORBIT, NAME##_LAMP_LEFT,               \
     NAME##_LAMP_CAVE, NAME##_LAMP_LANE, NAME##_LAMP_CAUGHT, NAME##_LAMP_SAVER, NAME##_LAMP_AGAIN, Field, k##Name##Digits,     \
     NAME##_DIAL_X, NAME##_DIAL_Y}
static const GbPlan kGbRedPlan = GB_PLAN(GbRed, GBRED, GBRED_LAMPS), kGbBluePlan = GB_PLAN(GbBlue, GBBLUE, GBBLUE_LAMP_FIELD);

static const GbPlan *GbPlanNow(void)
{
    return GbBlueTable() ? &kGbBluePlan : &kGbRedPlan;
}

static void FreeGbRed(void)
{
    for (unsigned i = 0; i < GB_PARTS; i++)
        MeshFree(&sGbParts[i]);
    MeshFree(&sGbLights);
    MeshFree(&sGbGlow);
}

static bool BuildGbRed(void)
{
#define PART(i, Name, NAME) BuildModelPart(&sGbParts[i], kGbRedModel##Name, kGbRedModel##Name##Colours, GBRED_MODEL_##NAME)
#define BLUE(i, Name, NAME) BuildModelPart(&sGbParts[i], kGbBlueModel##Name, kGbBlueModel##Name##Colours, GBBLUE_MODEL_##NAME)
    if (!PART(GB_PLUNGER, Plunger, PLUNGER) || !PART(GB_SPRING, Spring, SPRING) || !MeshAlloc(&sGbLights, 24576, 24576)
        || !MeshAlloc(&sGbGlow, (GB_LAMPS + 12) * 25, (GB_LAMPS + 12) * 72))
        return false;
    if (GbBlueTable() ? !BLUE(GB_LANE, LaneGate, LANEGATE) || !BLUE(GB_BUTTON, Button, BUTTON) || !BLUE(GB_SLOT_UP, SlotUp, SLOTUP) || !BLUE(GB_SLOT_DOWN, SlotDown, SLOTDOWN) || !BLUE(GB_FRAME, Frame, FRAME)
                      : !PART(GB_SHUTTER0, Shutter0, SHUTTER0) || !PART(GB_SHUTTER1, Shutter1, SHUTTER1) || !PART(GB_SHUTTER2, Shutter2, SHUTTER2)
                            || !PART(GB_FLAP, Flap, FLAP) || !PART(GB_LANE, LaneGate, LANEGATE) || !PART(GB_GOO_MIDDLE, GooMiddle, GOOMIDDLE)
                            || !PART(GB_GOO_LARGE, GooLarge, GOOLARGE) || !PART(GB_SLOT_UP, SlotUp, SLOTUP)
                            || !PART(GB_SLOT_DOWN, SlotDown, SLOTDOWN) || !PART(GB_FRAME, Frame, FRAME))
        return false;
#undef BLUE
#undef PART
    for (unsigned i = 0; i < GB_PARTS; i++)
        if (sGbParts[i].vertexCount)
            Upload(&sGbParts[i], false);
    sGbNew = true;
    return true;
}

/* Once a frame. */
static void UpdateGbRed(const NxTableState *state)
{
    const NxGbRed *red = &state->gbRed;
    const GbPlan *plan = GbPlanNow();
    const bool here = !GbBlueTable(), out = GbBlueTable() && !(red->struck >> 3 & 1);
    const bool up[GB_PARTS] = {here && red->roof, here && red->roof, here && red->roof, here && red->flap, !red->lane,
                               here && red->ditto == NX_GB_DITTO_MIDDLE, here && red->ditto == NX_GB_DITTO_LARGE, true, true, out, false, false, red->picture};
    /* Frames each takes: the walls at once to the eye, Ditto at its own pace. */
    static const float kFrames[GB_PARTS] = {7, 8, 9, 7, 8, 16, 16, 1, 1, 4, 1, 1, 6};

    if (!GbTable() || !sTableModel)
        return;
    for (unsigned i = 0; i < GB_PARTS; i++)
        sGbUp[i] = sGbNew ? up[i] : fminf(1, fmaxf(0, sGbUp[i] + (up[i] ? 1 : -1) / kFrames[i]));
    /* The slot's lids follow the game's three steps, which it takes for its own trap. */
    float shut = 1 - red->slot / 2.f, by = shut - sGbLid;
    sGbLid = sGbNew ? shut : sGbLid + fminf(.14f, fmaxf(-.14f, by));
    sGbUp[GB_SLOT_UP] = sGbUp[GB_SLOT_DOWN] = sGbLid;
    for (unsigned i = 0; i < plan->count; i++)
    {
        bool lit;
        if (i < plan->swtch)
            lit = red->upgrade >> i & 1;
        else if (i >= plan->field)
            lit = true;
        else if (i >= plan->cave && i < plan->lane)
            lit = red->cave >> (i - plan->cave) & 1;
        else if (i >= plan->left && i < plan->cave)
            lit = red->arrows >> (i - plan->left) & 1;
        else if (i >= plan->caught)
            lit = i >= plan->again ? red->again : i >= plan->saver ? red->saver : red->balls[i - plan->caught] & 1;
        else /* a switch: while the ball is on it */
            lit = !state->ball.hidden && hypotf(state->ball.x - plan->lamps[i][1], state->ball.y - plan->lamps[i][2]) < 9;
        sGbLamp[i] = sGbNew ? lit : lit ? fminf(1, sGbLamp[i] + .34f) : fmaxf(0, sGbLamp[i] - .07f);
    }
    for (unsigned i = 0; i < 4; i++)
        sGbStruck[i] = red->struck >> i & 1 ? 1 : sGbNew ? 0 : fmaxf(0, sGbStruck[i] - .08f);
    /* The arrow turns by the shorter way. */
    float turn = red->field * (float)M_PI / 2 - sGbField;
    turn -= roundf(turn / (2 * (float)M_PI)) * 2 * (float)M_PI;
    sGbField += sGbNew ? turn : turn * .22f;
    for (unsigned side = 0; side < 2; side++)
        for (unsigned i = 0; i < 3; i++)
        {
            float t = red->count[side] == i + 1 ? 1 : red->steady[side] > i ? .36f : 0; /* (outlined too: on Psyduck's side the wall is as light as they are) */
            sGbFigure[side][i] = sGbNew ? t : sGbFigure[side][i] + (t - sGbFigure[side][i]) * .3f;
        }
    if (red->plunger < 2 && sGbPlunger > 2.5f)
        sGbSwing = -5.5f;
    sGbPlunger = red->plunger;
    sGbSwing = (sGbSwing - .45f * sGbRecoil) * .84f;
    sGbRecoil += sGbSwing;
    sGbNew = false;
}

/* A part's place: down into the floor, or for Ditto flat on it. */
static Mat4 GbPart(const NxTableState *state, unsigned i)
{
    float t = GbEase(sGbUp[i]);
    Mat4 m = Translation(state->shakeX, state->shakeY, 0), part;

    if (i == GB_PLUNGER || i == GB_SPRING)
    {
        /* The spring's far end stays, in the sleeve. */
        float down = sGbPlunger + sGbRecoil;
        m = Translation(state->shakeX + GBRED_LANE_X, state->shakeY + GBRED_LANE_Y + BALL_RADIUS + down, 0);
        part = i == GB_SPRING ? Scaling(1, 1 - down / GBRED_SPRING, 1) : Scaling(1, 1, 1);
    }
    else if (i == GB_GOO_MIDDLE || i == GB_GOO_LARGE)
        part = Scaling(1, 1, fmaxf(.01f, t));
    else if (i == GB_BUTTON)
        part = Translation(-3.6f * (1 - t), 0, 0); /* into its wall */
    else if (i == GB_SLOT_UP || i == GB_SLOT_DOWN)
    {
        /* Under the rim, each to its side. */
        float edge = GBRED_SLOT_Y + (i == GB_SLOT_UP ? -GBRED_SLOT_R : GBRED_SLOT_R);
        Mat4 back = Translation(0, -edge, 0), narrow = Scaling(1, fmaxf(.02f, t), 1);
        part = Translation(0, edge, 0);
        part = Multiply(&part, &narrow), part = Multiply(&part, &back);
    }
    else
        part = Translation(0, 0, (i == GB_FRAME ? -3 : -11) * (1 - t));
    return Multiply(&m, &part);
}

static bool GbShown(unsigned i)
{
    return i == GB_BUTTON ? GbBlueTable() : sGbUp[i] > 0;
}

/* Its solid parts in a pass that writes only depth, seen from viewProjection. */
static void DrawGbDepth(const NxTableState *state, const Mat4 *viewProjection, bool shadow)
{
    if (!GbTable() || !sTableModel)
        return;
    for (unsigned i = 0; i < GB_PARTS; i++)
    {
        Mat4 m = GbPart(state, i), mvp = Multiply(viewProjection, &m);
        if (!GbShown(i))
            continue;
        memcpy(sDepthU.mvp, mvp.m, sizeof(sDepthU.mvp));
        if (shadow)
            memcpy(sDepthU.model, m.m, sizeof(sDepthU.model));
        DrawMesh(&sGbParts[i]);
    }
}

static void GbLens(const float (*tris)[3][8], const unsigned char (*colours)[3][3], unsigned count, const float *lamp, float z, float size, const float rgb[3])
{
    float c = size * cosf(lamp[3]), s = size * sinf(lamp[3]);

    for (unsigned t = 0; t < count; t++)
    {
        unsigned at[3];
        for (unsigned k = 0; k < 3; k++)
        {
            const float *v = tris[t][k];
            float shade = colours[t][k][0] / 255.f;
            Colour(fminf(255, rgb[0] * shade), fminf(255, rgb[1] * shade), fminf(255, rgb[2] * shade));
            at[k] = Vert(&sGbLights, lamp[1] + v[0] * c - v[1] * s, lamp[2] + v[0] * s + v[1] * c, v[2] + z, 0, 0,
                         (v[5] * c - v[6] * s) / size, (v[5] * s + v[6] * c) / size, v[7]);
        }
        Tri(&sGbLights, at[0], at[1], at[2]);
    }
}

static void GbHalo(float x, float y, float z, float r, const float rgb[3], float level)
{
    GlowDisc(&sGbGlow, x, y, z, r, rgb, level);
}

static void BuildGbLights(const NxTableState *state)
{
#define LENS(Name, NAME, at, z, rgb) GbLens(kGbRedModel##Name, kGbRedModel##Name##Colours, GBRED_MODEL_##NAME, at, z, 1, rgb)
#define BLUE(Name, NAME, at, z, size, rgb) GbLens(kGbBlueModel##Name, kGbBlueModel##Name##Colours, GBBLUE_MODEL_##NAME, at, z, size, rgb)
    typedef struct { unsigned first; float off[3], on[3]; } Group;
    static const Group kBlueGroups[] = {
        {GBBLUE_LAMP_UPGRADE, {168, 186, 214}, {255, 226, 92}}, {GBBLUE_LAMP_SWITCH, {214, 172, 24}, {255, 250, 150}},
        {GBBLUE_LAMP_ORBIT, {236, 190, 16}, {255, 255, 168}},   {GBBLUE_LAMP_LEFT, {28, 74, 190}, {255, 122, 30}},
        {GBBLUE_LAMP_CAVE, {168, 186, 214}, {255, 226, 92}},    {GBBLUE_LAMP_LANE, {214, 172, 24}, {255, 250, 150}},
        {GBBLUE_LAMP_CAUGHT, {112, 122, 150}, {255, 72, 64}},   {GBBLUE_LAMP_SAVER, {40, 84, 190}, {170, 240, 255}},
        {GBBLUE_LAMP_AGAIN, {150, 40, 60}, {255, 170, 120}},    {GBBLUE_LAMP_FIELD, {0, 88, 240}, {40, 132, 255}},
        {GBBLUE_LAMPS, {0}, {0}}};
    static const Group kRedGroups[] = {
        {GBRED_LAMP_UPGRADE, {150, 150, 176}, {255, 226, 92}}, {GBRED_LAMP_SWITCH, {44, 150, 226}, {150, 232, 255}},
        {GBRED_LAMP_ORBIT, {186, 204, 24}, {236, 255, 96}},    {GBRED_LAMP_LEFT, {112, 14, 40}, {255, 104, 64}},
        {GBRED_LAMP_CAVE, {150, 150, 176}, {255, 226, 92}},    {GBRED_LAMP_LANE, {170, 52, 176}, {255, 140, 255}},
        {GBRED_LAMP_CAUGHT, {112, 112, 136}, {255, 72, 64}},   {GBRED_LAMP_SAVER, {66, 98, 168}, {170, 240, 255}},
        {GBRED_LAMP_AGAIN, {150, 58, 84}, {255, 170, 120}},
        {GBRED_LAMPS, {0}, {0}}};
    const GbPlan *plan = GbPlanNow();
    const Group *kGroups = GbBlueTable() ? kBlueGroups : kRedGroups;

    sGbLights.vertexCount = sGbLights.indexCount = sGbGlow.vertexCount = sGbGlow.indexCount = 0;
    for (unsigned i = 0, g = 0; i < plan->count; i++)
    {
        while (i >= kGroups[g + 1].first)
            g++;
        const float *lamp = plan->lamps[i];
        /* Under the roof or Ditto it is not there to be seen. */
        if (i < plan->orbit && sGbUp[GB_SHUTTER0] >= 1)
            continue;
        /* (The orbit's last is under the flap.) */
        if (i == plan->left - 1 && sGbUp[GB_FLAP] >= 1)
            continue;
        /* (The orbit's are yellow up to the Voltorb, and blue below, as the switches.) */
        unsigned of = !GbBlueTable() && kGroups[g].first == GBRED_LAMP_ORBIT && lamp[2] > 170 ? 1 : g;
        float rgb[3], t = sGbLamp[i];
        for (unsigned k = 0; k < 3; k++)
            rgb[k] = Mix(kGroups[of].off[k], kGroups[of].on[k], t);
        if (lamp[0] == 0)
        {
            LENS(LensDot, LENSDOT, lamp, 0, rgb);
            float ink[3] = {Mix(92, 60, t), Mix(92, 34, t), Mix(130, 60, t)};
            switch ((int)i - (int)plan->cave)
            {
            case 0: LENS(LetterC, LETTERC, lamp, 0, ink); break;
            case 1: LENS(LetterA, LETTERA, lamp, 0, ink); break;
            case 2: LENS(LetterV, LETTERV, lamp, 0, ink); break;
            case 3: LENS(LetterE, LETTERE, lamp, 0, ink); break;
            }
        }
        else if (lamp[0] == 1)
            LENS(LensBar, LENSBAR, lamp, 0, rgb);
        else if (lamp[0] == 2)
            LENS(LensArrow, LENSARROW, lamp, 0, rgb);
        else if (lamp[0] == 3)
        {
            /* A Poké Ball; while one is being caught or evolves, in that mode's colour. */
            static const float kOn[3][3] = {{255, 72, 64}, {255, 164, 48}, {80, 176, 255}}, kKnob[3] = {250, 250, 255};
            const float *on = kOn[state->gbRed.balls[i - plan->caught] / 2 % 3];
            float base[3];
            for (unsigned k = 0; k < 3; k++)
                rgb[k] = Mix(kGroups[g].off[k], on[k], t), base[k] = Mix(150, 255, t);
            LENS(LensBallTop, LENSBALLTOP, lamp, 0, rgb);
            LENS(LensBallBase, LENSBALLBASE, lamp, 0, base);
            LENS(LensBallKnob, LENSBALLKNOB, lamp, 0, kKnob);
            if (t > 0)
                GbHalo(lamp[1], lamp[2], 1.8f, 15, on, .5f * t);
            continue;
        }
        else if (lamp[0] == 4)
            LENS(LensSaver, LENSSAVER, lamp, .5f, rgb);
        else if (lamp[0] == 5)
            LENS(LensAgain, LENSAGAIN, lamp, .5f, rgb);
        else if (lamp[0] == 6)
            BLUE(LensCorner, LENSCORNER, lamp, 0, 1, rgb);
        else if (lamp[0] == 7)
            BLUE(LensWedge, LENSWEDGE, lamp, 0, 1, rgb);
        else if (lamp[0] == 8)
        {
            /* It is on its own rim, and both turn. */
            const float at[4] = {0, lamp[1], lamp[2], sGbField};
            static const float kRim[3] = {150, 190, 255};
            BLUE(FieldRim, FIELDRIM, at, 0, 1, kRim);
            BLUE(LensField, LENSFIELD, at, 0, 1, rgb);
            continue;
        }
        else
            BLUE(LensBolt, LENSBOLT, lamp, 0, 1, rgb);
        if (t > 0 && (lamp[0] == 4 || lamp[0] == 5))
            for (int k = -1; k <= 1; k++)
                GbHalo(lamp[1] + 14 * k, lamp[2], 1.8f, 17, kGroups[g].on, .17f * t);
        else if (t > 0)
        {
            /* (Blue's arrows are close together, on a white floor: a smaller one.) */
            bool arrow = lamp[0] == 6 || lamp[0] == 7;
            GbHalo(lamp[1], lamp[2], 1.4f, arrow ? 10 : 15, kGroups[g].on, (arrow ? .2f : .5f) * t);
        }
    }
    /* The bonus multiplier. */
    for (unsigned i = 0; i < 2; i++)
    {
        const float at[4] = {0, plan->digits[i][0], plan->digits[i][1], plan->digits[i][2]}, z = GBRED_GUIDE_Z + .45f;
        static const float kDigit[3] = {150, 238, 255};
        switch (state->gbRed.digits[i])
        {
#define DIGIT(n) case n: LENS(Digit##n, DIGIT##n, at, z, kDigit); break;
            DIGIT(0) DIGIT(1) DIGIT(2) DIGIT(3) DIGIT(4) DIGIT(5) DIGIT(6) DIGIT(7) DIGIT(8) DIGIT(9)
#undef DIGIT
        }
        GbHalo(at[1], at[2], z + .8f, 9, kDigit, .22f);
    }
    /* Blue's figures at the sides: the one that is lit comes up over the rest. */
    for (unsigned side = 0; side < 2 && GbBlueTable(); side++)
        for (unsigned i = 0; i < 3; i++)
        {
            static const float kOff[2][3] = {{104, 190, 255}, {0, 72, 216}}, kLit[3] = {255, 250, 224};
            const float (*places)[2] = side ? kGbBlueCountRight : kGbBlueCountLeft;
            const float at[4] = {0, places[i][0], places[i][1], 0}, f = sGbFigure[side][i], size = 1 + (side ? .4f : .55f) * f, z = GBRED_DECK + .1f + 5 * f;
            float rgb[3];
            for (unsigned k = 0; k < 3; k++)
                rgb[k] = Mix(kOff[side][k], kLit[k], fminf(1, 2.4f * f));
            /* (Lit it is outlined, as the old table's: four dark ones round it.) */
            for (int k = f > .3f ? 4 : 0; k >= 0; k--)
            {
                static const float kInk[3] = {8, 22, 84}, kRound[5][2] = {{0, 0}, {-1, -1}, {1, -1}, {-1, 1}, {1, 1}};
                const float by[4] = {0, at[1] + kRound[k][0], at[2] + kRound[k][1], 0}, *ink = k ? kInk : rgb;
                float high = z - (k ? .5f : 0);
                switch (i)
                {
                case 0: GbLens(kGbRedModelDigit1, kGbRedModelDigit1Colours, GBRED_MODEL_DIGIT1, by, high, size, ink); break;
                case 1: GbLens(kGbRedModelDigit2, kGbRedModelDigit2Colours, GBRED_MODEL_DIGIT2, by, high, size, ink); break;
                case 2: GbLens(kGbRedModelDigit3, kGbRedModelDigit3Colours, GBRED_MODEL_DIGIT3, by, high, size, ink); break;
                }
            }
            if (f > .05f)
                GbHalo(at[1], at[2], GBRED_DECK + .4f, 13, kLit, .4f * f);
        }
    if (GbBlueTable())
    {
        static const float at[4] = {0}, kPlain[3] = {255, 255, 255};
        if (state->gbRed.balloon == 0)
            BLUE(BalloonDots, BALLOONDOTS, at, 0, 1, kPlain);
        else if (state->gbRed.balloon == 1)
            BLUE(BalloonAsk, BALLOONASK, at, 0, 1, kPlain);
        else
            BLUE(BalloonBang, BALLOONBANG, at, 0, 1, kPlain);
        /* Poliwag's button, lit while it counts. */
        if (state->gbRed.struck >> 4 & 1)
            GbHalo(GBBLUE_BUTTON_X, GBBLUE_BUTTON_Y, 11, 17, (float[3]){255, 70, 50}, .7f);
    }
#undef BLUE
#undef LENS
    /* Pikachu's charge: a lamp for each step, from the top round to the right. */
    for (unsigned i = 0; i < 15; i++)
    {
        bool lit = i < state->gbRed.charge, full = state->gbRed.charge >= 15;
        float a0 = (i + .1f) * 2 * (float)M_PI / 15 - (float)M_PI / 2, a1 = (i + .9f) * 2 * (float)M_PI / 15 - (float)M_PI / 2;
        float r0 = GBRED_DIAL_R - 4.4f, r1 = GBRED_DIAL_R - 1.9f, z = GBRED_DIAL_Z + .5f;
        unsigned at[4];
        if (full)
            Colour(255, 236, 90);
        else if (lit)
            Colour(255, 214, 40);
        else
            Colour(66, 74, 128);
        const float corner[4][2] = {{r0, a0}, {r1, a0}, {r1, a1}, {r0, a1}};
        for (unsigned k = 0; k < 4; k++)
            at[k] = Vert(&sGbLights, plan->dialX + corner[k][0] * cosf(corner[k][1]), plan->dialY + corner[k][0] * sinf(corner[k][1]), z,
                         0, 0, 0, 0, 1);
        Tri(&sGbLights, at[0], at[1], at[2]);
        Tri(&sGbLights, at[0], at[2], at[3]);
    }
    if (state->gbRed.charge)
        GbHalo(plan->dialX, plan->dialY, GBRED_DIAL_Z + 1.2f, GBRED_DIAL_R + 7, (float[3]){255, 206, 60}, .4f * state->gbRed.charge / 15);
    for (unsigned i = 0; i < state->bossCount; i++)
    {
        const NxTableBoss *b = &state->bosses[i];
        unsigned which = b->boss == NX_BOSS_VOLTORB || b->boss == NX_BOSS_SHELLDER ? b->slot : b->boss == NX_BOSS_STARYU ? 3 : 4;
        if (which < 4 && sGbStruck[which] > 0)
            GbHalo(b->x, b->y, b->z + .6f, 30, which < 3 ? (float[3]){255, 208, 96} : (float[3]){255, 150, 80}, .8f * sGbStruck[which]);
    }
    Colour(255, 255, 255);
    Upload(&sGbLights, true);
    Upload(&sGbGlow, true);
}

static void DrawGbRed(const NxTableState *state)
{
    if (!GbTable() || !sTableModel)
        return;
    Mat4 model = Translation(state->shakeX, state->shakeY, 0);

    Textured(sWhite);
    for (unsigned i = 0; i < GB_PARTS; i++)
    {
        if (!GbShown(i))
            continue;
        Mat4 m = GbPart(state, i);
        Model(&m);
        BoardOutline(&sGbParts[i], .4f);
        sU.specular = i == GB_GOO_MIDDLE || i == GB_GOO_LARGE ? .5f : 0;
        DrawMesh(&sGbParts[i]);
        sU.specular = 0;
    }
    Model(&model);
    BuildGbLights(state);
    SetLight(false);
    Material(1.15f, 1.15f, 1.15f, 1);
    DrawMesh(&sGbLights);
    if (gNxSettings.lights && sGbGlow.indexCount)
    {
        Material(1, 1, 1, 1);
        sState.blend = NXG_BLEND_ADD;
        sState.depth = NXG_DEPTH_TEST_ONLY;
        DrawMesh(&sGbGlow);
        sState.blend = NXG_BLEND_ALPHA;
        sState.depth = NXG_DEPTH_LEQUAL;
    }
    SetLight(true);
    Material(1, 1, 1, 1);
}
#else
static void FreeGbRed(void) {}
static bool BuildGbRed(void) { return true; }
static void UpdateGbRed(const NxTableState *state) { (void)state; }
static void DrawGbDepth(const NxTableState *state, const Mat4 *viewProjection, bool shadow) { (void)state, (void)viewProjection, (void)shadow; }
static void DrawGbRed(const NxTableState *state) { (void)state; }
#endif
