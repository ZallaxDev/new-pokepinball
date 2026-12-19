// A rounded box drawn from its distance function (fe_draw.c's FeDraw_Box):
// positions are in the box's own units, centred on it.
layout(std140, binding = 0) uniform Block {
    vec4 uRow0;
    vec4 uRow1;
    vec4 uSize;    // half width, half height, corner radius, border width
    vec4 uTop;     // fill colour at the top (straight alpha)
    vec4 uBottom;  // and at the bottom
    vec4 uBorder;  // border colour
    vec4 uMode;    // x: shadow blur (shadow mode when y > 0.5), z: picture darkened, w: picture on
    vec4 uUv;      // the picture's corners (u0, v0, u1, v1) over the box
    vec4 uExtra;   // x: alpha
};
layout(location = 0) in vec2 aPos;
layout(location = 0) out vec2 vLocal;
void main() {
    vLocal = aPos;
    vec3 p = vec3(aPos, 1.0);
    gl_Position = vec4(dot(uRow0.xyz, p), dot(uRow1.xyz, p), 0.0, 1.0);
}
