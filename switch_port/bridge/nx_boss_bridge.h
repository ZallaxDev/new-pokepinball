/* The bonus boards' Pokémon for the 3D models (include/nx_boss_models.h):
 * which frame of its animation each one is in and where, read from the
 * game's state. Included by nx_board_bridge.c. Their sprites leave the
 * table, except what is an effect drawn in them (stars, splashes, sparks),
 * which stays in front of the model. */

#include "constants/mem_layout/kecleon.h"
#include "constants/mem_layout/sapphire.h"
#include "constants/board/sapphire_states.h"
#include "constants/board/dusclops_states.h"
#include "constants/board/kyogre_states.h"
#include "constants/board/rayquaza_states.h"

extern const u16 gKecleonAnimFramesetTable[][3], gKyogreAnimFramesetTable[][3], gRayquazaAnimFramesetTable[][3];
extern const u16 gGroudonAnimFramesetTable[][2], gSealeoFramesetData[][2];
extern const u16 DuskullFramesetData[][3], gSphealFramesetData[][3], gSphealWhiscashAnimFrameset[][4];
extern const u8 gPelipper_Gfx[][SIZE_OF_PELIPPER_ENTTIY_TILES];
extern const s16 gWhiscashFramesetData[][4];
extern const u8 gDusclopsBoardDusclops_Gfx[][0x800];
extern const u16 gRayquazaMainBodyOamData[][3];

/* Board position of a group's anchor. */
static float GroupX(const struct SpriteGroup *group)
{
    return group->baseX + (s16)gCurrentPinballGame->cameraXOffset;
}

static float GroupY(const struct SpriteGroup *group)
{
    return group->baseY + (s16)gCurrentPinballGame->cameraYOffset;
}

/* A palette against the usual one, as the renderer takes it: how much
 * lighter its darkest colour is (a flash towards white) and, without that,
 * the ratio of their averages. */
static void PaletteTint(NxTableBoss *boss, unsigned bank, unsigned usual)
{
    const u16 *now = &((const u16 *)OBJ_PLTT)[bank * 16], *base = (const u16 *)gBoardConfig.fieldLayout.objPaletteSets[0] + usual * 16;
    float sum[2][3] = {{0}}, least[2] = {31, 31};

    for (unsigned i = 1; i < 16; i++)
        for (unsigned k = 0; k < 2; k++)
        {
            u16 colour = k ? base[i] : now[i];
            float c[3] = {colour & 31, colour >> 5 & 31, colour >> 10 & 31};
            float light = (c[0] + c[1] + c[2]) / 3;
            least[k] = light < least[k] ? light : least[k];
            for (unsigned j = 0; j < 3; j++)
                sum[k][j] += c[j] / 15;
        }
    float low = 1e9f, high = 0, light = .3f * sum[1][0] + .59f * sum[1][1] + .11f * sum[1][2];
    boss->flash = least[0] > least[1] ? (least[0] - least[1]) / (31 - least[1]) : 0;
    for (unsigned j = 0; j < 3; j++)
    {
        float now = max(0, sum[0][j] - 31 * boss->flash), tint = now / ((1 - boss->flash) * sum[1][j] + .01f);
        low = tint < low ? tint : low, high = tint > high ? tint : high;
        boss->tint[j] = boss->flash > .9f ? 1 : tint < .25f ? .25f : tint > 3 ? 3 : tint;
    }
    // Another hue (the hurt red): that colour by its light alone, as no
    // factor turns a green body red.
    if (boss->flash > .9f || high < 1.8f * low + .2f)
        return;
    boss->wash = 1;
    for (unsigned j = 0; j < 3; j++)
    {
        float tint = max(0, sum[0][j] - 31 * boss->flash) / ((1 - boss->flash) * light + .01f);
        boss->tint[j] = tint > 3.5f ? 3 : tint * .85f;
    }
}

static NxTableBoss *AddBoss(unsigned kind, unsigned slot, unsigned frame, unsigned ticks, float x, float y)
{
    if (sTable.bossCount >= NX_TABLE_MAX_BOSSES)
        return NULL;
    NxTableBoss *boss = &sTable.bosses[sTable.bossCount++];
    *boss = (NxTableBoss){.boss = kind, .slot = slot, .frame = frame, .ticks = ticks + 1, .x = x, .y = y,
                          .tint = {1, 1, 1}, .fade = 1, .size = 1, .flat = 1};
    return boss;
}

/* Width and height of a sprite by its shape and size. */
static const u8 sSpriteSize[3][4][2] = {
    {{8, 8}, {16, 16}, {32, 32}, {64, 64}}, {{16, 8}, {32, 8}, {32, 16}, {64, 32}}, {{8, 16}, {8, 32}, {16, 32}, {32, 64}}};

/* The bank most of the group is drawn in this frame: its body's, not that of
 * the fire or the stones drawn with it. */
static unsigned GroupBank(const struct SpriteGroup *group)
{
    unsigned area[16] = {0}, best = ((const u16 *)gOamBuffer)[group->oam[0].oamId * 4 + 2] >> 12;

    const struct SpriteSetTableEntry *sets = &gFieldSpriteSets[gMain.selectedField];
    const struct SpriteSet *set = sets->spriteSets[group - gMain.spriteGroups];

    for (unsigned i = 0; i < set->count; i++)
    {
        const u16 *oam = &((const u16 *)gOamBuffer)[group->oam[i].oamId * 4];
        unsigned bank = oam[2] >> 12;
        if ((oam[0] & 0x300) == 0x200 || oam[0] >> 14 == 3)
            continue;
        area[bank] += sSpriteSize[oam[0] >> 14][oam[1] >> 14][0] * sSpriteSize[oam[0] >> 14][oam[1] >> 14][1];
        if (area[bank] > area[best])
            best = bank;
    }
    return best;
}

/* Takes a group's sprites off the table. */
static void HideGroup(const struct SpriteGroup *group)
{
    for (unsigned a = 0; a < sTable.actorCount; a++)
        if (sActorGroup[a] == group)
            for (unsigned i = sTable.actors[a].first; i < sTable.actors[a].first + sTable.actors[a].count; i++)
                sTable.sprites[i].attr0 = (sTable.sprites[i].attr0 & ~0x300) | 0x200;
}

/* What of a frame's picture is not the Pokémon, but drawn together with it:
 * the pieces that do not touch it, those of some colours that reach its
 * outline (water and stars against white eyes), a box of it or all. */
enum { FX_LOOSE = 1, FX_OUTER = 2, FX_BOX = 4, FX_ALL = 8, FX_FLAT = 16, FX_SPORES = 32, FX_BRUSH = 64 };
#define FX_WATER (1 << 13 | 1 << 14) // Kyogre's foam
#define FX_WHIRL (1 << 9 | 1 << 12 | 1 << 14)

static const struct
{
    u8 boss, first, last, how;
    u16 colours;
    s8 x0, y0, x1, y1; // FX_BOX, from the sprite's anchor
} sBossEffects[] = {
    {NX_BOSS_VOLBEAT, 0, 16, FX_BRUSH, 0, 0, 0, 0, 0},
    {NX_BOSS_ILLUMISE, 0, 16, FX_BRUSH, 0, 0, 0, 0, 0},
    {NX_BOSS_EGG_SHROOMISH, 0, 0, FX_SPORES, 0, 0, 0, 0, 0},
    {NX_BOSS_KECLEON, 31, 31, FX_BOX, 1 << 1 | 1 << 7, 0, -2, 9, 10},
    {NX_BOSS_KECLEON, 38, 38, FX_BOX, 1 << 1 | 1 << 7, 25, -2, 34, 10},
    {NX_BOSS_KECLEON, 32, 44, FX_LOOSE, 0, 0, 0, 0, 0},
    {NX_BOSS_KECLEON, 52, 52, FX_BOX, 1 << 1, -36, 16, 68, 54}, // not the speck of a star over the flag
    {NX_BOSS_KECLEON, 61, 61, FX_BOX, 1 << 1, -36, 16, 68, 54},
    {NX_BOSS_KECLEON, 50, 53, FX_OUTER, 1 << 1, 0, 0, 0, 0}, // the stars: the model holds the flag
    {NX_BOSS_KECLEON, 59, 62, FX_OUTER, 1 << 1, 0, 0, 0, 0},
    {NX_BOSS_DUSKULL, 12, 13, FX_LOOSE, 0, 0, 0, 0, 0},
    {NX_BOSS_KYOGRE, 6, 10, FX_LOOSE, 0, 0, 0, 0, 0},
    {NX_BOSS_KYOGRE, 13, 13, FX_ALL | FX_FLAT, 0, 0, 0, 0, 0},
    {NX_BOSS_KYOGRE, 15, 22, FX_LOOSE | FX_OUTER, FX_WATER, 0, 0, 0, 0},
    {NX_BOSS_KYOGRE, 23, 25, FX_ALL, 0, 0, 0, 0, 0},
    {NX_BOSS_SPHEAL, 1, 2, FX_LOOSE | FX_OUTER, 1 << 8, 0, 0, 0, 0},
    {NX_BOSS_SPHEAL, 5, 5, FX_LOOSE, 0, 0, 0, 0, 0},
    {NX_BOSS_SPHEAL, 6, 9, FX_ALL, 0, 0, 0, 0, 0},
    {NX_BOSS_SPHEAL, 10, 10, FX_LOOSE | FX_OUTER, 1 << 8, 0, 0, 0, 0},
    {NX_BOSS_SPHEAL, 17, 17, FX_LOOSE | FX_OUTER, 1 << 8, 0, 0, 0, 0},
    {NX_BOSS_SPHEAL, 18, 19, FX_ALL, 0, 0, 0, 0, 0},
    {NX_BOSS_SPHEAL, 21, 21, FX_LOOSE, 0, 0, 0, 0, 0},
    {NX_BOSS_SPHEAL, 24, 25, FX_ALL, 0, 0, 0, 0, 0},
    {NX_BOSS_SPHEAL, 38, 38, FX_LOOSE, 0, 0, 0, 0, 0},
    {NX_BOSS_SEALEO, 0, 0, FX_LOOSE, 0, 0, 0, 0, 0},
    {NX_BOSS_WHISCASH, 2, 3, FX_OUTER, FX_WHIRL, 0, 0, 0, 0},
    {NX_BOSS_WHISCASH, 4, 4, FX_OUTER, FX_WHIRL, 0, 0, 0, 0},
    {NX_BOSS_WHISCASH, 5, 6, FX_LOOSE, 0, 0, 0, 0, 0},
};

enum { FX_SIDE = 160 };

/* Marks in keep the pieces of cells whose colour is in colours: those that
 * reach an empty cell (outer), or all but the largest (loose). */
static void KeepPieces(const u8 *cells, u8 *keep, u16 colours, bool8 loose)
{
    static u16 queue[FX_SIDE * FX_SIDE];
    static u8 qx[FX_SIDE * FX_SIDE], qy[FX_SIDE * FX_SIDE];
    static u8 seen[FX_SIDE * FX_SIDE];
    static const s8 kDx[8] = {-1, 1, 0, 0, -1, 1, -1, 1};
    static const s8 kDy[8] = {0, 0, -1, 1, -1, -1, 1, 1};
    const int nDirs = loose ? 8 : 4;
    unsigned largest = 0, largestAt = 0, count = 0;

    memset(seen, 0, sizeof(seen));
    for (int sy = 0; sy < FX_SIDE; sy++)
    {
        unsigned row = (unsigned)(sy * FX_SIDE);
        for (int sx = 0; sx < FX_SIDE; sx++)
        {
            unsigned start = row + (unsigned)sx;
            if (seen[start] || !cells[start] || !(colours & (1 << cells[start])))
                continue;
            unsigned from = count;
            bool8 outer = FALSE;
            seen[start] = 1;
            queue[count] = (u16)start;
            qx[count] = (u8)sx;
            qy[count] = (u8)sy;
            count++;
            for (unsigned i = from; i < count; i++)
            {
                int cx = qx[i], cy = qy[i];
                for (int d = 0; d < nDirs; d++)
                {
                    int x = cx + kDx[d], y = cy + kDy[d];
                    if ((unsigned)x >= FX_SIDE || (unsigned)y >= FX_SIDE)
                        continue;
                    unsigned next = (unsigned)(y * FX_SIDE + x);
                    u8 c = cells[next];
                    if (!c)
                    {
                        outer = TRUE;
                        continue;
                    }
                    if (!seen[next] && (colours & (1 << c)))
                    {
                        seen[next] = 1;
                        queue[count] = (u16)next;
                        qx[count] = (u8)x;
                        qy[count] = (u8)y;
                        count++;
                    }
                }
            }
            if (loose || outer)
                for (unsigned i = from; i < count; i++)
                    keep[queue[i]] = 1;
            if (loose && count - from > largest)
                largest = count - from, largestAt = from;
        }
    }
    if (loose)
        for (unsigned i = 0; i < largest; i++)
            keep[queue[largestAt + i]] = 0;
}

/* Holds what is left of a group's sprites in front of its model, at the
 * same place of the picture. */
static void BringForward(NxTableActor *actor)
{
    int foot = -128;
    for (unsigned i = actor->first; i < actor->first + (unsigned)actor->count; i++)
    {
        const NxTableSprite *sprite = &sTable.sprites[i];
        if ((sprite->attr0 & 0x300) != 0x200)
            foot = max(foot, sprite->y + sSpriteSize[sprite->attr0 >> 14][sprite->attr1 >> 14][1]);
    }
    actor->planeFoot = actor->y + foot;
    actor->planeLayer = 30;
}

static NxTableActor *GroupActor(const struct SpriteGroup *group)
{
    for (unsigned i = 0; i < sTable.actorCount; i++)
        if (sActorGroup[i] == group)
            return &sTable.actors[i];
    return NULL;
}

// The brush runs through the hands. Keep the bristles, handle and
// paint pot in local 48x48 sheet coordinates, before the OAM offsets.
static bool8 PainterTool(unsigned boss, unsigned frame, int x, int y, u8 colour)
{
    // Volbeat carries the pot below the shaft in flight. On the turn
    // the antennae cross the brush, then the handle reaches the floor.
    if (boss == NX_BOSS_VOLBEAT)
    {
        if (frame < 2)
            return (x < 16 && y >= 28) || (x >= 22 && x <= 32 && y >= 37)
                || (y >= 33 && y <= 38 && (colour >= 13 || colour == 10));
        if (frame >= 12 && frame <= 15)
        {
            if (x <= 12 && y >= 37)
                return TRUE;
            if (frame == 12)
                return x >= 33 && y <= 13;
            if (frame == 13)
                return x >= 18 && x <= 30 && y <= 10;
            return (x <= 13 && y >= 13 && y <= 23) || (x <= 19 && y >= 24 && colour >= 13);
        }
    }
    if (frame < 2)
        return (x < 16 && y >= 28) || (y >= 30 && y <= 34 + x / 10 && y >= 27 + x / 5);
    if (frame < 8)
    {
        static const u8 left[] = {36, 34, 34, 27, 20, 26};
        static const u8 bottom[] = {20, 19, 19, 14, 11, 12};
        return (x < 14 && y >= 26) || (x >= left[frame - 2] && y < bottom[frame - 2]);
    }
    if (frame == 16)
        return (x <= 20 && y >= 30) || (x < 24 && y >= 34 && y <= 37);
    if (x <= 12 && y >= 37)
        return TRUE;
    if (frame <= 11)
        return FALSE;
    if (frame == 12)
        return (y <= 12 && x >= 30) || (x + 2 * y >= 46 && x + 2 * y <= 55 && x < 35 && y < 22);
    if (frame == 13)
        return (y < 12 && x >= 17) || (x * 4 + y * 3 >= 104 && x * 4 + y * 3 <= 133 && y <= 32);
    return x < 13 && y >= 12 && y <= 36;
}

/* Takes a Pokémon's sprites off the table, but for the effects drawn in
 * this frame of it: these go to tiles no other sprite uses, as a reflection
 * may show the same ones. */
static void KeepEffects(const struct SpriteGroup *group, unsigned boss, unsigned frame)
{
    enum { TILE_COUNT = 1024 };
    static u8 vram[VRAM_SIZE];
    static u8 cells[FX_SIDE * FX_SIDE], keep[FX_SIDE * FX_SIDE];
    bool8 used[TILE_COUNT] = {FALSE};
    NxTableActor *actor = GroupActor(group);
    unsigned rule = 0, from = 1, i, k;

    while (rule < ARRAY_COUNT(sBossEffects)
           && !(sBossEffects[rule].boss == boss && sBossEffects[rule].first <= frame && frame <= sBossEffects[rule].last))
        rule++;
    if (actor == NULL || rule == ARRAY_COUNT(sBossEffects))
    {
        HideGroup(group);
        return;
    }
    if (sBossEffects[rule].how & FX_FLAT)
        actor->kind = NX_ACTOR_FLAT;

    // The group's picture, the first sprites on top; its anchor in the middle.
    memset(cells, 0, sizeof(cells));
    memset(keep, 0, sizeof(keep));
    for (int s = actor->count - 1; s >= 0; s--)
    {
        const NxTableSprite *sprite = &sTable.sprites[actor->first + s];
        int w = sSpriteSize[sprite->attr0 >> 14][sprite->attr1 >> 14][0], h = sSpriteSize[sprite->attr0 >> 14][sprite->attr1 >> 14][1];
        const u8 *tiles = sBoardFrame.vram + (OBJ_VRAM0 - VRAM) + (sprite->attr2 & 1023) * TILE_SIZE_4BPP;
        if ((sprite->attr0 & 0x300) == 0x200)
            continue;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                int u = sprite->attr1 & 0x1000 ? w - 1 - x : x, v = sprite->attr1 & 0x2000 ? h - 1 - y : y;
                int cx = sprite->x + x + FX_SIDE / 2, cy = sprite->y + y + FX_SIDE / 2;
                u8 colour = tiles[(v / 8 * (w / 8) + u / 8) * TILE_SIZE_4BPP + v % 8 * 4 + u % 8 / 2] >> (u % 2 * 4) & 15;
                if (colour && cx >= 0 && cy >= 0 && cx < FX_SIDE && cy < FX_SIDE)
                {
                    cells[cy * FX_SIDE + cx] = colour;
                    if ((sBossEffects[rule].how & FX_BRUSH) && PainterTool(boss, frame, sprite->x + x, sprite->y + y + 8, colour))
                        keep[cy * FX_SIDE + cx] = 1;
                    // Each bumper owns a separate puff above its cap.
                    if ((sBossEffects[rule].how & FX_SPORES) && y < 10 && actor->tilePose[s] >= 2)
                        keep[cy * FX_SIDE + cx] = 1;
                }
            }
    }
    // The original face hides the middle of the shaft. Continue it
    // behind the model, between the paint pot and each rotating tip.
    bool8 turning = boss == NX_BOSS_VOLBEAT && (frame == 12 || frame == 13);
    if ((sBossEffects[rule].how & FX_BRUSH) && ((frame >= 2 && frame <= 7) || turning))
    {
        // Ferrule (x, y) and handle x at y = 32, in sheet pixels.
        static const u8 shaft[][3] = {
            {39, 16, 11}, {37, 15, 11}, {36, 14, 11}, {31, 10, 11}, {27, 8, 11}, {29, 9, 11},
            {34, 10, 12}, {21, 10, 11}, // Volbeat turns to face the player
        };
        const u8 *line = shaft[turning ? frame - 12 + 6 : frame - 2];
        int x = line[0], y = line[1], endX = line[2];
        for (int step = 0; step < 32; step++)
        {
            int u = x + (endX - x) * step / 32, v = y + (32 - y) * step / 32;
            for (int dx = -1; dx <= 1; dx++)
            {
                unsigned at = (v - 8 + FX_SIDE / 2) * FX_SIDE + u + dx + FX_SIDE / 2;
                cells[at] = dx == 0 ? 13 : 10;
                keep[at] = 1;
            }
        }
    }
    if (sBossEffects[rule].how & FX_ALL)
        memset(keep, 1, sizeof(keep));
    if (sBossEffects[rule].how & FX_LOOSE)
        KeepPieces(cells, keep, 0xFFFE, TRUE);
    if (sBossEffects[rule].how & FX_OUTER)
        KeepPieces(cells, keep, sBossEffects[rule].colours, FALSE);
    if (sBossEffects[rule].how & FX_BOX)
        for (int y = sBossEffects[rule].y0; y < sBossEffects[rule].y1; y++)
            for (int x = sBossEffects[rule].x0; x < sBossEffects[rule].x1; x++)
            {
                unsigned at = (y + FX_SIDE / 2) * FX_SIDE + x + FX_SIDE / 2;
                if (sBossEffects[rule].colours & (1 << cells[at]))
                    keep[at] = 1;
            }

    for (i = 0; i < sTable.spriteCount; i++)
        if ((i < actor->first || i >= actor->first + actor->count) && (sTable.sprites[i].attr0 & 0x300) != 0x200)
            for (k = SpriteTiles(sTable.sprites[i].attr0, sTable.sprites[i].attr1); k-- > 0;)
                used[((sTable.sprites[i].attr2 & 1023) + k) % TILE_COUNT] = TRUE;
    for (i = 0; i < 128; i++)
    {
        const u16 *oam = sBoardFrame.oam + i * 4;
        if (sBoardFrame.screenSprite[i] && (oam[0] & 0x300) != 0x200)
            for (k = SpriteTiles(oam[0], oam[1]); k-- > 0;)
                used[((oam[2] & 1023) + k) % TILE_COUNT] = TRUE;
    }
    if (sBoardFrame.vram != vram)
        memcpy(vram, sBoardFrame.vram, sizeof(vram));
    u8 (*obj)[TILE_SIZE_4BPP] = (void *)(vram + (OBJ_VRAM0 - VRAM));
    for (unsigned s = actor->first; s < actor->first + (unsigned)actor->count; s++)
    {
        NxTableSprite *sprite = &sTable.sprites[s];
        int w = sSpriteSize[sprite->attr0 >> 14][sprite->attr1 >> 14][0], h = sSpriteSize[sprite->attr0 >> 14][sprite->attr1 >> 14][1];
        unsigned count = SpriteTiles(sprite->attr0, sprite->attr1), run = 0;
        u8 drawn[64][TILE_SIZE_4BPP] = {{0}};
        bool8 any = FALSE;
        if ((sprite->attr0 & 0x300) == 0x200)
            continue;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                int cx = sprite->x + x + FX_SIDE / 2, cy = sprite->y + y + FX_SIDE / 2;
                if (cx < 0 || cy < 0 || cx >= FX_SIDE || cy >= FX_SIDE || !keep[cy * FX_SIDE + cx] || !cells[cy * FX_SIDE + cx])
                    continue;
                int u = sprite->attr1 & 0x1000 ? w - 1 - x : x, v = sprite->attr1 & 0x2000 ? h - 1 - y : y;
                drawn[v / 8 * (w / 8) + u / 8][v % 8 * 4 + u % 8 / 2] |= cells[cy * FX_SIDE + cx] << (u % 2 * 4);
                keep[cy * FX_SIDE + cx] = 0; // once, though two sprites overlap there
                any = TRUE;
            }
        for (; any && from < TILE_COUNT && run < count; from++)
            run = used[from] ? 0 : run + 1;
        if (!any || run < count)
        {
            sprite->attr0 = (sprite->attr0 & ~0x300) | 0x200;
            continue;
        }
        memcpy(obj[from - count], drawn, count * TILE_SIZE_4BPP);
        for (k = from - count; k < from; k++)
            used[k] = TRUE;
        sprite->attr2 = (sprite->attr2 & 0xFC00) | (from - count);
    }
    if (!(sBossEffects[rule].how & FX_FLAT))
        BringForward(actor);
    sBoardFrame.vram = vram;
}

/* Groudon's rocks and rings of fire are sprites of their own. */
static void KeepGroudonEffects(const struct SpriteGroup *group)
{
    for (unsigned a = 0; a < sTable.actorCount; a++)
    {
        if (sActorGroup[a] != group)
            continue;
        for (unsigned i = sTable.actors[a].first; i < sTable.actors[a].first + sTable.actors[a].count; i++)
        {
            unsigned tile = sTable.sprites[i].attr2 & 1023;
            if (!((tile >= 575 && tile < 599) || tile == 643 || (tile >= 681 && tile < 703)))
                sTable.sprites[i].attr0 = (sTable.sprites[i].attr0 & ~0x300) | 0x200;
        }
        BringForward(&sTable.actors[a]);
    }
}

static void FillKecleon(const struct PinballGame *game)
{
    const struct SpriteGroup *group = &gMain.spriteGroups[gKecleonSpriteGroupOrderMap[23]];
    const u16 *frame = gKecleonAnimFramesetTable[game->bossFramesetIndex];

    if (!group->active || !NxTable_HasBoss(NX_BOSS_KECLEON))
        return;
    NxTableBoss *boss = AddBoss(NX_BOSS_KECLEON, 0, frame[0], frame[1], GroupX(group), GroupY(group));
    if (boss != NULL)
    {
        PaletteTint(boss, GroupBank(group), PAL_IX_2);
        // His camouflage blends him with the board. With the Scope his
        // sprites (semi-transparent) take the lens's 7/16 blend: behind the
        // lens's lines he shows whole under them, which the lens drawn over
        // him gives; while it comes in or goes, at 7/16, or hidden
        // (kecleonTargetVisible).
        boss->fade = 1 - game->kecleonCamoStrength / 16.f;
        if (game->kecleonFrameTimer > 0)
            boss->fade = game->kecleonFrameTimer > 7 ? 1 : game->kecleonCamoStrength <= 15 ? 7 / 16.f : 0;
    }
    KeepEffects(group, NX_BOSS_KECLEON, frame[0]);
}

static void FillDusclops(const struct PinballGame *game)
{
    const struct SpriteGroup *group = &gMain.spriteGroups[SG_DUSCLOPS_ENTITY];

    for (unsigned i = 0; i < 3 && NxTable_HasBoss(NX_BOSS_DUSKULL); i++)
    {
        const struct SpriteGroup *minion = &gMain.spriteGroups[SG_DUSKULL_ENTITY_BASE + i];
        if (!minion->active)
            continue;
        if (game->minionDrawInFrame[i])
        {
            const u16 *frame = DuskullFramesetData[game->minionFramesetIx[i]];
            bool8 dying = game->minionSpriteVariant[i] == 6;
            NxTableBoss *boss = AddBoss(NX_BOSS_DUSKULL, i, game->minionOamIx[i], frame[1],
                                        game->minionLogicPosition[i].x / 10 + 108, game->minionLogicPosition[i].y / 10 + 28);
            if (boss != NULL && dying)
            {
                // Squashed, then drawn out to nothing (the sprite's matrix).
                int t = game->minionDeathTimer[i];
                float wide = 256.f / (t <= 6 ? t * 0x80 / 6 + 0x100 : (24 - t) * 0x170 / 18 + 0x10);
                float tall = 256.f / (t <= 6 ? (6 - t) * 0x80 / 6 + 0x80 : (t - 6) * 0x1C0 / 18 + 0x80);
                boss->size = wide > 4 ? 4 : wide;
                boss->flat = tall / boss->size;
                boss->fade = t < 12 ? 1 : t < 24 ? (24 - t) / 12.f : 0;
            }
        }
        KeepEffects(minion, NX_BOSS_DUSKULL, game->minionOamIx[i]);
    }
    if (!group->active || !NxTable_HasBoss(NX_BOSS_DUSCLOPS))
        return;
    if (game->bossEntityState == DUSCLOPS_ENTITY_STATE_INIT)
    {
        // Not out of nothing yet: its first tick sets how far.
        HideGroup(group);
        HideGroup(&gMain.spriteGroups[SG_DUSCLOPS_PHASING_FX]);
        return;
    }
    // The frame is the tiles', loaded this tick: the game keeps no index.
    static unsigned shown;
    const u8 *tiles = VRAM_ + (OBJ_VRAM_ADDR_DUSCLOPS_TILES - VRAM); // before MaskDusclops
    if (memcmp(tiles, gDusclopsBoardDusclops_Gfx[shown], sizeof(gDusclopsBoardDusclops_Gfx[0])) != 0)
        for (unsigned i = 0; i < 16; i++)
            if (memcmp(tiles, gDusclopsBoardDusclops_Gfx[i], sizeof(gDusclopsBoardDusclops_Gfx[0])) == 0)
            {
                shown = i;
                break;
            }
    NxTableBoss *boss = AddBoss(NX_BOSS_DUSCLOPS, 0, shown, 15, GroupX(group), GroupY(group));
    if (boss != NULL)
    {
        PaletteTint(boss, GroupBank(group), PAL_IX_3);
        // Coming out of nothing and back: bossAnimLoopCount 184 .. 0.
        if (gMain.spriteGroups[SG_DUSCLOPS_PHASING_FX].active)
            boss->fade = 1 - game->bossAnimLoopCount / 184.f;
    }
    HideGroup(group);
    HideGroup(&gMain.spriteGroups[SG_DUSCLOPS_PHASING_FX]);
}

/* The legendaries: their capture's flash hides them at the end. */
static void FillLegendary(NxTableBoss *boss, const struct SpriteGroup *group, unsigned usual)
{
    if (boss == NULL)
        return;
    if (gCurrentPinballGame->legendaryFlashState > 9)
        boss->fade = 0;
    else
        PaletteTint(boss, GroupBank(group), usual);
}

static void FillKyogre(const struct PinballGame *game)
{
    const struct SpriteGroup *group = &gMain.spriteGroups[SG_KYOGRE_ENTITY];
    const u16 *frame = gKyogreAnimFramesetTable[game->bossFramesetIndex];

    if (!group->active || !NxTable_HasBoss(NX_BOSS_KYOGRE))
        return;
    NxTableBoss *boss = AddBoss(NX_BOSS_KYOGRE, 0, frame[2], frame[1], GroupX(group), GroupY(group));
    FillLegendary(boss, group, PAL_IX_15);
    if (boss != NULL) // going under, its body darkens through the water
        boss->drowned = frame[2] == 3 || frame[2] == 4 ? 1 : frame[2] == 5 ? .55f : 0;
    KeepEffects(group, NX_BOSS_KYOGRE, frame[2]);
    // The breach foam is part of the body tiles, separate from the
    // warning bubbles. Keep the masked tiles for the sprite fallback.
    NxTableActor *foam = GroupActor(group);
    if (foam && frame[2] >= 15 && frame[2] <= 25)
    {
        foam->kind = NX_FX_BREACH;
        foam->tilePose[0] = (frame[2] - 15)*8 + game->bossFrameTimer;
    }
}

static void FillGroudon(const struct PinballGame *game)
{
    const struct SpriteGroup *group = &gMain.spriteGroups[SG_GROUDON_ENTITY];
    const u16 *frame = gGroudonAnimFramesetTable[game->bossFramesetIndex];

    if (!group->active || !NxTable_HasBoss(NX_BOSS_GROUDON))
        return;
    KeepGroudonEffects(group);
    // The fire it stands behind.
    for (unsigned a = 0; a < sTable.actorCount; a++)
        if (sActorGroup[a] >= &gMain.spriteGroups[SG_GROUDON_FILE_PILLAR_BASE]
            && sActorGroup[a] < &gMain.spriteGroups[SG_GROUDON_FILE_PILLAR_BASE + 4])
            BringForward(&sTable.actors[a]);
    // It waits out of the GBA's screen, then drops onto its place; here
    // from the sky, out of a view that shows more.
    bool8 entry = game->bossFramesetIndex == 22 && game->bossPositionY < 0;
    if (entry && game->bossDropVelocity == 0)
        return;
    // Not the group's place, clamped to the GBA's screen.
    NxTableBoss *boss = AddBoss(NX_BOSS_GROUDON, 0, frame[0], frame[1], game->bossPositionX / 10 + 100,
                                84 + (entry ? 0 : game->bossPositionY / 10));
    FillLegendary(boss, group, PAL_IX_15);
    if (boss != NULL && entry)
        boss->z = game->bossPositionY * -.25f;
}

static void FillRayquaza(const struct PinballGame *game)
{
    enum { COIL = 0, FLY_UP = 10, FLY_DOWN, FLY_RIGHT, FLY_LEFT };
    static const struct { u8 group, frame; } flights[] = {
        {SG_RAYQUAZA_ENTITY_BACKGROUND_FLY_UP, FLY_UP}, {SG_RAYQUAZA_ENTITY_BACKGROUND_FLY_DOWN, FLY_DOWN},
        {SG_RAYQUAZA_ENTITY_FLYBY_RIGHT, FLY_RIGHT}, {SG_RAYQUAZA_ENTITY_FLYBY_LEFT, FLY_LEFT}};
    const struct SpriteGroup *group = &gMain.spriteGroups[SG_RAYQUAZA_ENTITY_BOUNCING];

    if (!NxTable_HasBoss(NX_BOSS_RAYQUAZA))
        return;
    if (group->active)
    {
        const u16 *frame = gRayquazaAnimFramesetTable[game->bossFramesetIndex];
        unsigned tiles = game->captureSequenceTimer == 21 ? 8 : game->captureSequenceTimer == 22 ? 9
                         : game->legendaryFlashState == 1 || game->legendaryFlashState == 3 ? 2 : frame[2];
        NxTableBoss *boss = AddBoss(NX_BOSS_RAYQUAZA, 0, COIL + tiles, frame[1], game->bossPositionX / 10 + 88,
                                    game->bossPositionY / 10 + 78);
        FillLegendary(boss, group, PAL_IX_15);
        if (boss != NULL)
            // It hovers: the sprite's own offset, up the screen, is its height.
            boss->z = -(s8)(gRayquazaMainBodyOamData[frame[0]][0] & 0xFF) / .743f;
        if (boss != NULL && game->bossPositionY < 0)
            // Between its attacks the GBA keeps it above its screen; here
            // there is more sky to see, so it climbs on out of it.
            boss->z -= game->bossPositionY * .45f;
        HideGroup(group);
        HideGroup(&gMain.spriteGroups[SG_RAYQUAZA_ENTITY_ROAR_HEAD_EXTENSION]);
    }
    for (unsigned i = 0; i < ARRAY_COUNT(flights); i++)
    {
        group = &gMain.spriteGroups[flights[i].group];
        if (!group->active)
            continue;
        HideGroup(group);
        if (game->bossEntityState == RAYQUAZA_ENTITY_STATE_FINISHED)
            continue; // the GBA parks it under its screen
        NxTableBoss *boss = AddBoss(NX_BOSS_RAYQUAZA, 1, flights[i].frame, 15, GroupX(group), GroupY(group));
        if (boss != NULL && flights[i].frame <= FLY_DOWN)
        {
            // In the sky behind the tower: up the GBA's picture is height
            // here, and the far parapet hides what is under it.
            boss->z = (2 - boss->y) / .743f;
            boss->y = -24;
        }
        if (boss != NULL)
            boss->noShadow = TRUE;
    }
}

/* Ruby uses Spheal's gWhiscash_Gfx poses and splashes. The GBA group
 * can be inactive when the ball is low, so take the anchor (including
 * recoil and angry shake) from the whole-board pass. */
static void FillRubyWhiscash(const struct PinballGame *game)
{
    if (!game->shouldProcessWhiscash || !NxTable_HasBoss(NX_BOSS_WHISCASH))
        return;
    const struct SpriteGroup *group = &gMain.spriteGroups[SG_RUBY_WHISCASH];
    const NxTableActor *actor = GroupActor(group);
    if (actor == NULL)
        return;

    const s16 *frame = gWhiscashFramesetData[game->whiscashFrameIx];
    NxTableBoss *boss = AddBoss(NX_BOSS_WHISCASH, 0, frame[0], frame[1], actor->x, actor->y);
    if (boss == NULL)
        return;
    // On the way down, lower the whiskers during the last whirlpool
    // (4). Otherwise they linger above the water well into the blank (10).
    if (frame[0] == 4 && gWhiscashFramesetData[game->whiscashFrameIx + 1][0] == 10)
        boss->z = -26.f * game->whiscashStateTimer / (frame[1] + 1);
    KeepEffects(group, NX_BOSS_WHISCASH, frame[0]);
}

/* Sapphire uses the same last four frames as Spheal, flipped only
 * during the swoop. The takeoff moves all four tiles within the group
 * before the game starts moving the group itself. */
static void FillSapphirePelipper(const struct PinballGame *game)
{
    // The drop is above the shop and rails. Use the original arc as
    // height over the landing row until physics takes over, even after
    // Pelipper has left the board and in sprite mode.
    if (game->pelipperState == PELIPPER_STATE_SWOOP && game->ballPhysicsState == BALL_PHYSICS_MANUAL
        && !sTable.ball.hidden && sTable.ball.y < 91)
    {
        sTable.ball.z = 91 - sTable.ball.y;
        sTable.ball.y = 91;
        sTable.ball.layer = 0;
    }

    const struct SpriteGroup *group = &gMain.spriteGroups[SG_SAPPHIRE_PELIPPER];
    const NxTableActor *actor = GroupActor(group);
    if (!actor || !actor->count || !NxTable_HasBoss(NX_BOSS_PELIPPER))
        return;

    // Older packs map all the pond frames to Spheal's first pose.
    const NxBossModel *model = NxBossModelFor(NX_BOSS_PELIPPER);
    if (!model || model->frameCount < 17 || model->frames[4].pose == model->frames[5].pose)
        return;

    const NxTableSprite *first = &sTable.sprites[actor->first];
    unsigned frame = RubyTilePose(VRAM_ + (OBJ_VRAM_ADDR_PELIPPER_ENTITY_TILES - VRAM),
                                  gPelipper_Gfx[0], SIZE_OF_PELIPPER_ENTTIY_TILES, 17);
    // The whole-board replay can reach the closed beak one tick
    // before the real ball disappears.
    if (frame == 5 && !game->ball->ballHidden)
        frame = 4;
    unsigned ticks = game->pelipperState == PELIPPER_STATE_WATCHING_RAMP ? 9 : 5;
    float x = actor->x, y = actor->y;
    // Only the takeoff has negative offsets. Near the left edge the
    // first surviving piece can instead be the right half at x = 32.
    if (frame >= 9 && frame <= 12 && first->x < 0)
    {
        x += first->x;
        y += first->y;
    }
    NxTableBoss *boss = AddBoss(NX_BOSS_PELIPPER, 0, frame, ticks, x, y);
    if (!boss)
        return;
    // Clear the leaves at the back of the pond.
    boss->y -= 5;
    boss->z = 4;
    // Carry the flight above the raised scenery, settling at the pond.
    float flight = y < 50 ? 60 : y < 110 ? 110 - y : 0;
    boss->z += flight * .65f;
    boss->y += flight * .75f;
    boss->mirror = (first->attr1 & 0x1000) != 0;
    HideGroup(group);
}

static void FillSpheal(const struct PinballGame *game)
{
    for (unsigned i = 0; i < 2 && NxTable_HasBoss(NX_BOSS_SPHEAL); i++)
    {
        const struct SpriteGroup *group = &gMain.spriteGroups[SG_SPHEAL_ENTITY_BASE + i];
        if (!group->active)
            continue;
        unsigned frame = game->sphealFramesetIndex[i];
        float x = GroupX(group) + 12 + game->sphealOamXOffset[i], y = GroupY(group) + game->sphealOamYOffset[i];
        NxTableBoss *boss = AddBoss(NX_BOSS_SPHEAL, i, frame, gSphealFramesetData[frame][1], x, y);
        if (boss != NULL)
        {
            float lift = BasketLift(game->knockdownPhase[i], y + 14);
            boss->mirror = game->sphealMovementDirection[i] == SPHEAL_MOVING_LEFT;
            boss->y += lift;
            boss->z = lift > 0 ? lift + 5 : 0;
        }
        KeepEffects(group, NX_BOSS_SPHEAL, frame);
    }
    for (unsigned i = 0; i < 2 && NxTable_HasBoss(NX_BOSS_SEALEO); i++)
    {
        const struct SpriteGroup *group = &gMain.spriteGroups[SG_SPHEAL_LEFT_SEALEO_ENTITY + i];
        if (!group->active)
            continue;
        const u16 *frame = gSealeoFramesetData[game->minionFramesetIx[i]];
        NxTableBoss *boss = AddBoss(NX_BOSS_SEALEO, i, game->sealeoStunnedTimer[i] > 0 ? 0 : frame[0], frame[1],
                                    i ? 140 : 100, 94);
        if (boss != NULL)
            boss->mirror = (((const u16 *)gOamBuffer)[group->oam[0].oamId * 4 + 1] & 0x1000) != 0;
        KeepEffects(group, NX_BOSS_SEALEO, game->sealeoStunnedTimer[i] > 0 ? 0 : frame[0]);
    }
    const struct SpriteGroup *group = &gMain.spriteGroups[SG_SPHEAL_WHISCASH_ENTITY];
    if (group->active && NxTable_HasBoss(NX_BOSS_WHISCASH))
    {
        const u16 *frame = gSphealWhiscashAnimFrameset[game->deliveryAnimFrameIndex];
        AddBoss(NX_BOSS_WHISCASH, 0, frame[0], frame[1], GroupX(group), GroupY(group));
        KeepEffects(group, NX_BOSS_WHISCASH, frame[0]);
    }
    group = &gMain.spriteGroups[SG_SPHEAL_PELIPPER_ENTITY];
    if (group->active && NxTable_HasBoss(NX_BOSS_PELIPPER))
    {
        AddBoss(NX_BOSS_PELIPPER, 0, game->deliveryAnimFrameIndex, 6, GroupX(group), GroupY(group));
        HideGroup(group);
    }
}

/* Latios (Ruby) or Latias (Sapphire) bringing the saved ball back, over the
 * table with the ball in its hands (BallSaverAnimation). */
static void FillBallSaver(const struct PinballGame *game)
{
    enum { CARRY, BEAT, DIVE, AWAY, HOVER = 24 };
    unsigned kind = gMain.selectedField == FIELD_RUBY ? NX_BOSS_LATIOS : NX_BOSS_LATIAS;
    int timer = gMain.animationTimer;

    if (!(gMain.modeChangeFlags & MODE_CHANGE_BALL_SAVER) || timer <= 0 || timer > 203 || !NxTable_HasBoss(kind))
        return;
    HideGroup(&gMain.spriteGroups[SG_BALL_SAVE_LATI]);
    HideGroup(&gMain.spriteGroups[SG_BALL_SAVE_LATI_ARM]);
    // Down the screen is down the board, up the screen is height.
    // From the ball, which the GBA places on the board and the sprite on the
    // screen, with the camera at its lower right.
    float x = 40 + game->ballSaverPosX / 100.f, y = 292 + game->ballSaverSlideY, z = HOVER;
    float down = game->ballSaverPosY / 100.f;
    unsigned frame = timer > 70 ? (timer / 24 & 1 ? BEAT : CARRY) : timer > 55 ? DIVE : AWAY;
    if (timer <= 70 && down < 0)
        z -= down / .743f;
    else
        y += down;
    NxTableBoss *boss = AddBoss(kind, 0, frame, timer > 70 ? 24 : 14, x, y + HOVER);
    if (boss == NULL)
        return;
    boss->z = z;
    // Towards the camera, as its sprite grows, once its hands have let go.
    boss->size = timer < 55 ? 1 + (55 - timer) / 55.f : 1;
    boss->fade = timer > 195 ? (203 - timer) / 8.f : timer < 10 ? timer / 10.f : 1;
    // The ball is between its hands, which its poses keep about the ball's
    // place (assets/boss), then falls to the launcher.
    float held = timer > 55 ? 1 : timer > 32 ? (timer - 32) / 23.f : 0;
    sTable.ball.z = HOVER * held;
    sTable.ball.y += HOVER * held;
    sTable.ball.layer = 0; // not on the ramp it drained from
    if (gNxSettings.pokemon3d)
        RiseFromDrain(timer);
}

extern u8 gHatchedWalkerAnimTileBuffer[15][SIZE_OF_VRAM_HATCH_MON_ENTITY_TILES];
extern const s16 gEggHatchAnimData[14][3];

static unsigned Hatchling(u16 species)
{
    static const struct { u16 species; u8 boss; } kEggs[] = {
        {SPECIES_WURMPLE, NX_BOSS_EGG_WURMPLE}, {SPECIES_LOTAD, NX_BOSS_EGG_LOTAD},
        {SPECIES_SEEDOT, NX_BOSS_EGG_SEEDOT}, {SPECIES_RALTS, NX_BOSS_EGG_RALTS},
        {SPECIES_SURSKIT, NX_BOSS_EGG_SURSKIT}, {SPECIES_SHROOMISH, NX_BOSS_EGG_SHROOMISH},
        {SPECIES_WHISMUR, NX_BOSS_EGG_WHISMUR}, {SPECIES_AZURILL, NX_BOSS_EGG_AZURILL},
        {SPECIES_SKITTY, NX_BOSS_EGG_SKITTY}, {SPECIES_ZUBAT, NX_BOSS_EGG_ZUBAT}, {SPECIES_ARON, NX_BOSS_EGG_ARON},
        {SPECIES_PLUSLE, NX_BOSS_EGG_PLUSLE}, {SPECIES_MINUN, NX_BOSS_EGG_MINUN},
        {SPECIES_ODDISH, NX_BOSS_EGG_ODDISH}, {SPECIES_GULPIN, NX_BOSS_EGG_GULPIN},
        {SPECIES_SPOINK, NX_BOSS_EGG_SPOINK}, {SPECIES_SANDSHREW, NX_BOSS_EGG_SANDSHREW},
        {SPECIES_SPINDA, NX_BOSS_EGG_SPINDA}, {SPECIES_TRAPINCH, NX_BOSS_EGG_TRAPINCH},
        {SPECIES_IGGLYBUFF, NX_BOSS_EGG_IGGLYBUFF}, {SPECIES_SHUPPET, NX_BOSS_EGG_SHUPPET},
        {SPECIES_CHIMECHO, NX_BOSS_EGG_CHIMECHO}, {SPECIES_PICHU, NX_BOSS_EGG_PICHU},
        {SPECIES_WYNAUT, NX_BOSS_EGG_WYNAUT}, {SPECIES_NATU, NX_BOSS_EGG_NATU},
        {SPECIES_PHANPY, NX_BOSS_EGG_PHANPY}, {SPECIES_SNORUNT, NX_BOSS_EGG_SNORUNT},
        {SPECIES_SPHEAL, NX_BOSS_EGG_SPHEAL}, {SPECIES_CORSOLA, NX_BOSS_EGG_CORSOLA},
        {SPECIES_CHINCHOU, NX_BOSS_EGG_CHINCHOU}, {SPECIES_HORSEA, NX_BOSS_EGG_HORSEA},
        {SPECIES_BAGON, NX_BOSS_EGG_BAGON},
    };

    for (unsigned i = 0; i < ARRAY_COUNT(kEggs); i++)
        if (kEggs[i].species == species)
            return kEggs[i].boss;
    return NX_BOSS_COUNT;
}

/* The Pokémon out of the egg (UpdateEggMode): its cry and its hops where the
 * egg was, the way down to the floor, its walk over the board and the ball.
 * The model's frames are the fifteen of its sprite. */
static void FillHatchling(const struct PinballGame *game)
{
    const struct SpriteGroup *group = gMain.fieldSpriteGroups[FIELD_SG_HATCH_MON_ENTITY];
    unsigned kind, state = game->boardSubState;

    if (game->boardState != MAIN_BOARD_STATE_EGG_HATCH_MODE || !group->active
        || state < EGG_HATCH_SUBSTATE_SETUP_WANDERING || state > EGG_HATCH_SUBSTATE_CATCH_ANIMATION
        || (kind = Hatchling(game->currentSpecies)) == NX_BOSS_COUNT || !NxTable_HasBoss(kind))
        return;
    HideGroup(group);
    unsigned frame = RubyTilePose(VRAM_ + (OBJ_VRAM_ADDR_HATCH_MON_ENTITY_TILES - VRAM),
                                  gHatchedWalkerAnimTileBuffer[0], SIZE_OF_VRAM_HATCH_MON_ENTITY_TILES, 15);
    unsigned step = game->creatureWaypointIndex;
    bool8 tube = state == EGG_HATCH_SUBSTATE_SAPPHIRE_RAMP_SLIDE && game->waypointSubTimer > 240;
    // Another slot after the machine: it does not cross the wall to the tube.
    NxTableBoss *boss = AddBoss(kind, state == EGG_HATCH_SUBSTATE_SETUP_WANDERING
                                || (state == EGG_HATCH_SUBSTATE_SAPPHIRE_RAMP_SLIDE && !tube) ? 0 : gMain.selectedField,
                                frame, state == EGG_HATCH_SUBSTATE_SETUP_WANDERING ? gEggHatchAnimData[step][1] : 8,
                                game->walkMonXPos / 10.f, game->walkMonYPos / 10.f);
    if (boss == NULL)
        return;
    if (state == EGG_HATCH_SUBSTATE_SETUP_WANDERING)
    {
        // A hop is in its sprite's place; the leap off Ruby's nest (step 12),
        // in the walker's: what it is above the straight way down.
        s8 hop = group->baseY - gOamBuffer[group->oam[0].oamId].y;
        float way = step == 12 ? (750 - game->walkMonXPos) / 272.f : step > 12;
        boss->support = NX_SUPPORT_EGG;
        boss->raised = 1 - way;
        boss->z = max(hop, 0);
        if (step >= 12)
        {
            float line = 104 + 17 * way;
            boss->z += line - boss->y;
            boss->y = line;
        }
    }
    else if (state == EGG_HATCH_SUBSTATE_SAPPHIRE_RAMP_SLIDE && !tube)
    {
        // Down with the elevator, into the machine.
        boss->support = NX_SUPPORT_EGG;
        boss->raised = 1;
        boss->z = (30 - boss->y) * .8f;
        boss->y = 30;
    }
    else if (tube && step < 4)
        boss->support = NX_SUPPORT_RAMP;
    else if (state == EGG_HATCH_SUBSTATE_CATCH_ANIMATION)
    {
        // As the wild ones': five six-frame beam phases, red and pale.
        int phase = game->captureSequenceTimer;
        unsigned tick = phase >= 18 && phase <= 22 ? (phase - 18) * 6 + game->captureSequenceFrame + 1 : 0;
        static const float kBeam[2][3] = {{1.8f, .49f, .55f}, {1.9f, 1.95f, 2.1f}};
        boss->taken = tick / 30.f;
        if (tick)
            memcpy(boss->tint, kBeam[(tick > 6 && tick <= 12) || tick > 24], sizeof(boss->tint));
    }
}

/* The egg has its own group. Anchor the talons to its centre in the
 * cave plane until AnimateAerodactylEggDelivery releases it at tick 78. */
static void FillAerodactyl(const struct PinballGame *game)
{
    if (game->activeFxType != FX_AERODACTYL_EGG_DELIVERY || !NxTable_HasBoss(NX_BOSS_AERODACTYL))
        return;

    unsigned tick = game->eggDropTimer;
    unsigned pose = tick ? ((tick - 1) % 56) / 8 : 0;
    enum { RELEASE = 78, DROP = 5 };
    NxTableActor *egg = GroupActor(&gMain.spriteGroups[SG_RUBY_HATCH_EGG]);
    // The still egg's centre is 27 above its anchor. After release,
    // follow the flight instead, using the first wing pose's offsets.
    float x = egg && tick < RELEASE ? egg->x : game->eggDeliveryX / 20 + 46;
    float y = egg && tick < RELEASE ? egg->y - 27 : game->eggDeliveryY / 20 + 25;
    NxTableBoss *boss = AddBoss(NX_BOSS_AERODACTYL, 0, pose, 7, x, y - 13);
    if (boss == NULL)
        return;
    boss->support = NX_SUPPORT_EGG;
    boss->raised = 1;
    // The full board extends past the GBA viewport. Climb clear of its
    // left rail before the game removes the flyer at the end of the arc.
    if (tick > 106)
        boss->z = .18f * (tick - 106) * (tick - 106);
    // Give the claws six pixels of clearance above the nest. The game
    // switches the egg to the nest on release. Settle that height only.
    if (egg && tick < RELEASE + DROP)
    {
        float t = tick < RELEASE ? 0 : (tick - RELEASE + 1) / (float)DROP;
        egg->y -= 6 * (1 - t * t);
    }
    HideGroup(&gMain.spriteGroups[SG_RUBY_AERODACTLY_EGG_DELIVERY]);
}

extern const u16 gPikaSaverFrameData[][2], gTotodileEggDeliveryCutsceneFramesets[][6][3];

/* The delivery group has a fixed origin. Its six OAM records move the
 * climber, the rope and the egg independently. The timer repeats picture
 * 3 and skips 31, so use the same picture lookup as the game. */
static void FillTotodile(const struct PinballGame *game)
{
    if (game->activeFxType != FX_TOTODILE_EGG_DELIVERY)
        return;

    // The last two pictures still contain the egg after the game restores
    // the hatch group. They overlap on GBA but sit in different planes here.
    const struct SpriteGroup *group = &gMain.spriteGroups[SG_RUBY_TOTODILE_EGG_DELIVERY];
    if (!NxTable_HasBoss(NX_BOSS_TOTODILE))
    {
        if (game->totodileDeliveryFrame >= 39 && GroupActor(group))
            HideGroup(&gMain.spriteGroups[SG_RUBY_HATCH_EGG]);
        return;
    }

    unsigned frame = gPikaSaverFrameData[game->totodileDeliveryFrame][0];
    const u16 (*oam)[3] = gTotodileEggDeliveryCutsceneFramesets[frame];
    int x = game->eggDeliveryX / 20, y = game->eggDeliveryY / 20;
    bool8 carrying = frame >= 6 && frame <= 11;
    bool8 climbing = frame >= 12 && frame <= 30;
    if (carrying || climbing)
    {
        unsigned pose = carrying ? 0 : 1 + (frame & 1);
        NxTableBoss *boss = AddBoss(NX_BOSS_TOTODILE, 0, pose, 3,
                                    x + (oam[0][1] & 511) + 13, y + (s8)oam[0][0] + 30);
        if (boss == NULL)
            return;
        boss->support = NX_SUPPORT_EGG;
        boss->raised = 1;
    }

    HideGroup(group);
    if (frame < 40)
    {
        unsigned first = carrying ? 3 : climbing ? 1 : 0;
        sTable.delivery.ropeX = x + 18;
        sTable.delivery.ropeY = y + (s8)oam[first][0];
        sTable.delivery.length = frame < 2 ? 20 : frame == 2 ? 30 : frame == 39 ? 6 : frame == 38 ? 22 : 55;
        sTable.delivery.ropeShape = frame < 3 ? NX_ROPE_LOOP : frame == 4 ? NX_ROPE_RIGHT
                                   : frame == 5 ? NX_ROPE_STRAIGHT : NX_ROPE_LEFT;
    }
    // From picture 12 the egg sits in the nest, still in this group.
    // The game restores the ordinary egg group on delivery step 39.
    if (frame >= 6 && game->totodileDeliveryFrame < 39)
    {
        sTable.delivery.eggX = carrying ? x + (oam[1][1] & 511) + 8 : x + 8;
        sTable.delivery.eggY = carrying ? y + (s8)oam[1][0] + 12 : y + 13;
        HideGroup(&gMain.spriteGroups[SG_RUBY_HATCH_EGG]);
    }
}

/* What each field may show, read before it does. Once there, it stays. */
static void ExpectModels(const struct PinballGame *game)
{
    if (gMain.selectedField >= (int)ARRAY_COUNT(kNxTableBosses))
        return;
    /* The next board's instead, while the screen is white before it: read
     * for the table to make their textures there (the board's own, not
     * drawn then, would only take their places back). */
    unsigned table = sTable.nextTable >= 0 && sTable.nextTable < (int)ARRAY_COUNT(kNxTableBosses)
                         ? (unsigned)sTable.nextTable : (unsigned)TableOf(gMain.selectedField);

    for (unsigned i = 0; i < ARRAY_COUNT(kNxTableBosses[0]); i++)
        NxTable_Expect(-1, kNxTableBosses[table][i]);
    if (gMain.selectedField != FIELD_RUBY && gMain.selectedField != FIELD_SAPPHIRE)
        return;
    if (game->boardState == MAIN_BOARD_STATE_EGG_HATCH_MODE)
        NxTable_Expect(-1, Hatchling(game->currentSpecies));
    if ((game->boardState == MAIN_BOARD_STATE_CATCH_EM_MODE || game->boardState == MAIN_BOARD_STATE_JIRACHI_CATCH_MODE)
        && CatchActor(game) == NX_MON_CATCH_ANY)
        NxTable_Expect(CatchSpecies(game), NX_BOSS_COUNT);
}

extern const s16 gShopGuardianAnimFramesetData[][2];

// The charger has its own sprites for the two arcs. Leave those active
// through the crouch, charge and somersault. Slots 0..2 are hatchlings.
static void FillGuardian(const struct PinballGame *game, unsigned target, unsigned groupId, unsigned kind)
{
    const struct SpriteGroup *group = &gMain.spriteGroups[groupId];
    const NxTableActor *actor = GroupActor(group);
    if (!actor || !actor->count || !NxTable_HasBoss(kind))
        return;
    const s16 *key = gShopGuardianAnimFramesetData[game->shopGuardianAnimFrames[target]];
    unsigned f = key[0];
    static const u8 lift[] = {0,0,0,0,0,0,0,0,0,0,0,5,7,9,4};
    if (f >= ARRAY_COUNT(lift))
        return;
    // Centre the stance on each 15-high arm, back along the normal
    // of its switch in sapphire.shop. It stays there: in the sprites it is
    // the ears and arms that swing about its feet. Hit, it rocks about its
    // middle, back and up again, over the two pictures of the blow.
    float x = target == PLUSLE_TARGET_BUTTON_IX ? 51 : 84;
    float y = target == PLUSLE_TARGET_BUTTON_IX ? 198 : 183;
    NxTableBoss *boss = AddBoss(kind, 3, f, key[1], x, y);
    if (!boss)
        return;
    boss->yaw = -.38f;
    boss->z = 15 + lift[f];
    boss->ground = 15;
    boss->tumble = f >= 11 ? -.78f * (f - 10) : 0;
    if (f == 4 || f == 5)
    {
        float blow = (game->shopGuardianAnimFrameTimer[target] + (f == 5 ? 8 : 0)) / 14.f;

        boss->tumble = -.9f * blow * (1 - blow);
    }
    boss->flash = f >= 4 && f <= 7 ? .25f : 0;
    HideGroup(group);
}

extern const u16 gSapphireBoardSeedotSpritesheetOam[6][6][2][3];

static void FillSeedot(const struct PinballGame *game)
{
    if (!NxTable_HasBoss(NX_BOSS_EGG_SEEDOT))
        return;
    for (unsigned row = 0; row < 3; row++)
    {
        const struct SpriteGroup *group = &gMain.spriteGroups[SG_SAPPHIRE_SEEDOT_ENTITY_BASE + row];
        const NxTableActor *actor = GroupActor(group);
        if (!actor || !actor->count || game->seedotState[row] == SEEDOT_STATE_OFF_BOARD)
            continue;
        // The basket is centred at (26, 313). Stagger the front cap
        // towards the rim so all three have room even during the landing.
        static const float seatX[] = {26, 19.5f, 32.5f};
        // The narrow right piece can be the only one still on screen.
        const u16 *origin = gSapphireBoardSeedotSpritesheetOam[row][game->seedotOamFramesetIndex[row]][0];
        static const u8 poses[] = {14, 0, 1, 2, 5, 6, 7};
        unsigned frame = game->seedotSpriteFrame[row];
        if (frame >= ARRAY_COUNT(poses))
            continue;
        NxTableBoss *boss = AddBoss(NX_BOSS_EGG_SEEDOT, 3 + row, poses[frame], 4,
                                    seatX[row] - 12 + (s8)origin[1], (row ? 312 : 323) - 21.5f);
        if (!boss)
            continue;
        boss->z = 21 + 292 - actor->y - (s8)origin[0];
        boss->size = .61f;
        boss->flat = frame == 1 ? .9f : 1;
        // Turning around the feet sweeps the cap through its neighbours.
        // Turn only once the OAM jump has cleared the rim.
        if (game->seedotOamFramesetIndex[row] >= 3)
            boss->yaw = 2.4f;
        else if (actor->y >= 290)
            boss->support = NX_SUPPORT_BASKET;
        boss->noShadow = true;
        HideGroup(group);
    }
}

extern const u8 gShroomishBumperHit_Gfx[][SIZE_OF_SHROOMISH_BUMPER_TILES];

static void FillShroomish(void)
{
    const struct SpriteGroup *group = &gMain.spriteGroups[SG_SAPPHIRE_SHROOMISH_BUMPERS];
    NxTableActor *actor = GroupActor(group);
    if (!actor || actor->count != 3 || !NxTable_HasBoss(NX_BOSS_EGG_SHROOMISH)
        || sTable.bossCount + 3 > NX_TABLE_MAX_BOSSES)
        return;
    bool8 puff = FALSE;
    for (unsigned i = 0; i < 3; i++)
    {
        const NxTableSprite *part = &sTable.sprites[actor->first + i];
        const u8 *tiles = VRAM_ + (OBJ_VRAM_ADDR_SHROOMISH_BUMPER_TILES - VRAM) + i * SIZE_OF_SHROOMISH_BUMPER_TILES;
        unsigned f = RubyTilePose(tiles, gShroomishBumperHit_Gfx[0], SIZE_OF_SHROOMISH_BUMPER_TILES, 4);
        actor->tilePose[i] = f;
        puff |= f >= 2;
        static const u8 pose[] = {0, 1, 1, 14};
        NxTableBoss *boss = AddBoss(NX_BOSS_EGG_SHROOMISH, 3 + i, pose[f], 3,
                                    actor->x + part->x + 4, actor->y + part->y + 3);
        boss->size = 1.18f;
        boss->flat = f == 3 ? .75f : f == 2 ? 1.09f : f == 1 ? .94f : 1;
        if (f >= 2)
        {
            boss->tint[0] = 1.45f;
            boss->tint[1] = .42f;
            boss->tint[2] = 1.45f;
        }
    }
    if (puff)
        KeepEffects(group, NX_BOSS_EGG_SHROOMISH, 0);
    else
        HideGroup(group);
}

extern const u8 gRubyTravelVolbeat_Gfx[][SIZE_OF_VRAM_FX_TRAVEL_PAINTER];
extern const u8 gSapphireTravelIllumise_Gfx[][SIZE_OF_VRAM_FX_TRAVEL_PAINTER];

static void FillTravelPainter(void)
{
    bool8 ruby = gMain.selectedField == FIELD_RUBY;
    unsigned kind = ruby ? NX_BOSS_VOLBEAT : NX_BOSS_ILLUMISE;
    const struct SpriteGroup *group = gMain.fieldSpriteGroups[FIELD_SG_TRAVEL_PAINTER];
    NxTableActor *actor = GroupActor(group);
    if (!actor || !actor->count || !NxTable_HasBoss(kind))
        return;
    unsigned frame = RubyTilePose(VRAM_ + (OBJ_VRAM_ADDR_FX_BASE - VRAM),
                                  ruby ? gRubyTravelVolbeat_Gfx[0] : gSapphireTravelIllumise_Gfx[0],
                                  SIZE_OF_VRAM_FX_TRAVEL_PAINTER, 17);
    NxTableBoss *boss = AddBoss(kind, 0, frame, 1, actor->x, actor->y);
    if (!boss)
        return;
    boss->z = 2;
    boss->noShadow = true;
    // The paint follows the body tiles. Outside a stroke the final
    // two pieces duplicate part of the body and must be masked too.
    unsigned count = actor->count;
    while (actor->count && (sTable.sprites[actor->first + actor->count - 1].attr2 & 1023)
                           >= TILE_INDEX(1, 6, 0) + SIZE_OF_VRAM_FX_TRAVEL_PAINTER / TILE_SIZE_4BPP)
        actor->count--;
    KeepEffects(group, kind, frame);
    actor->count = count;
    actor->planeFoot = actor->y + 40;
    if (frame >= 2 && frame <= 7)
        actor->planeLayer = 1;
}

static void FillBosses(void)
{
    const struct PinballGame *game = gCurrentPinballGame;

    memset(&sTable.delivery, 0, sizeof(sTable.delivery));
    sTable.bossCount = 0;
    sTable.bossTick = gMain.systemFrameCount; // the field's own stops when the stage is won
    ExpectModels(game);
    switch (gMain.selectedField)
    {
    case FIELD_RUBY:
    case FIELD_SAPPHIRE:
        FillBallSaver(game);
        FillHatchling(game);
        FillTravelPainter();
        if (OnGbTable())
            break; /* (none of them on it: FillGbTable) */
        if (gMain.selectedField == FIELD_RUBY)
        {
            FillRubyWhiscash(game);
            FillAerodactyl(game);
            FillTotodile(game);
        }
        else
        {
            FillSapphirePelipper(game);
            FillSeedot(game);
            FillShroomish();
            FillGuardian(game, PLUSLE_TARGET_BUTTON_IX, SG_SAPPHIRE_PLUSLE, NX_BOSS_PLUSLE);
            FillGuardian(game, MINUN_TARGET_BUTTON_IX, SG_SAPPHIRE_MINUN, NX_BOSS_MINUN);
        }
        break;
    case FIELD_DUSCLOPS:
        if (!gGbTable) /* (its own: FillBonusTable) */
            FillDusclops(game);
        break;
    case FIELD_KECLEON: FillKecleon(game); break;
    case FIELD_KYOGRE: FillKyogre(game); break;
    case FIELD_GROUDON: FillGroudon(game); break;
    case FIELD_RAYQUAZA: FillRayquaza(game); break;
    case FIELD_SPHEAL: FillSpheal(game); break;
    }
}
