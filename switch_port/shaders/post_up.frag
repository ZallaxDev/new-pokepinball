// Back up the bloom chain: a tent filter added to the larger level.
layout(std140, binding = 0) uniform Block {
    vec2 uTexel;
};
layout(binding = 0) uniform sampler2D uTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColour;
vec3 S(vec2 o) { return texture(uTex, vUv + o * uTexel).rgb; }
void main() {
    vec3 c = S(vec2(0)) * 4.0;
    c += (S(vec2(-1, 0)) + S(vec2(1, 0)) + S(vec2(0, -1)) + S(vec2(0, 1))) * 2.0;
    c += S(vec2(-1, -1)) + S(vec2(1, -1)) + S(vec2(-1, 1)) + S(vec2(1, 1));
    fragColour = vec4(c / 16.0, 1.0);
}
