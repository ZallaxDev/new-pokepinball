# iPhone and iPad

The same code as the other platforms, with a layer of its own in place of SDL2: the few calls of SDL
that the port uses, on UIKit, OpenGL ES 3.0, AVAudioEngine, GameController and Core Haptics. It needs
iOS 17, and asks for the player's ROM like the rest.

How to build it: [docs/BUILDING.md](../docs/BUILDING.md), section 7. The Xcode project is made on Linux and
opened on a Mac.

| Where | What |
| :--- | :--- |
| `src/sdl_ios.m`, `include/SDL.h` | the part of SDL2 the port uses: window, touch, sound, controllers, threads |
| `src/nx_ios.m` | `nx_android.h`'s services for the iPhone: files, language, downloads, vibration |
| `src/NxFoldWatch.swift` | the fold of the iPhones that have one |
| `src/nx_loose.c`, `scripts/elf2macho.py` | the game's data, from GNU's tools to Apple's assembler |
| `scripts/build_xcode.sh`, `scripts/make_xcode.py` | the Xcode project |
| `test/nx_phone_host.c` | a phone that is not there, for the Linux build with `PHONE=1` |

In `switch_port/`:

- `NX_PHONE` is what `__ANDROID__` was where the code means "a phone"; Android defines it too (`android.mk`).
  `NX_IOS` is the iPhone alone, and `NX_ES30` OpenGL ES 3.0, the newest that Apple has.
- `scripts/shaders.py gles30` writes the shaders for ES 3.0. Without `layout(binding)` there, the samplers' slots
  are set when a program is linked (`nx_gl.c`).
- `nx_fold.c` shares out a folding screen: half folded and standing like a laptop, the table is above the fold
  and the controls below it.

## What it does not have

- **Updates.** The game does not look for new versions here: there is no package to name in `update.txt`.
- **A package.** The project is signed with the account of whoever builds it. With a free Apple account the app
  stops opening after 7 days, until it is installed again.
