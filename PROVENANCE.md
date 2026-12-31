# Provenance

Where every part of *New Poké Pinball Ruby and Sapphire* comes from, and what ships where.
Licences and notices are in [`NOTICE.md`](NOTICE.md); the 3D models, one row per species, in
[`MODELS.md`](MODELS.md).

## Components

| Component | Origin | Licence / status | In the repository | In a release |
|---|---|---|---|---|
| Platform code, renderers, frontend, shaders (`switch_port/src`, `include`, `bridge`, `shaders`) | this project | `LICENSE-PORT.md` | yes | compiled into the game |
| Android project (`android_port/`) | this project | `LICENSE-PORT.md` | yes | compiled into the APK |
| iPhone layer (`ios_port/`) | this project | `LICENSE-PORT.md` | yes | compiled into the app |
| macOS layer (`macos_port/`) | this project | `LICENSE-PORT.md` | yes | compiled into the app |
| Build and asset scripts (`switch_port/scripts`, `switch_port/tools`, `android_port/scripts`, `ios_port/scripts`, `macos_port/scripts`) | this project | `LICENSE-PORT.md` | yes | run at build time |
| Table generators and Blender scripts (`3ds_port/tools/board/`) | this project (inherited from its 3DS port) | `LICENSE-PORT.md` | yes | the tables' geometry, compiled in |
| pret/pokepinballrs decompilation (`src/`, `include/`, `data/`, `asm/`, `tools/`) | pret, commit `33ad42e` | **no licence stated**; not relicensed | fetched and pinned; our changes as patches | compiled game logic |
| Portable layer added to the decompilation (`src/platform/`, `include/platform/`, in `patches/pokepinballrs/0003-platform-layer.patch`) | see "The portable layer" below | see below | as a patch | compiled game logic |
| The game's graphics, sound, text and data | the player's ROM | © Nintendo / Creatures / GAME FREAK | **never** (the README's pictures of the game being played show it, below) | **never**: made on the player's device as `game.pack` |
| 3D Pokémon models | [Pokemon-3D-api/assets](https://github.com/Pokemon-3D-api/assets) | per file, see `MODELS.md`; 169 files name no author or licence: they belong to their respective authors and, ultimately, to The Pokémon Company, Nintendo and GAME FREAK | no | **not in the packages**: downloaded on first run as `models.pack` from a branch of [ZallaxDev/assets](https://github.com/ZallaxDev/assets) (`switch_port/models.lock`) |
| Pose and view settings of each model (`switch_port/assets/**/*.json`) | this project | `LICENSE-PORT.md` | yes | baked into `models.pack` and `models-gb.pack` |
| Text atlases (`switch_port/src/fe_font.h`, `fe_font_zh.h`, `nx_font.h`) | rendered from Noto Sans, Noto Sans CJK JP, Noto Sans CJK SC and DejaVu Sans Bold | SIL OFL 1.1 / Bitstream Vera licence (`licenses/`) | yes | compiled in |
| Menu sounds (`switch_port/art/sfx/*.wav`) | synthesized with Lumina SFX v1.5.0 | Lumina Open Game Audio License 1.0 (not to be handed out alone as an asset pack) | yes, as part of the game's sources | `sfx.pack` |
| Menu sound recipe (`switch_port/art/sfx/recipes/ui-family.ts`) | this project, adapting pieces of Lumina's code | MIT for those pieces (LuminaBench contributors) | yes | no |
| Interface texts and translations (`switch_port/texts/`) | this project | `LICENSE-PORT.md` | yes | compiled in |
| Pokédex descriptions | English: the game's, from the ROM; other languages: translated for this project with AI tools (see `AI_DISCLOSURE.md`) | the English text is the game's | English never; translations yes | English made on the device |
| SDL2, zlib, libcurl, libvorbis and libogg, libnx, deko3d, Mesa, runtimes | their projects | see `NOTICE.md` | no | linked; `SDL2.dll` beside the Windows game |
| stb_vorbis (`switch_port/third_party/stb_vorbis/stb_vorbis.c`) | Sean Barrett and contributors, https://github.com/nothings/stb, v1.25, commit `21866938dc8288aec83f31bb02e655a0d3847cd7`, SHA-256 `97a8febc738e6a29fafc8d8bc557c7f17ad3db7ba6544485f59395cc6008b764`, kept as downloaded | public domain (Unlicense) or MIT (`licenses/stb_vorbis-MIT-Unlicense.txt`) | yes | compiled into the Windows, AppImage, macOS and Android builds (the remastered songs' decoder) |
| mGBA's Game Boy core (`switch_port/third_party/mgba/`) | Jeffrey Pfau and contributors, https://github.com/mgba-emu/mgba, tag 0.10.5, commit `26b7884bc25a5933960f3cdcd98bac1ae14d42e2`; only the files that core needs, each as downloaded, and `version.c`, which its own build writes. Inside it blip_buf 1.1.0 (Shay Green) and inih (Ben Hoyt) | MPL 2.0 (`licenses/mGBA-MPL-2.0.txt`); blip_buf LGPL 2.1 or later (`licenses/blip_buf-LGPL-2.1.txt`); inih New BSD (`licenses/inih-BSD.txt`) | yes | compiled into every build (`switch_port/gameboy.mk`), for the Game Boy tables |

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
| Game logo (layers and whole) | `switch_port/art/menu/logo/*.png` (`assets/logo/*.png` is a byte-identical copy) | **Drawn by hand by the maintainer**, who claims no copyright on it (2026-12-19). A new drawing of the game's own title logo, at high resolution: the Poké Ball behind, "Poké", "PINBALL" with flippers for "LL", "RUBY&SAPPHIRE" and the swoosh; it leaves out the Pokémon and adds NEW. Its PNGs carry no author, software or generator metadata. The marks it depicts are Nintendo's (`NOTICE.md`) |
| The menu's logo pictures | `switch_port/art/menu/png/logo_*.png` | Cut from the logo's layers by `switch_port/scripts/menu_art.py` (outline, shadow, ball and trail computed from them) |
| Poké Ball (cursors) | `switch_port/art/menu/png/pokeball.png` | Drawn by `menu_art.py`'s `pokeball()` (circles and a band) |
| The game's icon: Switch, Windows, Linux, Android | `switch_port/icon/icon.jpg` (Switch, 256×256), `switch_port/icon/icon.ico` (Windows, 16 to 256), `switch_port/linux/new-pokepinball.png` (Linux, 256×256); Android's made at build into `android_port/build/res` (adaptive, and square PNGs) | Made by `switch_port/scripts/make_icons.py`, on the main menu's background, its white and yellow sun rays, drawn by the script as the menu's code draws them. Switch: the maintainer's whole logo as the menu shows it (the pictures `menu_art.py` makes from the layers above). Windows, Linux, Android: layer 0 alone, the ball with its black trail. Nothing else drawn |
| Zallax logo (intro) | `switch_port/art/intro/zallax_*.svg` | The author's own logo (ZallaxDev), redrawn as exact geometry by `switch_port/scripts/zallax_logo.py` |
| Title and copyright drawings | `switch_port/art/intro/title_*.svg`, `copyright.svg` | Written by `intro_art.py` with `stroke_font.py` (our own monoline lettering) and `copyright_font.py`. The title frames take the original letters' positions and sizes from `data/rom_2.s`. `copyright.svg` is the copyright notice's text set in a redrawing of the original screen's small rounded sans (geometry written in `copyright_font.py`, no pixels copied) |
| Scene 1's yellow band | `switch_port/art/intro/s1_bg1.svg` | One quadrilateral at the original's slopes and colours (`scene1_art.py`) |
| The Game Boy tables' patterns and grounds (the Blue table and the five bonus boards) | `switch_port/art/gb_blue/{deck,guide,water}.png`, `switch_port/art/gb_bonus/{diglett_deck,diglett_floor,diglett_wall,gengar_brick,gengar_ground,meowth_deck,meowth_floor,mewtwo_floor,mewtwo_plates,seel_deck,seel_floor}.png` | An image generator (named in `AI_DISCLOSURE.md`), 2026-12-25, from a description of each motif and a capture of the old board to look at; drawn again, not enlarged. `guide.png` by a script of ours. The README beside them has one row each |
| The intro's other scenes | `intro.pack` (build output) | The original's pictures, smoothed: never in the repository; made on the device from the ROM |
| Ruby's small lights | `switch_port/assets/ruby_lights.svg` | Drawn by `ruby_lights_art.py`: rounded polygons, circles and one small stroke font, each where the original's light is and with its colours; nothing traced from pixels |
| Playfield floor details | `switch_port/assets/terrain.png` | An image generator (named in `AI_DISCLOSURE.md`, and in the C2PA record inside the file), from the text-only prompt beside it (`terrain.prompt.txt`), no image as input. The C2PA data is kept |
| Bonus boards' textures | `3ds_port/tools/board/blender/{groudon_lava,groudon_shore,kecleon_ground,kecleon_leaves,kyogre_shore,rayquaza_tower,spheal_ice}.png` | The same image generator, each made with the game's own background layers as input image, to remaster them in place (the `.md` beside each, with its prompt). Groudon's, Kyogre's, Rayquaza's, Spheal's and Kecleon's ground are the original layouts redrawn; `kecleon_leaves.png` is generic foliage that took only its colours and leaf shape from the game's canopy. Faithful redraws of the game's art are published by the maintainer's decision (2026-12-19). `scene.py` paints them into the "ours" sheet, so builds without the game's data carry them too |
| Ruby's table model | `3ds_port/tools/board/blender/ruby.blend` | Built by hand in Blender (2026-12-12): 41 objects (meshes, a camera, a light), 5 materials, no texts, fonts, linked files or images. It once carried four packed images made from the ROM (Ruby's playfield, live layer and ramps): they were removed (2026-12-19), and `SAVE_BLEND` now saves the scene without images. The build takes its meshes (`handmade_objects()`) and paints them with images `scene.py` makes at build time; the generated model is byte-identical with and without the old images |
| Littleroot background | `switch_port/assets/littleroot/mesh.bin.gz`, `switch_port/assets/littleroot/{atlas,sun}.png` | Extracted by `switch_port/scripts/littleroot.py` from [Emerald 3DS](https://github.com/ZallaxDev/emerald-3ds) at commit `5e3ea0c` (Zallax and Emerald 3DS contributors, CC BY-NC-SA 4.0). The geometry of Littleroot Town, Route 101 and Oldale Town is the maintainer's, built in that project; the trees are Emerald 3DS's own drawings. The layout, the forest around it and the sunlight are baked here. The folder's `README.md` maps the atlas |
| The cabinets' shadows there | `switch_port/assets/littleroot/cabinets.png` | Made by `switch_port/scripts/littleroot_cabinets.py` from the faces of this port's own cabinets (`3ds_port/tools/board/blender/machine.py`): their height seen from the sun. No picture is read |
| Remastered soundtrack | `switch_port/assets/music/*` (so far `mus_field_ruby.flac`, the Ruby table; `mus_catch_em_mode.flac`, its Catch 'Em mode; `mus_field_sapphire.flac`, the Sapphire table; `mus_catch_em_mode2.flac`, its Catch 'Em mode; `mus_title.flac`, the title screen; `mus_table_select.flac`, the choice of table; `mus_high_score.flac`, the high scores; `mus_shop.flac`, the shop; `mus_evo_mode.flac`, the Evolution mode; `mus_egg_mode.flac`, the Egg mode; `mus_travel_mode.flac`, the Travel mode; `mus_hurry_up.flac`, a mode's time running out; `mus_bonus_field_kecleon.flac`, Kecleon's bonus stage; `mus_bonus_field_duskull.flac`, Duskull's bonus stage; `mus_bonus_field_dusclops.flac`, Dusclops's bonus stage; `mus_bonus_field_spheal.flac`, Spheal's bonus stage; `mus_bonus_field_groudon.flac`, Groudon's bonus stage; `mus_bonus_field_kyogre.flac`, Kyogre's bonus stage; `mus_bonus_field_rayquaza.flac`, Rayquaza's bonus stage; `mus_jirachi.flac`, Jirachi's bonus; `mus_bonus_chance_legendary.flac`, a legendary bonus stage ready; `mus_bonus_chance.flac`, a bonus stage ready; and the Game Boy tables': `mus_gb_field_blue.flac`, the Blue table; `mus_gb_field_red.flac`, the Red table; `mus_gb_catch_red.flac`, the Red table's Catch 'Em mode and Evolution; `mus_gb_catch_blue.flac`, the Blue table's Catch 'Em mode and Evolution; `mus_gb_dugtrio.flac`, Dugtrio, in Diglett's bonus board; `mus_gb_diglett.flac`, the Diglett, in their bonus board; `mus_gb_gastly.flac`, the Gastly, in the ghosts' bonus board; `mus_gb_gengar.flac`, Gengar, in the ghosts' bonus board; `mus_gb_haunter.flac`, the Haunter, there too; `mus_gb_mewtwo.flac`, Mewtwo's bonus board; `mus_gb_meowth.flac`, Meowth's bonus board; `mus_gb_seel.flac`, Seel's bonus board; `mus_gb_map_move.flac`, the map move of the Red and Blue tables; `mus_gb_table_select.flac`, the choice of table's, Red and Blue), packed into `music.pack` (build output) | **Made by the maintainer with Suno**, an AI music generator. For the first six the tag in the files it gave says so; the next four (the high scores, the shop, the Evolution and Egg modes) came as MP3s with no such tag, and it is the maintainer's own statement (2026-12-22) that they made them, the same way as the others. The Travel mode's, the hurry-up, the bonus stages', Jirachi's and the bonus stages' announcements came from the maintainer the same day, as MP3s like those four. The Game Boy tables' (from 2026-12-25) are the maintainer's too; the tag in each file says Suno. They are new arrangements of the game's songs (whose compositions are the game's, as NOTICE.md says of the game's content), made for this port, and credited one by one in `switch_port/assets/music/CREDITS.md` (`switch_port/MUSIC.md`). Their `.loop` files are written by `switch_port/scripts/music_loop.py`, or by hand, from the recordings alone. The original music is never in the repository: the game plays it from the player's ROM |
| Ruby's shop | `switch_port/assets/shop/shop.png`, `switch_port/assets/shop/shop_guide.png` | **Painted by hand by the maintainer** (2026-12-22) over a sheet that `switch_port/scripts/shop_art.py` lays out with the model's own colours: the sign's two faces (their lettering redrawn, after the original's) and the door are the painting. The sign's plain ground and rings keep the original's colours; where a pixel is the same as the original's picture, the build leaves it out and the game takes it from the ROM on the player's device. The guide is drawn by the same script from the model's parts and edges |
| The README's pictures | `docs/images/{ruby,sapphire,red,blue,kyogre,groudon,gengar,meowth,pokedex,field-select,field-select-gb,collection,ruby-portrait,sapphire-portrait,blue-portrait}.jpg`, `docs/images/{classic-ruby,classic-sapphire-portrait,classic-red}.png` | Pictures of this port running, taken by the maintainer (2026-12-24; those of Red and Blue, their boards, their page and their Pokédex, 2026-12-26) from its 3D picture, its menus and its classic mode; the `.jpg` ones, made smaller. They show the game being played, so the game's art, made from the player's ROMs, and its characters are seen in them: those are Nintendo's, Creatures' and GAME FREAK's, and the 3D models their authors' (`MODELS.md`). The three of classic mode show the originals' own graphics, as that mode draws them; Ruby's and Sapphire's are there by the maintainer's decision (2026-12-24). Nothing uses these pictures but the README, and they are in no release |
| Floor and ramp textures, cabinet art, board pictures | made at build or on first run | From the ROM's tiles and the game's art: never in the repository or its packages; made on the player's device |

## How this is kept true

- `switch_port/scripts/models_credits.py` writes `MODELS.md` from the models' own files and
  `POKEMON_3D.md`, and fails if a species has no model, a model belongs to no species, or two files
  disagree; `--check` fails if `MODELS.md` is out of date; `--library DIR` checks every model byte
  for byte against a copy of the models' repository.
- `switch_port/scripts/models_release.py` refuses to prepare a `models.pack` or `models-gb.pack` with any model that is
  not a file of the fork, and checks the published files against `switch_port/models.lock`.
- `switch_port/scripts/audit_rom.sh` checks that a build without the game's data carries none of
  the ROM.
