// The cached room, its sides blurred. On the Switch its mip levels are the
// softer copies (trilinear, no blur pass every frame); a PC blends into two
// Gaussian-blurred copies made when the room is redrawn (MakeRoomBlur).
layout(std140, binding = 0) uniform Block {
    float uMaxLod;
    float uGaussian; // 1: uHalf and uWhole hold Gaussian-blurred copies (PC)
    float uVillage;
    float uFlight;
};
layout(binding = 0) uniform MED sampler2D uRoom;
layout(binding = 1) uniform MED sampler2D uHalf;
layout(binding = 2) uniform MED sampler2D uWhole;
layout(location = 0) in vec2 vUv;
layout(location = 0) out MED vec4 fragColour;
void main() {
    MED float side = abs(2.0 * vUv.x - 1.0);
    // Keep the centre sharp. The far corners soften before the near floor.
    MED float farEnd = smoothstep(0.15, 0.95, vUv.y);
    MED float amount = smoothstep(mix(0.55, 0.32, farEnd), 1.0, side);
    if (uVillage > .5) {
        MED float distanceFromFocus = abs(vUv.y-.48);
        // Keep the town at the far end legible during the wide opening.
        amount = clamp(.09*side + .94*smoothstep(.15,.55,distanceFromFocus) + .26*smoothstep(.80,1.,side),0.,1.);
        amount *= 1. - .55*smoothstep(.35,.8,uFlight);
    }
    // One write per branch, no early return (one lost its write under
    // deko3d, as in post_down.frag).
    if (uGaussian == 0.0) {
        fragColour = textureLod(uRoom, vUv, amount * uMaxLod);
    } else {
        // Sharp, half and whole blur, blended along the amount (only fetch needed levels).
        MED float t = amount * 2.0;
        if (t <= 0.0) {
            fragColour = textureLod(uRoom, vUv, 0.0);
        } else if (t < 1.0) {
            fragColour = mix(textureLod(uRoom, vUv, 0.0), texture(uHalf, vUv), t);
        } else if (t < 2.0) {
            fragColour = mix(texture(uHalf, vUv), texture(uWhole, vUv), t - 1.0);
        } else {
            fragColour = texture(uWhole, vUv);
        }
    }
}
