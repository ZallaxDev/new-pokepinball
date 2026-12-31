# Building

Every build starts on a Linux PC (x86-64), from a clean clone. Windows, the AppImage and the
Switch are built in Docker images; Android with its own SDK, which a script installs. The
commands below are the ones the maintainer uses; `switch_port/Makefile`, `switch_port/windows.mk`,
`switch_port/linux.mk` and the scripts' headers say more.

**Always build with `ROM_DATA=import`.** It makes the build that carries none of the game and asks
for the player's ROM on its first run: the one that can be shared. Without it the build links the
game's data and 3D models into the program, and needs files this repository does not have.

## How the tree is made

This repository does not contain the decompilation. `upstream.lock` pins a commit of
[pret/pokepinballrs](https://github.com/pret/pokepinballrs), and `patches/pokepinballrs/` holds
the port's changes to it. The bootstrap fetches that one commit into `build/upstream`, applies the
patches, and copies `switch_port/`, `android_port/`, `ios_port/`, `3ds_port/`, `macos_port/` and the
notices into it. **Everything is built in `build/upstream`.**

`build/upstream` is generated: edit files in the clone, then run the bootstrap again. It copies
what changed, removes what was deleted, and keeps what was built there. It also puts back any file
of the decompilation edited inside `build/upstream` (see [CONTRIBUTING.md](../CONTRIBUTING.md) for
changing the decompilation).

## What to install

- git, Python 3.11 or later, `make`, a C compiler and `pkg-config`;
- SDL2, zlib and libcurl, with their development files;
- Python's Pillow and NumPy;
- [Blender](https://www.blender.org/), on `PATH`: the host build makes the tables' 3D models with
  it (the maintainer uses 5.3; a distribution's older package may not work);
- Docker, for the GBA build and the Windows, AppImage and Switch builds.

On Debian 12 or Ubuntu 24.04, for example (Blender from blender.org; Ubuntu 22.04's Python is
3.10, too old for the bootstrap):

```bash
sudo apt install git python3 python3-pil python3-numpy build-essential pkg-config \
    libsdl2-dev zlib1g-dev libcurl4-openssl-dev docker.io
```

## 1. The tree, the image and the GBA build

From the clone's root:

```bash
switch_port/scripts/upstream_bootstrap.py
docker build -t pinballnx-build switch_port/docker     # once; add --network=host if it has no DNS
cd build/upstream
```

The rest of this page runs in `build/upstream`.

The GBA build needs pret's compiler, [agbcc](https://github.com/pret/agbcc), installed into the
tree. Build it in the image, so that it runs there:

```bash
switch_port/docker/dk.sh 'git clone --depth 1 https://github.com/pret/agbcc /tmp/agbcc \
    && cd /tmp/agbcc && ./build.sh && ./install.sh /work'
```

(`switch_port/docker/dk.sh` runs a command in the image with `build/upstream` mounted at
`/work`, as your user. `upstream_bootstrap.py --clean` deletes `tools/agbcc` with the rest of the
untracked files: install it again after that.)

Then the GBA build, which converts the art the port uses and checks that the decompilation still
makes the original ROM byte for byte:

```bash
switch_port/docker/dk.sh 'make -j$(nproc) compare'
```

It ends with `pokepinballrs.gba: OK`. **That file is the game**, built from pret's sources: use it
to test your builds, and never share it.

## 2. Linux (to play and test)

```bash
make -C switch_port PLATFORM=host ROM_DATA=import -j"$(nproc)"
switch_port/build/host-import/pinballnx rom=pokepinballrs.gba
```

`rom=PATH` imports that ROM without the file list. This build keeps its data in
`switch_port/build/host_sd` below the folder it runs from, or in `PINBALL_DATA_DIR`. The first run
downloads `models.pack`; copy one into the data folder to skip that.

The host build has to be made first for every other platform: it makes the tables' models with
Blender, and the others (built where there is no Blender) take them from it.

## 3. Windows (ZIP)

```bash
switch_port/docker/dk.sh 'make -C switch_port PLATFORM=win ROM_DATA=import -j$(nproc) zip'
```

Output: `switch_port/build/win-import/new-pokepinball-windows.zip`. Cross-built by MinGW-w64 in the
image, with SDL2's Windows build.

## 4. Linux AppImage

The AppImage is built in an image of its own (Ubuntu 22.04, so that it runs on glibc 2.35 and
later), with SDL2, curl, OpenSSL and zlib linked in:

```bash
docker build -t pinballnx-linux switch_port/docker/linux      # once
PINBALLNX_IMAGE=pinballnx-linux switch_port/docker/dk.sh \
    'make -C switch_port PLATFORM=linux ROM_DATA=import -j$(nproc) appimage'
```

Output: `switch_port/build/linux-import/new-pokepinball-linux-x86_64.AppImage`. The same sources make
the same file, byte for byte.

## 5. Nintendo Switch (NRO)

```bash
switch_port/docker/dk.sh 'make -C switch_port ROM_DATA=import -j$(nproc)'
```

Output: `switch_port/new-pokepinball-import.nro`. The image has devkitPro's devkitA64 and libnx.

## 6. Android (APK)

Once, the toolchain: a JDK, the Android SDK and NDK and Gradle into `~/Android`, without root
(`ANDROID_ROOT` changes the folder), and SDL2's source into `android_port/deps`:

```bash
android_port/scripts/setup_sdk.sh
```

Then:

```bash
ROM_DATA=import android_port/scripts/build.sh
```

Output: `android_port/build/new-pokepinball-import-debug.apk`, for arm64-v8a and x86_64.
`ABIS=arm64-v8a` builds for phones only (faster); `VARIANT=release` builds the release variant,
signed with the debug key unless `ANDROID_KEYSTORE` names a release key (see
[A whole release](#a-whole-release)).

## 7. iPhone and iPad (Xcode project)

Without a Mac, the [iOS workflow](../.github/workflows/ios.yml) makes an unsigned IPA on GitHub Actions
([ios_port/README.md](../ios_port/README.md) says how).

Made on Linux, after the GBA build and the Linux one (sections 1 and 2):

```bash
sudo apt install gcc-aarch64-linux-gnu unifdef python3-pyelftools
IOS_BUNDLE_ID=com.example.pokepinball ROM_DATA=import ios_port/scripts/build_xcode.sh
```

Output: `ios_port/build/PokePinball`, a folder with everything in it. Copy it to a Mac, open
`PokePinball.xcodeproj` with Xcode 27.1 or later (the folding iPhone's calls are in its SDK), choose your team in *Signing & Capabilities* and run it on the iPhone.
[ios_port/README.md](../ios_port/README.md) says how it is made and what it does not have.

That is needed once. From then on the Mac makes the project again by itself, with the code of the clone it has there
(run the bootstrap first) and what was generated on Linux:

```bash
python3 ios_port/scripts/make_xcode.py --from ios_port/build/PokePinball
```

Edit the clone's files, not the project's: what is changed inside it is lost. The team chosen in Xcode is kept. When the
art, the texts, the shaders or the game's data change, the project has to come from Linux again.

The script also makes `switch_port/build/host-import-phone/pinballnx`: the iPhone's renderer and screens on Linux
(`make PHONE=1`), to try a change without a Mac.

## 8. macOS (DMG)

For Apple Silicon Macs. It is built on a Mac with Xcode, in a tree that has the GBA build and the
Linux one (sections 1 and 2):

```bash
bash macos_port/scripts/build.sh
```

Output: `macos_port/build/new-pokepinball-macos-arm64.dmg`, signed ad hoc and not notarized.
Without a Mac, the [macOS workflow](../.github/workflows/macos.yml) makes it on GitHub Actions.
[macos_port/README.md](../macos_port/README.md) says how, step by step, what to install and what it
does not have.

Its renderer, on OpenGL 4.1, can be tried on Linux, from the clone's `build/upstream`:

```bash
make -C switch_port PLATFORM=host ROM_DATA=import GL41=1 -j"$(nproc)"
```

The program is `switch_port/build/host-import-gl41/pinballnx`.

## Testing

Every change has to pass the checks, run from the clone's root:

```bash
MODELS_PACK=/path/to/models.pack switch_port/scripts/check.sh
```

It bootstraps `build/upstream`, runs the GBA build and checks it still matches the original,
builds the Linux game with `ROM_DATA=import`, imports the ROM the GBA build made, and plays the
recorded games on both tables (landscape and portrait) and the six bonus boards, comparing the
game's own picture with the recorded one (`switch_port/scripts/check_frames.sha256`). A difference
there means the game's logic, physics or the menus' timing moved.

`MODELS_PACK` is the release's `models.pack`, the one `switch_port/models.lock` names by URL, size
and SHA-256: the game takes no other. Without it the recorded games are not run and the script
ends with status 2, *Not passed*. Status 0 is passed, 1 failed.

```bash
curl -LO "$(awk '$1 == "url" {print $2}' switch_port/models.lock)"
sha256sum models.pack      # compare with the lock's sha256
```

The checks do not look at the remastered picture: run the game and look at what you changed,
on both tables and in portrait. The other `check_*.sh` scripts in `switch_port/scripts/` test one
build or one part each (the AppImage, the Windows ZIP under Proton, the ROM import, the models'
download); give them the same `MODELS_PACK`, and their headers say what else they need.

## Maintaining Simplified Chinese

We independently translated and reviewed both Pokédex collections from this project's Japanese
text with AI assistance. We checked names and categories against PokéAPI's Simplified Chinese data
and used [RSC's Ruby and Sapphire translation](https://github.com/UWorldGX/pkmn_rs_chn_rsc) and
[TomJinW's Red and Blue translation](https://github.com/TomJinW/pokeredCHS) only to check terminology
and version differences.

Keep `zh-CN` at index 7 in `switch_port/texts/languages.txt` for saved settings. Builds use the
checked-in atlases. To add characters, put `NotoSansCJKsc-Black.otf` and `NotoSansCJKsc-Bold.otf` from
[Noto Sans CJK SC 2.004](https://github.com/notofonts/noto-cjk/tree/Sans2.004/Sans/OTF/SimplifiedChinese)
in a local directory outside git. Keep the [SIL Open Font License](../licenses/OFL-1.1.txt).
From the repository root, run these commands with Pillow and NumPy installed. SciPy is optional.

```bash
python3 switch_port/scripts/fe_font.py --zh-cn /path/to/SimplifiedChinese -o switch_port/src/fe_font_zh.h
python3 switch_port/scripts/upstream_bootstrap.py
python3 build/upstream/switch_port/scripts/check_zh_cn.py
```

## Checking a package

Before giving a package to anyone, make sure nothing of the game is in it. From `build/upstream`,
with the Linux build made (section 2):

```bash
MODELS_PACK=/path/to/models.pack switch_port/scripts/release_audit.py \
    switch_port/build/win-import/new-pokepinball-windows.zip --rom pokepinballrs.gba --deep
```

It takes the ZIP, the AppImage, the NRO and the APK, opens them file by file, and looks for the
ROM, the game's data and its pictures as the import makes them, paths of your computer and
secrets. It ends with `release_audit: clean`; status 0 is clean, 1 findings, 2 could not check.

## A whole release

One command builds every package in turn, audits them and writes their sums:

```bash
MODELS_PACK=/path/to/models.pack switch_port/scripts/release.sh
```

It makes the GBA build and the Linux build first, then the Windows ZIP, the AppImage, the NRO and
the Android APK (release variant, arm64-v8a and x86_64), all with `ROM_DATA=import`, and copies
them to `build/release/<version>/`. Then it runs on them what [Checking a package](#checking-a-package)
and [Testing](#testing) describe: `release_audit.py` and `audit_rom.sh` on every package,
`check_import.sh`, and `models_release.py --check` (the `models.pack` the game downloads is
where `models.lock` says). Beside the packages it writes `SHA256SUMS` and `RELEASE.txt`: the
commit, the version, and each step's result, with its log in `logs/`.

Each checkout needs `android_port/scripts/setup_sdk.sh` once, for SDL2's source; the script says so before it builds.

The APK is signed with the key these variables name; keep the key and its passwords out of any
repository, and keep a backup of it: an installed copy can only be updated by an APK signed with
the same key.

```bash
export ANDROID_KEYSTORE=/path/to/release.jks ANDROID_KEY_ALIAS=release
read -rs ANDROID_KEYSTORE_PASSWORD && export ANDROID_KEYSTORE_PASSWORD
```

(`ANDROID_KEY_PASSWORD` too, if the key's password is not the store's.) Without
`ANDROID_KEYSTORE` the APK is signed with the SDK's debug key, named
`new-pokepinball-android-debugkey.apk`, and the script ends with status 3: such an APK is for
testing, never for publishing. Status 0 means everything was built (but what `SKIP` names), clean and signed; 1, a build
or an audit failed.

### The updates' key

The games already out find a release by its `update.txt`, which `release.sh` writes beside the
packages: the version, and each package's size and SHA-256. They install only what it names, and
only if it is signed with the private half of the key they carry (`GAME_UPDATE_KEY` in
`switch_port/product.mk`; Ed25519). While that is `none`, a build says that there is a newer version
and opens its page, and installs nothing. The key is made once, off GitHub, and backed up: without
it, no game out can be updated by itself again.

```bash
openssl genpkey -algorithm ed25519 -out /path/to/update.pem
switch_port/scripts/update_manifest.py --public /path/to/update.pem   # goes in product.mk
export UPDATE_KEY=/path/to/update.pem                                 # signs, in release.sh
```

Without `UPDATE_KEY`, `update.txt` is not signed and `release.sh` ends with status 3. An APK signed
afterwards needs a new `update.txt`, made then: it names each package by its SHA-256.
`update_manifest.py --check update.txt PACKAGE...` says whether one is right, without the private key. Publish
`update.txt` and the packages under the names they have, with the tag `v<version>`, as the
repository's *latest* release; and raise `GAME_VERSION_CODE`, the number the game compares.

A new `GAME_VERSION` needs `switch_port/texts/news/<version>.txt`: the few changes a player notices,
in every language, which the game shows the first time it starts in that version. Without it, or with
a language missing, no build is made. A build that only raises `GAME_VERSION_CODE` shows nothing.
`switch_port/scripts/check_news.sh` tries that window.

A fork has its own `GAME_REPOSITORY` and its own key. `switch_port/scripts/check_update.sh` tries
all of it, on Linux and under Proton, with a server and a key of its own.

`SKIP="switch android"` leaves platforms out (`win`, `appimage`, `switch`, `android`);
`RELEASE.txt` says which.

## Useful variables

| Variable | What |
| :--- | :--- |
| `PINBALL_DATA_DIR=DIR` | the data folder of a Linux build (use a temporary one for tests) |
| `PINBALL_HEADLESS=1` | no window: for scripted runs |
| `PINBALL_SIZE=WxH` | the window's size; a tall one plays in portrait |
| `script=@NAME`, `dump=N,...`, `save=0` | play a recorded game, dump frames, do not save (arguments) |
