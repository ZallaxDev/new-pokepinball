# mGBA, its Game Boy core

The emulator core that plays the player's own Pokémon Pinball (Game Boy Color)
cartridge, for that game's tables (`src/nx_gameboy.c`, `tools/gb_board/`).

- Source: https://github.com/mgba-emu/mgba, tag `0.10.5`
- Commit: `26b7884bc25a5933960f3cdcd98bac1ae14d42e2`
- Author: Jeffrey Pfau ("endrift") and contributors
- Licence: Mozilla Public License 2.0; `LICENSE`
- Inside it: `src/third-party/blip_buf` (Shay Green, LGPL 2.1 or later;
  `license.txt`) and `src/third-party/inih` (Ben Hoyt, New BSD; `LICENSE.txt`)

Only the files the Game Boy core needs, each one as it was downloaded: change
nothing here, take newer files whole. `version.c` is the one file that is not
mGBA's: its own build writes it. `gameboy.mk` compiles them, with the options
that mGBA's build would find out.
