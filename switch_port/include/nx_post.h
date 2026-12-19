#ifndef NX_POST_H
#define NX_POST_H

#include <stdbool.h>

#include "nx_gfx.h"

/* The table's scene target and post-processing (nx_post.c). The scene's
 * target holds its light times NX_SCENE_SCALE (the scene's shaders write
 * colour * SCENE_SCALE, from NxEnv_Glsl). */
#define NX_SCENE_SCALE 0.5f
bool NxPost_Init(void);
void NxPost_Shutdown(void);
/* The scene's size and samples for a screen of outWidth x outHeight, from
 * the settings (what BeginScene will make). */
void NxPost_SceneSize(int outWidth, int outHeight, int *width, int *height, int *samples);
/* Start the scene with the dimensions and sample count selected above. */
void NxPost_BeginScene(int width, int height, int samples);
/* Resolves the scene, adds bloom and composes it onto target (the
 * screen's size), which stays the target. */
void NxPost_EndScene(NxGfxTexture *target);
NxGfxTexture *NxPost_SceneTexture(void);

#endif
