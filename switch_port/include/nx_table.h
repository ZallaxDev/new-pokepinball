#ifndef NX_TABLE_H
#define NX_TABLE_H

#include <stdbool.h>
#include <stdint.h>

#include "nx_red_table.h"

/*
 * The 3D table on one screen: what the bridge reads
 * from the game's state each frame on a board (bridge/nx_board_bridge.c), and
 * what the renderer draws from it (src/nx_table.c). Adapted from the 3DS
 * port's 3ds_table.h / CtrBoardFrame; no game headers here.
 *
 * Positions are board pixels (x right, y down the table), heights in pixels
 * above the playfield.
 */

#define NX_TABLE_MAX_ACTORS 96
#define NX_TABLE_MAX_SPRITES 384

typedef struct
{
    float x, y, z;
    float fallX, fallY; /* on past the drain's edge, where the game holds it */
    float lift;  /* above what it rolls on, its shadow left there */
    float scale; /* 1 = normal size */
    float mouth; /* how far into Sharpedo's open mouth it is drawn, 0 to 1 */
    float spin;  /* radians */
    bool hidden;
    bool scriptedSpin; /* keep the capture animation aligned with its beam */
    bool captureShell; /* replace the open-ball FX tiles */
    int8_t captureTick; /* negative during charge, positive during absorption */
    float opening; /* capture hinge, 0 closed to 1 open */
    uint8_t lostTick; /* lost for good: 1..80 while it goes, 0 in play */
    uint8_t upgrade; /* BALL_UPGRADE_TYPE_* */
    uint8_t layer; /* boardLayerDepth: 0 playfield, 2/3 ramps */
} NxTableBall;

/* One GBA sprite of an actor: its OAM attributes, placed at (x, y) from the
 * actor's anchor. */
typedef struct
{
    uint16_t attr0, attr1, attr2;
    int16_t x, y;
} NxTableSprite;

enum
{
    NX_ACTOR_UPRIGHT, /* stands on the table facing the camera (Pokémon) */
    NX_ACTOR_FLAT,    /* lies on the table (lights, effects) */
    NX_ACTOR_WATER,   /* reflections and ripples in the recessed pond */
    NX_ACTOR_GATE,    /* the shock wall between Plusle and Minun */
    NX_ACTOR_SIGN,    /* Sapphire's animated Mart sign */
    NX_ACTOR_CRYSTAL,
    NX_ACTOR_BOULDER,
    NX_ACTOR_ICE_TRAP,
    NX_ACTOR_CAPTURE_FX,
    NX_ACTOR_NET,
    NX_ACTOR_CANOPY,
    NX_ACTOR_PLANT, /* tilePose: sway frame, flower count (zero for grass) */
    NX_ACTOR_DOOR,    /* the shop's door: shown in the modelled doorway */
    NX_ACTOR_SHOP_SIGN, /* Ruby: the shop's sign turning (the model's sign turns instead) */
    /* Effects below replace one sprite group each when 3D is enabled. */
    NX_FX_STRIKE,
    NX_FX_PANEL_ARCS,
    NX_FX_FLASH,
    NX_FX_SHARD,
    NX_FX_SMOKE,
    NX_FX_KICK,
    NX_FX_GUARDIAN,
    NX_FX_PILLAR,
    NX_FX_FIREBALL,
    NX_FX_IGNITION,
    NX_FX_SHOCK,
    NX_FX_TRAP,
    NX_FX_WHIRLPOOL,
    NX_FX_SURF,
    NX_FX_BUBBLES,
    NX_FX_BREACH,
    NX_FX_TORNADO,
    NX_FX_LIFT,
    NX_FX_CHARGE,
    NX_FX_WARNING,
    NX_FX_THUNDER,
    NX_FX_SHOCK_TRAP,
    NX_FX_GUST,
    NX_FX_UPGRADE,
    NX_FX_PUNCH,
    NX_FX_HATCH_SPARK,
    NX_FX_DASH,
    NX_FX_STARS,
    NX_FX_PICKUP,
};

enum
{
    NX_SUPPORT_DEFAULT,
    NX_SUPPORT_FIELD,
    NX_SUPPORT_RELIEF,
    NX_SUPPORT_RAMP,
    NX_SUPPORT_WELL,
    NX_SUPPORT_POND,
    NX_SUPPORT_EGG,
    NX_SUPPORT_CAVE, /* on the floor; the egg sits on it while it is there */
    NX_SUPPORT_BASKET,
};

enum { NX_MON_NONE, NX_MON_GULPIN, NX_MON_SHARPEDO, NX_MON_CHIKORITA, NX_MON_MAKUHITA, NX_MON_NUZLEAF, NX_MON_PIKACHU, NX_MON_PICHU, NX_MON_PICHU_WALK, NX_MON_SPOINK, NX_MON_CYNDAQUIL, NX_MON_PRIZE, NX_MON_SPINNER, NX_MON_ZIGZAGOON, NX_MON_CATCH_ZIGZAGOON, NX_MON_CATCH_NUZLEAF, NX_MON_CATCH_PIKACHU, NX_MON_CATCH_TORCHIC, NX_MON_CATCH_TREECKO, NX_MON_CATCH_WAILMER, NX_MON_CATCH_POOCHYENA, NX_MON_CATCH_SILCOON, NX_MON_CATCH_CASCOON, NX_MON_CATCH_ANY, NX_MON_SAPPHIRE_ZIGZAGOON, NX_MON_SAPPHIRE_WAILMER };

/* The board's central display (not its frame): a picture, or one of the bars
 * between the slot machine's. */
enum { NX_PANEL_NONE, NX_PANEL_PICTURE, NX_PANEL_BAR };

/* What the machine's backglass shows instead of the logo, while it is in view:
 * the same as the board's central display, or backglassPicture. */
enum { NX_BACKGLASS_LOGO, NX_BACKGLASS_SQUARE, NX_BACKGLASS_PICTURE };

/* Something on the table drawn with the game's own sprite art: a sprite
 * group as the game animates it, its sprites[first .. first + count)
 * composed as on the GBA and shown at its board position (its anchor). */
typedef struct
{
    float x, y, z;
    uint16_t first;
    uint8_t count, kind, support;
    uint8_t rubyMon, tilePose[3]; /* tile frames for the actor, up to three Gulpin */
    bool catchDim; /* the catch target in its shaded palette (the ball takes it in) */
    uint16_t catchSpecies; /* NX_MON_CATCH_ANY: the encounter (include/nx_catch_models.h) */
    bool lotad;
    uint8_t panel; /* NX_PANEL_*: part of the board's central display */
    uint8_t pondChange; /* 1..144 while the Ruby pond empties and refills */
    uint8_t pondPose; /* sprite frame + 1, zero keeps the original sprite */
    bool behind; /* behind the board's top layer on the GBA (it covers it) */
    bool front;  /* drawn over the ramps on the GBA */
    /* Flat actors only: the board rectangle they show through (a display's
     * window), none when clipX1 <= clipX0. */
    int16_t clipX0, clipY0, clipX1, clipY1;
    /* Upright actors drawn as one picture with others (the ball saver's
     * Latios and its arm): the board row of their shared foot line, which
     * their quads stand on; 0 for their own. planeLayer: higher ones a
     * little in front (the arm over Latios and the ball). */
    int16_t planeFoot;
    uint8_t planeLayer;
} NxTableActor;

enum { NX_ROPE_LEFT, NX_ROPE_STRAIGHT, NX_ROPE_RIGHT, NX_ROPE_LOOP, NX_ROPE_COUNT };

#define NX_TABLE_MAX_BOSSES 32 /* the Diglett of the Game Boy's bonus board and Dugtrio */

/* A bonus board's Pokémon in 3D (include/nx_boss_models.h), in place of its
 * sprite. The renderer keeps each one's pose from frame to frame by slot. */
typedef struct
{
    uint8_t boss;    /* NX_BOSS_* */
    uint8_t slot;    /* which of those alike */
    uint16_t frame;  /* of its model's animation */
    uint16_t ticks;  /* game ticks that frame lasts */
    float x, y, z;   /* the sprite's anchor on the board; height above it */
    float tint[3];   /* its palette against the usual one */
    float flash;     /* 0 .. 1 towards white */
    float wash;      /* 0 .. 1: of one colour, tint by its light alone (hurt, red all over) */
    float fade;      /* 1 whole .. 0 gone */
    float size;      /* 1 = as modelled */
    float flat;      /* its height's own scale */
    float yaw, tumble; /* board facing and forward rotation about the body centre */
    float ground;    /* surface for contact shadows on raised scenery */
    bool mirror;     /* turned the other way */
    bool noShadow;   /* in the air or the water: no contact shadow */
    float drowned;   /* 0 .. 1: how much of it shows through the water */
    /* The hatchlings', whose x, y is the sprite's place on the GBA's screen: */
    uint8_t support; /* NX_SUPPORT_EGG: where the egg was; NX_SUPPORT_RAMP: the tube out of Sapphire's machine */
    float raised;    /* 1 up there .. 0 on the floor */
    float taken;     /* 0 .. 1 into the ball */
} NxTableBoss;

/* The GBA memory a board frame is drawn from (the game's own buffers). */
typedef struct
{
    bool entered; /* first frame of this board */
    const uint8_t *vram;
    const uint16_t *palette;  /* 512 entries: BG then OBJ */
    const uint16_t *objPalette; /* the 256 OBJ colours the table's sprites use */
    const uint16_t *oam;      /* the game's OAM buffer (128 entries of 4 halfwords) */
    uint16_t bgControl[4];
    uint16_t bg0Scroll[160][2]; /* BG0HOFS, BG0VOFS per line (the HUD layer: the game
                                   moves it between the timer and the HUD row) */
    uint16_t dispControl;
    /* BG0's opacity per line, 0 .. 16: below 16 where the GBA blends it over
     * the layers under it (BLDCNT, BLDALPHA: the "was caught" band). */
    uint8_t bg0Alpha[160];
    /* BG0's brightness effect per line, -16 .. 16: towards black below 0,
     * towards white above (BLDCNT, BLDY: the pause dims the HUD). */
    int8_t bg0Fade[160];
    /* BG1 laid over the whole screen at this opacity, 1 .. 16, where the GBA
     * blends it over everything under it (BLDCNT, BLDALPHA: Kecleon's Scope,
     * a lens over the board); 0 when it is not shown. Its scroll. */
    uint8_t lensAlpha;
    uint16_t lensScroll[2];
    /* BG3's board rows: 22 rows of tiles stream through VRAM; the others come
     * from rowTiles (32 tiles of 32 bytes), NULL when the row is in VRAM. */
    unsigned streamedTiles;
    const uint8_t *rowTiles[64];
    /* The same rows as the board's art has them, before anything the game
     * copies over it (every lamp off); NULL: the board keeps none. */
    const uint8_t *plainRows[64];
    /* OAM slots drawn in the GBA screen's space (HUD, banners). */
    bool screenSprite[128];
} NxBoardFrame;

typedef struct NxTableState
{
    int table; /* the game's field order: 0 Ruby, 1 Sapphire, ...; NX_TABLE_GB_RED */
    NxTableBall ball;
    uint8_t backglass; /* NX_BACKGLASS_* */
    uint8_t backglassPicture[48 * 32 * 4]; /* RGBA; clear where the logo shows through */
    uint8_t bonusMultiplier; /* Two-digit bonus on the Ruby sign or Sapphire playfield */
    uint8_t rubyTarget, rubyTargetTimer; /* last accepted switch and its cooldown */
    uint8_t rubyInserts; /* hatch, bumper, shop, catch, evolution shop */
    uint8_t shopDoorFrame; /* Ruby: 0 closed through 3 open */
    uint8_t shopSign;      /* Ruby: the face the shop's sign shows, or turns from (0 shop, 1 evolution) */
    uint8_t shopSignTurn;  /* Ruby: frames since the sign began to turn to its other face; 0 at rest */
    uint8_t sling[2];      /* lit frames remaining, including this one */
    float grip, pull;      /* launch hand and plunger travel, 0..1 */
    uint8_t flipper[2];    /* position 0 (down) .. 10 (up) */
    /* Top-left of each flipper's 48x48 collision box (FieldBoardLayout). */
    float flipperOriginX[2], flipperOriginY;
    float shakeX, shakeY; /* table nudge and screen shake, board pixels */
    float crystalLight;
    float groundLight; /* Kyogre's intro: the rock under the crystals, 0 off .. 1 */
    float lavaLight[2]; /* BG3 cracks and BG2 banks */
    struct {
        float x, y, z, scale;
        int stage;
    } boulders[3];
    int8_t iceStage, iceShake; /* Kyogre trap image (-1 off) and horizontal OAM displacement */
    uint8_t shoreStep;   /* Kyogre background fade, 0..5 */
    int16_t resultsTop; /* Spheal results panel, in GBA rows */
    uint8_t netFrame; /* Spheal hoop or Sapphire Seedot basket */
    int16_t skyScroll, towerShift; /* Sky Pillar background and rooftop */
    int16_t canopyX;      /* Kecleon tree hit displacement */
    int16_t cloudScroll;   /* Kecleon BG3 relative to the shore */
    float followY;        /* the board's row to look at when it does not all fit: the ball's, or where the game looks */
    /* The board's opening wait, 1 at its start .. 0 when play begins (0
     * outside it): the camera's flight over the table runs on it. */
    float intro;
    /* The GBA's brightness effect on the table (BLDCNT/BLDY): towards white
     * above 0, towards black below (fades, the board dimmed under banners). */
    float fade;
    /* The effect covers the whole GBA screen's overlay too (BG0 and the
     * sprites among its targets: fades); otherwise only the table, the
     * overlay's BG0 having its own (NxBoardFrame.bg0Fade: the pause). */
    bool fadeOverlay;
    /* The table the game goes to next, once it is on its way there (its
     * fade to the next board under way); -1 otherwise. */
    int nextTable;
    /* The frontend draws this moment's screen anew (fe_board.h): the GBA
     * screen's picture is left out (its HUD row stays). */
    bool hideScreen;
    /* The score's tiles in the HUD row (columns 1 on, 7 to 12: its leading
     * zeros left out, as the game writes it). */
    uint8_t hudScoreTiles;
    /* A coin just won, one of two at a time: the game's 17 frames of its
     * hop, counting down (0: none). The HUD line shows it going into the
     * counter instead of the GBA's sprite beside the old one. */
    uint8_t coinHop[2];
    unsigned actorCount, spriteCount;
    unsigned gravityActor; /* centre well actor + 1, zero when hidden */
    /* The OAM's 32 affine matrices (pa, pb, pc, pd) as the game set them. */
    int16_t affine[32][4];
    NxTableActor actors[NX_TABLE_MAX_ACTORS];
    NxTableSprite sprites[NX_TABLE_MAX_SPRITES];
    /* Totodile's props in the plane of the Ruby cave. Zero length
     * hides the rope, zero eggX leaves the normal hatch egg in charge. */
    struct {
        float ropeX, ropeY, length, eggX, eggY;
        uint8_t ropeShape;
    } delivery;
    /* Ruby's Nuzleaf as its model is drawn (nx_nuzleaf_bridge.h): what the
     * game does in one jump, off its camera, is a movement here. */
    struct {
        float x;      /* along the lane, in the sprites' pixels */
        float lift;   /* above the lane */
        float tip;    /* 0 upright .. 1 lying across the gap */
        uint8_t pose; /* of its model: 0, 1 standing, 2 .. 4 thrown, 5 sat, 6 .. 9 teetering, 10 .. 12 lying */
    } nuzleaf;
    NxGbRed gbRed; /* NX_TABLE_GB_RED's own */
    NxGbBonus gbBonus; /* NX_TABLE_GB_DIGLETT's and the others' */
    unsigned bossCount, bossTick; /* the game's frames on this board */
    NxTableBoss bosses[NX_TABLE_MAX_BOSSES];
} NxTableState;

/* Whether a bonus board's Pokémon (NX_BOSS_*) is drawn in 3D. */
bool NxTable_HasBoss(unsigned boss);
/* Whether a table (NxTableState.table) has its model in this build. */
bool NxTable_HasModel(int table);
/* The wild encounter (its species, -1: none) and the NX_BOSS_* (NX_BOSS_COUNT:
 * none) that may come out soon, for their models to be read meanwhile. */
void NxTable_Expect(int species, unsigned boss);

/* The next present draws the 3D table (and the GBA screen's overlay) instead
 * of the GBA picture; NULL, NULL: the GBA picture. */
void NxVideo_SetBoardFrame(const NxBoardFrame *frame, const NxTableState *table);
/* Black instead of any picture (a board loading or closing). */
void NxVideo_SetBlank(bool blank);
/* Camera: tilt by degrees, zoom by a factor (on a board, buttons of the
 * bridge's choosing). The main tables keep one, the bonus boards another. */
void NxTable_AdjustPitch(float degrees);
/* Looking up or down the table (the right stick), by amount of the range
 * (-1 up .. 1 down): it stays where it is left; when the view follows the
 * ball, it comes back to it a moment after the last. HoldLook: not yet (a
 * finger resting on the table). */
void NxTable_AdjustLook(float amount);
void NxTable_HoldLook(void);
void NxTable_AdjustZoom(float factor);
/* Whether the machine's backglass was whole in the last picture, and can show
 * what happens on the table. */
bool NxTable_BackglassInView(void);
/* Whether the board being played uses the bonus boards' camera. */
bool NxTable_BonusCamera(void);
/* The camera's goals now (the look -1..1, the zoom, the tilt in degrees):
 * the first game's guide (fe_guide.c) sees each move tried. */
void NxTable_CameraGoals(float *look, float *zoom, float *pitch);
/* Where a point of the board (its pixels; z up from the playfield) is on the
 * last table drawn, in the picture's pixels; false when none is drawn or it
 * is behind the camera. */
bool NxTable_BoardToScreen(float x, float y, float z, float *sx, float *sy);

/* Renderer side (src/nx_table.c, nx_gba_layers.c). */
struct NxGfxTexture;
/* The GPU mark (NxGfx_Mark) after the menus drawn over the table. */
#define NX_TABLE_MARK_MENUS 8
/* A test switch by name (tabledebug=N: parts of the frame left out, to
 * measure them); false when the name is not one. */
bool NxTable_Option(const char *key, int value);
bool NxTable_Init(void);
#ifdef ROM_IMPORT
/* The tables' data made from the ROM, added to game.pack (nx_rom.h). */
bool NxTable_Import(const uint8_t *rom);
/* As if nothing had been drawn yet (an import's recordings). */
void NxTable_Restart(void);
#endif
void NxTable_Shutdown(void);
/* Draws the table into target (an nx_gfx render target), which stays the
 * target. */
void NxTable_Draw(const NxBoardFrame *frame, const NxTableState *state, struct NxGfxTexture *target);
/* The next NxTable_Draw's picture will be hidden there by something opaque:
 * a rectangle in parts of the picture (left, top, right, bottom, 0 .. 1); NULL: all of it is seen. */
void NxTable_Covered(const float part[4]);
/* The board's opening flight turned by this much of its sweep round the
 * machine (1, the game's own; less starts it nearer the front): for the
 * pictures of the rooms, put back to 1 afterwards. */
void NxTable_SetFlightTurn(float turn);

/* The launching hand seen close (the collection's pictures of it): that many
 * of the board's units from the picture's middle to its top, the hand at
 * (x, y) of the picture (-1 to 1, right and down). 0 units: the launch's own
 * camera again. */
void NxTable_SetHandView(float units, float x, float y);
/* Makes a table before the game shows it, for an output of width x height,
 * while the picture is hidden (the field select once a field is chosen;
 * NxTable_Draw does it in a board's fade to the next): its first frame then
 * has nothing left to make. NxTable_PrepareStep makes one part a call, true
 * once all is made, so that no frame is long enough to empty the sound's
 * queue; NxTable_Prepare makes what is left at once. */
bool NxTable_PrepareStep(int table, int width, int height);
void NxTable_Prepare(int table, int width, int height);
/* A flat image at a rectangle of the current target (width x height), in
 * pixels from its top-left corner. */
void NxTable_DrawImage(struct NxGfxTexture *texture, float x, float y, float w, float h, int width, int height);
/* The part of it between (uv[0], uv[1]) and (uv[2], uv[3]). */
void NxTable_DrawImagePart(struct NxGfxTexture *texture, const float uv[4], float x, float y, float w, float h,
                           int width, int height);
/* The same, blended by its alpha over what is there. */
void NxTable_DrawImageOver(struct NxGfxTexture *texture, const float uv[4], float x, float y, float w, float h,
                           int width, int height);
/* Height of the ramp surface around a board position (0 off the ramps). */
float NxTable_RampHeightAt(float x, float y);

/* GBA graphics decoded on the CPU into RGBA8888 (nx_gba_layers.c). */
/* A text background whole (256 x rows*8 pixels), as BG3 of the board. */
void NxGba_DecodeBoardLayer(const NxBoardFrame *frame, unsigned bg, unsigned rows, uint32_t *out);
/* One pixel of BG3 (board coordinates) as its palette index, 16 * bank +
 * colour (0: none); plain: the board's own art (plainRows, every lamp off),
 * which a frame without plainRows does not have. */
unsigned NxGba_BoardIndex(const NxBoardFrame *frame, bool plain, unsigned x, unsigned y);
/* The GBA screen's overlay (240x160): BG0 and the screen sprites, over
 * transparency; parts says which (NX_OVERLAY_*). */
enum
{
    NX_OVERLAY_BG0 = 1,
    NX_OVERLAY_SPRITES = 2,
    NX_OVERLAY_ALL = 3,
};
void NxGba_DecodeOverlay(const NxBoardFrame *frame, unsigned parts, uint32_t *out);
/* The lens (NxBoardFrame.lensAlpha), 240 pixels wide and rows (160 or more)
 * tall: the GBA screen's 160 lines of BG1 from row top, over transparency;
 * the rows above and below repeat the scan lines of its first and last three
 * lines, in step with them (they run on to the screen's edges). */
void NxGba_DecodeLens(const NxBoardFrame *frame, unsigned top, unsigned rows, uint32_t *out);
/* Sprites drawn as the GBA would into an image (stride pixels per row),
 * relative to (originX, originY); affine: the 32 OAM matrices. */
void NxGba_DrawSprites(const uint8_t *vram, const uint16_t *objPalette, bool mapping1d, const NxTableSprite *sprites,
                       unsigned count, const int16_t (*affine)[4], int originX, int originY, uint32_t *out,
                       int width, int height, int stride);

/* The same on the GPU (nx_gpu_gba.c), into nx_gfx textures: the frame's GBA
 * memory goes up once (Upload), then each target is drawn from it. Board
 * layers are 256x512, the overlay 240x160; sprites go to any RGBA8 texture
 * between Begin and End. They leave their own target set.
 * A target is left as it is, and false returned, when nothing it is drawn
 * from changed since it was last drawn into that texture. */
bool NxGpuGba_Init(void);
void NxGpuGba_Shutdown(void);
void NxGpuGba_Upload(const NxBoardFrame *frame);
bool NxGpuGba_BoardLayer(unsigned bg, struct NxGfxTexture *texture);
/* BG3 from the board's own art (NxBoardFrame.plainRows): the playfield with
 * every lamp off, in the frame's palette. */
bool NxGpuGba_BoardPlain(struct NxGfxTexture *texture);
/* Returns whether the combined picture was redrawn. */
bool NxGpuGba_Overlays(struct NxGfxTexture *combined, struct NxGfxTexture *hud, struct NxGfxTexture *sprites);
/* Keep full 160-row combined overlay redraws when comparing against the CPU reference. */
void NxGpuGba_SetFullOverlay(bool full);
void NxGpuGba_BeginSprites(struct NxGfxTexture *texture, int width, int height, const int16_t (*affine)[4]);
void NxGpuGba_AddSprites(const NxTableSprite *sprites, unsigned count, int originX, int originY);
bool NxGpuGba_EndSprites(void);
/* A target read back (rows bottom-up, as GL gives them: row 0 is GBA row 0). */
void NxGpuGba_ReadTarget(struct NxGfxTexture *texture, int width, int height, uint32_t *out);

#endif
