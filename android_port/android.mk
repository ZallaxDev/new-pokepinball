# Android settings for switch_port/Makefile (PLATFORM=android), included by
# it: the game, its platform code and android_port/src as libmain.so for one
# ABI, built by the NDK's clang against SDL2 (android_port/scripts/build_sdl.sh)
# and OpenGL ES. android_port/scripts/build.sh runs it once per ABI.
#
#   make -C switch_port PLATFORM=android ANDROID_ABI=arm64-v8a -j16

ANDROID_ABI ?= arm64-v8a
# Android 8.0: AAudio, GLES 3.2 on most devices, 64-bit only ABIs below.
ANDROID_API ?= 26
NDK_VERSION ?= 27.2.12479018
ANDROID_HOME ?= $(HOME)/Android/Sdk
ANDROID_NDK_HOME ?= $(ANDROID_HOME)/ndk/$(NDK_VERSION)
NDK_BIN := $(ANDROID_NDK_HOME)/toolchains/llvm/prebuilt/linux-x86_64/bin

ifeq ($(ANDROID_ABI),arm64-v8a)
NDK_TRIPLE := aarch64-linux-android
ARCH := -fomit-frame-pointer
else ifeq ($(ANDROID_ABI),x86_64)
NDK_TRIPLE := x86_64-linux-android
ARCH :=
# clang assumes extern arrays of 16+ bytes are 16-byte aligned (movaps).
DATA64_ARRAY_ALIGN := 16
else
$(error ANDROID_ABI must be arm64-v8a or x86_64 (the game needs a 64-bit ABI))
endif

ifeq ($(wildcard $(NDK_BIN)/clang),)
$(error no NDK at $(ANDROID_NDK_HOME): run android_port/scripts/setup_sdk.sh)
endif

CC := $(NDK_BIN)/clang --target=$(NDK_TRIPLE)$(ANDROID_API)
NM := $(NDK_BIN)/llvm-nm
OBJCOPY := $(NDK_BIN)/llvm-objcopy
BUILD := build/android-$(ANDROID_ABI)$(IMPORT:%=-%)
PIC := -fPIC

SDL_DIR := $(ANDROID_PORT)/deps/SDL2
SDL_LIBDIR := $(ANDROID_PORT)/build/sdl/libs/$(ANDROID_ABI)
ifeq ($(wildcard $(SDL_DIR)/include/SDL.h),)
$(error no SDL2 source in $(SDL_DIR): run android_port/scripts/setup_sdk.sh)
endif

# NX_GLES: the GL backend on OpenGL ES (nx_gl.h, nx_gfx_gl.c).
PLATFORM_DEFS := -DNX_GLES
SDL_CFLAGS := -I$(SDL_DIR)/include -I$(ANDROID_PORT)/include
SDL_LIBS := -L$(SDL_LIBDIR) -lSDL2
LDFLAGS := -shared -Wl,-soname,libmain.so -Wl,--no-undefined -Wl,-z,max-page-size=16384 -g
LIBS := $(SDL_LIBS) -lGLESv3 -lEGL -llog -landroid -lz -lm
TARGET := $(BUILD)/libmain.so

GFX_BACKEND := gl
SHADER_LANG := gles
GFX_EXCLUDE := src/nx_gfx_dk.c

# The files the APK carries (assets/): shared by every ABI.
BUNDLE_DIR := $(ANDROID_PORT)/build/assets$(IMPORT:%=-%)
EXTRA_PLATFORM_SRCS := $(wildcard $(ANDROID_PORT)/src/*.c)
# clang knows no -fpermissive; the decomp's old C needs these left as warnings.
GAME_CFLAGS_EXTRA := -Wno-error=int-conversion -Wno-error=incompatible-pointer-types \
	-Wno-error=implicit-function-declaration -Wno-error=implicit-int -Wno-error=return-type
# Platform code is -Werror under GCC; these two clang-only warnings are
# about idioms it uses on purpose ({0}-style tables, wrapped string lines).
WARN_EXTRA := -Wno-missing-field-initializers -Wno-string-concatenation
