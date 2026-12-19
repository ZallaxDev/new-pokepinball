// The full-screen quad (NxGfx_DrawQuad): aPos 0..1, vUv the same.
layout(location = 0) in vec2 aPos;
layout(location = 0) out vec2 vUv;
void main() {
    vUv = aPos;
    gl_Position = vec4(aPos * 2.0 - 1.0, 0.0, 1.0);
}
