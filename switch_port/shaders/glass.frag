// The glass over the playfield: the room reflected, added over the scene (a
// program of its own: Ryujinx mistranslated it as a branch of the table's).
#include "table_block.glsl"
#include "env.glsl"
#include "table_inputs.glsl"
void main() {
    vec2 board = vWorld.xy - uShake;
    vec3 view = normalize(uEye.xyz - vWorld);
    // Camera is always above the horizontal glass (view.z >= 0), so reflected
    // ray r = (-view.xy, view.z) has r.z >= 0 and never hits Ground(): call Env(r) directly.
    vec3 r = vec3(-view.xy, view.z);
    MED float f1 = 1.0 - clamp(view.z, 0.0, 1.0), f2 = f1 * f1;
    MED float f = 0.03 + 0.97 * (f2 * f2 * f1);
    MED float streak = smoothstep(0.7, 1.0, sin((board.x * 0.8 + board.y) * 0.012 + 1.3)) * 0.025;
    fragColour = vec4((Env(r) * (f * 0.18 + 0.01) + vec3(streak)) * SCENE_SCALE, 1.0);
}
