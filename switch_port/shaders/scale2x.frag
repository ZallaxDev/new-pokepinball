// Scale2x (EPX): each pixel becomes four, its corners taking a neighbour's
// colour where two neighbours agree; run twice for the 4x art.
layout(binding = 0) uniform sampler2D uTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColour;
void main() {
    ivec2 o = ivec2(gl_FragCoord.xy), p = o / 2, size = textureSize(uTex, 0);
    vec4 E = texelFetch(uTex, p, 0);
    vec4 B = texelFetch(uTex, clamp(p + ivec2(0, -1), ivec2(0), size - 1), 0);
    vec4 D = texelFetch(uTex, clamp(p + ivec2(-1, 0), ivec2(0), size - 1), 0);
    vec4 F = texelFetch(uTex, clamp(p + ivec2(1, 0), ivec2(0), size - 1), 0);
    vec4 H = texelFetch(uTex, clamp(p + ivec2(0, 1), ivec2(0), size - 1), 0);
    bool right = (o.x & 1) != 0, down = (o.y & 1) != 0;
    vec4 c = E;
    if (B != H && D != F) {
        if (!right && !down && D == B) c = D;
        if (right && !down && B == F) c = F;
        if (!right && down && D == H) c = D;
        if (right && down && H == F) c = F;
    }
    fragColour = c;
}
