# New Poke Pinball Ruby and Sapphire

A port of *Pokémon Pinball: Ruby & Sapphire* to PC (Linux, Windows), Android and Nintendo Switch,
built on the [pret/pokepinballrs](https://github.com/pret/pokepinballrs) decompilation, with
3D tables and Pokémon. It carries none of the game: on its first run it asks for your own ROM.

> This file is a placeholder: the full README and the installing and building guides are still to
> be written.

## Layout

One project, three platforms:

| Path | What |
|---|---|
| `switch_port/` | the port: game bridge, renderers, frontend, shaders, scripts and assets; PC (Linux, Windows) and Switch build from here |
| `android_port/` | the Android project, on the same code |
| `3ds_port/tools/board/` | the tables' generators and Blender scripts (the path is the 3DS port's, where they started) |
| `patches/pokepinballrs/`, `upstream.lock` | the decompilation: which commit of pret's, and our changes to it |
| `NOTICE.md`, `PROVENANCE.md`, `MODELS.md`, `LICENSE-PORT.md`, `AI_DISCLOSURE.md`, `licenses/` | licences, origins and credits |

The decompilation is not in this repository. The bootstrap fetches the pinned commit, applies the
patches and copies this repository's folders into it, in `build/upstream`; everything is built
there.

## Building (Linux)

Needs Python 3.11, git, a C compiler, SDL2 (development files), Blender, Docker (for the
decompilation's GBA build) and pret's [agbcc](https://github.com/pret/agbcc) installed into the
tree.

```bash
switch_port/scripts/upstream_bootstrap.py
cd build/upstream
make -j"$(nproc)" compare          # the GBA build: the port takes its converted art from it
make -C switch_port PLATFORM=host ROM_DATA=import -j"$(nproc)"
switch_port/build/host-import/pinballnx rom=/path/to/your/rom.gba
```

Run the bootstrap again after changing anything in this repository's folders: it copies them
into `build/upstream` again and keeps what was built there.

## Testing

```bash
MODELS_PACK=/path/to/models.pack switch_port/scripts/check.sh
```

The checks every change has to pass: it bootstraps `build/upstream`, checks that the GBA build
still matches the original ROM byte for byte, builds the Linux game that reads the ROM, imports
the ROM the GBA build made, and plays the recorded games on both tables (landscape and portrait)
and the six bonus boards, comparing the game's own picture with the recorded one
(`switch_port/scripts/check_frames.sha256`). `MODELS_PACK` is the 3D Pokémon (the release's
`models.pack` that `switch_port/models.lock` pins); without it the recorded games are not run and the script ends with status 2.
