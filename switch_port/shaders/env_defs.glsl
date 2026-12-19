// Shared by the programs that draw or reflect the surroundings (env.glsl):
// the members their uniform blocks start with (NxEnvUniforms, nx_env.h).
#define SCENE_SCALE 0.5 // NX_SCENE_SCALE
#define ENV_UNIFORMS \
    vec4 uFootprint; /* the machine's base on the floor: min x, min y, max x, max y */ \
    int uEnv; \
    float uTime; \
    float uFloorZ; \
    float uEnvPad;
