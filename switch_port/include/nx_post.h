#ifndef NX_POST_H
#define NX_POST_H

#include <stdbool.h>

#include "nx_gfx.h"

/* The table's scene target and post-processing (nx_post.c). The scene's
 * target holds its light times NX_SCENE_SCALE (the scene's shaders write
 * colour * SCENE_SCALE). */
#define NX_SCENE_SCALE 0.5f
void NxPost_Shutdown(void);
/* The scene's size and samples for a screen of outWidth x outHeight, from
 * the settings (what BeginScene will make). */
void NxPost_SceneSize(int outWidth, int outHeight, int *width, int *height, int *samples);
NxGfxTexture *NxPost_CacheDepth(int width, int height);
/* Start the scene with the dimensions and sample count selected above, on the
 * part of its targets given (all of them, or less: no target is made again). */
void NxPost_BeginScene(int width, int height, int samples, int partWidth, int partHeight);
/* Make now, ahead of the frame that needs them, what BeginScene would make
 * for that scene, and what EndScene would for an output of that size (an
 * eighth of it a call: true once it is made). */
void NxPost_PrepareScene(int width, int height, int samples);
bool NxPost_PrepareFinish(int outWidth, int outHeight);
/* Resolves the scene, adds bloom and composes it onto target (the
 * screen's size), which stays the target. */
void NxPost_EndScene(NxGfxTexture *target);

#endif
