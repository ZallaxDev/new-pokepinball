// The playfield's lamps: how lit each pixel is (alpha), the most any channel
// of the live picture is over the same picture drawn from the board's own
// art, where every lamp is off (uPlain: NxGpuGba_BoardPlain; its colour
// goes to rgb). Taken here, texel for texel: the table samples it smoothed,
// and the lamp shines in its own colour (table.frag, glow.frag).
layout(binding = 0) uniform MED sampler2D uLive;
layout(binding = 1) uniform MED sampler2D uPlain;
layout(location = 0) in vec2 vUv;
layout(location = 0) out MED vec4 fragColour;
MED float LitAt(ivec2 p, ivec2 maxP) {
    ivec2 q = clamp(p, ivec2(0), maxP);
    MED vec3 over = texelFetch(uLive, q, 0).rgb - texelFetch(uPlain, q, 0).rgb;
    return max(max(over.r, over.g), max(over.b, 0.0));
}
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    MED vec3 plain = texelFetch(uPlain, p, 0).rgb;
    MED vec3 over = texelFetch(uLive, p, 0).rgb - plain;
    MED float lit = max(max(over.r, over.g), max(over.b, 0.0));
    MED float alpha = 0.0;
    if (lit > 0.0) {
        // A lamp is an area: a lit pixel with fewer than two lit ones around it
        // is not one. Only inspect neighbours when the centre itself is lit.
        ivec2 maxP = textureSize(uLive, 0) - 1;
        MED float around =
              step(8.5 / 255.0, LitAt(p + ivec2(-1, -1), maxP))
            + step(8.5 / 255.0, LitAt(p + ivec2( 0, -1), maxP))
            + step(8.5 / 255.0, LitAt(p + ivec2( 1, -1), maxP))
            + step(8.5 / 255.0, LitAt(p + ivec2(-1,  0), maxP))
            + step(8.5 / 255.0, LitAt(p + ivec2( 1,  0), maxP))
            + step(8.5 / 255.0, LitAt(p + ivec2(-1,  1), maxP))
            + step(8.5 / 255.0, LitAt(p + ivec2( 0,  1), maxP))
            + step(8.5 / 255.0, LitAt(p + ivec2( 1,  1), maxP));
        alpha = lit * step(1.5, around);
    }
    fragColour = vec4(plain, alpha);
}
