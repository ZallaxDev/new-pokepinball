// Which of the Game Boy tables' recordings is heard of the song that the engine
// plays on them (nx_gb_songs.h, MUSIC.md). Nothing here changes a game: the
// engine starts, stops and fades Ruby and Sapphire's songs as it did, and one
// whose recording is not there is heard as theirs.
#include "global.h"
#include "main.h"
#include "constants/bg_music.h"
#include "gb_table.h"
#include "nx_gameboy_bridge.h"
#include "nx_gb_music.h"
#include "nx_gb_songs.h"
#include "nx_gb_walls.h"

// gGbState.bonus.phase on the ghosts' board (nx_gb_bonus.c: GENGAR_HAUNTER).
// The engine has one song for the Gastly and the Haunter, the old game two.
#define PHASE_HAUNTER 1

static int BonusSong(int song)
{
    switch (gGbState.bonus.board)
    {
    case GB_BONUS_MEWTWO:
        return MUS_GB_MEWTWO;
    case GB_BONUS_MEOWTH:
        return MUS_GB_MEOWTH;
    case GB_BONUS_SEEL:
        return MUS_GB_SEEL;
    case GB_BONUS_DIGLETT:
        return song == MUS_BONUS_FIELD_GROUDON ? MUS_GB_DUGTRIO : MUS_GB_DIGLETT;
    case GB_BONUS_GENGAR:
        if (song == MUS_BONUS_FIELD_DUSCLOPS)
            return MUS_GB_GENGAR;
        return gGbState.bonus.phase == PHASE_HAUNTER ? MUS_GB_HAUNTER : MUS_GB_GASTLY;
    }
    return 0;
}

int GbMusic_Song(int song)
{
    bool8 blue = gGbTable == GB_TABLE_BLUE;

    // The choice of table: whether Red and Blue's page is up (no field is
    // chosen by a number that is not one of theirs).
    if (song == MUS_TABLE_SELECT && gMain.mainState == STATE_FIELD_SELECT)
        return NxGameBoyBridge_SelectField(-1) ? MUS_GB_TABLE_SELECT : 0;
    if (gGbTable == GB_TABLE_NONE || gMain.mainState != STATE_GAME_MAIN)
        return 0;
    switch (song)
    {
    case MUS_FIELD_RUBY:
    case MUS_FIELD_RUBY2:
        return blue ? MUS_GB_FIELD_BLUE : MUS_GB_FIELD_RED;
    case MUS_CATCH_EM_MODE:
    case MUS_EVO_MODE: // (the old game has no other for it)
        return blue ? MUS_GB_CATCH_BLUE : MUS_GB_CATCH_RED;
    case MUS_TRAVEL_MODE: // HurryUp by name: it is the map move's, from its start to its end
        return MUS_GB_MAP_MOVE;
    case MUS_BONUS_FIELD_KECLEON:
    case MUS_BONUS_FIELD_DUSKULL:
    case MUS_BONUS_FIELD_DUSCLOPS:
    case MUS_BONUS_FIELD_SPHEAL:
    case MUS_BONUS_FIELD_GROUDON:
    case MUS_BONUS_FIELD_KYOGRE:
    case MUS_BONUS_FIELD_RAYQUAZA:
        return ON_GB_BONUS ? BonusSong(song) : 0;
    }
    return 0;
}
