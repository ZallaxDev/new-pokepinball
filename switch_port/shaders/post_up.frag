// Back up the bloom chain: 4 bilinear taps at (+-0.5, +-0.5) source texels
// (compact dual-filter tent upsample, matching the 9-tap tent within <=3/255).
layout(std140, binding = 0) uniform Block {
    vec2 uTexel;
};
layout(binding = 0) uniform MED sampler2D uTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out MED vec4 fragColour;
MED vec3 S(vec2 o) { return texture(uTex, vUv + o * uTexel).rgb; }
void main() {
    MED vec3 c = S(vec2(-0.5, -0.5)) + S(vec2(0.5, -0.5)) + S(vec2(-0.5, 0.5)) + S(vec2(0.5, 0.5));
    fragColour = vec4(c * 0.25, 1.0);
}
