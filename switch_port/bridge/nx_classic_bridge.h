/* Classic mode (include/nx_classic.h): what a frame of it is drawn from, read
 * from the game. Included by nx_board_bridge.c, whose camera sweep gives the
 * scenery's rows and whose sandbox pass the sprites of the whole table.
 *
 * The GBA shows a frame's sprites one frame late (the OAM is copied after it
 * is shown), over tiles and colours that are the new ones already: each
 * frame's are kept for the next. */

#include "nx_classic.h"

extern void UpdateFrameProcess4_FlipperLogic_MainBoards(void);
extern void UpdateFrameProcess7_DrawBall_MainBoards(void);

bool gNxClassic;

#define CLASSIC_MAIN_ROWS 448 // of the map's 512

typedef struct
{
    unsigned count;
    NxClassicSprite sprites[NX_CLASSIC_MAX_SPRITES];
    u16 order[NX_CLASSIC_MAX_SPRITES]; // group * 64 + sprite, as the game fills the OAM
    int16_t affine[2][32][4];          // the frame's own matrices, the sandbox pass's
    int cameraX, cameraY, shakeX, shakeY;
} ClassicSprites;

static ClassicSprites sClassicSprites[2];
static unsigned sClassicNow;

// The sprites' tiles as the sandbox pass has them, with those of what is away
// from the GBA camera: kept apart, so that the game's own frame is the game's.
#define OBJ_TILE_BYTES (VRAM_SIZE - 0x10000)
static u8 sClassicTiles[OBJ_TILE_BYTES], sClassicSeen[OBJ_TILE_BYTES];
static u16 sClassicPalette[OBJ_PLTT_SIZE / 2];
static s16 sClassicGroupY[NUM_SPRITE_GROUPS]; // of the groups the frame itself drew, on the table
static bool8 sClassicDrawn[NUM_SPRITE_GROUPS];

static void ReadMatrices(int16_t out[32][4])
{
    for (int i = 0; i < 32; i++)
        for (int j = 0; j < 4; j++)
            out[i][j] = ((const s16 *)gOamBuffer)[(i * 4 + j) * 4 + 3];
}

// Whose each slot of the OAM was last: the group's order, the GBA screen's or not.
static struct
{
    u16 order;
    bool8 screen, known;
} sClassicSlots[128];

static void OwnSlot(int group, int index, unsigned oamId, bool8 screen)
{
    if (oamId < ARRAY_COUNT(sClassicSlots))
        sClassicSlots[oamId].order = group * 64 + index, sClassicSlots[oamId].screen = screen, sClassicSlots[oamId].known = TRUE;
}

// The clouds that rise as Rayquaza's table comes up.
static bool8 RayquazaCloud(int group)
{
    return gMain.selectedField == FIELD_RAYQUAZA && group >= SG_RAYQUAZA_INTRO_CLOUD_0 && group <= SG_RAYQUAZA_INTRO_CLOUD_2;
}

static void AddClassicSprite(int group, int index, const u16 *oam, int x, int y, bool screen, unsigned bank)
{
    ClassicSprites *list = &sClassicSprites[sClassicNow];
    NxClassicSprite *s = &list->sprites[list->count];

    if (list->count >= NX_CLASSIC_MAX_SPRITES)
        return;
    s->attr0 = oam[0], s->attr1 = oam[1], s->attr2 = oam[2];
    s->x = x, s->y = y;
    s->screen = screen, s->bank = bank;
    // The rest of the table's are parked when they are past its sides.
    s->clip = RayquazaCloud(group) && gMain.spriteGroups[group].baseY == -60;
    s->over = screen || (gMain.selectedField < MAIN_FIELD_COUNT && group >= SG_BALL_SAVE_LATI_ARM && group <= SG_BALL_SAVE_BANNER);
    s->palette = bank == 1 && group == SpoinkGroup() && (oam[2] >> 12) == PAL_IX_SPOINK;
    list->order[list->count++] = group * 64 + index;
}

static bool8 sClassicSlotTaken[256]; // by a group that is on, in this frame

static void DropClassicGroup(int group)
{
    ClassicSprites *list = &sClassicSprites[sClassicNow];
    unsigned kept = 0;

    for (unsigned i = 0; i < list->count; i++)
        if (list->order[i] / 64 != group || list->sprites[i].screen)
            list->sprites[kept] = list->sprites[i], list->order[kept++] = list->order[i];
    list->count = kept;
}

// How far a sprite reaches into the GBA window from any of its edges, both
// ways, with its corner there (x, y): at most 0 when it does not.
static int InWindow(const u16 *oam, int x, int y)
{
    static const u8 sizes[3][4][2] = {{{8, 8}, {16, 16}, {32, 32}, {64, 64}}, {{16, 8}, {32, 8}, {32, 16}, {64, 32}}, {{8, 16}, {8, 32}, {16, 32}, {32, 64}}};
    unsigned shape = oam[0] >> 14;
    bool8 affine = (oam[0] & 0x100) != 0, twice = (oam[0] & 0x200) != 0;
    int w, h, inside;

    if (shape == 3 || (!affine && twice))
        return 0;
    w = sizes[shape][oam[1] >> 14][0] << (affine && twice), h = sizes[shape][oam[1] >> 14][1] << (affine && twice);
    inside = x + w < y + h ? x + w : y + h;
    if (DISPLAY_WIDTH - x < inside)
        inside = DISPLAY_WIDTH - x;
    return DISPLAY_HEIGHT - y < inside ? DISPLAY_HEIGHT - y : inside;
}

// The original's pause screen, while the frontend's is shown: its slots are
// nobody's, as they stay in the OAM for a frame after it.
static bool8 LeavePauseOut(int group, const struct SpriteSet *set)
{
    if (group > SG_PAUSE_BOTTOM_BORDER || !NxFrontend_PauseShown())
        return FALSE;
    for (int j = 0; j < set->count && j < MAX_SPRITES_IN_GROUP; j++)
    {
        unsigned oamId = gMain.spriteGroups[group].oam[j].oamId;

        if (oamId < ARRAY_COUNT(sClassicSlots))
            sClassicSlotTaken[oamId] = TRUE, sClassicSlots[oamId].known = FALSE;
    }
    return TRUE;
}

// The sprites in the GBA screen's space, from the frame's own OAM: the groups
// with something in its window, and their parts still past its sides.
static void CaptureScreenSprites(void)
{
    const struct SpriteSetTableEntry *sets = &gFieldSpriteSets[gMain.selectedField];

    for (int i = 0; i < sets->numSpriteSets && i < NUM_SPRITE_GROUPS; i++)
    {
        const struct SpriteGroup *group = &gMain.spriteGroups[i];
        bool8 seen = FALSE;

        if (!group->active || !ScreenGroup(i) || LeavePauseOut(i, sets->spriteSets[i]))
            continue;
        for (int add = 0; add < 2 && (add == 0 || seen); add++)
            for (int j = 0; j < sets->spriteSets[i]->count && j < MAX_SPRITES_IN_GROUP; j++)
            {
                const u16 *oam = (const u16 *)&gOamBuffer[group->oam[j].oamId];
                int x, y;

                if (group->oam[j].oamId >= 128)
                    continue;
                x = oam[1] & 0x1FF, y = oam[0] & 0xFF;
                x = x >= 256 ? x - 512 : x, y = y >= DISPLAY_HEIGHT ? y - 256 : y;
                if (!add)
                {
                    sClassicSlotTaken[group->oam[j].oamId] = TRUE;
                    OwnSlot(i, j, group->oam[j].oamId, TRUE);
                    seen |= InWindow(oam, x, y) > 0;
                    continue;
                }
                // The turn of the OAM's 512 columns that its group is in.
                if (InWindow(oam, x, y) <= 0)
                    x += 512 * (group->baseX + (s16)(group->oam[j].xOffset << 7) / 128 - x > 256)
                         - 512 * (group->baseX + (s16)(group->oam[j].xOffset << 7) / 128 - x < -256);
                AddClassicSprite(i, j, oam, x, y, TRUE, 0);
            }
    }
}

// What the game drew for a group it then switched off in the same frame: still
// in the OAM, and so on the GBA's screen, for that frame.
static void CaptureLeftSprites(void)
{
    int camX = (s16)gCurrentPinballGame->cameraXOffset, camY = (s16)gCurrentPinballGame->cameraYOffset;

    for (unsigned i = 0; i < ARRAY_COUNT(sClassicSlots); i++)
    {
        const u16 *oam = (const u16 *)&gOamBuffer[i];
        int x = oam[1] & 0x1FF, y = oam[0] & 0xFF;
        int group = sClassicSlots[i].order / 64, index = sClassicSlots[i].order % 64;

        x = x >= 256 ? x - 512 : x, y = y >= DISPLAY_HEIGHT ? y - 256 : y;
        if (sClassicSlotTaken[i] || !sClassicSlots[i].known || InWindow(oam, x, y) <= 0)
            continue;
        if (sClassicSlots[i].screen)
            AddClassicSprite(group, index, oam, x, y, TRUE, 0);
        else
            AddClassicSprite(group, index, oam, x + camX, y + camY, FALSE, 0);
    }
}

// Where the ball and what goes with it are, beyond the GBA window: the game
// keeps them by its edges. (Main boards draw them again in the sandbox.)
static bool8 BonusBallY(const struct SpriteGroup *group, int *baseY)
{
    const struct PinballGame *g = gCurrentPinballGame;

    if (gMain.selectedField < MAIN_FIELD_COUNT)
        return FALSE;
    if (RayquazaCloud(group - gMain.spriteGroups) && g->introSequencePhase == 0 && group->baseY == 180)
    {
        *baseY = g->minionLogicPosition[group - &gMain.spriteGroups[SG_RAYQUAZA_INTRO_CLOUD_0]].y / 10;
        return TRUE;
    }
    if (group == &gMain.spriteGroups[SG_BONUS_BOARD_LEFT_FLIPPER] || group == &gMain.spriteGroups[SG_BONUS_BOARD_RIGHT_FLIPPER])
    {
        *baseY = gBoardConfig.fieldLayout.flipperBaseY - g->cameraYOffset;
        // They come up with Rayquaza's tower (its layer ends 256 rows on).
        if (gMain.selectedField == FIELD_RAYQUAZA)
            *baseY += (256 - (gMain.bgOffsets[2].yOffset - g->cameraYOffset)) & 511;
        return TRUE;
    }
    if (group != (gMain.selectedField == FIELD_KECLEON ? &gMain.spriteGroups[gKecleonSpriteGroupOrderMap[22]]
                                                       : gMain.fieldSpriteGroups[FIELD_SG_BALL]))
        return FALSE;
    *baseY = g->ballStates[0].positionQ0.y - 7 - g->cameraBaseY - g->cameraScrollOffset - g->cameraYAdjust
             - g->screenShakeY - g->ballWhirlwindLiftY / 10;
    return TRUE;
}

// The row of a ball trail's sprite on the table (a GBA row says it modulo 256).
static int TrailRow(const struct SpriteGroup *group, int row)
{
    if (gMain.selectedField < MAIN_FIELD_COUNT)
        for (int i = 0; i < 2; i++)
            if (group == gMain.fieldSpriteGroups[FIELD_SG_MAIN_BOARD_BALL_TRAIL_BASE + i])
                return gCurrentPinballGame->ballTrailPosition[(i + 1) * 2].y + (s8)(group->oam[0].yOffset)
                       + (s16)gCurrentPinballGame->cameraYOffset - gCurrentPinballGame->cameraBaseY;
    return row;
}

// Rayquaza flying by, from end to end: the game takes away the parts far from
// the GBA window, which the taller picture reaches.
static bool8 RayquazaFlying(int group)
{
    return gMain.selectedField == FIELD_RAYQUAZA
           && (group == SG_RAYQUAZA_ENTITY_BACKGROUND_FLY_UP || group == SG_RAYQUAZA_ENTITY_BACKGROUND_FLY_DOWN);
}

// Groups out of the GBA's sight, where the taller picture would show them:
// waiting to come in, or pushed out of the way. What is in the GBA window
// of them is drawn all the same.
static bool8 ClassicHidden(int i, const struct SpriteGroup *group, int camX, int camY)
{
    const struct PinballGame *g = gCurrentPinballGame;

    switch (gMain.selectedField)
    {
    case FIELD_SAPPHIRE: // Zigzagoon, for the evolution's cutscene
        return i == SG_SAPPHIRE_ZIGZAGOON && g->sapphireBumperTimer != 0;
    case FIELD_GROUDON:
        return i == SG_GROUDON_ENTITY && g->bossPositionY <= -1200;
    case FIELD_RAYQUAZA:
        if (i == SG_RAYQUAZA_ENTITY_ROAR_HEAD_EXTENSION)
            return group->baseX == 0 && group->baseY == 0;
        if (i == SG_RAYQUAZA_ENTITY_BOUNCING || i == SG_RAYQUAZA_ENTITY_SHADOW_FX)
            return g->bossPositionY <= -768;
        if (RayquazaFlying(i)) // waits under the screen, or over it
            return g->bossPositionY >= 2400 || g->bossPositionY <= -1200;
        return RayquazaCloud(i) && group->baseY == -60; // there they stay
    default:
        return FALSE;
    }
}

// The sprites on the table: the frame's own (bank 0), then on a main board
// the sandbox's (1) for the groups the frame did not draw where they are. In
// the GBA window what the frame has is what there is. The rules for what the
// game hides elsewhere are FillActors'.
static void CaptureTableSprites(unsigned bank)
{
    static s16 shownX[2][256], shownY[2][256];
    const struct SpriteSetTableEntry *sets = &gFieldSpriteSets[gMain.selectedField];
    int camX = (s16)gCurrentPinballGame->cameraXOffset, camY = (s16)gCurrentPinballGame->cameraYOffset;

    for (int i = 0; i < sets->numSpriteSets && i < NUM_SPRITE_GROUPS; i++)
    {
        const struct SpriteGroup *group = &gMain.spriteGroups[i];
        const struct SpriteSet *set = gMain.selectedField == FIELD_KECLEON && gKecleonSpriteSets[i] ? gKecleonSpriteSets[i]
                                                                                                  : sets->spriteSets[i];
        int baseY = group->baseY;
        bool8 ball = BonusBallY(group, &baseY), parked;

        if (!group->active || ScreenGroup(i))
            continue;
        parked = ClassicHidden(i, group, camX, camY)
                 || (!ball && !RayquazaFlying(i) && GroupParked(i, group, camX, camY) && i != SpoinkGroup()
                     && !HatchWalker(group));
        if (bank == 0)
            sClassicDrawn[i] = parked ? 0 : 1, sClassicGroupY[i] = baseY + camY;
        else if (parked || sClassicDrawn[i] == 2 || (sClassicDrawn[i] && abs(sClassicGroupY[i] - (baseY + camY)) <= 8))
            continue;
        else if (sClassicDrawn[i])
            DropClassicGroup(i);
        for (int j = 0; j < set->count && j < MAX_SPRITES_IN_GROUP; j++)
        {
            const struct OamDataSimple *simple = &group->oam[j];
            const u16 *oam = (const u16 *)((uintptr_t)gOamBuffer + simple->oamId * sizeof(struct OamData));
            int ox = simple->xOffset >= 256 ? simple->xOffset - 512 : simple->xOffset;
            int oy = simple->yOffset >= 128 ? simple->yOffset - 256 : simple->yOffset;
            int sx, sy, dx, dy, x, y;

            // Slots past 128 run into IntrMain_Buffer, unused here.
            if (simple->oamId >= 256)
                continue;
            if (bank == 0)
                sClassicSlotTaken[simple->oamId] = TRUE, OwnSlot(i, j, simple->oamId, FALSE);
            sx = oam[1] & 0x1FF, sy = oam[0] & 0xFF;
            x = sx >= 256 ? sx - 512 : sx, y = sy >= DISPLAY_HEIGHT ? sy - 256 : sy;
            if (bank == 0 && simple->oamId < 128 && InWindow(oam, x, y) > 0)
            {
                sClassicDrawn[i] = 2;
                AddClassicSprite(i, j, oam, x + camX, y + camY, FALSE, 0);
                continue;
            }
            if (parked)
                continue;
            if (RayquazaFlying(i))
            {
                AddClassicSprite(i, j, oam, group->baseX + camX + ox, baseY + camY + oy, FALSE, bank);
                continue;
            }
            // Placed by the game itself, not at base + offset.
            dy = (s8)(sy - ((group->baseY + simple->yOffset) & 0xFF));
            dx = ((sx - ((group->baseX + simple->xOffset) & 0x1FF)) + 512 + 256) % 512 - 256;
            ox += dx, oy += dy;
            if (gMain.selectedField == FIELD_GROUDON && oy < -128)
                oy += 256, dy += 256;
            // Its target is kept a turn of the GBA's 256 rows up the board.
            if (gMain.selectedField == FIELD_RAYQUAZA && i == SG_RAYQUAZA_LIGHTNING_STRIKE && baseY + camY + oy < -64)
                oy += 256;
            x = group->baseX + camX + ox, y = baseY + camY + oy;
            if (dx != 0 || dy != 0)
            {
                bool8 hiding = ((sy == 160 || sy == 180 || sy == 190 || sy == 200 || sy == 244) && (dy > 4 || dy < -4))
                               || (sx >= DISPLAY_WIDTH && sx < 512 - 64);

                if (hiding && gMain.selectedField < MAIN_FIELD_COUNT
                    && group == gMain.fieldSpriteGroups[FIELD_SG_MAIN_TILE_BREAK])
                    hiding = sy == 160;
                if (hiding && !(shownX[bank][simple->oamId] == x && shownY[bank][simple->oamId] == y))
                    continue;
                shownX[bank][simple->oamId] = x, shownY[bank][simple->oamId] = y;
            }
            y = TrailRow(group, y);
            if (bank == 1 && InWindow(oam, x - camX, y - camY) > 8)
                continue; // well in the window, and not there
            AddClassicSprite(i, j, oam, x, y, FALSE, bank);
        }
    }
}

// The whole table's sprites, on a copy of the state.
static void ClassicSandbox(void)
{
    struct PinballGame *g = gCurrentPinballGame;

    // Drawn, not moved: a banner stops the flippers, and the ball's trail
    // goes back the place it will advance.
    gMain.modeChangeFlags |= MODE_CHANGE_BANNER;
    UpdateFrameProcess4_FlipperLogic_MainBoards();
    for (int i = 0; i < 4; i++)
        g->ballTrailPosition[i] = g->ballTrailPosition[i + 1];
    g->ballUpgradeTimerPaused = TRUE;
    UpdateFrameProcess7_DrawBall_MainBoards();
    sSpoinkActor = -1; // its colours are ownPalette
    ReadMatrices(sClassicSprites[sClassicNow].affine[1]);
    CaptureTableSprites(1);
}

static void SortClassicSprites(ClassicSprites *list)
{
    for (unsigned i = 1; i < list->count; i++)
    {
        NxClassicSprite s = list->sprites[i];
        u16 order = list->order[i];
        unsigned j = i;

        for (; j > 0 && list->order[j - 1] > order; j--)
            list->sprites[j] = list->sprites[j - 1], list->order[j] = list->order[j - 1];
        list->sprites[j] = s, list->order[j] = order;
    }
}

static NxClassicFrame sClassicFrame;
static u16 sClassicOwn[16]; // Spoink's colours

// The sandbox pass's colours. The pause darkens the game's (PauseGame), not
// what the pass loads anew: those before it, darkened the same.
static void ClassicColours(void)
{
    static u16 before[OBJ_PLTT_SIZE / 2];
    const u16 *own = gFieldVariant_Pals[gMain.selectedField][gCurrentPinballGame->paletteDimmingIx * 2 + 1];
    bool8 paused = (gMain.modeChangeFlags & MODE_CHANGE_PAUSE) != 0;

    if (!paused)
        memcpy(before, sSandboxObjPalette, sizeof(before));
#define DARK(c) RGB5(RGB5_GET_R(c) * 2 / 5, RGB5_GET_G(c) * 2 / 5, RGB5_GET_B(c) * 2 / 5)
    for (unsigned i = 0; i < OBJ_PLTT_SIZE / 2; i++)
        sClassicPalette[i] = paused ? DARK(before[i]) : before[i];
    for (unsigned i = 0; i < 16; i++)
        sClassicOwn[i] = paused ? DARK(own[i]) : own[i];
#undef DARK
}

static int Signed9(int value)
{
    return ((value + 256) & 511) - 256;
}

static void FillClassicFrame(void)
{
    const struct PinballGame *g = gCurrentPinballGame;
    NxClassicFrame *f = &sClassicFrame;
    ClassicSprites *shown;
    unsigned size;
    const u16 *regs;
    bool8 mainBoard = gMain.selectedField < MAIN_FIELD_COUNT;

    sClassicNow ^= 1;
    shown = &sClassicSprites[sClassicNow];
    shown->count = 0;
    shown->cameraX = (s16)g->cameraXOffset, shown->cameraY = (s16)g->cameraYOffset;
    shown->shakeX = (s16)g->tiltXOffset + (s16)g->screenShakeX;
    shown->shakeY = (s16)g->tiltYOffset + (mainBoard ? 0 : (s16)g->screenShakeY);
    ReadMatrices(shown->affine[0]);
    memset(sClassicSlotTaken, 0, sizeof(sClassicSlotTaken));
    if (sBoardFrame.entered)
        memset(sClassicSlots, 0, sizeof(sClassicSlots));
    CaptureScreenSprites();
    memset(sClassicDrawn, 0, sizeof(sClassicDrawn));
    CaptureTableSprites(0);
    CaptureLeftSprites();
    if (mainBoard)
    {
        static u8 game[OBJ_TILE_BYTES];
        u8 *tiles = VRAM_ + 0x10000;

        // What the game has loaded since goes into the sandbox's too.
        memcpy(game, tiles, sizeof(game));
        for (unsigned t = 0; t < OBJ_TILE_BYTES; t += TILE_SIZE_4BPP)
            if (sBoardFrame.entered || memcmp(sClassicSeen + t, game + t, TILE_SIZE_4BPP) != 0)
                memcpy(sClassicTiles + t, game + t, TILE_SIZE_4BPP);
        memcpy(sClassicSeen, game, sizeof(game));
        memcpy(tiles, sClassicTiles, sizeof(game));
        CaptureWholeBoardActors();
        memcpy(sClassicTiles, tiles, sizeof(game));
        memcpy(tiles, game, sizeof(game));
        ClassicColours();
    }
    SortClassicSprites(shown);
    if (!sBoardFrame.entered)
        shown = &sClassicSprites[sClassicNow ^ 1];

    f->vram = sBoardFrame.vram;
    f->palette = (const u16 *)PLTT;
    f->objTiles[0] = VRAM_ + 0x10000, f->objTiles[1] = sClassicTiles;
    f->objPalette[0] = (const u16 *)OBJ_PLTT, f->objPalette[1] = sClassicPalette;
    f->ownPalette = sClassicOwn;
    f->streamedTiles = sBoardFrame.streamedTiles;
    memcpy(f->rowTiles, sBoardFrame.rowTiles, sizeof(f->rowTiles));
    f->lineRegs = GbaRender_LineRegs(&f->lineStride, &size);
    regs = (const u16 *)f->lineRegs;
    f->cameraX = shown->cameraX, f->cameraY = shown->cameraY;
    f->shakeX = shown->shakeX, f->shakeY = shown->shakeY;
    for (int bg = 1; bg < 4; bg++)
    {
        // A main board's layers are the table; a bonus board's move each in
        // its way with the camera (Rayquaza's tower comes up from below).
        f->layerX[bg] = mainBoard ? 0 : Signed9(regs[(REG_OFFSET_BG0HOFS + bg * 4) / 2] - f->cameraX);
        f->layerY[bg] = mainBoard ? 0 : Signed9(regs[(REG_OFFSET_BG0VOFS + bg * 4) / 2] - f->cameraY);
    }
    // The table's picture: a bonus board's is 8 pixels into its map.
    f->left = mainBoard ? 0 : -8, f->right = f->left + 256;
    f->top = 0, f->bottom = mainBoard ? CLASSIC_MAIN_ROWS : gMain.selectedField <= FIELD_KECLEON ? 192 : 256;
    // Its camera goes up past the sky's first row as Rayquaza leaves.
    if (gMain.selectedField == FIELD_RAYQUAZA && f->cameraY < 0)
        f->top = f->cameraY, f->bottom += f->cameraY;
    // Spheal's results, and the layer that does not move in Kecleon's grove.
    f->screenLayers = gMain.selectedField == FIELD_SPHEAL || gMain.selectedField == FIELD_KECLEON ? 1 << 1 : 0;
    f->panel = mainBoard && gMain.shopPanelActive;
    f->mainBoard = mainBoard;
    f->spriteCount = shown->count;
    f->sprites = shown->sprites;
    memcpy(f->affine, shown->affine, sizeof(f->affine));
}
