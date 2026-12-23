// Smooth-art (uArt == 1) lit soft-shadow Sapphire playfield combiner:
// omits ArtGrad pixel-sharp filter, uShadows==2, 4-tap tent, uLit and specular branches.
#define TABLE_MODE 11
#define TABLE_CUT 0
#define TABLE_REFLECT 0
#define TABLE_OPAQUE 1
#define FLOOR_FLAT 1
#define TABLE_LIT 1
#define TABLE_VOGEL 1
#define TABLE_NO_SPEC 1
#define TABLE_SMOOTH 1
#include "table.frag"
