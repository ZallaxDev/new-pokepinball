# New Poké Pinball Ruby and Sapphire (product.mk) for Nintendo Switch, and its
# Linux test build (same game and platform code on a desktop, SDL2), Windows,
# the Linux AppImage, Android and macOS.
#
# Run after the root Makefile has generated the game's assets (`make compare`
# or `make`, in switch_port/docker/dk.sh), and with tools/preproc built.
#
#   switch_port/docker/dk.sh 'make -C switch_port -j16'    new-pokepinball.nro (Switch)
#   make -C switch_port PLATFORM=host -j16                  build/host/pinballnx (Linux, on the host)
#   switch_port/docker/dk.sh 'make -C switch_port PLATFORM=win -j16 zip'
#                                                           build/win/new-pokepinball-windows-private.zip (windows.mk)
#   PINBALLNX_IMAGE=pinballnx-linux switch_port/docker/dk.sh 'make -C switch_port PLATFORM=linux -j16 appimage'
#                                                           build/linux/new-pokepinball-linux-x86_64-private.AppImage (linux.mk)
#   make -C switch_port PLATFORM=mac ROM_DATA=import -j8    build/mac-import/pinballnx (on macOS, macos_port/macos.mk)
#
# PLATFORM=host also needs SDL2 development files on the host.
#
# ROM_DATA=embed (the default) links the game's data into the program, for our
# own use. ROM_DATA=import makes a build that carries none of it, in a folder
# of its own (build/host-import, new-pokepinball-import.nro): it fills its data from
# the player's ROM on the first run (src/nx_rom.c, rom=PATH).

.SUFFIXES:
SHELL := bash
.SHELLFLAGS := -o pipefail -c
.DEFAULT_GOAL := all

include product.mk

PLATFORM ?= nx
ROM_DATA ?= embed
ifeq ($(filter embed import,$(ROM_DATA)),)
$(error ROM_DATA must be embed or import)
endif
IMPORT := $(filter import,$(ROM_DATA))
ROOT := ..
# (The public repository has no decompilation beside switch_port/: there the
# bootstrap makes one, with switch_port/ copied in, and the build runs in it.)
ifeq ($(wildcard $(ROOT)/src/main.c),)
$(error no decompilation in $(abspath $(ROOT)): run switch_port/scripts/upstream_bootstrap.py, then build in build/upstream/switch_port)
endif
# ONLINE=1 adds the module in online/, which only the official packages have
# (its other values are in online/online.mk). Built in a folder of its own.
ONLINE ?=
ONLINE_SUFFIX := $(if $(ONLINE),-online$(patsubst %,-%,$(filter-out 1,$(ONLINE))))
ifneq ($(ONLINE),)
ifeq ($(wildcard online/online.mk),)
$(error ONLINE=1 needs switch_port/online/, which this tree does not have)
endif
endif
BUILD := build/$(PLATFORM)$(IMPORT:%=-%)$(ONLINE_SUFFIX)$(if $(PHONE),-phone)$(if $(GL41),-gl41)
# 1 for a Mach-O program (macos_port/macos.mk).
MACHO :=

ifeq ($(PLATFORM),host)
CC := gcc
OBJCOPY := objcopy
ARCH :=
PLATFORM_DEFS :=
SDL_CFLAGS := $(shell pkg-config --cflags sdl2)
SDL_LIBS := $(shell pkg-config --libs sdl2)
# The program above 4 GB, as Android and the Switch load theirs: an address kept
# in 32 bits then fails here too, and the checks see it.
LDFLAGS := -pie -g $(ASAN)
LIBS := $(SDL_LIBS) -lz -lm
CURL_LIBS = $(shell pkg-config --libs libcurl)
TARGET := $(BUILD)/pinballnx
# The renderer's backend (nx_gfx.h): OpenGL 4.3, shaders as GLSL text.
SHADER_LANG := gl
GFX_EXCLUDE := src/nx_gfx_dk.c
# PHONE=1 (a test of the iPhone's build): OpenGL ES 3.0 and a phone's
# screens and touch, with ios_port/test standing for the phone.
ifneq ($(PHONE),)
SHADER_LANG := gles30
PLATFORM_DEFS += -DNX_GLES -DNX_ES30 -DNX_PHONE -DNX_PHONE_HOST
SDL_CFLAGS += -I$(ROOT)/android_port/include
EXTRA_PLATFORM_SRCS := $(ROOT)/ios_port/test/nx_phone_host.c
endif
# GL41=1 (a test of the Mac's renderer): OpenGL 4.1 core.
ifneq ($(GL41),)
SHADER_LANG := gl41
PLATFORM_DEFS += -DNX_GL41
endif
PIC := -fPIE
# x86-64 compilers may assume large extern arrays are 16-byte aligned.
DATA64_ARRAY_ALIGN := $(if $(filter x86_64,$(shell uname -m)),16)
else ifeq ($(PLATFORM),nx)
DEVKITPRO ?= /opt/devkitpro
DEVKITA64 ?= $(DEVKITPRO)/devkitA64
LIBNX := $(DEVKITPRO)/libnx
PORTLIBS := $(DEVKITPRO)/portlibs/switch
CC := $(DEVKITA64)/bin/aarch64-none-elf-gcc
OBJCOPY := $(DEVKITA64)/bin/aarch64-none-elf-objcopy
PKGCONF := $(PORTLIBS)/bin/aarch64-none-elf-pkg-config
ARCH := -march=armv8-a+crc+crypto -mtune=cortex-a57 -mtp=soft
PLATFORM_DEFS := -D__SWITCH__
SDL_CFLAGS := $(shell $(PKGCONF) --cflags sdl2 2>/dev/null) -I$(LIBNX)/include
SDL_LIBS := $(shell $(PKGCONF) --libs sdl2 2>/dev/null)
LDFLAGS := -specs=$(LIBNX)/switch.specs $(ARCH) -g -L$(LIBNX)/lib -L$(PORTLIBS)/lib
LIBS := $(SDL_LIBS) -ldeko3d -lnx -lz -lm
CURL_LIBS := -lcurl -lz -lnx
TARGET := $(BUILD)/pinballnx.elf
# The renderer's backend (nx_gfx.h): deko3d, shaders precompiled by uam.
SHADER_LANG := dk
GFX_EXCLUDE := src/nx_gfx_gl.c src/nx_gl.c
UAM := $(DEVKITPRO)/tools/bin/uam
PIC := -fPIE
# The home menu's title: the whole name fits (hbmenu cuts what does not).
APP_TITLE := $(GAME_NAME)
APP_AUTHOR := $(GAME_AUTHOR)
APP_VERSION := $(GAME_VERSION)
NRO := $(GAME_SLUG)$(IMPORT:%=-%)$(ONLINE_SUFFIX).nro
else ifeq ($(PLATFORM),android)
# Android (android_port/): the game as libmain.so for SDL2's Java activity,
# OpenGL ES 3.1+ (the GL backend, shaders as GLSL ES text). One ABI per run;
# android_port/scripts/build.sh runs it per ABI and packs the APK.
ANDROID_PORT := $(ROOT)/android_port
include $(ANDROID_PORT)/android.mk
else ifeq ($(PLATFORM),mac)
# macOS (macos_port/): the desktop game as an arm64 program, linked by Apple's
# ld (see macos.mk).
MACOS_PORT := $(ROOT)/macos_port
include $(MACOS_PORT)/macos.mk
else ifeq ($(PLATFORM),win)
include windows.mk
else ifeq ($(PLATFORM),linux)
include linux.mk
else
$(error PLATFORM must be nx, host, android, mac, win or linux)
endif

# How the platform compiles the game, links, and so on, where it does not say
# (macos.mk does: Apple's linker has not what GNU ld has).
GAME_CC ?= $(CC)
GAME_FILTER ?=
DATA_CC ?= $(CC) $(ARCH)
LINK_FLAGS ?= -Wl,-Map,$(BUILD)/pinballnx.map -Wl,--gc-sections
TERRAIN_LIBS ?= -lpng -lm
WRAP_H ?=
WRAP_FLAGS ?=
RAM_SYNTAX ?=
WRAP_OWN ?=
GAME_PRELUDE ?=
GAME_PRELUDE_FLAGS ?=
BRIDGE_FLAGS ?=

# The sandbox pass (bridge/nx_board_bridge.c) drops the sounds it would start.
SOUND_WRAPPED := m4aSongNumStart m4aSongNumStartOrChange m4aSongNumStartOrContinue m4aSongNumStop \
	m4aSongNumContinue m4aMPlayAllStop m4aMPlayAllContinue m4aMPlayStop m4aMPlayContinue m4aMPlayFadeOut \
	m4aMPlayFadeOutTemporarily m4aMPlayFadeIn m4aMPlayImmInit m4aMPlayTempoControl m4aMPlayVolumeControl \
	m4aMPlayPitchControl m4aMPlayPanpotControl MPlayStart MPlayContinue MPlayFadeOut SetPokemonCryTone
# Rumble too; and the main boards' BG drawing, which the BG camera sweep
# (same file) runs again before each call.
SOUND_WRAPPED += PlayRumble
# bridge/nx_intro_ref.c sees which sprite groups the intro draws.
WRAPPED := $(SOUND_WRAPPED) UpdateRubyBoardAnimations UpdateSapphireBoardAnimations LoadSpriteSets
# (Apple's ld has no --wrap: there the compiler renames, macos_port/scripts/macho_wrap.py.)
ifneq ($(MACHO),1)
LDFLAGS += $(foreach f,$(WRAPPED),-Wl,--wrap=$(f))
endif

PLATFORM_DEFS += $(if $(IMPORT),-DROM_IMPORT)
# The remastered songs' decoder (src/nx_music.c): libvorbisfile where the
# platform has it (the PC's, the Switch's portlibs); stb_vorbis, kept in
# third_party/, where a program carries its own (Windows, the AppImage,
# Android, macOS). MUSIC_DECODER=stb tries that one on the PC. A build without a
# decoder plays the original music, and carries no music.pack.
ifeq ($(MUSIC_DECODER),)
ifeq ($(PLATFORM),host)
MUSIC_LIBS := $(shell pkg-config --libs vorbisfile 2>/dev/null)
else ifeq ($(PLATFORM),nx)
MUSIC_LIBS := $(shell $(PKGCONF) --libs vorbisfile 2>/dev/null)
endif
ifneq ($(MUSIC_LIBS),)
MUSIC_DECODER := vorbisfile
else ifneq ($(filter win linux android mac,$(PLATFORM)),)
MUSIC_DECODER := stb
endif
endif
ifeq ($(MUSIC_DECODER),vorbisfile)
MUSIC_LIBS ?= $(shell pkg-config --libs vorbisfile 2>/dev/null)
PLATFORM_DEFS += -DNX_MUSIC_VORBISFILE
LIBS := $(MUSIC_LIBS) $(LIBS)
else ifeq ($(MUSIC_DECODER),stb)
# A system header to the compiler: its own warnings are not this port's.
PLATFORM_DEFS += -DNX_MUSIC_STB -isystem third_party/stb_vorbis
endif
# To download the models (nx_http.c; Android and Windows have their own).
ifneq ($(IMPORT),)
LIBS += $(CURL_LIBS)
endif

CFLAGS := $(ARCH) $(PIC) -O2 -g -std=gnu11 -ffunction-sections -fdata-sections
OPT_CFLAGS := -O3 -fno-math-errno -fno-trapping-math
WARN := -Wall -Wextra -Werror $(WARN_EXTRA)

# The 3D tables' data (3ds_port/tools/board generators; the Blender model of a
# board from scripts/model.sh, on the host).
TABLES := ruby sapphire dusclops kecleon kyogre groudon rayquaza spheal
TABLE_DIR := build/tables
TABLE_HEADERS := $(foreach t,$(TABLES),$(TABLE_DIR)/$(t)_table.h) $(TABLE_DIR)/ruby_geometry.h
BOARD_TOOLS := $(ROOT)/3ds_port/tools/board
COLLISION := $(ROOT)/data/board_data/collision

# Platform code: SDL/libnx, never the game's headers.
PLATFORM_CPPFLAGS := $(PLATFORM_DEFS) -Iinclude -I$(TABLE_DIR) -I$(BUILD) $(SDL_CFLAGS)

# Game code (and the bridge): the decomp's headers with the hardware replaced.
GAME_CPPFLAGS := -std=gnu11 -DPORTABLE -DPLATFORM_SWITCH $(PLATFORM_DEFS) \
	-iquote $(ROOT)/include -iquote $(ROOT)/include/platform -iquote include $(GAME_PRELUDE_FLAGS)
# Decomp code predates these warnings; platform code stays -Werror. agbcc's
# char is signed (aarch64's is not by default), and its numbers wrap when they
# overflow (Random counts on it).
# A function that a file calls without its declaration is refused (here, and by
# Android's clang): it is taken to give an int, and an address loses its upper
# half (a game over on Red or Blue ended the program on a phone, 2026-12-26).
GAME_LENIENT := $(if $(filter host,$(PLATFORM)),-Wno-error=int-conversion -Wno-error=incompatible-pointer-types,-fpermissive)
GAME_CFLAGS := $(CFLAGS) $(if $(filter android mac,$(PLATFORM)),,$(GAME_LENIENT)) -fsigned-char -fwrapv -fno-strict-aliasing -w \
	$(GAME_CFLAGS_EXTRA)

# ── Sources ──────────────────────────────────────────────────────────────

# (nx_rom*.c: reading the player's ROM, nx_models_get.c and the next three:
# getting the models; fe_language.c, fe_rom.c, fe_step.c: the first run's screens; for ROM_DATA=import.
# fe_step.c, their card, also for a build with screens of its own.)
PLATFORM_SRCS := $(filter-out $(GFX_EXCLUDE) $(if $(IMPORT),,src/nx_rom% src/nx_models_get.c src/nx_http.c src/nx_http_win.c src/nx_fetch.c src/nx_sha256.c src/nx_ed25519.c src/nx_update.c src/nx_update_install.c src/fe_models.c src/fe_language.c src/fe_update.c),$(wildcard src/*.c))
# Platform code kept in another port's folder (android_port/src).
EXTRA_PLATFORM_SRCS ?=
# (Objective-C, macOS's: NAME.m.o, so that a NAME.c beside it keeps NAME.o.)
EXTRA_PLATFORM_OBJC_SRCS ?=
EXTRA_BRIDGE_SRCS ?=
ifneq ($(ONLINE),)
include online/online.mk
endif
BRIDGE_SRCS := $(filter-out $(if $(IMPORT),,bridge/nx_rom%),$(wildcard bridge/*.c))
# m4a.c/m4a_tables.c are replaced by the C sound engine in src/platform.
GAME_SRCS := $(filter-out $(ROOT)/src/m4a.c $(ROOT)/src/m4a_tables.c,$(wildcard $(ROOT)/src/*.c))
PORTABLE_SRCS := $(wildcard $(ROOT)/src/platform/*.c)
DATA_SRCS := $(wildcard $(ROOT)/data/*.s)

PLATFORM_OBJS := $(patsubst src/%.c,$(BUILD)/platform/%.o,$(PLATFORM_SRCS)) \
	$(patsubst $(ROOT)/%.c,$(BUILD)/extra/%.o,$(EXTRA_PLATFORM_SRCS)) \
	$(patsubst $(ROOT)/%.m,$(BUILD)/extra/%.m.o,$(EXTRA_PLATFORM_OBJC_SRCS))
BRIDGE_OBJS := $(patsubst bridge/%.c,$(BUILD)/bridge/%.o,$(BRIDGE_SRCS)) \
	$(patsubst $(ROOT)/%.c,$(BUILD)/extra_bridge/%.o,$(EXTRA_BRIDGE_SRCS))
GAME_OBJS := $(patsubst $(ROOT)/src/%.c,$(BUILD)/game/%.o,$(GAME_SRCS) $(PORTABLE_SRCS))
DATA_OBJS := $(patsubst $(ROOT)/data/%.s,$(BUILD)/data/%.o,$(DATA_SRCS))
SHADER_OBJ := $(BUILD)/platform/nx_shaders_$(SHADER_LANG).o
ART_OBJ := $(BUILD)/platform/fe_art.o
TEXT_OBJ := $(BUILD)/platform/fe_text_tables.o
CREDITS_OBJ := $(BUILD)/platform/fe_credits_data.o
NEWS_OBJ := $(BUILD)/platform/fe_news_data.o
OBJS := $(PLATFORM_OBJS) $(SHADER_OBJ) $(ART_OBJ) $(TEXT_OBJ) $(CREDITS_OBJ) $(NEWS_OBJ) $(BRIDGE_OBJS) $(GAME_OBJS) $(DATA_OBJS) $(BUILD)/ram_bss.o
# (Windows: its manifest, windows.mk.)
OBJS += $(WIN_RES)
include gameboy.mk
OBJS += $(GAMEBOY_OBJS)

# ── The game's data taken out (ROM_DATA=import) ─────────────────────────
# Every object that holds the game's data is linked as scripts/rom_split.py
# leaves it, its bytes out and a recipe beside it. It compares each one with
# the GBA build's: that build has to be there, and to match.
ifneq ($(IMPORT),)
ROM_SPLIT := $(patsubst $(ROOT)/data/%.s,data/%,$(DATA_SRCS)) src/data src/m4a_tables
ROM_SPLIT_OBJS := $(patsubst %,$(BUILD)/rom/%.o,$(ROM_SPLIT)) $(patsubst %,$(BUILD)/rom/%_recipe.o,$(ROM_SPLIT))
# (C that is data: its object of the build, and it is the GBA's src/NAME.o.)
ROM_SPLIT_C := $(BUILD)/game/data.o $(BUILD)/game/platform/m4a_tables.o
OBJS := $(filter-out $(DATA_OBJS) $(ROM_SPLIT_C),$(OBJS)) $(ROM_SPLIT_OBJS)
# The import plays the game to take pictures of it, and then puts its memory
# back: its objects marked so that the memory can be found (scripts/game_ram.py;
# a Mach-O build finds it by the sections it compiles the variables into).
RAM_OBJS := $(filter-out $(ROM_SPLIT_C),$(GAME_OBJS)) $(BUILD)/ram_bss.o
ifeq ($(MACHO),1)
# (The data split as ELF, then converted: macos_port/scripts/macho_data.py.)
MACHO_SPLIT_OBJS := $(patsubst $(BUILD)/%,$(BUILD)/macho/%,$(ROM_SPLIT_OBJS))
OBJS := $(filter-out $(ROM_SPLIT_OBJS),$(OBJS)) $(MACHO_SPLIT_OBJS) $(BUILD)/ram/table.o
.SECONDARY: $(ROM_SPLIT_OBJS) $(MACHO_SPLIT_OBJS:.o=.s)
else
OBJS := $(filter-out $(RAM_OBJS),$(OBJS)) $(patsubst $(BUILD)/%,$(BUILD)/ram/%,$(RAM_OBJS)) $(BUILD)/ram/table.o
endif
.SECONDARY: $(DATA_OBJS) $(ROM_SPLIT_C) $(patsubst %,$(BUILD)/rom/%_recipe.s,$(ROM_SPLIT))
endif

# ── The intro's pictures (tools/intro_pack) ─────────────────────────────
# Recorded from the ROM in libmgba and smoothed, into one file the build
# carries: next to the binary (host) or in the NRO's RomFS (romfs:/). It is
# the ROM's art converted: it stays under build/, never in git. libmgba is in
# the Docker image; on a host without it the pack is made there (dk.sh).
ROM := $(ROOT)/pokepinballrs.gba
# Where the build puts the files it carries: next to the binary (host), the
# NRO's RomFS (nx), the APK's assets (android: BUNDLE_DIR from android.mk).
BUNDLE_DIR ?= $(if $(filter nx,$(PLATFORM)),$(BUILD)/romfs,$(BUILD))
INTRO_PACK := build/intro/intro.pack
INTRO_PACK_TOOL := build/intro/intro_pack
INTRO_PACK_DEPS := tools/intro_pack/intro_pack.c tools/intro_pack/names.txt src/fe_smooth.c include/fe_smooth.h
HAVE_MGBA := $(wildcard /usr/include/mgba/core/core.h)

.PHONY: intro-pack
intro-pack: $(INTRO_PACK)

ifneq ($(HAVE_MGBA),)
$(INTRO_PACK_TOOL): tools/intro_pack/intro_pack.c src/fe_smooth.c include/fe_smooth.h
	@mkdir -p $(dir $@)
	gcc -O2 -Wall -Wextra -Werror -Iinclude -o $@ tools/intro_pack/intro_pack.c src/fe_smooth.c -lmgba

$(INTRO_PACK): $(INTRO_PACK_TOOL) tools/intro_pack/names.txt $(ROM)
	$(INTRO_PACK_TOOL) $(ROM) tools/intro_pack/names.txt $@
else
$(INTRO_PACK): $(INTRO_PACK_DEPS) $(ROM)
	docker/dk.sh 'make -C switch_port intro-pack'
endif

ifneq ($(IMPORT),)
BUNDLED_PACK := # made on the device
else ifneq ($(wildcard $(ROM)),)
BUNDLED_PACK := $(BUNDLE_DIR)/intro.pack
$(BUNDLED_PACK): $(INTRO_PACK)
	@mkdir -p $(dir $@)
	cp $< $@
else
BUNDLED_PACK :=
$(warning $(ROM) not built: the intro will show its drawn art only (build the ROM with make, then this again))
endif

# ── The menus' pictures (fe_menu.c) ─────────────────────────────────────
# menu.pack: art/menu/png (logo layers, outline, shadow, pokeball: made by hand
# with scripts/menu_art.py, kept in git) with their mipmaps, premultiplied.
# boards.pack: the two boards as the port draws them and as a classic game has
# them, for the field select cards: taken by running the host build headless
# (scripts/menu_boards.sh);
# the NX build carries the host build's if there is one, else the cards
# show the boards' colours.
MENU_PACK := $(BUNDLE_DIR)/menu.pack
$(MENU_PACK): $(wildcard art/menu/png/*) scripts/menu_pack.py
	@mkdir -p $(dir $@)
	python3 scripts/menu_pack.py $@ art/menu/png

# sfx.pack: the frontend's button and transition sounds (art/sfx/*.wav,
# rendered with Lumina SFX: art/sfx/README.md), for nx_sfx.c.
SFX_PACK := $(BUNDLE_DIR)/sfx.pack
$(SFX_PACK): $(wildcard art/sfx/*.wav) scripts/sfx_pack.py
	@mkdir -p $(dir $@)
	python3 scripts/sfx_pack.py $@ art/sfx

# music.pack: the remastered songs (assets/music: MUSIC.md), each with its
# loop and level, the same for every platform (scripts/music_pack.py; ffmpeg
# turns a song not given as Ogg Vorbis into one, kept in build/music). Made by
# the host build; the others, made in Docker, carry the host's (build host
# first when a song changed). MUSIC_DIR: another folder, for a test.
MUSIC_DIR ?= assets/music
MUSIC_FILE := build/music/music.pack
# The folder and its songs' names, rewritten only when they change: a song taken
# away, or another MUSIC_DIR, makes the pack again.
MUSIC_LIST := build/music/sources.txt
MUSIC_NAMES := $(MUSIC_DIR) $(sort $(notdir $(wildcard $(addprefix $(MUSIC_DIR)/*.,flac wav ogg))))
ifneq ($(strip $(MUSIC_NAMES)),$(strip $(shell cat $(MUSIC_LIST) 2>/dev/null)))
$(shell mkdir -p build/music && echo '$(MUSIC_NAMES)' > $(MUSIC_LIST))
endif
$(MUSIC_FILE): scripts/music_pack.py scripts/music_loop.py include/nx_gb_songs.h $(MUSIC_LIST) $(wildcard $(MUSIC_DIR)/*)
	@mkdir -p $(dir $@)
	python3 scripts/music_pack.py $@ $(MUSIC_DIR)
MUSIC_PACK := $(if $(MUSIC_DECODER),$(BUNDLE_DIR)/music.pack)
ifneq ($(MUSIC_PACK),)
$(MUSIC_PACK): $(MUSIC_FILE)
	@mkdir -p $(dir $@)
	cp $< $@
endif
.PHONY: music
music: $(MUSIC_FILE)

# models.pack: the 3D Pokémon in one file, the same for every platform, with
# nothing of the ROM in it (scripts/models_pack.py says what is there); and
# models-gb.pack, those that only the Game Boy's tables use, for who has their
# ROM: what goes in it is GB_PACK_ENTRIES, below. Each
# entry is made by its script into build/models, from the model as it comes
# and what we say of it (assets/*/NAME.json), so that only what changed is
# made again. The normal build carries it; the public one (ROM_DATA=import)
# does not: the game gets it on its first run (models.lock says from where and
# which one, src/nx_models_get.c).
MODELS_DIR := build/models
MODELS_FILE := $(MODELS_DIR)/models.pack
MODELS_GB_FILE := $(MODELS_DIR)/models-gb.pack

# Always on the main boards, and their sheet.
SET_SRCS := $(patsubst %,assets/%.glb,chinchou lotad gulpin sharpedo chikorita makuhita nuzleaf pikachu pichu spoink \
	cyndaquil zigzagoon torchic treecko wailmer poochyena silcoon cascoon)
SET_NAMES := sheet pond.lite sharpedo.lite pond $(filter-out chinchou,$(patsubst assets/%.glb,%,$(SET_SRCS)))
$(MODELS_DIR)/table/made: scripts/ruby_models.py $(SET_SRCS) | $(BUILD)/read_model
	@mkdir -p $(dir $@)
	python3 scripts/ruby_models.py --models $(dir $@) $(SET_SRCS) $(BUILD)/read_model
	touch $@

# Wild encounters: assets/catch/NAME.glb and NAME.json.
CATCH_NAMES := $(sort $(patsubst assets/catch/%.glb,%,$(wildcard assets/catch/*.glb)))
$(MODELS_DIR)/catch/%.bin: scripts/catch_models.py scripts/mid_pose.py scripts/ruby_models.py assets/catch/%.glb \
		assets/catch/%.json | $(BUILD)/read_model
	@mkdir -p $(dir $@)
	python3 scripts/catch_models.py $* assets/catch/$*.glb assets/catch/$*.json $(BUILD)/read_model > $@.tmp && mv $@.tmp $@

# Those only the Game Boy's tables have: assets/gb_catch/NAME.json poses the
# Pokédex's model, from where dex_models.py finds it.
GB_CATCH_NAMES := $(sort $(patsubst assets/gb_catch/%.json,%,$(wildcard assets/gb_catch/*.json)))
$(foreach n,$(GB_CATCH_NAMES),$(eval $(MODELS_DIR)/gb_catch/$(n).bin: $(wildcard assets/*/$(n).glb assets/*/$(n).json)))
$(MODELS_DIR)/gb_catch/%.bin: scripts/gb_catch_models.py scripts/dex_models.py scripts/boss_models.py scripts/catch_models.py \
		scripts/mid_pose.py scripts/ruby_models.py assets/gb_catch/%.json | $(BUILD)/read_model
	@mkdir -p $(dir $@)
	python3 scripts/gb_catch_models.py $* $(BUILD)/read_model > $@.tmp && mv $@.tmp $@

# Those of assets/boss that stand on the Game Boy's tables, in their pack; one
# named here whose files are still to come is left out until they do.
GB_BOSS_NAMES := bellsprout cloyster diglett ditto dugtrio gastly gengar haunter meowth mewtwo poliwag psyduck seel \
	shellder slowpoke staryu voltorb
GB_BOSS_NAMES := $(patsubst assets/boss/%.json,%,$(wildcard $(GB_BOSS_NAMES:%=assets/boss/%.json)))
# The bonus boards' Pokémon, and the hatchlings (assets/egg) as egg_NAME.
BOSS_NAMES := $(filter-out $(GB_BOSS_NAMES),$(sort $(patsubst assets/boss/%.json,%,$(wildcard assets/boss/*.json))))
# Egg couriers and travel painters share the catch GLBs with their own poses.
BOSS_NAMES += $(patsubst assets/delivery/%.json,%,$(wildcard assets/delivery/*.json))
$(MODELS_DIR)/boss/%.bin: scripts/delivery_models.py scripts/boss_models.py scripts/catch_models.py \
		assets/catch/%.glb assets/catch/%.json assets/delivery/%.json | $(BUILD)/read_model
	@mkdir -p $(dir $@)
	python3 scripts/delivery_models.py $* $(BUILD)/read_model > $@.tmp && mv $@.tmp $@

# The shop pair use the hatchlings' source meshes with their own standing poses.
CHARGERS := plusle minun
BOSS_NAMES += $(CHARGERS)
$(CHARGERS:%=$(MODELS_DIR)/boss/%.bin): $(MODELS_DIR)/boss/%.bin: scripts/boss_models.py scripts/catch_models.py \
		assets/egg/%.glb assets/charger.json | $(BUILD)/read_model
	@mkdir -p $(dir $@)
	python3 scripts/boss_models.py $* assets/egg/$*.glb assets/charger.json $(BUILD)/read_model > $@.tmp && mv $@.tmp $@

EGG_NAMES := $(sort $(patsubst assets/egg/%.json,egg_%,$(wildcard assets/egg/*.json)))
$(MODELS_DIR)/boss/egg_%.bin: scripts/boss_models.py scripts/catch_models.py assets/egg/%.glb assets/egg/%.json \
		| $(BUILD)/read_model
	@mkdir -p $(dir $@)
	python3 scripts/boss_models.py egg_$* assets/egg/$*.glb assets/egg/$*.json $(BUILD)/read_model > $@.tmp && mv $@.tmp $@

$(MODELS_DIR)/boss/%.bin: scripts/boss_models.py scripts/catch_models.py assets/boss/%.glb assets/boss/%.json \
		| $(BUILD)/read_model
	@mkdir -p $(dir $@)
	python3 scripts/boss_models.py $* assets/boss/$*.glb assets/boss/$*.json $(BUILD)/read_model > $@.tmp && mv $@.tmp $@

# The Pokédex's, and posed for the boards' cards (fe_dex_model.c); build/dex
# keeps each one packed. The Game Boy's 103 that are not in this game, apart.
DEX_MODELS := build/dex/dex.pack
GB_DEX_MODELS := build/dex/dex-gb.pack
$(DEX_MODELS) $(MODELS_DIR)/boss/kecleon.bin: scripts/kecleon_tail.py
$(DEX_MODELS) $(GB_DEX_MODELS): scripts/dex_models.py scripts/boss_models.py scripts/catch_models.py scripts/ruby_models.py \
		$(wildcard assets/*.glb assets/dex/* assets/catch/* assets/egg/* assets/boss/* assets/card/*) | $(BUILD)/read_model
	@mkdir -p $(dir $@)
	python3 scripts/dex_models.py $(if $(filter $(GB_DEX_MODELS),$@),--gameboy) $@ $(BUILD)/read_model build/dex/models

# Made again when what goes in each pack is another list.
$(MODELS_DIR)/lists: FORCE
	@mkdir -p $(dir $@)
	@echo '$(SET_NAMES) / $(CATCH_NAMES) / $(BOSS_NAMES) $(EGG_NAMES) / $(GB_CATCH_NAMES) $(GB_BOSS_NAMES)' | cmp -s - $@ \
		|| echo '$(SET_NAMES) / $(CATCH_NAMES) / $(BOSS_NAMES) $(EGG_NAMES) / $(GB_CATCH_NAMES) $(GB_BOSS_NAMES)' > $@
$(MODELS_FILE) $(MODELS_GB_FILE): $(MODELS_DIR)/lists

$(MODELS_FILE): scripts/models_pack.py $(MODELS_DIR)/table/made $(CATCH_NAMES:%=$(MODELS_DIR)/catch/%.bin) \
		$(BOSS_NAMES:%=$(MODELS_DIR)/boss/%.bin) $(EGG_NAMES:%=$(MODELS_DIR)/boss/%.bin) $(DEX_MODELS)
	python3 scripts/models_pack.py $@ $(foreach n,$(SET_NAMES),table/$(n)=$(MODELS_DIR)/table/$(n).bin) \
		$$(python3 scripts/catch_models.py --ids $(CATCH_NAMES) | sed -E 's#([^ :]+):([0-9]+)#catch/\2=$(MODELS_DIR)/catch/\1.bin#g') \
		$(foreach n,$(BOSS_NAMES) $(EGG_NAMES),boss/$(n)=$(MODELS_DIR)/boss/$(n).bin) dex=$(DEX_MODELS)
	@grep -qx "sha256 $$(sha256sum $@ | cut -d' ' -f1)" models.lock \
		|| echo "models.pack is not the published one (models.lock): is a new model only the Game Boy tables', for GB_BOSS_NAMES?"

# The Game Boy's: what their tables bring that the other pack has not. (A new
# board's Pokémon: its name in GB_BOSS_NAMES, or its file and NAME=FILE here.)
GB_PACK_FILES := $(GB_CATCH_NAMES:%=$(MODELS_DIR)/gb_catch/%.bin) $(GB_BOSS_NAMES:%=$(MODELS_DIR)/boss/%.bin) \
	$(GB_DEX_MODELS)
GB_PACK_ENTRIES = $$(python3 scripts/gb_catch_models.py --ids $(GB_CATCH_NAMES) \
		| sed -E 's,([^ :]+):([0-9]+),catch/\2=$(MODELS_DIR)/gb_catch/\1.bin,g') \
	$(foreach n,$(GB_BOSS_NAMES),boss/$(n)=$(MODELS_DIR)/boss/$(n).bin) \
	dex-gb=$(GB_DEX_MODELS)
$(MODELS_GB_FILE): scripts/models_pack.py $(GB_PACK_FILES)
	python3 scripts/models_pack.py $@ $(GB_PACK_ENTRIES)

# Which file the game downloads, for nx_models_get.c. (MODELS_LOCK: another
# lock, for a test with models not published yet: scripts/check_appimage.sh.)
MODELS_LOCK ?= models.lock
$(BUILD)/models_lock.h: $(MODELS_LOCK) $(BUILD)/models_lock_path
	@mkdir -p $(dir $@)
	sed -n -e 's/^url \(.*\)/#define MODELS_URL "\1"/p' -e 's/^size \(.*\)/#define MODELS_SIZE \1/p' \
		-e 's/^sha256 \(.*\)/#define MODELS_SHA256 "\1"/p' -e 's/^gameboy_url \(.*\)/#define MODELS_GB_URL "\1"/p' \
		-e 's/^gameboy_size \(.*\)/#define MODELS_GB_SIZE \1/p' -e 's/^gameboy_sha256 \(.*\)/#define MODELS_GB_SHA256 "\1"/p' \
		$< > $@.tmp && mv $@.tmp $@
$(BUILD)/platform/nx_models_get.o: $(BUILD)/models_lock.h
# Made again when the lock is another file.
$(BUILD)/models_lock_path: FORCE
	@mkdir -p $(dir $@)
	@echo $(MODELS_LOCK) | cmp -s - $@ || echo $(MODELS_LOCK) > $@
.PHONY: FORCE
FORCE:

.PHONY: models
models: $(MODELS_FILE) $(MODELS_GB_FILE)

MODELS_PACK := $(if $(IMPORT),,$(BUNDLE_DIR)/models.pack $(BUNDLE_DIR)/models-gb.pack)
ifneq ($(MODELS_PACK),)
$(MODELS_PACK): $(BUNDLE_DIR)/%: $(MODELS_DIR)/%
	@mkdir -p $(dir $@)
	cp $< $@
endif
# Until December 2026: the APK and the NRO take all there is in the folder.
ifneq ($(wildcard $(BUNDLE_DIR)/dex.pack),)
$(shell rm -f $(BUNDLE_DIR)/dex.pack)
endif

# room.pack: a moment of the Ruby board, for the collection's rooms
# (nx_room.h), kept by the same runs.
ifneq ($(IMPORT),)
BOARDS_PACK := # made on the device
ROOM_PACK :=
else ifneq ($(PLATFORM),host)
HOST_BOARDS := build/host/boards.pack
BOARDS_PACK := $(if $(wildcard $(HOST_BOARDS)),$(BUNDLE_DIR)/boards.pack)
$(BUNDLE_DIR)/boards.pack: $(HOST_BOARDS)
	@mkdir -p $(dir $@)
	cp $< $@
HOST_ROOM := build/host/room.pack
ROOM_PACK := $(if $(wildcard $(HOST_ROOM)),$(BUNDLE_DIR)/room.pack)
$(BUNDLE_DIR)/room.pack: $(HOST_ROOM)
	@mkdir -p $(dir $@)
	cp $< $@
ifeq ($(wildcard $(HOST_BOARDS)),)
$(warning no $(HOST_BOARDS): build the host target first for the field select's board pictures)
endif
else
BOARDS_PACK := $(BUILD)/boards.pack
# Taken again when the table's drawing changes, not on every link.
$(BOARDS_PACK): src/nx_table.c src/nx_classic_compose.c bridge/nx_classic_bridge.h scripts/menu_boards.sh $(MODELS_PACK) | $(TARGET)
	scripts/menu_boards.sh $(TARGET) $@
ROOM_PACK := $(BUILD)/room.pack
# (Its layout is the table's state's: made again when that changes.)
$(ROOM_PACK): $(BOARDS_PACK) include/nx_table.h src/nx_room.c | $(TARGET)
	scripts/menu_boards.sh $(TARGET) $(BOARDS_PACK)
endif

.PHONY: all clean
ifeq ($(PLATFORM),nx)
all: $(NRO) texts-missing
else ifneq ($(filter android mac,$(PLATFORM)),)
all: $(TARGET) $(BUNDLED_PACK) $(MENU_PACK) $(SFX_PACK) $(MUSIC_PACK) $(MODELS_PACK) $(BOARDS_PACK) $(ROOM_PACK) texts-missing
else ifeq ($(PLATFORM),win)
all: $(TARGET) $(BUILD)/SDL2.dll $(BUNDLED_PACK) $(MENU_PACK) $(SFX_PACK) $(MUSIC_PACK) $(MODELS_PACK) $(BOARDS_PACK) $(ROOM_PACK) texts-missing

$(BUILD)/SDL2.dll: $(SDL2_MINGW)/bin/SDL2.dll
	cp $< $@

# The ZIP (windows.mk): one folder, to be unpacked anywhere and run.
WIN_FILES := $(WIN_EXE) $(BUILD)/SDL2.dll $(BUNDLED_PACK) $(MENU_PACK) $(SFX_PACK) $(MUSIC_PACK) $(MODELS_PACK) $(BOARDS_PACK) $(ROOM_PACK)
.PHONY: zip
zip: $(WIN_ZIP)
$(WIN_ZIP): $(WIN_FILES) windows/README.txt scripts/win_zip.py
	python3 scripts/win_zip.py $@ $(WIN_ZIP_NAME) $(WIN_EXE)=$(GAME_SLUG).exe $(filter-out $(WIN_EXE),$(WIN_FILES)) \
		windows/README.txt $(SDL2_MINGW)/LICENSE.txt=SDL2-LICENSE.txt
	@echo "$@: $$(du -h $@ | cut -f1)"
else ifeq ($(PLATFORM),linux)
all: $(TARGET) $(BUNDLED_PACK) $(MENU_PACK) $(SFX_PACK) $(MUSIC_PACK) $(MODELS_PACK) $(BOARDS_PACK) $(ROOM_PACK) texts-missing

# The AppImage (linux.mk, scripts/appimage.sh): one file, to be run anywhere.
APPIMAGE_FILES := $(LINUX_EXE) $(BUNDLED_PACK) $(MENU_PACK) $(SFX_PACK) $(MUSIC_PACK) $(MODELS_PACK) $(BOARDS_PACK) $(ROOM_PACK)
.PHONY: appimage
appimage: $(APPIMAGE)
$(APPIMAGE): $(APPIMAGE_FILES) scripts/appimage.sh $(wildcard linux/*) $(APPIMAGE_RUNTIME) $(wildcard $(APPIMAGE_LICENSES)/*)
	scripts/appimage.sh $@ $(APPIMAGE_RUNTIME) linux $(APPIMAGE_LICENSES) $(APPIMAGE_FILES)
	@echo "$@: $$(du -h $@ | cut -f1)"
else
all: $(TARGET) $(BUNDLED_PACK) $(MENU_PACK) $(SFX_PACK) $(MUSIC_PACK) $(MODELS_PACK) $(BOARDS_PACK) $(ROOM_PACK) texts-missing
endif

clean:
	rm -rf build $(GAME_SLUG).nro $(GAME_SLUG)-import.nro

# GL names for the entry points nx_gl.h lists (glFoo -> nx_glFoo).
$(BUILD)/nx_gl_aliases.h: include/nx_gl.h
	@mkdir -p $(dir $@)
	sed -n 's/^\(#define [A-Z_]*FUNCTIONS(X)\)\? *X(PFN[A-Z0-9]*PROC, \(gl[A-Za-z0-9]*\)).*/#define \2 nx_\2/p' $< > $@

# The texts of the game, a table per language (texts/, scripts/texts.py). What
# a language lacks shows in English, and every build ends saying it.
TEXT_TABLES := $(wildcard texts/*.txt texts/dex/*.txt texts/dex_gb/*.txt) ../include/constants/species.h
TEXT_FONTS := src/fe_font.h src/fe_font_zh.h
$(BUILD)/fe_text_ids.h: scripts/texts.py $(TEXT_TABLES) $(TEXT_FONTS)
	@mkdir -p $(dir $@)
	python3 scripts/texts.py header $@

$(BUILD)/fe_text_tables.c $(BUILD)/texts_missing.txt &: scripts/texts.py $(TEXT_TABLES) $(BUILD)/fe_text_ids.h $(TEXT_FONTS)
	@mkdir -p $(dir $@)
	python3 scripts/texts.py tables $(BUILD)/fe_text_tables.c $(BUILD)/texts_missing.txt

# The game with a sample in Spanish's place, to see texts longer than any
# language's, or Japanese, on every screen (scripts/text_sample.py): host only,
# make PLATFORM=host text-sample-long (or -ja) -> build/host/pinballnx-sample-long.
.PHONY: text-sample-long text-sample-ja
text-sample-long text-sample-ja: text-sample-%: $(BUILD)/pinballnx-sample-%
.PRECIOUS: $(BUILD)/sample-%/fe_text_tables.c
$(BUILD)/sample-%/fe_text_tables.c: scripts/text_sample.py scripts/texts.py $(TEXT_TABLES) $(TEXT_FONTS)
	@mkdir -p $(dir $@)
	python3 scripts/text_sample.py $* $(BUILD)/sample-$*/texts
	TEXTS_DIR=$(BUILD)/sample-$*/texts python3 scripts/texts.py tables $@ $(BUILD)/sample-$*/missing.txt

$(BUILD)/sample-%/fe_text_tables.o: $(BUILD)/sample-%/fe_text_tables.c $(BUILD)/fe_text_ids.h include/fe_text.h
	$(CC) $(PLATFORM_CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/pinballnx-sample-%: $(filter-out $(TEXT_OBJ),$(OBJS)) $(BUILD)/sample-%/fe_text_tables.o
	$(CC) $(LDFLAGS) -Wl,--gc-sections $^ $(LIBS) -o $@

# Exercise the actual line breaker and font metrics without a window or a ROM.
.PHONY: check-wrap
check-wrap: $(BUILD)/check-wrap
	$<

$(BUILD)/check-wrap: tools/check_wrap.c $(BUILD)/platform/fe_ui.o $(BUILD)/platform/fe_draw.o $(TEXT_OBJ)
	$(CC) $(PLATFORM_CPPFLAGS) $(CFLAGS) $(WARN) -Wl,--gc-sections $^ -lm -o $@

# The version for the C code and the Windows resources, the game's page and where
# its updates come from, from product.mk (or the command line: the tests of the updates
# build versions with a key of their own).
comma := ,
$(BUILD)/nx_version.h: FORCE
	@mkdir -p $(dir $@)
	{ echo '/* Made from product.mk. */'; echo '#define NX_GAME_VERSION "$(GAME_VERSION)"'; \
	  echo '#define NX_GAME_VERSION_NUMBERS $(subst .,$(comma) ,$(GAME_VERSION))'; \
	  echo '#define NX_GAME_VERSION_CODE $(GAME_VERSION_CODE)'; \
	  echo '#define NX_GAME_VERSION_TEXT "$(GAME_VERSION) ($(GAME_VERSION_CODE))"'; \
	  echo '#define NX_GAME_SITE "$(GAME_SITE)"'; \
	  echo '#define NX_GAME_REPOSITORY "$(GAME_REPOSITORY)"'; \
	  echo '#define NX_GAME_UPDATE_KEY "$(GAME_UPDATE_KEY)"'; } > $@.tmp
	@cmp -s $@.tmp $@ && rm $@.tmp || mv $@.tmp $@
$(PLATFORM_OBJS): | $(BUILD)/nx_version.h

# (Which files need the keys again is in their .d files.)
$(PLATFORM_OBJS): | $(BUILD)/fe_text_ids.h

$(TEXT_OBJ): $(BUILD)/fe_text_tables.c $(BUILD)/fe_text_ids.h include/fe_text.h include/nx_settings.h
	@mkdir -p $(dir $@)
	$(CC) $(PLATFORM_CPPFLAGS) $(CFLAGS) -c $< -o $@

# What each version changed (texts/news/, src/fe_news.c). The version that is
# built has to have its own, in every language. NEWS_DIR: other ones (the updates'
# test builds versions of its own).
NEWS_DIR ?= texts/news
$(BUILD)/fe_news_data.c: scripts/texts.py texts/languages.txt $(NEWS_DIR) $(wildcard $(NEWS_DIR)/*.txt) $(TEXT_FONTS) include/fe_news_data.h \
		$(BUILD)/nx_version.h
	@mkdir -p $(dir $@)
	NEWS_DIR=$(NEWS_DIR) python3 scripts/texts.py news $(GAME_VERSION) $@

$(NEWS_OBJ): $(BUILD)/fe_news_data.c $(BUILD)/fe_text_ids.h include/fe_news_data.h
	@mkdir -p $(dir $@)
	$(CC) $(PLATFORM_CPPFLAGS) $(CFLAGS) -c $< -o $@

# The game with news as long as the check lets them be (scripts/news_sample.py), for
# scripts/check_news.sh: host only, make PLATFORM=host news-sample-long (twelve changes
# in one version), news-sample-several (in six) or news-sample-short (two) -> build/host/pinballnx-news-long.
.PHONY: news-sample-short news-sample-long news-sample-several
news-sample-short news-sample-long news-sample-several: news-sample-%: $(BUILD)/pinballnx-news-%
.PRECIOUS: $(BUILD)/news-%/fe_news_data.c
$(BUILD)/news-%/fe_news_data.c: scripts/news_sample.py scripts/texts.py $(TEXT_TABLES) $(TEXT_FONTS) $(BUILD)/nx_version.h
	@mkdir -p $(dir $@)
	python3 scripts/news_sample.py $* $(GAME_VERSION) $(BUILD)/news-$*/texts
	NEWS_DIR=$(BUILD)/news-$*/texts python3 scripts/texts.py news $(GAME_VERSION) $@

$(BUILD)/news-%/fe_news_data.o: $(BUILD)/news-%/fe_news_data.c $(BUILD)/fe_text_ids.h include/fe_news_data.h
	$(CC) $(PLATFORM_CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/pinballnx-news-%: $(filter-out $(NEWS_OBJ),$(OBJS)) $(BUILD)/news-%/fe_news_data.o
	$(CC) $(LDFLAGS) -Wl,--gc-sections $^ $(LIBS) -o $@

# The credits screen's lines, from the project's notices (scripts/credits.py).
# (licenses/ itself too: a file taken out changes it.)
CREDITS_SOURCES := $(addprefix $(ROOT)/,NOTICE.md MODELS.md LICENSE-PORT.md upstream.lock licenses) $(wildcard $(ROOT)/licenses/*) \
	assets/music/CREDITS.md
$(BUILD)/fe_credits_data.c: scripts/credits.py scripts/models_release.py scripts/texts.py $(TEXT_FONTS) src/fe_credits.c texts/en.txt $(CREDITS_SOURCES)
	@mkdir -p $(dir $@)
	python3 scripts/credits.py $@

$(CREDITS_OBJ): $(BUILD)/fe_credits_data.c include/fe_credits.h
	@mkdir -p $(dir $@)
	$(CC) $(PLATFORM_CPPFLAGS) $(CFLAGS) -c $< -o $@

# No key without use: in any platform's code.
TEXT_USERS := $(wildcard src/*.c include/*.h $(ROOT)/android_port/src/*.c $(ROOT)/macos_port/src/*.m)
$(BUILD)/texts_checked: scripts/texts.py texts/en.txt $(TEXT_USERS)
	@mkdir -p $(dir $@)
	python3 scripts/texts.py unused $(TEXT_USERS)
	touch $@
$(TARGET): $(BUILD)/texts_checked

.PHONY: texts-missing
texts-missing: $(BUILD)/texts_missing.txt $(if $(filter nx,$(PLATFORM)),$(NRO),$(TARGET))
	@cat $<

$(PLATFORM_OBJS) $(SHADER_OBJ): $(BUILD)/nx_gl_aliases.h $(BUILD)/nx_gfx_programs.h $(BUILD)/nx_scripts.h

# The input scripts built in (script=@NAME): scripts/input.
INPUT_SCRIPTS := $(wildcard scripts/input/*.txt)
$(BUILD)/nx_scripts.h: $(INPUT_SCRIPTS) scripts/embed_text.py
	python3 scripts/embed_text.py $@ $(INPUT_SCRIPTS)

# The shaders (shaders/, programs.txt there) for the backend: the programs'
# ids, and their GLSL text (gl) or uam's compiled code (dk).
SHADER_SRCS := $(wildcard shaders/*) scripts/shaders.py
$(BUILD)/nx_gfx_programs.h $(BUILD)/nx_shaders_$(SHADER_LANG).c &: $(SHADER_SRCS)
	@mkdir -p $(BUILD)
	python3 scripts/shaders.py $(SHADER_LANG) $(BUILD) $(UAM)

# The frontend's vector art (art/**/*.svg, drawn by hand) as triangles.
ART_SRCS := $(sort $(shell find art -name '*.svg' -o -name '*.variants' 2>/dev/null))
$(BUILD)/fe_art.c $(BUILD)/fe_art_ids.h &: $(ART_SRCS) scripts/vector_art.py
	@mkdir -p $(BUILD)
	python3 scripts/vector_art.py $(BUILD)/fe_art.c $(ART_SRCS)

$(PLATFORM_OBJS): $(BUILD)/fe_art_ids.h

$(ART_OBJ): $(BUILD)/fe_art.c
	@mkdir -p $(dir $@)
	$(CC) $(PLATFORM_CPPFLAGS) $(CFLAGS) -c $< -o $@

$(SHADER_OBJ): $(BUILD)/nx_shaders_$(SHADER_LANG).c
	@mkdir -p $(dir $@)
	$(CC) $(PLATFORM_CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/platform/%.o: src/%.c Makefile $(WRAP_H)
	@mkdir -p $(dir $@)
	$(CC) $(PLATFORM_CPPFLAGS) $(CFLAGS) $(OPT_CFLAGS) $(WARN) $(WRAP_FLAGS) -MMD -MP -c $< -o $@

$(BUILD)/extra/%.o: $(ROOT)/%.c Makefile $(WRAP_H)
	@mkdir -p $(dir $@)
	$(CC) $(PLATFORM_CPPFLAGS) $(CFLAGS) $(OPT_CFLAGS) $(WARN) $(WRAP_FLAGS) -MMD -MP -c $< -o $@

$(TABLE_DIR)/ruby_geometry.h: $(BOARD_TOOLS)/gen_walls.py $(BOARD_TOOLS)/collision.py
	@mkdir -p $(dir $@)
	python3 $(BOARD_TOOLS)/gen_walls.py $@ ruby $(COLLISION)/ruby floor=boardtop_normal,boardbottom ramps=topramps \
		--flippers $(COLLISION)/flipper_collision_all_96x96.bin

# The modelled tables (scripts/model.sh: Blender, from 3ds_port/tools/board/
# blender/, ruby.blend and NAME.py) are build output, not kept in git. Where
# Blender is on PATH (host, Android) they are made when missing or older than
# their sources; elsewhere (the NX image) the ones there are used. A build
# without one falls back to the generated table, which looks broken: it
# stops instead (ALLOW_MISSING_MODELS=1 to build anyway).
MODELLED_TABLES := ruby sapphire dusclops kecleon kyogre groudon rayquaza spheal gbred gbblue gbdiglett gbgengar gbmewtwo gbmeowth gbseel
ALL_MODELS := $(foreach t,$(MODELLED_TABLES),$(TABLE_DIR)/$(t)_model.h)
TABLE_MODELS := $(wildcard $(TABLE_DIR)/*_model.h)
ifneq ($(PLATFORM),nx)
ifneq ($(shell command -v blender),)
TABLE_MODELS := $(sort $(TABLE_MODELS) $(ALL_MODELS))
# (gb_red.py, gb_blue.py and gb_bonus.py are the Game Boy tables' alone.)
MODEL_SRCS := scripts/model.sh $(filter-out %/gb_red.py %/gb_blue.py %/gb_bonus.py,$(wildcard $(BOARD_TOOLS)/blender/*.py)) $(wildcard $(BOARD_TOOLS)/blender/*.png art/menu/logo/*.png) \
	$(BOARD_TOOLS)/blender/ruby.blend $(addprefix $(BOARD_TOOLS)/,gen_table.py gen_walls.py collision.py art.py regions.py)
GB_BONUS_MODELS := $(foreach t,diglett gengar mewtwo meowth seel,$(TABLE_DIR)/gb$(t)_model.h)
$(TABLE_DIR)/gbred_model.h $(TABLE_DIR)/gbblue_model.h $(GB_BONUS_MODELS): \
	scripts/gb_red_art.py $(BOARD_TOOLS)/gb_red_shapes.py $(BOARD_TOOLS)/blender/gb_red.py
$(GB_BONUS_MODELS): \
	scripts/gb_bonus_art.py $(BOARD_TOOLS)/gb_bonus_shapes.py $(BOARD_TOOLS)/blender/gb_bonus.py
$(TABLE_DIR)/gbblue_model.h: scripts/gb_blue_art.py $(BOARD_TOOLS)/gb_blue_shapes.py $(BOARD_TOOLS)/blender/gb_blue.py $(wildcard art/gb_blue/*.png)
$(TABLE_DIR)/gbdiglett_model.h: $(wildcard art/gb_bonus/diglett_*.png)
$(TABLE_DIR)/gbgengar_model.h: $(wildcard art/gb_bonus/gengar_*.png)
$(TABLE_DIR)/gbmewtwo_model.h: $(wildcard art/gb_bonus/mewtwo_*.png)
$(TABLE_DIR)/gbmeowth_model.h: $(wildcard art/gb_bonus/meowth_*.png)
$(TABLE_DIR)/gbseel_model.h: $(wildcard art/gb_bonus/seel_*.png)
$(TABLE_DIR)/%_model.h: $(MODEL_SRCS)
	@mkdir -p $(dir $@)
	bash scripts/model.sh $*
endif
endif
MISSING_MODELS := $(if $(ALLOW_MISSING_MODELS),,$(filter-out $(TABLE_MODELS),$(ALL_MODELS)))
# (intro-pack needs none: a host build from nothing runs it in Docker, without
# Blender, while it is still making the models.)
ifeq ($(MAKECMDGOALS),intro-pack)
MISSING_MODELS :=
endif
ifneq ($(MISSING_MODELS),)
$(error missing $(notdir $(MISSING_MODELS)): make them with the host build (needs blender on PATH), \
	or copy them (and ruby_shop.json) from a checkout that has them; ALLOW_MISSING_MODELS=1 builds without)
endif

# (The modelled tables' floor follows their model: gen_table.py's model_floor.)
$(TABLE_DIR)/%_table.h: $(BOARD_TOOLS)/gen_table.py $(BOARD_TOOLS)/gen_walls.py $(BOARD_TOOLS)/collision.py \
		$(BOARD_TOOLS)/art.py $(BOARD_TOOLS)/regions.py $(TABLE_MODELS)
	@mkdir -p $(dir $@)
	cd $(BOARD_TOOLS) && python3 gen_table.py $(CURDIR)/$@ $* $(CURDIR)/$(ROOT)

# Bake the platform-independent lighting once alongside the table models.
# Cross builds reuse the host output without needing NumPy in their image.
$(TABLE_DIR)/rooms.h: scripts/rooms.py
	@mkdir -p $(dir $@)
	python3 $< $@.tmp && mv $@.tmp $@

$(BUILD)/platform/nx_env.o: $(TABLE_DIR)/rooms.h

# The sheet of Ruby's shop: assets/shop/shop.png, painted by hand (its
# README), or the shop's own colours where it is not there. Its layout comes
# with the table's model (which another platform's build may only copy).
SHOP_PNG := assets/shop/shop.png
SHOP_LAYOUT := $(TABLE_DIR)/ruby_shop.json
ifneq ($(filter %/ruby_model.h,$(TABLE_MODELS)),)
SHOP_SHEET := $(TABLE_DIR)/ruby_shop.h
ifneq ($(PLATFORM),nx)
$(SHOP_LAYOUT): $(TABLE_DIR)/ruby_model.h
	@test -f $@ || bash scripts/model.sh ruby
	touch $@
endif
# Made again when the picture is another, whatever its date, or is gone.
$(TABLE_DIR)/ruby_shop_png: FORCE
	@mkdir -p $(dir $@)
	@{ cat $(SHOP_PNG) 2>/dev/null || echo none; } | sha1sum | cmp -s - $@ \
		|| { cat $(SHOP_PNG) 2>/dev/null || echo none; } | sha1sum > $@
$(SHOP_SHEET): scripts/shop_art.py $(SHOP_LAYOUT) $(TABLE_DIR)/ruby_shop_png
	python3 $< header $(SHOP_LAYOUT) $(SHOP_PNG) $@.tmp && mv $@.tmp $@
$(BUILD)/platform/nx_table.o: $(SHOP_SHEET)
endif

# The Littleroot background, packed from its committed data
# (assets/littleroot/README.md; scripts/littleroot.py makes that data
# again from Emerald 3DS, scripts/littleroot_cabinets.py the cabinets' shadows
# from their models).
VILLAGE_HEADER := $(TABLE_DIR)/littleroot.h
$(VILLAGE_HEADER): scripts/littleroot_pack.py $(addprefix assets/littleroot/,mesh.bin.gz atlas.png sun.png cabinets.png)
	@mkdir -p $(dir $@)
	python3 $< assets/littleroot $@.tmp && mv $@.tmp $@
# (Every build has it now. Kept for the code that still asks, and rewritten
# where an older checkout wrote 0.)
$(BUILD)/village_option.h: FORCE
	@mkdir -p $(dir $@)
	@echo '#define NX_HAS_VILLAGE 1' | cmp -s - $@ || echo '#define NX_HAS_VILLAGE 1' > $@
$(BUILD)/platform/nx_env.o: $(VILLAGE_HEADER)
$(BUILD)/platform/nx_env.o $(BUILD)/platform/nx_settings.o $(BUILD)/platform/fe_options.o \
    $(BUILD)/platform/nx_profile.o: $(BUILD)/village_option.h

# The Pokédex screen's texts (the game's, from the decomp's data: under build/).
$(BUILD)/fe_dex_data.h: scripts/fe_dex.py $(ROOT)/data/pokedex_entries/dex.inc
	@mkdir -p $(dir $@)
	python3 $< $(ROOT)/data/pokedex_entries/dex.inc > $@.tmp && mv $@.tmp $@

$(BUILD)/platform/fe_dex.o: $(if $(IMPORT),,$(BUILD)/fe_dex_data.h)

# Ruby's lights redrawn as vectors for the remastered board backgrounds
# (assets/ruby_lights.svg, from scripts/ruby_lights_art.py).
$(BUILD)/ruby_lights.h: assets/ruby_lights.svg scripts/board_lights.py scripts/vector_art.py
	@mkdir -p $(dir $@)
	python3 scripts/board_lights.py $@.tmp RubyLights $< && mv $@.tmp $@

$(BUILD)/sapphire_lights.svg: scripts/ruby_lights_art.py
	@mkdir -p $(dir $@)
	python3 $< $@.tmp sapphire && mv $@.tmp $@

$(BUILD)/sapphire_lights.h: $(BUILD)/sapphire_lights.svg scripts/board_lights.py scripts/vector_art.py
	python3 scripts/board_lights.py $@.tmp SapphireLights $< && mv $@.tmp $@

$(BUILD)/platform/nx_table.o: $(BUILD)/ruby_lights.h $(BUILD)/sapphire_lights.h

$(BUILD)/terrain.h: tools/terrain.c assets/terrain.png
	@mkdir -p $(dir $@)
	cc -std=c11 -O2 $< $(TERRAIN_LIBS) -o $(BUILD)/pack_terrain
	$(BUILD)/pack_terrain assets/terrain.png > $@.tmp && mv $@.tmp $@

$(BUILD)/read_model: scripts/read_model.cpp
	@mkdir -p $(dir $@)
	c++ -std=c++17 -O2 $< -ldraco -o $@

# What depends on ROM_DATA is made again if it was made before that mattered.
$(BUILD)/flavour:
	@mkdir -p $(dir $@)
	echo $(ROM_DATA) > $@

# The effects' sheet (and the paddle's badge): the game's sprites on it, unless
# ROM_DATA=import.
STAGE := $(ROOT)/graphics/stage
RUBY_SPRITES := $(STAGE)/main/lotad_bumper.png $(STAGE)/ruby/gulpin.png $(STAGE)/ruby/nuzleaf.png $(STAGE)/main/pika_spinner.png
$(BUILD)/ruby_models.h: scripts/ruby_models.py $(RUBY_SPRITES) $(BUILD)/flavour
	@mkdir -p $(dir $@)
	$(if $(IMPORT),ROM_IMPORT=1) python3 $< --header $(RUBY_SPRITES) > $@.tmp && mv $@.tmp $@

$(BUILD)/ruby_inserts.h: scripts/ruby_inserts.py
	@mkdir -p $(dir $@)
	python3 $< > $@.tmp && mv $@.tmp $@

$(BUILD)/platform/nx_table.o: $(BUILD)/ruby_inserts.h

ifeq ($(PLATFORM)$(IMPORT),host)
$(BOARDS_PACK): $(TABLE_MODELS) $(SHOP_SHEET) $(SHADER_SRCS) $(BUILD)/ruby_inserts.h
endif

$(BUILD)/platform/nx_table.o: $(BUILD)/ruby_models.h $(BUILD)/terrain.h $(TABLE_HEADERS) $(TABLE_MODELS)

# The pictures of the intro the port shows, by name.
$(BUILD)/rom_intro_names.h: tools/intro_pack/names.txt Makefile
	@mkdir -p $(dir $@)
	(echo 'static const struct { char name[24]; u32 key; } kRomIntroNames[] = {'; \
		sed -n 's/^\([a-z][^ ]*\) \([0-9a-f]*\)$$/    {"\1", 0x\2},/p' $<; echo '};') > $@.tmp && mv $@.tmp $@

$(BUILD)/bridge/nx_rom_record.o: GAME_CPPFLAGS += -I$(BUILD)
$(BUILD)/bridge/nx_rom_record.o: $(BUILD)/rom_intro_names.h $(BUILD)/rom_assets.h

$(BUILD)/bridge/%.o: bridge/%.c Makefile $(WRAP_H) $(GAME_PRELUDE)
	@mkdir -p $(dir $@)
	$(CC) $(BRIDGE_FLAGS) $(GAME_CPPFLAGS) $(CFLAGS) $(OPT_CFLAGS) $(WARN) $(WRAP_FLAGS) -Wno-unused-parameter -MMD -MP -c $< -o $@

# Hot portable runtime (DMA, sound mixer, GBA renderer): full vectorization.
$(BUILD)/extra_bridge/%.o: $(ROOT)/%.c Makefile $(WRAP_H) $(GAME_PRELUDE)
	@mkdir -p $(dir $@)
	$(CC) $(BRIDGE_FLAGS) $(GAME_CPPFLAGS) $(CFLAGS) $(OPT_CFLAGS) $(WARN) $(WRAP_FLAGS) -Wno-unused-parameter -MMD -MP -c $< -o $@

$(BUILD)/game/platform/%.o: GAME_CFLAGS += $(OPT_CFLAGS)

# Same pipeline as the GBA build: cpp, then preproc for strings and INCBIN.
$(BUILD)/game/%.o: $(ROOT)/src/%.c Makefile $(GAME_PRELUDE)
	@mkdir -p $(dir $@)
	$(CC) $(GAME_CPPFLAGS) -E -MMD -MP -MT $@ -MF $(BUILD)/game/$*.d $< -o $(BUILD)/game/$*.i
	cd $(ROOT) && tools/preproc/preproc switch_port/$(BUILD)/game/$*.i charmap.txt \
		| $(GAME_FILTER) $(GAME_CC) $(GAME_CFLAGS) -x c -c -o switch_port/$@ -

# Data: preproc and cpp as on the GBA, then rewritten for 64-bit pointers.
$(BUILD)/data/%.o: $(ROOT)/data/%.s Makefile scripts/data64.py $(wildcard asm/*64.inc)
	@mkdir -p $(dir $@)
	cd $(ROOT) && tools/preproc/preproc data/$*.s charmap.txt \
		| $(CC) -E -x assembler-with-cpp -DPORTABLE -I include - \
		| DATA64_ARRAY_ALIGN=$(DATA64_ARRAY_ALIGN) python3 switch_port/scripts/data64.py . > switch_port/$(BUILD)/data/$*.s64
	cd $(ROOT) && $(DATA_CC) -c -x assembler -I . -o switch_port/$@ switch_port/$(BUILD)/data/$*.s64

# Where the art that the device makes pictures from is in the ROM: the files
# tools/rom_assets/*.txt list.
ROM_ASSET_LISTS := $(wildcard tools/rom_assets/*.txt)
$(BUILD)/rom_assets.h: scripts/rom_assets.py $(ROM_ASSET_LISTS) $(ROOT)/pokepinballrs.gba
	@mkdir -p $(dir $@)
	python3 scripts/rom_assets.py $@ $(ROOT)/pokepinballrs.gba $(ROOT) $(ROM_ASSET_LISTS)

$(patsubst src/%.c,$(BUILD)/platform/%.o,$(filter src/nx_rom%,$(PLATFORM_SRCS))): $(if $(IMPORT),$(BUILD)/rom_assets.h)

# What is made from the ROM and kept in game.pack is made again by a build with
# other models, code or shaders than the one that made it.
ROM_ART_SRCS := $(TABLE_MODELS) $(SHOP_SHEET) $(wildcard src/nx_rom_*.c bridge/nx_rom*.c tools/rom_assets/*.txt src/nx_classic*.c bridge/nx_classic_bridge.h) \
	src/nx_table.c src/nx_settings.c src/fe_smooth.c include/nx_table.h src/nx_room.c tools/intro_pack/names.txt \
	$(MODELS_LOCK) $(SHADER_SRCS)
$(BUILD)/rom_art_version.h: $(ROM_ART_SRCS) Makefile $(BUILD)/models_lock_path
	@mkdir -p $(dir $@)
	echo "#define ROM_ART_VERSION 0x$$(cat $(ROM_ART_SRCS) | sha1sum | cut -c1-8)u" > $@

$(BUILD)/platform/nx_rom.o: $(if $(IMPORT),$(BUILD)/rom_art_version.h)

# The models' headers have what is ours apart from the game's (scene.py): one
# from before that would put the game's art in the build. (The Game Boy tables'
# sheets are all ours: gb_red_art.py, gb_bonus_art.py.)
ifneq ($(IMPORT),)
$(BUILD)/platform/nx_table.o: $(BUILD)/models_checked
$(BUILD)/models_checked: $(filter-out $(TABLE_DIR)/gb%_model.h,$(TABLE_MODELS))
	@for m in $^; do [ "$$(grep -c '^#ifndef ROM_IMPORT' $$m)" = 2 ] \
		|| { echo "$$m is from before ROM_DATA=import and has the game's art: make it again"; exit 1; }; done
	touch $@
endif

# The same without the game's bytes, and the recipe that puts them back.
ROM_SPLIT_DEPS := scripts/rom_split.py $(ROOT)/pokepinballrs.map $(ROOT)/pokepinballrs.gba
define rom_split
	@mkdir -p $(dir $@)
	python3 scripts/rom_split.py $1 $(ROOT)/pokepinballrs.map $(ROOT)/pokepinballrs.gba $< \
		$(BUILD)/rom/$1.o $(BUILD)/rom/$1_recipe.s
endef
$(BUILD)/rom/data/%.o $(BUILD)/rom/data/%_recipe.s &: $(BUILD)/data/%.o $(ROM_SPLIT_DEPS)
	$(call rom_split,data/$*)

$(BUILD)/rom/src/data.o $(BUILD)/rom/src/data_recipe.s &: $(BUILD)/game/data.o $(ROM_SPLIT_DEPS)
	$(call rom_split,src/data)

$(BUILD)/rom/src/m4a_tables.o $(BUILD)/rom/src/m4a_tables_recipe.s &: $(BUILD)/game/platform/m4a_tables.o $(ROM_SPLIT_DEPS)
	$(call rom_split,src/m4a_tables)

$(BUILD)/rom/%_recipe.o: $(BUILD)/rom/%_recipe.s
	$(DATA_CC) -c -x assembler -o $@ $<

ifeq ($(MACHO),1)
# src/data.c and m4a_tables.c, which are data, as ELF too: preprocessed as
# the rest, compiled by ELF_CC (with the blocks of the SDK's headers), their
# variables not among the game's.
$(ROM_SPLIT_C): GAME_CC = $(ELF_CC)
$(ROM_SPLIT_C): GAME_CFLAGS += -fblocks -fno-asynchronous-unwind-tables
$(ROM_SPLIT_C): GAME_FILTER = python3 macos_port/scripts/macho_wrap.py --wrap "$(WRAPPED)" --prefix "" |

$(BUILD)/macho/%.s: $(BUILD)/%.o $(MACOS_PORT)/scripts/macho_data.py scripts/rom_split.py
	@mkdir -p $(dir $@)
	python3 $(MACOS_PORT)/scripts/macho_data.py --wrap "$(WRAPPED)" $< $@

$(BUILD)/macho/%.o: $(BUILD)/macho/%.s
	$(CC) -c -x assembler -o $@ $<

# --wrap for the units compiled from their source: none defines a wrapped
# function (checked), but those that WRAP_OWN names (FUNCTION=SOURCE). Not the
# tables made by this build.
WRAP_SRCS := $(filter-out $(ROOT)/switch_port/$(BUILD)/%,$(PLATFORM_SRCS) $(EXTRA_PLATFORM_SRCS) $(EXTRA_PLATFORM_OBJC_SRCS) \
	$(BRIDGE_SRCS) $(EXTRA_BRIDGE_SRCS))
$(WRAP_H): $(MACOS_PORT)/scripts/macho_wrap.py $(WRAP_SRCS) Makefile
	@mkdir -p $(dir $@)
	python3 $(MACOS_PORT)/scripts/macho_wrap.py --wrap "$(WRAPPED)" --prefix _ $(WRAP_OWN:%=--own %) --header $@ $(WRAP_SRCS)

# The game's memory, between the bounds of the sections it is compiled into.
$(BUILD)/ram/table.c: $(MACOS_PORT)/scripts/macho_ram.py
	@mkdir -p $(dir $@)
	python3 $< $@

$(BUILD)/ram/table.o: $(BUILD)/ram/table.c
	$(CC) $(CFLAGS) $(WARN) -c $< -o $@
endif

# RAM the GBA linker script lays out (sym_bss.txt, sym_ewram.txt).
$(BUILD)/ram_bss.s: scripts/gen_ram_symbols64.py $(ROOT)/sym_bss.txt
	@mkdir -p $(dir $@)
	python3 scripts/gen_ram_symbols64.py bss $(ROOT) $@ $(RAM_SYNTAX)

$(BUILD)/ram_bss.o: $(BUILD)/ram_bss.s
	$(CC) $(ARCH) -c -x assembler -o $@ $<

ifneq ($(MACHO),1)
$(patsubst $(BUILD)/%,$(BUILD)/ram/%,$(RAM_OBJS)) $(BUILD)/ram/table.s &: scripts/game_ram.py scripts/rom_split.py $(RAM_OBJS)
	@mkdir -p $(BUILD)/ram
	python3 scripts/game_ram.py $(OBJCOPY) $(BUILD) $(BUILD)/ram $(BUILD)/ram/table.s $(RAM_OBJS)

$(BUILD)/ram/table.o: $(BUILD)/ram/table.s
	$(CC) $(ARCH) -c -x assembler -o $@ $<
endif

$(BUILD)/ram_aliases.h: scripts/gen_ram_symbols64.py $(ROOT)/sym_ewram.txt
	@mkdir -p $(dir $@)
	python3 scripts/gen_ram_symbols64.py aliases $(ROOT) $@ $(RAM_SYNTAX)

# main.c defines gMain: its field aliases are defined next to it.
$(BUILD)/game/main.o: GAME_CPPFLAGS += -include $(BUILD)/ram_aliases.h
$(BUILD)/game/main.o: $(BUILD)/ram_aliases.h

$(TARGET): $(OBJS)
	$(CC) $(LDFLAGS) $(LINK_FLAGS) $(OBJS) $(LIBS) -o $@

ifeq ($(PLATFORM),nx)
$(BUILD)/pinballnx.nacp: Makefile product.mk
	$(DEVKITPRO)/tools/bin/nacptool --create "$(APP_TITLE)" "$(APP_AUTHOR)" "$(APP_VERSION)" $@

$(NRO): $(TARGET) $(BUILD)/pinballnx.nacp icon/icon.jpg $(BUNDLED_PACK) $(MENU_PACK) $(SFX_PACK) $(MUSIC_PACK) $(MODELS_PACK) $(BOARDS_PACK) $(ROOM_PACK)
	@mkdir -p $(BUILD)/romfs
	$(DEVKITPRO)/tools/bin/elf2nro $< $@ --icon=icon/icon.jpg --nacp=$(BUILD)/pinballnx.nacp \
		--romfsdir=$(BUILD)/romfs
endif

-include $(shell find $(BUILD) -name '*.d' 2>/dev/null)
