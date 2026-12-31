# Notices

*New Poké Pinball Ruby and Sapphire* combines the port's own work with the pret decompilation,
3D models made by other people, and third-party libraries and fonts. Each part keeps its own
terms. [`LICENSE-PORT.md`](LICENSE-PORT.md) (CC BY-NC-SA 4.0) covers only the port's own work; where each file
comes from is in [`PROVENANCE.md`](PROVENANCE.md).

This is a fan project. Pokémon and its characters are trademarks of Nintendo, Creatures Inc. and
GAME FREAK inc. The project has no relation to them and is not for sale.

## Game content

*Pokémon Pinball: Ruby & Sapphire*'s code, graphics, sound, text and data are © Nintendo,
Creatures Inc. and GAME FREAK inc. None of it is in this repository or in its releases. On its
first run the game asks for the player's own dump of the American cartridge (`POKEPIN R/S`, `BPPE`,
SHA-1 `9fec81ce2c5df589e0371a0bf2f92a5fe8db730b`), copies what it needs from it into a
`game.pack` in its data folder, and does not keep the ROM.

*Pokémon Pinball* (Game Boy Color, 1999), whose Red and Blue tables a player may add, is © Nintendo,
Creatures Inc., GAME FREAK inc. and Jupiter Corp. None of it is here nor in the releases either. The game asks
for the player's own dump of the American cartridge (`VPHE`, SHA-1
`9402014d14969432142abfde728c6f1a10ee4dac`) and copies it into its data folder, where classic mode plays it.

The README's pictures (`docs/images/`) show the port being played, and so the game's art and
characters, which stay their owners'; the three of classic mode, the originals' own graphics. `LICENSE-PORT.md` does not cover what they show of them.

## The decompilation

- **pret/pokepinballrs** — <https://github.com/pret/pokepinballrs>, at commit `33ad42e`
  (2026-10-10). The game logic the port runs is compiled from it. **The repository states no
  licence.** It is credited and linked here; this project does not relicense it, and
  `LICENSE-PORT.md` does not cover it. Our changes to its files are behind `#ifdef PORTABLE`;
  the repository carries them as patches over a pinned checkout (`patches/pokepinballrs/`,
  `upstream.lock`).
- **The portable layer** those patches add (`src/platform/`): the sound engine is the community's
  C reimplementation of the GBA's MusicPlayer2000 engine and its mixer, as published in
  [froggestspirit/M4plAy](https://github.com/froggestspirit/M4plAy) and carried by other
  decompilations' PC ports such as [SAT-R/sa2](https://github.com/SAT-R/sa2). Those repositories
  state no licence; the code is credited here and not relicensed. Details in `PROVENANCE.md`.
- The build tools that come with that checkout (`gbagfx`, `gbafix`, `preproc`, `scaninc`,
  `ramscrgen`, `wav2agb`, under `tools/`) keep the licence files they carry there.

## 3D Pokémon models

- **Pokemon-3D-api/assets** — <https://github.com/Pokemon-3D-api/assets>, by Sudhanshu Ambastha
  and contributors: the `models/opt/regular/` files, one per species, are the source of every 3D
  Pokémon. The project's MIT licence applies only to its code; its documents say the models are
  fan-made and non-commercial and belong to The Pokémon Company, Nintendo and GAME FREAK.
- 139 of the 308 files name their Sketchfab author and licence: 134 CC BY 4.0, 3 CC BY-NC 4.0
  (Magnemite, Onix, Zubat), 1 CC BY-SA 4.0 (Lapras), 1 Sketchfab Standard (Grovyle). The other 169
  name nobody: they belong to their respective authors and, ultimately, to The Pokémon Company,
  Nintendo and GAME FREAK. Every species,
  its author, link and licence, as its file says: [`MODELS.md`](MODELS.md), written by
  `switch_port/scripts/models_credits.py`.
- The game changes the models (posed, cut, partly repainted, simplified, converted). They are not
  in this repository or its packages: the game downloads them, converted, as one `models.pack`
  (and `models-gb.pack`, for who adds the Game Boy tables) from a branch of the fork [ZallaxDev/assets](https://github.com/ZallaxDev/assets) (`pinball-assets`),
  pinned to one commit by address, size and SHA-256 in `switch_port/models.lock`. Because of the CC BY-NC models, the
  models are **not for commercial use**.
- Grovyle's file names the **Sketchfab Standard** licence, which is not a Creative Commons or other
  free licence. It is kept by the maintainer's decision; whether its terms allow the model to be
  handed out inside `models.pack` has not been checked.

## The Littleroot background

- **Emerald 3DS** — <https://github.com/ZallaxDev/emerald-3ds>, at commit `5e3ea0c`, by Zallax and
  Emerald 3DS contributors, under CC BY-NC-SA 4.0. The Littleroot background
  (`switch_port/assets/littleroot/`) is its voxel scenery of Littleroot Town, Route 101 and Oldale
  Town: the geometry is the maintainer's, the trees are Emerald 3DS's own drawings. Details in
  `PROVENANCE.md`.

## Fonts

The game draws its text from distance-field atlases rendered from these fonts by
`switch_port/scripts/fe_font.py` and `gen_font.py`, run by hand when the letters change and kept
in git (`switch_port/src/fe_font.h`, `switch_port/src/fe_font_zh.h` and `switch_port/src/nx_font.h`).
The font files themselves are not shipped.

- **Noto Sans** (Black, Bold) — Copyright 2022 The Noto Project Authors
  (<https://github.com/notofonts/latin-greek-cyrillic>). SIL Open Font License 1.1.
- **Noto Sans CJK JP** (Black, Bold), for Japanese — Copyright 2014-2021 Adobe, with Reserved
  Font Name 'Source' (<https://github.com/notofonts/noto-cjk>). SIL Open Font License 1.1.
- **Noto Sans CJK SC** (Black, Bold), for Simplified Chinese — Copyright 2014-2021 Adobe, with
  Reserved Font Name 'Source' (<https://github.com/notofonts/noto-cjk>). SIL Open Font License 1.1.
  The [full licence](licenses/OFL-1.1.txt) includes all three Noto notices.
- **DejaVu Sans Bold** (the port's in-game menus) — Bitstream Vera Fonts Copyright (c) 2003
  Bitstream, Inc.; DejaVu changes in the public domain; glyphs from Arev © Tavmjong Bah. Bitstream
  Vera Fonts licence: [`licenses/DejaVu-Bitstream-Vera.txt`](licenses/DejaVu-Bitstream-Vera.txt).

## Libraries linked into the game

| Library | Platforms | Licence | How |
|---|---|---|---|
| [SDL2](https://libsdl.org) | Linux, Windows, macOS, Android, Switch | zlib | window, input, audio. Linux: the system's, shared. Windows: `SDL2.dll` 2.32.10 beside the game, with its licence. macOS: built from source (2.32.10), static. Android: `libSDL2.so` built from source (2.32.10) and its Java activity code. Switch: devkitPro's `switch-sdl2` 2.28.5, static |
| HIDAPI, inside SDL2 | Android (in `libSDL2.so`), macOS (static) | at the user's choice GPL 3, BSD-style or the original HIDAPI licence (SDL's `src/hidapi/LICENSE.txt`); used here under the BSD-style one | game controllers |
| [zlib](https://zlib.net) | all | zlib | the packs' compression. Static on Windows (MinGW-w64's 1.2.13) and Switch (1.3.1); the system's on Linux, macOS and Android |
| [libcurl](https://curl.se) | Linux, macOS, Switch (builds without the game's data) | curl licence (MIT-style) | the models' download. Linux and macOS: the system's, shared. Switch: devkitPro's `switch-curl` 7.69.1, static, over libnx's SSL service. Windows uses the system's WinHTTP, Android Java's `HttpURLConnection` |
| [libvorbis](https://xiph.org/vorbis/) and [libogg](https://xiph.org/ogg/) | Switch | BSD-style (Xiph.Org) | the remastered songs' decoding. Switch: devkitPro's `switch-libvorbis` 1.3.7 and `switch-libogg` 1.3.4, static. (A build for the developer's own PC uses the system's, shared) |
| [stb_vorbis](https://github.com/nothings/stb) 1.25 | Windows, Linux (AppImage), macOS, Android | public domain (Unlicense) or MIT, at the user's choice | the remastered songs' decoding; its source is in `switch_port/third_party/stb_vorbis`, compiled in |
| [mGBA](https://mgba.io) 0.10.5, by Jeffrey Pfau and contributors | all | MPL 2.0 | the Game Boy core that plays the player's own Pokémon Pinball (Game Boy Color) cartridge, for its two tables. Only that core, unmodified; its source is in `switch_port/third_party/mgba`, compiled in |
| [blip_buf](http://www.slack.net/~ant/) 1.1.0, by Shay Green, inside mGBA | all | LGPL 2.1 or later | that core's sound; its source is in `switch_port/third_party/mgba/src/third-party/blip_buf`, compiled in: change it and build the game again to use another |
| [inih](https://github.com/benhoyt/inih), by Ben Hoyt, inside mGBA | all | New BSD | that core's settings; its source is beside blip_buf's |
| [libnx](https://github.com/switchbrew/libnx) 4.12.0 | Switch | ISC | the Switch system interface |
| [deko3d](https://github.com/devkitPro/deko3d) 0.5.0 | Switch | zlib | the Switch renderer |
| [Mesa](https://mesa.freedesktop.org) 20.1 (EGL, glapi) and libdrm_nouveau | Switch | MIT | pulled in by `switch-sdl2`'s video driver |
| newlib, libstdc++, libgcc | Switch | newlib's BSD-style notices; GPL with the GCC Runtime Library Exception | devkitA64's C/C++ runtime, static (libstdc++ for Mesa) |
| MinGW-w64 runtime (CRT, `mingw32`, `mingwex`), winpthreads, libgcc | Windows | MinGW-w64's notices (ZPL 2.1, public domain, MIT); GPL with the GCC Runtime Library Exception | static (`-static-libgcc`; winpthreads for `clock_gettime`) |
| LLVM libc++ (`libc++_shared.so`) | Android | Apache 2.0 with LLVM exceptions | from the NDK, in the APK beside `libSDL2.so`, which needs it |
| Android NDK `libGLESv3`, `libEGL`, `liblog`, `libandroid` | Android | system libraries | not shipped |

## Tools used to build

Not shipped and not linked; their output is not covered by their licences unless noted.

- **devkitPro**: devkitA64 (GCC, GPL with the runtime exception), `elf2nro`/`nacptool`
  (switch-tools, ISC) and **uam** 1.1.0 (ISC), the deko3d shader compiler.
- **MinGW-w64** cross compiler (GCC), Docker image `switch_port/docker/Dockerfile`.
- **Android SDK and NDK** (r27.2.12479018), **Gradle** 8.11.1, Android Gradle Plugin 8.7.3, a JDK 17.
- **Blender**, run headless to build the tables' 3D models from the port's own generators
  (`3ds_port/tools/board/`).
- **Python 3** with **Pillow** and **NumPy**; **libpng** (`pack_terrain`), **Draco** (Apache 2.0,
  `read_model`, to read the models), **libmgba** (MPL 2.0; `intro_pack`, only in builds that carry
  the game's data).
- **agbcc** and the GNU Arm toolchain (devkitARM), for the GBA build that checks the decompilation
  still matches.

## Sounds

The seven menu sounds of the new frontend (`switch_port/art/sfx/`) are synthesized, with no
recorded material, with **Lumina SFX** v1.5.0 (commit `81939e5`), under the Lumina Open Game Audio
License 1.0 as its `README.md` there says; that licence does not allow the sounds to be handed
out on their own as an asset pack, only as part of the game. `switch_port/art/sfx/recipes/ui-family.ts`
adapts small pieces of Lumina's code and keeps their MIT notice (Copyright (c) 2026 LuminaBench
contributors); no Lumina code ships in the game. Every other sound and the music are the game's
own, taken from the player's ROM.

## In the game

The game's credits (Options, Game tab, Credits) are made from this file, `MODELS.md`,
`LICENSE-PORT.md` and `upstream.lock` when it is built (`switch_port/scripts/credits.py`), so they
list every model's author and licence whether or not the models have been downloaded. At their end
they show whole the licence texts in `licenses/`: the port's legal code, the fonts' licences, and
those of SDL2, zlib, libcurl, libnx, deko3d, Mesa, libdrm, HIDAPI, the MinGW-w64 runtime,
LLVM libc++, mGBA, blip_buf and inih.
