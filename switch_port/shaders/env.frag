#include "env_defs.glsl"
layout(std140, binding = 0) uniform Block {
    ENV_UNIFORMS
    mat4 uInvViewProj;
    vec4 uEye;
};
#include "env.glsl"
layout(location = 0) in vec4 vFar;
layout(location = 0) out MED vec4 fragColour;
void main() {
    vec3 d = normalize(vFar.xyz / vFar.w - uEye.xyz);
    fragColour = vec4(Scene(uEye.xyz, d) * SCENE_SCALE, 1.0);
}
