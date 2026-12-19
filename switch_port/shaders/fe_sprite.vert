// A premultiplied picture in the frontend (fe_draw.c's FeDraw_Sprite),
// placed by an affine transform as the vector art is.
layout(std140, binding = 0) uniform Block {
    vec4 uRow0;
    vec4 uRow1;
    vec4 uTint;  // rgb multiplied, then w of the way to white
    vec4 uExtra; // x: alpha
    vec4 uSheen; // band of light: u = dot(uSheen.xy, position) + uSheen.z, strength w
};
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 0) out vec2 vUv;
layout(location = 1) out vec2 vArt;
void main() {
    vUv = aUv;
    vArt = aPos;
    vec3 p = vec3(aPos, 1.0);
    gl_Position = vec4(dot(uRow0.xyz, p), dot(uRow1.xyz, p), 0.0, 1.0);
}
