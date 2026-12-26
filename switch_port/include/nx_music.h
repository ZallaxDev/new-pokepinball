#ifndef NX_MUSIC_H
#define NX_MUSIC_H
/*
 * The remastered soundtrack (nx_music.c, MUSIC.md): recordings in music.pack,
 * one per song of the game, played in place of the game's own music. The
 * game's sound engine plays its songs as always, so that what the game does
 * with them (when they start, stop, fade, end) is the original's; only what
 * is heard changes: the music player's voices are silenced in the mixer and
 * the recording of the same song is mixed in, following it. A song with no
 * recording, a classic game, and the "Classic soundtrack" option keep the
 * original music.
 *
 * No game headers here: the bridge (nx_game_bridge.c) reads the music player.
 */
#include <stdbool.h>
#include <stdint.h>

/* The game's music player, as the bridge reads it. */
typedef struct
{
    int song;          /* its number in the game's song table (MUS_*) */
    int table;         /* the recording to be heard of it for a Game Boy table, if it is there (nx_gb_songs.h); 0: song's */
    uint32_t starts;   /* songs started so far: a song started again is seen */
    bool playing;      /* its tracks are running */
    bool paused;       /* stopped, and may be continued */
    int volume;        /* its volume control and fades, 0..64 */
    bool classic;      /* a classic game is on: the original music */
    bool blends;       /* when another recording is heard of the same start, it comes in softly over the one that
                        * was, and each goes on from where it was left (else: at once, from its beginning) */
} NxMusicBgm;

/* Implemented by the bridge. */
void NxBridge_MusicBgm(NxMusicBgm *out);

/* Reads music.pack's list (once) and starts the decoder's thread. Without it
 * (or without a decoder in this build) the game's own music plays. */
void NxMusic_Load(void);
void NxMusic_Shutdown(void);
/* From here on NxMusic_Mix waits for the decoder instead of going without
 * what it does not have yet: the same run gives the same sound however busy
 * the computer is. For recorded runs (wav=1), never for a player's. */
void NxMusic_WaitForDecoder(void);
/* Whether a recording plays in place of this song now: there is one, it can
 * be read, and neither the option nor a classic game asks for the original. */
bool NxMusic_Replaces(const NxMusicBgm *bgm);
/* Adds the recording that follows the music player to frames of stereo
 * sound at rate (the game's own, before the output's conversion). */
void NxMusic_Mix(int16_t *stereo, int frames, int rate);

#endif
