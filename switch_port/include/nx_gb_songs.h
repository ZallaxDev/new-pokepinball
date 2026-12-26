#ifndef NX_GB_SONGS_H
#define NX_GB_SONGS_H
/*
 * The Game Boy tables' own songs (MUSIC.md). They are only recordings: on those
 * tables, and where they are chosen, the engine goes on playing Ruby and
 * Sapphire's, and one of these is what is heard of it (bridge/nx_gb_music.c says
 * which). Their numbers are over the engine's own (sound/song_table.inc), which
 * music.pack has too.
 *
 * scripts/music_pack.py reads the names here: mus_gb_field_red.flac.
 */
#define MUS_GB_FIELD_RED      0x201 /* RedField */
#define MUS_GB_FIELD_BLUE     0x202 /* BlueField */
#define MUS_GB_CATCH_RED      0x203 /* CatchEmRed: Catch 'Em mode and Evolution */
#define MUS_GB_CATCH_BLUE     0x204 /* CatchEmBlue */
#define MUS_GB_MAP_MOVE       0x205 /* HurryUpRed, and HurryUpBlue: the same notes */
#define MUS_GB_MEWTWO         0x206 /* MewtwoStage */
#define MUS_GB_GASTLY         0x207 /* GastlyInTheGraveyard */
#define MUS_GB_HAUNTER        0x208 /* HaunterInTheGraveyard: Gastly's, two semitones up */
#define MUS_GB_GENGAR         0x209 /* GengarInTheGraveyard */
#define MUS_GB_DIGLETT        0x20A /* WhackTheDiglett */
#define MUS_GB_DUGTRIO        0x20B /* WhackTheDugtrio */
#define MUS_GB_MEOWTH         0x20C /* MeowthStage */
#define MUS_GB_SEEL           0x20D /* SeelStage */
#define MUS_GB_TABLE_SELECT   0x20E /* FieldSelect: the choice of table, with Red and Blue up */

#endif
