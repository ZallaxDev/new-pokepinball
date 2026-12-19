// The glass over the playfield: the room reflected, added over the scene (a
// program of its own: Ryujinx mistranslated it as a branch of the table's).
#include "table_block.glsl"
#include "env.glsl"
#include "table_inputs.glsl"
void main() {
    vec2 board = vWorld.xy - uShake;
    vec3 view = normalize(uEye.xyz - vWorld);
    vec3 r = reflect(-view, vec3(0.0, 0.0, 1.0));
    float f = 0.03 + 0.97 * pow(1.0 - clamp(view.z, 0.0, 1.0), 5.0);
    float streak = smoothstep(0.7, 1.0, sin((board.x * 0.8 + board.y) * 0.012 + 1.3)) * 0.025;
    fragColour = vec4((Scene(vWorld, r) * (f * 0.18 + 0.01) + vec3(streak)) * SCENE_SCALE, 1.0);
}
