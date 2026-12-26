#ifndef NX_CLASSIC_LOOK_H
#define NX_CLASSIC_LOOK_H

/*
 * How a classic game's picture is shown, Ruby and Sapphire's and the Game Boy
 * tables': what is around it (gNxSettings.classicBack) and a filter over its
 * pixels (gNxSettings.classicFilter). With no filter they are the original's.
 */

enum { NX_BACK_BALLS, NX_BACK_BLUR, NX_BACK_PLAIN, NX_BACK_BLACK, NX_BACKS };
enum { NX_FILTER_NONE, NX_FILTER_GRID, NX_FILTER_LINES, NX_FILTER_SMOOTH, NX_FILTERS };

struct NxGfxTexture;

/* A picture on the screen: a part of its texture (u0, v0, u1, v1), whose size
 * is given, and where it goes, scale screen pixels per pixel of the game. */
typedef struct
{
    struct NxGfxTexture *texture;
    int textureWidth, textureHeight;
    float uv[4];
    float x, y, w, h;
    int scale;
} NxClassicPicture;

/* Over target, already in the table's own colour (which NX_BACK_PLAIN leaves
 * as it is). The target set is lost: it is target again. */
void NxClassicLook_Back(const NxClassicPicture *p, struct NxGfxTexture *target, int width, int height);
void NxClassicLook_Picture(const NxClassicPicture *p, int width, int height);
void NxClassicLook_Shutdown(void);

#endif
