// The cached room, its sides blurred. On the Switch its mip levels are the
// softer copies (trilinear, no blur pass every frame); a PC blends into two
// Gaussian-blurred copies made when the room is redrawn (MakeRoomBlur).
layout(std140, binding = 0) uniform Block {
    float uMaxLod;
    float uGaussian; // 1: uHalf and uWhole hold Gaussian-blurred copies (PC)
};
layout(binding = 0) uniform sampler2D uRoom;
layout(binding = 1) uniform sampler2D uHalf;
layout(binding = 2) uniform sampler2D uWhole;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColour;
void main() {
    float side = abs(2.0 * vUv.x - 1.0);
    // Keep the centre sharp. The far corners soften before the near floor.
    float farEnd = smoothstep(0.15, 0.95, vUv.y);
    float amount = smoothstep(mix(0.55, 0.32, farEnd), 1.0, side);
    // One write per branch, no early return (one lost its write under
    // deko3d, as in post_down.frag).
    if (uGaussian == 0.0) {
        fragColour = textureLod(uRoom, vUv, amount * uMaxLod);
    } else {
        // Sharp, half and whole blur, blended along the amount.
        float t = amount * 2.0;
        vec4 sharp = textureLod(uRoom, vUv, 0.0), soft = texture(uHalf, vUv), softest = texture(uWhole, vUv);
        fragColour = t < 1.0 ? mix(sharp, soft, t) : mix(soft, softest, t - 1.0);
    }
}
