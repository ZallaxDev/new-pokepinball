#ifndef FE_CHEATS_H
#define FE_CHEATS_H
/*
 * The cheats' page of the extras (fe_ereader.c): the cheats there are, each
 * with its switch in the settings, and a tile for the row. What they do in a
 * game: bridge/nx_cheats_bridge.c.
 */
#include <stdbool.h>

enum { FE_CHEATS = 8 };

const char *FeCheats_Name(int cheat);
const char *FeCheats_Help(int cheat);
bool FeCheats_IsOn(int cheat);
bool FeCheats_AnyOn(void);
void FeCheats_Set(int cheat, bool on);
void FeCheats_AllOff(void);
/* What it "types" into the handheld: letters and numbers of our own. */
const char *FeCheats_Code(int cheat);
/* Its tile, w wide, h high, the middle at x, y (inside a FeUi frame). */
void FeCheats_Tile(int cheat, float x, float y, float w, float h, float alpha);

#endif
