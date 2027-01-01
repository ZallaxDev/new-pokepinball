# Contributing

Thanks for your interest. Bug reports, fixes, translations, 3D Pokémon poses and ideas are all
welcome. A few rules keep this repository publishable, and keep the game the game.

## Before you start

- **Bugs and ideas**: open an [issue](../../issues/new/choose) with the template's questions
  answered. Search the existing ones first.
- **Larger changes** (a new feature, a rework of a screen, a new table element): open an issue
  first and say what you plan, so that work is not done twice or in a direction that cannot be
  merged.
- Building and testing: [docs/BUILDING.md](docs/BUILDING.md).

## Pull requests

1. Fork the repository and make a branch from `dev`, one per fix or feature. `dev` is the
   next version; `main` is the last release, and only moves when there is a new one.
2. Make your change in the clone (never in `build/upstream`, which is generated), run the
   bootstrap again and build.
3. Run `switch_port/scripts/check.sh` (with `MODELS_PACK`) and make sure it ends with
   *All checks passed*. Then run the game and look at what you changed: on both tables, in
   landscape and portrait, and with the option off if your change adds one.
4. Open the pull request against `dev` (GitHub proposes `main`: change it). Say what it changes, why, how you tested it (platforms,
   tables, orientations) and what you did not test. Link the issue it closes.

Keep a pull request to one subject: two fixes are two pull requests.

### Automatic pull request checks

The public repository runs a ROM-free regression workflow on pull requests to `dev` or
`main`, and pushes to either branch. Independent jobs run in parallel; **PR checks** reports
the combined result. Maintainers can make that check required in branch protection if desired.
Superseded runs are cancelled. No release credentials, game ROM, models download or generated
game data is required. The workflow uses current pinned official actions (checkout 7.0.1 and
setup-python 7.1.0, upload-artifact 7.0.2, and MSYS2 2.35.0 for Windows at introduction).

The same focused checks can be run locally from the public checkout:

```sh
python3 switch_port/tests/ci_native.py --cc gcc --sanitize
bash switch_port/scripts/check_save.sh --unit-only
python3 switch_port/scripts/texts.py check-public "$(sed -n 's/^GAME_VERSION := //p' switch_port/product.mk)"
python3 switch_port/tests/ci_settings.py
python3 macos_port/tests/test_macho.py
python3 -m pip install --require-hashes --only-binary=:all: -r ios_port/tests/requirements.txt
python3 ios_port/tests/test_elf2macho.py --assemble
python3 switch_port/tests/ci_tools.py
python3 switch_port/tests/ci_io.py
bash switch_port/tests/ci_analyze.sh
for profile in gl gl41 gles gles30; do
    python3 switch_port/tests/ci_shaders.py --profile "$profile"
    python3 switch_port/tests/ci_shaders.py --profile "$profile" --smoke
done
python3 switch_port/tests/ci_rom.py
python3 switch_port/tests/ci_fuzz.py zip --seconds 10
python3 switch_port/tests/ci_fuzz.py manifest --seconds 10
python3 switch_port/tests/ci_sources.py
python3 switch_port/scripts/check_names.py
python3 switch_port/scripts/release_audit.py --repo . --strict
```

The native tests require GCC or Clang and zlib development headers, including on Windows
(MSYS2 UCRT64). Save fault injection uses GNU linker wrapping on Linux. Profile tests
exercise the production serializer in a fresh process; the Apple conversion tests use Clang
for synthetic AArch64 objects and pyelftools for the iOS converter. Update/manifest tests
use libcurl, OpenSSL and a local fixture server with temporary certificates and test keys.
The updater tests use a synchronous SDL boundary and disposable synthetic packages:
they cover download, verification, staging, swap and rollback, not a GUI or actual app relaunch.
GCC's path-sensitive analyzer checks thirteen shared C modules, and actionlint validates
all workflow definitions. Mesa EGL with a software renderer compiles/links all generated
shader programs at desktop GL 4.3 and 4.1 and GLES 3.1 and 3.0, and verifies synthetic
rendered pixels. That is a shader/driver smoke test, not a physical GPU or full game test.
The ROM import and pack loader are exercised with invalid synthetic fixtures and aborting
asset-extraction stubs; a legitimate cartridge is never needed or extracted.
The two short Clang libFuzzer jobs run concurrently, under ASan/UBSan with bounded
input sizes/time. The manifest fuzz target uses the existing no-key test configuration
to exercise parsing; independent signed-update tests cover the real signature gate.
A synthetic crash reproducer is uploaded only on failure.
Localization checks the public UI, glyphs, release notes and both Pokédex tables, but exact
GBA species IDs require the decompilation's header and remain checked by the full build.

These checks exercise shared modules and tooling, **not a complete native game build or
playthrough**. The existing `check.sh`, recorded gameplay, platform builds and in-game
visual/hardware tests remain necessary. Manual Apple packaging workflows are unchanged.


## How your change reaches the game

The project is developed in a private repository, together with files that cannot be published.
This repository is exported from it and kept
in step automatically. For you this means:

- **A merged pull request stays merged.** Your commit is in this repository's history, under your
  name. The sync is a three-way merge: changes made only here are kept, never overwritten.
- **The maintainer then brings it back** into the development repository, under your name too, where
  it goes through the same checks. Until then it is listed as waiting.
- **It may come back reworded.** If the development tree has moved, the change is adapted there,
  and the next sync brings the adapted version here as part of an *Update from development*
  commit. Your credit stays: in the history, and in the changelog for anything players notice.
- **If the same lines changed on both sides**, the sync stops and the maintainer resolves it by
  hand. You may be asked to rebase your branch on the new `dev`.

So: keep pull requests small and focused; they are easier to merge here and to port back.

## The rules

### The game's logic and physics stay the original's

The port adapts how the game reaches the hardware, not what the game does. The recorded games of
`check.sh` compare the game's own picture, frame by frame, with the one recorded from the
original game's logic: a change that
moves them is a change to the game, and is not merged unless it is meant to be (and then the
maintainer records the frames again). Remaster the picture, the sound, the menus and the controls;
leave the rules alone.

### Never commit anything of the game

- ROMs, saves, `game.pack`, `models.pack`, or any file extracted or converted from the ROM
  (graphics, sound, text, tables, screenshots of the original used as art);
- builds (`.nro`, `.apk`, `.AppImage`, `.zip`, `.exe`), logs, and editor or AI-agent state.

New images, sounds and models must be your own work, or come from somewhere whose licence allows
it: say where in [PROVENANCE.md](PROVENANCE.md), and keep the author and licence of anything from
elsewhere (the credits are made from them). Art made from the ROM is made on the player's device,
never stored here.

### Changing the decompilation

The decompilation is pret's, fetched by the bootstrap: its files are not in this repository, and
the port's changes to it are the patches in `patches/pokepinballrs/`. Prefer a change in
`switch_port/` (the bridge and the platform code) over editing a game file. When a game file has to
change, keep it minimal and behind `#ifdef PORTABLE`, so that the GBA build still matches the
original byte for byte (`check.sh` checks it).

The bootstrap puts back any decompilation file edited inside `build/upstream`, so record your
change as a patch before you run it again:

```bash
cd build/upstream
git add -A -- . ':!switch_port' ':!android_port' ':!3ds_port'   # the current series, staged
# ... edit src/ or include/, build, test ...
git add -N path/to/any/new/file.c
git diff --binary > ../../patches/pokepinballrs/0099-short-description.patch
```

The bootstrap applies the patches in name order, so yours comes last. Once it has run, your patch
is part of the series: for further changes, write a new one (`0100-…`), or edit the patch itself,
since the recipe above records only what changed after the bootstrap. The maintainer may fold it
into the series by topic when porting it back.

### Code

- C, in the style of the file you are in; comments explain *why*.
- Platform code does not include the game's headers, and game code does not include the
  platform's libraries: they meet in `switch_port/bridge/`.
- The Switch's compiler and shader compiler are stricter than the PC's: if you touch C or shaders,
  build the NRO too.
- Optimize without taking effects away: weaker devices get lower defaults in the options; the PC
  keeps everything.
- Keep paths of your computer out of the build, and build outputs out of git.

### Translations

The game's texts are in `switch_port/texts/`, one file for each language beside `en.txt`, the
reference; the Pokédex's entries are in `texts/dex/` (`texts/dex_gb/` for Red and Blue's) and what each
version changed in `texts/news/`.
The comments in `en.txt` say what each text is for and which have to be short. Corrections from
native speakers are very welcome: look at the screen you changed, upright too, since a longer word
may not fit. `languages.txt` says how to add a language.

### 3D Pokémon and tables

The 3D Pokémon are not in this repository: the game downloads them as one `models.pack`, made by
the maintainer from [Pokemon-3D-api/assets](https://github.com/Pokemon-3D-api/assets) and
published at the address that `switch_port/models.lock` pins. Their poses and settings
(`switch_port/assets/**/*.json`) are here. So a new Pokémon, or a change to a model, starts with an
issue: it needs a new `models.pack`, which the maintainer makes.

Read [switch_port/RUBY_3D.md](switch_port/RUBY_3D.md) before adding a Pokémon, changing a pose,
editing a table or extending a shader. Keep the game's timing and collisions, the original sprite
option and the live indicators, and compare with the original sprite in motion. One pull request
per Pokémon, with its row in [switch_port/POKEMON_3D.md](switch_port/POKEMON_3D.md) and its
author and licence.

## Licence of contributions

By contributing you agree that your work is published under the project's licence,
CC BY-NC-SA 4.0 ([LICENSE-PORT.md](LICENSE-PORT.md)), with credit to you in the history and the
changelog.

## AI-assisted contributions

Welcome, under the same standard as any other: you are responsible for what you submit, it must be
reviewed and tested, and prompts or transcripts do not belong in the repository. See
[AI_DISCLOSURE.md](AI_DISCLOSURE.md).
