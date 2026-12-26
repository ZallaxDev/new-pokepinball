# The remastered soundtrack

The game plays a remastered recording of a song in place of the original
whenever there is one, and the original otherwise. This file lists every song
the game plays, by place, says how a recording is made and dropped in, and
how the game plays it.

## How it plays

- The game's own sound engine goes on playing its songs as always: when a song
  starts, stops, fades, comes back after a pause or ends is the original's,
  and so is every sound effect (the music player's voices are still mixed,
  only not heard, so that the effects get the same channels they always did).
  The recording of the same song is mixed in its place and follows it: it
  starts with it, stops and goes on with it, takes its fades and volume
  changes, and starts again when the song is started again.
- A **classic game** always has the original music, and so does every place
  with the option **Classic soundtrack** on (Options > Sound, off by default).
  Turning it on mid-song brings the original in where it is.
- A song with no recording, or one that cannot be read, plays the original,
  with nothing said. The game's volume applies to both.
- On the **Game Boy tables** (the remastered Red and Blue) the engine plays Ruby
  and Sapphire's songs, and the recording heard is the table's own
  (`bridge/nx_gb_music.c`; the list below). Where it has none, what is heard is
  the song's: Ruby and Sapphire's recording, or their original. There, Classic
  soundtrack gives Ruby and Sapphire's original music, as the engine plays it.
  The classic Red and Blue are the old game's ROM, with its own music: nothing
  here touches them.
- The music test (Options > Sound) plays the recordings too: the quickest way
  to hear one in the game.
- A recording loops between its loop points, sample-exact (see Loops); one
  with no loop plays once to its end, even if the original's jingle is
  shorter, unless another song starts.
- Decoding and reading happen on a thread of their own, a little ahead; the
  game's thread only takes what each frame needs, so a recording cannot hold
  the game up. (A song that starts before its first frames are decoded starts
  a frame or two late. In a recorded run, `wav=1` without a window or with an
  input script, the game waits for them instead, so that `audio.wav` is the
  same every time.)

## Making a recording

One file per song in `switch_port/assets/music/`, named by its constant in the
list below in small letters: `mus_field_ruby.flac`.

- **FLAC or WAV** (16 or 24 bit, 44.1 or 48 kHz, stereo or mono) is best: the
  build makes it Ogg Vorbis at quality 6 (about 190 kbit/s, not told apart
  from the master), cut at the loop's end. **Ogg Vorbis** is taken as it is.
- **Export the loop played again past its end**: the intro, the looping part,
  then the looping part again, at least a few seconds of it and best a whole
  second time round (a fade or an ending after that is fine). The loop is
  found where the song repeats itself; a song exported only up to its loop
  point has nothing repeated to find.
- The second time round should be the same samples as the first (the loop
  copied in the editor, or rendered from the same notes with nothing
  random). A loop played again differently is not found: write its `.loop`
  by hand, on the beat, cut where the two waveforms meet (`method = hand`;
  `mus_field_ruby.loop` is one).
- The level does not matter much: each song is brought to the original
  music's level beside the game's sounds (`gain_db` in its `.loop`).
- A jingle that plays once (the ones marked *once* below) needs no loop.
- Add its row to `switch_port/assets/music/CREDITS.md` (title, who made it,
  licence): the credits screen lists it.

Then build (`make -C switch_port PLATFORM=host`): the song's loop is found and
written beside it as `mus_field_ruby.loop`, and the song goes into
`music.pack`. Keep the `.loop` with the song (commit both).

## Loops

`scripts/music_loop.py` finds a song's loop by listening to it:

1. each 21 ms of the song as its energy in 48 bands; for every lag, the
   stretch where the song matches itself that much later. The lag whose
   matching copy ends latest in the song is the loop's length (the second time
   round goes on to the end), to 21 ms;
2. the length to the sample, from the waveform against itself that much later;
3. the cut on a beat inside the repeated part (tempo and phase from the
   onsets), the earliest where the two sides of the seam differ least, a
   little before the onset.

It writes the `.loop` beside the song, plain text, to be corrected by hand:

    loop_start = 448032     # 9.334 s
    loop_end = 1545168      # 32.191 s: from here on from loop_start
    gain_db = -7.0          # its level beside the game's sounds
    seam_db = 120.0         # the seam's two sides alike to this many dB (40: clean)
    method = repeat         # repeated for 25.1 s past the loop

Frames at the file's own rate, counted from 0. `loop = none` in place of the
two points plays it once. The game reads `loop_start`, `loop_end` (or
`loop = none`) and `gain_db`; the rest is for people.

- `music_loop.py --force SONG` finds it again; `--check SONG` says how clean
  the seam of its `.loop` is (a lossless file whose loop repeats exactly is
  alike to 100 dB or more; an Ogg Vorbis one to 20-25 dB, its coding noise,
  which is not heard); `--seam OUT.wav SONG` writes the six seconds before
  the loop's end and the six after its start, joined, to listen to.
- `method = end`: nothing repeated, so the song's last seconds were matched
  against an earlier part; check it by ear. A short repeat (under 8 s) is
  marked to be checked as well.

## Size

`music.pack` holds each song cut at its loop's end: at quality 6, about
1.4 MB a minute of music. The original songs, each up to its loop's end, come
to 24.5 minutes: recordings as long would make a music.pack of some 35 MB, in
every build that carries it. A recording is read from the pack as it plays,
never whole: in memory the game keeps 0.7 s decoded ahead (128 KB) and the
decoder's own state (some 100 KB).

The decoder is libvorbisfile on the Switch (devkitPro's portlibs) and in a
build for one's own Linux PC; the Windows, AppImage and Android builds carry
stb_vorbis (`third_party/stb_vorbis`). `make MUSIC_DECODER=stb` tries that one
on the PC.

## The songs, by place

The constant is the song's name in `include/constants/bg_music.h` and its
number in the game's song table; *BGM* is its number in the game's music test.
Lengths and loops are the original's at the port's 60 frames a second (the
Game Boy Advance plays them 0.5 % slower); a recording need not keep them.
*Loop* is the part that repeats, from its start to its end; *once*: played
once. *Remastered*: ✓ where the recording is in, its loop set and tried in the
game. The set is complete with these: the songs without ✓ keep the original's
in every mode.

### Menus

| Place | Constant | No. | BGM | Length | Loop | Tempo | Remastered |
|---|---|---|---|---|---|---|---|
| Opening (the intro, to the title) | `MUS_OPENING` | 0x08 | 4 | 30.0 s | once | 168 | |
| Title screen and main menu, and what opens over it: options, collection, credits | `MUS_TITLE` | 0x01 | 1 | 10.4 s | 3.6-10.4 s | 142 | ✓ |
| Field select (choosing the table), and the bonus field select | `MUS_TABLE_SELECT` | 0x03 | 2 | 48.6 s | 0.2-48.6 s | 124 | ✓ |
| Pokédex | `MUS_POKEDEX` | 0x2E | 6 | 68.0 s | 8.0-68.0 s | 128 | |
| High scores, and entering a name after a game | `MUS_HIGH_SCORE` | 0x09 | 5 | 60.0 s | 8.0-60.0 s | 120 | ✓ |
| A score entered (the banner after the name) | `MUS_SUCCESS` | 0x11 | 13 | 3.8 s | once | 150 | |
| The title's demonstration game | the tables' own: `MUS_FIELD_RUBY`, `MUS_FIELD_SAPPHIRE` | | | | | | |

### The tables (Ruby and Sapphire)

| Place | Constant | No. | BGM | Length | Loop | Tempo | Remastered |
|---|---|---|---|---|---|---|---|
| Ruby's table | `MUS_FIELD_RUBY` | 0x1C | 20 | 49.4 s | 5.3-49.4 s | 136 | ✓ |
| Ruby's table, every other round of bonus stages (from the second) | `MUS_FIELD_RUBY2` | 0x5B | 23 | 65.3 s | 0.0-65.3 s | 114 | |
| Sapphire's table | `MUS_FIELD_SAPPHIRE` | 0x20 | 24 | 76.5 s | 6.5-76.5 s | 144 | ✓ |
| Sapphire's table, every other round of bonus stages (from the second) | `MUS_FIELD_SAPPHIRE2` | 0x5C | 26 | 64.8 s | 0.8-64.8 s | 120 | |
| Catch 'Em mode, Ruby | `MUS_CATCH_EM_MODE` | 0x1D | 21 | 56.7 s | 3.3-56.7 s | 144 | ✓ |
| Catch 'Em mode, Sapphire | `MUS_CATCH_EM_MODE2` | 0x21 | 25 | 58.3 s | 3.3-58.3 s | 144 | ✓ |
| Evolution mode: choosing the Pokémon (Ruby; Sapphire's `MUS_EVO_MODE2` is the same song) | `MUS_EVO_MODE` | 0x1E | 22 | 30.4 s | 3.4-30.4 s | 142 | ✓ |
| A Pokémon evolving (the scene) | `MUS_EVOLUTION` | 0x1A | 19 | 32.0 s | 16.0-32.0 s | 120 | |
| Travel mode starting (the banner) | `MUS_TRAVEL_MODE_START` | 0x10 | 12 | 3.2 s | once | 140 | |
| Travel mode | `MUS_TRAVEL_MODE` | 0x17 | 17 | 59.1 s | 1.7-59.1 s | 138 | ✓ |
| Egg hatching (the hatch scene, and Sapphire's hatch machine) | `MUS_EGG_MODE_START` | 0x16 | 16 | 44.1 s | 1.8-44.1 s | 136 | |
| Egg mode (the hatched Pokémon walking the table) | `MUS_EGG_MODE` | 0x15 | 15 | 10.8 s | 3.6-10.8 s | 134 | ✓ |
| Jirachi's bonus (Catch 'Em for Jirachi) | `MUS_JIRACHI` | 0x2F | 34 | 34.2 s | 0.5-34.2 s | 114 | ✓ |
| The shop (the Mart) | `MUS_SHOP` | 0x0B | 7 | 58.1 s | 3.9-58.1 s | 124 | ✓ |
| A prize from the center hole or the shop | `MUS_PRIZE_AWARDED` | 0x14 | 14 | 2.4 s | once | 190 | |
| A Pokémon caught; a painting finished in Travel mode | `MUS_SUCCESS` | 0x11 | 13 | 3.8 s | once | 150 | |
| Evolution done (Sapphire's and Ruby's alike: a copy) | `MUS_SUCCESS2` | 0x12 | | 3.8 s | once | 150 | |
| Hurry up: a mode's timer running out | `MUS_HURRY_UP` | 0x19 | 18 | 8.1 s | 1.9-8.1 s | 112-156 | ✓ |
| Bonus stage ready (the hole open, simple bonus stages) | `MUS_BONUS_CHANCE` | 0x0E | 10 | 61.8 s | 5.3-61.8 s | 136 | ✓ |
| Bonus stage ready (the hole open, the legendary stages) | `MUS_BONUS_CHANCE_LEGENDARY` | 0x0F | 11 | 69.7 s | 1.9-69.7 s | 124 | ✓ |
| A ball lost | `MUS_END_OF_BALL` | 0x0D | 9 | 2.3 s | once | 180 | |
| A ball lost in a mode (Catch 'Em, Evolution, Travel, Jirachi; a copy) | `MUS_END_OF_BALL2` | 0x13 | | 2.3 s | once | 180 | |
| Game over (the last ball lost) | `MUS_SLOTS_PRIZE` | 0x0C | 8 | 15.7 s | once | 122 | |

### The bonus stages

| Place | Constant | No. | BGM | Length | Loop | Tempo | Remastered |
|---|---|---|---|---|---|---|---|
| Kecleon | `MUS_BONUS_FIELD_KECLEON` | 0x24 | 27 | 61.2 s | 0.0-61.2 s | 204 | ✓ |
| Duskull (the stage's first part) | `MUS_BONUS_FIELD_DUSKULL` | 0x25 | 28 | 91.4 s | 0.0-91.4 s | 84 | ✓ |
| Dusclops (its second part) | `MUS_BONUS_FIELD_DUSCLOPS` | 0x26 | 29 | 60.9 s | 3.6-60.9 s | 134 | ✓ |
| Spheal | `MUS_BONUS_FIELD_SPHEAL` | 0x27 | 30 | 54.5 s | 1.8-54.5 s | 132 | ✓ |
| Groudon | `MUS_BONUS_FIELD_GROUDON` | 0x28 | 31 | 63.3 s | 8.7-63.3 s | 110 | ✓ |
| Kyogre | `MUS_BONUS_FIELD_KYOGRE` | 0x29 | 32 | 52.4 s | 8.7-52.4 s | 110 | ✓ |
| Rayquaza | `MUS_BONUS_FIELD_RAYQUAZA` | 0x2A | 33 | 64.0 s | 4.0-64.0 s | 120 | ✓ |
| A bonus stage cleared (a copy of `MUS_SUCCESS`) | `MUS_SUCCESS3` | 0x2B | | 3.8 s | once | 150 | |
| A bonus stage over, not cleared (a copy of `MUS_END_OF_BALL`) | `MUS_END_OF_BALL3` | 0x2C | | 2.3 s | once | 180 | |

### Copies, and songs no place plays

- `MUS_SUCCESS2` and `MUS_SUCCESS3` are `MUS_SUCCESS`'s notes, `MUS_END_OF_BALL2`
  and `MUS_END_OF_BALL3` `MUS_END_OF_BALL`'s, `MUS_EVO_MODE2` `MUS_EVO_MODE`'s:
  one recording serves its copies (`music_pack.py`), unless a copy is given its
  own.
- In the music test only, never played by a place in the port:
  `MUS_EREADER` (0x05, BGM 3: the e-Reader screen, which the port does not
  have; 59.1 s, all of it loops), `MUS_UNKNOWN_0x6` (unused, 60.5 s),
  `MUS_UNKNOWN_0x18` (unused, 61.7 s), `MUS_UNKNOWN_0x5D` (unused, 61.7 s).
- `MUS_EMPTY_*` are silences: the game starts one to stop the music.

So 33 recordings cover every place: 27 that loop and 6 played once.

### The Game Boy tables (Red and Blue)

Songs of their own, by their number in `switch_port/include/nx_gb_songs.h`, over
the engine's. *Over* is what the engine plays there, and what is heard while the
recording is not in. The original's name is pret/pokepinball's; its loop is read
from the state of the old game's sound engine, and is always a whole number of beats.

| Place | File | The original | Over | Before the loop | Loop | Tempo | Remastered |
|---|---|---|---|---|---|---|---|
| Red's table | `mus_gb_field_red` | RedField | `MUS_FIELD_RUBY`, `MUS_FIELD_RUBY2` | 9.0 s | 57.9 s | 132.7 | ✓ |
| Blue's table | `mus_gb_field_blue` | BlueField | the same | 6.2 s | 47.0 s | 132.7 | ✓ |
| Catch 'Em mode and Evolution, Red | `mus_gb_catch_red` | CatchEmRed | `MUS_CATCH_EM_MODE`, `MUS_EVO_MODE` | 2.0 s | 72.3 s | 119.5 | ✓ |
| Catch 'Em mode and Evolution, Blue | `mus_gb_catch_blue` | CatchEmBlue | the same | 2.0 s | 74.3 s | 119.5 | ✓ |
| The map move, both tables | `mus_gb_map_move` | HurryUpRed, HurryUpBlue | `MUS_TRAVEL_MODE` | 1.8 s | 23.5 s | 163.4 | ✓ |
| Mewtwo, both tables | `mus_gb_mewtwo` | MewtwoStage | `MUS_BONUS_FIELD_RAYQUAZA` | 5.6 s | 35.2 s | 170.7 | ✓ |
| The ghosts: Gastly | `mus_gb_gastly` | GastlyInTheGraveyard | `MUS_BONUS_FIELD_DUSKULL` | 0 s | 27.3 s | 70.3 | ✓ |
| The ghosts: Haunter | `mus_gb_haunter` | HaunterInTheGraveyard | the same | 0 s | 27.3 s | 70.3 | ✓ |
| The ghosts: Gengar | `mus_gb_gengar` | GengarInTheGraveyard | `MUS_BONUS_FIELD_DUSCLOPS` | 3.1 s | 18.7 s | 154.1 | ✓ |
| Diglett | `mus_gb_diglett` | WhackTheDiglett | `MUS_BONUS_FIELD_KECLEON` | 2.0 s | 41.8 s | 91.9 | ✓ |
| Dugtrio | `mus_gb_dugtrio` | WhackTheDugtrio | `MUS_BONUS_FIELD_GROUDON` | 5.0 s | 36.2 s | 132.7 | ✓ |
| Meowth | `mus_gb_meowth` | MeowthStage | any bonus board's | 2.7 s | 41.0 s | 199.1 | ✓ |
| Seel | `mus_gb_seel` | SeelStage | any bonus board's | 2.2 s | 69.2 s | 124.9 | ✓ |
| The choice of table, with Red and Blue up | `mus_gb_table_select` | FieldSelect | `MUS_TABLE_SELECT` | 3.8 s | 7.6 s | 125.8 | ✓ |

- "HurryUp" is a name only: the old game starts it with the map move and ends it
  with it. Its modes' last seconds have no song; here `MUS_HURRY_UP` goes on
  sounding there, as in Ruby and Sapphire.
- HurryUpRed and HurryUpBlue are the same to the sample: one recording. The
  Haunter's is the Gastly's, note by note, two semitones up: without its
  own file it would be the Gastly's recording, started again.
- Not needed: the old game's short tunes (a catch, a ball lost, game over), which
  stay Ruby and Sapphire's, and its songs for screens that are the port's own
  here (Title, Options, Pokedex, HiScore, NameEntry, EndCredits,
  the last for the best score's name).
- Where the table is chosen, that song and Ruby and Sapphire's cross over in 1.2 s
  as the page changes, and each goes on from where it was left
  (`NxMusicBgm.blends`). Everywhere else a song starts at once, from its beginning.
- `scripts/check_gb_music.py ROM` gives every song a tone and says which is heard
  in each of these places, on Red and on Ruby.
