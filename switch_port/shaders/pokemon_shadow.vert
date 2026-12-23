// Contact shadow disc (uMode 2): position and radial UV only.
#include "table_block.glsl"
layout(location = 0) in vec3 aPos;
layout(location = 0) out vec2 vUv;
void main() {
    gl_Position = uMvp * vec4(aPos, 1.0);
    vUv = aPos.xy * uMaterial.a;
}
