// One sprite per instance: its box placed at aSprite.xy of the target.
#include "gba_sprite_block.glsl"
layout(location = 0) in ivec4 aSprite; // x, y, attr0, attr1
layout(location = 1) in int aAttr2;
layout(location = 0) flat out ivec4 vSprite;
layout(location = 1) flat out int vAttr2;
layout(location = 2) flat out ivec2 vSize;
layout(location = 3) out vec2 vLocal;
const ivec2 kSizes[12] = ivec2[12](ivec2(8, 8), ivec2(16, 16), ivec2(32, 32), ivec2(64, 64),
    ivec2(16, 8), ivec2(32, 8), ivec2(32, 16), ivec2(64, 32),
    ivec2(8, 16), ivec2(8, 32), ivec2(16, 32), ivec2(32, 64));
void main() {
    int a0 = aSprite.z, a1 = aSprite.w;
    int shape = (a0 >> 14) & 3;
    ivec2 size = kSizes[min(shape, 2) * 4 + ((a1 >> 14) & 3)];
    ivec2 box = size * ((a0 & 0x300) == 0x300 ? 2 : 1);
    vec2 corner = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    vLocal = corner * vec2(box);
    vec2 pos = vec2(aSprite.xy) + vLocal;
    float depth = uDepth != 0 ? (float((aAttr2 >> 10) & 3) + 0.5) / 4.0 : 0.0;
    gl_Position = vec4(pos / uTarget * 2.0 - 1.0, depth * 2.0 - 1.0, 1.0);
    if (shape == 3 || (a0 & 0x300) == 0x200 || ((a0 >> 10) & 3) == 2) gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
    vSprite = aSprite;
    vAttr2 = aAttr2;
    vSize = size;
}
