# Changelog

All notable changes for players and for people building the project. Contributors are credited
on the change they made.

<!-- RELEASE DAY: the date in place of "unreleased", and the link to the release under it. -->
## 1.0.0 — unreleased

The first public release: *Pokémon Pinball: Ruby & Sapphire* remastered for PC (Linux, Windows),
Android and Nintendo Switch, on the pret decompilation, with none of the game in the repository or
the builds.

### The game

- Ruby and Sapphire's tables and the six bonus boards in 3D, with remastered playfield art and
  lights; the original sprites and backgrounds as options. Zoomed in, the camera follows the ball
  (it can be turned off).
- The tables' Pokémon, the catches, the egg deliveries and the bonus boards' bosses as cel-shaded
  3D models, timed to the original animations.
- Classic mode, chosen when a game starts: the original table and screens at whole-number scales,
  shown whole when the screen allows it. Saved games keep their mode; scores are shared.
- Landscape and portrait on every platform; on the Switch in handheld mode, the picture turns with
  the motion sensor.
- Touch controls on phones and the Switch's screen, controllers and keyboard everywhere, the four
  GBA button setups and your own, with any button. With a finger, a quick tap nudges the table to
  the side it is on, or upwards from the middle.
- On a controller, L and R nudge the table and the sticks, pressed in, zoom: the right one in, the
  left one out.
- The menus show the buttons of the controller in use (Nintendo, PlayStation or Xbox), and A/B and
  X/Y can be swapped on PC and Android.
- Rumble on controllers, as the cartridge's Rumble Pak did, on PC, Switch and Android, at three
  strengths; a phone played with the finger vibrates.
- A remastered soundtrack of 22 songs, with the original music as an option and always in classic
  mode.
- A collection of 13 backgrounds (or none) and 8 launching hands, most of them won by playing.
- A new frontend: title screen, main menu, options, Pokédex, scores, pause menu and a guide in the
  first game.
- Seven languages: English, Spanish, French, German, Italian, Brazilian Portuguese and Japanese, the
  Pokédex's entries included.

### First run

- The game asks for the language, with the system's marked, and then for the player's own ROM (the
  American cartridge, `BPPE`). It checks it and makes its data from it on the device. Each problem
  (another region, a changed or compressed file, no room) is explained, with a way on.
- The 3D Pokémon are downloaded once (`models.pack`, checked by SHA-256, resumed when
  interrupted), or copied into the data folder by hand on PC and Switch.

### Updates

- The game says when there is a newer version (it can be turned off) and, once the player agrees,
  downloads it, checks its signature and installs it: by itself on Windows, Linux and Switch,
  through the system on Android.
- The first time it starts in a newer version, a small window says what has changed, in the game's
  language. It can be read again in Options, Game.

### Platforms and builds

- Windows: a ZIP for Windows 10 or later, cross-built with MinGW-w64.
- Linux: an AppImage for any x86-64 Linux with glibc 2.35 or later, reproducible byte for byte.
- Android: an APK for Android 8.0 or later.
- Switch: an NRO for the homebrew menu.
- The decompilation is fetched at a pinned commit and patched (`upstream.lock`,
  `patches/pokepinballrs/`); `switch_port/scripts/check.sh` checks every change, frame by
  frame, against recorded games of the original logic.
