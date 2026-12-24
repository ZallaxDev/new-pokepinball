// Down the bloom chain: a 13-tap downsample. The first level (uThreshold
// set) reads the whole scene, a quarter of its size: there four bilinear
// taps, a 4x4 box (13 taps cost 1.2 ms on the Switch), then only what is
// over the threshold.
layout(std140, binding = 0) uniform Block {
    vec2 uTexel;
    float uThreshold;
    float uScale;
    vec4 uPart; // the part of uTex drawn to: its size, and its last pixels' middle (1: whole)
};
layout(binding = 0) uniform MED sampler2D uTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out MED vec4 fragColour;
MED vec3 S(vec2 o) { return texture(uTex, min((vUv + o * uTexel) * uPart.xy, uPart.zw)).rgb; }
void main() {
    // No early return here: with one, deko3d's level 0 kept what the up
    // passes had added to it, frame after frame (white in Ryujinx).
    MED vec3 c;
    if (uThreshold > 0.0) {
        // uTexel is two scene pixels: the taps sit on the corners shared by
        // 2x2 pixels, half a step from the middle.
        c = (S(vec2(-0.5, -0.5)) + S(vec2(0.5, -0.5)) + S(vec2(-0.5, 0.5)) + S(vec2(0.5, 0.5))) * (0.25 * uScale);
        MED float m = max(c.r, max(c.g, c.b));
        c *= max(m - uThreshold, 0.0) / max(m, 1e-4);
    } else {
        c = S(vec2(0)) * 0.125;
        c += (S(vec2(-1, -1)) + S(vec2(1, -1)) + S(vec2(-1, 1)) + S(vec2(1, 1))) * 0.125;
        c += (S(vec2(-2, 0)) + S(vec2(2, 0)) + S(vec2(0, -2)) + S(vec2(0, 2))) * 0.0625;
        c += (S(vec2(-2, -2)) + S(vec2(2, -2)) + S(vec2(-2, 2)) + S(vec2(2, 2))) * 0.03125;
        c *= uScale;
    }
    fragColour = vec4(c, 1.0);
}
