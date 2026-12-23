#include "env_defs.glsl"
layout(std140, binding = 0) uniform Block {
    ENV_UNIFORMS
    mat4 uInvViewProj;
    vec4 uEye;
};
layout(location = 0) in vec2 aPos;
layout(location = 0) out vec4 vFar;
void main() {
    vec2 ndc = aPos * 2.0 - 1.0;
    vFar = uInvViewProj * vec4(ndc, 1.0, 1.0);
    gl_Position = vec4(ndc, 1.0, 1.0);
}
