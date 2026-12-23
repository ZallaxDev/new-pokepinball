// Opaque solid-white lit soft-shadow combiner for Sapphire walls/sides/slings:
// skips uTex0 fetch, Art(), backglass, specular and fast-shadow branches.
#define TABLE_MODE 0
#define TABLE_CUT 0
#define TABLE_REFLECT 0
#define TABLE_OPAQUE 1
#define TABLE_CABINET 2
#define TABLE_SOLID 1
#define TABLE_LIT 1
#define TABLE_VOGEL 1
#define TABLE_NO_SPEC 1
#include "table.frag"
