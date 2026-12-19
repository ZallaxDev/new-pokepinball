// The HUD layer (BG0) of the GBA screen, scrolled per line (two lines per
// uScroll entry: xy the even one, zw the odd one), as opaque as uAlpha says
// (0 .. 16 in its low byte, four lines per entry) and brightened or dimmed
// as its next byte says (16 + -16 .. 16); its priority goes to the depth
// buffer for the screen sprites.
layout(std140, binding = 0) uniform Block {
    ivec4 uScroll[80];
    ivec4 uAlpha[40];
    int uControl;
};
#include "gba_common.glsl"
layout(location = 0) out vec4 fragColour;
void main() {
    ivec2 p = ivec2(gl_FragCoord.xy);
    int size = (uControl >> 14) & 3, map = ((uControl >> 8) & 31) * 0x800;
    int chars = ((uControl >> 2) & 3) * 0x4000;
    bool c256 = (uControl & 128) != 0;
    int mapW = (size & 1) != 0 ? 512 : 256, mapH = (size & 2) != 0 ? 512 : 256;
    ivec4 s = uScroll[p.y >> 1];
    ivec2 scroll = (p.y & 1) != 0 ? s.zw : s.xy;
    int mx = (p.x + scroll.x) & (mapW - 1), my = (p.y + scroll.y) & (mapH - 1);
    int a = map + MapOffset(mx >> 3, my >> 3, size);
    int entry = Byte(a) | (Byte(a + 1) << 8);
    int tile = entry & 1023, px = mx & 7, py = my & 7;
    int address = chars + tile * (c256 ? 64 : 32);
    if (address >= 0x10000) discard;
    if ((entry & 0x400) != 0) px = 7 - px;
    if ((entry & 0x800) != 0) py = 7 - py;
    int index = Pixel(address, px, py, c256);
    if (index == 0) discard;
    fragColour = Colour(c256 ? index : (entry >> 12) * 16 + index, 0);
    // Selects, not uAlpha[p.y >> 2][p.y & 3]: a vector component picked by
    // a variable came out wrong under deko3d (gba_board.frag).
    ivec4 lines = uAlpha[p.y >> 2];
    int k = p.y & 3;
    int line = k == 0 ? lines.x : k == 1 ? lines.y : k == 2 ? lines.z : lines.w;
    int fade = ((line >> 8) & 255) - 16;
    fragColour.rgb = mix(fragColour.rgb, vec3(fade > 0 ? 1.0 : 0.0), float(abs(fade)) / 16.0);
    fragColour.a *= float(line & 255) / 16.0;
    gl_FragDepth = (float(uControl & 3) + 0.5) / 4.0;
}
