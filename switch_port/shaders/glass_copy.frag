// The glass's reflection as kept at half the scene's size: stretched over
// the scene where the glass is (uInvScene: one over the scene's size).
#include "table_block.glsl"
#include "table_inputs.glsl"
void main() { fragColour = texture(uTex0, gl_FragCoord.xy * uInvScene); }
