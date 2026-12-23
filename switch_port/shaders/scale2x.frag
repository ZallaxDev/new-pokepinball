// Scale2x (EPX): each pixel becomes four, its corners taking a neighbour's
// colour where two neighbours agree; run twice for the 4x art.
layout(binding = 0) uniform MED sampler2D uTex;
layout(location = 0) in vec2 vUv;
layout(location = 0) out MED vec4 fragColour;
void main() {
    ivec2 o = ivec2(gl_FragCoord.xy), p = o >> 1, maxP = textureSize(uTex, 0) - 1;
    MED vec4 E = texelFetch(uTex, p, 0);
    MED vec4 B = texelFetch(uTex, clamp(p + ivec2(0, -1), ivec2(0), maxP), 0);
    MED vec4 D = texelFetch(uTex, clamp(p + ivec2(-1, 0), ivec2(0), maxP), 0);
    MED vec4 F = texelFetch(uTex, clamp(p + ivec2(1, 0), ivec2(0), maxP), 0);
    MED vec4 H = texelFetch(uTex, clamp(p + ivec2(0, 1), ivec2(0), maxP), 0);
    MED vec4 h = (o.x & 1) != 0 ? F : D;
    MED vec4 v = (o.y & 1) != 0 ? H : B;
    fragColour = (B != H && D != F && h == v) ? h : E;
}
