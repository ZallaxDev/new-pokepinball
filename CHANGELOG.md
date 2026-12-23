# Changelog

All notable changes for players and for people building the project. Contributors are credited
on the change they made.

## 1.0.0 — unreleased

The first public release: *Pokémon Pinball: Ruby & Sapphire* remastered for PC (Linux, Windows),
Android and Nintendo Switch, on the pret decompilation, with none of the game in the repository or
the builds.

### The game

- Ruby and Sapphire's tables and the six bonus boards in 3D, with remastered playfield art and
  lights, and a camera that follows the ball; the original sprites and backgrounds as options.
- The tables' Pokémon, the catches, the egg deliveries and the bonus boards' bosses as cel-shaded
  3D models, timed to the original animations.
- Classic mode, chosen when a game starts: the original table and screens at whole-number scales,
  shown whole when the screen allows it. Saved games keep their mode; scores are shared.
- Landscape and portrait on every platform; on the Switch in handheld mode, the picture turns with
  the motion sensor.
- Touch controls on phones and the Switch's screen, controllers and keyboard everywhere, the four
  GBA button setups and your own.
- Rumble on controllers, as the cartridge's Rumble Pak did, on PC, Switch and Android.
- A new frontend: title screen, main menu, options, Pokédex, scores and pause menu, in English and
  Spanish.

### First run

- The game asks for the player's own ROM (the American cartridge, `BPPE`), checks it, and makes its
  data from it on the device. Each problem (another region, a changed or compressed file, no room)
  is explained, with a way on.
- The 3D Pokémon are downloaded once (`models.pack`, checked by SHA-256, resumed when
  interrupted), or copied into the data folder by hand on PC and Switch.

### Updates

- The game says when there is a newer version (it can be turned off) and, once the player agrees,
  downloads it, checks its signature and installs it: by itself on Windows, Linux and Switch,
  through the system on Android.

### Platforms and builds

- Windows: a ZIP for Windows 10 or later, cross-built with MinGW-w64.
- Linux: an AppImage for any x86-64 Linux with glibc 2.35 or later, reproducible byte for byte.
- Android: an APK for Android 8.0 or later.
- Switch: an NRO for the homebrew menu.
- The decompilation is fetched at a pinned commit and patched (`upstream.lock`,
  `patches/pokepinballrs/`); `switch_port/scripts/check.sh` checks every change, frame by
  frame, against recorded games of the original logic.

<!-- PLACEHOLDER: the release date and the download links, when 1.0 is published. -->
