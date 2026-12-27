# The game's public name, ids, version and folders: the one place they are
# written. switch_port/Makefile includes this file, android_port/app/build.gradle
# reads it, and include/nx_product.h repeats it for the C code (but for the
# version and the updates: the build makes nx_version.h of those).
# scripts/check_names.py checks that every copy agrees and that the old names
# are gone (but where the old data folders are read, to copy their saves).
#
# Values are plain text after " := ", one per line (build.gradle parses them).

# The name, everywhere it fits. Always "Poké", with the accent.
GAME_NAME := New Poké Pinball Ruby and Sapphire
# Where little fits: the Android launcher's label under the icon.
GAME_SHORT := Poké Pinball
# File and folder names: no accent, no spaces.
GAME_SLUG := new-pokepinball
GAME_AUTHOR := ZallaxDev
# The version, always three numbers, and the build's number (Android's
# versionCode): raise that one with every build given out. The title screen
# shows both.
GAME_VERSION := 2.0.1
GAME_VERSION_CODE := 4
ANDROID_ID := dev.zallax.newpokepinball
# The macOS app's bundle identifier (macos_port/Info.plist.in).
MACOS_ID := org.newpokepinball.macos
# The game's page, whose address the title menu shows beside the version.
GAME_SITE := https://newpokepinball.com
# Where its releases are: the game looks there for a newer version.
GAME_REPOSITORY := https://github.com/ZallaxDev/new-pokepinball
# The public half of the key that signs them, 64 hexadecimal digits: the game
# installs nothing that the other half has not signed. While it is "none", it
# only says that there is a newer version and opens the page above
# (public/docs/BUILDING.md says how to make the two).
GAME_UPDATE_KEY := 3cc1adc703771a24b6a1e711c72405727bc73f8cb21772a895d82a2cb9ba35d9
