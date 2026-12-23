# Installing

Every build carries none of the original game. On the first run each one asks for your ROM and
downloads the 3D models; after that it plays offline. Builds are on the repository's
[releases page](../../../releases) once there is a release; until then,
[build them yourself](BUILDING.md).

## What you need

- **Your own ROM** of *Pokémon Pinball: Ruby & Sapphire*, dumped from your cartridge: the American
  version, code `BPPE`, exactly 8 MB, SHA-1 `9fec81ce2c5df589e0371a0bf2f92a5fe8db730b`. A
  European or Japanese copy, a translation, a patched or trimmed ROM, or a `.zip` is refused, and
  the screen says why. Take the `.gba` out of any archive first.
- **A connection the first time**, for the 3D models (`models.pack`, downloaded once and checked).
  Without one, on PC and Switch, copy the `models.pack` of the release that
  `switch_port/models.lock` names into the game's data folder (below).
- **Graphics with OpenGL 4.3** on PC.

## Windows

1. Unpack `new-pokepinball-windows.zip` anywhere and run `new-pokepinball.exe`.
2. The program is not signed: if Windows warns about it, choose **More info**, then
   **Run anyway**.
3. Choose your ROM in the game's list, or drop the `.gba` file on its window.

Data folder: `%APPDATA%\new-pokepinball`.

## Linux (AppImage)

```bash
chmod +x new-pokepinball-linux-x86_64.AppImage
./new-pokepinball-linux-x86_64.AppImage
```

Nothing has to be installed. It needs an x86-64 Linux with glibc 2.35 or later (Ubuntu 22.04,
Debian 12, Fedora 36, SteamOS 3 or newer). Where FUSE is missing, run it with
`--appimage-extract-and-run`.

Data folder: `~/.local/share/new-pokepinball` (or `$XDG_DATA_HOME/new-pokepinball`).

## Android

1. Copy the APK to the phone and open it; allow installing from that source when Android asks.
2. On the first run, pick your ROM in the system's file picker.

Android 8.0 or later. The data is the app's own: uninstalling removes it, saves included. On
Android the models can only be downloaded for now: there is no way yet to give the game a
`models.pack` copied by hand.

## Nintendo Switch

1. Copy `new-pokepinball-import.nro` into `/switch/` on the SD card. Putting your ROM in `/roms/`
   makes it easy to find: the game's file list starts there.
2. **The first time, open it through a game**, not the album: hold **R** while you start any game
   and open it from the homebrew menu that appears. Preparing the tables needs all of the
   console's memory; afterwards the album will do too.

Data folder: `sdmc:/switch/new-pokepinball`. Without a connection, copy `models.pack` there.

## Updates

Once at each start the game asks the [releases page](../../../releases) whether there is a newer
version, and tells you on the title menu. Nothing happens until you say so. The request carries
nothing about you or your console; as with any visit to a site, GitHub sees your IP address.
**Options > Game > Look for updates** turns it off, and **Updates**, below it, looks when you want.

- **Windows, Linux (the AppImage) and Switch**: the game downloads the new version, checks it,
  puts it in its own place and starts again. The old one is kept until the new one runs; if it
  does not start on a PC, the old one comes back by itself. On the Switch it stays beside it as
  `new-pokepinball-import-previous.nro` until then.
- **Android**: the game downloads the new version and Android asks before installing it. The first
  time it also asks you to let the game install apps. Installing closes the game: open it again.
- **Where it cannot** (a folder that cannot be written, an AppImage unpacked by hand, a build of
  your own), it only says that there is a new version: download it and put it over the old one.

Your saves, settings, `game.pack` and models are in the data folder, which an update does not
touch. An update is only installed if the release's own key signed it.

## Your data

The data folder holds your saves, settings and scores, `game.pack` (what the game took from your
ROM), `models.pack` and `log.txt`. `game.pack` is made from the game: keep it to yourself, like the
ROM. To start over, delete the folder; the game asks for the ROM again.

## Common problems

| What you see | What to do |
| :--- | :--- |
| *It is another region's version* | The American ROM (`BPPE`) is the only one supported. |
| *It is not an exact copy* / *The file is too long* | The ROM was patched, translated or changed: dump it again from the cartridge. |
| *The file is compressed* | Take the `.gba` out of the archive and choose that. |
| *Open it through a game* (Switch) | See the Switch section: hold R while starting a game. |
| *The server does not have the file right now* | The models' release is not reachable: try later, or copy `models.pack` by hand. |
| Black window, or the game closes at start (PC) | Update the graphics driver: OpenGL 4.3 is needed. |
| Anything else | `log.txt` in the data folder says what happened. Attach it to a [bug report](../../../issues/new/choose). |
