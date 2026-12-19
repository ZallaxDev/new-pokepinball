// What is around the framed scene of fe_draw.c's FeDraw_EndScene when the
// screen's shape differs from it: the scene stretched to cover the screen,
// blurred (a 3x3 Gaussian, 1-2-1 weights, on one of its mip levels: the
// texture is the scene at half size, so level w - 1) and darkened. Drawn
// into a small target, then stretched over the screen. Both are centred,
// so the mapping is the same either way up.
//   uTint: xy the scene's size in pixels, z screen-to-scene scale, w blur mip level (of the whole scene)
//   uExtra: x brightness, yz the screen's size in pixels
//   uSheen: xy this target's pixels to the screen's (the block is fe_sprite.vert's)
layout(std140, binding = 0) uniform Block {
    vec4 uRow0;
    vec4 uRow1;
    vec4 uTint;
    vec4 uExtra;
    vec4 uSheen;
};
layout(binding = 0) uniform sampler2D uImage;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColour;
void main() {
    vec2 fromCentre = gl_FragCoord.xy * uSheen.xy - uExtra.yz * 0.5;
    vec2 uv = fromCentre * uTint.z / uTint.xy + 0.5;
    vec2 texel = exp2(uTint.w) / uTint.xy;
    vec2 lo = texel * 0.5, hi = 1.0 - texel * 0.5;
    vec3 sum = vec3(0.0);
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++)
        {
            float w = float((2 - abs(x)) * (2 - abs(y)));
            sum += w * textureLod(uImage, clamp(uv + vec2(x, y) * texel, lo, hi), uTint.w - 1.0).rgb;
        }
    fragColour = vec4(sum / 16.0 * uExtra.x, 1.0);
}
