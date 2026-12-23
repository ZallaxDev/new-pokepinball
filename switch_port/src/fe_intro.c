/*
 * The remastered intro (fe_intro.h).
 *
 * The timeline is src/intro.c's, ported step for step so every position,
 * speed and timer is the original's (the GBA's own numbers; its tables are
 * copied below from data/rom_2.s). What the GBA showed with backgrounds,
 * sprites and palette tricks is a short list here: four background layers
 * (art that repeats as a GBA background wraps, placed by its scroll) and
 * the sprite groups drawn (art placed at the group's base, scaled where the
 * original used a rotation/scaling matrix), each drawn with a tint for the
 * palette fades, then the screen's brightening (the GBA's BLDY).
 *
 * Frames: the original computes a frame, then its VBlank callback hands the
 * scroll and sprites to the hardware for the next one, while fades write
 * the brightness straight to the hardware. FrameBoundary keeps that: what
 * is drawn is the state computed one boundary earlier with the brightness
 * of now. Blocking fades (FadeInScreen, FlashWhiteTransitionOut...) become
 * a few boundaries in a row before the rest of the step runs.
 *
 * Art: each layer and sprite frame has a name ("s2_bg1", "title_36"); its
 * hand-drawn SVG (switch_port/art/intro/NAME.svg) is drawn in the units of
 * the original's layer (whole background map) or sprite (base at 0, 0).
 * For now the scenes show the original's pictures, recorded from the ROM
 * and smoothed at build time (tools/intro_pack: intro.pack, carried by the
 * build, or in the data folder); and PINBALL_INTRO_LOG=FILE logs each frame
 * as bridge/nx_intro_ref.c does, to check the timeline against the
 * original.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "fe_art.h"
#include "fe_draw.h"
#include "fe_intro.h"
#include "nx_platform.h"

/* ── The original's tables (data/rom_2.s) ─────────────────────────────── */

/* The game's own (the types as they are used here). */
extern const int16_t gIntroScene1Torchic_BGAnimTiming[8][2]; /* (a number); its last frame */
extern const int16_t gIntroScene5Mudkip_BGAnimTiming[8][2];
extern const int8_t gIntroScene6Chinchou_ScrollVelocity[9][4]; /* velocity x, y; frames; 0 */
extern const uint8_t gIntroScene6Chinchou_BounceFlags[80];
extern const int8_t gIntroScene6Chinchou_EntityMovement[7][4]; /* velocity x, y; frame shown; frame hidden */
/* early velocity x, y; late x, y; (unused); OAM priority; 0, 0 */
extern const int8_t gIntroScene8WailmerLaunch_DebrisMovement[5][8];
extern const int8_t gIntroScene9BallFlight_BallXFrameAdjustTable[90];
#define kTorchicBgAnimTiming gIntroScene1Torchic_BGAnimTiming
#define kMudkipBgAnimTiming gIntroScene5Mudkip_BGAnimTiming
#define kChinchouScrollVelocity gIntroScene6Chinchou_ScrollVelocity
#define kChinchouBounceFlags gIntroScene6Chinchou_BounceFlags
#define kChinchouEntityMovement gIntroScene6Chinchou_EntityMovement
#define kWailmerDebrisMovement gIntroScene8WailmerLaunch_DebrisMovement
#define kBallXFrameAdjust gIntroScene9BallFlight_BallXFrameAdjustTable

/* ── Art ─────────────────────────────────────────────────────────────── */

/* Every picture the intro shows, by name. Backgrounds: the layer's whole
 * map (its size the repeat); sprites: the group with its base at 0, 0. */
enum
{
    A_NONE = -1,
    A_COPYRIGHT,
    A_TITLE0,                  /* title_0 .. title_43: the title text's frames */
    A_TORCHIC_SPEED0 = A_TITLE0 + 44,
    A_TORCHIC_SPEED1,
    A_TORCHIC,
    A_TORCHIC_SHADOW,
    A_TORCHIC_BURST,
    A_S1_BALL0,                /* s1_ball_0 .. 9: the ball as it grows (0: none) */
    A_S1_BG1 = A_S1_BALL0 + 10,
    A_S1_BG2,
    A_S1_BG3,
    A_S2_BG0,
    A_S2_BG1,
    A_S2_BG3,
    A_S3_BG0,
    A_S3_BG1,
    A_S3_BG1A,
    A_S3_BG1B,
    A_S3_BG2,
    A_S3_BG3,
    A_S3_BALL,
    A_S4_BG0,
    A_S4_BG1,
    A_S4_BG3,
    A_S5_BALL0,                /* s5_ball_0 .. 7: the ball as it shrinks */
    A_S5_BG1 = A_S5_BALL0 + 8,
    A_S5_BG2,
    A_S5_BG3,
    A_S5_MUDKIP,
    A_S5_MUDKIP_SHADOW,
    A_S5_BURST,
    A_S6_BG0,
    A_S6_BG1,
    A_S6_BG2,
    A_S6_BG3,
    A_S6_STAR0,                /* s6_star_E_F: entity E's frame F, at E + 6 * F */
    A_S7_BG0 = A_S6_STAR0 + 18,
    A_S7_BG1,
    A_S7_BG2,
    A_S7_BG3,
    A_S7_WAILMER,
    A_S8_BG2,
    A_S8_BALL,
    A_S8_WAILMER,
    A_S8_DEBRIS0,              /* s8_debris_E_F at E + 5 * F */
    A_S9_BG3 = A_S8_DEBRIS0 + 15,
    A_S9_BIGBALL,
    A_S9_BALL1,                /* s9_ball_1 .. 10: the spinning ball */
    A_COUNT = A_S9_BALL1 + 10
};

static char sArtNames[A_COUNT][24];
static int sArtVector[A_COUNT];      /* fe_art id, or -1 */
static int sArtSwap[A_COUNT];        /* NAME_swap: scene 3's palette swap */
/* The original's pictures (LoadRefs): each cut to what it shows, made
 * larger with smoothed edges (fe_smooth.h) at build time, uploaded when the
 * intro starts as palette indices (a quarter of the memory;
 * fe_indexed.frag filters them). Names of one picture share its texture. */
#define REF_FACTOR 4
static NxGfxTexture *sArtRef[A_COUNT];    /* palette indices (NXG_R8) */
static NxGfxTexture *sArtRefPal[A_COUNT]; /* their palette, 256 x 1 */
static bool sArtRefOwner[A_COUNT];   /* this name made the texture */
static float sArtRefOrigin[A_COUNT][2];
static int sArtRefSize[A_COUNT][2];  /* the whole picture (a map's period) */
static int sArtRefCrop[A_COUNT][4];  /* the part kept: x, y, w, h */

static void NameArt(void)
{
#define NAME(i, ...) snprintf(sArtNames[i], sizeof(sArtNames[i]), __VA_ARGS__)
    NAME(A_COPYRIGHT, "copyright");
    for (int i = 0; i < 44; i++)
        NAME(A_TITLE0 + i, "title_%d", i);
    NAME(A_TORCHIC_SPEED0, "torchic_speed0");
    NAME(A_TORCHIC_SPEED1, "torchic_speed1");
    NAME(A_TORCHIC, "torchic");
    NAME(A_TORCHIC_SHADOW, "torchic_shadow");
    NAME(A_TORCHIC_BURST, "torchic_burst");
    for (int i = 0; i < 10; i++)
        NAME(A_S1_BALL0 + i, "s1_ball_%d", i);
    NAME(A_S1_BG1, "s1_bg1");
    NAME(A_S1_BG2, "s1_bg2");
    NAME(A_S1_BG3, "s1_bg3");
    NAME(A_S2_BG0, "s2_bg0");
    NAME(A_S2_BG1, "s2_bg1");
    NAME(A_S2_BG3, "s2_bg3");
    NAME(A_S3_BG0, "s3_bg0");
    NAME(A_S3_BG1, "s3_bg1");
    NAME(A_S3_BG1A, "s3_bg1a");
    NAME(A_S3_BG1B, "s3_bg1b");
    NAME(A_S3_BG2, "s3_bg2");
    NAME(A_S3_BG3, "s3_bg3");
    NAME(A_S3_BALL, "s3_ball");
    NAME(A_S4_BG0, "s4_bg0");
    NAME(A_S4_BG1, "s4_bg1");
    NAME(A_S4_BG3, "s4_bg3");
    for (int i = 0; i < 8; i++)
        NAME(A_S5_BALL0 + i, "s5_ball_%d", i);
    NAME(A_S5_BG1, "s5_bg1");
    NAME(A_S5_BG2, "s5_bg2");
    NAME(A_S5_BG3, "s5_bg3");
    NAME(A_S5_MUDKIP, "s5_mudkip");
    NAME(A_S5_MUDKIP_SHADOW, "s5_mudkip_shadow");
    NAME(A_S5_BURST, "s5_burst");
    NAME(A_S6_BG0, "s6_bg0");
    NAME(A_S6_BG1, "s6_bg1");
    NAME(A_S6_BG2, "s6_bg2");
    NAME(A_S6_BG3, "s6_bg3");
    for (int i = 0; i < 18; i++)
        NAME(A_S6_STAR0 + i, "s6_star_%d_%d", i % 6, i / 6);
    NAME(A_S7_BG0, "s7_bg0");
    NAME(A_S7_BG1, "s7_bg1");
    NAME(A_S7_BG2, "s7_bg2");
    NAME(A_S7_BG3, "s7_bg3");
    NAME(A_S7_WAILMER, "s7_wailmer");
    NAME(A_S8_BG2, "s8_bg2");
    NAME(A_S8_BALL, "s8_ball");
    NAME(A_S8_WAILMER, "s8_wailmer");
    for (int i = 0; i < 15; i++)
        NAME(A_S8_DEBRIS0 + i, "s8_debris_%d_%d", i % 5, i / 5);
    NAME(A_S9_BG3, "s9_bg3");
    NAME(A_S9_BIGBALL, "s9_bigball");
    for (int i = 0; i < 10; i++)
        NAME(A_S9_BALL1 + i, "s9_ball_%d", i + 1);
#undef NAME
}

/* The original's pictures: intro.pack, made at build time from the ROM by
 * tools/intro_pack (its comment has the format), carried by the build, else
 * in the data folder. Each picture is uploaded once, shared by its names. */
static uint32_t Le(const uint8_t *p, int bytes)
{
    uint32_t v = 0;
    for (int i = bytes - 1; i >= 0; i--)
        v = v << 8 | p[i];
    return v;
}

static void LoadRefs(void)
{
    char path[640];
    uint8_t head[16], *names = NULL;
    uint32_t pictures, count, factor;
    int *first = NULL;
    FILE *f;

    snprintf(path, sizeof(path), "intro.pack");
    if ((f = NxPlatform_OpenBundled("intro.pack")) == NULL)
    {
        NxLog_Write(NX_LOG_INFO, "intro: no intro.pack (made from the ROM at build time), drawn art only");
        return;
    }
    if (fread(head, 1, 16, f) != 16 || memcmp(head, "IPK1", 4) != 0 || (factor = Le(head + 4, 4)) != REF_FACTOR
        || (pictures = Le(head + 8, 4)) > 4096 || (count = Le(head + 12, 4)) > 4096
        || (names = malloc((size_t)count * 28)) == NULL || (first = malloc(sizeof(int) * (pictures + 1))) == NULL
        || fread(names, 28, count, f) != count)
        goto done;
    for (uint32_t p = 0; p < pictures; p++)
    {
        uint8_t info[16];
        uint32_t palette[256];
        uint8_t *big;
        int cw, ch;
        if (fread(info, 1, 16, f) != 16 || fread(palette, 4, 256, f) != 256)
            break;
        cw = (int)Le(info + 12, 2), ch = (int)Le(info + 14, 2);
        first[p] = -1;
        if ((big = malloc((size_t)cw * ch * REF_FACTOR * REF_FACTOR)) == NULL)
            break;
        if (fread(big, 1, (size_t)cw * ch * REF_FACTOR * REF_FACTOR, f) != (size_t)cw * ch * REF_FACTOR * REF_FACTOR)
        {
            free(big);
            break;
        }
        for (uint32_t n = 0; n < count; n++)
        {
            char name[25] = {0};
            int art = -1;
            if (Le(names + n * 28 + 24, 4) != p)
                continue;
            memcpy(name, names + n * 28, 24);
            for (int i = 0; i < A_COUNT; i++)
                if (strcmp(sArtNames[i], name) == 0)
                    art = i;
            /* These two are drawn: the copyright's lettering, and scene 1's
             * band, which the original shows before its palette is up. */
            if (art < 0 || sArtRef[art] != NULL || art == A_COPYRIGHT || art == A_S1_BG1)
                continue;
            if (first[p] >= 0)
            {
                sArtRef[art] = sArtRef[first[p]];
                sArtRefPal[art] = sArtRefPal[first[p]];
            }
            else
            {
                sArtRef[art] = NxGfx_CreateTexture(cw * REF_FACTOR, ch * REF_FACTOR, NXG_R8, 1, 0, NXG_SAMPLE_NEAREST, 0);
                sArtRefPal[art] = NxGfx_CreateTexture(256, 1, NXG_RGBA8, 1, 0, NXG_SAMPLE_NEAREST, 0);
                if (sArtRef[art] == NULL || sArtRefPal[art] == NULL)
                {
                    NxGfx_DestroyTexture(&sArtRef[art]);
                    NxGfx_DestroyTexture(&sArtRefPal[art]);
                    continue;
                }
                NxGfx_Upload(sArtRef[art], 0, 0, 0, cw * REF_FACTOR, ch * REF_FACTOR, big, 0);
                NxGfx_Upload(sArtRefPal[art], 0, 0, 0, 256, 1, palette, 0);
                sArtRefOwner[art] = true;
                first[p] = art;
            }
            sArtRefOrigin[art][0] = (int16_t)Le(info, 2), sArtRefOrigin[art][1] = (int16_t)Le(info + 2, 2);
            sArtRefSize[art][0] = (int)Le(info + 4, 2), sArtRefSize[art][1] = (int)Le(info + 6, 2);
            sArtRefCrop[art][0] = (int)Le(info + 8, 2), sArtRefCrop[art][1] = (int)Le(info + 10, 2);
            sArtRefCrop[art][2] = cw, sArtRefCrop[art][3] = ch;
        }
        free(big);
    }
done:
    NxLog_Write(NX_LOG_INFO, "intro: pictures from %s", path);
    free(names);
    free(first);
    fclose(f);
}

static void FindArt(void)
{
    static bool found;

    if (found)
        return;
    found = true;
    NameArt();
    for (int i = 0; i < A_COUNT; i++)
    {
        char swap[32];
        snprintf(swap, sizeof(swap), "%.23s_swap", sArtNames[i]);
        sArtVector[i] = sArtSwap[i] = -1;
        for (int j = 0; j < FE_ART_COUNT; j++)
        {
            if (strcmp(gFeArtNames[j], sArtNames[i]) == 0)
                sArtVector[i] = j;
            if (strcmp(gFeArtNames[j], swap) == 0)
                sArtSwap[i] = j;
        }
    }
    LoadRefs();
}

/* ── The intro's state (src/intro.c's variables) ─────────────────────── */

typedef struct
{
    int16_t posX, posY, velX, velY, animFrame, frameTimer;
} BgParams;

typedef struct
{
    int16_t posX, posY, velX, velY, animFrame, frameTimer;
    int8_t visible;
} Entity;

/* Palette classes: which fades a picture follows. */
enum
{
    PAL_BG,      /* background palettes */
    PAL_BG_BALL, /* scene 1's ball (its own palette slot for a while) */
    PAL_OBJ0,    /* sprite palette 0 (darkened and brightened alone) */
    PAL_OBJ,     /* the other sprite palettes */
};

typedef struct
{
    int16_t art;
    int16_t x, y;      /* the group's base */
    float scale;       /* 1, or the matrix's scale */
    float pivotX, pivotY; /* scaled about base + pivot */
    int8_t dx, dy;     /* drawn moved (a double-size matrix sprite) */
    uint8_t prio;
    uint8_t blend;     /* semi-transparent (BLDALPHA) */
    uint8_t pal;
} Obj;

typedef struct
{
    int16_t art;
    uint8_t prio;
    uint8_t pal;
    uint16_t w, h; /* map size: the repeat */
} Layer;

#define MAX_OBJS 24

/* What the hardware is given at a frame boundary. */
typedef struct
{
    bool on[4];
    Layer layer[4];
    uint16_t bgX[4], bgY[4];
    bool objOn;
    Obj obj[MAX_OBJS];
    int objCount;
    uint8_t blendSrc;      /* BLDALPHA's EVA for blended sprites */
    int bgDark, objDark;   /* DarkenPalette levels (0..32) */
    int ballDark;
    int bgWhite, objWhite; /* BrightenPalette levels (0..32) */
    int fadeBlack[4];      /* the palette's quarters on their way to black (0..32) */
    uint16_t backdrop;     /* BG palette colour 0 (BGR555) */
    bool palSwap;          /* scene 3: BG palettes 0 and 2 swapped */
    int zallax;            /* Zallax Presents: its frame + 1 (0: not shown) */
} Display;

static struct
{
    const FeIntroConfig *config;
    bool active;
    int sub;            /* gMain.subState */
    int8_t sceneIndex;  /* gIntroSceneIndex */
    int16_t frameCounter;
    BgParams bg[4];
    Entity ent[7];
    int32_t scaleX, scaleY;
    uint8_t blendSrc, blendDst;
    int16_t overlayFadeStep;
    int32_t palFadeLevel;
    int16_t animStep;
    int8_t jingleVariant;
    int16_t wailmerScaleX, wailmerScaleY;
    int8_t objWhiteFlash, bgWhiteFlash;
    int8_t chinchouVelocityIndex, chinchouSpawnIndex;
    bool vblank;        /* the VBlank callback runs (frames pass) */

    /* The hardware's side, as the steps set it. */
    Display hw;
    int bldy;           /* brightening, written straight to the hardware */
    bool forcedBlank;

    /* Blocking fades: frames left and the rest of the step. */
    int blockKind, blockFrame;
    void (*blockThen)(void);

    uint16_t newKeys;
    FeSound sounds[FE_INTRO_MAX_SOUNDS];
    int soundCount;
    bool frameDone;
    bool over;
    uint32_t frame;
} s;

static Display sShown, sComputed; /* drawn now; computed at the last boundary */
static int sShownBldy;
static bool sShownBlank;
static FILE *sLog;

static void Sound(FeSoundKind kind, int arg)
{
    if (s.soundCount < FE_INTRO_MAX_SOUNDS)
        s.sounds[s.soundCount++] = (FeSound){kind, arg};
}

static void LogFrame(void)
{
    if (sLog == NULL)
        return;
    fprintf(sLog, "f=%u sub=%d scene=%d fc=%d bldy=%d", s.frame, s.sub, s.sceneIndex, s.frameCounter, s.bldy);
    for (int i = 0; i < 4; i++)
        if (s.hw.on[i] && !s.forcedBlank)
            fprintf(sLog, " bg%d=%d,%d,%d,%s", i, s.hw.layer[i].prio, s.hw.bgX[i], s.hw.bgY[i],
                    s.hw.layer[i].art >= 0 ? sArtNames[s.hw.layer[i].art] : "-");
    if (s.hw.objOn)
        for (int i = 0; i < s.hw.objCount; i++)
            fprintf(sLog, " obj=%s,%d,%d", s.hw.obj[i].art >= 0 ? sArtNames[s.hw.obj[i].art] : "-", s.hw.obj[i].x,
                    s.hw.obj[i].y);
    fprintf(sLog, "\n");
}

/* A VBlank. What the steps write to VRAM, the palette and the display and
 * blend registers is shown at once; the scroll and the sprites go through
 * the VBlank callback (IntroVBlankCallback), so the frame shows the ones
 * computed by the last boundary. */
static void FrameBoundary(void)
{
    LogFrame();
    sShown = s.hw;
    memcpy(sShown.bgX, sComputed.bgX, sizeof(sShown.bgX));
    memcpy(sShown.bgY, sComputed.bgY, sizeof(sShown.bgY));
    memcpy(sShown.obj, sComputed.obj, sizeof(sShown.obj));
    sShown.objCount = sComputed.objCount;
    sShownBldy = s.bldy;
    sShownBlank = s.forcedBlank;
    sComputed = s.hw;
    s.frameDone = true;
    s.frame++;
}

/* ── Hardware-ish helpers (src/util.c, src/display.c) ────────────────── */

static void ClearLayers(void)
{
    for (int i = 0; i < 4; i++)
    {
        s.hw.on[i] = false;
        s.hw.bgX[i] = s.hw.bgY[i] = 0;
    }
}

static void SetLayer(int bg, int art, int prio, int w, int h, int pal)
{
    s.hw.on[bg] = true;
    s.hw.layer[bg] = (Layer){(int16_t)art, (uint8_t)prio, (uint8_t)pal, (uint16_t)w, (uint16_t)h};
}

static void SetBgOffset(int bg, const BgParams *p)
{
    s.hw.bgX[bg] = (uint16_t)p->posX;
    s.hw.bgY[bg] = (uint16_t)p->posY;
}

/* LoadSpriteSets: the sprites shown from now on are the ones added. */
static void ClearObjs(void)
{
    s.hw.objCount = 0;
}

/* OAM order is the sprite sets' order: objects from first on sorted by art
 * id (the ids follow the sets). */
static void SortObjs(int first)
{
    for (int i = first + 1; i < s.hw.objCount; i++)
        for (int j = i; j > first && s.hw.obj[j - 1].art > s.hw.obj[j].art; j--)
        {
            Obj t = s.hw.obj[j];
            s.hw.obj[j] = s.hw.obj[j - 1];
            s.hw.obj[j - 1] = t;
        }
}

static Obj *AddObj(int art, int16_t x, int16_t y, int prio, bool blend, int pal)
{
    Obj *o;

    if (s.hw.objCount == MAX_OBJS)
        return NULL;
    o = &s.hw.obj[s.hw.objCount++];
    *o = (Obj){(int16_t)art, x, y, 1, 0, 0, 0, 0, (uint8_t)prio, blend, (uint8_t)pal};
    return o;
}

enum
{
    BLOCK_NONE,
    BLOCK_FADE_IN_SCREEN,     /* FadeInScreen: 32 frames from white */
    BLOCK_FADE_OUT_SCREEN,    /* FadeOutScreen: 16 frames to white */
    BLOCK_FADE_OUT_TO_BLACK,  /* FadeOutToBlack: 32 frames + 1, palette to black */
    BLOCK_FADE_IN_PALETTES,   /* FadeInWithCustomPalettes: 32 frames from black */
    BLOCK_FLASH_IN,           /* FlashWhiteTransitionIn: 3 frames */
    BLOCK_FLASH_OUT,          /* FlashWhiteTransitionOut: 4 frames */
    BLOCK_DONE,               /* over: the rest of the step to run */
};

static void Block(int kind, void (*then)(void))
{
    s.blockKind = kind;
    s.blockFrame = 0;
    s.blockThen = then;
    if (kind == BLOCK_FADE_IN_SCREEN)
        s.forcedBlank = false;
    else if (kind == BLOCK_FLASH_IN)
    {
        s.forcedBlank = false;
        s.bldy = 16;
    }
    else if (kind == BLOCK_FLASH_OUT || kind == BLOCK_FADE_OUT_SCREEN)
        s.bldy = 0;
    else if (kind == BLOCK_FADE_IN_PALETTES)
    {
        s.forcedBlank = false;
        for (int i = 0; i < 4; i++)
            s.hw.fadeBlack[i] = 32;
    }
}

/* InterpolatePaletteStep(i)'s quarter of the palette: 0, 2, 1, 3 (BG low,
 * OBJ low, BG high, OBJ high), to (i & ~3) + 4 32nds of the way. */
static void InterpolateStep(int i, bool toBlack)
{
    static const int kQuarter[4] = {0, 2, 1, 3};
    int amount = (i & ~3) + 4;
    s.hw.fadeBlack[kQuarter[i & 3]] = toBlack ? amount : 32 - amount;
}

/* The fades step through MainLoopIter: a frame only while the VBlank
 * callback runs (after EndIntro, Intro_State4's fade takes none). */
static void Boundary(void)
{
    if (s.vblank)
        FrameBoundary();
}

/* One frame of the blocking fade; true when it is over. */
static bool RunBlock(void)
{
    int i = s.blockFrame++;

    switch (s.blockKind)
    {
    case BLOCK_FADE_IN_SCREEN:
        s.bldy = 15 - i / 2;
        Boundary();
        if (i == 31)
            s.bldy = 0;
        return i == 31;
    case BLOCK_FADE_OUT_SCREEN:
        s.bldy = i + 1;
        Boundary();
        if (i == 15)
        {
            s.forcedBlank = true;
            ClearLayers();
            s.bldy = 0;
        }
        return i == 15;
    case BLOCK_FADE_OUT_TO_BLACK:
    case BLOCK_FADE_IN_PALETTES:
        if (i < 32)
        {
            /* The palette written after the boundary shows on the next. */
            Boundary();
            InterpolateStep(i, s.blockKind == BLOCK_FADE_OUT_TO_BLACK);
            if (i == 31)
                for (int q = 0; q < 4; q++)
                    s.hw.fadeBlack[q] = s.blockKind == BLOCK_FADE_OUT_TO_BLACK ? 32 : 0;
            return s.blockKind == BLOCK_FADE_IN_PALETTES && i == 31;
        }
        Boundary(); /* FadeOutToBlack's last MainLoopIter */
        return true;
    case BLOCK_FLASH_IN:
        s.bldy = i == 0 ? 16 : i == 1 ? 8 : 0;
        Boundary();
        if (i == 2)
            s.bldy = 0;
        return i == 2;
    case BLOCK_FLASH_OUT:
        if (i < 3)
        {
            s.bldy = i * 8;
            Boundary();
            if (i == 2)
                ClearLayers(); /* VRAM cleared, scroll registers zeroed */
            return false;
        }
        Boundary();
        return true;
    }
    return true;
}

/* ── Zallax Presents (where the Game Boy Player screen was) ──────────── */

/* The logo builds itself on white: the dots spring out of the centre, the
 * two hooks turn in and lock into the diamond, the bar draws across, a
 * light sweeps the mark; the wordmark rises letter by letter and PRESENTS
 * closes up; then everything goes to white, as the Game Boy Player screen
 * did, for the copyright to come out of. Pieces and pivots:
 * scripts/zallax_logo.py (the art is written placed; these move it). */
enum
{
    ZALLAX_FRAMES = 216,    /* to the last white frame */
    ZALLAX_OUT = 180,       /* the fade to white starts */
};

static void ZallaxStep(void)
{
    int f = s.frame;

    s.hw.zallax = f + 1;
    s.hw.backdrop = 0x7FFF;
    s.forcedBlank = false;
    if (f < ZALLAX_OUT)
        s.bldy = 0;
    else
    {
        float t = (f - ZALLAX_OUT) / 30.0f;
        s.bldy = t >= 1 ? 16 : (int)(16 * t * t + 0.5f);
    }
    FrameBoundary();
    if (f == ZALLAX_FRAMES - 1)
    {
        s.bldy = 16;
        s.hw.zallax = 0;
        ClearLayers();
        s.sub = 0;
        s.sceneIndex = -1; /* Intro_State0 next */
    }
}

#define ZALLAX_PI 3.14159265f

static float Clamp01(float v)
{
    return v < 0 ? 0 : v > 1 ? 1 : v;
}

/* Progress of an animation that runs from frame a for n frames. */
static float Span(float f, float a, float n)
{
    return Clamp01((f - a) / n);
}

static float EaseOutCubic(float t)
{
    t = 1 - t;
    return 1 - t * t * t;
}

static float EaseOutQuint(float t)
{
    t = 1 - t;
    return 1 - t * t * t * t * t;
}

static float EaseOutBack(float t)
{
    const float c = 1.70158f;
    t -= 1;
    return 1 + (c + 1) * t * t * t + c * t * t;
}

static float EaseInOutSine(float t)
{
    return 0.5f - 0.5f * cosf(ZALLAX_PI * t);
}

/* m = a * b (as SVG matrices: b applied first). */
static void MatMul(float out[6], const float a[6], const float b[6])
{
    float r[6] = {a[0] * b[0] + a[2] * b[1], a[1] * b[0] + a[3] * b[1], a[0] * b[2] + a[2] * b[3],
                  a[1] * b[2] + a[3] * b[3], a[0] * b[4] + a[2] * b[5] + a[4], a[1] * b[4] + a[3] * b[5] + a[5]};
    memcpy(out, r, sizeof(r));
}

/* Turned by angle (radians) and scaled by sx, sy along the turned axes
 * about (px, py), then moved by (dx, dy). */
static void MatAbout(float m[6], float px, float py, float angle, float sx, float sy, float dx, float dy)
{
    float c = cosf(angle), sn = sinf(angle);
    float a = c * sx, b = sn * sx, cc = -sn * sy, d = c * sy;
    m[0] = a, m[1] = b, m[2] = cc, m[3] = d;
    m[4] = px - (a * px + cc * py) + dx;
    m[5] = py - (b * px + d * py) + dy;
}

/* Scaled by k along the direction at angle th (and not across it) about p. */
static void MatStretch(float m[6], float px, float py, float th, float k)
{
    float c = cosf(th), sn = sinf(th);
    float a = 1 + (k - 1) * c * c, b = (k - 1) * c * sn, d = 1 + (k - 1) * sn * sn;
    m[0] = a, m[1] = b, m[2] = b, m[3] = d;
    m[4] = px - (a * px + b * py);
    m[5] = py - (b * px + d * py);
}

static FeTint ZTint(float alpha)
{
    FeTint t = FE_TINT_NONE;
    t.alpha = Clamp01(alpha);
    return t;
}

/* A band of light at position pos (design units along (dx, dy) from
 * (cx, cy)), half width w. */
static void Sheen(FeTint *t, float cx, float cy, float dx, float dy, float pos, float w, float strength)
{
    float n = sqrtf(dx * dx + dy * dy);
    dx /= n * w, dy /= n * w;
    t->sheen[0] = dx, t->sheen[1] = dy;
    t->sheen[2] = -(dx * cx + dy * cy) - pos / w;
    t->sheen[3] = strength;
}

static void DrawZallax(float f)
{
    /* Pivots: the mark's centre, the dots' places, the wordmark's rows. */
    const float cx = 120.0f, cy = 61.789f;
    const float dotX[2] = {141.717f, 98.283f}, dotY[2] = {44.119f, 79.459f};
    const float wordBase = 118.694f;
    const float barAngle = -11.1f * ZALLAX_PI / 180;
    float world[6], m[6], local[6];
    float push, out;
    FeTint t;

    /* The whole logo: a slow push in, a little more on the way out. */
    push = 0.955f + 0.045f * EaseInOutSine(Span(f, 0, ZALLAX_OUT));
    out = Span(f, ZALLAX_OUT, 36);
    push *= 1 + 0.035f * out * out;
    MatAbout(world, 120, 80, 0, push, push, 0, 0);

    /* The burst ring as the hooks lock. */
    {
        float r = Span(f, 50, 34);
        if (r > 0 && r < 1)
        {
            float k = 0.35f + 0.75f * EaseOutCubic(r);
            MatAbout(local, cx, cy, 0, k, k, 0, 0);
            MatMul(m, world, local);
            FeDraw_Art(FE_ART_ZALLAX_RING, m, ZTint(0.45f * (1 - r) * (1 - r)));
        }
    }

    /* The hooks: half a turn in, from further out, locking at frame 58. */
    for (int i = 0; i < 2; i++)
    {
        float h = Span(f, 18, 40);
        float e = EaseOutQuint(h);
        float away = (1 - e) * 26 * (i == 0 ? 1 : -1);
        float k = 0.55f + 0.45f * e;
        MatAbout(local, cx, cy, -ZALLAX_PI * 0.75f * (1 - e), k, k, away * 0.7071f, away * 0.7071f);
        MatMul(m, world, local);
        t = ZTint(Span(f, 18, 10));
        Sheen(&t, cx, cy, 1, 1.25f, -60 + 120 * EaseInOutSine(Span(f, 64, 34)), 7, 0.6f);
        FeDraw_Art(i == 0 ? FE_ART_ZALLAX_HOOK_A : FE_ART_ZALLAX_HOOK_B, m, t);
    }

    /* The dots: out of the centre with a spring. */
    for (int i = 0; i < 2; i++)
    {
        float d = Span(f, 8 + i * 4, 30);
        float e = EaseOutBack(d);
        float px = cx + (dotX[i] - cx) * e, py = cy + (dotY[i] - cy) * e;
        float k = EaseOutBack(Span(f, 8 + i * 4, 22));
        if (d <= 0)
            continue;
        /* The art is drawn at the dot's place: scale about it, then move. */
        MatAbout(local, dotX[i], dotY[i], 0, k, k, px - dotX[i], py - dotY[i]);
        MatMul(m, world, local);
        t = ZTint(Span(f, 8 + i * 4, 6));
        Sheen(&t, cx, cy, 1, 1.25f, -60 + 120 * EaseInOutSine(Span(f, 64, 34)), 7, 0.6f);
        FeDraw_Art(i == 0 ? FE_ART_ZALLAX_DOT_A : FE_ART_ZALLAX_DOT_B, m, t);
    }

    /* The bar draws out along itself from the centre. */
    {
        float b = EaseOutCubic(Span(f, 44, 24));
        if (b > 0)
        {
            MatStretch(local, cx, cy, barAngle, b);
            MatMul(m, world, local);
            t = ZTint(Span(f, 44, 8));
            Sheen(&t, cx, cy, 1, 1.25f, -60 + 120 * EaseInOutSine(Span(f, 64, 34)), 7, 0.6f);
            FeDraw_Art(FE_ART_ZALLAX_BAR, m, t);
        }
    }

    /* The wordmark, letter by letter: up into place, the triangle last. */
    {
        static const int letters[5] = {FE_ART_ZALLAX_Z, FE_ART_ZALLAX_A, FE_ART_ZALLAX_L, FE_ART_ZALLAX_LAX,
                                       FE_ART_ZALLAX_TRI};
        for (int i = 0; i < 5; i++)
        {
            float l = Span(f, 62 + i * 6, 26);
            float e = EaseOutCubic(l);
            if (l <= 0)
                continue;
            MatAbout(local, 120, wordBase, 0, 1, 1, 0, (1 - e) * 7);
            MatMul(m, world, local);
            t = ZTint(EaseOutCubic(Span(f, 62 + i * 6, 16)));
            Sheen(&t, 120, wordBase, 1, 0.45f, -46 + 92 * EaseInOutSine(Span(f, 112, 36)), 6, 0.45f);
            FeDraw_Art(letters[i], m, t);
        }
    }

    /* PRESENTS: fades in while its letters close up. */
    for (int i = 0; i < 8; i++)
    {
        float p = Span(f, 96 + i * 2, 40);
        float e = EaseOutCubic(p);
        if (p <= 0)
            continue;
        MatAbout(local, 120, 0, 0, 1, 1, (i - 3.5f) * 2.4f * (1 - e), 0);
        MatMul(m, world, local);
        FeDraw_Art(FE_ART_ZALLAX_PRESENTS_0 + i, m, ZTint(EaseOutCubic(Span(f, 96 + i * 2, 24))));
    }
}

/* ── Intro_State0..4 ─────────────────────────────────────────────────── */

static void EnableVBlank(void)
{
    s.vblank = true;
}

static void DisableVBlank(void)
{
    s.vblank = false;
}

static void SetMainStateTitle(void)
{
    s.over = true;
}

static void State0Done(void)
{
    s.sub++;
}

static void Intro_State0(void)
{
    s.forcedBlank = true;
    ClearLayers();
    ClearObjs();
    s.hw.objOn = false;
    SetLayer(1, A_COPYRIGHT, 1, 256, 256, PAL_BG);
    s.hw.backdrop = 0x0000; /* the copyright map covers the GBA backdrop in black */
    s.frameCounter = 0;
    s.sceneIndex = 0;
    EnableVBlank();
    Block(BLOCK_FADE_IN_SCREEN, State0Done);
}

static void Intro_State1(void)
{
    if (++s.frameCounter > 0x78)
    {
        s.frameCounter = 0;
        s.sub++;
    }
}

static void State2Done(void)
{
    DisableVBlank();
    s.sub++;
}

static void Intro_State2(void)
{
    Block(BLOCK_FADE_OUT_TO_BLACK, State2Done);
}

static void State4Done(void)
{
    Sound(FE_SOUND_STOP_ALL, 0);
    DisableVBlank();
    SetMainStateTitle();
}

static void Intro_State4(void)
{
    Block(BLOCK_FADE_OUT_SCREEN, State4Done);
}

/* ── Scene 1: the title's letters, Torchic ───────────────────────────── */

static int sBallVariant; /* scene 1: copies of the ball's tiles made */
static int sBallTiles;   /* 0: the small ball's rectangle, 1: the big one */

static void Scene1Layers(void)
{
    SetLayer(0, A_S1_BALL0 + sBallVariant, 0, 256, 256, PAL_BG_BALL);
}

static void IntroScene1Torchic_InitVars(void)
{
    s.ent[1] = (Entity){0x78, 0x50, 0, 0, 0, 0, true};
    s.ent[3].posX = 0x9c, s.ent[3].posY = 0x92, s.ent[3].visible = false, s.ent[3].frameTimer = 0;
    s.ent[2].posX = 0x9d, s.ent[2].posY = 0x93, s.ent[2].visible = false;
    s.ent[4].posX = 0x80, s.ent[4].posY = 0x80, s.ent[4].visible = true;
    s.bg[0].posX = (int16_t)0xffa8, s.bg[0].posY = (int16_t)0xffca, s.bg[0].animFrame = 0, s.bg[0].frameTimer = 0;
    s.bg[1].posX = 0x100, s.bg[1].posY = 0, s.bg[1].animFrame = 0;
    s.bg[3].posX = 0xfb, s.bg[3].posY = 0, s.bg[3].animFrame = 0;
    s.bg[2].posX = 0, s.bg[2].posY = 0;
    s.ent[0] = (Entity){0x78, 0x50, s.ent[0].velX, s.ent[0].velY, 0, 0, true};
    s.blendSrc = 0;
    s.blendDst = 0x10;
    s.overlayFadeStep = 0;
    s.scaleX = 0x100;
    s.scaleY = 0x100;
    s.frameCounter = 0;
    s.animStep = 0;
    s.palFadeLevel = 0x20;
    s.jingleVariant = 8;
}

static void Scene1Offsets(void)
{
    SetBgOffset(0, &s.bg[0]);
    SetBgOffset(1, &s.bg[3]);
    SetBgOffset(2, &s.bg[1]);
    SetBgOffset(3, &s.bg[2]);
}

static void Scene1LoadDone(void)
{
    /* OBJ palettes loaded, sprite palette 0 cleared. */
    for (int q = 0; q < 4; q++)
        s.hw.fadeBlack[q] = 0;
    s.hw.objDark = 32;
    s.sceneIndex++;
}

static void IntroScene1_00_Load(void)
{
    ClearLayers();
    ClearObjs();
    s.hw.objOn = true;
    sBallVariant = 0;
    sBallTiles = 0;
    Scene1Layers();
    SetLayer(1, A_S1_BG1, 1, 512, 256, PAL_BG);
    SetLayer(2, A_S1_BG2, 2, 512, 256, PAL_BG);
    SetLayer(3, A_S1_BG3, 3, 256, 256, PAL_BG);
    s.hw.backdrop = 0x36CD;
    s.hw.bgDark = 32; /* DarkenPalette(..., 0x20): the backgrounds black */
    s.hw.ballDark = 32;
    s.hw.objDark = 0;
    s.hw.bgWhite = s.hw.objWhite = 0;
    IntroScene1Torchic_InitVars();
    Scene1Offsets();
    EnableVBlank();
    Block(BLOCK_FADE_IN_PALETTES, Scene1LoadDone);
}

static void RenderTitleSprite(void)
{
    ClearObjs();
    if (s.ent[0].visible)
        AddObj(A_TITLE0 + s.ent[0].animFrame, s.ent[0].posX, s.ent[0].posY, 0, false, PAL_OBJ);
}

static void RenderScaledTitle(void)
{
    Obj *o;

    ClearObjs();
    if (s.ent[0].visible && (o = AddObj(A_TITLE0 + 36, s.ent[0].posX, s.ent[0].posY, 0, false, PAL_OBJ)) != NULL)
    {
        /* Each 32x16 piece (at kTorchicScaleOffsets) scaled about its
         * centre and placed at its offset scaled: the whole is scaled about
         * base + (16, 8). */
        o->scale = s.scaleX / 256.0f;
        o->pivotX = 16, o->pivotY = 8;
    }
}

static void RenderAllSprites1(void)
{
    s.hw.blendSrc = s.blendSrc;
    ClearObjs();
    /* LoadSpriteSets order (OAM order): speed lines (set 0 or 1), Torchic
     * (2), its shadow (3), the burst (48). */
    if (s.ent[1].visible)
        AddObj(s.ent[1].animFrame ? A_TORCHIC_SPEED1 : A_TORCHIC_SPEED0, s.ent[1].posX, s.ent[1].posY, 0, true,
               PAL_OBJ);
    if (s.ent[3].visible)
        AddObj(A_TORCHIC, s.ent[3].posX, s.ent[3].posY, 1, false, PAL_OBJ);
    if (s.ent[2].visible)
        AddObj(A_TORCHIC_SHADOW, s.ent[2].posX, s.ent[2].posY, 1, true, PAL_OBJ);
    if (s.ent[4].visible)
        AddObj(A_TORCHIC_BURST, s.ent[4].posX, s.ent[4].posY, 2, false, PAL_OBJ0);
}

static void IntroScene1_01_TitleLetterBounceReveal(void)
{
    RenderTitleSprite();
    if (s.ent[0].animFrame == 0x24)
    {
        if (++s.ent[0].frameTimer > 27)
        {
            s.ent[0].frameTimer = 0;
            s.animStep = 0;
            s.sceneIndex++;
        }
    }
    else
    {
        if (++s.ent[0].frameTimer > 1)
        {
            s.ent[0].frameTimer = 0;
            s.ent[0].animFrame++;
        }
        if (s.animStep < 10 && s.frameCounter >= s.config->jingle[s.animStep][1])
        {
            Sound(FE_SOUND_SONG, s.config->jingle[s.animStep][0]);
            s.animStep++;
        }
    }
}

static void IntroScene1_02_TitleRecede(void)
{
    s.scaleX -= 0x10;
    s.scaleY -= 0x10;
    s.ent[0].posX--;
    if (s.scaleX < 0x20)
    {
        s.ent[0].frameTimer = 0;
        s.ent[0].animFrame = 0x25;
        s.sceneIndex++;
    }
    RenderScaledTitle();
}

static void IntroScene1_03_1PxText(void)
{
    if (++s.ent[0].frameTimer > 3)
    {
        s.ent[0].frameTimer = 0;
        s.ent[0].posX = 0x78;
        s.ent[0].posY = 0x58;
        s.ent[0].visible = true;
        Sound(FE_SOUND_SONG, s.config->sparkle);
        s.sceneIndex++;
    }
}

static void IntroScene1_04_LargeSparkle(void)
{
    if (s.ent[0].animFrame == 43)
    {
        if (++s.ent[0].frameTimer > 1)
        {
            s.ent[0].visible = false;
            s.hw.ballDark = 0; /* the ball's palette slot loaded undarkened */
            Sound(FE_SOUND_SONG, s.config->opening);
            s.sceneIndex++;
        }
    }
    else if (++s.ent[0].frameTimer > 1)
    {
        s.ent[0].frameTimer = 0;
        s.ent[0].animFrame++;
    }
    RenderTitleSprite();
}

static void CopyBall(int variant, int tiles)
{
    sBallVariant = variant;
    sBallTiles = tiles;
    Scene1Layers();
}

static void IntroScene1_05_SpeedLineFadeIn(void)
{
    if (s.frameCounter % 3 == 0)
    {
        if (s.overlayFadeStep < 8)
        {
            s.overlayFadeStep++;
            s.blendSrc++;
            s.blendDst--;
        }
        else
        {
            CopyBall(1, 0);
            s.sceneIndex++;
        }
        s.ent[1].animFrame = 1 - s.ent[1].animFrame;
    }
    RenderAllSprites1();
}

static void IntroScene1_06_BrightenPokeball(void)
{
    if (s.palFadeLevel > 0)
    {
        s.palFadeLevel -= 2;
        if (s.palFadeLevel < 1)
            s.palFadeLevel = 0;
        s.hw.bgDark = s.palFadeLevel;
        s.hw.ballDark = s.palFadeLevel;
        s.hw.objDark = s.palFadeLevel;
    }
    if (s.frameCounter % 3 == 0)
        s.ent[1].animFrame = 1 - s.ent[1].animFrame;
    s.bg[0].posX--;
    if (s.frameCounter % 2 == 0)
        s.bg[0].posY--;
    SetBgOffset(0, &s.bg[0]);
    if (++s.bg[0].frameTimer > kTorchicBgAnimTiming[s.bg[0].animFrame][1])
    {
        CopyBall(2 + s.bg[0].animFrame, 0);
        if (++s.bg[0].animFrame > 3)
        {
            s.ent[3].visible = true;
            s.ent[2].visible = true;
            s.ent[1].visible = false;
            s.bg[1].animFrame = 0;
            s.sceneIndex++;
        }
    }
    RenderAllSprites1();
}

static void IntroScene1_07_TorchicRiseAndBGSplit(void)
{
    s.ent[3].posX -= 0xE;
    s.ent[3].posY -= 0xD;
    s.bg[3].posX -= 0x10;
    s.bg[3].posY++;
    s.bg[1].posX -= 0x10;
    s.ent[2].posX -= 0xE;
    s.ent[2].posY -= 0xD;
    s.ent[4].posX += 0xB;
    s.ent[4].posY -= 0x2;
    if (s.frameCounter % 2 == 0)
    {
        s.bg[0].posX--;
        s.bg[0].posY--;
    }
    if (++s.bg[0].frameTimer > kTorchicBgAnimTiming[s.bg[0].animFrame & 7][1])
    {
        CopyBall(2 + s.bg[0].animFrame, s.bg[0].animFrame < 7 ? 0 : 1);
        s.bg[0].animFrame++;
    }
    s.bg[1].animFrame++;
    if (s.bg[1].animFrame > 9)
    {
        s.bg[1].animFrame = 0;
        s.sceneIndex += 2;
    }
    RenderAllSprites1();
    SetBgOffset(0, &s.bg[0]);
    SetBgOffset(1, &s.bg[3]);
    SetBgOffset(2, &s.bg[1]);
}

static void Nothing(void)
{
}

static void IntroScene1_09_OrangeTextScrolls(void)
{
    s.bg[2].posX++;
    if (s.frameCounter % 2 == 0)
    {
        s.ent[3].posX--;
        s.ent[3].posY--;
        s.ent[2].posX -= 2;
        s.ent[2].posY -= 2;
    }
    RenderAllSprites1();
    SetBgOffset(3, &s.bg[2]);
    s.ent[3].frameTimer++;
    if (s.ent[3].frameTimer > 0x14)
    {
        s.ent[3].frameTimer = 0;
        s.sceneIndex += 3;
    }
}

static void FlashDone(void)
{
    DisableVBlank();
    s.sceneIndex++;
}

static void FlashWhite(void)
{
    Block(BLOCK_FLASH_OUT, FlashDone);
}

static void ResetTilemap(void)
{
    for (int i = 0; i < 4; i++)
        s.hw.bgX[i] = s.hw.bgY[i] = 0;
    s.sceneIndex++;
}

/* ── Scene 2: Pichu and Pikachu ──────────────────────────────────────── */

static void Scene2Offsets(void)
{
    SetBgOffset(0, &s.bg[0]);
    SetBgOffset(1, &s.bg[1]);
    SetBgOffset(3, &s.bg[2]);
}

static void FlashInDone2(void)
{
    s.sceneIndex += 2;
}

static void FlashInDone1(void)
{
    s.sceneIndex++;
}

static void LoadCommon(bool obj)
{
    ClearLayers();
    s.hw.objOn = obj;
    s.hw.bgDark = s.hw.objDark = s.hw.ballDark = 0;
    s.hw.bgWhite = s.hw.objWhite = 0;
    s.hw.palSwap = false;
    for (int q = 0; q < 4; q++)
        s.hw.fadeBlack[q] = 0;
}

static void IntroScene2_14_Load(void)
{
    LoadCommon(false);
    s.hw.backdrop = 0x03A0;
    SetLayer(0, A_S2_BG0, 0, 512, 512, PAL_BG);
    SetLayer(1, A_S2_BG1, 1, 512, 512, PAL_BG);
    SetLayer(3, A_S2_BG3, 3, 256, 256, PAL_BG);
    s.bg[0] = (BgParams){0x1C, (int16_t)0xFF2C, 0, 0xE, s.bg[0].animFrame, s.bg[0].frameTimer};
    s.bg[1] = (BgParams){(int16_t)0xFF5C, (int16_t)0xFF08, 0, 0x10, s.bg[1].animFrame, s.bg[1].frameTimer};
    s.bg[2].posX = 0, s.bg[2].posY = 0, s.bg[2].animFrame = 0;
    s.frameCounter = 0;
    s.animStep = 0;
    Scene2Offsets();
    EnableVBlank();
    Block(BLOCK_FLASH_IN, FlashInDone2);
}

static void IntroScene2_16_PikaPairRising(void)
{
    s.bg[0].posY += s.bg[0].velY;
    s.bg[1].posY += s.bg[1].velY;
    s.bg[2].posX--;
    s.bg[2].posY--;
    s.bg[0].posX--;
    s.bg[1].posX++;
    if (s.frameCounter % 2 == 0)
    {
        s.bg[0].velY--;
        s.bg[1].velY--;
    }
    Scene2Offsets();
    if (++s.bg[2].animFrame > 0x27)
    {
        s.bg[2].animFrame = 0;
        s.sceneIndex += 2;
    }
}

static void IntroScene2_18_FlashWhite(void)
{
    s.bg[0].posY++;
    s.bg[1].posY++;
    s.bg[2].posX--;
    s.bg[2].posY--;
    s.bg[0].posX--;
    s.bg[1].posX++;
    if (s.frameCounter % 2 == 0)
    {
        s.bg[0].velY--;
        s.bg[1].velY--;
    }
    Scene2Offsets();
    FlashWhite();
}

/* ── Scene 3: Treecko, the flipper and the ball ──────────────────────── */


static void Scene3Offsets(int count)
{
    for (int i = 0; i < count; i++)
        SetBgOffset(i, &s.bg[i]);
}

static void RenderPokeball3(void)
{
    s.hw.blendSrc = 8;
    ClearObjs();
    AddObj(A_S3_BALL, s.ent[0].posX, s.ent[0].posY, 1, false, PAL_OBJ);
}

static void IntroScene3_20_Load(void)
{
    LoadCommon(true);
    s.hw.backdrop = 0x36CD;
    SetLayer(0, A_S3_BG0, 0, 512, 256, PAL_BG);
    SetLayer(1, A_S3_BG1, 1, 256, 256, PAL_BG);
    SetLayer(2, A_S3_BG2, 2, 512, 256, PAL_BG);
    SetLayer(3, A_S3_BG3, 3, 256, 256, PAL_BG);
    s.bg[0].posX = 0x2C, s.bg[0].posY = (int16_t)0xFF8E;
    s.ent[0].posX = (int16_t)0xFFD4, s.ent[0].posY = 0x72;
    s.bg[1].posX = (int16_t)0xFFCE, s.bg[1].posY = 0x1E;
    s.bg[2].posX = 0, s.bg[2].posY = 0, s.bg[2].animFrame = 0;
    s.bg[3].posX = 0, s.bg[3].posY = 0;
    s.frameCounter = 0;
    s.animStep = 0;
    RenderPokeball3();
    Scene3Offsets(4);
    EnableVBlank();
    Block(BLOCK_FLASH_IN, FlashInDone1);
}

static void IntroScene3_21_MoveTreeckoFlipperBallAndSplit(void)
{
    s.bg[0].posX -= 0x11;
    s.bg[0].posY += 0xA;
    s.ent[0].posX += 0x11;
    s.ent[0].posY -= 0xA;
    s.bg[2].posX += 0x10;
    s.bg[1].posX += 0x4;
    s.bg[1].posY -= 0x8;
    if (++s.bg[2].animFrame > 9)
    {
        s.bg[2].animFrame = 0;
        s.sceneIndex++;
    }
    RenderPokeball3();
    Scene3Offsets(3);
}

static void IntroScene3_22_FlipperHitTextScroll(void)
{
    s.bg[3].posX--;
    if (s.frameCounter % 2 == 0)
    {
        s.bg[0].posX--;
        s.bg[0].posY++;
        s.ent[0].posX += 2;
        s.ent[0].posY -= 2;
    }
    if (s.frameCounter % 3 == 0)
        s.hw.palSwap = !s.hw.palSwap; /* red and yellow trade places */
    SetBgOffset(0, &s.bg[0]);
    SetBgOffset(3, &s.bg[3]);
    RenderPokeball3();
    if (s.bg[2].animFrame == 2 || s.bg[2].animFrame == 4)
    {
        s.hw.layer[1].art = s.bg[2].animFrame == 2 ? A_S3_BG1A : A_S3_BG1B;
        s.bg[1].posX = 0;
        s.bg[1].posY = 0;
        SetBgOffset(1, &s.bg[1]);
    }
    if (++s.bg[2].animFrame > 0x1D)
    {
        s.bg[2].animFrame = 0;
        s.sceneIndex += 2;
    }
}

/* ── Scene 4: Plusle and Minun ───────────────────────────────────────── */

static void Scene4Offsets(bool bg3y)
{
    SetBgOffset(0, &s.bg[0]);
    SetBgOffset(1, &s.bg[1]);
    s.hw.bgX[3] = (uint16_t)s.bg[2].posX;
    if (bg3y)
        s.hw.bgY[3] = (uint16_t)s.bg[2].posY;
}

static void IntroScene4_26_Load(void)
{
    LoadCommon(false);
    s.hw.backdrop = 0x03A0;
    SetLayer(0, A_S4_BG0, 0, 512, 512, PAL_BG);
    SetLayer(1, A_S4_BG1, 1, 512, 512, PAL_BG);
    SetLayer(3, A_S4_BG3, 3, 256, 256, PAL_BG);
    s.bg[0] = (BgParams){0x1C, (int16_t)0xFF20, 0, 0xF, s.bg[0].animFrame, s.bg[0].frameTimer};
    s.bg[1] = (BgParams){(int16_t)0xFF64, 0xE0, 0, (int16_t)0xFFF1, s.bg[1].animFrame, s.bg[1].frameTimer};
    s.bg[2].posX = 0, s.bg[2].posY = 0, s.bg[2].animFrame = 0;
    s.frameCounter = 0;
    s.animStep = 0;
    Scene4Offsets(true);
    EnableVBlank();
    Block(BLOCK_FLASH_IN, FlashInDone2);
}

static void Scene4Move(void)
{
    s.bg[0].posY += s.bg[0].velY;
    s.bg[1].posY += s.bg[1].velY;
    s.bg[2].posX--;
    s.bg[0].posX--;
    s.bg[1].posX++;
    if (s.frameCounter % 2 == 0)
    {
        s.bg[0].velY--;
        s.bg[1].velY++;
    }
    Scene4Offsets(false);
}

static void IntroScene4_28_PlusleMinunTextScroll(void)
{
    Scene4Move();
    if (0x27 < ++s.bg[2].animFrame)
    {
        s.bg[2].animFrame = 0;
        s.sceneIndex += 2;
    }
}

static void IntroScene4_30_FlashWhite(void)
{
    Scene4Move();
    FlashWhite();
}

/* ── Scene 5: Mudkip and the ball ────────────────────────────────────── */

static int sBall5Variant;

static void RenderAllSprites5(void)
{
    s.hw.blendSrc = 8;
    ClearObjs();
    AddObj(A_S5_MUDKIP, s.ent[1].posX, s.ent[1].posY, 1, false, PAL_OBJ);
    AddObj(A_S5_MUDKIP_SHADOW, s.ent[0].posX, s.ent[0].posY, 1, true, PAL_OBJ);
    AddObj(A_S5_BURST, s.ent[2].posX, s.ent[2].posY, 2, false, PAL_OBJ);
}

static void Scene5Ball(int variant)
{
    sBall5Variant = variant;
    s.hw.layer[0].art = (int16_t)(A_S5_BALL0 + variant);
}

static void IntroScene5_32_Load(void)
{
    LoadCommon(true);
    s.hw.backdrop = 0x36CD;
    SetLayer(0, A_S5_BALL0, 0, 256, 256, PAL_BG);
    SetLayer(1, A_S5_BG1, 1, 512, 256, PAL_BG);
    SetLayer(2, A_S5_BG2, 2, 512, 256, PAL_BG);
    SetLayer(3, A_S5_BG3, 3, 256, 256, PAL_BG);
    s.ent[1].posX = 0xB4, s.ent[1].posY = (int16_t)0xFFBC;
    s.ent[0].posX = 0xB4, s.ent[0].posY = (int16_t)0xFFBC;
    s.ent[2].posX = 0x80, s.ent[2].posY = 0x88;
    s.bg[0].posX = (int16_t)0xFF58, s.bg[0].posY = (int16_t)0xFF98;
    s.bg[0].animFrame = 0, s.bg[0].frameTimer = 0, s.bg[0].velX = 0;
    Scene5Ball(0);
    s.bg[1].posX = 0xA5, s.bg[1].posY = 0, s.bg[1].animFrame = 0;
    s.bg[2].posX = 0xA0, s.bg[2].posY = 0, s.bg[2].animFrame = 0;
    s.bg[3].posX = 0, s.bg[3].posY = 0;
    s.frameCounter = 0;
    s.animStep = 0;
    RenderAllSprites5();
    Scene3Offsets(4);
    EnableVBlank();
    Block(BLOCK_FLASH_IN, FlashInDone1);
}

static void IntroScene5_33_MoveMudkipBallSplit(void)
{
    s.ent[1].posX -= 0x10;
    s.ent[1].posY += 0xA;
    s.ent[0].posX -= 0x10;
    s.ent[0].posY += 0xA;
    s.ent[2].posX += 0x5;
    s.ent[2].posY -= 0x3;
    s.bg[1].posX -= 0x10;
    s.bg[1].posY++;
    s.bg[2].posX -= 0x10;
    s.bg[0].posX += s.bg[0].velX;
    s.bg[0].posY += 0x9;
    s.bg[0].velX++;
    s.bg[0].frameTimer++;
    if (s.bg[0].frameTimer > kMudkipBgAnimTiming[s.bg[0].animFrame & 7][1])
    {
        s.bg[0].animFrame++;
        Scene5Ball(s.bg[0].animFrame & 7);
    }
    RenderAllSprites5();
    Scene3Offsets(3);
    if (++s.bg[2].animFrame > 9)
    {
        s.bg[2].animFrame = 0;
        s.sceneIndex++;
    }
}

static void IntroScene5_34_MoveMudkipBallTextScroll(void)
{
    if (++s.bg[0].frameTimer > kMudkipBgAnimTiming[s.bg[0].animFrame & 7][1] && s.bg[0].animFrame < 7)
    {
        s.bg[0].animFrame++;
        Scene5Ball(s.bg[0].animFrame);
    }
    RenderAllSprites5();
    s.bg[3].posX++;
    if (s.frameCounter % 2 == 0)
    {
        s.ent[1].posX--;
        s.ent[1].posY++;
        s.ent[0].posX -= 2;
        s.ent[0].posY += 2;
    }
    Scene3Offsets(4);
    if (++s.bg[3].animFrame > 29)
    {
        s.bg[3].animFrame = 0;
        s.sceneIndex += 2;
    }
}

static void FlashClearSprites(void)
{
    Block(BLOCK_FLASH_OUT, FlashDone);
}

static void IntroScene5_36_FlashWhite(void)
{
    FlashClearSprites();
}

/* ── Scene 6: Chinchou ───────────────────────────────────────────────── */

static void RenderStarSprites6(void)
{
    ClearObjs();
    for (int i = 0; i < 6; i++)
    {
        Entity *e = &s.ent[i];
        if (!e->visible)
            continue;
        e->posX += kChinchouEntityMovement[i][0];
        e->posY += kChinchouEntityMovement[i][1];
        AddObj(A_S6_STAR0 + i + e->animFrame * 6, e->posX, e->posY, 0, false, PAL_OBJ);
        if (++e->frameTimer > 4)
        {
            e->frameTimer = 0;
            if (e->animFrame < 2)
                e->animFrame++;
        }
        if (s.frameCounter == kChinchouEntityMovement[i][3])
            e->visible = false;
    }
    SortObjs(0);
}

static void Scene6Offsets(void)
{
    Scene3Offsets(3);
}

static void IntroScene6_38_Load(void)
{
    static const int16_t kStart[6][2] = {{0x32, 0x3C}, {0x50, 0x3C}, {0x8C, 0x64}, {0xC8, 0x5A}, {0x3C, 0x1E}, {0x96, 0x64}};

    LoadCommon(true);
    s.hw.backdrop = 0x03A0;
    ClearObjs();
    SetLayer(0, A_S6_BG0, 0, 256, 256, PAL_BG);
    SetLayer(1, A_S6_BG1, 1, 512, 512, PAL_BG);
    SetLayer(2, A_S6_BG2, 2, 256, 256, PAL_BG);
    SetLayer(3, A_S6_BG3, 3, 256, 256, PAL_BG);
    s.bg[1].posX = 0x1E, s.bg[1].posY = (int16_t)0xFF6A, s.bg[1].animFrame = 1;
    s.bg[0] = (BgParams){(int16_t)0xFFFE, (int16_t)0xFFFB, 0, 8, s.bg[0].animFrame, s.bg[0].frameTimer};
    s.bg[2] = (BgParams){(int16_t)0xFF90, (int16_t)0xFFD4, 8, 0, s.bg[2].animFrame, s.bg[2].frameTimer};
    s.bg[3].posX = 0, s.bg[3].posY = 0;
    for (int i = 0; i < 6; i++)
    {
        s.ent[i].posX = kStart[i][0], s.ent[i].posY = kStart[i][1];
        s.ent[i].animFrame = 0, s.ent[i].frameTimer = 0, s.ent[i].visible = false;
    }
    s.chinchouVelocityIndex = 0;
    s.frameCounter = 0;
    s.animStep = 0;
    s.chinchouSpawnIndex = 0;
    Scene3Offsets(4);
    EnableVBlank();
    Block(BLOCK_FLASH_IN, FlashInDone1);
}

static void Scene6Bounce(void)
{
    /* The original reads on past the table's 80 bytes into the next one
     * (gIntroScene6Chinchou_EntityMovement, as in ROM) until frame 106. */
    int i = s.frameCounter;
    uint8_t flags = 0;

    if (i >= 0 && i < 80)
        flags = kChinchouBounceFlags[i];
    else if (i >= 80 && i < 80 + 28)
        flags = (uint8_t)kChinchouEntityMovement[(i - 80) / 4][(i - 80) % 4];

    if (flags & 0x10)
    {
        s.bg[0].posY += s.bg[0].velY;
        s.bg[0].velY -= 2;
        if (s.bg[0].velY <= -0xA)
            s.bg[0].velY = 0x8;
    }
    if (flags & 0x1)
    {
        s.bg[2].posX += s.bg[2].velX;
        s.bg[2].velX -= 2;
        if (s.bg[2].velX <= -10)
            s.bg[2].velX = 8;
    }
}

static void IntroScene6_39_MoveChinchouBallAndStars(void)
{
    s.bg[1].posX += kChinchouScrollVelocity[s.chinchouVelocityIndex][0];
    s.bg[1].posY += kChinchouScrollVelocity[s.chinchouVelocityIndex][1];
    Scene6Bounce();
    Scene6Offsets();
    if (s.frameCounter == kChinchouEntityMovement[s.chinchouSpawnIndex][2])
    {
        s.ent[s.chinchouSpawnIndex].visible = true;
        s.chinchouSpawnIndex++;
    }
    RenderStarSprites6();
    if (++s.animStep > kChinchouScrollVelocity[s.chinchouVelocityIndex][2])
    {
        s.animStep = 0;
        if (++s.chinchouVelocityIndex > 8)
            s.sceneIndex++;
    }
}

static void IntroScene6_40_MoveChinchouAndStars(void)
{
    Scene6Bounce();
    Scene6Offsets();
    RenderStarSprites6();
    if (++s.animStep > 16)
    {
        s.animStep = 0;
        s.sceneIndex++;
    }
}

static void IntroScene6_41_FlashWhiteClearSprites(void)
{
    ClearObjs();
    Block(BLOCK_FLASH_OUT, FlashDone);
}

static void FrameAdvance(void)
{
    s.sceneIndex++;
}

/* ── Scene 7: the parade (Makuhita, Spoink, Pelipper, Wailmer) ───────── */

static void RenderWailmer7(void)
{
    Obj *o;

    ClearObjs();
    if ((o = AddObj(A_S7_WAILMER, s.ent[0].posX, s.ent[0].posY, 1, false, PAL_OBJ)) != NULL)
    {
        /* Four 64x64 pieces (at kWailmerQuadOffsets), as the title's: the
         * whole scaled about base + (32, 32). */
        o->scale = s.wailmerScaleX / 256.0f;
        o->pivotX = 32, o->pivotY = 32;
    }
}

static void IntroScene7_43_Load(void)
{
    LoadCommon(true);
    s.hw.backdrop = 0x0320;
    ClearObjs();
    SetLayer(0, A_S7_BG0, 0, 512, 512, PAL_BG);
    SetLayer(1, A_S7_BG1, 1, 512, 512, PAL_BG);
    SetLayer(2, A_S7_BG2, 2, 512, 512, PAL_BG);
    SetLayer(3, A_S7_BG3, 3, 256, 256, PAL_BG);
    s.bg[0].posX = (int16_t)0xFEFC, s.bg[0].posY = 0x46, s.bg[0].velY = 0;
    s.bg[1].posX = (int16_t)0xFEE8, s.bg[1].posY = 0x5A, s.bg[1].velY = 0;
    s.bg[2].posX = (int16_t)0xFF10, s.bg[2].posY = (int16_t)0xFFCE, s.bg[2].velY = (int16_t)0xFFFD;
    s.bg[3].posX = 0, s.bg[3].posY = 0;
    s.ent[0].posX = 0x128, s.ent[0].posY = 0x2C, s.ent[0].velX = 0, s.ent[0].velY = 0;
    s.frameCounter = 0;
    s.animStep = 0;
    s.wailmerScaleX = 0x100;
    s.wailmerScaleY = 0x100;
    Scene3Offsets(4);
    EnableVBlank();
    Block(BLOCK_FLASH_IN, FlashInDone1);
}

static void ParadeMakuhita(void)
{
    s.bg[2].posX += 2;
    s.bg[2].posY -= s.bg[2].velY;
    if (s.frameCounter % 3 == 0 && ++s.bg[2].velY > 4)
        s.bg[2].velY = -3;
}

static void ParadeSpoink(void)
{
    s.bg[1].posX += 3;
    s.bg[1].posY -= s.bg[1].velY;
    if (s.frameCounter % 5 == 0 && ++s.bg[1].velY > 7)
        s.bg[1].velY = -6;
}

static void ParadePelipper(void)
{
    s.bg[0].posX += 4;
    s.bg[0].posY -= s.bg[0].velY;
    if (s.frameCounter % 4 == 0 && ++s.bg[0].velY > 7)
        s.bg[0].velY = -3;
}

static void ParadeText(void)
{
    s.bg[3].posX--;
    s.bg[3].posY--;
}

static void IntroScene7_44_MoveMakuhita(void)
{
    ParadeMakuhita();
    ParadeText();
    SetBgOffset(2, &s.bg[2]);
    SetBgOffset(3, &s.bg[3]);
    if (s.frameCounter > 32)
        s.sceneIndex++;
}

static void IntroScene7_45_MoveMakuhitaAndSpoink(void)
{
    ParadeMakuhita();
    ParadeSpoink();
    ParadeText();
    SetBgOffset(2, &s.bg[2]);
    SetBgOffset(1, &s.bg[1]);
    SetBgOffset(3, &s.bg[3]);
    if (s.frameCounter > 80)
        s.sceneIndex++;
}

static void IntroScene7_46_MoveMakuhitaPelipperAndSpoink(void)
{
    ParadeMakuhita();
    ParadeSpoink();
    ParadePelipper();
    ParadeText();
    Scene3Offsets(4);
    if (s.frameCounter > 100)
        s.sceneIndex++;
}

static void IntroScene7_47_MoveAllAndWailmer(void)
{
    ParadeMakuhita();
    ParadeSpoink();
    ParadePelipper();
    s.ent[0].posX -= 2;
    s.ent[0].posY += s.ent[0].velY;
    if (s.frameCounter % 4 == 0 && ++s.ent[0].velY > 4)
        s.ent[0].velY = -4;
    ParadeText();
    Scene3Offsets(4);
    RenderWailmer7();
    if (s.frameCounter > 192)
        s.sceneIndex++;
}

static void IntroScene7_48_MoveWailmerShake(void)
{
    int remainder;

    ParadeText();
    remainder = s.frameCounter % 6;
    if (remainder == 0)
        s.ent[0].posX -= 3;
    else if (remainder == 3)
        s.ent[0].posX += 3;
    if (s.frameCounter > 202)
    {
        s.wailmerScaleX--;
        s.wailmerScaleY--;
    }
    SetBgOffset(3, &s.bg[3]);
    RenderWailmer7();
    if (s.frameCounter > 222)
        s.sceneIndex++;
}

/* ── Scene 8: Wailmer launches the ball ──────────────────────────────── */

static void RenderAllSprites8(void)
{
    int debris;

    ClearObjs();
    /* OAM order: the ball (set 0), Wailmer (1), the debris (2..16). */
    if (s.ent[0].visible)
        AddObj(A_S8_BALL, s.ent[0].posX, s.ent[0].posY, 0, false, PAL_OBJ);
    AddObj(A_S8_WAILMER, s.ent[1].posX, s.ent[1].posY, 3, false, PAL_OBJ);
    debris = s.hw.objCount;
    for (int i = 0; i < 5; i++)
    {
        Entity *e = &s.ent[2 + i];
        int8_t vx, vy;
        if (!e->visible)
            continue;
        if (++s.animStep > 5)
            vx = kWailmerDebrisMovement[i][2], vy = kWailmerDebrisMovement[i][3];
        else
            vx = kWailmerDebrisMovement[i][0], vy = kWailmerDebrisMovement[i][1];
        e->posX += vx;
        e->posY += vy;
        AddObj(A_S8_DEBRIS0 + i + 5 * e->animFrame, e->posX, e->posY, kWailmerDebrisMovement[i][5], false, PAL_OBJ);
        if (++e->frameTimer > 4)
        {
            e->frameTimer = 0;
            if (e->animFrame < 2)
                e->animFrame++;
        }
    }
    SortObjs(debris);
}

static void IntroScene8_51_Load(void)
{
    static const int16_t kDebris[5][2] = {{0x80, 0x58}, {0x80, 0x48}, {0x70, 0x58}, {0x78, 0x58}, {0x70, 0x48}};

    LoadCommon(true);
    s.hw.backdrop = 0x0320;
    SetLayer(2, A_S8_BG2, 3, 256, 256, PAL_BG);
    s.ent[1] = (Entity){0x78, 0x50, 4, 4, 0, s.ent[1].frameTimer, s.ent[1].visible};
    s.ent[0].posX = 0x78, s.ent[0].posY = 0x50, s.ent[0].visible = false;
    for (int i = 0; i < 5; i++)
    {
        s.ent[2 + i].posX = kDebris[i][0], s.ent[2 + i].posY = kDebris[i][1];
        s.ent[2 + i].animFrame = 0, s.ent[2 + i].frameTimer = 0, s.ent[2 + i].visible = false;
    }
    s.frameCounter = 0;
    s.animStep = 0;
    RenderAllSprites8();
    EnableVBlank();
    Block(BLOCK_FLASH_IN, FlashInDone1);
}

static void IntroScene8_52_BallAppearTimer(void)
{
    RenderAllSprites8();
    if (s.frameCounter > 1)
    {
        s.ent[0].visible = true;
        for (int i = 2; i < 7; i++)
            s.ent[i].visible = true;
        s.sceneIndex++;
    }
}

static void IntroScene8_53_MoveBallStarsAndWailmer(void)
{
    s.ent[0].posX -= 9;
    s.ent[0].posY -= 6;
    s.ent[1].animFrame++;
    if (s.ent[1].animFrame < 4)
    {
        s.ent[1].posX += s.ent[1].velX;
        s.ent[1].posY += s.ent[1].velY;
        s.ent[1].velX--;
        s.ent[1].velY--;
    }
    else if (s.frameCounter % 2 == 0)
    {
        s.ent[1].posX++;
        s.ent[1].posY++;
    }
    RenderAllSprites8();
    if (s.ent[0].posY < -32)
        s.sceneIndex++;
}

static void IntroScene8_54_MoveStarsAndWailmer(void)
{
    RenderAllSprites8();
    if (s.frameCounter % 2 == 0)
    {
        s.ent[1].posX++;
        s.ent[1].posY++;
    }
    if (s.frameCounter > 20)
        s.sceneIndex += 3;
}

static void IntroScene8_58_ResetTilemap(void)
{
    ResetTilemap();
    ClearObjs();
}

/* ── Scene 9: the ball's flight ──────────────────────────────────────── */

static void RenderBallAndCloud9(void)
{
    Obj *o;

    ClearObjs();
    /* The spinning ball (sets 1..10, one 64x64 piece at -32, -32 with a
     * double-size matrix: shown centred in a 128x128 box, at base + 32,
     * scaled about that centre) and the big ball (set 0). */
    if (s.ent[0].visible &&
        (o = AddObj(A_S9_BALL1 + s.ent[0].animFrame - 1, s.ent[0].posX, s.ent[0].posY, 0, false, PAL_OBJ0)) != NULL)
    {
        o->scale = s.wailmerScaleX / 256.0f;
        o->dx = 32, o->dy = 32;
    }
    if (s.ent[1].visible)
        AddObj(A_S9_BIGBALL, s.ent[1].posX, s.ent[1].posY, 0, false, PAL_OBJ0);
}

static void IntroScene9_59_Load(void)
{
    LoadCommon(true);
    s.hw.backdrop = 0x5948;
    ClearObjs();
    SetLayer(3, A_S9_BG3, 3, 256, 256, PAL_BG);
    s.bg[0].posX = 0, s.bg[0].posY = 0;
    s.ent[0].posX = 0xF0, s.ent[0].posY = 0x1E, s.ent[0].velX = 0xE, s.ent[0].animFrame = 1, s.ent[0].visible = true;
    s.ent[1].posX = 0x108, s.ent[1].posY = 0x50, s.ent[1].velX = 0x6, s.ent[1].visible = false;
    s.frameCounter = 0;
    s.animStep = 0;
    s.wailmerScaleX = 0x100;
    s.wailmerScaleY = 0x100;
    s.objWhiteFlash = 0;
    s.bgWhiteFlash = 0;
    SetBgOffset(3, &s.bg[0]);
    EnableVBlank();
    Block(BLOCK_FLASH_IN, FlashInDone1);
}

static void IntroScene9_60_MoveBallAndSky(void)
{
    s.bg[0].posX -= 0x24;
    /* Its last step reads past the table, the ROM's two padding bytes (0). */
    s.ent[0].posX -= s.animStep >= 0 && s.animStep < 90 ? kBallXFrameAdjust[s.animStep] : 0;
    s.animStep++;
    if (s.frameCounter % 5 == 0 && ++s.ent[0].animFrame > 10)
        s.ent[0].animFrame = 1;
    s.hw.bgX[3] = (uint16_t)s.bg[0].posX;
    RenderBallAndCloud9();
    if (s.frameCounter > 40)
    {
        s.wailmerScaleX += 6;
        s.wailmerScaleY += 6;
        if (s.frameCounter % 2 == 0)
            s.ent[0].posY++;
    }
    if (s.frameCounter > 90)
    {
        s.ent[0].visible = false;
        s.ent[1].visible = true;
        s.sceneIndex++;
    }
}

static void IntroScene9_61_MoveSky(void)
{
    s.bg[0].posX -= 0x24;
    s.hw.bgX[3] = (uint16_t)s.bg[0].posX;
    if (s.frameCounter > 120)
        s.sceneIndex++;
}

static void IntroScene9_62_MoveBallSkyFadeWhite(void)
{
    if (s.frameCounter < 135)
        s.ent[1].posX -= 12;
    else
        s.ent[1].posX--;
    if (s.frameCounter % 2 == 0)
    {
        s.objWhiteFlash += 3;
        if (s.objWhiteFlash > 32)
            s.objWhiteFlash = 32;
    }
    s.hw.objWhite = s.objWhiteFlash;
    if (s.frameCounter > 136)
    {
        s.bgWhiteFlash += 2;
        if (s.bgWhiteFlash > 32)
            s.bgWhiteFlash = 0x20;
        s.hw.bgWhite = s.bgWhiteFlash;
    }
    s.bg[0].posX -= 0x24;
    s.hw.bgX[3] = (uint16_t)s.bg[0].posX;
    RenderBallAndCloud9();
    if (s.frameCounter > 152)
    {
        s.frameCounter = 0;
        s.animStep = 1;
        s.sceneIndex += 2;
    }
}

static void IntroSceneX_64_HoldWhitescreen(void)
{
    if (s.frameCounter % 10 == 0)
    {
        s.animStep++;
        Sound(FE_SOUND_BGM_VOLUME, 0x100 / s.animStep);
    }
    if (s.frameCounter > 45)
        s.sceneIndex++;
}

static void EndIntroDone(void)
{
    Sound(FE_SOUND_STOP_ALL, 0);
    DisableVBlank();
    s.sub++;
}

static void IntroSceneX_64_EndIntro(void)
{
    Block(BLOCK_FADE_OUT_SCREEN, EndIntroDone);
}

/* gIntroSceneFuncs, in order. */
static void (*const kSceneFuncs[])(void) = {
    IntroScene1_00_Load,
    IntroScene1_01_TitleLetterBounceReveal,
    IntroScene1_02_TitleRecede,
    IntroScene1_03_1PxText,
    IntroScene1_04_LargeSparkle,
    IntroScene1_05_SpeedLineFadeIn,
    IntroScene1_06_BrightenPokeball,
    IntroScene1_07_TorchicRiseAndBGSplit,
    Nothing,
    IntroScene1_09_OrangeTextScrolls,
    Nothing,
    Nothing,
    FlashWhite,
    ResetTilemap,
    IntroScene2_14_Load,
    Nothing,
    IntroScene2_16_PikaPairRising,
    Nothing,
    IntroScene2_18_FlashWhite,
    ResetTilemap,
    IntroScene3_20_Load,
    IntroScene3_21_MoveTreeckoFlipperBallAndSplit,
    IntroScene3_22_FlipperHitTextScroll,
    Nothing,
    FlashWhite,
    ResetTilemap,
    IntroScene4_26_Load,
    Nothing,
    IntroScene4_28_PlusleMinunTextScroll,
    Nothing,
    IntroScene4_30_FlashWhite,
    ResetTilemap,
    IntroScene5_32_Load,
    IntroScene5_33_MoveMudkipBallSplit,
    IntroScene5_34_MoveMudkipBallTextScroll,
    Nothing,
    IntroScene5_36_FlashWhite,
    ResetTilemap,
    IntroScene6_38_Load,
    IntroScene6_39_MoveChinchouBallAndStars,
    IntroScene6_40_MoveChinchouAndStars,
    IntroScene6_41_FlashWhiteClearSprites,
    FrameAdvance,
    IntroScene7_43_Load,
    IntroScene7_44_MoveMakuhita,
    IntroScene7_45_MoveMakuhitaAndSpoink,
    IntroScene7_46_MoveMakuhitaPelipperAndSpoink,
    IntroScene7_47_MoveAllAndWailmer,
    IntroScene7_48_MoveWailmerShake,
    FlashWhite,
    ResetTilemap,
    IntroScene8_51_Load,
    IntroScene8_52_BallAppearTimer,
    IntroScene8_53_MoveBallStarsAndWailmer,
    IntroScene8_54_MoveStarsAndWailmer,
    Nothing,
    Nothing,
    FlashClearSprites,
    IntroScene8_58_ResetTilemap,
    IntroScene9_59_Load,
    IntroScene9_60_MoveBallAndSky,
    IntroScene9_61_MoveSky,
    IntroScene9_62_MoveBallSkyFadeWhite,
    Nothing,
    IntroSceneX_64_HoldWhitescreen,
    IntroSceneX_64_EndIntro,
};

/* Intro_State3's step after the scene's: the frame counter, the skip. */
static void State3Tail(void)
{
    s.frameCounter++;
    if (s.newKeys & (0x001 | 0x008))
        s.sub = 4;
}

static void (*sTail)(void);

/* The end of a main loop iteration: the VBlank callback's frame, when on. */
static void IterationEnd(void)
{
    if (sTail != NULL)
    {
        void (*tail)(void) = sTail;
        sTail = NULL;
        tail();
    }
    if (s.vblank)
        FrameBoundary();
}

static void Iteration(void)
{
    switch (s.sub)
    {
    case 0:
        Intro_State0();
        break;
    case 1:
        Intro_State1();
        break;
    case 2:
        Intro_State2();
        break;
    case 3:
        sTail = State3Tail;
        kSceneFuncs[s.sceneIndex]();
        break;
    default:
        Intro_State4();
        break;
    }
}

/* ── Interface ───────────────────────────────────────────────────────── */

void FeIntro_Start(const FeIntroConfig *config)
{
    const char *log = getenv("PINBALL_INTRO_LOG");

    FindArt();
    memset(&s, 0, sizeof(s));
    memset(&sShown, 0, sizeof(sShown));
    memset(&sComputed, 0, sizeof(sComputed));
    s.config = config;
    s.active = true;
    s.sceneIndex = -2; /* Zallax Presents first */
    s.bldy = 16;
    sShownBldy = 16;
    sTail = NULL;
    if (log != NULL && sLog == NULL)
        sLog = fopen(log, "w");
}

bool FeIntro_Active(void)
{
    return s.active;
}

bool FeIntro_Step(uint16_t newKeys, FeSound *sounds, int *soundCount)
{
    s.soundCount = 0;
    s.frameDone = false;
    s.newKeys |= newKeys;
    while (!s.frameDone && !s.over)
    {
        if (s.sceneIndex == -2)
        {
            ZallaxStep();
            continue;
        }
        if (s.blockKind == BLOCK_DONE)
        {
            /* The rest of the step after its fade, at the next frame when
             * the fade's last one ended this one. */
            void (*then)(void) = s.blockThen;
            s.blockKind = BLOCK_NONE;
            if (then != NULL)
                then();
            IterationEnd();
            continue;
        }
        if (s.blockKind != BLOCK_NONE)
        {
            if (RunBlock())
                s.blockKind = BLOCK_DONE;
            continue;
        }
        Iteration();
        if (s.blockKind == BLOCK_NONE)
            IterationEnd();
        if (!s.frameDone)
            s.newKeys = 0; /* read again at the next iteration */
    }
    if (s.frameDone)
        s.newKeys = 0;
    memcpy(sounds, s.sounds, sizeof(s.sounds[0]) * (size_t)s.soundCount);
    *soundCount = s.soundCount;
    if (s.over)
    {
        s.active = false;
        if (sLog != NULL)
            fflush(sLog);
    }
    return !s.over;
}

/* ── Drawing ─────────────────────────────────────────────────────────── */

static FeTint Tint(int pal, float alpha)
{
    FeTint t = FE_TINT_NONE;
    int dark = 0, white = 0, black;

    switch (pal)
    {
    case PAL_BG:
        dark = sShown.bgDark, white = sShown.bgWhite;
        break;
    case PAL_BG_BALL:
        dark = sShown.ballDark, white = sShown.bgWhite;
        break;
    case PAL_OBJ0:
        dark = sShown.objDark, white = sShown.objWhite;
        break;
    default:
        break;
    }
    /* The palette's fade to or from black (BG: the low quarter, OBJ: the
     * low sprite quarter, as the art's palettes mostly are). */
    black = pal == PAL_BG || pal == PAL_BG_BALL ? sShown.fadeBlack[0] : sShown.fadeBlack[2];
    {
        float m = (1 - dark / 32.0f) * (1 - black / 32.0f);
        t.mul[0] = t.mul[1] = t.mul[2] = m;
    }
    t.white = white / 32.0f;
    t.alpha = alpha;
    return t;
}

static void DrawPicture(int art, float x, float y, float scale, float pivotX, float pivotY, bool wrap, float wrapW,
                        float wrapH, FeTint tint, bool swap)
{
    if (art < 0)
        return;
    /* For now the scenes show the original's pictures, smoothed. Vector art
     * stays for the copyright lettering and for scene 1's band, whose
     * recorded picture holds the colour it had before its palette came up. */
    if (sArtVector[art] >= 0 && sArtRef[art] == NULL)
    {
        int id = swap && sArtSwap[art] >= 0 ? sArtSwap[art] : sArtVector[art];
        if (wrap)
            FeDraw_ArtWrapped(id, x, y, wrapW, wrapH, tint);
        else
        {
            /* Scaled about (x + pivotX, y + pivotY). */
            float m[6] = {scale, 0, 0, scale, x + pivotX * (1 - scale), y + pivotY * (1 - scale)};
            FeDraw_Art(id, m, tint);
        }
        return;
    }
    if (sArtRef[art] != NULL)
    {
        const int *c = sArtRefCrop[art];
        float ox = sArtRefOrigin[art][0] + c[0], oy = sArtRefOrigin[art][1] + c[1];
        if (wrap)
            FeDraw_IndexedRepeated(sArtRef[art], sArtRefPal[art], x + ox, y + oy, c[2], c[3], sArtRefSize[art][0],
                                   sArtRefSize[art][1], tint);
        else
        {
            float px = x + pivotX, py = y + pivotY;
            FeDraw_Indexed(sArtRef[art], sArtRefPal[art], px + (x + ox - px) * scale, py + (y + oy - py) * scale,
                           c[2] * scale, c[3] * scale, tint);
        }
    }
}

void FeIntro_Draw(NxGfxTexture *out, int width, int height)
{
    /* Back to front: priority 3 to 0; at one priority the BGs (3 to 0),
     * then the sprites over them (last in OAM first). */
    /* The Zallax screen is drawn for any shape of screen already (white to
     * the edges, vector art: multisampled); the original's scenes are
     * framed (FeDraw_BeginScene), pictures only: drawn straight into out. */
    if (sShown.zallax == 0)
    {
        FeDraw_BeginOn(out, width, height, 240, 160);
        FeDraw_BeginScene();
    }
    else
        FeDraw_Begin(width, height, 240, 160);
    if (!sShownBlank)
    {
        FeTint back = Tint(PAL_BG, 1);
        float rgb[3] = {(sShown.backdrop & 31) / 31.0f, (sShown.backdrop >> 5 & 31) / 31.0f,
                        (sShown.backdrop >> 10 & 31) / 31.0f};
        for (int i = 0; i < 3; i++)
            rgb[i] = rgb[i] * back.mul[i] * (1 - back.white) + back.white;
        FeDraw_Fill(rgb[0], rgb[1], rgb[2], 1);
        if (sShown.zallax > 0)
            DrawZallax((float)(sShown.zallax - 1));
        for (int prio = 3; prio >= 0; prio--)
        {
            for (int bg = 3; bg >= 0; bg--)
            {
                const Layer *l = &sShown.layer[bg];
                if (!sShown.on[bg] || l->prio != prio || l->art < 0)
                    continue;
                if (l->w == 0) /* not a repeating map: placed at 0, 0 */
                    DrawPicture(l->art, 0, 0, 1, 0, 0, false, 0, 0, Tint(l->pal, 1), sShown.palSwap);
                else
                    DrawPicture(l->art, -(float)(sShown.bgX[bg] % l->w), -(float)(sShown.bgY[bg] % l->h), 1, 0, 0,
                                true, l->w, l->h, Tint(l->pal, 1), sShown.palSwap);
            }
            if (!sShown.objOn)
                continue;
            for (int i = sShown.objCount - 1; i >= 0; i--)
            {
                const Obj *o = &sShown.obj[i];
                float alpha = o->blend ? sShown.blendSrc / 16.0f : 1;
                float x = o->x, y = o->y;
                if (o->prio != prio)
                    continue;
                /* GBA sprite coordinates wrap: x in 9 bits, y in 8. */
                x = (float)((((int)o->x % 512) + 512) % 512);
                if (x >= 256 + 64)
                    x -= 512;
                y = (float)((((int)o->y % 256) + 256) % 256);
                if (y >= 160 + 64)
                    y -= 256;
                if (alpha < 1) /* a semi-transparent sprite fades as one picture */
                {
                    FeDraw_BeginGroup();
                    DrawPicture(o->art, x + o->dx, y + o->dy, o->scale, o->pivotX, o->pivotY, false, 0, 0,
                                Tint(o->pal, 1), false);
                    FeDraw_EndGroup(alpha);
                }
                else
                    DrawPicture(o->art, x + o->dx, y + o->dy, o->scale, o->pivotX, o->pivotY, false, 0, 0,
                                Tint(o->pal, 1), false);
            }
        }
    }
    /* The copyright picture is black to its edges, and so is all around it;
     * the scenes' surroundings are their own picture, blurred. */
    if (sShown.zallax == 0)
        FeDraw_EndScene(sShown.on[1] && sShown.layer[1].art == A_COPYRIGHT ? 0 : 0.55f);
    if (sShownBlank)
        FeDraw_Fill(0, 0, 0, 1);
    else if (sShownBldy > 0)
        FeDraw_Fill(1, 1, 1, (sShownBldy > 16 ? 16 : sShownBldy) / 16.0f);
    FeDraw_End(out);
}
