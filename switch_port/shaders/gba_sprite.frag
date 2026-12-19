// A sprite's pixels found as the GBA does (flips, affine matrix, 1D or 2D
// mapping).
#include "gba_sprite_block.glsl"
#include "gba_common.glsl"
layout(location = 0) flat in ivec4 vSprite;
layout(location = 1) flat in int vAttr2;
layout(location = 2) flat in ivec2 vSize;
layout(location = 3) in vec2 vLocal;
layout(location = 0) out vec4 fragColour;
void main() {
    int a0 = vSprite.z, a1 = vSprite.w, a2 = vAttr2;
    ivec2 d = ivec2(floor(vLocal));
    int w = vSize.x, h = vSize.y, tx, ty;
    bool c256 = (a0 & 0x2000) != 0;
    if ((a0 & 0x100) != 0) {
        ivec4 m = uAffine[(a1 >> 9) & 31];
        int bw = (a0 & 0x200) != 0 ? w * 2 : w, bh = (a0 & 0x200) != 0 ? h * 2 : h;
        int cx = d.x - bw / 2, cy = d.y - bh / 2;
        tx = ((m.x * cx + m.y * cy) >> 8) + w / 2;
        ty = ((m.z * cx + m.w * cy) >> 8) + h / 2;
        if (tx < 0 || tx >= w || ty < 0 || ty >= h) discard;
    } else {
        tx = (a1 & 0x1000) != 0 ? w - 1 - d.x : d.x;
        ty = (a1 & 0x2000) != 0 ? h - 1 - d.y : d.y;
    }
    int rowTiles = uMapping1d != 0 ? (w / 8) * (c256 ? 2 : 1) : 32;
    int tile = (a2 & 1023) + (ty >> 3) * rowTiles + (tx >> 3) * (c256 ? 2 : 1);
    int address = 0x10000 + (tile & 1023) * 32;
    if (address + (c256 ? 64 : 32) > 0x18000) discard;
    int index = Pixel(address, tx & 7, ty & 7, c256);
    if (index == 0) discard;
    fragColour = Colour(c256 ? index : ((a2 >> 12) & 15) * 16 + index, 1);
    gl_FragDepth = uDepth != 0 ? (float((a2 >> 10) & 3) + 0.5) / 4.0 : 0.0;
}
