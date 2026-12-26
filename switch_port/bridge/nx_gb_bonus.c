/*
 * The bonus boards of the Game Boy game in Ruby and Sapphire's engine:
 * Diglett, Gengar and Mewtwo, Meowth and Seel. To the shared code each is
 * Dusclops's board, of which they use the flow: the title, the ball's return,
 * the timer, the end and the way back. Their walls, what is on them, their
 * goals, times and points are the old game's.
 *
 * Places and speeds are in its pixels; one of its frames is one of this game's.
 */
#include <stdlib.h>
#include "global.h"
#include "main.h"
#include "m4a.h"
#include "functions.h"
#include "constants/bg_music.h"
#include "constants/collision.h"
#include "constants/board/dusclops_states.h"
#include "nx_platform.h"
#include "nx_gb_cries.h"
#include "nx_gb_red.h"
#include "nx_gb_walls.h"
#include "nx_gb_work.h"

#define BLOW_SMALL 100000
#define BLOW_HAUNTER 500000
#define BLOW_BOSS 5000000
#define BLOW_GRAVESTONE 100
#define BLOW_MEOWTH 1000

// The old game's sounds of what is on each board, by its numbers. What the engine
// does the same on every board (the title, the end's tune, the time over, the
// flippers) sounds as on the others.
enum
{
    GB_SE_BALL_LOST = 0x02,
    GB_SE_GENGAR_STEP = 0x2B,
    GB_SE_GASTLY_HIT = 0x2C,
    GB_SE_HAUNTER_HIT = 0x2D,
    GB_SE_GENGAR_BEATEN = 0x2E,
    GB_SE_GRAVESTONE = 0x2F,
    GB_SE_SEEL_HIT = 0x30,
    GB_SE_SEEL_DIVES = 0x31, // and comes up
    GB_SE_JEWEL_TAKEN = 0x32,
    GB_SE_MEOWTH_HIT = 0x33,
    GB_SE_JEWEL_LANDS = 0x34,
    GB_SE_DIGLETT_HIT = 0x35,
    GB_SE_DUGTRIO_HIT = 0x36,
    GB_SE_GENGAR_HIT = 0x37,
    GB_SE_ORB_HIT = 0x38,
    GB_SE_MEWTWO_HIT = 0x39,
    GB_SE_MEWTWO_BEATEN = 0x40,
};
#define GENGAR (94 - 1) // GbSpecies_PlayCry's

// Of the Diglett board and of Gengar's: gGbState.bonus.phase.
enum { DIGLETT_ALL, DIGLETT_DUGTRIO };
enum { GENGAR_GASTLY, GENGAR_HAUNTER, GENGAR_SILENCE, GENGAR_HIMSELF };

// What a thing is doing.
enum { GHOST_DRIFTS, GHOST_STRUCK };
enum { DUGTRIO_UP, DUGTRIO_STRUCK };
enum { GENGAR_WALKS, GENGAR_BLINKS, GENGAR_STRUCK, GENGAR_COMES };
enum { MEWTWO_WAITS, MEWTWO_MAKES, MEWTWO_STRUCK };
enum { ORB_WHOLE, ORB_GROWS, ORB_BREAKS, ORB_LATE };
#define BEATEN 9 // any of the three at the end

// How it is seen (struct GbBonusThing.frame).
enum { SEEN, SEEN_STRUCK, UNSEEN };

static u16 *sWalls[GB_BONUS_COUNT][2]; // the way in open, closed
static GbShape *sShapes[GB_SHAPE_COUNT];

#define B (&gGbState.bonus)

// ── Places ──────────────────────────────────────────────────────────────

static const struct { u8 x, y; } sDiglett[GB_BONUS_DIGLETTS] = {
    {8, 40},  {8, 56},  {8, 72},                                // (by columns)
    {24, 48}, {24, 64}, {24, 80},
    {40, 40}, {40, 56}, {40, 72}, {40, 88},
    {56, 48}, {56, 64}, {56, 80}, {56, 96},
    {72, 56}, {72, 72}, {72, 88},
    {88, 48}, {88, 64}, {88, 80}, {88, 96},
    {104, 40}, {104, 56}, {104, 72}, {104, 88},
    {120, 48}, {120, 64}, {120, 80},
    {136, 40}, {136, 56}, {136, 72},
};
static const struct { u8 x, y; } sGravestones[4] = {{24, 72}, {56, 48}, {104, 80}, {112, 40}};
#define DUGTRIO_X 64
#define DUGTRIO_Y 32
#define MEWTWO_X 64
#define MEWTWO_Y 24

// Gastly and Haunter: where each starts, and between which two it drifts.
static const struct { u8 x, y, from, to; } sGhosts[5] = {
    {0x08, 0x08, 0x08, 0x30}, {0x50, 0x20, 0x50, 0x78}, {0x30, 0x38, 0x30, 0x50}, // Gastly
    {0x50, 0x10, 0x50, 0x78}, {0x10, 0x34, 0x10, 0x38},                           // Haunter
};
#define GASTLY_COUNT 3
#define HAUNTER_COUNT 2
#define GHOST_BLOWS 10

// The orbs go round Mewtwo in this many places, one a tick.
#define ORB_PLACES 72
#define ORB_RADIUS 26
#define MEWTWO_LEVELS 8 // of three blows each

// ── The board ───────────────────────────────────────────────────────────

static void MakeWalls(const u8 *rom, int board, int closed)
{
    u16 *cells;

    if (sWalls[board][closed] != NULL || (cells = malloc(GB_BONUS_H * GB_WALLS_W * sizeof(u16))) == NULL)
        return;
    GbWalls_Bonus(rom, board, closed, cells);
    sWalls[board][closed] = cells;
}

static void MakeShape(const u8 *rom, int i)
{
    GbShape *shape;

    if (sShapes[i] != NULL || (shape = malloc(sizeof(GbShape))) == NULL)
        return;
    GbWalls_Shape(rom, i, shape);
    sShapes[i] = shape;
}

bool8 GbBonus_Make(const u8 *rom, int number)
{
    if (number < GB_SHAPE_COUNT)
        MakeShape(rom, number);
    else if ((number -= GB_SHAPE_COUNT) < GB_BONUS_COUNT * 2)
        MakeWalls(rom, number / 2, number % 2);
    else
        return FALSE;
    return TRUE;
}

static bool8 Load(int board)
{
    const u8 *rom = GbRed_Rom();
    bool8 loaded = rom != NULL;

    NxGbWork_Lock();
    for (int closed = 0; loaded && closed < 2; closed++)
        MakeWalls(rom, board, closed);
    for (int i = 0; loaded && i < GB_SHAPE_COUNT; i++)
        MakeShape(rom, i), loaded = sShapes[i] != NULL;
    NxGbWork_Unlock();
    return loaded && sWalls[board][0] != NULL && sWalls[board][1] != NULL;
}

// After the engine has loaded Dusclops's: another layout, with the flippers
// as low as Kyogre's, on the main table's axis.
void GbBonus_LoadBoard(void)
{
    // (One taken up again may be over, and the next one another.)
    if (!Load(gGbState.nextBonus) || !Load(B->board))
        GbRed_NoMemory("gb: no memory for the bonus board");
    gBoardConfig.fieldLayout.cameraStartY = 0x58;
    gBoardConfig.fieldLayout.cameraScrollMaxY = 0xAC;
    gBoardConfig.fieldLayout.cameraScrollMinY = 0x60;
    gBoardConfig.fieldLayout.flipperBaseY = 0xD8;
    gBoardConfig.fieldLayout.flipperOriginY = 0xD0;
    gBoardConfig.fieldLayout.ballSpawnX = 240;
    gBoardConfig.fieldLayout.ballSpawnY = 155;
    gBoardConfig.fieldLayout.ballDrainY = 0x114; // (past the floor's lip as far as the main tables': nx_drain.h)
}

bool8 GbBonus_Timed(void)
{
    return B->board != GB_BONUS_DIGLETT;
}

static const u8 sSpecies[GB_BONUS_COUNT] = {94, 150, 52, 50, 86};

int GbBonus_NextSpecies(void)
{
    return sSpecies[gGbState.nextBonus];
}

// ── What is touched ─────────────────────────────────────────────────────

// From a corner in 256ths of the old pixel to half pixels.
static int ToX(int x)
{
    return (2395 * 256 + (x - 80 * 256) * GB_SCALE_10) / 2560;
}

static int ToY(int y)
{
    return ((GB_PIVOT_Y - GB_BONUS_TOP) * 2560 + (y - 281 * 128) * GB_SCALE_10) / 2560;
}

static u16 Touch(int shape, int x, int y, const struct Vector16 *at)
{
    const GbShape *s = sShapes[shape];
    int px, py;

    if (s == NULL)
        return 0;
    px = at->x - ToX(x) - s->x, py = at->y - ToY(y) - s->y;
    return px >= 0 && px < s->w && py >= 0 && py < s->h ? s->cell[py][px] : 0;
}

static int BossShape(void)
{
    return B->board == GB_BONUS_DIGLETT ? GB_SHAPE_DUGTRIO : B->board == GB_BONUS_GENGAR ? GB_SHAPE_GENGAR
         : B->board == GB_BONUS_MEOWTH ? GB_SHAPE_MEOWTH : GB_SHAPE_MEWTWO;
}

static u16 TouchBoss(const struct Vector16 *at)
{
    if (B->board == GB_BONUS_MEOWTH)
        return Touch(GB_SHAPE_MEOWTH, B->boss.x - 9 * 256, B->boss.y + 6 * 256, at);
    return Touch(BossShape(), B->boss.x, B->boss.y + (B->board == GB_BONUS_GENGAR ? 12 * 256 : 0), at);
}

static u16 TouchThing(const struct GbBonusThing *thing, const struct Vector16 *at)
{
    if (B->board == GB_BONUS_MEWTWO)
        return Touch(GB_SHAPE_ROUND, thing->x - 8 * 256, thing->y + 8 * 256, at);
    if (B->board == GB_BONUS_MEOWTH)
        return Touch(GB_SHAPE_JEWEL, thing->x - 4 * 256, thing->y + 12 * 256, at);
    if (B->board == GB_BONUS_SEEL)
        return Touch(GB_SHAPE_ROUND, thing->x, thing->y + 20 * 256, at);
    if (B->phase == GENGAR_HAUNTER)
        return Touch(GB_SHAPE_HAUNTER, thing->x - 2 * 256, thing->y + 12 * 256, at);
    return Touch(GB_SHAPE_ROUND, thing->x, thing->y + 16 * 256, at);
}

static u16 TouchWall(const struct Vector16 *at)
{
    const u16 *cells = sWalls[B->board][B->closed];

    if (cells == NULL || at->x < 0 || at->x >= GB_WALLS_W || at->y < 0 || at->y >= GB_BONUS_H)
        return 0;
    return cells[at->y * GB_WALLS_W + at->x];
}

// (Asked also for places that the ball may not get to: what it marks here is
// looked at once a tick.)
s16 CollisionCheck_GbBonus(struct Vector16 *at, u16 *collisionAngle)
{
    u16 cell = TouchWall(at);

    gCurrentPinballGame->ball->spinAcceleration = SPIN_BOOST_NONE;
    if (cell == 0 && B->boss.there && B->boss.solid && (cell = TouchBoss(at)) != 0)
        B->boss.struck = TRUE;
    for (int i = 0; cell == 0 && i < GB_BONUS_THINGS; i++)
        if (B->things[i].there && B->things[i].solid && (cell = TouchThing(&B->things[i], at)) != 0)
            B->things[i].struck = TRUE;
    if (cell == 0 && B->board == GB_BONUS_DIGLETT)
        for (int i = 0; cell == 0 && i < GB_BONUS_DIGLETTS; i++)
            if (B->diglett[i] <= 1 && (cell = Touch(GB_SHAPE_DIGLETT, sDiglett[i].x * 256, sDiglett[i].y * 256, at)) != 0)
                B->diglett[i] = 1;
    if (cell == 0 && B->board == GB_BONUS_GENGAR && B->phase < GENGAR_SILENCE)
        for (int i = 0; cell == 0 && i < 4; i++)
            if ((cell = Touch(GB_SHAPE_GRAVESTONE, sGravestones[i].x * 256, sGravestones[i].y * 256, at)) != 0)
                B->graveStruck = i + 1;
    return GbRed_Bounce(cell, collisionAngle);
}

// The ball is not left inside of what has moved over it. FALSE: there is a wall
// behind it, and it can only get out through the thing.
static bool8 PushOut(u16 (*touch)(const struct GbBonusThing *, const struct Vector16 *), const struct GbBonusThing *thing)
{
    struct BallState *ball = gCurrentPinballGame->ball;

    for (int i = 0; i < 16; i++)
    {
        struct Vector16 at = ball->positionQ1;
        u16 cell = touch(thing, &at);
        int x, y;

        if (cell == 0)
            return TRUE;
        x = ball->positionQ8.x + MulCos(128, cell & COLLISION_ANGLE_MASK);
        y = ball->positionQ8.y + MulSin(-128, cell & COLLISION_ANGLE_MASK);
        at.x = x >> 7, at.y = y >> 7;
        if (TouchWall(&at) != 0)
            return FALSE;
        ball->positionQ8.x = x, ball->positionQ8.y = y;
        ball->positionQ1 = ball->prevPositionQ1 = at;
        ball->positionQ0.x = at.x / 2, ball->positionQ0.y = at.y / 2;
    }
    return TRUE;
}

static u16 TouchBossThing(const struct GbBonusThing *thing, const struct Vector16 *at)
{
    (void)thing;
    return TouchBoss(at);
}

// ── Blows ───────────────────────────────────────────────────────────────

static bool8 BallPlays(void)
{
    return gCurrentPinballGame->ballRespawnState == BALL_SPAWN_STATE_LIVE_BALL && gCurrentPinballGame->ballPhysicsState == BALL_PHYSICS_NORMAL;
}

static void Points(u32 points)
{
    gCurrentPinballGame->scoreAddedInFrame += points;
    B->points += points;
}

static void Blow(u32 points, int sound)
{
    Points(points);
    GbSpecies_PlaySound(sound);
    PlayRumble(8);
}

// Whether a blow counts: with the time over, as in the old game, only on a
// Seel or a coin, until the ball goes down.
static bool8 Counts(void)
{
    return gMain.modeChangeFlags == MODE_CHANGE_NONE
        || (gMain.modeChangeFlags == MODE_CHANGE_EXPIRED_BONUS && (B->board == GB_BONUS_MEOWTH || B->board == GB_BONUS_SEEL));
}

// Whether it was struck in the last tick.
static bool8 Struck(struct GbBonusThing *thing)
{
    bool8 struck = thing->struck && Counts();

    thing->struck = FALSE;
    return struck;
}

static void Set(struct GbBonusThing *thing, int state)
{
    thing->state = state, thing->step = thing->ticks = 0;
}

// Its animation goes on; TRUE as a step of it begins. After the last it stays.
static bool8 Step(struct GbBonusThing *thing, const u8 *ticks, int count)
{
    if (thing->step >= count || ++thing->ticks < ticks[thing->step])
        return FALSE;
    thing->ticks = 0, thing->step++;
    return TRUE;
}

static void Settle(struct GbBonusThing *thing, bool8 touching, bool8 clear)
{
    // (Dugtrio beaten blinks, and closes its hole until it is gone.)
    if (!thing->there || (thing->frame == UNSEEN && B->board != GB_BONUS_DIGLETT))
        thing->solid = FALSE;
    else if (!thing->solid && !touching && clear)
        thing->solid = TRUE;
}

static void EndPlay(void)
{
    struct PinballGame *g = gCurrentPinballGame;

    if (GbBonus_Timed())
        g->eventTimerType = EVENT_TIMER_MODE_COMPLETED;
    gMain.modeChangeFlags = MODE_CHANGE_BONUS_BANNER;
    g->ballRespawnState = BALL_SPAWN_STATE_DISABLED;
    g->ballRespawnTimer = 0;
}

static void BeginEnd(void)
{
    Set(&B->boss, BEATEN);
    m4aMPlayStop(&gMPlayInfo_BGM); // (Dugtrio's last blow is still heard)
    if (B->board == GB_BONUS_GENGAR)
        GbSpecies_PlaySound(GB_SE_GENGAR_BEATEN);
    else if (B->board == GB_BONUS_MEWTWO)
        GbSpecies_PlaySound(GB_SE_MEWTWO_BEATEN);
    else if (B->board != GB_BONUS_DIGLETT) // (Meowth's and Seel's end as their ball is lost)
        GbSpecies_PlaySound(GB_SE_BALL_LOST);
}

// It is beaten (or its ball lost, once cleared): the ball goes, and the end begins.
static void Win(void)
{
    EndPlay();
    BeginEnd();
}

// The end's blinking, slow and then fast; TRUE once it is over.
static bool8 Beaten(int ticks)
{
    struct GbBonusThing *boss = &B->boss;

    if (boss->ticks < ticks)
    {
        int period = boss->ticks < ticks / 2 ? 4 : 2;

        boss->frame = (boss->ticks / period) & 1 ? UNSEEN : SEEN_STRUCK;
        boss->ticks++;
        return FALSE;
    }
    boss->there = FALSE;
    return TRUE;
}

static void Cleared(int next)
{
    gGbState.nextBonus = next;
    gCurrentPinballGame->boardState = DUSCLOPS_BOARD_STATE_4_INIT_SCORE_PHASE;
    gCurrentPinballGame->stageTimer = 0;
}

// ── Diglett ─────────────────────────────────────────────────────────────

static void UpdateDiglett(void)
{
    struct GbBonusThing *boss = &B->boss;
    int down = 0;

    for (int i = 0; i < GB_BONUS_DIGLETTS; i++)
    {
        if (B->diglett[i] == 1)
        {
            if (gMain.modeChangeFlags != MODE_CHANGE_NONE)
                B->diglett[i] = 0;
            else
                Blow(BLOW_SMALL, GB_SE_DIGLETT_HIT), B->diglett[i] = 2;
        }
        else if (B->diglett[i] != 0 && B->diglett[i] < 255)
            B->diglett[i]++;
        down += B->diglett[i] != 0;
    }
    if (B->phase == DIGLETT_ALL)
    {
        if (down < GB_BONUS_DIGLETTS)
            return;
        B->phase = DIGLETT_DUGTRIO, B->hits = 0;
        boss->x = DUGTRIO_X * 256, boss->y = DUGTRIO_Y * 256;
        boss->there = TRUE, boss->solid = FALSE, boss->frame = SEEN;
        Set(boss, DUGTRIO_UP);
        m4aSongNumStart(MUS_BONUS_FIELD_GROUDON);
        return;
    }
    if (boss->state == BEATEN)
    {
        // (The ball plays on until it is gone: lost before, the board is not cleared.)
        if (gMain.modeChangeFlags == MODE_CHANGE_NONE && Beaten(65))
            EndPlay(), Cleared(GB_BONUS_GENGAR);
        return;
    }
    if (Struck(boss) && boss->state == DUGTRIO_UP)
    {
        Blow(BLOW_BOSS, GB_SE_DUGTRIO_HIT);
        B->hits++;
        Set(boss, DUGTRIO_STRUCK);
        boss->frame = SEEN_STRUCK;
    }
    else if (boss->state == DUGTRIO_STRUCK && ++boss->ticks >= 13)
    {
        if (B->hits == 3)
            BeginEnd();
        else
            Set(boss, DUGTRIO_UP), boss->frame = SEEN;
    }
}

// ── Gengar ──────────────────────────────────────────────────────────────

static void PlaceGhosts(int first, int count)
{
    memset(B->things, 0, sizeof(B->things));
    B->hits = 0;
    for (int i = 0; i < count; i++)
    {
        B->things[i].x = sGhosts[first + i].x * 256, B->things[i].y = sGhosts[first + i].y * 256;
        B->things[i].there = TRUE;
    }
}

// Between its two limits, now faster and now slower.
static void Drift(struct GbBonusThing *ghost, int from, int to)
{
    static const u8 paces[32] = {0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x36, 0x35, 0x34, 0x33, 0x32, 0x33, 0x34, 0x35, 0x36,
                                 0x37, 0x38, 0x39, 0x3A, 0x3B, 0x3A, 0x39, 0x38, 0x37, 0x36, 0x35, 0x34, 0x33, 0x32, 0x31, 0x30};

    ghost->pace = (ghost->pace + 1) & 31;
    if (!ghost->left)
    {
        ghost->x += paces[ghost->pace];
        ghost->left = ghost->x >> 8 >= to;
    }
    else
    {
        ghost->x -= paces[ghost->pace];
        ghost->left = ghost->x >> 8 >= from;
    }
}

// TRUE once the ten blows are given and the last one struck is gone.
static bool8 UpdateGhosts(int first, int count, u32 points, int sound)
{
    static const u8 struck[] = {5, 4, 4, 4, 4, 3, 3, 3, 3, 2, 2, 2, 2, 1, 1, 1, 1, 128}; // seen and unseen by turns, but the first two
    bool8 over = FALSE;
    int out = 0;

    for (int i = 0; i < count; i++)
        if (Struck(&B->things[i]) && B->things[i].state == GHOST_DRIFTS && B->hits < GHOST_BLOWS)
        {
            Blow(points, sound);
            B->hits++;
            Set(&B->things[i], GHOST_STRUCK);
        }
    for (int i = 0; i < count; i++)
        out += B->things[i].state == GHOST_DRIFTS;
    for (int i = 0; i < count; i++)
    {
        struct GbBonusThing *ghost = &B->things[i];

        if (ghost->state == GHOST_DRIFTS)
        {
            Drift(ghost, sGhosts[first + i].from, sGhosts[first + i].to);
            continue;
        }
        if (Step(ghost, struck, ARRAY_COUNT(struck)) && ghost->step == ARRAY_COUNT(struck))
        {
            over = over || B->hits == GHOST_BLOWS;
            // (No more of them than the blows that are left.)
            if (B->hits + out < GHOST_BLOWS)
                Set(ghost, GHOST_DRIFTS), out++;
        }
        ghost->frame = ghost->state == GHOST_DRIFTS ? SEEN
                     : ghost->step >= ARRAY_COUNT(struck) - 1 || (ghost->step >= 2 && ghost->step % 2 == 0) ? UNSEEN : SEEN_STRUCK;
    }
    return over;
}

// He walks from its first step: a foot forward, the feet together, the other.
static void GengarSteps(struct GbBonusThing *gengar)
{
    if (gengar->step % 2 == 0) // a foot comes down
    {
        B->shake = 6;
        GbSpecies_PlaySound(GB_SE_GENGAR_STEP);
        PlayRumble(8);
    }
    if (gengar->y < 32 * 256)
        gengar->y += (gengar->step % 2 == 0 ? 3 : 1) * 256;
}

static void UpdateGengarHimself(void)
{
    static const u8 walk[] = {64, 16, 64, 16}, struck[] = {16, 32, 8};
    struct GbBonusThing *gengar = &B->boss;

    if (Struck(gengar) && gengar->state == GENGAR_WALKS)
    {
        Blow(BLOW_BOSS, GB_SE_GENGAR_HIT);
        gengar->y -= 1 * 256;
        if (++B->hits == 5)
        {
            Win();
            return;
        }
        Set(gengar, GENGAR_STRUCK);
        gengar->y -= 3 * 256;
        gengar->frame = SEEN_STRUCK;
        return;
    }
    switch (gengar->state)
    {
    case GENGAR_COMES:
        if (++gengar->ticks >= 128)
        {
            Set(gengar, GENGAR_WALKS);
            GengarSteps(gengar);
            m4aSongNumStart(MUS_BONUS_FIELD_DUSCLOPS);
        }
        break;
    case GENGAR_WALKS:
        gengar->frame = SEEN;
        if (!Step(gengar, walk, ARRAY_COUNT(walk)))
            break;
        gengar->step %= ARRAY_COUNT(walk);
        GengarSteps(gengar);
        break;
    case GENGAR_STRUCK:
        if (!Step(gengar, struck, ARRAY_COUNT(struck)))
            break;
        gengar->frame = SEEN;
        if (gengar->step < 3)
            gengar->y -= (gengar->step == 1 ? 3 : 1) * 256;
        else
            Set(gengar, GENGAR_BLINKS);
        break;
    case GENGAR_BLINKS: // it cannot be hurt, and is still in the way
        gengar->frame = gengar->ticks % 3 == 2 ? SEEN_STRUCK : SEEN;
        if (++gengar->ticks >= 138)
            Set(gengar, GENGAR_WALKS), gengar->frame = SEEN, GengarSteps(gengar);
        break;
    }
}

static void UpdateGengar(void)
{
    if (B->graveStruck != 0 && B->graveStruck != B->touching && gMain.modeChangeFlags == MODE_CHANGE_NONE)
    {
        Points(BLOW_GRAVESTONE);
        if (!NxGbCries_Playing())
            GbSpecies_PlaySound(GB_SE_GRAVESTONE);
    }
    B->touching = B->graveStruck, B->graveStruck = 0;

    switch (B->phase)
    {
    case GENGAR_GASTLY:
        if (UpdateGhosts(0, GASTLY_COUNT, BLOW_SMALL, GB_SE_GASTLY_HIT))
        {
            B->phase = GENGAR_HAUNTER;
            PlaceGhosts(GASTLY_COUNT, HAUNTER_COUNT);
        }
        break;
    case GENGAR_HAUNTER:
        if (UpdateGhosts(GASTLY_COUNT, HAUNTER_COUNT, BLOW_HAUNTER, GB_SE_HAUNTER_HIT))
        {
            B->phase = GENGAR_SILENCE, B->phaseTicks = 0;
            memset(B->things, 0, sizeof(B->things));
            m4aMPlayAllStop();
        }
        break;
    case GENGAR_SILENCE:
        if (++B->phaseTicks < 16)
            break;
        B->phase = GENGAR_HIMSELF, B->hits = 0;
        B->boss.x = 0x38 * 256, B->boss.y = -8 * 256;
        B->boss.there = TRUE, B->boss.solid = FALSE, B->boss.frame = SEEN;
        Set(&B->boss, GENGAR_COMES);
        GbSpecies_PlayCry(GENGAR);
        break;
    case GENGAR_HIMSELF:
        if (B->boss.state != BEATEN)
            UpdateGengarHimself();
        else if (Beaten(180))
            Cleared(GB_BONUS_MEWTWO);
        break;
    }
}

// ── Mewtwo ──────────────────────────────────────────────────────────────

static void PlaceOrb(struct GbBonusThing *orb)
{
    u16 angle = orb->place * 0x10000 / ORB_PLACES;

    orb->x = 0x48 * 256 + MulCos(ORB_RADIUS * 256, angle);
    orb->y = 0x08 * 256 + MulSin(ORB_RADIUS * 256, angle);
}

// All of the ones that a level has, a moment later.
static void PlaceOrbs(int level)
{
    static const u8 places[MEWTWO_LEVELS][GB_BONUS_THINGS + 1] = { // how many, and where each starts
        {6, 0, 12, 24, 36, 48, 60}, {5, 0, 14, 29, 43, 58}, {4, 0, 18, 36, 54}, {4, 0, 18, 36, 54},
        {3, 0, 24, 48},             {2, 0, 36},             {1, 0},             {0},
    };

    for (int i = 0; i < GB_BONUS_THINGS; i++)
    {
        struct GbBonusThing *orb = &B->things[i];

        orb->there = i < places[level][0];
        orb->place = orb->there ? places[level][i + 1] : 0;
        orb->frame = UNSEEN, orb->solid = FALSE;
        Set(orb, ORB_LATE);
        PlaceOrb(orb);
    }
}

static void UpdateOrbs(void)
{
    for (int i = 0; i < GB_BONUS_THINGS; i++)
    {
        struct GbBonusThing *orb = &B->things[i];

        if (!orb->there)
            continue;
        if (Struck(orb) && orb->state == ORB_WHOLE)
        {
            Blow(BLOW_SMALL, GB_SE_ORB_HIT);
            Set(orb, ORB_BREAKS);
        }
        orb->place = (orb->place + 1) % ORB_PLACES;
        PlaceOrb(orb);
        if (orb->ticks < 255)
            orb->ticks++;
        if ((orb->state == ORB_LATE && orb->ticks >= 12) || (orb->state == ORB_GROWS && orb->ticks >= 47))
            Set(orb, ORB_WHOLE);
        orb->frame = orb->state == ORB_LATE || (orb->state == ORB_BREAKS && orb->ticks > 26) ? UNSEEN
                   : orb->state == ORB_BREAKS ? SEEN_STRUCK : SEEN;
    }
}

static void UpdateMewtwo(void)
{
    struct GbBonusThing *mewtwo = &B->boss;

    if (mewtwo->state == BEATEN)
    {
        if (!Beaten(80))
            return;
        if (gGbState.mewtwoWins < 2)
            gGbState.mewtwoWins++;
        Cleared(gGbTable == GB_TABLE_RED ? GB_BONUS_DIGLETT : GB_BONUS_MEOWTH);
        return;
    }
    if (Struck(mewtwo) && mewtwo->state < MEWTWO_STRUCK)
    {
        Blow(BLOW_BOSS, GB_SE_MEWTWO_HIT);
        if (++B->hits == 3)
            B->hits = 0, B->level++;
        if (B->level == MEWTWO_LEVELS)
        {
            memset(B->things, 0, sizeof(B->things));
            Win();
            return;
        }
        PlaceOrbs(B->level);
        Set(mewtwo, MEWTWO_STRUCK);
        mewtwo->frame = SEEN_STRUCK;
    }
    switch (mewtwo->state)
    {
    case MEWTWO_WAITS:
        // One that is missing, as it goes by a place: it makes it again.
        for (int i = 0; i < GB_BONUS_THINGS; i++)
            if (B->things[i].there && B->things[i].place == 43 && B->things[i].state == ORB_BREAKS)
            {
                Set(mewtwo, MEWTWO_MAKES);
                mewtwo->place = i;
            }
        break;
    case MEWTWO_MAKES:
        if (++mewtwo->ticks == 54 && B->things[mewtwo->place].there && B->things[mewtwo->place].state == ORB_BREAKS)
            Set(&B->things[mewtwo->place], ORB_GROWS);
        if (mewtwo->ticks >= 118)
            Set(mewtwo, MEWTWO_WAITS);
        break;
    case MEWTWO_STRUCK:
        if (++mewtwo->ticks >= 16)
            Set(mewtwo, MEWTWO_WAITS), mewtwo->frame = SEEN;
        break;
    }
    UpdateOrbs();
}

// One of two. (The generator's low bits only take turns.)
static bool8 Chance(void)
{
    return Random() >> 15 & 1;
}

// ── Meowth ──────────────────────────────────────────────────────────────

#define SCORE_TO_CLEAR 20
#define ROW 3 // jewels
#define MEOWTH_TOP (16 * 256)
#define MEOWTH_BOTTOM (32 * 256)

static void PlaceMeowth(void)
{
    memset(B->things, 0, sizeof(B->things));
    B->boss.x = 64 * 256, B->boss.y = MEOWTH_BOTTOM;
    B->boss.there = B->boss.left = TRUE, B->boss.solid = FALSE, B->boss.frame = SEEN;
    B->climbs = 0, B->throws = 0;
    Set(&B->boss, MEOWTH_WALKS);
}

// What a blow counts for is shown over it.
static void ShowTimes(int times, int x, int y)
{
    B->times = times > 1 ? times : 0;
    B->timesTicks = 0, B->timesX = x, B->timesY = y;
}

// The jewels of the top row count from when they are thrown; the others, from when they are down.
static int Jewels(bool8 top)
{
    int count = 0;

    for (int i = 0; i < ROW; i++)
        count += B->things[top * ROW + i].state > (top ? JEWEL_NONE : JEWEL_FLIES);
    return count;
}

static void ThrowJewel(bool8 top)
{
    for (int i = top * ROW; i < (top + 1) * ROW; i++)
    {
        struct GbBonusThing *jewel = &B->things[i];

        if (jewel->state != JEWEL_NONE)
            continue;
        memset(jewel, 0, sizeof(*jewel));
        jewel->x = B->boss.x + 8 * 256, jewel->y = B->boss.y - 5 * 256;
        jewel->there = TRUE;
        jewel->left = gCurrentPinballGame->ball->positionQ1.x >= ToX(B->boss.x + 20 * 256); // away from the ball
        Set(jewel, JEWEL_FLIES);
        return;
    }
}

// Whether it comes down on another of its row: it hops on, a number of times.
static void JewelLands(int i)
{
    struct GbBonusThing *jewel = &B->things[i];
    int first = i / ROW * ROW;

    for (int j = first; j < first + ROW; j++)
    {
        const struct GbBonusThing *other = &B->things[j];
        int dx = (jewel->x - other->x) / 256 + 12, dy = (jewel->y - other->y) / 256 + 4;

        if (j == i || other->state == JEWEL_NONE || dx < 0 || dx >= 24 || dy < 0 || dy >= 24)
            continue;
        if (++jewel->pace < 4 + i - first + (first ? 10 : 0))
            jewel->step = 0;
        return;
    }
    jewel->pace = 0;
}

static void MoveJewel(struct GbBonusThing *jewel, const s8 by[2], int from, int to)
{
    int x = jewel->x + (jewel->left ? -by[0] : by[0]) * 256;

    if (jewel->left ? x < from * 256 : x >= to * 256)
        jewel->left = !jewel->left, x = jewel->x + (jewel->left ? -by[0] : by[0]) * 256;
    jewel->x = x, jewel->y += by[1] * 256;
}

static void FlyJewel(int i)
{
    static const s8 throws[40][2] = {
        {2, -4}, {2, -4}, {2, -4}, {2, 0}, {2, -2}, {2, 0}, {2, -2}, {2, 0}, {2, -2}, {2, 0}, {2, -2}, {2, 0}, {2, 0}, {2, 0},
        {2, 0}, {2, 2}, {2, 2}, {2, 2}, {2, 2}, {2, 2}, {2, 3}, {2, 4}, {2, 4}, {2, 4}, {2, 4}, {2, 4},
        {1, 4}, {1, 4}, {1, 4}, {1, 4}, {1, 4}, {1, 4}, {1, 4}, {1, 4}, {1, 4}, {1, 4}, {0, 0}, {0, 0}, {0, 0}, {0, 0},
    };
    static const s8 hops[10][2] = {{2, -2}, {2, -1}, {2, -1}, {2, 0}, {2, 0}, {2, 0}, {2, 1}, {2, 1}, {2, 2}, {2, 4}};
    struct GbBonusThing *jewel = &B->things[i];

    if (jewel->place >= 10) // down
    {
        Set(jewel, JEWEL_LIES);
        GbSpecies_PlaySound(GB_SE_JEWEL_LANDS);
    }
    else if (jewel->pace == 0)
    {
        jewel->place += jewel->step % 4 == 2;
        MoveJewel(jewel, throws[jewel->step], 5, 0x8E);
        if (++jewel->step == 35)
            JewelLands(i);
    }
    else if (jewel->step >= ARRAY_COUNT(hops))
        jewel->pace = 0, jewel->place = 10;
    else
    {
        MoveJewel(jewel, hops[jewel->step], 6, 0x90);
        if (++jewel->step == 9)
        {
            JewelLands(i);
            jewel->pace += jewel->pace == 0;
        }
    }
}

// Towards the 20 that clear Meowth's and Seel's. The play goes on after them, for
// its points, until the ball is lost: with the time over or not (GbBonus_BallLost).
static bool8 IsCleared(void)
{
    return (B->board == GB_BONUS_MEOWTH || B->board == GB_BONUS_SEEL) && B->score == SCORE_TO_CLEAR;
}

static void Score(int more)
{
    bool8 before = IsCleared();

    B->score = B->score + more < SCORE_TO_CLEAR ? B->score + more : SCORE_TO_CLEAR;
    if (IsCleared() && !before)
        m4aSongNumStart(SE_HIGHEST_SCORE_EARNED);
}

// Each one more than the last, up to six; from Meowth struck, one again.
// (The old game's code would pay the seventh in a row as 256; there is none:
// there are six at most, and another comes from striking him.)
static void TakeJewel(struct GbBonusThing *jewel)
{
    B->streak = B->streak >= 6 ? 1 : B->streak + 1;
    Blow(B->streak * BLOW_SMALL, GB_SE_JEWEL_TAKEN);
    ShowTimes(B->streak, jewel->x, jewel->y);
    Score(B->streak);
}

static void UpdateJewels(void)
{
    for (int i = 0; i < 2 * ROW; i++)
    {
        struct GbBonusThing *jewel = &B->things[i];

        // (When it counts for nothing too: the ball would rest on it.)
        if (jewel->struck && jewel->state == JEWEL_LIES)
            Set(jewel, JEWEL_TAKEN), jewel->solid = FALSE;
        jewel->struck = FALSE;
        if (jewel->state == JEWEL_FLIES)
            FlyJewel(i);
        else if (jewel->state == JEWEL_TAKEN && ++jewel->ticks == 2)
        {
            if (Counts())
                TakeJewel(jewel);
        }
        else if (jewel->state == JEWEL_TAKEN && jewel->ticks >= 10)
        {
            memset(jewel, 0, sizeof(*jewel));
            if (Jewels(i >= ROW) == ROW - 1 && B->boss.state == MEOWTH_SITS && gMain.modeChangeFlags == MODE_CHANGE_NONE)
                Set(&B->boss, MEOWTH_WALKS);
        }
    }
}

// From side to side, and between its two rows: up when the bottom one has its
// three jewels, down when the top one has; else now and then, by chance.
static void WalkMeowth(void)
{
    struct GbBonusThing *meowth = &B->boss;
    int y = meowth->y + B->climbs * 256;

    meowth->x += meowth->left ? -256 : 256;
    if (y >= MEOWTH_TOP && y <= MEOWTH_BOTTOM)
        meowth->y = y;

    if (meowth->x < 8 * 256)
        meowth->left = FALSE;
    else if (meowth->x >= 120 * 256)
        meowth->left = TRUE;
    else if (B->clock % 64 == 0)
        meowth->left = Chance();

    if (B->climbs != 0)
    {
        if (meowth->y == (B->climbs < 0 ? MEOWTH_TOP : MEOWTH_BOTTOM))
            B->climbs = 0, B->throws = B->throws != 0;
    }
    else if (Jewels(FALSE) == ROW)
        B->climbs = -1;
    else if (Jewels(TRUE) == ROW)
        B->climbs = 1;
    else if (B->clock % 64 == 0)
        B->climbs = Chance() ? -1 : 1;
}

static void UpdateMeowth(void)
{
    struct GbBonusThing *meowth = &B->boss;
    bool8 struck = Struck(meowth);

    if (meowth->state == BEATEN)
    {
        UpdateJewels();
        if (Beaten(90))
            Cleared(GB_BONUS_SEEL);
        return;
    }
    B->clock++;
    if (gMain.modeChangeFlags != MODE_CHANGE_NONE) // (it throws no more)
        meowth->state = MEOWTH_SITS, B->throws = 0;
    else if (struck && meowth->state != MEOWTH_STRUCK && B->throws == 0
        && Jewels(B->climbs != 0 ? B->climbs < 0 : meowth->y == MEOWTH_TOP) < ROW)
        B->throws = B->climbs != 0 ? 2 : 1;

    if (B->throws == 1)
    {
        B->throws = 0, B->streak = 0;
        ThrowJewel(meowth->y == MEOWTH_TOP);
        Blow(BLOW_MEOWTH, GB_SE_MEOWTH_HIT);
        if (meowth->state == MEOWTH_WALKS)
            Set(meowth, MEOWTH_STRUCK);
    }
    else if (meowth->state == MEOWTH_WALKS && Jewels(FALSE) == ROW && Jewels(TRUE) == ROW)
        Set(meowth, MEOWTH_SITS);

    if (meowth->state == MEOWTH_WALKS)
        WalkMeowth();
    else if (meowth->state == MEOWTH_STRUCK && ++meowth->ticks >= 22)
        Set(meowth, MEOWTH_WALKS);
    meowth->frame = meowth->state == MEOWTH_STRUCK ? SEEN_STRUCK : SEEN;
    UpdateJewels();
}

// ── Seel ────────────────────────────────────────────────────────────────

#define SEELS 3

static void PlaceSeels(bool8 first)
{
    static const struct { u8 x, y; } places[SEELS] = {{0x60, 0x00}, {0x20, 0x1A}, {0x40, 0x34}};

    B->streak = 0;
    for (int i = 0; i < SEELS; i++)
    {
        struct GbBonusThing *seel = &B->things[i];

        if (first)
            seel->x = places[i].x * 256, seel->y = places[i].y * 256;
        seel->there = TRUE, seel->solid = seel->struck = FALSE;
        seel->left = i == 1, seel->pace = 5;
        Set(seel, SEEL_SWIMS);
    }
}

static bool8 SeelIsOut(void)
{
    for (int i = 0; i < SEELS; i++)
        if (B->things[i].state != SEEL_SWIMS && B->things[i].state != SEEL_TURNS)
            return TRUE;
    return FALSE;
}

static void UpdateSeels(void)
{
    static const u8 peeks[] = {28, 28}, swims[] = {12, 8, 12, 8}, rises[] = {4, 4, 5, 5, 6, 4, 8}, sinks[] = {8, 4, 6, 16, 6, 5, 5, 4, 4},
                    turns[] = {4, 4, 6, 4, 4}, struck[] = {16}, flees[] = {6, 16, 6, 5, 5, 4, 4};
    static const struct { const u8 *ticks; u8 count; } ways[] = {
        [SEEL_PEEKS] = {peeks, 2}, [SEEL_SWIMS] = {swims, 4}, [SEEL_RISES] = {rises, 7}, [SEEL_SINKS] = {sinks, 9},
        [SEEL_TURNS] = {turns, 5}, [SEEL_STRUCK] = {struck, 1}, [SEEL_FLEES] = {flees, 7},
    };
    static const u8 speeds[8] = {0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x36}; // by the times left

    if (B->boss.state == BEATEN && Beaten(90))
        Cleared(GB_BONUS_MEWTWO);

    for (int i = 0; i < SEELS; i++)
    {
        struct GbBonusThing *seel = &B->things[i];

        if (!Struck(seel) || seel->state != SEEL_PEEKS)
            continue;
        Set(seel, SEEL_STRUCK);
        seel->solid = FALSE;
        if (B->streak == 9)
            B->streak = 0;
        Blow((1u << B->streak) * BLOW_SMALL, GB_SE_SEEL_HIT);
        ShowTimes(1 << B->streak, seel->x, seel->y + 8 * 256);
        Score(++B->streak);
    }

    for (int i = 0; i < SEELS; i++)
    {
        struct GbBonusThing *seel = &B->things[i];

        if (!Step(seel, ways[seel->state].ticks, ways[seel->state].count) || seel->step < ways[seel->state].count)
            continue;
        switch (seel->state)
        {
        case SEEL_PEEKS:
            Set(seel, SEEL_PEEKS);
            if (--seel->pace != 0)
                break;
            Set(seel, SEEL_SINKS); // it was not struck
            B->streak = 0;
            seel->left = Chance(), seel->solid = FALSE;
            GbSpecies_PlaySound(GB_SE_SEEL_DIVES);
            break;
        case SEEL_SWIMS:
            Set(seel, SEEL_SWIMS);
            if (--seel->pace != 0)
                break;
            if (SeelIsOut() || gMain.modeChangeFlags != MODE_CHANGE_NONE)
                seel->pace = 2;
            else
                Set(seel, SEEL_RISES);
            break;
        case SEEL_RISES:
            Set(seel, SEEL_PEEKS);
            seel->pace = B->streak >= 6 ? 1 : B->streak >= 2 ? 2 : 3;
            GbSpecies_PlaySound(GB_SE_SEEL_DIVES);
            break;
        case SEEL_SINKS:
            Set(seel, SEEL_SWIMS);
            seel->pace = Chance() ? 3 : 5;
            break;
        case SEEL_TURNS:
            Set(seel, SEEL_SWIMS);
            break;
        case SEEL_STRUCK:
            Set(seel, SEEL_FLEES);
            break;
        case SEEL_FLEES:
            Set(seel, SEEL_SWIMS);
            seel->pace = 5;
            break;
        }
    }

    for (int i = 0; i < SEELS; i++)
    {
        struct GbBonusThing *seel = &B->things[i];

        seel->frame = seel->state == SEEL_STRUCK ? SEEN_STRUCK : SEEN;
        if (seel->state != SEEL_SWIMS)
            continue;
        seel->x += seel->left ? -speeds[seel->pace & 7] : speeds[seel->pace & 7];
        if (seel->left ? seel->x < 0x08 * 256 : seel->x >= 0x7A * 256)
            seel->left = !seel->left, Set(seel, SEEL_TURNS);
    }
}

// A ball lost there takes 4 from what was made towards clearing it, and all begin again.
static void LoseSome(void)
{
    B->score = B->score < 5 ? 0 : B->score - 4;
    B->timesTicks = 255;
    if (B->board == GB_BONUS_MEOWTH)
        PlaceMeowth();
    else
        PlaceSeels(FALSE);
}

// ── The flow ────────────────────────────────────────────────────────────

void GbBonus_InitBoardLogic(void)
{
    struct PinballGame *g = gCurrentPinballGame;

    memset(B, 0, sizeof(*B));
    B->board = gGbState.nextBonus;
    B->ballType = g->ballUpgradeType, B->ballTimer = g->ballUpgradeTimer;
    g->ballUpgradeType = BALL_UPGRADE_TYPE_POKE_BALL, g->ballUpgradeTimer = 0;

    g->stageTimer = 0;
    g->boardSubState = BONUS_BOARD_SUBSTATE_ACTIVE;
    g->boardState = DUSCLOPS_BOARD_STATE_0_INTRO;
    g->eventTimerType = EVENT_TIMER_MODE_NONE, g->eventTimer = 0;
    if (GbBonus_Timed()) // (the extra time bought waits for one that has a clock)
    {
        g->eventTimerType = EVENT_TIMER_MODE_PAUSED;
        g->eventTimer = g->timerBonus + (B->board == GB_BONUS_MEOWTH ? TICKS_FOR_TIME(1, 0) : B->board == GB_BONUS_MEWTWO ? TICKS_FOR_TIME(2, 0) : TICKS_FOR_TIME(1, 30));
        g->timerBonus = 0;
    }
    g->ballGrabbed = FALSE;
    g->ballRespawnState = BALL_SPAWN_STATE_INITIAL_SPAWN, g->ballRespawnTimer = 0;
    g->ball->ballHidden = TRUE;
    g->bonusModeHitCount = 0;
    g->returnToMainBoardFlag = FALSE;
    g->boardEntityCollisionMode = DUSCLOPS_ENTITY_COLLISION_MODE_NONE;
    g->bannerSlideYOffset = 0;
    g->minionActiveCount = 0;
    g->bossEntityState = DUSCLOPS_ENTITY_STATE_INIT;
    g->flippersDisabled = FALSE;

    switch (B->board)
    {
    case GB_BONUS_DIGLETT:
        m4aSongNumStart(MUS_BONUS_FIELD_KECLEON);
        break;
    case GB_BONUS_GENGAR:
        PlaceGhosts(0, GASTLY_COUNT);
        m4aSongNumStart(MUS_BONUS_FIELD_DUSKULL);
        break;
    case GB_BONUS_MEWTWO:
        B->boss.x = MEWTWO_X * 256, B->boss.y = MEWTWO_Y * 256;
        B->boss.there = TRUE;
        PlaceOrbs(0);
        m4aSongNumStart(MUS_BONUS_FIELD_RAYQUAZA);
        break;
    case GB_BONUS_MEOWTH:
        PlaceMeowth();
        m4aSongNumStart(MUS_BONUS_FIELD_KECLEON);
        break;
    case GB_BONUS_SEEL:
        PlaceSeels(TRUE);
        m4aSongNumStart(MUS_BONUS_FIELD_SPHEAL);
        break;
    }
}

// Whether it can be touched: a jewel that is down, a Seel with its head out.
static bool8 IsOut(const struct GbBonusThing *thing)
{
    return B->board == GB_BONUS_MEOWTH ? thing->state == JEWEL_LIES : B->board == GB_BONUS_SEEL ? thing->state == SEEL_PEEKS : TRUE;
}

static void Update(void)
{
    static const s8 shake[] = {0, -1, -2, -3, -2, -1, 0};
    struct PinballGame *g = gCurrentPinballGame;
    struct BallState *ball = g->ball;
    struct Vector16 at = ball->positionQ1;

    // The way in: open for a ball that comes in, closed behind it.
    if (g->ballRespawnState == BALL_SPAWN_STATE_RESPAWN || g->ballRespawnState == BALL_SPAWN_STATE_INITIAL_SPAWN)
    {
        if (B->closed && (B->board == GB_BONUS_MEOWTH || B->board == GB_BONUS_SEEL) && gMain.modeChangeFlags == MODE_CHANGE_NONE)
            LoseSome();
        B->closed = FALSE;
    }
    else if (!B->closed && at.x < ToX(138 * 256))
    {
        B->closed = TRUE;
        B->closed = TouchWall(&at) == 0;
    }

    switch (B->board)
    {
    case GB_BONUS_DIGLETT:
        UpdateDiglett();
        break;
    case GB_BONUS_GENGAR:
        UpdateGengar();
        break;
    case GB_BONUS_MEWTWO:
        UpdateMewtwo();
        break;
    case GB_BONUS_MEOWTH:
        UpdateMeowth();
        break;
    case GB_BONUS_SEEL:
        UpdateSeels();
        break;
    }
    if (B->timesTicks < 255)
        B->timesTicks++;

    at = ball->positionQ1;
    // (Dugtrio closes the hole at the top: not over the ball, nor under it.)
    Settle(&B->boss, TouchBoss(&at) != 0, B->board != GB_BONUS_DIGLETT || at.y > ToY((DUGTRIO_Y + 16) * 256));
    for (int i = 0; i < GB_BONUS_THINGS; i++)
        Settle(&B->things[i], TouchThing(&B->things[i], &at) != 0, IsOut(&B->things[i]));
    if (BallPlays())
    {
        if (B->boss.solid)
            B->boss.solid = PushOut(TouchBossThing, &B->boss);
        for (int i = 0; i < GB_BONUS_THINGS; i++)
            if (B->things[i].solid)
                B->things[i].solid = PushOut(TouchThing, &B->things[i]);
    }

    GbRed_FreeBall();
    if (B->shake != 0)
        B->shake--;
    g->screenShakeY = shake[B->shake];
}

#define CLOCK_HOLDS 61 // ticks: it goes on to 1, and the old one to 0
// UpdateFrameProcess3_BoardLogic_DusclopsBoard.
void GbBonus_UpdateBoardLogic(void)
{
    struct PinballGame *g = gCurrentPinballGame;

    switch (g->boardState)
    {
    case DUSCLOPS_BOARD_STATE_0_INTRO:
        g->ballUpgradeTimerPaused = TRUE;
        Update();
        if (g->stageTimer < 120)
            g->cameraYAdjust = g->stageTimer++ / 5 - 24;
        else
            g->cameraYAdjust = 0, g->stageTimer = 0, g->boardState = DUSCLOPS_BOARD_STATE_1_DUSKULL_PHASE;
        break;
    case DUSCLOPS_BOARD_STATE_1_DUSKULL_PHASE:
        Update();
        break;
    case DUSCLOPS_BOARD_STATE_4_INIT_SCORE_PHASE:
        if (++g->stageTimer >= 40)
            g->boardState = DUSCLOPS_BOARD_STATE_SCORE_PHASE, g->stageTimer = 0;
        break;
    case DUSCLOPS_BOARD_STATE_SCORE_PHASE:
        if (g->stageTimer == 20)
        {
            gMain.spriteGroups[SG_BONUS_COMPLETE_BANNER].active = TRUE; // (the card: BonusEnd)
            m4aMPlayAllStop();
            m4aSongNumStart(MUS_SUCCESS3);
        }
        if (++g->stageTimer > 240)
        {
            g->stageTimer = 0;
            g->boardState = DUSCLOPS_BOARD_STATE_SCORE_COUNTING_FINISHED;
            g->numCompletedBonusStages++;
            gMain.spriteGroups[SG_BONUS_COMPLETE_BANNER].active = FALSE;
        }
        break;
    case DUSCLOPS_BOARD_STATE_SCORE_COUNTING_FINISHED:
        g->returnToMainBoardFlag = TRUE;
        break;
    }

    // The old game's clock shows what it starts from for a second, and 0:00 for
    // another: the engine's, that shows neither, waits for as long.
    if (g->eventTimerType == EVENT_TIMER_MODE_RUNNING && B->clockHeld < CLOCK_HOLDS && gMain.modeChangeFlags == MODE_CHANGE_NONE)
        B->clockHeld++, g->eventTimer++;
    if (GbBonus_Timed() && g->eventTimerType != EVENT_TIMER_MODE_NONE && g->eventTimer < 2 && gMain.modeChangeFlags == MODE_CHANGE_NONE)
    {
        m4aMPlayAllStop();
        m4aSongNumStart(MUS_END_OF_BALL3);
        gMain.modeChangeFlags |= MODE_CHANGE_EXPIRED_BONUS;
    }
    if (g->returnToMainBoardFlag)
        FadeToMainBoard();
    BonusStage_HandleModeChangeFlags();
    if (!gMain.isBonusField) // it went back just now
        g->ballUpgradeType = B->ballType, g->ballUpgradeTimer = B->ballTimer;
}

void GbBonus_DiglettAt(int i, s16 *x, s16 *y)
{
    *x = sDiglett[i].x, *y = sDiglett[i].y;
}

// Who was beaten: the Digletts' board is won over Dugtrio. (The old game names
// the board alone: "DIGLETT STAGE CLEARED".)
int GbBonus_Species(void)
{
    return B->board == GB_BONUS_DIGLETT ? 51 : sSpecies[B->board];
}

// One more takes it, on Meowth's and Seel's.
void GbBonus_Nearly(void)
{
    B->score = SCORE_TO_CLEAR - 1;
}

void GbBonus_Strike(void)
{
    if (B->board == GB_BONUS_DIGLETT && B->phase == DIGLETT_ALL)
    {
        for (int i = 0; i < GB_BONUS_DIGLETTS; i++)
            if (B->diglett[i] == 0)
            {
                B->diglett[i] = 1;
                return;
            }
    }
    else if (B->board == GB_BONUS_MEOWTH && (Jewels(FALSE) > 1 || Jewels(TRUE) > 1)) // (the jewels, once there are some)
    {
        for (int i = 0; i < 2 * ROW; i++)
            if (B->things[i].state == JEWEL_LIES)
            {
                B->things[i].struck = TRUE;
                return;
            }
    }
    else if (B->boss.there)
        B->boss.struck = TRUE;
    else
        for (int i = 0; i < GB_BONUS_THINGS; i++)
            if (B->things[i].there && (B->board == GB_BONUS_SEEL ? B->things[i].state == SEEL_PEEKS : B->things[i].state == GHOST_DRIFTS))
            {
                B->things[i].struck = TRUE;
                return;
            }
}

void GbBonus_Log(void)
{
    int down = 0;

    for (int i = 0; i < GB_BONUS_DIGLETTS; i++)
        down += B->diglett[i] != 0;
    NxLog_Write(NX_LOG_INFO, "gb bonus %d phase %d hits %d level %d down %d streak %d score %d points %u closed %d time %d, ball %d,%d state %d type %d; next %d, wins %d; board %d flags %x",
        B->board, B->phase, B->hits, B->level, down, B->streak, B->score, B->points, B->closed, gCurrentPinballGame->eventTimer,
        gCurrentPinballGame->ball->positionQ0.x, gCurrentPinballGame->ball->positionQ0.y, gCurrentPinballGame->ballRespawnState,
        gCurrentPinballGame->ballUpgradeType, gGbState.nextBonus, gGbState.mewtwoWins, gCurrentPinballGame->boardState, gMain.modeChangeFlags);
    for (int i = -1; i < GB_BONUS_THINGS; i++)
    {
        const struct GbBonusThing *thing = i < 0 ? &B->boss : &B->things[i];

        if (thing->there)
            NxLog_Write(NX_LOG_INFO, "  %d: %.2f,%.2f state %d step %d ticks %d frame %d solid %d", i,
                thing->x / 256.0, thing->y / 256.0, thing->state, thing->step, thing->ticks, thing->frame, thing->solid);
    }
}

// A jewel in the air comes down inside the list of its 40 steps (FlyJewel): one
// place down every fourth step, and at the tenth it lies.
static bool8 JewelComesDown(const struct GbBonusThing *jewel)
{
    int down = jewel->step + ((2 - jewel->step) & 3); // the next step that takes it one down

    return jewel->state != JEWEL_FLIES || jewel->pace != 0 || jewel->place >= 10 || down + 4 * (9 - jewel->place) < 40;
}

// A saved one that can be gone on with: each number of it that picks from a
// table here, in what draws it (nx_gb_bonus_bridge.h) or in the game it goes
// back to (the ball's kind) is one of that table's.
bool8 GbBonus_IsSound(const struct GbBonusState *b)
{
    // (The steps of what a Seel does: FillSeels adds their ticks up.)
    static const u8 kSeelSteps[SEEL_FLEES + 1] = {[SEEL_RISES] = 7, [SEEL_SINKS] = 9, [SEEL_TURNS] = 5, [SEEL_FLEES] = 7};

    if (b->board >= GB_BONUS_COUNT || b->closed > TRUE || b->phase > GENGAR_HIMSELF || b->level > MEWTWO_LEVELS
        || (b->level == MEWTWO_LEVELS && b->boss.state != BEATEN) // (a blow more would look for the next level's orbs)
        || b->ballType > BALL_UPGRADE_TYPE_MASTER_BALL || b->streak > 9 || b->score > SCORE_TO_CLEAR || b->clockHeld > CLOCK_HOLDS
        || b->shake > 6 || b->touching > 4 || b->graveStruck > 4 || b->boss.state > BEATEN || b->boss.frame > UNSEEN
        || b->boss.place >= GB_BONUS_THINGS)
        return FALSE;
    for (int i = 0; i < GB_BONUS_THINGS; i++)
    {
        const struct GbBonusThing *thing = &b->things[i];

        if (thing->state > SEEL_FLEES || thing->frame > UNSEEN || thing->step >= 40 || thing->pace >= 32
            || (b->board == GB_BONUS_SEEL && kSeelSteps[thing->state] != 0 && thing->step > kSeelSteps[thing->state])
            || (b->board == GB_BONUS_MEOWTH && !JewelComesDown(thing)))
            return FALSE;
    }
    return TRUE;
}

// Diglett's has no clock: it lasts as long as the ball.
bool8 GbBonus_BallLost(void)
{
    if (IsCleared())
        Win();
    else if (!GbBonus_Timed())
    {
        m4aMPlayAllStop();
        m4aSongNumStart(MUS_END_OF_BALL3);
        gCurrentPinballGame->returnToMainBoardFlag = TRUE;
        gMain.modeChangeFlags = MODE_CHANGE_BONUS_BANNER;
    }
    else
        return FALSE;
    gCurrentPinballGame->ball->positionQ0.y = gBoardConfig.fieldLayout.ballDrainY - 10;
    return TRUE;
}
