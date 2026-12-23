# Windows settings for switch_port/Makefile (PLATFORM=win), included by it:
# the PC game cross-built by MinGW-w64 in the Docker image (docker/Dockerfile
# has the compiler, its zlib and SDL2's MinGW build). The same SDL2 and
# OpenGL 4.3 code as Linux; what Windows does differently is in
# include/nx_win.h (forced into the platform code) and src/nx_http_win.c.
#
#   switch_port/docker/dk.sh 'make -C switch_port PLATFORM=win -j16 zip'
#   switch_port/docker/dk.sh 'make -C switch_port PLATFORM=win ROM_DATA=import -j16 zip'
#
# Like the Switch build it takes the tables' models and boards.pack from the
# host build (no Blender in the image): build host first.

MINGW := x86_64-w64-mingw32
CC := $(MINGW)-gcc
OBJCOPY := $(MINGW)-objcopy
NM := $(MINGW)-nm
WINDRES := $(MINGW)-windres
ARCH :=
PIC :=
SDL2_MINGW ?= /opt/sdl2-mingw
ifeq ($(wildcard $(SDL2_MINGW)/include/SDL2/SDL.h),)
$(error no SDL2 for MinGW in $(SDL2_MINGW): build in the Docker image (docker/dk.sh), rebuilt from docker/Dockerfile)
endif
PLATFORM_DEFS := -DNX_WINDOWS
SDL_CFLAGS := -I$(SDL2_MINGW)/include/SDL2 -include include/nx_win.h
# SDL2main: WinMain, and the arguments in UTF-8. -mwindows: no console.
SDL_LIBS := -L$(SDL2_MINGW)/lib -lmingw32 -lSDL2main -lSDL2
LDFLAGS := -g -mwindows -static-libgcc
# zlib and winpthreads (clock_gettime) linked in: only SDL2.dll goes beside the
# program. Windows' own HTTPS for the models' download (nx_http_win.c).
LIBS := $(SDL_LIBS) -l:libz.a -l:libwinpthread.a -lm $(if $(IMPORT),-lwinhttp -lcomdlg32 -lole32)
TARGET := $(BUILD)/pinballnx.exe
GFX_BACKEND := gl
SHADER_LANG := gl
GFX_EXCLUDE := src/nx_gfx_dk.c
# x86-64 compilers may assume large extern arrays are 16-byte aligned.
DATA64_ARRAY_ALIGN := 16

# The manifest (UTF-8 for the C library's file names), the icon and the
# program's name and version, linked in.
WIN_RES := $(BUILD)/platform/nx_win_res.o
$(BUILD)/pinballnx.manifest: windows/pinballnx.manifest.in product.mk
	@mkdir -p $(dir $@)
	sed 's/@VERSION@/$(GAME_VERSION)/' $< > $@
$(WIN_RES): windows/pinballnx.rc $(BUILD)/pinballnx.manifest $(BUILD)/nx_version.h icon/icon.ico
	@mkdir -p $(dir $@)
	$(WINDRES) -c 65001 -I $(BUILD) -I icon $< -o $@

# The ZIP (its rule is in the Makefile, after what it carries): the program,
# SDL2.dll, the files it carries, a README and SDL2's licence. Only the import
# build's can be given to anyone: the other carries the game's data, and its
# name says so.
WIN_ZIP_NAME := $(GAME_SLUG)-windows$(if $(IMPORT),,-private)
WIN_ZIP := $(BUILD)/$(WIN_ZIP_NAME).zip
# The program in it without its debugging information (the build's keeps it).
WIN_EXE := $(BUILD)/stripped/pinballnx.exe
$(WIN_EXE): $(TARGET)
	@mkdir -p $(dir $@)
	$(MINGW)-strip -o $@ $<
