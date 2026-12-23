# The Linux AppImage's settings for switch_port/Makefile (PLATFORM=linux),
# included by it: the PC game as PLATFORM=host builds it, but in its own Docker
# image (docker/linux/Dockerfile, Ubuntu 22.04), so that it runs on any Linux
# with glibc 2.35 or later, and with nothing of the system linked but the C
# library: SDL2, curl, OpenSSL and zlib are in the program.
#
#   docker build --network=host -t pinballnx-linux switch_port/docker/linux     (once)
#   PINBALLNX_IMAGE=pinballnx-linux switch_port/docker/dk.sh 'make -C switch_port PLATFORM=linux ROM_DATA=import -j16 appimage'
#
# Like the Windows build it takes the tables' models and boards.pack from the
# host build (no Blender in the image): build host first. The AppImage's rule
# is in the Makefile, after what it carries; its folder is made by
# scripts/appimage.sh.

SDL2_LINUX ?= /opt/sdl2
CURL_LINUX ?= /opt/curl
APPIMAGE_RUNTIME ?= /opt/appimage/runtime-x86_64
APPIMAGE_LICENSES ?= /opt/licenses
ifeq ($(wildcard $(SDL2_LINUX)/bin/sdl2-config),)
$(error no SDL2 in $(SDL2_LINUX): build in the pinballnx-linux image (docker/linux/Dockerfile))
endif
CC := gcc
OBJCOPY := objcopy
NM := nm
ARCH :=
PIC := -fno-pie
# NX_XDG_DATA: the data in ~/.local/share (nx_platform.c); NX_FIND_CA: the
# system's certificates for curl (nx_http.c).
PLATFORM_DEFS := -DNX_XDG_DATA -DNX_FIND_CA -DCURL_STATICLIB
SDL_CFLAGS := $(shell $(SDL2_LINUX)/bin/sdl2-config --cflags) -I$(CURL_LINUX)/include
SDL_LIBS := $(shell $(SDL2_LINUX)/bin/sdl2-config --static-libs)
LDFLAGS := -no-pie -g -static-libgcc
LIBS := $(SDL_LIBS) -l:libz.a -lm
CURL_LIBS := $(CURL_LINUX)/lib/libcurl.a -l:libssl.a -l:libcrypto.a -ldl -lpthread
TARGET := $(BUILD)/pinballnx
GFX_BACKEND := gl
SHADER_LANG := gl
GFX_EXCLUDE := src/nx_gfx_dk.c
DATA64_ARRAY_ALIGN := 16

# The AppImage (only the import build's can be given to anyone: the other
# carries the game's data, and its name says so), and the program in it
# without its debugging information (the build's keeps it).
APPIMAGE_NAME := $(GAME_SLUG)-linux-x86_64$(if $(IMPORT),,-private)
APPIMAGE := $(BUILD)/$(APPIMAGE_NAME).AppImage
LINUX_EXE := $(BUILD)/stripped/pinballnx
$(LINUX_EXE): $(TARGET)
	@mkdir -p $(dir $@)
	strip -o $@ $<
