#include "env_defs.glsl"
#include "littleroot.glsl"
layout(std140, binding = 0) uniform Block {
    mat4 uViewProj;
    vec4 uOrigin; // w: the flowers' frame
};
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec3 aTint;
layout(location = 0) out vec2 vUv;
layout(location = 1) out vec3 vTint;
layout(location = 2) out vec4 vMap;
invariant gl_Position; // its depth is drawn first, by another program
void main() {
    // One scale for all three axes. The cabinet sits on cell boundary
    // x=10 between the homes. Flower frames share the same atlas.
    gl_Position = uViewProj * vec4((aPos - vec3(villageCentre,0))*112.0 + uOrigin.xyz, 1.);
    vMap = vec4(aPos, 1. + aTint.y);
    vTint = vec3(aTint.x, aTint.z, 0.);
    vUv = aUv;
    if (aUv.y >= .5 && aUv.x <= .03125 && aTint.y == 0.)
        vUv.x += uOrigin.w*.03125;
}
