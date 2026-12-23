// The board's central display (the place, the slot machine, the Pokémon to
// catch...) as a dot-matrix LED panel: one LED for each of the original's
// pixels, in its colour; on the machine's backglass, uEmission by uEmission.
// uTex0 is the sprites' atlas, a texel a pixel; vNormal.xy, the place on the
// panel, in LEDs.
#include "table_block.glsl"
#include "table_inputs.glsl"
// A wave of one cycle a LED, averaged over a scene pixel w LEDs wide: exact,
// so that the dots do not beat against the pixels.
float Wave(float x, float w) {
    float a = 3.14159265 * max(w, 1e-3);
    return cos(6.2831853 * x) * sin(a) / a;
}
// The LED at a. A picture is whole (vColour.a 1): past its edge the atlas is
// clear, and the last LED's own colour goes on. A slot's bar is cut out (0).
MED vec4 Led(ivec2 a, MED vec4 own) {
    ivec2 size = textureSize(uTex0, 0), n = ivec2(int(uEmission));
    MED vec4 c = texelFetch(uTex0, clamp(a, ivec2(0), size * n - 1) / n, 0);
    return vColour.a > 0.5 && c.a < 0.5 ? own : c;
}
void main() {
    vec2 p = vUv * vec2(textureSize(uTex0, 0)) * uEmission, w = abs(dFdx(p)) + abs(dFdy(p));
    // The colours under the screen's pixel, each LED's flat over its cell.
    vec2 seam = floor(p + 0.5), t = clamp((p - seam) / max(w, vec2(1e-4)) + 0.5, 0.0, 1.0);
    ivec2 a = ivec2(seam) - 1;
    MED vec4 own = Led(ivec2(floor(p)), vec4(0.0));
    MED vec4 c = mix(mix(Led(a, own), Led(a + ivec2(1, 0), own), t.x),
                     mix(Led(a + ivec2(0, 1), own), Led(a + ivec2(1, 1), own), t.x), t.y);
    c.a *= uMaterial.a;
    // The LED: a round dot over a dimmer ground of its colour. Where a dot is
    // only a few of the screen's pixels wide (uSpecular: the scene's for one
    // of them), the same shape by its first waves; under two pixels, where no
    // screen can show one, a coarser weave of two LEDs a dot, fixed to the panel.
    vec2 f = p - floor(p) - 0.5, seen = w * uSpecular;
    vec2 q = 0.5 * vNormal.xy - 0.25;
    float wide = max(seen.x, seen.y), edge = max(0.1, 0.6 * wide);
    MED float dot_ = smoothstep(0.4 + edge, 0.4 - edge, length(f));
    vec2 fine = smoothstep(vec2(0.5), vec2(0.42), seen);
    MED vec2 wave = 0.45 * fine * vec2(Wave(f.x, w.x), Wave(f.y, w.y))
                  + 0.2 * (1.0 - fine) * smoothstep(vec2(1.0), vec2(0.84), seen) * vec2(Wave(q.x, 0.5 * w.x), Wave(q.y, 0.5 * w.y));
    MED float waves = mix(0.5, 0.62, smoothstep(0.3, 0.6, wide)) + 0.62 * ((1.0 + wave.x) * (1.0 + wave.y) - 1.0);
    dot_ = mix(waves, dot_, smoothstep(0.32, 0.2, wide));
    MED vec3 led = c.rgb * (0.42 + 0.93 * dot_);
    MED vec3 ink = vec3(0.02, 0.025, 0.05);
    led = max(led, ink + vec3(0.03, 0.02, 0.0) * dot_);
    // A little less light towards the panel's corners (uDisplay: its middle
    // and 1 / half its size, in LEDs).
    MED vec2 off = (vNormal.xy - uDisplay.xy) * uDisplay.zw;
    led *= 1.0 - 0.34 * smoothstep(0.35, 1.9, dot(off, off));
    // The ground under all of them (vColour.a a half).
    if (abs(vColour.a - 0.5) < 0.1) led = ink, c.a = uMaterial.a;
    fragColour = vec4(led * uMaterial.rgb * SCENE_SCALE, c.a);
}
