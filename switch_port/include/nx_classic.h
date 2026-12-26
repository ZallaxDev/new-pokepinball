#ifndef NX_CLASSIC_H
#define NX_CLASSIC_H

#include <stdbool.h>
#include <stdint.h>

/*
 * Classic mode: a game drawn by the original's own graphics, in whole-number
 * scales, with as much of the table as the screen has room for. What a frame
 * is drawn from is read by the bridge (bridge/nx_classic_bridge.h); it is
 * composed by the GBA's rules, over any part of the table, and shown by
 * nx_classic.c. No game headers here.
 *
 * Two spaces: the table's (board pixels: the scenery and what is on it) and
 * the GBA screen's (240x160: score, banners, shop...).
 */

/* The game going on is a classic one: set by the bridge as it starts. */
extern bool gNxClassic;

/* The GBA keys (NxPlatform_Keys' bits) the original's screen now waits for, 0
 * while the ball is played: set by the bridge, shown by the touch controls. */
void NxClassic_SetButtons(uint16_t keys);
uint16_t NxClassic_Buttons(void);
int NxClassic_Below(void); /* screen pixels below the table, as last drawn */
/* Where the table's pixel (x, y) was last drawn on the screen (its top left
 * corner), and how many screen pixels one of the game's is there. */
void NxClassic_TableToScreen(float x, float y, float *screenX, float *screenY);
int NxClassic_PixelSize(void);

#define NX_CLASSIC_MAX_SPRITES 512
#define NX_CLASSIC_WIDTH 256 /* a table's */
#define NX_CLASSIC_ROWS 512
#define NX_CLASSIC_COLUMNS 1024 /* at most in a view */

typedef struct
{
    uint16_t attr0, attr1, attr2;
    int16_t x, y;    /* top left, in its space */
    bool screen;     /* the GBA screen's space */
    uint8_t bank;    /* 0 the frame's own tiles, colours and matrices, 1 the sandbox's */
    uint8_t palette; /* 1: the OBJ palette bank in .ownPalette (Spoink's) */
    bool over;       /* goes on past the sides of the table */
    bool clip;       /* only in the rows of the GBA's window */
} NxClassicSprite;

typedef struct
{
    const uint8_t *vram;           /* the backgrounds' 64 KiB */
    const uint8_t *objTiles[2];    /* the sprites' 32 KiB, by their bank */
    const uint16_t *palette;       /* 256 BG colours */
    const uint16_t *objPalette[2]; /* 256 OBJ colours */
    const uint16_t *ownPalette; /* 16 colours, for the sprites that say so */
    unsigned streamedTiles;     /* as NxBoardFrame's */
    const uint8_t *rowTiles[64];
    /* The display registers (DISPCNT..BLDY) of each of the GBA's lines. */
    const uint8_t *lineRegs;
    unsigned lineStride;
    /* Pixel (x, y) of the table is pixel (x + layerX, y + layerY) of the
     * background (1 to 3). */
    int layerX[4], layerY[4];
    /* The GBA's window on the table. */
    int cameraX, cameraY;
    /* The part of the table there is art for. */
    int left, top, right, bottom;
    /* Nudges and shakes, which the GBA does with its camera. */
    int shakeX, shakeY;
    unsigned spriteCount; /* the first on top, as in the OAM */
    const NxClassicSprite *sprites;
    int16_t affine[2][32][4];
    bool mainBoard;
    uint8_t screenLayers; /* bit n: background n is the GBA screen's, not the table's */
    /* Dusclops's trees, background 1, which the GBA scrolls at half its
     * camera's speed: they stand on the table, but in its own window. */
    bool trees;
    /* A whole table (256 x 512) in place of the backgrounds 1 to 3; NULL: none. */
    const uint16_t *picture; /* the GBA's colours, with bit 15 */
    bool panel;           /* the shop's panel is up, from the foot of the screen */
} NxClassicFrame;

/* A picture of the table and the GBA screen's layer over it. */
typedef struct
{
    int x, y, width, height; /* the part of the table, which may go past it */
    /* For each of the view's rows, the line of the GBA screen's background on
     * it (-1: none) and the view's column of its first pixel. */
    int16_t line[NX_CLASSIC_ROWS], lineX[NX_CLASSIC_ROWS];
    /* What there is to the sides of the table, a colour per row, over which
     * the sprites that cross its edges go on; above and below, the table's
     * edge. NULL: nothing. */
    const uint32_t *around;
    int screenX, screenY; /* where the GBA screen's sprites go: its corner */
    bool window;          /* the GBA's own picture: its layers where its camera has them */
} NxClassicView;

/* RGBA rows of view->width pixels; nothing (0) past the table's art. */
void NxClassic_Compose(const NxClassicFrame *frame, const NxClassicView *view, uint32_t *out);

int NxClassic_SpriteWidth(const NxClassicSprite *sprite); /* 0: not shown */

/* The GBA's own 240x160, and the whole table without the screen's layer (256 x
 * 512): frame dumps, to be compared with the original's. */
void NxClassic_Window(const NxClassicFrame *frame, uint32_t out[240 * 160]);
void NxClassic_Table(const NxClassicFrame *frame, uint32_t *out);

/* The next present draws this frame (NULL: none). */
void NxVideo_SetClassicFrame(const NxClassicFrame *frame);

struct NxGfxTexture;
bool NxClassic_Init(void);
void NxClassic_Shutdown(void);
/* The frame over the whole of target (width x height). */
int NxClassic_MaxScale(int width, int height); /* the largest with the GBA's screen in sight */
int NxClassic_Scale(const NxClassicFrame *frame, int width, int height);
void NxClassic_Draw(const NxClassicFrame *frame, struct NxGfxTexture *target, int width, int height);

#endif
