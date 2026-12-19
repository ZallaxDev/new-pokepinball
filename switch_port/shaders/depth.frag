#include "depth_block.glsl"
layout(binding = 0) uniform sampler2D uTex0;
layout(location = 0) in vec2 vUv;
layout(location = 1) in float vHeight;
layout(location = 0) out vec4 fragColour;
void main() {
    if (uAlphaRef > 0.0 && texture(uTex0, vUv).a <= uAlphaRef) discard;
    fragColour = vec4(vHeight, 0.0, 0.0, 1.0);
}
