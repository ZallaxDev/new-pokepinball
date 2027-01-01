# Installing

No build carries anything of the original game. On the first run each one asks for your language and
your ROM and downloads the 3D models; after that the game can be played offline.

Builds are on the repository's [releases page](../../../releases).

## What you need

- **Your own ROM** of *Pokémon Pinball: Ruby & Sapphire*, dumped from your cartridge: the American
  version, code `BPPE`, exactly 8 MB, SHA-1 `9fec81ce2c5df589e0371a0bf2f92a5fe8db730b`. A
  European or Japanese copy, a translation, or a patched or trimmed ROM is refused, and the screen
  says why. It can be inside a `.zip`; take it out of any other archive (`.7z`, `.rar`) first.
- **For the Red and Blue tables, a second ROM**, which is optional: *Pokémon Pinball* for Game Boy Color,
  the American version, code `VPHE`, exactly 1 MB, SHA-1 `9402014d14969432142abfde728c6f1a10ee4dac`, as a
  `.gbc` file, in a `.zip` or not. See [The Red and Blue tables](#the-red-and-blue-tables).
- **A connection the first time**, for the 3D models (`models.pack`, downloaded once and checked; and
  `models-gb.pack`, for who adds the second ROM). Without one, on PC and Switch, download them on
  another device, from the addresses in [`switch_port/models.lock`](../switch_port/models.lock), and copy
  them into the game's data folder (below). A version of the game takes only its own.
- **Graphics with OpenGL 4.3** on a Windows or Linux PC.

## Windows

1. Unpack `new-pokepinball-windows.zip` anywhere and run `new-pokepinball.exe`.
2. The program is not signed: if Windows warns about it, choose **More info**, then
   **Run anyway**.
3. Choose your language, then press **Choose the file** and pick your ROM, or drop the `.gba` file
   on the game's window.

Data folder: `%APPDATA%\new-pokepinball`.

## Linux (AppImage)

```bash
chmod +x new-pokepinball-linux-x86_64.AppImage
./new-pokepinball-linux-x86_64.AppImage
```

Choose your language, then press **Choose the file** and pick your ROM, or drop the `.gba` file on
the game's window.

Nothing has to be installed. It needs an x86-64 Linux with glibc 2.35 or later (Ubuntu 22.04,
Debian 12, Fedora 36, SteamOS 3 or newer). Where FUSE is missing, run it with
`--appimage-extract-and-run`.

Data folder: `~/.local/share/new-pokepinball` (or `$XDG_DATA_HOME/new-pokepinball`).

## Android

1. Copy the APK to the phone and open it; allow installing from that source when Android asks.
2. On the first run, pick your ROM in the system's file picker.

Android 8.0 or later, with OpenGL ES 3.1. The data is the app's own: uninstalling removes it, saves included. On
Android the models can only be downloaded for now: there is no way yet to give the game a
`models.pack` copied by hand.

## Nintendo Switch

1. Copy `new-pokepinball-import.nro` into `/switch/` on the SD card. Put your ROM
   on it too, in `/roms/` for example: the game looks for `.gba` files on the card and offers them.
2. **Always open it through a game**, not the album: hold **R** while you start any game and open
   it from the homebrew menu that appears. From the album it does not get all of the console's
   memory, which the game needs.

Data folder: `sdmc:/switch/new-pokepinball`. Without a connection, copy `models.pack` there.

## macOS

1. Open `new-pokepinball-macos-arm64.dmg` and drag **New Pokepinball** to Applications.
2. Open it. Apple has not notarized the app, so the first time macOS says that it cannot check it. Then go to
   **System Settings > Privacy & Security** and choose **Open Anyway** (on macOS 11 and 12: System
   Preferences > Security & Privacy > General).
3. Choose your language, then press **Choose the file** and pick your ROM.

A Mac with Apple Silicon and macOS 11 or later; not Intel's.

Data folder: `~/Library/Application Support/new-pokepinball` (in Finder: Go > Go to Folder).

## iOS (iPhone and iPad)

1. `new-pokepinball-ios-unsigned.ipa` is not signed, and an iPhone only installs what is. AltStore,
   SideStore, Sideloadly or iLoader sign it on a computer with your own Apple account, and install it.
2. If the iPhone asks for it, turn on **Developer Mode** in Settings > Privacy & Security, and trust your
   account in Settings > General > VPN & Device Management.
3. On the first run, pick your ROM in the system's file picker.

iOS 17 or later (iPadOS on an iPad). With a free Apple account the app stops opening after 7 days: install it again
in the same way, over the one that is there, and what it has is kept. Deleting the app removes its data,
saves included. The data is the app's folder in **Files > On My iPhone**.

## The Red and Blue tables

They are the tables of *Pokémon Pinball* for Game Boy Color, and need its ROM.

1. The first run asks for it after the other one. Choose the `.gbc` file as you chose the `.gba`, or go on
   without it.
2. To add it later, go to the Red and Blue page where you choose the table (past Ruby and Sapphire), or to
   **Options > Game > Game Boy tables**.
3. Then the game offers their 3D Pokémon (`models-gb.pack`, about 30 MB). Until they are there, Red and Blue
   can be played in classic mode only.

The game copies this ROM whole into its data folder, as `gameboy.gbc`, because classic mode plays it. Its
saved games are beside it, in the files whose names begin with `gameboy`.

## Controls

As the game comes. In **Options > Controls** there are the GBA's four button setups and your own, with
any button. The first game has a short guide.

| | Controller | Keyboard | Finger |
| :--- | :--- | :--- | :--- |
| Left flipper | ZL (LT, L2) or left on the D-pad | A or left arrow | bottom left |
| Right flipper | ZR (RT, R2) or the right face button | S or X | bottom right |
| Launch the ball | any right flipper button: hold and let go | S or X: hold and let go | hold the bottom right and let go |
| Nudge the table | L and R (LB/RB, L1/R1), both at once upwards | Z, upwards; Q and W to each side, once **Q W on a table** is set to nudge | a quick tap outside the flippers' corners: on the left or the right, to that side; in the middle, upwards |
| Zoom | right stick pressed in: closer; left one: further | W: closer; Q: further | pinch |
| Look up or down the table | right stick | R, F | drag the middle |
| Tilt the camera | D-pad up or down | up or down arrow | two fingers up or down |
| Pause | Start (+, Menu, Options) | Enter | the button on the screen |

- The touch controls are on from the start on Android and iOS. On the Switch, in handheld mode, turn them on
  in Options > Controls.
- The letters are a QWERTY keyboard's. On another layout the keys are the ones in the same places, and
  the game shows their letters.
- On a handheld PC or Android console with A on the right, if A and B answer the wrong way round,
  turn on **Swap A/B and X/Y** in Options > Controls.
- On PC, F11 changes between full screen and a window, and Tab opens the options. Esc goes back in the
  menus, opens and closes the pause in a game, and asks before closing the program. To keep a game, use
  **Save and quit** in the pause menu.

- On desktop, **Options > Picture > Screen rotation** turns the entire game clockwise by 0°, 90°, 180° or 270°.
  This includes menus, classic and 3D tables, and touch/mouse coordinates. For a virtual pinball cabinet,
  use 90° or 270° on a sideways-mounted landscape display; if the operating system already presents a
  portrait desktop, leave it at 0°. Works in a window or full screen. The setting is saved automatically.
  To reset it outside the game, close the game and set `screen_rotation 0` in `settings.txt` in its data folder.

## Updates

Once at each start the game asks the [releases page](../../../releases) whether there is a newer
version, and tells you on the title menu. Nothing happens until you say so. The request carries
nothing about you or your console; as with any visit to a site, GitHub sees your IP address.
In the main menu, **Options > Game > Look for updates** turns it off, and **Updates**, below it, looks
when you want.

- **Windows, Linux (the AppImage) and Switch**: the game downloads the new version, checks it,
  puts it in its own place and starts again. The old one is kept until the new one runs; if it
  does not start on a PC, the old one comes back by itself. On the Switch it stays beside it as
  `new-pokepinball-import-previous.nro` until then.
- **Android**: the game downloads the new version and Android asks before installing it. The first
  time it also asks you to let the game install apps. Installing closes the game: open it again.
- **macOS and iOS**: the game says that there is a new version and opens the releases page. Download it
  and install it over the old one, as the first time; on iOS, without deleting the app, or its saves go
  with it. Version 2.0.2 does not look for new ones: go to the releases page yourself, once.
- **Where it cannot** (a folder that cannot be written, an AppImage unpacked by hand, a build of
  your own), it only says that there is a new version: download it and put it over the old one.

The first time a new version starts, a window says what has changed; **What's new**, in the same
options, shows it again. Your saves, settings, `game.pack` and models are in the data folder, which
an update keeps. An update is only installed if the release's own key signed it.

## Your data

The data folder holds your saves, settings and scores, `game.pack` (what the game took from your
ROM), `models.pack` and `log.txt`; with the Red and Blue tables, `gameboy.gbc`, its saved games and
`models-gb.pack` too. `game.pack` is made from the game, and `gameboy.gbc` is your ROM: keep them to
yourself. To start over, delete the folder (on Android, clear the app's storage in the system's settings): your
saves go with it, and the game asks for the ROM again.

## Common problems

| What you see | What to do |
| :--- | :--- |
| *It is another region's version* | The American ROM is the only one supported: `BPPE`, and `VPHE` for Red and Blue. |
| *It is not an exact copy* / *The file is too long* | The ROM was patched, translated or changed: dump it again from the cartridge. |
| *The file is compressed* | It is a `.7z` or `.rar`, or a `.zip` that cannot be read. Take the `.gba` or `.gbc` out of the archive and choose that. |
| *Open it through a game* (Switch) | See the Switch section: hold R while starting a game. |
| *The date or time of this device is wrong* | Set the device's date and time right and try again: with them wrong, no secure connection can be made. |
| *The server does not have the file right now* | The models' server does not answer: try later, or copy `models.pack` by hand. |
| Black window, or the game closes at start (PC) | Update the graphics driver: OpenGL 4.3 is needed. |
| Anything else | `log.txt` in the data folder says what happened. Copy it before you open the game again, which starts a new one, and attach it to a [bug report](../../../issues/new/choose). |
