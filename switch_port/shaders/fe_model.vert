// y is up and z towards the viewer here; the outline expands the mesh.
#include "fe_model_block.glsl"
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec3 aNormal;
layout(location = 0) out vec2 vUv;
layout(location = 1) out vec3 vNormal;
layout(location = 2) out vec3 vWorld;
void main() {
    vec3 n = normalize(aNormal);
    vec4 p = vec4(aPos + n * uTint.w, 1.0);
    gl_Position = uMvp * p;
    vUv = aUv;
    vNormal = mat3(uModel) * n;
    vWorld = (uModel * p).xyz;
}
