#include "env_defs.glsl"
layout(std140, binding = 0) uniform Block {
    mat4 uViewProj;
    vec4 uOrigin;
};
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec3 aTint;
layout(location = 0) out vec2 vUv;
layout(location = 1) out vec3 vTint;
void main() {
    gl_Position = uViewProj * vec4(vec3(aPos.xy, aPos.z * uOrigin.w) + uOrigin.xyz, 1.0);
    // Each triangle behind the one before: they come from the last painted to
    // the first, and what is drawn over a pixel already painted is left out
    // before it costs anything (nx_env.c).
    gl_Position.z = (0.25 + float(gl_VertexID / 3) * (1.0 / 65536.0)) * gl_Position.w;
    vUv = aUv;
    vTint = aTint * (SCENE_SCALE / 255.0);
}
