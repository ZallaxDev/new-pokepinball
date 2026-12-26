/* The Game Boy tables' bonus boards in 3D (included by nx_table.c after
 * nx_red_draw.h): what moves on them. The boards are their models
 * (3ds_port/tools/board/blender/gb_bonus.py), their Pokémon the bosses'. */

#ifdef HAVE_GB_BONUS
static Mesh sBonusGate, sBonusThing; /* the way in's; the burrow, a grave, an orb, a coin or a pearl */
static Mesh sBonusBits[2], sBonusCross, sBonusDigits[10]; /* the star; or a drop and a ring of water */
static Mesh sBonusGlow;
static float sBonusShut, sBonusGraves, sBonusBurrow; /* how far up they are, 0 .. 1 */
static float sBonusMeter;                            /* how many of the 20 are lit */
static bool sBonusNew;

static void FreeGbBonus(void)
{
    MeshFree(&sBonusGate);
    MeshFree(&sBonusThing);
    MeshFree(&sBonusBits[0]);
    MeshFree(&sBonusBits[1]);
    MeshFree(&sBonusCross);
    for (unsigned i = 0; i < 10; i++)
        MeshFree(&sBonusDigits[i]);
    MeshFree(&sBonusGlow);
}

static bool BonusCounts(void)
{
    return sTable == NX_TABLE_GB_MEOWTH || sTable == NX_TABLE_GB_SEEL;
}

static bool BuildGbBonus(void)
{
#define PART(mesh, Name, NAME, Part, PART_) BuildModelPart(mesh, k##Name##Model##Part, k##Name##Model##Part##Colours, NAME##_MODEL_##PART_)
#define BOARD(Name, NAME, Thing, THING) (PART(&sBonusGate, Name, NAME, Gate, GATE) && PART(&sBonusThing, Name, NAME, Thing, THING))
#define DIGIT(n) && PART(&sBonusDigits[n], GbRed, GBRED, Digit##n, DIGIT##n)
    bool made = sTable == NX_TABLE_GB_DIGLETT ? BOARD(GbDiglett, GBDIGLETT, Burrow, BURROW)
              : sTable == NX_TABLE_GB_GENGAR  ? BOARD(GbGengar, GBGENGAR, Grave, GRAVE)
              : sTable == NX_TABLE_GB_MEOWTH  ? BOARD(GbMeowth, GBMEOWTH, Coin, COIN) && PART(&sBonusBits[0], GbMeowth, GBMEOWTH, Star, STAR)
              : sTable == NX_TABLE_GB_SEEL    ? BOARD(GbSeel, GBSEEL, Pearl, PEARL) && PART(&sBonusBits[0], GbSeel, GBSEEL, Drop, DROP)
                                                    && PART(&sBonusBits[1], GbSeel, GBSEEL, Ripple, RIPPLE)
                                              : BOARD(GbMewtwo, GBMEWTWO, Orb, ORB);
    if (BonusCounts())
        made = made && PART(&sBonusCross, GbSeel, GBSEEL, Cross, CROSS)
            DIGIT(0) DIGIT(1) DIGIT(2) DIGIT(3) DIGIT(4) DIGIT(5) DIGIT(6) DIGIT(7) DIGIT(8) DIGIT(9);
#undef DIGIT
#undef BOARD
#undef PART
    if (!made || !MeshAlloc(&sBonusGlow, 26 * 25, 26 * 72))
        return false;
    Mesh *made_[] = {&sBonusGate, &sBonusThing, &sBonusBits[0], &sBonusBits[1], &sBonusCross};
    for (unsigned i = 0; i < sizeof(made_) / sizeof(made_[0]) + 10; i++)
    {
        Mesh *mesh = i < 10 ? &sBonusDigits[i] : made_[i - 10];
        if (mesh->vertexCount)
            Upload(mesh, false);
    }
    sBonusNew = true;
    return true;
}

/* Once a frame. */
static void UpdateGbBonus(const NxTableState *state)
{
    const NxGbBonus *bonus = &state->gbBonus;

    if (!GbBonusTable() || !sTableModel)
        return;
    sBonusShut = sBonusNew ? bonus->closed : fminf(1, fmaxf(0, sBonusShut + (bonus->closed ? 1 : -1) / 7.f));
    sBonusGraves = sBonusNew ? bonus->gravestones : fminf(1, fmaxf(0, sBonusGraves + (bonus->gravestones ? 1 : -1) / 50.f));
    sBonusBurrow = sBonusNew ? bonus->burrow : fminf(1, fmaxf(0, sBonusBurrow + (bonus->burrow ? 1 : -1) / 14.f));
    float more = bonus->meter - sBonusMeter;
    sBonusMeter = sBonusNew ? bonus->meter : sBonusMeter + (more > .2f ? .2f : more < -.2f ? -.2f : more);
    sBonusNew = false;
}

/* One of the parts there are now, and how it is drawn. */
typedef struct
{
    const Mesh *mesh; /* NULL: not there */
    Mat4 at;
    bool plain;       /* of its own light */
    bool flat;        /* on the floor: with no line round it and no shadow */
    bool sign;        /* written over all: with no line and no shadow */
    float tint[3];    /* 0 its own colours */
} GbBonusPart;

static float BonusFade(float t, float in, float out)
{
    return GbEase(fminf(1, fmaxf(0, fminf(t / in, (1 - t) / out))));
}

/* A place, stood up towards the player by lean, turned on itself and sized. */
static Mat4 BonusPlace(float x, float y, float z, float lean, float turn, float size)
{
    Mat4 m = Translation(x, y, z), part;

    if (lean)
        part = TurnAbout(0, -lean), m = Multiply(&m, &part);
    if (turn)
        part = TurnAbout(2, turn), m = Multiply(&m, &part);
    part = Scaling(size, size, size);
    return Multiply(&m, &part);
}

#define COIN_PARTS 5

/* A pair of coins: one, the other leaning on it, the star it leaves, and two
 * that twinkle on it while it is down. */
static void CoinPart(const NxTableState *state, unsigned i, GbBonusPart *part)
{
    const NxGbBonus *bonus = &state->gbBonus;
    unsigned of = i % COIN_PARTS;
    typeof(bonus->coins[0]) *coin = &bonus->coins[i / COIN_PARTS];

    if (coin->count == 0)
        return;
    if (of < 2 && of < coin->count && coin->burst == 0)
    {
        Mat4 more;
        part->mesh = &sBonusThing;
        part->at = BonusPlace(coin->x, coin->y, coin->z + 1.4f, coin->tumble, coin->turn + .45f, 1.12f);
        if (of == 1)
        {
            more = BonusPlace(-4.2f, -2.8f, 1.9f, .1f, .5f, 1);
            part->at = Multiply(&part->at, &more);
            more = TurnAbout(1, -.3f);
            part->at = Multiply(&part->at, &more);
        }
    }
    else if (of == 2 && coin->burst > 0 && coin->burst < 1)
    {
        part->mesh = &sBonusBits[0], part->plain = true;
        part->at = BonusPlace(coin->x, coin->y, 9, .75f, .5f * coin->burst, 1.5f * BonusFade(coin->burst, .35f, .5f) + .05f);
    }
    else if (of > 2 && coin->down && coin->burst == 0)
    {
        float t = fmodf(state->bossTick / 46.f + .5f * (of - 3) + .23f * (i / COIN_PARTS), 1), side = of == 3 ? 1 : -1;
        if (t > .5f)
            return;
        part->mesh = &sBonusBits[0], part->plain = true;
        part->at = BonusPlace(coin->x + 7.5f * side, coin->y - 6 * side, 6, .75f, 0, .42f * sinf(t * 2 * (float)M_PI) + .02f);
    }
}

#define WATER_RINGS 3
#define WATER_PARTS (WATER_RINGS + 7)

/* The rings round a head, going out, and the drops of one that goes under. */
static void WaterPart(const NxTableState *state, unsigned i, GbBonusPart *part)
{
    const NxGbBonus *bonus = &state->gbBonus;
    unsigned of = i % WATER_PARTS;
    typeof(bonus->waters[0]) *water = &bonus->waters[i / WATER_PARTS];

    if (of < WATER_RINGS)
    {
        float t = fmodf(state->bossTick / 84.f + of / (float)WATER_RINGS, 1), level = fmaxf(water->level, water->splash > 0 ? 1 - water->splash : 0);
        float shown = level * BonusFade(t, .15f, .7f), r = 13 + 15 * t;
        if (shown < .03f)
            return;
        part->mesh = &sBonusBits[1], part->plain = part->flat = true;
        /* From the water's own colour to a darker one. */
        part->tint[0] = Mix(.80f, .36f, shown), part->tint[1] = Mix(.93f, .64f, shown), part->tint[2] = Mix(.97f, .86f, shown);
        part->at = Translation(water->x, water->y, .32f + .05f * of);
        Mat4 more = Scaling(r, r * .78f, 1), turn = TurnAbout(2, of * 2.1f);
        part->at = Multiply(&part->at, &more), part->at = Multiply(&part->at, &turn);
    }
    else if (water->splash > 0 && water->splash < 1)
    {
        float a = (of - WATER_RINGS) * 2 * (float)M_PI / 7 + i, t = water->splash, r = 5 + (13 + 5 * (of & 1)) * t;
        part->mesh = &sBonusBits[0];
        part->at = BonusPlace(water->x + r * cosf(a), water->y + .8f * r * sinf(a), (62 + 22 * (of % 3)) * t * (1 - t), 0, 0, 1.9f - 1.1f * t);
    }
}

/* What the last blow counted for: the sign and its digits, each in nine layers. */
static bool TimesPart(const NxTableState *state, unsigned i, GbBonusPart *part)
{
    const NxGbBonus *bonus = &state->gbBonus;
    char text[8];
    static const float kRound[9][2] = {{-1, -1}, {0, -1.3f}, {1, -1}, {-1.3f, 0}, {1.3f, 0}, {-1, 1}, {0, 1.3f}, {1, 1}, {0, 0}};
    unsigned count, layer = i % 9;

    i /= 9;
    if (!BonusCounts() || bonus->times == 0)
        return false;
    count = snprintf(text, sizeof(text), "x%u", bonus->times);
    if (i >= count)
        return false;
    float size = 2.1f * BonusFade(bonus->timesAge, .12f, .12f) + .02f, x = (i - (count - 1) / 2.f) * 5 * size;
    /* (The whole of it stays on the board.) */
    float middle = fminf(fmaxf(bonus->timesX, 26 + 5.2f * count), 213 - 5.2f * count);
    part->mesh = i == 0 ? &sBonusCross : &sBonusDigits[text[i] - '0'];
    part->plain = part->sign = true;
    part->at = BonusPlace(middle + x, bonus->timesY, 27 + 9 * bonus->timesAge, .72f, 0, size);
    /* Eight dark ones behind it are its line. */
    Mat4 move = Translation(.62f * kRound[layer][0], .62f * kRound[layer][1], layer < 8 ? -.7f : 0);
    part->at = Multiply(&part->at, &move);
    if (layer < 8)
        part->tint[0] = .10f, part->tint[1] = .08f, part->tint[2] = .20f;
    return true;
}

/* The parts, one by one: false past the last. */
static bool BonusPart(const NxTableState *state, unsigned i, GbBonusPart *part)
{
    Mat4 shake = Translation(state->shakeX, state->shakeY, 0);

    *part = (GbBonusPart){0};
    if (i == 0)
    {
        if (sBonusShut > 0)
            part->mesh = &sBonusGate, part->at = Translation(0, 0, -19 * (1 - GbEase(sBonusShut)));
    }
    else if (sTable == NX_TABLE_GB_DIGLETT && i == 1)
    {
        if (sBonusBurrow > 0)
        {
            Mat4 scale = Scaling(GbEase(sBonusBurrow), GbEase(sBonusBurrow), 1);
            part->mesh = &sBonusThing;
            part->at = Translation(kGbDiglettBurrow[0], kGbDiglettBurrow[1], 0);
            part->at = Multiply(&part->at, &scale);
        }
    }
    else if (sTable == NX_TABLE_GB_GENGAR && i <= 4)
    {
        /* They sink into the ground, shaking, as Gengar comes. */
        if (sBonusGraves > 0)
        {
            float down = 1 - GbEase(sBonusGraves);
            part->mesh = &sBonusThing;
            part->at = Translation(kGbGengarGraves[i - 1][0] + (down > 0 ? .7f * sinf(sBonusGraves * 90 + i) : 0), kGbGengarGraves[i - 1][1], -31 * down);
        }
    }
    else if (sTable == NX_TABLE_GB_MEWTWO && i <= 6)
    {
        float x = state->gbBonus.orbs[i - 1].x, y = state->gbBonus.orbs[i - 1].y, size = state->gbBonus.orbs[i - 1].size;
        float burst = state->gbBonus.orbs[i - 1].burst;
        if (size > 0 && burst < .6f)
        {
            Mat4 scale = Scaling(size * (1 + .5f * burst), size * (1 + .5f * burst), size * (1 - .9f * burst));
            part->mesh = &sBonusThing, part->plain = true;
            /* (Round the back they go over the wall.) */
            float over = fminf(1, fmaxf(0, (80 - y) / 16));
            part->at = Translation(x, y, 13 + 1.2f * sinf(state->bossTick * .08f + i) + 15 * GbEase(over));
            part->at = Multiply(&part->at, &scale);
        }
    }
    else if (BonusCounts() && i <= 20)
    {
        /* What is made towards clearing it: a coin or a pearl in each place. */
        const float *at = sTable == NX_TABLE_GB_MEOWTH ? kGbMeowthMeter[i - 1] : kGbSeelMeter[i - 1];
        float up = fminf(1, fmaxf(0, sBonusMeter - (i - 1)));
        if (up > 0)
        {
            part->mesh = &sBonusThing;
            part->at = sTable == NX_TABLE_GB_MEOWTH ? BonusPlace(at[0], at[1], 14.4f + 9 * up * (1 - up), .35f, 0, .66f * GbEase(up))
                                                    : BonusPlace(at[0], at[1], 14.6f + 9 * up * (1 - up), 0, 0, GbEase(up));
        }
    }
    else if (sTable == NX_TABLE_GB_MEOWTH && i <= 20 + 6 * COIN_PARTS)
        CoinPart(state, i - 21, part);
    else if (sTable == NX_TABLE_GB_SEEL && i <= 20 + 3 * WATER_PARTS)
        WaterPart(state, i - 21, part);
    else if (!TimesPart(state, i - 21 - (sTable == NX_TABLE_GB_MEOWTH ? 6 * COIN_PARTS : 3 * WATER_PARTS), part))
        return false;
    if (part->mesh != NULL)
        part->at = Multiply(&shake, &part->at);
    return true;
}

static void DrawGbBonusDepth(const NxTableState *state, const Mat4 *viewProjection, bool shadow)
{
    GbBonusPart part;

    if (!GbBonusTable() || !sTableModel)
        return;
    for (unsigned i = 0; BonusPart(state, i, &part); i++)
    {
        if (part.mesh == NULL || part.flat || part.sign)
            continue;
        Mat4 mvp = Multiply(viewProjection, &part.at);
        memcpy(sDepthU.mvp, mvp.m, sizeof(sDepthU.mvp));
        if (shadow)
            memcpy(sDepthU.model, part.at.m, sizeof(sDepthU.model));
        DrawMesh(part.mesh);
    }
}

static void DrawGbBonus(const NxTableState *state)
{
    GbBonusPart part;
    Mat4 m;

    if (!GbBonusTable() || !sTableModel)
        return;
    Textured(sWhite);
    for (unsigned i = 0; BonusPart(state, i, &part); i++)
    {
        if (part.mesh == NULL)
            continue;
        Model(&part.at);
        if (!part.flat && !part.sign)
            BoardOutline(part.mesh, .4f);
        SetLight(!part.plain);
        if (part.tint[0] > 0)
            Material(part.tint[0], part.tint[1], part.tint[2], 1);
        DrawMesh(part.mesh);
        if (part.tint[0] > 0)
            Material(1, 1, 1, 1);
        SetLight(true);
    }
    if (gNxSettings.lights)
    {
        sBonusGlow.vertexCount = sBonusGlow.indexCount = 0;
        for (unsigned i = 0; sTable == NX_TABLE_GB_MEWTWO && i < 6; i++)
        {
            float size = state->gbBonus.orbs[i].size, burst = state->gbBonus.orbs[i].burst;
            if (size > 0)
                GlowDisc(&sBonusGlow, state->gbBonus.orbs[i].x, state->gbBonus.orbs[i].y, 1.6f, (19 + 26 * burst) * size, (float[3]){70, 190, 255}, .55f * (1 - burst));
        }
        for (unsigned i = 0; BonusCounts() && i < 20; i++)
        {
            const float *at = sTable == NX_TABLE_GB_MEOWTH ? kGbMeowthMeter[i] : kGbSeelMeter[i];
            float up = fminf(1, fmaxf(0, sBonusMeter - i));
            if (up > 0)
                GlowDisc(&sBonusGlow, at[0], at[1], 13.4f, 8.5f + 22 * up * (1 - up), (float[3]){255, 190, 60}, .5f * up);
        }
        for (unsigned i = 0; sTable == NX_TABLE_GB_MEOWTH && i < 6; i++)
        {
            typeof(state->gbBonus.coins[0]) *coin = &state->gbBonus.coins[i];
            if (coin->count && coin->burst > 0)
                GlowDisc(&sBonusGlow, coin->x, coin->y, 1.6f, 12 + 22 * coin->burst, (float[3]){255, 206, 70}, .7f * (1 - coin->burst));
        }
        if (sBonusGlow.indexCount)
        {
            Colour(255, 255, 255);
            Upload(&sBonusGlow, true);
            m = Translation(state->shakeX, state->shakeY, 0);
            Model(&m);
            SetLight(false);
            sState.blend = NXG_BLEND_ADD;
            sState.depth = NXG_DEPTH_TEST_ONLY;
            DrawMesh(&sBonusGlow);
            sState.blend = NXG_BLEND_ALPHA;
            sState.depth = NXG_DEPTH_LEQUAL;
            SetLight(true);
        }
    }
    m = Translation(state->shakeX, state->shakeY, 0);
    Model(&m);
}
#else
static void FreeGbBonus(void) {}
static bool BuildGbBonus(void) { return true; }
static void UpdateGbBonus(const NxTableState *state) { (void)state; }
static void DrawGbBonusDepth(const NxTableState *state, const Mat4 *viewProjection, bool shadow) { (void)state, (void)viewProjection, (void)shadow; }
static void DrawGbBonus(const NxTableState *state) { (void)state; }
#endif
