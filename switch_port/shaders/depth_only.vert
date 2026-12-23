// Depth-only pass for opaque shadow casters (no UV or height output).
#include "depth_block.glsl"
layout(location = 0) in vec3 aPos;
invariant gl_Position;
void main() {
    gl_Position = uMvp * vec4(aPos, 1.0);
}
