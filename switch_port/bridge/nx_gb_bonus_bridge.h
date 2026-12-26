/* The Game Boy tables' bonus boards: what the engine has of them
 * (nx_gb_bonus.c), turned into the renderer's state. The shared code plays
 * them on Dusclops's board, whose own filling finds none of its Pokémon there.
 * Included by nx_board_bridge.c. */
#include "nx_gb_red.h"
#include "nx_gb_walls.h"

/* From a place in the old game's 256ths of a pixel. */
#define BONUS_X(x) RED_X((x) / 256.0f)
#define BONUS_Y(y) RED_Y((y) / 256.0f)

/* The renderer's table for one of the game's fields. */
static int TableOf(int field)
{
    static const uint8_t kBonus[GB_BONUS_COUNT] = {[GB_BONUS_GENGAR] = NX_TABLE_GB_GENGAR, [GB_BONUS_MEWTWO] = NX_TABLE_GB_MEWTWO,
                                                   [GB_BONUS_DIGLETT] = NX_TABLE_GB_DIGLETT, [GB_BONUS_MEOWTH] = NX_TABLE_GB_MEOWTH,
                                                   [GB_BONUS_SEEL] = NX_TABLE_GB_SEEL};

    if (field == FIELD_RUBY && GbGame())
        return GbGame();
    if (field == FIELD_DUSCLOPS && gGbTable)
    {
        int table = kBonus[ON_GB_BONUS ? gGbState.bonus.board : gGbState.nextBonus];
        if (NxTable_HasModel(table))
            return table;
    }
    return field;
}

static NxTableBoss *BonusPokemon(NxTableState *out, unsigned boss, unsigned slot, float x, float y, unsigned frame, unsigned ticks)
{
    return RedPokemon(out, boss, slot, x / 256, y / 256, 0, frame, ticks);
}

static void FillDigletts(NxTableState *out)
{
    const struct GbBonusState *b = &gGbState.bonus;

    for (int i = 0; i < GB_BONUS_DIGLETTS; i++)
    {
        /* Each at its own time; struck, it goes down at once. */
        s16 x, y;
        unsigned beat = (out->bossTick + 23 * i) / 18 & 1, down = b->diglett[i];

        GbBonus_DiglettAt(i, &x, &y);
        if (down < 20)
        {
            /* Its head and shoulders out of the hole, as the old board draws it. */
            NxTableBoss *diglett = BonusPokemon(out, NX_BOSS_DIGLETT, i, (x + 8) * 256, (y + 11) * 256, down ? 6 : 7 + beat, down ? 6 : 12);
            diglett->size = 1.12f, diglett->z = -7;
        }
    }
}

/* The coins: the old game moves each up and down its picture for the height
 * that it is thrown to, and here it is a height. */
static void FillCoins(NxTableState *out)
{
    /* How far up its picture it still is, by its step (nx_gb_bonus.c, FlyJewel). */
    static const s8 kHop[10] = {2, 4, 5, 6, 6, 6, 5, 4, 2, 0};
    const struct GbBonusState *b = &gGbState.bonus;

    for (int i = 0; i < GB_BONUS_THINGS && i < 6; i++)
    {
        const struct GbBonusThing *jewel = &b->things[i];
        float y = jewel->y / 256.0f, ground = y;

        if (!jewel->there || jewel->state == JEWEL_NONE)
            continue;
        out->gbBonus.coins[i].count = 2;
        if (jewel->state == JEWEL_FLIES && jewel->pace == 0 && jewel->place < 10)
        {
            float from = i >= 3 ? 11 : 27, to = i >= 3 ? 64 : 80;
            ground = max(y, from + (to - from) * min(35, jewel->step) / 35);
            out->gbBonus.coins[i].count = jewel->step < 6 ? 1 : 2;
            out->gbBonus.coins[i].tumble = (35 - min(35, jewel->step)) * .36f;
        }
        else if (jewel->state == JEWEL_FLIES && jewel->pace != 0)
        {
            ground = y + kHop[min(9, jewel->step)];
            out->gbBonus.coins[i].tumble = jewel->step * .628f;
        }
        /* (The old ones lie on the walls at both ends: here they stay before them.) */
        float side = i >= 3 ? 30 : 44, x = BONUS_X(jewel->x + 8 * 256), over = max(0.f, 1 - (ground - y) / 12);
        out->gbBonus.coins[i].x = GbMix(x, min(max(x, side), 2 * RED_X(80) - side), over);
        out->gbBonus.coins[i].y = RED_Y(ground + 25);
        out->gbBonus.coins[i].z = (ground - y) * 1.4f + (jewel->state == JEWEL_FLIES ? 1 : 0);
        out->gbBonus.coins[i].turn = i * 1.3f;
        out->gbBonus.coins[i].down = jewel->state == JEWEL_LIES;
        out->gbBonus.coins[i].burst = jewel->state == JEWEL_TAKEN ? (jewel->ticks + 1) / 11.0f : 0;
    }
}

/* A Seel swims under the water, whose floor hides it: only its dark picture is
 * seen, until it comes up. */
static void FillSeels(NxTableState *out)
{
    /* The ticks of each step of what it does (nx_gb_bonus.c, UpdateSeels). */
    static const u8 kRises[] = {4, 4, 5, 5, 6, 4, 8}, kSinks[] = {8, 4, 6, 16, 6, 5, 5, 4, 4}, kTurns[] = {4, 4, 6, 4, 4}, kFlees[] = {6, 16, 6, 5, 5, 4, 4};
    const float under = -42;
    const struct GbBonusState *b = &gGbState.bonus;

    for (int i = 0; i < 3; i++)
    {
        const struct GbBonusThing *seel = &b->things[i];
        const u8 *steps = seel->state == SEEL_RISES ? kRises : seel->state == SEEL_SINKS ? kSinks : seel->state == SEEL_TURNS ? kTurns : seel->state == SEEL_FLEES ? kFlees : NULL;
        float at = seel->ticks, z = under, drowned = 1, yaw = seel->left ? 3.1416f : 0;
        unsigned frame = 3 + ((out->bossTick + 9 * i) / 10 & 1), ticks = 10;
        bool swims = true;

        if (!seel->there)
            continue;
        for (int k = 0; steps != NULL && k < seel->step; k++)
            at += steps[k];
        out->gbBonus.waters[i].x = BONUS_X(seel->x + 16 * 256), out->gbBonus.waters[i].y = BONUS_Y(seel->y + 42 * 256);
        switch (seel->state)
        {
        case SEEL_TURNS: /* (left says already where to) */
            yaw += 3.1416f * (1 - min(1.f, at / 22));
            break;
        case SEEL_RISES:
            if (at >= 8)
                swims = false, z = GbMix(under, 0, min(1.f, max(0.f, (at - 14) / 18)));
            out->gbBonus.waters[i].level = min(1.f, max(0.f, (at - 12) / 14));
            break;
        case SEEL_PEEKS:
            swims = false, z = 0;
            out->gbBonus.waters[i].level = 1;
            break;
        case SEEL_STRUCK:
            swims = false, z = -4 * min(1.f, at / 8), frame = 2, ticks = 3;
            out->gbBonus.waters[i].level = 1;
            break;
        case SEEL_SINKS:
        case SEEL_FLEES:
        {
            float quick = seel->state == SEEL_FLEES ? 8 : 14;
            swims = at > quick + 10, z = GbMix(seel->state == SEEL_FLEES ? -4 : 0, under, min(1.f, at / quick));
            if (seel->state == SEEL_FLEES && !swims)
                frame = 2, ticks = 3;
            out->gbBonus.waters[i].splash = min(1.f, max(0.f, (at - quick / 2) / 30));
            break;
        }
        }
        if (!swims)
        {
            if (frame != 2)
                frame = out->bossTick / 28 & 1, ticks = 12;
            yaw = 0, drowned = z > -24 ? 0 : 1;
        }
        NxTableBoss *shown = BonusPokemon(out, NX_BOSS_SEEL, i, seel->x + 16 * 256, seel->y + 42 * 256, frame, ticks);
        shown->z = z, shown->yaw = yaw, shown->drowned = drowned, shown->noShadow = true;
        shown->flash = seel->state == SEEL_STRUCK ? .45f : 0;
        if (drowned == 1) /* its picture under the water is of one blue: this, by the ink's */
            shown->tint[0] = 6.6f, shown->tint[1] = 4.8f, shown->tint[2] = 2.6f;
    }
}

static void FillBonusTable(NxTableState *out)
{
    const struct GbBonusState *b = &gGbState.bonus;
    const struct GbBonusThing *boss = &b->boss;
    NxGbBonus *bonus = &out->gbBonus;
    unsigned beat = out->bossTick / 24 & 1;
    NxTableBoss *shown = NULL;

    if (!ON_GB_BONUS)
        return;
    out->table = TableOf(gMain.selectedField);
    *bonus = (NxGbBonus){.closed = b->closed};
    /* The way in goes on for the ball under the ground, but on the graveyard;
     * under the flippers its map is wider than the walls that are seen. */
    if (b->board != GB_BONUS_GENGAR && out->ball.x > RED_X(169))
        out->ball.hidden = true;
    if (out->ball.y > RED_Y(141))
        out->ball.x = min(max(out->ball.x, 92.4f), 147.1f);
    switch (b->board)
    {
    case GB_BONUS_DIGLETT:
        FillDigletts(out);
        bonus->burrow = boss->there;
        /* Three heads, and one fewer a blow: three frames for each number. */
        if (boss->there)
            shown = BonusPokemon(out, NX_BOSS_DUGTRIO, 0, boss->x + 16 * 256, boss->y + 7 * 256,
                                 b->hits >= 3 ? 9 : 3 * b->hits + (boss->frame == 1 ? 2 : beat), boss->frame == 1 ? 6 : 20);
        break;
    case GB_BONUS_GENGAR:
        bonus->gravestones = b->phase < 2;
        for (int i = 0; i < GB_BONUS_THINGS; i++)
        {
            const struct GbBonusThing *ghost = &b->things[i];
            bool haunter = b->phase == 1;

            if (ghost->there && ghost->frame != 2)
            {
                NxTableBoss *seen = BonusPokemon(out, haunter ? NX_BOSS_HAUNTER : NX_BOSS_GASTLY, i, ghost->x + (haunter ? 18 : 16) * 256,
                                                 ghost->y + (haunter ? 48 : 44) * 256, ghost->frame ? 2 : (out->bossTick + 17 * i) / 22 & 1,
                                                 ghost->frame ? 3 : 22);
                seen->fade = ghost->solid || ghost->frame ? 1 : .55f;
                seen->flash = ghost->frame ? .45f : 0;
            }
        }
        if (boss->there)
            shown = BonusPokemon(out, NX_BOSS_GENGAR, 0, boss->x + 24 * 256, boss->y + 72 * 256,
                                 boss->state == 9 ? 4 : boss->frame == 1 && boss->state == 2 ? 3
                                 : boss->state == 0 && boss->step % 2 == 0 ? 1 + boss->step / 2 : 0, 8);
        break;
    case GB_BONUS_MEWTWO:
        for (int i = 0; i < 6; i++)
        {
            const struct GbBonusThing *orb = &b->things[i];

            if (!orb->there || orb->frame == 2)
                continue;
            bonus->orbs[i].x = BONUS_X(orb->x + 8 * 256), bonus->orbs[i].y = BONUS_Y(orb->y + 24 * 256);
            bonus->orbs[i].size = orb->state == 1 ? min(1.f, orb->ticks / 40.f) : 1;
            bonus->orbs[i].burst = orb->state == 2 ? min(1.f, orb->ticks / 26.f) : 0;
        }
        /* In the middle of its orbs, on the plate (the sprite's lower edge is 11 pixels in front of it). */
        if (boss->there)
            shown = BonusPokemon(out, NX_BOSS_MEWTWO, 0, boss->x + 16 * 256, boss->y + 13 * 256,
                                 boss->state == 9 ? 4 : boss->state == 2 ? 3 : boss->state == 1 && boss->ticks < 60 ? 2 : beat, 24);
        break;
    case GB_BONUS_MEOWTH:
    {
        /* It runs, is thrown back by a blow, or sits and waves with nothing left to throw. */
        bool sits = boss->state == MEOWTH_SITS || boss->state == 9;
        FillCoins(out);
        shown = BonusPokemon(out, NX_BOSS_MEOWTH, 0, boss->x + 15 * 256, boss->y + 42 * 256,
                             boss->state == MEOWTH_STRUCK ? 2 : sits ? 3 + (out->bossTick / 23 & 1) : out->bossTick / 12 & 1, boss->state == MEOWTH_STRUCK ? 4 : 11);
        shown->mirror = !boss->left && !sits;
        shown->flash = boss->state == MEOWTH_STRUCK && boss->ticks < 5 ? .35f : 0;
        break;
    }
    case GB_BONUS_SEEL:
        FillSeels(out);
        break;
    }
    if (b->board == GB_BONUS_MEOWTH || b->board == GB_BONUS_SEEL)
    {
        bonus->meter = b->score;
        bonus->times = b->timesTicks < TIMES_TICKS ? b->times : 0;
        bonus->timesX = BONUS_X(b->timesX + (b->board == GB_BONUS_SEEL ? 16 : 8) * 256), bonus->timesY = BONUS_Y(b->timesY + (b->board == GB_BONUS_SEEL ? 26 : 20) * 256);
        bonus->timesAge = b->timesTicks / (float)TIMES_TICKS;
    }
    if (shown != NULL && b->board == GB_BONUS_MEOWTH && boss->state == 9)
        ; /* (it sits there, content) */
    else if (shown != NULL && boss->frame == 2 && boss->state == 9)
        shown->fade = .35f; /* (it goes, blinking) */
    else if (shown != NULL && b->board != GB_BONUS_MEOWTH && boss->frame == 1)
        shown->flash = .45f;
}
