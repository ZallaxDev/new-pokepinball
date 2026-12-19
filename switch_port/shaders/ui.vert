// The options menu's quads (nx_menu.c): text from a distance field, boxes.
layout(std140, binding = 0) uniform Block {
    vec2 uScreen;
};
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aUv;
layout(location = 2) in vec4 aColour;
layout(location = 3) in vec4 aParams;
layout(location = 0) out vec2 vUv;
layout(location = 1) out vec4 vColour;
layout(location = 2) out vec4 vParams;
void main() {
    vUv = aUv;
    vColour = aColour;
    vParams = aParams;
    gl_Position = vec4(aPos.x / uScreen.x * 2.0 - 1.0, 1.0 - aPos.y / uScreen.y * 2.0, 0.0, 1.0);
}
