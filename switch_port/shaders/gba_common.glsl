// GBA graphics decoded on the GPU (nx_gpu_gba.c): VRAM as a 1024 x 96 byte
// texture (slot 0), the palettes as 256 x 2 colours (slot 1: row 0 BG,
// row 1 OBJ).
layout(binding = 0) uniform usampler2D uVram;
layout(binding = 1) uniform sampler2D uPalette;
int Byte(int a) { return int(texelFetch(uVram, ivec2(a & 1023, a >> 10), 0).r); }
int Pixel(int address, int x, int y, bool c256) {
    if (c256) return Byte(address + y * 8 + x);
    return (Byte(address + y * 4 + (x >> 1)) >> ((x & 1) * 4)) & 15;
}
vec4 Colour(int index, int row) { return texelFetch(uPalette, ivec2(index, row), 0); }
int MapOffset(int x, int y, int size) {
    int block = size == 1 ? (x >> 5) & 1 : size == 2 ? (y >> 5) & 1
              : size == 3 ? ((x >> 5) & 1) + ((y >> 5) & 1) * 2 : 0;
    return block * 0x800 + (y & 31) * 64 + (x & 31) * 2;
}
