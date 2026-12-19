// Flat 2D images on the screen (the GBA picture, the overlay, fades).
layout(std140, binding = 0) uniform Block {
    vec4 uRect;
    vec4 uUvRect;
    vec4 uColour;
    int uTextured;
};
layout(location = 0) in vec2 aPos;
layout(location = 0) out vec2 vUv;
void main() {
    vUv = aPos;
    gl_Position = vec4(uRect.xy + aPos * uRect.zw, 0.0, 1.0);
}
