# New Poké Pinball Ruby and Sapphire

A remaster of *Pokémon Pinball: Ruby & Sapphire* for **PC (Linux, Windows)**, **Android** and
**Nintendo Switch**, built on the [pret/pokepinballrs](https://github.com/pret/pokepinballrs)
decompilation. The game runs its original logic and physics, frame for frame, with 3D tables and
3D Pokémon drawn over it, in landscape or portrait, at any resolution.

**Nothing of the original game is in this repository or in its releases.** You need your own
copy of the cartridge: on its first run the game asks for the ROM, takes what it needs from it,
and never asks again.

<!-- PLACEHOLDER: screenshots, once the look is settled. -->

[Download](#download) · [Features](#features) · [First run](#first-run) ·
[Building](docs/BUILDING.md) · [Installing](docs/INSTALL.md) · [Contributing](CONTRIBUTING.md) ·
[Licence](#licence-and-credits)

## Features

| | |
| :--- | :--- |
| **Remastered 3D tables** | Ruby and Sapphire's tables and the six bonus boards rebuilt in 3D, with remastered playfield art, lights and a camera that follows the ball. The original sprites and backgrounds stay one option away. |
| **3D Pokémon** | The tables' Pokémon, the ones you catch and the bonus boards' bosses as cel-shaded 3D models, timed to the original animations. |
| **Classic mode** | Chosen when a game starts: everything on the table is the original's, at whole-number scales, the table shown whole when the screen allows it. Saved games remember their mode; scores are shared. |
| **Touch and controllers** | Play with your fingers on a phone or the Switch's screen, or with any controller or keyboard; the four GBA button setups and your own. Android switches to a controller as soon as one is connected. |
| **Rumble** | The cartridge's Rumble Pak, on controllers that have it, on PC, Switch and Android. |
| **Portrait** | Play the table upright on a phone, a PC window or a Switch in handheld mode (turned with its motion sensor). |
| **Same game, new frontend** | New title screen, menus, options, Pokédex and scores, in English and Spanish, with more languages to come. |

## Download

Builds are published on the **[releases page](../../releases)**. There is no release yet: until
the first one, [build it yourself](docs/BUILDING.md).

| Platform | File | Needs |
| :--- | :--- | :--- |
| Windows | `new-pokepinball-windows.zip` | Windows 10 or later, 64-bit; OpenGL 4.3 |
| Linux | `new-pokepinball-linux-x86_64.AppImage` | x86-64, glibc 2.35 or later (Ubuntu 22.04, Debian 12, Fedora 36, SteamOS 3 or newer); OpenGL 4.3 |
| Android | `new-pokepinball-android.apk` | Android 8.0 or later; arm64 phones and x86-64 |
| Switch | `new-pokepinball-import.nro` | A Switch that runs homebrew |

How to install each one, and where your saves are kept: [docs/INSTALL.md](docs/INSTALL.md).

## First run

1. **Your ROM.** The game asks for a `.gba` file: an exact copy of the American cartridge
   (code `BPPE`, 8 MB, SHA-1 `9fec81ce2c5df589e0371a0bf2f92a5fe8db730b`). Other regions, patched
   ROMs and compressed files are refused, each with its reason. The game copies what it needs into
   its data folder and does not keep the ROM.
2. **The 3D models.** The game downloads its 3D Pokémon once (`models.pack`), from the release
   that `switch_port/models.lock` pins, and checks its SHA-256. Interrupted downloads resume.
   Without a connection, copy that `models.pack` into the game's data folder by hand (PC and
   Switch).

The models are made from [Pokemon-3D-api/assets](https://github.com/Pokemon-3D-api/assets),
fan-made by other authors; [MODELS.md](MODELS.md) lists each file with its author and licence
where the source names them. They are downloaded,
not carried here.

## Building

From a clean clone, on Linux: the bootstrap fetches the pinned decompilation and applies this
repository's patches, the GBA build is made in Docker, and the port builds on top of it.

```bash
switch_port/scripts/upstream_bootstrap.py
docker build -t pinballnx-build switch_port/docker
cd build/upstream
switch_port/docker/dk.sh 'git clone --depth 1 https://github.com/pret/agbcc /tmp/agbcc \
    && cd /tmp/agbcc && ./build.sh && ./install.sh /work'
switch_port/docker/dk.sh 'make -j$(nproc) compare'
make -C switch_port PLATFORM=host ROM_DATA=import -j"$(nproc)"
```

That is the short version: what to install first (Blender among it), and the Windows, AppImage, Switch and Android
builds, are in **[docs/BUILDING.md](docs/BUILDING.md)**. Every change has to pass
`switch_port/scripts/check.sh`.

## Repository layout

| Path | What |
| :--- | :--- |
| `switch_port/` | the port: game bridge, renderers, frontend, shaders, scripts and assets; PC (Linux, Windows) and Switch build from here |
| `android_port/` | the Android project, on the same code |
| `3ds_port/tools/board/` | the tables' generators and Blender scripts (the path is the 3DS port's, where they started) |
| `patches/pokepinballrs/`, `upstream.lock` | the decompilation: which commit of pret's, and our changes to it |
| `docs/` | installing and building |
| `NOTICE.md`, `PROVENANCE.md`, `MODELS.md`, `LICENSE-PORT.md`, `AI_DISCLOSURE.md`, `licenses/` | licences, origins and credits |

## Licence and credits

- The port's own work (code, shaders, scripts, tools, documentation and its own art) is under
  **CC BY-NC-SA 4.0**: [LICENSE-PORT.md](LICENSE-PORT.md). Share and adapt it with credit, not
  commercially, under the same licence.
- **It does not cover** the decompilation, which is pret's and states no licence, the 3D models,
  which are their authors' and depict Nintendo's characters, or the libraries and fonts, which keep
  their own licences. All of it is listed in [NOTICE.md](NOTICE.md); where every file comes from
  is in [PROVENANCE.md](PROVENANCE.md); the models' authors are in [MODELS.md](MODELS.md).
- AI tools were used to make this project, openly: [AI_DISCLOSURE.md](AI_DISCLOSURE.md).

This is a fan project, not for sale. Pokémon and its characters are trademarks of Nintendo,
Creatures Inc. and GAME FREAK inc.; the project has no relation to them.

## Help and contributing

Read [docs/INSTALL.md](docs/INSTALL.md) first; its last section covers the common problems.
Bugs and ideas go to the [issues](../../issues), with the templates' questions answered.
Never attach a ROM, a `game.pack` or anything made from the game. Pull requests are welcome:
[CONTRIBUTING.md](CONTRIBUTING.md).

<!-- PLACEHOLDER: community and support links (Discord, social, donations), if any. -->
