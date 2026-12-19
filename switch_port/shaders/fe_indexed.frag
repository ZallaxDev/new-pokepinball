// A smoothed picture stored as palette indices (fe_draw.c's
// FeDraw_Indexed): the four nearest texels looked up in the palette and
// mixed bilinearly with their alpha, so clear texels add no colour at an
// edge. Tinted as fe_image.
layout(std140, binding = 0) uniform Block {
    vec4 uRow0;
    vec4 uRow1;
    vec4 uTint;
    vec4 uExtra;
};
layout(binding = 0) uniform sampler2D uIndex;
layout(binding = 1) uniform sampler2D uPalette;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColour;

vec4 Colour(ivec2 p, ivec2 size) {
    p = clamp(p, ivec2(0), size - 1);
    int i = int(texelFetch(uIndex, p, 0).r * 255.0 + 0.5);
    vec4 c = texelFetch(uPalette, ivec2(i, 0), 0);
    return vec4(c.rgb * c.a, c.a);
}

void main() {
    ivec2 size = textureSize(uIndex, 0);
    vec2 t = vUv * vec2(size) - 0.5;
    ivec2 p = ivec2(floor(t));
    vec2 f = t - vec2(p);
    vec4 c = mix(mix(Colour(p, size), Colour(p + ivec2(1, 0), size), f.x),
                 mix(Colour(p + ivec2(0, 1), size), Colour(p + ivec2(1, 1), size), f.x), f.y);
    vec3 rgb = c.a > 0.0 ? c.rgb / c.a : vec3(0.0);
    fragColour = vec4(mix(rgb * uTint.rgb, vec3(1.0), uTint.w), c.a * uExtra.x);
}
