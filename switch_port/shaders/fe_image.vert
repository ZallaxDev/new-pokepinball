// A picture in the frontend (fe_draw.c), placed as the vector art is.
layout(std140, binding = 0) uniform Block {
    vec4 uRow0;
    vec4 uRow1;
    vec4 uTint;
    vec4 uExtra;
};
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 0) out vec2 vUv;
void main() {
    vUv = aUv;
    vec3 p = vec3(aPos, 1.0);
    gl_Position = vec4(dot(uRow0.xyz, p), dot(uRow1.xyz, p), 0.0, 1.0);
}
