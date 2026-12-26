#ifndef GB_PHYSICS_H
#define GB_PHYSICS_H

#include <stdbool.h>

struct mCore;

/* Ruby and Sapphire's physics on this core's game, or (off) its own again. To
 * be off before the core is closed. */
void GbPhysics_Set(struct mCore *core, bool on);

#endif
