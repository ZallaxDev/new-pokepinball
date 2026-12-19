// The ribbon uses table.vert, which flips age into remaining lifetime.
#include "table_block.glsl"
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColour;
void main() {
    // Additive white core with a softer blue penumbra, tapered by age.
    float d = vUv.x * vUv.x;
    vec3 streak = vec3(0.10, 0.48, 1.0) * exp2(-4.0 * d)
                + vec3(1.0, 0.94, 0.83) * exp2(-36.0 * d);
    fragColour = vec4(streak * SCENE_SCALE, uMaterial.a * vUv.y * 0.88);
}
