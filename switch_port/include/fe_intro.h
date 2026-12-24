#ifndef FE_INTRO_H
#define FE_INTRO_H
/*
 * The remastered intro (fe_intro.c): the original's animation frame for
 * frame (src/intro.c's timeline ported, the GBA's 60 Hz steps kept), drawn
 * with the original's pictures smoothed, and a few of vector art, at any
 * resolution and shape of screen. It
 * starts with "Zallax Presents" where the Game Boy Player screen was and
 * ends where the original hands over to the title screen.
 *
 * The game drives it through bridge/nx_frontend_bridge.c (the platform side
 * never sees the game's headers): one FeIntro_Step per frame, the sounds it
 * asks for played by the bridge.
 */
#include <stdbool.h>
#include <stdint.h>
typedef struct NxGfxTexture NxGfxTexture; /* nx_gfx.h */

/* What the game's data gives the intro: its sounds (song numbers, opaque
 * here) and the title's jingle (song and frame of each of its notes). */
typedef struct
{
    int jingle[10][2];
    int sparkle;  /* the sound as the title text turns into a spark */
    int opening;  /* the intro's music */
} FeIntroConfig;

typedef enum
{
    FE_SOUND_NONE,
    FE_SOUND_SONG,       /* start song arg */
    FE_SOUND_BGM_VOLUME, /* the music's volume to arg (0x100 full) */
    FE_SOUND_STOP_ALL,
} FeSoundKind;

typedef struct
{
    FeSoundKind kind;
    int arg;
} FeSound;

#define FE_INTRO_MAX_SOUNDS 4

void FeIntro_Start(const FeIntroConfig *config);
/* One frame: keys newly pressed (GBA bits: A 1, Start 8 skip it). Returns
 * false once the intro is over (the game then goes to its title screen);
 * sounds gets the frame's sounds, *soundCount how many. */
bool FeIntro_Step(uint16_t newKeys, FeSound *sounds, int *soundCount);
/* True between Start and the end: the platform draws the intro instead of
 * the GBA picture. */
bool FeIntro_Active(void);
/* The frame stepped last, into out (width x height). */
void FeIntro_Draw(NxGfxTexture *out, int width, int height);

#endif
