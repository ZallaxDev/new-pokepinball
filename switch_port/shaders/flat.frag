layout(std140, binding = 0) uniform Block {
    vec4 uRect;
    vec4 uUvRect;
    vec4 uColour;
    int uTextured;
};
layout(binding = 0) uniform sampler2D uTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColour;
void main() {
    vec2 uv = uUvRect.xy + vUv * uUvRect.zw;
    fragColour = uTextured != 0 ? texture(uTex, uv) * uColour : uColour;
}
