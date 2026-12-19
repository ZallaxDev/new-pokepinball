// The frontend's vector art (fe_draw.c): triangles in art units with a
// colour each, placed by an affine transform straight to clip space.
layout(std140, binding = 0) uniform Block {
    vec4 uRow0;  // clip x = dot(uRow0.xyz, (x, y, 1))
    vec4 uRow1;  // clip y
    vec4 uTint;  // rgb multiplied, then w of the way to white
    vec4 uExtra; // x: alpha
    vec4 uSheen; // band of light: u = dot(uSheen.xy, art position) + uSheen.z, strength w
};
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aColour;
layout(location = 0) out vec4 vColour;
layout(location = 1) out vec2 vArt;
void main() {
    vColour = aColour;
    vArt = aPos;
    vec3 p = vec3(aPos, 1.0);
    gl_Position = vec4(dot(uRow0.xyz, p), dot(uRow1.xyz, p), 0.0, 1.0);
}
