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
bool NxEnv_Static(void);
/* The background over the whole current target (depth not written). */
void NxEnv_Draw(const float viewProj[16], const float invViewProj[16], const float eye[3], float floorZ,
                const float footprint[4], float time);

#endif
