// The uniform block of the table's programs (table, glass, glass copy,
// score display): NxTableUniforms in nx_table.c, the same for all four, as
// they share the vertex shader.
#include "env_defs.glsl"
layout(std140, binding = 0) uniform Block {
    ENV_UNIFORMS
    mat4 uMvp;
    mat4 uModel;
    mat4 uLightMvp;
    vec4 uMaterial;
    vec4 uLightDir;    // xyz
    vec4 uLightColour; // rgb
    vec4 uAmbient;     // rgb
    vec4 uLightsBox;   // redrawn lights (modes 10 and 11): x0, y0, 1 / width, 1 / height; z 0: none
    vec4 uLightsUv;    // their playfield's texture coordinates: u, v = x * x + z, y * y + w
    vec4 uEye;         // xyz, w: 0 classic, 1 toon, 2 Ruby artwork, 3 Sapphire artwork
    vec4 uAoBox;
    vec4 uDisplay;     // x score display width share, y main table insert bits (the score display's: 1 lit), zw target tag and cooldown
    vec2 uShadowTexel;
    vec2 uBoard;
    vec2 uShake;
    vec2 uInvScene;
    int uMode;
    int uCut;
    int uLive;
    int uArt;
    int uLit;
    int uShadows;
    int uAo;
    int uReflect;
    float uAlphaRef;
    float uSpecular;
    float uGlow;
    float uEmission;
#ifdef NX_DESKTOP
    vec4 uRubyLight; // enabled, left and right slingshots, reflections
    vec4 uContact;   // ball centre in world space, 1.0 / radius (zero when hidden)
    vec4 uPond[3]; // board position, ripple strength, dive or impact
#endif
};
