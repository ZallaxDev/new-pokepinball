layout(binding = 0) uniform MED sampler2D uAtlas;
layout(location = 0) in vec2 vUv;
layout(location = 1) in MED vec3 vTint;
layout(location = 0) out MED vec4 fragColour;
void main() {
    fragColour = vec4(texture(uAtlas, vUv).rgb * vTint, 1.);
}
