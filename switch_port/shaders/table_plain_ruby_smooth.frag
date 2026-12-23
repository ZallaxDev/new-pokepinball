// Smooth-art (uArt == 1) lit soft-shadow combiner for Ruby cabinet/walls:
// omits ArtGrad pixel-sharp filter, SapphireCabinet, specular and fast-shadow branches.
#define TABLE_MODE 0
#define TABLE_CUT 0
#define TABLE_REFLECT 0
#define TABLE_OPAQUE 1
#define TABLE_CABINET 1
#define TABLE_LIT 1
#define TABLE_VOGEL 1
#define TABLE_NO_SPEC 1
#define TABLE_SMOOTH 1
#include "table.frag"
