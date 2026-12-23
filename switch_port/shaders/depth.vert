// Heights seen from above (the ambient occlusion's source) and depth from
// the light (the shadow map), from the table's meshes.
#include "depth_block.glsl"
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 0) out vec2 vUv;
layout(location = 1) out float vHeight;
invariant gl_Position;
void main() {
    gl_Position = uMvp * vec4(aPos, 1.0);
    vUv = vec2(aUv.x, 1.0 - aUv.y);
    vHeight = (uModel * vec4(aPos, 1.0)).z;
}
