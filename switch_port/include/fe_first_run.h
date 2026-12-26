#ifndef FE_FIRST_RUN_H
#define FE_FIRST_RUN_H
/*
 * The first run's screens (ROM_DATA=import), in their order: the language
 * (fe_language.h), the ROM (fe_rom.h), the Game Boy tables' ROM, which may be
 * passed over (fe_rom.h too), and the 3D models (fe_models.h). They run before
 * the game and its renderers are started, on the frontend's kit alone
 * (fe_ui.h); nx_platform.c shows one after the other. The last two come over
 * a menu too, with one more (fe_addgb.h).
 */
#include <stdbool.h>

#include "fe_addgb.h"
#include "fe_language.h"
#include "fe_models.h"
#include "fe_rom.h"

/* Is one of them on screen? (its buttons are then what is tapped) */
static inline bool FeFirstRun_Active(void)
{
    return FeLanguage_Active() || FeRom_Active() || FeModels_Active() || FeAddGb_Active();
}

#endif
