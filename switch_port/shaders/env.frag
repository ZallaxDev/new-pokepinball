#include "env_defs.glsl"
layout(std140, binding = 0) uniform Block {
    ENV_UNIFORMS
    mat4 uInvViewProj;
    vec4 uEye;
};
#include "env.glsl"
layout(location = 0) in vec2 vNdc;
layout(location = 0) out vec4 fragColour;
void main() {
    vec4 a = uInvViewProj * vec4(vNdc, -1.0, 1.0), b = uInvViewProj * vec4(vNdc, 1.0, 1.0);
    vec3 d = normalize(b.xyz / b.w - a.xyz / a.w);
    fragColour = vec4(Scene(uEye.xyz, d) * SCENE_SCALE, 1.0);
}
