# Provenance

Where every part of *New Poke Pinball Ruby and Sapphire* comes from, and what ships where.
Licences and notices are in [`NOTICE.md`](NOTICE.md); the 3D models, one row per species, in
[`MODELS.md`](MODELS.md).

## Components

| Component | Origin | Licence / status | In the repository | In a release |
|---|---|---|---|---|
| Platform code, renderers, frontend, shaders (`switch_port/src`, `include`, `bridge`, `shaders`) | this project | `LICENSE-PORT.md` | yes | compiled into the game |
| Android project (`android_port/`) | this project | `LICENSE-PORT.md` | yes | compiled into the APK |
| Build and asset scripts (`switch_port/scripts`, `switch_port/tools`, `android_port/scripts`) | this project | `LICENSE-PORT.md` | yes | run at build time |
| Table generators and Blender scripts (`3ds_port/tools/board/`) | this project (inherited from its 3DS port) | `LICENSE-PORT.md` | yes | the tables' geometry, compiled in |
| pret/pokepinballrs decompilation (`src/`, `include/`, `data/`, `asm/`, `tools/`) | pret, commit `33ad42e` | **no licence stated**; not relicensed | fetched and pinned; our changes as patches | compiled game logic |
| Portable layer added to the decompilation (`src/platform/`, `include/platform/`, in `patches/pokepinballrs/0003-platform-layer.patch`) | see "The portable layer" below | see below | as a patch | compiled game logic |
| The game's graphics, sound, text and data | the player's ROM | © Nintendo / Creatures / GAME FREAK | **never** | **never**: made on the player's device as `game.pack` |
| 3D Pokémon models | [Pokemon-3D-api/assets](https://github.com/Pokemon-3D-api/assets) | per file, see `MODELS.md`; 101 files name no author or licence | no | **not in the packages**: downloaded on first run as `models.pack` from [ZallaxDev/assets](https://github.com/ZallaxDev/assets) (`switch_port/models.lock`) |
| Pose and view settings of each model (`switch_port/assets/**/*.json`) | this project | `LICENSE-PORT.md` | yes | baked into `models.pack` |
| Text atlases (`switch_port/src/fe_font.h`, `nx_font.h`) | rendered from Noto Sans, Noto Sans CJK JP and DejaVu Sans Bold | SIL OFL 1.1 / Bitstream Vera licence (`licenses/`) | yes | compiled in |
| Menu sounds (`switch_port/art/sfx/*.wav`) | synthesized with Lumina SFX v1.5.0 | Lumina Open Game Audio License 1.0 (not to be handed out alone as an asset pack) | yes, as part of the game's sources | `sfx.pack` |
| Menu sound recipe (`switch_port/art/sfx/recipes/ui-family.ts`) | this project, adapting pieces of Lumina's code | MIT for those pieces (LuminaBench contributors) | yes | no |
| Interface texts and translations (`switch_port/texts/`) | this project | `LICENSE-PORT.md` | yes | compiled in |
| Pokédex descriptions | English: the game's, from the ROM; other languages: to be translated for this project with AI tools (see `AI_DISCLOSURE.md`) | the English text is the game's | English never; translations when done | English made on the device |
| SDL2, zlib, libcurl, libnx, deko3d, Mesa, runtimes | their projects | see `NOTICE.md` | no | linked; `SDL2.dll` beside the Windows game |

## The portable layer

The decompilation builds a GBA ROM; to run as a native program it needs what the GBA's hardware
and BIOS did. Patch `0003-platform-layer.patch` adds that as new files under `src/platform/` and
`include/platform/`. None of them is in pret's tree at `33ad42e`, and none is data taken from the
ROM. Checked against pret's files at that commit and against the files' own history:

- **The sound engine** (`m4a.c`, `m4a_tables.c`, `m4a_internal.h`, `music_player.c`,
  `sound_mixer.c`, `music_player.h`, `sound_mixer.h`, `cgb_audio.c`, `cgb_audio.h`, `cgb_tables.h`,
  `mp2k_common.h`): a C
  reimplementation of the GBA's MusicPlayer2000 (m4a) engine, with a software mixer for its sampled
  channels and an emulation of the Game Boy sound channels. It is the community's portable mixer,
  as published in [froggestspirit/M4plAy](https://github.com/froggestspirit/M4plAy) and carried by
  PC ports of other decompilations (pokeemerald's ports, [SAT-R/sa2](https://github.com/SAT-R/sa2));
  it came here through the maintainer's Pokémon Emerald 3DS port. `m4a.c` and `m4a_tables.c`
  follow pret's own `src/m4a.c` and `src/m4a_tables.c` (the engine's command table, scale,
  frequency, clock and noise tables are the same values); `cgb_tables.h` holds square-wave shapes
  and frequency tables computed for the mixer. The music and sound effects it plays are the game's,
  read from the player's ROM. **Those repositories state no licence**: the code is credited here
  and not relicensed, as with pret's.
- **BIOS and DMA** (`bios.c`, `dma.c`, `dma.h`): the BIOS calls and DMA transfers the game uses,
  written in C from the same Emerald 3DS port. `bios.c`'s sine table is the fixed-point sine
  function (checked: within 1 of `16384·sin`), not a copy of the BIOS.
- **The scanline renderer and layout** (`gba_render.c`, `framedraw.h`, `gba_layout.c`,
  `gba_layout.h`, `platform.h`): this project.

## The port's own art

Each piece's origin, from the git history, the notes and prompts beside the files, the scripts
that write them and the files themselves (opened and looked at; PNG metadata read, `ruby.blend`'s
packed images listed with Blender). Every piece below is in the public repository.

| Art | Where | Origin and evidence |
|---|---|---|
| Game logo (layers and whole) | `switch_port/art/menu/logo/` (`assets/logo/` is a byte-identical copy) | **Drawn by hand by the maintainer**, who claims no copyright on it (2026-12-19). A new drawing of the game's own title logo, at high resolution: the Poké Ball behind, "Poké", "PINBALL" with flippers for "LL", "RUBY&SAPPHIRE" and the swoosh; it leaves out the Pokémon and adds NEW. Its PNGs carry no author, software or generator metadata. The marks it depicts are Nintendo's (`NOTICE.md`) |
| The menu's logo pictures | `switch_port/art/menu/png/logo_*.png` | Cut from the logo's layers by `switch_port/scripts/menu_art.py` (outline, shadow, ball and trail computed from them) |
| Poké Ball (cursors, Android icon) | `switch_port/art/menu/png/pokeball.png`, `android_port/scripts/make_icon.py` | Drawn by `menu_art.py`'s `pokeball()` (circles and a band); the icon puts it on a navy disc |
| Zallax logo (intro) | `switch_port/art/intro/zallax_*.svg` | The author's own logo (ZallaxDev), redrawn as exact geometry by `switch_port/scripts/zallax_logo.py` |
| Title and copyright drawings | `switch_port/art/intro/title_*.svg`, `copyright.svg` | Written by `intro_art.py` with `stroke_font.py` (our own monoline lettering) and `copyright_font.py`. The title frames take the original letters' positions and sizes from `data/rom_2.s`. `copyright.svg` is the copyright notice's text set in a redrawing of the original screen's small rounded sans (geometry written in `copyright_font.py`, no pixels copied) |
| Scene 1's yellow band | `switch_port/art/intro/s1_bg1.svg` | One quadrilateral at the original's slopes and colours (`scene1_art.py`) |
| The intro's other scenes | `intro.pack` (build output) | The original's pictures, smoothed: never in the repository; made on the device from the ROM |
| Ruby's small lights | `switch_port/assets/ruby_lights.svg` | Drawn by `ruby_lights_art.py`: rounded polygons, circles and one small stroke font, each where the original's light is and with its colours; nothing traced from pixels |
| Playfield floor details | `switch_port/assets/terrain.png` | An image generator (named in `AI_DISCLOSURE.md`, and in the C2PA record inside the file), from the text-only prompt beside it (`terrain.prompt.txt`), no image as input. The C2PA data is kept |
| Bonus boards' textures | `3ds_port/tools/board/blender/{groudon_lava,groudon_shore,kecleon_ground,kecleon_leaves,kyogre_shore,rayquaza_tower,spheal_ice}.png` | The same image generator, each made with the game's own background layers as input image, to remaster them in place (the `.md` beside each, with its prompt). Groudon's, Kyogre's, Rayquaza's, Spheal's and Kecleon's ground are the original layouts redrawn; `kecleon_leaves.png` is generic foliage that took only its colours and leaf shape from the game's canopy. Faithful redraws of the game's art are published by the maintainer's decision (2026-12-19). `scene.py` paints them into the "ours" sheet, so builds without the game's data carry them too |
| Ruby's table model | `3ds_port/tools/board/blender/ruby.blend` | Built by hand in Blender (2026-12-12): 41 objects (meshes, a camera, a light), 5 materials, no texts, fonts, linked files or images. It once carried four packed images made from the ROM (Ruby's playfield, live layer and ramps): they were removed (2026-12-19), and `SAVE_BLEND` now saves the scene without images. The build takes its meshes (`handmade_objects()`) and paints them with images `scene.py` makes at build time; the generated model is byte-identical with and without the old images |
| Floor and ramp textures, cabinet art, board pictures | made at build or on first run | From the ROM's tiles and the game's art: never in the repository or its packages; made on the player's device |
| Switch icon | libnx's `default_icon.jpg` | A placeholder |

## How this is kept true

- `switch_port/scripts/models_credits.py` writes `MODELS.md` from the models' own files and
  `POKEMON_3D.md`, and fails if a species has no model, a model belongs to no species, or two files
  disagree; `--check` fails if `MODELS.md` is out of date; `--library DIR` checks every model byte
  for byte against a copy of the models' repository.
- `switch_port/scripts/models_release.py` refuses to publish a `models.pack` with any model that is
  not a file of the fork.
- `switch_port/scripts/audit_rom.sh` checks that a build without the game's data carries none of
  the ROM.
