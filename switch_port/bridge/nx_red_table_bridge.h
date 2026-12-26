/* The Red and Blue tables of the Game Boy's game: what the engine has of them,
 * turned into the renderer's state. The engine plays them on the Ruby board (gb_table.h), so
 * that what is Ruby's is filled as always, and only what differs is changed
 * here. Included by nx_board_bridge.c. */
#include "nx_red_table.h"

#include "gb_table.h"

/* From the old table's picture to the board's units (nx_gb_walls.h). */
#define RED_X(x) ((x) * 1.4f + 7.75f)
#define RED_Y(y) ((y) * 1.4f + 35.3f)
#define GB_DECK 12.0f /* the cabinet's top */

/* A test without the engine's table: Ruby's game shown on this one, with the
 * states named in PINBALL_GB_RED: "roof=0 lane=0 flap=1 ditto=2 charge=9
 * upgrade=5 arrows=73 cave=3 struck=1 mouth=2 count=12 digits=23 caught=135
 * saver=1 again=1" (what is not named, as a ball begins), and ball=X,Y (the old
 * table's picture) to put it there; "blue=1" for the Blue table, with "field=3
 * left=1 right=2 slowpoke=2 cloyster=3 psyduck=2" of its own. */
static u8 sGbPicture; // nx_rom_record.c's: GB_TABLE_...

void NxBoard_ShowGb(u8 table)
{
    sGbPicture = table;
}

static const char *RedTest(void)
{
    if (sGbPicture)
        return sGbPicture == GB_TABLE_BLUE ? "blue=1" : "";
#if defined(__SWITCH__) || defined(__ANDROID__)
    return NULL;
#else
    static const char *test;
    static bool asked;

    if (!asked)
        test = getenv("PINBALL_GB_RED"), asked = true;
    return test;
#endif
}

static bool RedAsks(const char *name, int *value)
{
    const char *test = RedTest(), *at = test;
    size_t length = strlen(name);

    while (at != NULL && (at = strstr(at, name)) != NULL)
    {
        if ((at == test || at[-1] == ' ') && at[length] == '=')
        {
            *value = atoi(at + length + 1);
            return true;
        }
        at += length;
    }
    return false;
}

/* Which of the two this game is on (the bonus boards from it too): the
 * renderer's number for it, 0 for neither. */
static int GbGame(void)
{
    int blue = 0;

    if (gGbTable)
        return gGbTable == GB_TABLE_BLUE ? NX_TABLE_GB_BLUE : NX_TABLE_GB_RED;
    if (RedTest() == NULL)
        return 0;
    RedAsks("blue", &blue);
    return blue ? NX_TABLE_GB_BLUE : NX_TABLE_GB_RED;
}

static bool OnGbTable(void)
{
    return gMain.selectedField == FIELD_RUBY && GbGame();
}

/* A Pokémon that stays where it is; its place in the table's picture. */
static NxTableBoss *RedPokemon(NxTableState *out, unsigned boss, unsigned slot, float x, float y, float z, unsigned frame, unsigned ticks)
{
    static NxTableBoss none;
    NxTableBoss *b = out->bossCount < NX_TABLE_MAX_BOSSES ? &out->bosses[out->bossCount++] : &none;

    *b = (NxTableBoss){.boss = boss, .slot = slot, .frame = frame, .ticks = ticks, .x = RED_X(x), .y = RED_Y(y), .z = z,
                       .tint = {1, 1, 1}, .fade = 1, .size = 1, .flat = 1, .ground = z};
    return b;
}

/* Ruby's own actors that are not on this table, or are one of its Pokémon. */
static bool RedHides(const NxTableActor *actor)
{
    if (actor->support == NX_SUPPORT_POND || actor->support == NX_SUPPORT_EGG || actor->support == NX_SUPPORT_CAVE
        || actor->kind == NX_ACTOR_DOOR || actor->kind == NX_ACTOR_SHOP_SIGN)
        return true;
    switch (actor->rubyMon)
    {
    case NX_MON_GULPIN:
    case NX_MON_SHARPEDO:
    case NX_MON_CHIKORITA:
    case NX_MON_MAKUHITA:
    case NX_MON_NUZLEAF:
    case NX_MON_CYNDAQUIL:
    case NX_MON_PRIZE:
    case NX_MON_ZIGZAGOON:
    case NX_MON_SPOINK: /* the lane has a plunger */
        return true;
    default:
        return false;
    }
}

/* From Ruby's to this table's: both savers are Pikachu (the renderer stands
 * them in their niches), their bolt, and the spinner's place. */
static void RedMoves(NxTableActor *actor, bool blue)
{
    if (actor->rubyMon == NX_MON_PICHU)
        actor->rubyMon = NX_MON_PIKACHU;
    if (actor->kind == NX_FX_KICK)
        actor->x += actor->x < 120 ? -4 : 3;
    if (actor->rubyMon == NX_MON_SPINNER)
        actor->x -= blue ? 4.8f : 5.5f; /* (Blue's on its axle: gb_blue.py) */
}

static void HideRubyActors(NxTableState *out)
{
    unsigned kept = 0, gravity = 0;

    sSpoinkActor = -1;
    for (unsigned i = 0; i < out->actorCount; i++)
    {
        if (RedHides(&out->actors[i]))
            continue;
        RedMoves(&out->actors[i], out->table == NX_TABLE_GB_BLUE);
        if (i + 1 == out->gravityActor)
            gravity = kept + 1;
        out->actors[kept++] = out->actors[i];
    }
    out->actorCount = kept;
    out->gravityActor = gravity;
}

/* Bellsprout and Cloyster do what Sharpedo does: that one's keys (gSharpedoAnimFrameData)
 * as its rest, sway, open and full. */
static unsigned BellsproutPose(const struct PinballGame *game, unsigned *ticks)
{
    unsigned key = game->catchHoleAnimFrame;

    *ticks = 6;
    if (key == 0 || key > 18)
    {
        *ticks = 22;
        return gMain.systemFrameCount % 55 / 28;
    }
    return key == 6 || key == 7 || key >= 16 ? 2 : 3;
}

/* What takes the ball in its mouth: Bellsprout, Cloyster, Slowpoke. The engine
 * stops the ball at its feet, hides it, and has it again where it throws it.
 * Here the ball goes up into the mouth, shrinking, it is swallowed, and it
 * comes out of the mouth to where it is by then. mouth: its place; wait: frames
 * the ball stays where it was first, while the figure turns to it. Leaves the
 * figure's own pose as it is but while that goes on. */
static float GbMix(float a, float b, float t)
{
    return a + (b - a) * t;
}

enum { MOUTH_IN = 11, MOUTH_SHUT = 15, MOUTH_OUT = 9, MOUTH_AFTER = 16 };
enum { POSE_OPEN = 2, POSE_FULL, POSE_GULP, POSE_DOWN, POSE_PUFF, POSE_SPIT };

static void GbMouth(NxTableState *out, const struct PinballGame *game, bool caught, bool about, unsigned wait, const float mouth[3], unsigned *pose, unsigned *ticks)
{
    /* thrown: out again, though the engine still holds it. */
    static struct { u32 frame, tick; float x, y; u8 out; bool caught, hidden, thrown; } m;
    const float small = .4f;
    u32 now = gMain.systemFrameCount;
    bool on = now != m.frame, back = now - m.frame > 30, hidden = out->ball.hidden;

    m.frame = now;
    if (back)
        m.out = 0, m.tick = caught ? 1000 : 0, m.caught = caught, m.hidden = hidden, m.thrown = caught && !hidden;
    if (caught && !m.caught)
        m.tick = 0, m.thrown = false, m.out = 0, m.hidden = false; /* from where it was (m.x, m.y) */
    else if (on && m.tick < 1000)
        m.tick++;
    if (m.out != 0 && on)
        m.out = m.out > MOUTH_AFTER ? 0 : m.out + 1;
    if (m.out == 0 && m.hidden && !hidden && (caught || m.caught))
        m.out = 1, m.thrown = true;
    m.caught = caught, m.hidden = hidden;
    if (!caught && !hidden && m.out == 0)
        m.x = out->ball.x, m.y = out->ball.y;

    if (m.out != 0)
    {
        float t = m.out < MOUTH_OUT ? m.out / (float)MOUTH_OUT : 1;
        *pose = POSE_SPIT, *ticks = 2;
        if (hidden)
            return;
        out->ball.hidden = m.out <= 2; /* (until the mouth is open) */
        out->ball.x = GbMix(mouth[0], out->ball.x, t), out->ball.y = GbMix(mouth[1], out->ball.y, t);
        out->ball.lift += mouth[2] * (1 - t * t);
        out->ball.scale *= GbMix(small, 1, t < .67f ? 1.5f * t : 1);
    }
    else if (caught && m.thrown)
        ;
    else if (caught && m.tick < wait + MOUTH_SHUT)
    {
        float t = m.tick < wait ? 0 : m.tick < wait + MOUTH_IN ? (m.tick - wait) / (float)MOUTH_IN : 1, s = t * t * (3 - 2 * t);
        *pose = POSE_OPEN, *ticks = 3;
        out->ball.hidden = false;
        out->ball.x = GbMix(m.x, mouth[0], s), out->ball.y = GbMix(m.y, mouth[1], s) + 36 * t * (1 - t); /* (before the lip) */
        out->ball.lift = mouth[2] * s + 28 * t * (1 - t);
        out->ball.scale = GbMix(1, small, s) * (m.tick > wait + MOUTH_IN ? .75f : 1);
    }
    else if (caught)
    {
        unsigned held = m.tick - wait - MOUTH_SHUT;
        out->ball.hidden = true;
        *pose = about ? POSE_PUFF : held < 12 ? POSE_GULP : held < 26 ? POSE_DOWN : held < 34 ? POSE_GULP : held < 46 ? POSE_DOWN : POSE_FULL;
        *ticks = about ? 5 : 6;
    }
}

/* Whether the board was not here a moment ago: a saved game continued, or back
 * from a bonus board. What is told by a change has nothing to compare with. */
static bool RedBack(void)
{
    static u32 last;
    static bool seen;
    bool back = !seen || (u32)gMain.systemFrameCount - last > 30;

    last = gMain.systemFrameCount, seen = true;
    return back;
}

/* Whether one of the balls left was won (AGAIN on the old table). (The game
 * does not save it: one won before a saved game is not known.) */
static bool RedAgain(const struct PinballGame *game, bool back)
{
    static s8 before, won;
    static u32 hi, lo;
    bool other = game->scoreHi < hi || (game->scoreHi == hi && game->scoreLo < lo);

    hi = game->scoreHi, lo = game->scoreLo;
    if (other || (game->scoreHi == 0 && game->scoreLo == 0))
        won = 0;
    else if (back)
        ;
    else if (game->numLives == before + 1)
        won++;
    else if (game->numLives == before - 1 && won)
        won--;
    else if (game->numLives != before)
        won = 0;
    before = game->numLives;
    return won > 0;
}

/* Red's own Pokémon. */
static void RedTablePokemon(NxTableState *out, const struct PinballGame *game, const unsigned count[2])
{
    static const float kVoltorb[3][2] = {{66, 86}, {91, 76.7f}, {85, 104}};
    const NxGbRed *red = &out->gbRed;
    const bool staryu = red->struck >> 3 & 1;
    unsigned ticks, mouth;
    int asked;

    for (int i = 0; i < 3; i++)
    {
        /* Struck, its frame 0, which swells; else its shake, each at its time. */
        bool hit = red->struck >> i & 1;
        unsigned at = (out->bossTick + 37 * i) % 160, frame = hit || at >= 32 ? 0 : 1 + (at / 8 & 1);
        RedPokemon(out, NX_BOSS_VOLTORB, i, kVoltorb[i][0], kVoltorb[i][1], 5.4f, frame == 2 && i == 1 ? 3 : frame, hit ? 4 : 2)->size = .92f;
    }
    RedPokemon(out, NX_BOSS_STARYU, 0, 56.0f, 112.0f, 11.9f, staryu ? 2 : out->bossTick / 20 & 1, staryu ? 4 : 16);
    for (int side = 0; side < 2; side++)
    {
        /* The one lying out of the wall, which makes room for the ball that goes
         * by (it is drawn out to the old table's picture, farther than its
         * wall), and the three on the cabinet, out to their noses: as many up
         * as it has counted blows, from the last. */
        static const float kTrio[3][2] = {{10.6f, 179.3f}, {14.9f, 186.2f}, {7.6f, 191.4f}};
        bool hit = red->struck >> (4 + side) & 1;
        unsigned beat = (out->bossTick + 11 * side) / 24 & 1;
        float dx = out->ball.x - RED_X(side ? 160 - 24 : 24), dy = out->ball.y - RED_Y(184.3f);
        float near = out->ball.hidden ? 0 : (36 - __builtin_sqrtf(dx * dx + dy * dy)) / 14, room = near <= 0 ? 0 : near < 1 ? 4 * near : 4;
        RedPokemon(out, NX_BOSS_DIGLETT, side, side ? 160 - 27 + room : 27 - room, 184.5f, -2.1f, 3 * side + (hit ? 2 : beat), hit ? 3 : 18)->size = .96f;
        for (int i = 0; i < 3; i++)
        {
            bool up = i >= 3 - (int)count[side];
            beat = (out->bossTick + 9 * i + 5 * side) / 16 & 1;
            RedPokemon(out, NX_BOSS_DIGLETT, 2 + 3 * side + i, side ? 160 - kTrio[i][0] : kTrio[i][0], kTrio[i][1], up ? 15 : 12.4f,
                       6 + 9 * side + 3 * i + (up ? 1 + beat : 0), up ? 9 : 12)->size = up ? .84f : .77f;
        }
    }
    mouth = BellsproutPose(game, &ticks);
    {
        static const float kMouth[3] = {174.8f, 202.5f, 38};
        GbMouth(out, game, game->ballCatchState == TRAP_CATCH_HOLE, game->modeAnimTimer < 32, 0, kMouth, &mouth, &ticks);
    }
    if (RedAsks("mouth", &asked))
        mouth = asked & 7;
    RedPokemon(out, NX_BOSS_BELLSPROUT, 0, 111, 108.5f, 10.6f, mouth, ticks)->size = .86f;
    {
        static const float kDitto[3][3] = {{13.5f, 50, 8}, {17, 54, 8}, {5, 58, 12}};
        const float *p = kDitto[red->ditto];
        NxTableBoss *b = RedPokemon(out, NX_BOSS_DITTO, 0, p[0], p[1], p[2], red->ditto, 12);
        b->size = .84f;
        b->tint[0] = 1.12f, b->tint[1] = .80f, b->tint[2] = 1.06f; /* the model's is nearly grey */
    }
}

/* What Poliwag and Psyduck do after a blow, in the old table's ticks: the
 * button lights and the figure comes up over Poliwag; Psyduck is pushed in, and
 * then turns round to look. */
enum { POLIWAG_TICKS = 120, PSYDUCK_IN = 40, PSYDUCK_TICKS = 40 + 120 };

/* Blue's own Pokémon, their button, figures and balloon. */
/* Cloyster (0) and Slowpoke (1) turn on their place to face the ball that comes
 * to them, stay so until they have thrown it, and turn back. Leaves their yaw,
 * and where the mouth is with it. */
static float GbFaceBall(const NxTableState *out, unsigned who, bool caught, bool coming, const float mouth[3], float to[3])
{
    static const float kAbout[2][2] = {{RED_X(125), RED_Y(109)}, {RED_X(27), RED_Y(113)}};
    static struct { u32 frame; float yaw, aim; u8 rest; } f[2];
    const float half = 3.14159265f, *at = kAbout[who], dx = mouth[0] - at[0], dy = mouth[1] - at[1];
    u32 now = gMain.systemFrameCount;

    if (now - f[who].frame > 30)
        f[who].yaw = f[who].aim = 0, f[who].rest = 0;
    if (now != f[who].frame)
    {
        if (caught)
            f[who].rest = MOUTH_OUT + MOUTH_AFTER;
        else if (coming && f[who].rest == 0)
        {
            /* (A little before it: the head is high, seen over what is behind; and Cloyster's
             * face is flat, lost from the side.) */
            float a = __builtin_atan2f(out->ball.y + (who ? 10 : 25) - at[1], out->ball.x - at[0]) - __builtin_atan2f(dy, dx);
            a = a > half ? a - 2 * half : a < -half ? a + 2 * half : a;
            f[who].aim = who ? max(a, -.22f) : a; /* (further round, Slowpoke's open mouth is behind its head) */
        }
        else if (f[who].rest != 0)
            f[who].rest--;
        else
            f[who].aim = 0;
        /* Quick to it, slow back. */
        float by = f[who].aim - f[who].yaw, most = caught || coming ? .16f : .06f;
        by *= .4f;
        f[who].yaw += by > most ? most : by < -most ? -most : by;
        f[who].frame = now;
    }
    float c = __builtin_cosf(f[who].yaw), s = __builtin_sinf(f[who].yaw);
    to[0] = at[0] + dx * c - dy * s, to[1] = at[1] + dx * s + dy * c, to[2] = mouth[2];
    return f[who].yaw;
}

static void BluePokemon(NxTableState *out, const struct PinballGame *game, const unsigned count[2])
{
    static const float kShellder[3][2] = {{59, 70}, {80, 54}, {101, 70}};
    static u8 left, right, counted[2];
    NxGbRed *blue = &out->gbRed;
    bool hits[2] = {blue->struck >> 4 & 1, blue->struck >> 5 & 1};
    unsigned ticks, mouth, beat = out->bossTick / 24 & 1;
    int asked;

    /* (struck says so for 16 ticks: a new blow is one that was not there.) */
    static u8 before;
    if (hits[0] && !(before & 1))
        left = POLIWAG_TICKS, counted[0] = 0;
    if (hits[1] && !(before & 2))
        right = PSYDUCK_TICKS, counted[1] = 0;
    before = hits[0] | hits[1] << 1;
    /* The count goes up a moment after the blow, or not at all during a mode. */
    for (int i = 0; i < 2; i++)
        if (hits[i])
            counted[i] = max(counted[i], count[i]);
    left -= left != 0, right -= right != 0;
    if (RedAsks("left", &asked))
        left = asked ? POLIWAG_TICKS / 2 : 0, counted[0] = asked;
    if (RedAsks("right", &asked))
        right = asked ? PSYDUCK_TICKS - PSYDUCK_IN - 1 : 0, counted[1] = asked;
    blue->struck = (blue->struck & 7) | (left > POLIWAG_TICKS - 14) << 3 | (left != 0) << 4;
    blue->steady[0] = count[0], blue->steady[1] = count[1];
    blue->count[0] = left ? counted[0] : 0;
    blue->count[1] = right && right < PSYDUCK_TICKS - PSYDUCK_IN ? counted[1] : 0;
    blue->balloon = blue->count[1] == 0 ? 0 : blue->count[1] < 3 ? 1 : 2;
    if (gGbTable == GB_TABLE_BLUE)
        blue->field = gGbState.field; /* (GB_FIELD_...: the same order) */
    if (RedAsks("field", &asked))
        blue->field = asked & 3;

    for (int i = 0; i < 3; i++)
    {
        bool hit = blue->struck >> i & 1;
        unsigned at = (out->bossTick + 37 * i) % 160, frame = hit || at >= 32 ? 0 : 1 + (at / 8 & 1);
        RedPokemon(out, NX_BOSS_SHELLDER, i, kShellder[i][0], kShellder[i][1], 8.4f, frame ? frame : hit ? 3 : 0, hit ? 4 : 6);
    }
    /* Which of the two takes the ball, or threw it last, and what it does (0: nothing). */
    static const float kMouths[2][3] = {{178.5f, 197, 15}, {61.5f, 204, 32}};
    static bool slowpoke;
    unsigned eaten = 0, eatTicks = 0;
    if (game->ballCatchState == TRAP_CATCH_HOLE || game->ballCatchState == TRAP_EVO_SHOP_HOLE)
        slowpoke = game->ballCatchState == TRAP_EVO_SHOP_HOLE;
    float yaw[2], mouths[2][3];
    bool near[2];
    bool shown = !out->ball.hidden && game->ballCatchState == NOT_TRAPPED;
    for (int i = 0; i < 2; i++)
    {
        /* (On the side it comes by, and near.) */
        float dx = out->ball.x - (i ? RED_X(46) : RED_X(110)), dy = out->ball.y - RED_Y(104);
        yaw[i] = GbFaceBall(out, i, game->ballCatchState == (i ? TRAP_EVO_SHOP_HOLE : TRAP_CATCH_HOLE),
                            near[i] = shown && dx * dx + dy * dy < 50 * 50, kMouths[i], mouths[i]);
    }
    if (RedAsks("yaw", &asked))
        yaw[0] = yaw[1] = asked / 100.0f;
    GbMouth(out, game, game->ballCatchState == TRAP_CATCH_HOLE || game->ballCatchState == TRAP_EVO_SHOP_HOLE,
            game->modeAnimTimer < (slowpoke ? 12 : 32), 9, mouths[slowpoke], &eaten, &eatTicks);
    const bool eats = slowpoke && eaten;
    /* Both open as the ball comes near, are open before it goes in, and shut on it. */
    {
        bool in = game->ballCatchState == TRAP_EVO_SHOP_HOLE;
        mouth = in ? 3 : near[1] ? 2 : beat, ticks = mouth > 1 ? 6 : 24;
        if (eats)
            mouth = eaten, ticks = eatTicks;
        if (RedAsks("slowpoke", &asked))
            mouth = asked & 7;
        RedPokemon(out, NX_BOSS_SLOWPOKE, 0, 29.5f, 110, 11.6f, mouth, ticks)->yaw = yaw[1];
    }
    mouth = BellsproutPose(game, &ticks);
    if (near[0] && mouth < 2)
        mouth = POSE_OPEN, ticks = 6;
    if (!slowpoke && eaten)
        mouth = eaten, ticks = eatTicks;
    if (RedAsks("cloyster", &asked))
        mouth = asked & 7;
    RedPokemon(out, NX_BOSS_CLOYSTER, 0, 125, 105.5f, 0, mouth, ticks)->yaw = yaw[0];
    RedPokemon(out, NX_BOSS_POLIWAG, 0, 15.3f, 194.2f, GB_DECK + 1, left > POLIWAG_TICKS - 24 ? 2 : left ? 3 : beat, left ? 6 : 24)->size = 1.3f;
    {
        /* (Halfway round, both ways, its bill is drawn in: it has a wall at each side.) */
        enum { HALFWAY = 5 };
        unsigned facing = PSYDUCK_TICKS - PSYDUCK_IN, pose = right == 0 ? beat : right > facing ? 2 : right > facing - HALFWAY || right <= HALFWAY ? 5 : counted[1] < 3 ? 3 : 4;
        if (RedAsks("psyduck", &asked))
            pose = asked;
        RedPokemon(out, NX_BOSS_PSYDUCK, 0, 134.9f, 182.8f, 0, pose, pose == 2 ? 3 : pose == 5 ? HALFWAY : 6);
    }
}

static void FillGbTable(NxTableState *out, const struct PinballGame *game)
{
    NxGbRed *red = &out->gbRed;
    int roof = 1, lane = 1, flap = 1, ditto, asked;
    bool staryu = false, back;
    unsigned count[2]; /* the blows that each Diglett (Poliwag and Psyduck) has counted */

    if (!OnGbTable())
        return;
    out->table = GbGame();
    out->shopDoorFrame = 0;
    out->delivery.length = out->delivery.eggX = 0;
    HideRubyActors(out);
    back = RedBack();

    if (gGbTable)
        lane = !gGbState.laneClosed, roof = !gGbState.roofOpen, staryu = gGbState.staryuTimer != 0;
    RedAsks("roof", &roof);
    RedAsks("lane", &lane);
    RedAsks("flap", &flap);
    ditto = lane ? NX_GB_DITTO_MIDDLE : gGbTable && gGbState.evoOpen ? NX_GB_DITTO_SMALL : NX_GB_DITTO_LARGE;
    RedAsks("ditto", &ditto);
    *red = (NxGbRed){.roof = roof, .flap = flap, .lane = lane, .ditto = ditto % 3, .charge = min(15, game->pikaChargeProgress * 15 / 168)};
    for (int i = 0; i < 3; i++)
    {
        red->upgrade |= (game->ballPowerUpLight[i] != 0) << i;
        red->arrows |= (i < game->evoArrowProgress) << i | (i < game->catchArrowProgress) << (3 + i);
        if (gGbTable)
            red->arrows |= (GbRed_WayLit(1, i) != 0) << i | (GbRed_WayLit(2, i) != 0) << (3 + i);
        red->struck |= (game->pondBumperStates[i] > 100) << i;
    }
    /* The inner ones, to where something waits: evolution, Bellsprout, the slot. */
    if (!game->hudBlinkPhase)
        red->arrows |= (game->evoArrowPaletteActive != 0) << 6 | (game->catchArrowPaletteActive || game->catchProgressFlashing) << 7;
    red->arrows |= (game->trapAnimState != 0) << 8;
    red->slot = game->trapAnimState;
    for (int i = 0; i < 4; i++)
        red->cave |= (game->holeIndicators[i] != 0) << i;
    red->struck |= staryu << 3;
    {
        /* Drawn it goes down with the hand, to nearly three times Spoink's
         * five pixels, and the ball that waits on it too: the game does not
         * know. */
        int by = game->spoinkPullbackYDistance;
        red->plunger = by < 2 ? by : 3 + 11 * out->pull;
        out->ball.y += red->plunger - by;
    }
    for (int i = 0; i < 3; i++)
        red->balls[i] = game->modeProgressLights[i];
    red->digits[0] = game->bonusMultTracker / 10 % 10, red->digits[1] = game->bonusMultTracker % 10;
    red->saver = game->saverLit;
    /* (Not while its Pokémon is on the table, nor while the screen shows it.) */
    red->picture = (game->portraitDisplayState == PORTRAIT_DISPLAY_MODE_BOARD_CENTER
                    || game->portraitDisplayState == PORTRAIT_DISPLAY_MODE_ROULETTE)
                   && !ScreenGroup(gMain.fieldSpriteGroups[FIELD_SG_MAIN_BOARD_PORTRAIT] - gMain.spriteGroups);
    red->again = RedAgain(game, back);
    for (int i = 0; i < 2; i++)
        count[i] = gGbState.blows[i], red->struck |= (gGbState.diglettTimer[i] > 24) << (4 + i); /* (for 16 ticks) */
    if (RedAsks("charge", &asked))
        red->charge = asked;
    if (RedAsks("upgrade", &asked))
        red->upgrade = asked;
    if (RedAsks("arrows", &asked))
        red->arrows = asked;
    if (RedAsks("slot", &asked))
        red->slot = asked;
    if (RedAsks("cave", &asked))
        red->cave = asked;
    if (RedAsks("struck", &asked))
        red->struck = asked;
    if (RedAsks("count", &asked))
        count[0] = asked / 10, count[1] = asked % 10; /* two figures, a side each */
    if (RedAsks("digits", &asked))
        red->digits[0] = asked / 10 % 10, red->digits[1] = asked % 10;
    if (RedAsks("caught", &asked)) /* three figures, 0 to 5 each */
        red->balls[0] = asked / 100, red->balls[1] = asked / 10 % 10, red->balls[2] = asked % 10;
    if (RedAsks("saver", &asked))
        red->saver = asked;
    if (RedAsks("again", &asked))
        red->again = asked;
    if (RedAsks("ball", &asked))
    {
        out->ball.x = RED_X(asked);
        out->ball.y = out->followY = RED_Y(atoi(strchr(strstr(RedTest(), "ball="), ',') + 1));
        out->ball.hidden = false, out->ball.layer = 0;
    }

    if (out->table == NX_TABLE_GB_BLUE)
        BluePokemon(out, game, count);
    else
        RedTablePokemon(out, game, count);
}
