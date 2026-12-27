# macOS settings for switch_port/Makefile (PLATFORM=mac), included by it: the
# desktop game (window, keyboard, controllers, options), its platform code and
# macos_port/src as an arm64 program for macOS 11 or later, built by Apple's
# clang against SDL2 (macos_port/scripts/build_sdl.sh) and OpenGL 4.1 core,
# the last one macOS has. Only ROM_DATA=import: the program carries none of the
# game.
#
#   make -C switch_port PLATFORM=mac ROM_DATA=import -j8    build/mac-import/pinballnx
#
# On macOS with GNU make 4.3 or later, and Homebrew's coreutils and gnu-sed
# first in PATH (scripts/build.sh puts them there). The tools can be given on
# the command line (CC, MAC_CC, MAC_SYSROOT, ELF_CC).
#
# Apple's linker has none of the three things the other builds use GNU ld and
# objcopy for, so this build does them otherwise ($(MACHO), which
# switch_port/Makefile tests):
#  - --wrap: the compiler renames (scripts/macho_wrap.py).
#  - game_ram.py's marks in the objects: the game's variables go to sections of
#    their own (macho_wrap.py --ram, gen_ram_symbols64.py) and a table is made
#    of them (macho_ram.py).
#  - rom_split.py's ELF output: the data is assembled as ELF (ELF_CC), split as
#    always and then converted (macho_data.py).

MAC_MIN ?= 11.0
ifneq ($(ROM_DATA),import)
$(error PLATFORM=mac is built with ROM_DATA=import only: the program carries none of the game's data)
endif

MAC_TRIPLE := arm64-apple-macos$(MAC_MIN)
MAC_CC ?= xcrun -sdk macosx clang
ifndef MAC_SYSROOT
MAC_SYSROOT := $(shell xcrun -sdk macosx --show-sdk-path 2>/dev/null)
endif
CC := $(MAC_CC) -target $(MAC_TRIPLE) $(if $(MAC_SYSROOT),-isysroot $(MAC_SYSROOT))

SDL_DIR := $(MACOS_PORT)/build/sdl
ifeq ($(wildcard $(SDL_DIR)/lib/libSDL2.a),)
$(warning no SDL2 in $(SDL_DIR): run macos_port/scripts/build_sdl.sh)
endif

MACHO := 1
# The game's data only: no code, and nothing of a Linux system is needed.
ELF_CC ?= xcrun clang --target=aarch64-linux-gnu
DATA_CC = $(ELF_CC)
ARCH :=
PIC :=
# (No chained fixups: the music's byte streams hold unaligned pointers, which
# only the classic rebases take, and check_macho.py reads those.)
LDFLAGS := -g -Wl,-no_fixup_chains

# As for Android: clang knows no -fpermissive, and the decomp's old C needs
# these left as warnings; two clang-only warnings about idioms used on purpose.
GAME_CFLAGS_EXTRA := -Wno-error=int-conversion -Wno-error=incompatible-pointer-types \
	-Wno-error=implicit-int -Wno-error=return-type
WARN_EXTRA := -Wno-missing-field-initializers -Wno-string-concatenation
# (Homebrew's libpng, for the terrain's packer, a program of the build machine.)
TERRAIN_LIBS = $(shell pkg-config --cflags --libs libpng 2>/dev/null || echo -lpng) -lm

# The decomp's include/global.h takes __APPLE__ for an IDE and turns _() and
# INCBIN into nothing before preproc sees them: the game would build with its
# texts and pictures empty. The units compiled with the decomp's headers take
# this first: the C library's headers they include (bridge/'s too, with
# NX_MACOS_BRIDGE), then __APPLE__ out of sight.
GAME_PRELUDE = $(BUILD)/prelude.h
GAME_PRELUDE_FLAGS = -include $(GAME_PRELUDE)
BRIDGE_FLAGS := -DNX_MACOS_BRIDGE

$(BUILD)/prelude.h: $(MACOS_PORT)/macos.mk
	@mkdir -p $(dir $@)
	printf '%s\n' '/* Made by macos_port/macos.mk. */' '#include <stddef.h>' '#include <stdint.h>' \
		'#include <string.h>' '#ifdef NX_MACOS_BRIDGE' '#include <setjmp.h>' '#include <stdio.h>' \
		'#include <stdlib.h>' '#include <time.h>' '#endif' '#undef __APPLE__' > $@

# --wrap (macho_wrap.py): the units compiled from their source take a header...
WRAP_H = $(BUILD)/wrap.h
WRAP_FLAGS = -include $(WRAP_H)
# ...and the game's, after preproc (run from ROOT), take it with their own
# definitions left alone, and their variables in the game's sections.
GAME_FILTER = python3 macos_port/scripts/macho_wrap.py --wrap "$(WRAPPED)" --prefix _ --ram |
RAM_SYNTAX := macho

$(BUILD)/extra/%.m.o: $(ROOT)/%.m Makefile $(BUILD)/wrap.h
	@mkdir -p $(dir $@)
	$(CC) $(PLATFORM_CPPFLAGS) $(CFLAGS) $(OPT_CFLAGS) $(WARN) $(WRAP_FLAGS) -fobjc-arc -MMD -MP -c $< -o $@

# NX_GL41: the GL backend on OpenGL 4.1 core.
PLATFORM_DEFS := -DNX_MACOS -DNX_GL41
# (deps/khronos: GL/glcorearb.h, which Apple's SDK has none of.)
SDL_CFLAGS := -I$(SDL_DIR)/include/SDL2 -I$(SDL_DIR)/include -I$(MACOS_PORT)/include -isystem $(MACOS_PORT)/deps/khronos
# No SDL2main: macOS needs none. The frameworks are the ones SDL 2.32.10's
# static library asks for (its CMakeLists.txt; the weak ones are newer than
# macOS 11's oldest Macs or unused), and CoreFoundation for mGBA's config.c,
# which asks for the app's bundle. No OpenGL framework: SDL loads it itself.
SDL_LIBS := $(SDL_DIR)/lib/libSDL2.a
MAC_FRAMEWORKS := Cocoa Carbon IOKit ForceFeedback CoreAudio AudioToolbox AVFoundation CoreVideo CoreGraphics \
	Foundation CoreFoundation
MAC_WEAK_FRAMEWORKS := GameController CoreHaptics Metal QuartzCore
LIBS := $(SDL_LIBS) -lz -lm -liconv -lobjc $(MAC_FRAMEWORKS:%=-framework %) \
	$(MAC_WEAK_FRAMEWORKS:%=-weak_framework %)
# (The SDK's libcurl: src/nx_http.c.)
CURL_LIBS := -lcurl
TARGET := $(BUILD)/pinballnx
LINK_FLAGS = -Wl,-map,$(BUILD)/pinballnx.map -Wl,-dead_strip

SHADER_LANG := gl41
GFX_EXCLUDE := src/nx_gfx_dk.c

# The files the .app carries.
BUNDLE_DIR := $(MACOS_PORT)/build/assets$(IMPORT:%=-%)
EXTRA_PLATFORM_OBJC_SRCS := $(wildcard $(MACOS_PORT)/src/*.m)
