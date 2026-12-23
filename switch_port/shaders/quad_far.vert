// Full-screen quad placed on the far plane (z = 1.0) so Early-Z/LRZ rejects
// pixels already covered by the opaque table.
layout(location = 0) in vec2 aPos;
layout(location = 0) out vec2 vUv;
void main() {
    vUv = aPos;
    gl_Position = vec4(aPos * 2.0 - 1.0, 1.0, 1.0);
}
