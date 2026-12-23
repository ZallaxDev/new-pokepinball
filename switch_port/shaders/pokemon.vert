// Character pass. The outline expands the same mesh without writing depth.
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
    vec3 n = normalize(aNormal);
    vec3 p = aPos;
    if (uMode == 1) p += n * uMaterial.a;
    gl_Position = uMvp * vec4(p, 1.0);
    vUv = uMode == 2 ? aPos.xy * uMaterial.a : vec2(aUv.x, 1.0 - aUv.y);
    vNormal = mat3(uModel) * n;
    vColour = aColour;
    vWorld = (uModel * vec4(p, 1.0)).xyz;
    vLight = (uLightMvp * vec4(p + n, 1.0)).xyz * 0.5 + vec3(0.5, 0.5, 0.5 - 0.0012);
}
