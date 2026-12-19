layout(std140, binding = 0) uniform Block {
    vec4 uRow0;
    vec4 uRow1;
    vec4 uTint;
    vec4 uExtra;
};
layout(binding = 0) uniform sampler2D uImage;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColour;
void main() {
    vec4 t = texture(uImage, vUv);
    fragColour = vec4(mix(t.rgb * uTint.rgb, vec3(1.0), uTint.w), t.a * uExtra.x);
}
