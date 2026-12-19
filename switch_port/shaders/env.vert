#include "env_defs.glsl"
layout(std140, binding = 0) uniform Block {
    ENV_UNIFORMS
    mat4 uInvViewProj;
    vec4 uEye;
};
layout(location = 0) in vec2 aPos;
layout(location = 0) out vec2 vNdc;
void main() {
    vNdc = aPos * 2.0 - 1.0;
    gl_Position = vec4(vNdc, 1.0, 1.0);
}
