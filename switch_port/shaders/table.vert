// The table's meshes (nx_table.c Vertex).
#include "table_block.glsl"
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec3 aNormal;
layout(location = 3) in vec4 aColour;
layout(location = 0) out vec2 vUv;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out vec4 vColour;
layout(location = 3) out vec3 vWorld;
layout(location = 4) out vec3 vLight;
invariant gl_Position;
void main() {
    gl_Position = uMvp * vec4(aPos, 1.0);
    vUv = vec2(aUv.x, 1.0 - aUv.y);
    // The original background uses the clean original grove beneath the painted floor in the atlas.
    if (uMode == 9 && vUv.y < 432.0 / 1024.0)
        vUv.y += 448.0 / 1024.0;
    vNormal = mat3(uModel) * aNormal;
    vColour = aColour;
    vWorld = (uModel * vec4(aPos, 1.0)).xyz;
    vLight = (uLightMvp * vec4(aPos + aNormal * 1.0, 1.0)).xyz * 0.5 + vec3(0.5, 0.5, 0.5 - 0.0012);
}
