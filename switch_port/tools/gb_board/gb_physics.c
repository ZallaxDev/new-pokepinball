/*
 * Ruby and Sapphire's ball on the Game Boy's tables.
 *
 * The Game Boy's game goes on finding what the ball touches, and all that
 * follows from it (scores, modes, sounds). What the ball then does is worked
 * out here: gravity, speed, bounces and flippers, from this repository's
 * all_board_process4.c to process6_collision.c. Seven places of the ROM are
 * changed, in memory, for an opcode the processor does not have; the emulator
 * calls here when it gets to one.
 *
 * Units: the Game Boy's, pixels / 256 a frame. Ruby and Sapphire move the ball
 * four times a frame, so their speeds are multiplied by RS. Whole numbers
 * only: the same game must come out on every machine.
 */
#include "gb_physics.h"

#include <mgba/core/core.h>
#include <mgba/internal/gb/gb.h>
#include <mgba/internal/gb/memory.h>
#include <mgba/internal/sm83/sm83.h>
#include <stdlib.h>
#include <string.h>

enum
{
    RS = 4,
    HOOK = 0xD3,

    ROM_ApplyGravityToBall = 0x2168,
    ROM_LimitBallVelocity = 0x2180,
    ROM_MoveBallPosition = 0x219C,
    ROM_UpdateFlipperStates = 0x611B,   /* bank 3, once it has played the sound */
    ROM_HandleFlipperCollision = 0x6442, /* bank 3 */
    ROM_IsColliding = 0x595E, /* bank 3, HandleBallPhysics: "ld a, [wIsBallColliding]" */
    ROM_BallHit = 0x5967,  /* bank 3, HandleBallPhysics: "call LoadBallVelocity" */
    ROM_BallMoves = 0x59A2, /* its .moveBallPosition */
    ROM_PlaySFXIfNoneActive = 0x04D8,
    ROM_CollisionTests = 0x252E,
    ROM_FlipperMasks = 0x3800, /* left, right (0x180 on), then the bonus tables' (0x300 on) */
    ROM_FlipperRadii = 0x3D * 0x4000, /* 16 positions of 48 columns of 32, over two banks */
    ROM_FlipperNormals = 0x3E * 0x4000 + 0x2000,

    wMonAnimatedCollisionMask = 0xC400,
    wCurrentStage = 0xD4AC,
    wBallXPos = 0xD4B3,
    wBallYPos = 0xD4B5,
    wPreviousBallXPos = 0xD4B7,
    wBallXVelocity = 0xD4BB,
    wBallYVelocity = 0xD4BD,
    wBallSpin = 0xD4C3,
    wEnableBallGravityAndTilt = 0xD549,
    wLeftFlipperState = 0xD7AE, /* each: state, its change (words); right 4 on */
    wPreviousLeftFlipperState = 0xD7B6,
    wFlipperCollisionNormalAngle = 0xD7B8,
    wFlipperCollision = 0xD7B9,
    wFlipperXForce = 0xD7BA,
    wFlipperYForce = 0xD7BC,
    wFlippersDisabled = 0xD7BE,
    wIsBallColliding = 0xD7E9,
    wCollisionNormalAngle = 0xD7EA,
    wCollisionForceAmplification = 0xD7EB,
    wStageCollisionMapPointer = 0xD7EC,
    wStageCollisionMasksPointer = 0xD7EF,
    wStageCollisionMasksBank = 0xD7F1,
    wBallPositionTileOffset = 0xD7F3,
    wCurCollisionAttribute = 0xD7F5,
    wCurCollisionTileOffset = 0xD7F6,
    wRumblePattern = 0xD803,
    wRumbleDuration = 0xD804,
    wKeyConfigLeftFlipper = 0xD94A,
    hJoypadState = 0xFF98,
    hBallXPos = 0xFFBA,

    FIRST_BONUS_STAGE = 6,
    FLIPPER_X = 43, FLIPPER_Y = 123,     /* the box its table of positions covers */
    PIVOT_X = 11, PIVOT_Y = 17,          /* in that box */
    FLIPPER_DOWN = 0, FLIPPER_UP = 15,
};

/* A flipper, as UpdateMainBoardFlipperPhysics has it. */
typedef struct
{
    bool active;
    int stall;
    bool rising, falling;
    bool launched;  /* the ball already has this stroke's speed: */
    int vx, vy;
} Flipper;

/* What HandleFlipperCollision was called with. */
typedef struct
{
    int side, state, x, y; /* x, y: from the pivot, mirrored for the right one */
    int normal;
} Touch;

static struct mCore *sCore;
static Flipper sFlippers[2];
static Touch sTouch;
static int sRest; /* of the last frame's movement, stopped by a collision: / 256 */

/* gFlipperLaunchVelocityParams' first: the direction from the base of the
 * flipper, for each of its 11 positions. */
#define LAUNCH_ANGLE(position) (15456 + 928 * (position))

static const int16_t kSine[65] = {
    0, 402, 804, 1205, 1606, 2006, 2404, 2801, 3196, 3590, 3981, 4370, 4756,
    5139, 5520, 5897, 6270, 6639, 7005, 7366, 7723, 8076, 8423, 8765, 9102, 9434,
    9760, 10080, 10394, 10702, 11003, 11297, 11585, 11866, 12140, 12406, 12665, 12916, 13160,
    13395, 13623, 13842, 14053, 14256, 14449, 14635, 14811, 14978, 15137, 15286, 15426, 15557,
    15679, 15791, 15893, 15986, 16069, 16143, 16207, 16261, 16305, 16340, 16364, 16379, 16384,
};

/* Angles are 16 bits, as in Ruby and Sapphire; the result, / 16384. */
static int Sin(int angle)
{
    int a = angle & 0x7FFF, i, v;

    if (a > 0x4000)
        a = 0x8000 - a;
    i = a >> 8;
    v = kSine[i] + (i < 64 ? (kSine[i + 1] - kSine[i]) * (a & 0xFF) / 256 : 0);
    return angle & 0x8000 ? -v : v;
}

static int Cos(int angle)
{
    return Sin(angle + 0x4000);
}

static int Root(int64_t n)
{
    int64_t root = 0, bit = (int64_t)1 << 40;

    if (n <= 0)
        return 0;
    for (; bit; bit >>= 2)
    {
        if (n >= root + bit)
            n -= root + bit, root = (root >> 1) + bit;
        else
            root >>= 1;
    }
    return (int)root;
}

static int Read(uint16_t address)
{
    return sCore->busRead8(sCore, address);
}

static void Write(uint16_t address, int value)
{
    sCore->busWrite8(sCore, address, value);
}

static int ReadWord(uint16_t address)
{
    return (int16_t)(Read(address) | Read(address + 1) << 8);
}

static void WriteWord(uint16_t address, int value)
{
    Write(address, value & 0xFF);
    Write(address + 1, value >> 8 & 0xFF);
}

static const uint8_t *Rom(int bank, uint16_t address)
{
    return ((struct GB *)sCore->board)->memory.rom + (address < 0x4000 ? address : bank * 0x4000 + (address & 0x3FFF));
}

static int Clamp(int v, int least, int most)
{
    return v < least ? least : v > most ? most : v;
}

static void SetVelocity(int x, int y)
{
    WriteWord(wBallXVelocity, Clamp(x, -0x7FFF, 0x7FFF));
    WriteWord(wBallYVelocity, Clamp(y, -0x7FFF, 0x7FFF));
}

/* ---- What the ball touches (to stop at it) ---- */

/* CheckStageCollision: any of the 16 points around the ball on a wall. */
static bool OnWall(int x, int y)
{
    int stage = Read(wCurrentStage), left = x - 4, top = (y - 4) & 0xFF;
    uint16_t map = ReadWord(wStageCollisionMapPointer); /* its copy in RAM, by LoadCollisionAttributes */
    int bank = Read(wStageCollisionMasksBank);
    const uint8_t *masks = Rom(bank, (uint16_t)ReadWord(wStageCollisionMasksPointer));
    const uint8_t *tests = Rom(0, ROM_CollisionTests);

    left &= 0xFF;
    map += (top >> 3) * 32 + (left >> 3);
    tests = Rom(0, tests[(left & 7) * 2] | tests[(left & 7) * 2 + 1] << 8);
    for (int i = 0; i < 16; i++, tests += 3)
    {
        /* (Its high digit is the column: the row goes over 8 by itself.) */
        int row = (tests[0] & 0x0F) + (top & 7), column = tests[0] >> 4;
        int id = Read(map + (row >> 3) * 32 + column), bits;

        row &= 7;
        if (!(stage & 1) || id < 0xD0)
            bits = masks[id * 8 + row];
        else if (id < 0xE0)
            bits = Read(wMonAnimatedCollisionMask + (id - 0xD0) * 8 + row);
        else
        {
            /* The walls by the flippers, in three positions. */
            int right = (id - 0xE0) >> 4 & 1, state = Read(wLeftFlipperState + 1 + right * 4);
            uint16_t at = ROM_FlipperMasks + (stage >= FIRST_BONUS_STAGE ? 0x300 : 0) + right * 0x180;

            at += (state < 7 ? 0 : state < 14 ? 0x80 : 0x100) + ((id - 0xE0) & 0x0F) * 8 + row;
            bits = *Rom(bank, at);
        }
        if (bits & tests[1])
            return true;
    }
    return false;
}

static int FlipperAt(int table, int state, int x, int y)
{
    struct GB *gb = sCore->board;

    if (x < 0 || x >= 48 || y < 0 || y >= 32)
        return 0;
    return gb->memory.rom[table + state * 0x600 + x * 32 + y];
}

/* The game mirrors the ball's whole x, fraction too, for the right flipper. */
static int Mirrored(int x)
{
    return (0xA000 - x) >> 8;
}

static bool OnFlipper(int wholeX, int y)
{
    int x = wholeX >> 8, side = x >= 80;

    if (!(Read(wCurrentStage) & 1))
        return false;
    return FlipperAt(ROM_FlipperRadii, Read(wLeftFlipperState + 1 + side * 4), (side ? Mirrored(wholeX) : x) - FLIPPER_X, y - FLIPPER_Y) != 0;
}

/* x, y: / 256. */
static bool Touching(int x, int y)
{
    return OnWall(x >> 8, y >> 8) || OnFlipper(x, y >> 8);
}

/* ---- The routines ---- */

static void Gravity(void)
{
    int v = ReadWord(wBallYVelocity);

    if (!Read(wEnableBallGravityAndTilt))
        return;
    /* The faster it falls, the less it is pulled. */
    v += (v > 200 * RS ? 1 : v > 100 * RS ? 2 : 3) * RS;
    WriteWord(wBallYVelocity, Clamp(v, -0x7FFF, 0x7FFF));
}

/* The position goes on half a pixel at a time, to the first thing touched: the
 * Game Boy's game finds it there in the next frame, and what was left of the
 * movement is done then. */
static void Move(void)
{
    int x = (uint16_t)ReadWord(wBallXPos), y = (uint16_t)ReadWord(wBallYPos);
    int vx = ReadWord(wBallXVelocity), vy = ReadWord(wBallYVelocity);
    int stage = Read(wCurrentStage);
    int most = RS * ((stage & 1) && (y >> 8) >= FLIPPER_Y + PIVOT_Y - 20 ? 400 : 336);
    int speed = Root((int64_t)vx * vx + (int64_t)vy * vy), length, steps, done = 0;
    bool walk = Read(wEnableBallGravityAndTilt) != 0, free = false;

    for (int i = 0; i < 4; i++)
        Write(wPreviousBallXPos + i, Read(wBallXPos + i));
    if (speed > most)
        vx = (int)((int64_t)vx * most / speed), vy = (int)((int64_t)vy * most / speed), speed = most;
    if (speed == 0)
    {
        sRest = 0;
        return;
    }
    length = 256 + (walk ? sRest : 0);
    if (length * (int64_t)speed / 256 > 400 * RS)
        length = 400 * RS * 256 / speed;
    if (length < 256)
        length = 256;
    steps = walk ? length * speed / 256 / 128 + 1 : 1;
    sRest = 0;
    free = walk && !Touching(x, y);
    for (int i = 1, px = x >> 8, py = y >> 8; i <= steps; i++)
    {
        int nx = x + vx * length / 256 * i / steps, ny = y + vy * length / 256 * i / steps;

        done = i;
        if (walk && ((nx >> 8) != px || (ny >> 8) != py))
        {
            px = nx >> 8, py = ny >> 8;
            if (py < 8 || py >= 0xA8) /* on to the other half, or lost */
                break;
            if (!Touching(nx, ny))
                free = true;
            else if (free)
                break;
        }
    }
    if (done < steps)
        sRest = length * (steps - done) / steps;
    x += vx * length / 256 * done / steps, y += vy * length / 256 * done / steps;
    WriteWord(wBallXPos, x);
    WriteWord(wBallYPos, y);
}

static bool Held(uint16_t config)
{
    int keys = Read(hJoypadState);

    for (int i = 0; i < 2; i++)
    {
        int wanted = Read(config + i);
        if (wanted && (keys & wanted) == wanted)
            return true;
    }
    return false;
}

/* UpdateMainBoardFlipperPhysics: up in 3 frames, down in 5. A stroke begun is
 * ended, and stays up for 3 frames more. */
static void MoveFlippers(void)
{
    for (int side = 0; side < 2; side++)
    {
        Flipper *f = &sFlippers[side];
        uint16_t at = wLeftFlipperState + side * 4;
        int state = Read(at + 1), was = state;
        bool held = Held(wKeyConfigLeftFlipper + side * 2) && !Read(wFlippersDisabled);

        Write(wPreviousLeftFlipperState + side, state);
        if (held)
            f->active = true, f->stall = 0;
        else if (state == FLIPPER_UP && f->stall++ > 2)
            f->active = false;
        else if (state == FLIPPER_DOWN)
            f->active = false;
        state = Clamp(state + (f->active ? 6 : -3), FLIPPER_DOWN, FLIPPER_UP);
        f->rising = state > was, f->falling = state < was;
        if (!f->rising)
            f->launched = false;
        WriteWord(at, state << 8);
        WriteWord(at + 2, (state - was) * 256);
    }
}

static void TouchFlipper(void)
{
    int side = Read(wBallXPos + 1) >= 80;
    int x = Read(wBallXPos + 1), y = Read(wBallYPos + 1) - FLIPPER_Y;
    int to = Read(wLeftFlipperState + 1 + side * 4), state = Read(wPreviousLeftFlipperState + side);

    x = (side ? Mirrored((uint16_t)ReadWord(wBallXPos)) : x) - FLIPPER_X;
    while (state != to && !FlipperAt(ROM_FlipperRadii, state, x, y))
        state += to > state ? 1 : -1;
    sTouch = (Touch){side, state, x - PIVOT_X, y - PIVOT_Y, Read(wFlipperCollisionNormalAngle)};

    Write(wIsBallColliding, 1);
    WriteWord(wBallPositionTileOffset, 0);
    Write(wCurCollisionAttribute, 0);
    WriteWord(wCurCollisionTileOffset, 0);
    WriteWord(wFlipperYForce, 0);
    Write(wCollisionNormalAngle, side ? -sTouch.normal & 0xFF : sTouch.normal);
}

/* How far along the flipper, as Ruby and Sapphire count it. Theirs reach 34.4
 * pixels from the pivot, from 11.8 at their base; the Game Boy's, 24.4 from 11. */
static int FlipperDistance(void)
{
    int fromPivot = Root(65536LL * (sTouch.x * sTouch.x + sTouch.y * sTouch.y));
    int reach = 11 * 256 + 205 + Clamp(fromPivot - 11 * 256, 0, 25 * 256) * 27 / 16;

    return Root((int64_t)reach * reach - 0x240000);
}

/* ComputeFlipperLaunchVelocity. */
static void Launch(Flipper *f)
{
    int position = Clamp((sTouch.state * 2 + 1) / 3, 0, 10);
    int distance = FlipperDistance() - (position - 2) * 25;
    int angle, speed;

    if (distance < 2600)
        distance = 2600;
    if (distance < 2850)
    {
        angle = 0x4800 - (distance - 2600) * 2048 / 600;
        speed = (distance - 2600) * 128 / 300 + 120;
    }
    else
    {
        angle = LAUNCH_ANGLE(position) - 8192 * (distance - 2600) / 5400;
        speed = (distance - 2600) * 348 / 5400 + 406;
    }
    if (sTouch.side)
        angle = 0x8000 - angle;
    /* Where it came from, and its spin, turn it. */
    angle += ReadWord(wBallXVelocity) / RS * -0x600 / 0x80 + (int8_t)Read(wBallSpin) * 109 * -0x180 / 0x100;
    f->vx = speed * RS * Cos(angle) / 16384;
    f->vy = -speed * RS * Sin(angle) / 16384;
    f->launched = true;
}

/* Leaves the ball half a pixel off what it hit: it falls back on it as it does
 * in Ruby and Sapphire, not in every frame. */
static void PutOff(int angle)
{
    int x = (uint16_t)ReadWord(wBallXPos), y = (uint16_t)ReadWord(wBallYPos);
    int nx = Sin(angle), ny = -Cos(angle), out = 0;

    while (out < 512 && Touching(x + nx * out / 16384, y + ny * out / 16384))
        out += 32;
    if (out >= 512) /* a corner: as the game left it */
        return;
    if (!Touching(x + nx * (out + 128) / 16384, y + ny * (out + 128) / 16384))
        out += 128;
    WriteWord(wBallXPos, x + nx * out / 16384);
    WriteWord(wBallYPos, y + ny * out / 16384);
}

/* The ball is on something: ComputeWallReflection, ApplyBounceBackForce and
 * ComputeFlipperBounce. The normal's angle: 0 up, growing to the right.
 * Returns whether it was a hard hit on a wall, which sounds. */
static bool Hit(void)
{
    int stage = Read(wCurrentStage), kind = Read(wFlipperCollision);
    int angle = Read(wCollisionNormalAngle) << 8, sine = Sin(angle), cosine = Cos(angle);
    int vx = ReadWord(wBallXVelocity), vy = ReadWord(wBallYVelocity), along, into, spin, before, after;
    int force = kind == 0x80 ? ReadWord(wFlipperYForce) : 0; /* 0x200: a bumper */
    bool mon = !kind && stage < FIRST_BONUS_STAGE && (stage & 1) && (Read(wCurCollisionAttribute) & 0xF0) == 0xD0;
    Flipper *f = &sFlippers[sTouch.side];
    bool hard, under = kind == 1 && cosine < 0 && f->falling;

    along = (int)(((int64_t)vx * cosine + (int64_t)vy * sine) / 16384);
    into = (int)(((int64_t)vy * cosine - (int64_t)vx * sine) / 16384);
    /* As in ApplyCollisionForces. */
    hard = into >= 0x300;
    if (hard)
    {
        Write(wRumblePattern, 0xFF);
        Write(wRumbleDuration, 1);
    }

    if (kind == 1 && cosine > 0 && f->rising)
    {
        if (!f->launched)
            Launch(f);
        SetVelocity(f->vx, f->vy);
        return false;
    }
    if (into <= 0 && !force && !under)
        return false;
    if (into < 0)
        into = 0;

    /* A slingshot lets by a ball that slides down it. */
    if (force && (stage == 1 || stage == 5) && vy > 0 && abs(along) * 1000LL > into * 2115LL
        && (int64_t)vx * vx + (int64_t)vy * vy < 128 * RS * 128 * RS)
        force = 0;

    /* (Diglett's and Poliwag's give back twice as much on the Game Boy.) */
    into = into * (kind == 1 ? 26 : 26 + 13 * Read(wCollisionForceAmplification)) / 100;
    before = Root((int64_t)into * into + (int64_t)along * along);
    /* Nothing is lost along the wall; only the spin has less of it. */
    spin = Clamp(along * 8 / 10 / 64, -128, 127);
    along += (int8_t)Read(wBallSpin) * 912 / 100;
    after = Root((int64_t)into * into + (int64_t)along * along);
    if (after)
        into = (int)((int64_t)into * before / after), along = (int)((int64_t)along * before / after);

    if (force)
    {
        into /= 5, along /= 5;
        if (stage == 1 || stage == 5)
            into += 285 * RS, spin = spin * 4 / 10;
        else if (stage < FIRST_BONUS_STAGE)
            into += (cosine < -11585 ? 60 : cosine >= 6270 ? 240 : 120) * RS;
        else
            into += 240 * RS * force / 0x200;
    }
    if (mon)
        into += 200 * RS;
    vx = (int)(((int64_t)along * cosine + (int64_t)into * sine) / 16384);
    vy = (int)(((int64_t)along * sine - (int64_t)into * cosine) / 16384);
    if (under)
    {
        /* Under a flipper that comes down: knocked away. */
        int push = FlipperDistance() / 20 * RS, speed;

        vx = vx * 3 / 2 + push * sine / 16384, vy = vy * 3 / 2 - push * cosine / 16384;
        speed = Root((int64_t)vx * vx + (int64_t)vy * vy);
        if (speed)
            vx = (int)((int64_t)vx * push / speed), vy = (int)((int64_t)vy * push / speed);
    }
    if (mon)
    {
        /* Off the Pokémon to catch it goes slowly, and to a side. */
        int speed;

        if (abs(vx) < 0x100 * RS)
            vx = vx < 0 ? -0x100 * RS : 0x100 * RS;
        speed = Root((int64_t)vx * vx + (int64_t)vy * vy);
        vx = (int)((int64_t)vx * 128 * RS / speed), vy = (int)((int64_t)vy * 128 * RS / speed);
        spin = 0;
    }
    SetVelocity(vx, vy);
    Write(wBallSpin, spin);
    PutOff(angle);
    return hard && !kind;
}

/* ---- The emulator's side ---- */

static void Jump(struct SM83Core *cpu, uint16_t to)
{
    cpu->pc = to;
    cpu->memory.setActiveRegion(cpu, to);
}

static void Return(struct SM83Core *cpu)
{
    uint16_t to = Read(cpu->sp) | Read(cpu->sp + 1) << 8;

    cpu->sp += 2;
    Jump(cpu, to);
}

static void (*sIllegal)(struct SM83Core *);

static void OnHook(struct SM83Core *cpu)
{
    int bank = ((struct GB *)sCore->board)->memory.currentBank;

    switch ((uint16_t)(cpu->pc - 1))
    {
    case ROM_ApplyGravityToBall: Gravity(); break;
    case ROM_LimitBallVelocity: break; /* Move does it, and not to the speed itself */
    case ROM_MoveBallPosition: Move(); break;
    case ROM_UpdateFlipperStates:
        if (bank != 3) { sIllegal(cpu); return; }
        MoveFlippers();
        break;
    case ROM_HandleFlipperCollision:
        if (bank != 3) { sIllegal(cpu); return; }
        TouchFlipper();
        break;
    case ROM_IsColliding:
        /* The Game Boy's own takes a flipper's hit only once the walls' check,
         * with a rougher flipper, finds it too: some frames late. */
        if (bank != 3) { sIllegal(cpu); return; }
        if (Read(wFlipperCollision))
            Write(wIsBallColliding, 1);
        cpu->a = Read(wIsBallColliding);
        Jump(cpu, ROM_IsColliding + 3);
        return;
    case ROM_BallHit:
        if (bank != 3) { sIllegal(cpu); return; }
        if (Hit())
        {
            /* "ld de, 8; call PlaySFXIfNoneActive", and on from there. */
            cpu->de = 8;
            cpu->sp -= 2;
            WriteWord(cpu->sp, ROM_BallMoves);
            Jump(cpu, ROM_PlaySFXIfNoneActive);
        }
        else
            Jump(cpu, ROM_BallMoves);
        return;
    default:
        sIllegal(cpu);
        return;
    }
    Return(cpu);
}

void GbPhysics_Set(struct mCore *core, bool on)
{
    static const struct { uint16_t address; int bank; } kHooks[] = {
        {ROM_ApplyGravityToBall, 0}, {ROM_LimitBallVelocity, 0}, {ROM_MoveBallPosition, 0},
        {ROM_UpdateFlipperStates, 3}, {ROM_HandleFlipperCollision, 3}, {ROM_IsColliding, 3}, {ROM_BallHit, 3},
    };
    enum { HOOKS = sizeof(kHooks) / sizeof(kHooks[0]) };
    static int8_t old[HOOKS];
    struct SM83Core *cpu = core->cpu;

    if (on == (sCore != NULL))
        return;
    if (on)
        sIllegal = cpu->irqh.hitIllegal;
    for (int i = 0; i < HOOKS; i++)
        GBPatch8(cpu, kHooks[i].address, on ? (int8_t)HOOK : old[i], on ? &old[i] : NULL, kHooks[i].bank);
    cpu->irqh.hitIllegal = on ? OnHook : sIllegal;
    /* (The first change makes a copy of the ROM: the running code is in it now.) */
    cpu->memory.setActiveRegion(cpu, cpu->pc);
    sCore = on ? core : NULL;
    memset(sFlippers, 0, sizeof(sFlippers));
    sRest = 0;
}
