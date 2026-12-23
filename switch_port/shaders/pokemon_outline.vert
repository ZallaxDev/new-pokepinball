// Expanded silhouette outline (uMode 1, uAlphaRef == 0): position only.
#include "table_block.glsl"
layout(location = 0) in vec3 aPos;
layout(location = 2) in vec3 aNormal;
void main() {
    vec3 p = aPos + normalize(aNormal) * uMaterial.a;
    gl_Position = uMvp * vec4(p, 1.0);
}
