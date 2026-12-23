// Unlit plain cutout combiner (decals, billboards, front sprites, effects):
// skips shadows, AO, glow, toon and cabinet finishes (~10 GPRs on Maxwell).
#include "table_block.glsl"
#include "table_inputs.glsl"
MED vec4 Art(MED sampler2D t, vec2 uv) {
    if (uArt == 1) return texture(t, uv);
    vec2 size = vec2(textureSize(t, 0));
    vec2 p = uv * size, seam = floor(p + 0.5);
    vec2 dx = dFdx(uv), dy = dFdy(uv);
    vec2 fw = (abs(dx) + abs(dy)) * size;
    p = seam + clamp((p - seam) / max(fw, vec2(1e-5)), -0.5, 0.5);
#ifndef GL_ES
    if (textureQueryLevels(t) == 1) return texture(t, p / size);
#else
    if (uArt == 0) return texture(t, p / size);
#endif
    return textureGrad(t, p / size, dx, dy);
}
void main() {
    MED vec4 t = Art(uTex0, vUv);
    MED vec4 c = vec4(t.rgb * (uMaterial.rgb * vColour.rgb), t.a * uMaterial.a);
    if (c.a <= uAlphaRef) discard;
    fragColour = vec4(c.rgb * SCENE_SCALE, c.a);
}
