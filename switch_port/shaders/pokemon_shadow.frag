// Contact shadow disc (uMode 2).
#ifdef GL_ES
precision mediump float;
#endif
#include "env_defs.glsl"
layout(location = 0) in MED vec2 vUv;
layout(location = 0) out MED vec4 fragColour;
void main() {
    MED float contact = 1.0 - smoothstep(.02, 1.0, dot(vUv, vUv));
    fragColour = vec4(vec3(.035, .066, .235) * SCENE_SCALE, .48 * contact);
}
