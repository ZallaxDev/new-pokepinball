/* The game's public name and its data folder's name, for the C code. They are
 * written in switch_port/product.mk; scripts/check_names.py checks that these
 * agree with it. Its version is in nx_version.h, which the build makes from
 * the same file: NX_GAME_VERSION ("1.2.3") and NX_GAME_VERSION_CODE (a number
 * that only goes up: the one to compare two builds by), and both as they are
 * shown, NX_GAME_VERSION_TEXT ("1.2.3 (4)"); the game's page, NX_GAME_SITE;
 * and where its updates come from, NX_GAME_REPOSITORY and NX_GAME_UPDATE_KEY
 * (nx_update.h). */
#ifndef NX_PRODUCT_H
#define NX_PRODUCT_H

#include "nx_version.h"

#define NX_GAME_NAME "New Poké Pinball Ruby and Sapphire"
#define NX_GAME_SLUG "new-pokepinball"

/* The data folder's name before the game had its public name. A new data folder
 * that does not exist yet starts as a copy of the old one (nx_platform.c,
 * CopyOldData); the old one is never changed. */
#define NX_OLD_DATA_SLUG "pokepinball"

#endif
