// The playfield's live layer with the floor's painted shadows lit (the
// table's real shadows fall there instead). uDark marks each painted
// shadow pixel with its shade (alpha set), uLit has the floor's colour
// there. Where the layer still shows that shade, at any brightness (a
// palette fade scales it), it gets the lit colour at that brightness, on
// the GBA's 5-bit levels so the floor beside it matches exactly (and the
// HQ redraw finds no edge there); anything else drawn over it (a lamp)
// stays as it is.
layout(binding = 0) uniform sampler2D uLive;
layout(binding = 1) uniform sampler2D uDark;
layout(binding = 2) uniform sampler2D uLit;
layout(location = 0) in vec2 vUv;
layout(location = 0) out vec4 fragColour;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    vec4 live = texelFetch(uLive, p, 0);
    vec4 dark = texelFetch(uDark, p, 0);
    if (dark.a > 0.5) {
        float k = dot(live.rgb, dark.rgb) / max(dot(dark.rgb, dark.rgb), 1e-4);
        if (k > 0.2 && distance(live.rgb, dark.rgb * k) < 0.03) {
            vec3 level = floor(min(texelFetch(uLit, p, 0).rgb * k, 1.0) * 31.0 + 0.5);
            live.rgb = (level * 8.0 + floor(level / 4.0)) / 255.0;
        }
    }
    fragColour = live;
}
