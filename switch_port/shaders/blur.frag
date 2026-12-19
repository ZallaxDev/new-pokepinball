// A separable Gaussian blur (9 taps along uDir, in texels).
layout(std140, binding = 0) uniform Block {
    vec2 uDir;
};
layout(binding = 0) uniform sampler2D uTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColour;
void main() {
    vec2 d = uDir / vec2(textureSize(uTex, 0));
    vec4 c = texture(uTex, vUv) * 0.2270270;
    c += (texture(uTex, vUv + d * 1.3846154) + texture(uTex, vUv - d * 1.3846154)) * 0.3162162;
    c += (texture(uTex, vUv + d * 3.2307692) + texture(uTex, vUv - d * 3.2307692)) * 0.0702703;
    fragColour = c;
}
