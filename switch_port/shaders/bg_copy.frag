// Cached procedural background copied on the far plane with Early-Z rejection.
layout(binding = 0) uniform MED sampler2D uTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out MED vec4 fragColour;
void main() {
    fragColour = texture(uTex, vUv);
}
