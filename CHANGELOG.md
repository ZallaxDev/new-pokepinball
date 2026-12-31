# Changelog

All notable changes for players and for people building the project. Contributors are credited
on the change they made.

## Unreleased

### Added

- **Extras**, a new row on the title menu, with two pages:
  - **e-Reader**: the original's five cards, swiped through a card reader. Special Guests, Ruins, DX Mode and
    Encounter Rate UP are on in every new game on Ruby and Sapphire, one at a time, until turned off or the
    game is closed; Bonus Stage opens the bonus stages' own menu. DX Mode and the Ruins set no high score, as
    in the original.
  - **Cheats**: endless balls, the ball saver always on, always a Master Ball, Pikachu always charged, endless
    coins, a stopped timer, the bonus multiplier at 99 and a bonus stage after each catch. A game that had one
    on sets no high score, also when it is saved and gone on with. The Pokémon caught still count. On Red and
    Blue: the first three; not in their classic mode.

## 2.0.3 — December 2026

### Added

- macOS and iOS: the game looks for a newer version at each start, as on the other systems, and says so
  on the title menu. It does not replace itself there: it opens the releases page, and you download the new
  one and install it over the one you have. **Options > Game** turns it off. 2.0.2 cannot say it: get this
  version by hand.

### Changed

- Red and Blue: the evolution choice opens on the cabinet's own screen, as on Ruby and Sapphire since
  2.0.2. It opened over the table.

### Fixed

- Sapphire: when the slot gave the evolution mode, the choice of who evolves never appeared nor took a
  button, and the game could not go on (since 2.0.2). Reported by a player.
- With a finger, who evolves is the card you chose, on every table. When the slot gave the evolution, or had
  been used before in that game, the card touched was not taken: the first one evolved. In classic mode the
  buttons of the slot's evolution show too.

## 2.0.2 — December 2026

### Added

- The shop and the evolution choice open on the cabinet's own screen: the camera flies up from the
  table to it, it comes on, and back when you are done. The shop's cards show the Pokémon that comes,
  posed as on the card that says it is caught, before paintings of its places, or the ball; with the
  original sprites, their original pictures. With "Live cabinet screen" off in the Room options they
  open over the table as before, with the same cards. By @AvgBlue (pull request #6).
- With a finger, the buttons of the shop and the evolution choice (Buy, Leave) float over the picture
  below the cabinet's screen, large enough for a thumb, upright too. By @AvgBlue (pull request #6).
  On an upright screen, fewer and larger cards fill the cabinet's, with larger letters.
- The ROMs can be chosen inside a `.zip`, without unpacking them first. By @Aljenci (pull request #3).
- iOS: iPhone and iPad, with iOS 17 or later. It fills the folding iPhone's inner screen, and half folded
  the table is above and the controls below. The IPA is not signed: whoever installs it signs it with their
  own Apple account ([how](docs/INSTALL.md#ios-iphone-and-ipad)). It does not look for new versions. By
  @appgamerside (pull request #4).
- The IPA can also be made by yourself, on a Mac or by a GitHub Actions workflow
  ([how](ios_port/README.md#an-unsigned-ipa-with-github-actions)). By @Kristianesp (pull request #9).
- macOS: the desktop game as an app for Apple Silicon (macOS 11 or later). The disk image is not notarized
  ([how to open it](docs/INSTALL.md#macos)), and the game does not look for new versions. By @Kristianesp
  (pull request #8).

### Changed

- Red and Blue: with "Classic soundtrack" on, the music is the Game Boy Color game's own, played from
  your ROM, on the tables, their bonus boards and where the table is chosen. It was Ruby and Sapphire's.
- Red and Blue: the row of the score no longer counts coins, which have no use on these tables, and the
  slot gives none: there are prizes of the old game's slot in their place.
- Red and Blue: a side lane counts from its lower end to its upper one wherever the ball goes in between,
  as in the old game. Passing by an inlane or the top of the other lane lost it.
- Red and Blue: the slot's prize that guards both outlanes brings Pichu, as its card says, and it walks in
  to its place as on Ruby and Sapphire. It was a second Pikachu, there at once.

### Fixed

- Red and Blue: when a travel starts, the picture, the message and the arrows say which of the two sides
  counts, the one of the Pokémon that called it. They pointed at both, though only one ever did.
- Android 11 and later: the system's bars no longer stay over the picture on coming back to the game
  from another app. By @artemnovichkov (pull request #1).

## 2.0.1 — December 2026

### Fixed

- Android: 2.0.0 did not open on some phones ("platform initialization failed"): their graphics driver
  refused a shader of classic mode's new backgrounds. Installing this version over it is enough;
  saves and settings are kept.
- A driver that refuses one of classic mode's backgrounds or filters no longer keeps the game from
  opening: it goes without them.

## 2.0.0 — December 2026

The two tables of *Pokémon Pinball* for Game Boy Color, Red and Blue, join Ruby and Sapphire. They
come from the player's own ROM of that game (the American version, `VPHE`), as Ruby and Sapphire do
from theirs; without it, the rest of the game is as it was.

### The Red and Blue tables

- **Remastered**: both tables on Ruby and Sapphire's engine and physics, in 3D and with new art, with
  the old game's walls, targets, areas and Pokémon. Their bonus boards are remade too: Diglett,
  Gengar and Mewtwo from Red; Meowth, Seel and Mewtwo from Blue.
- Where the two games differ, the rules of these tables are mostly the old one's: what counts as a hit,
  what starts travel and evolution, the wild Pokémon of each area, where an evolution's items lie, the
  ball's upgrades, and the goals and times of the bonus boards.
- On the bonus boards the blows, the coins and the Pokémon sound as in the old game, from the ROM.
- **Classic**: the original game's tables just as they were, played by their own ROM on mGBA's Game
  Boy core, with their own saved games and scores.
- The 151 Pokémon to catch, in 3D. The 103 that Ruby and Sapphire lack have their cries from the ROM.
- A second collection in the Pokédex, for Red and Blue, which also reads what was caught in the
  classic tables.
- Remastered songs of their own. The original music goes on being heard in classic mode.
- Saved games and high scores for each table, kept apart from Ruby and Sapphire's.

### Adding them

- The game asks once, on its first run, whether the player has that ROM too, and it can be passed
  over. It can be added later from the Red and Blue page, where the table is chosen, or in Options.
- The 3D Pokémon that only these tables use are a second download (`models-gb.pack`), offered only to
  those who add the ROM.

### Changed

- Classic mode, on every table: new backgrounds around the picture (Poké Balls, the table blurred, a
  plain colour or black) and filters over the original's pixels (a portable's screen grid, a
  television's lines or smoothing).
- On PC, Escape goes back in the menus, opens and closes the pause in a game, and asks before closing
  the program. It used to close it at once.
- START pauses the game during the questions on the table too.

### Fixed

- The saved game is no longer lost if the power fails while it is being written, and with a full
  disk the last good one is kept and the write is tried again.
- Android: vibration on phones and consoles where nothing was felt, with the finger or a controller.
- The button that answers a question on the table, or closes the pause, no longer moves the flippers
  or nudges the table as well.
- Ruby: Sharpedo swallows the ball and spits it out; the ball used to vanish under its mouth.
- The flash and the stars of the area roulette lie on the table's display.
- The white border of the title's logo is whole at its left side.
- The credits say whose the 3D models are when their files name no author.
- The final score on the game over screen is the score: over 16.7 million it could be shown a
  little off (999,999,999,999 as 999,999,995,904), beside the right one in the high scores.

### Building

- The game can be built from this repository again. In 1.0.0 `upstream_bootstrap.py` left out the
  notices that the credits screen is made from, and the build stopped at `NOTICE.md`.
- mGBA's Game Boy core (0.10.5, MPL-2.0) is in `switch_port/third_party/mgba/`, only the files it
  needs.
- `gbrom=FILE` adds the Game Boy ROM from the command line.

## 1.0.0 — December 2026

[Download](../../releases/tag/v1.0.0)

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
