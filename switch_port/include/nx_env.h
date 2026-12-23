#ifndef NX_ENV_H
#define NX_ENV_H

#include <stdbool.h>

/* The machine's surroundings (nx_env.c, shaders/env.glsl). */

/* The members every uniform block that draws or reflects the surroundings
 * starts with (ENV_UNIFORMS in shaders/env_defs.glsl), std140. */
typedef struct
{
    float footprint[4]; /* the machine's base on the floor: min x, min y, max x, max y */
    int env;
    float time, floorZ, pad;
} NxEnvUniforms;

/* Those members from the settings. */
NxEnvUniforms NxEnv_Uniforms(float floorZ, const float footprint[4], float time);
void NxEnv_Shutdown(void);
void NxEnv_Prepare(void);
bool NxEnv_Static(void);
/* True when the sky reflection Env(r) on the glass does not depend on uTime. */
bool NxEnv_GlassStatic(void);
void NxEnv_ReleaseVillage(void);
/* The landscape stays loaded while other rooms are drawn (the collection
 * shows them side by side); false lets it go again. */
void NxEnv_KeepVillage(bool keep);
int NxEnv_FlowerFrame(float time);
/* The background over the whole current target. The rooms (NxEnv_Static) need
 * a depth, cleared, and write it; what is nearer in it already is left out. */
void NxEnv_Draw(const float viewProj[16], const float invViewProj[16], const float eye[3], float floorZ,
                const float footprint[4], float time);
/* Procedural background drawn on the far plane behind existing opaque pixels (Early-Z + DST_OVER). */
void NxEnv_DrawUnder(const float invViewProj[16], const float eye[3], float floorZ, const float footprint[4],
                     float time);

#endif
