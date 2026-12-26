/* The pointers that are in the middle of the songs' bytes (the music's jumps),
 * written as the program starts, before anything plays: Apple's linker places
 * aligned ones only (scripts/elf2macho.py lists the others here). What the
 * import puts back later from the player's ROM goes around them. */
#include <stdint.h>
#include <string.h>

typedef struct
{
    unsigned char *where;
    void *target;
} Loose;
extern const Loose kFirst[] __asm("section$start$__DATA$__nxloose"), kEnd[] __asm("section$end$__DATA$__nxloose");

__attribute__((constructor)) static void PlaceLoosePointers(void)
{
    for (const Loose *p = kFirst; p < kEnd; p++)
        memcpy(p->where, &p->target, sizeof(p->target));
}
