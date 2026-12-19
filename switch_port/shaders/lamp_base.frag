// The playfield's lamps: how lit each pixel is (alpha), the most any channel
// of the live picture is over the same picture drawn from the board's own
// art, where every lamp is off (uPlain: NxGpuGba_BoardPlain; its colour
// goes to rgb). Taken here, texel for texel: the table samples it smoothed,
// and the lamp shines in its own colour (table.frag, glow.frag).
layout(binding = 0) uniform sampler2D uLive;
layout(binding = 1) uniform sampler2D uPlain;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColour;
float Lit(ivec2 p) {
    p = clamp(p, ivec2(0), textureSize(uLive, 0) - 1);
    vec3 over = texelFetch(uLive, p, 0).rgb - texelFetch(uPlain, p, 0).rgb;
    return max(max(over.r, over.g), max(over.b, 0.0));
}
float On(int x, int y) { return step(8.5 / 255.0, Lit(ivec2(gl_FragCoord.xy) + ivec2(x, y))); }
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    // A lamp is an area: a lit pixel with fewer than two lit ones around it
    // is not one. The art the game draws for an unlit lamp is, at a few
    // pixels, not the board's own (Sapphire's "1" arrow has another
    // numeral), and those shone for good.
    float around = On(-1, -1) + On(0, -1) + On(1, -1) + On(-1, 0) + On(1, 0) + On(-1, 1) + On(0, 1) + On(1, 1);
    fragColour = vec4(texelFetch(uPlain, p, 0).rgb, Lit(p) * step(1.5, around));
}
