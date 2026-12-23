// The machine's score display: the HUD's two halves stacked on a dot
// matrix; dark (uDisplay.y 0) while the HUD is drawn over the picture.
#include "table_block.glsl"
#include "table_inputs.glsl"
void main() {
    float w = uDisplay.x, x = (vUv.x - (1.0 - w) * 0.5) / w;
    vec3 ink = vec3(0.02, 0.025, 0.05);
    vec3 c = ink;
    if (uDisplay.y > 0.0 && x > 0.0 && x < 1.0) {
        float y = vUv.y;
        float row = y < 0.5 ? y * 2.0 : (y - 0.5) * 2.0;
        vec2 px = vec2(x * 120.0 + (y < 0.5 ? 0.0 : 120.0), 144.0 + row * 16.0);
        vec4 t = texelFetch(uTex0, ivec2(px), 0);
        vec2 f = fract(px) - 0.5;
        float dot_ = smoothstep(0.5, 0.3, length(f));
        c = mix(ink + vec3(0.03, 0.02, 0.0) * dot_, t.rgb * (0.5 + 0.9 * dot_), t.a);
    }
    fragColour = vec4(c * SCENE_SCALE, 1.0);
}
