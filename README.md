<div align="center">

<img src="assets/logo/full-logo.png" width="440" alt="New Poké Pinball Ruby and Sapphire">

# New Poké Pinball Ruby and Sapphire

**The Game Boy Advance pinball, rebuilt in 3D for PC, macOS, Android, iOS and Nintendo Switch**

<a href="#download-and-install"><img src="https://img.shields.io/badge/Windows-0a5fb4?style=flat-square" height="24" alt="Windows"></a> <a href="#download-and-install"><img src="https://img.shields.io/badge/Linux-333333?style=flat-square&logo=linux&logoColor=white" height="24" alt="Linux"></a> <a href="#download-and-install"><img src="https://img.shields.io/badge/Android-2f8f4e?style=flat-square&logo=android&logoColor=white" height="24" alt="Android"></a> <a href="#download-and-install"><img src="https://img.shields.io/badge/Switch-c8102e?style=flat-square" height="24" alt="Nintendo Switch"></a>

[Pictures](#pictures) · [Features](#features) · [Download](#download-and-install) ·
[First run](#first-run) · [Controls](#controls) · [Updates](#updates) · [Building](#building) ·
[Help](#help-and-contributing) · [Licence](#licence-and-credits)

<a href="https://newpokepinball.com"><img src="https://img.shields.io/badge/Website-2a5fb8?style=flat-square" height="24" alt="The game's website"></a> <a href="https://ko-fi.com/zallax"><img src="https://img.shields.io/badge/Buy_me_a_coffee-ff5e5b?style=flat-square&logo=kofi&logoColor=white" height="24" alt="Buy me a coffee on Ko-fi"></a> <a href="https://x.com/DustZallax"><img src="https://img.shields.io/badge/@DustZallax-000000?style=flat-square&logo=x&logoColor=white" height="24" alt="X: @DustZallax"></a>

</div>

---

A fan-made remaster of *Pokémon Pinball: Ruby & Sapphire* (2003). The two tables and the six bonus
boards are rebuilt in 3D, with 3D Pokémon on them, in landscape or portrait and at any resolution.
Under that picture runs the original game: its rules and physics, frame for frame, from the
[pret/pokepinballrs](https://github.com/pret/pokepinballrs) decompilation.

Since 2.0 it also has the two tables of the first *Pokémon Pinball* (1999, Game Boy Color), **Red** and
**Blue**: remade in 3D on the same engine, or in classic mode, just as they were. They are optional, and
need your own copy of that game too.

> [!IMPORTANT]
> **You need your own copy of the game.** This project is not official and does not give the game
> away: there is no ROM here nor in the downloads, and no file taken from one. On its first run the
> program asks for the ROM of your cartridge, takes what it needs from it, and does not ask again.
> Red and Blue come from a second ROM, the Game Boy Color game's; without it, all the rest is there.

## Pictures

Click a picture to see it full size.

<table>
  <tr>
    <td align="center" valign="top"><a href="docs/images/ruby.jpg"><img src="docs/images/ruby.jpg" width="270" alt="The Ruby table in 3D, a Poké Ball in play above the flippers"></a><br><sub>Ruby</sub></td>
    <td align="center" valign="top"><a href="docs/images/sapphire.jpg"><img src="docs/images/sapphire.jpg" width="270" alt="The Sapphire table in 3D, on the Littleroot Town background"></a><br><sub>Sapphire, in Littleroot Town</sub></td>
    <td align="center" valign="top"><a href="docs/images/kyogre.jpg"><img src="docs/images/kyogre.jpg" width="270" alt="Kyogre on its bonus board, a whirlpool and a frozen ball in front of it"></a><br><sub>Kyogre's bonus board</sub></td>
  </tr>
  <tr>
    <td align="center" valign="top"><a href="docs/images/red.jpg"><img src="docs/images/red.jpg" width="270" alt="The Red table in 3D, with its three Voltorb, Ditto and Bellsprout"></a><br><sub>Red</sub></td>
    <td align="center" valign="top"><a href="docs/images/blue.jpg"><img src="docs/images/blue.jpg" width="270" alt="The Blue table in 3D, with its three Shellder, Slowpoke and Cloyster"></a><br><sub>Blue</sub></td>
    <td align="center" valign="top"><a href="docs/images/gengar.jpg"><img src="docs/images/gengar.jpg" width="270" alt="Gengar in the graveyard of the Red table's bonus board"></a><br><sub>Gengar's bonus board</sub></td>
  </tr>
  <tr>
    <td align="center" valign="top"><a href="docs/images/groudon.jpg"><img src="docs/images/groudon.jpg" width="270" alt="Groudon on its bonus board, behind a wall of fire"></a><br><sub>Groudon's bonus board</sub></td>
    <td align="center" valign="top"><a href="docs/images/meowth.jpg"><img src="docs/images/meowth.jpg" width="270" alt="Meowth throwing coins on the Blue table's bonus board"></a><br><sub>Meowth's bonus board</sub></td>
    <td align="center" valign="top"><a href="docs/images/pokedex.jpg"><img src="docs/images/pokedex.jpg" width="270" alt="The Pokédex on the Red and Blue collection, with a Pokémon in 3D"></a><br><sub>The Red and Blue Pokédex</sub></td>
  </tr>
  <tr>
    <td align="center" valign="top"><a href="docs/images/field-select.jpg"><img src="docs/images/field-select.jpg" width="270" alt="The choice between the Ruby and Sapphire tables, with a switch between New and Classic"></a><br><sub>Table and mode</sub></td>
    <td align="center" valign="top"><a href="docs/images/field-select-gb.jpg"><img src="docs/images/field-select-gb.jpg" width="270" alt="The page of the Red and Blue tables, past Ruby and Sapphire"></a><br><sub>The page of Red and Blue</sub></td>
    <td align="center" valign="top"><a href="docs/images/collection.jpg"><img src="docs/images/collection.jpg" width="270" alt="The collection: a row of backgrounds, some still locked, over the machine"></a><br><sub>The collection</sub></td>
  </tr>
</table>

<table>
  <tr>
    <td align="center" valign="top"><a href="docs/images/ruby-portrait.jpg"><img src="docs/images/ruby-portrait.jpg" width="150" alt="The Ruby table filling an upright screen"></a><br><sub>Ruby, upright</sub></td>
    <td align="center" valign="top"><a href="docs/images/sapphire-portrait.jpg"><img src="docs/images/sapphire-portrait.jpg" width="150" alt="The Sapphire table filling an upright screen"></a><br><sub>Sapphire, upright</sub></td>
    <td align="center" valign="top"><a href="docs/images/blue-portrait.jpg"><img src="docs/images/blue-portrait.jpg" width="150" alt="The Blue table filling an upright screen"></a><br><sub>Blue, upright</sub></td>
    <td align="center" valign="top"><a href="docs/images/classic-sapphire-portrait.png"><img src="docs/images/classic-sapphire-portrait.png" width="150" alt="Classic mode: the original Sapphire table filling an upright screen"></a><br><sub>Classic mode, upright</sub></td>
  </tr>
</table>

<table>
  <tr>
    <td align="center" valign="top"><a href="docs/images/classic-ruby.png"><img src="docs/images/classic-ruby.png" width="330" alt="Classic mode: the original Ruby table, whole, in the middle of a wide screen"></a><br><sub>Classic mode, Ruby</sub></td>
    <td align="center" valign="top"><a href="docs/images/classic-red.png"><img src="docs/images/classic-red.png" width="330" alt="Classic mode: the original Red table of the Game Boy Color, whole, in the middle of a wide screen"></a><br><sub>Classic mode, Red</sub></td>
  </tr>
</table>

## Features

**The game, remastered**

- **3D tables.** Ruby, Sapphire and the six bonus boards, with remastered playfield art, lights and,
  zoomed in, a camera that follows the ball. The original sprites and backgrounds stay one option away.
- **3D Pokémon.** The tables' own, the ones you catch and the bonus boards' bosses, as cel-shaded
  models timed to the original animations.
- **Remastered soundtrack.** 36 songs, 14 of them for Red and Blue: the tables, their modes, the bonus
  boards and the menus. The original music is one switch away.
- **Collection.** 13 backgrounds to put around the machine (or none) and 8 hands to pull the plunger,
  most of them won by playing.

**Red and Blue, from the Game Boy Color**

- **Two more tables in 3D**, with their five bonus boards: Diglett, Gengar and Mewtwo from Red; Meowth, Seel
  and Mewtwo from Blue.
- **Mostly their own rules.** What starts travel and evolution, the wild Pokémon of each area and what the
  bonus boards ask for are the old game's, and so are the walls and the bonus boards' sounds. The physics
  are Ruby and Sapphire's.
- **The 151**, to catch and evolve, in 3D and with their cries, in a Pokédex of their own.
- **The original too.** In classic mode the Game Boy's game runs just as it was, from your ROM, with its
  own saved games and scores.
- **Only if you want them.** They need a second ROM and a second download, on the first run or whenever
  you like.

**The original, untouched**

- **Same rules, same physics.** Ruby and Sapphire's picture is new; the game under it is not.
- **Classic mode.** Chosen when a game starts: the original table, screens and music at whole-number
  scales, shown whole when the screen allows it, with a background around and, if you like, a filter: a
  portable's screen grid, a television's lines or softer edges. Saved games remember their mode; Ruby and
  Sapphire's scores are shared by both.

**Your way**

- **Touch, controllers and keyboard.** The four GBA button setups, or your own with any button. The
  menus show your controller's icons: Nintendo, PlayStation or Xbox.
- **Portrait.** On a phone, in a PC window or on a Switch in handheld mode, turned with its motion
  sensor.
- **Rumble.** The cartridge's Rumble Pak, on controllers that have it; on a phone played with the
  finger, its vibration.
- **Eight languages.** English, Spanish, French, German, Italian, Brazilian Portuguese, Japanese and
  [Simplified Chinese (简体中文)](docs/BUILDING.md#maintaining-simplified-chinese), including both Pokédex collections.
  Classic mode's tables keep the original's English.
- **New menus.** Title screen, options, Pokédex, scores and a short guide in the first game.

## Download and install

Builds are published on the **[releases page](../../releases)**; these links are always the latest one's.

| Platform | File | Needs |
| :--- | :--- | :--- |
| Windows | [`new-pokepinball-windows.zip`](../../releases/latest/download/new-pokepinball-windows.zip) | Windows 10 or later, 64-bit; OpenGL 4.3 |
| Linux | [`new-pokepinball-linux-x86_64.AppImage`](../../releases/latest/download/new-pokepinball-linux-x86_64.AppImage) | x86-64, glibc 2.35 or later (Ubuntu 22.04, Debian 12, Fedora 36, SteamOS 3 or newer); OpenGL 4.3 |
| Android | [`new-pokepinball-android.apk`](../../releases/latest/download/new-pokepinball-android.apk) | Android 8.0 or later, with OpenGL ES 3.1; arm64 phones and x86-64 |
| Switch | [`new-pokepinball-import.nro`](../../releases/latest/download/new-pokepinball-import.nro) | A Switch that runs homebrew |
| macOS | [`new-pokepinball-macos-arm64.dmg`](../../releases/latest/download/new-pokepinball-macos-arm64.dmg) | Apple Silicon (not Intel), macOS 11 or later |
| iOS | [`new-pokepinball-ios-unsigned.ipa`](../../releases/latest/download/new-pokepinball-ios-unsigned.ipa) | iPhone or iPad with iOS 17 or later, and an Apple account to sign it with |

> [!NOTE]
> **The online ranking is only in the official builds**, the ones on the releases page.
> It is optional, and the game asks first. Neither the code here nor a build made from it has access to it.

- **Windows**: unpack the ZIP anywhere and run `new-pokepinball.exe`. It is not signed: if Windows
  warns about it, choose **More info**, then **Run anyway**.
- **Linux**: make the AppImage executable (`chmod +x`) and run it.
- **Android**: open the APK on the device and allow installing from that source.
- **Switch**: copy the NRO into `/switch/` on the SD card. Open it from the homebrew menu **through a
  game** (hold R while you start any game), not from the album.
- **macOS**: open the disk image and drag the app to Applications. Apple has not notarized it, so the first
  time macOS blocks it: open **System Settings > Privacy & Security** and choose **Open Anyway**.
- **iOS** (iPhone and iPad): the IPA is not signed. AltStore, SideStore, Sideloadly or iLoader sign it with your
  Apple account and install it; with a free account it has to be installed again every 7 days.

[docs/INSTALL.md](docs/INSTALL.md) has each one step by step, where your saves are kept, and the common
problems.

## First run

1. **Your language**, out of eight. The game suggests your system language. You can change it later in the options.
2. **Your ROM.** The game asks for a `.gba` file: an exact copy of the American cartridge
   (code `BPPE`, 8 MB, SHA-1 `9fec81ce2c5df589e0371a0bf2f92a5fe8db730b`), by itself or in a `.zip`.
   Other regions, patched ROMs and other archives are refused, each with its reason. The game copies
   what it needs into its data folder and does not keep the ROM.
3. **The Game Boy Color ROM, if you have it.** For the Red and Blue tables: a `.gbc` file, an exact copy
   of the American *Pokémon Pinball* (code `VPHE`, 1 MB, SHA-1
   `9402014d14969432142abfde728c6f1a10ee4dac`). You can go on without it and add it later, on the Red
   and Blue page where you choose the table, or in **Options > Game**. This one is copied whole into the
   data folder, because classic mode plays it.
4. **The 3D models.** The game downloads its 3D Pokémon once (`models.pack`, 51 MB), from the address in
   [`switch_port/models.lock`](switch_port/models.lock), and checks its SHA-256. If you added the Game
   Boy Color ROM, those of Red and Blue come after it, in a file of their own (`models-gb.pack`, about
   30 MB); without them, those two tables can be played in classic mode. Interrupted downloads resume.
   Without a connection, download the files on another device and copy them into the game's data
   folder (PC and Switch).

The models are made from [Pokemon-3D-api/assets](https://github.com/Pokemon-3D-api/assets),
fan-made by other authors; [MODELS.md](MODELS.md) lists each file with its author and licence
where the source names them. They are downloaded, not carried here.

After that the game can be played without a connection.

## Controls

As the game comes; the first game has a short guide, and the buttons can be changed in
**Options > Controls**.

| | Controller | Keyboard | Finger |
| :--- | :--- | :--- | :--- |
| Flippers | ZL and ZR (LT/RT, L2/R2), or left on the D-pad and the right face button | A and S, or left arrow and X | bottom left and bottom right |
| Launch the ball | a right flipper button: hold and let go | S or X: hold and let go | bottom right: hold and let go |
| Nudge the table | L and R (LB/RB, L1/R1) | Z | a quick tap above the flippers: left, right, or the middle for upwards |
| Zoom | right stick pressed in, closer; left one, further | W and Q | pinch |
| Pause | Start (+, Menu, Options) | Enter | the button on the screen |

The rest, and other keyboards and consoles: [docs/INSTALL.md](docs/INSTALL.md#controls).

## Updates

The game asks the releases page at each start whether there is a newer version, and says so on the
title menu. If you agree, it downloads it, checks its signature and installs it; on Android the system
asks you first. Your saves are kept. It can be turned off in **Options > Game**, and what each version
changed is in [CHANGELOG.md](CHANGELOG.md). On macOS and iOS it says that there is a new version and
opens the releases page: you download it and install it yourself.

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

That is the short version: what to install first (Blender among it), and the Windows, AppImage,
Switch and Android builds, are in **[docs/BUILDING.md](docs/BUILDING.md)**. Every change has to pass
`switch_port/scripts/check.sh`.

A build of your own is the whole game, every table, both modes and your own high scores,
but without the online ranking, which is reserved for the official builds.

<details>
<summary><b>What is in each folder</b></summary>

| Path | What |
| :--- | :--- |
| `switch_port/` | the port: game bridge, renderers, frontend, shaders, scripts and assets; PC (Linux, Windows) and Switch build from here |
| `android_port/` | the Android project, on the same code |
| `ios_port/` | the iPhone's layer and what makes its Xcode project, on the same code |
| `macos_port/` | the Mac's layer and what builds its app, on the same code |
| `3ds_port/tools/board/` | the tables' generators and Blender scripts (the path is the 3DS port's, where they started) |
| `patches/pokepinballrs/`, `upstream.lock` | the decompilation: which commit of pret's, and our changes to it |
| `docs/` | installing, controls and building |
| `NOTICE.md`, `PROVENANCE.md`, `MODELS.md`, `LICENSE-PORT.md`, `AI_DISCLOSURE.md`, `licenses/` | licences, origins and credits |

</details>

## Help and contributing

Read [docs/INSTALL.md](docs/INSTALL.md) first; its last section covers the common problems.
Bugs and ideas go to the [issues](../../issues), with the templates' questions answered.
Never attach a ROM, a `game.pack`, a `gameboy.gbc` or anything made from the games. Pull requests are welcome:
[CONTRIBUTING.md](CONTRIBUTING.md).

## The author

New Poké Pinball is made by **Zallax**. The game has its own website,
<https://newpokepinball.com>, and I am on [X](https://x.com/DustZallax). If you like my work, you can
[buy me a coffee on Ko-fi](https://ko-fi.com/zallax).

## Licence and credits

- The port's own work (code, shaders, scripts, tools, documentation and its own art) is under
  **CC BY-NC-SA 4.0**: [LICENSE-PORT.md](LICENSE-PORT.md). Share and adapt it with credit, not
  commercially, under the same licence.
- **It does not cover** the decompilation, which is pret's and states no licence, the 3D models,
  which are their authors' and depict Nintendo's characters, or the libraries and fonts, which keep
  their own licences. All of it is listed in [NOTICE.md](NOTICE.md); where every file comes from
  is in [PROVENANCE.md](PROVENANCE.md), the pictures above included; the models' authors are in
  [MODELS.md](MODELS.md).
- The game shows every credit and licence in **Options > Game > Credits**.
- AI tools were used to make this project, openly: [AI_DISCLOSURE.md](AI_DISCLOSURE.md).

This is a fan project, not for sale. Pokémon and its characters are trademarks of Nintendo,
Creatures Inc. and GAME FREAK inc.; the project has no relation to them.
