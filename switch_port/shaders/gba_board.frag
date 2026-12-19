// A text background (BG3 or BG2 of a board) whole: 256 x 512 pixels; the
// board rows kept outside VRAM are slot 2 (64 rows of 1 KiB).
layout(std140, binding = 0) uniform Block {
    ivec2 uRowMask; // bit r: board row r comes from uRows
    int uControl;
    int uStreamed;
    int uOpaque;
};
#include "gba_common.glsl"
layout(binding = 2) uniform usampler2D uRows;
layout(location = 0) out vec4 fragColour;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    int tx = p.x >> 3, ty = p.y >> 3;
    int size = (uControl >> 14) & 3, map = ((uControl >> 8) & 31) * 0x800;
    int chars = ((uControl >> 2) & 3) * 0x4000;
    bool c256 = (uControl & 128) != 0;
    int a = map + MapOffset(tx, ty, size);
    int entry = Byte(a) | (Byte(a + 1) << 8);
    int tile = entry & 1023, px = p.x & 7, py = p.y & 7;
    if ((entry & 0x400) != 0) px = 7 - px;
    if ((entry & 0x800) != 0) py = 7 - py;
    int index = 0;
    // A select, not uRowMask[ty >> 5]: a vector component picked by a
    // variable came out wrong for the second half under deko3d.
    int rowMask = ty < 32 ? uRowMask.x : uRowMask.y;
    bool fromRows = tile < uStreamed && ty < 64 && ((rowMask >> (ty & 31)) & 1) != 0;
    if (fromRows) {
        int base = ty * 0x400 + (tile & 31) * 32;
        int b = int(texelFetch(uRows, ivec2((base + py * 4 + (px >> 1)) & 1023, ty), 0).r);
        index = c256 ? 0 : (b >> ((px & 1) * 4)) & 15;
    } else {
        int address = chars + tile * (c256 ? 64 : 32);
        if (address < 0x10000) index = Pixel(address, px, py, c256);
    }
    // One write, no early return (one lost its write under deko3d, as in
    // post_down.frag).
    if (index == 0) fragColour = uOpaque != 0 ? Colour(0, 0) : vec4(0.0);
    else fragColour = Colour(c256 ? index : (entry >> 12) * 16 + index, 0);
}
