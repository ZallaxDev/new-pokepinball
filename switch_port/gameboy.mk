# The Game Boy tables (tools/gb_board/, src/nx_gameboy.c): mGBA's Game Boy core,
# kept in third_party/mgba, and the code that makes a whole table of what it plays.
# Compiled into every platform's game; it carries nothing of the cartridge.

MGBA_DIR := third_party/mgba
# (What mGBA's own build finds out about the system; every platform here has them
# but Windows, which has no POSIX locales. Apple's (macOS) declare those in
# xlocale.h, and have strlcpy: a macro there, which mGBA's own declaration would
# run into. No threads: the game runs it a frame at a time.)
MGBA_DEFS := -DM_CORE_GB -DMINIMAL_CORE=1 -DDISABLE_THREADING -DUSE_VFS_FILE \
	-DNDEBUG -D_GNU_SOURCE -DHAVE_STRDUP -DHAVE_STRNDUP \
	$(if $(filter win,$(PLATFORM)),,-DHAVE_LOCALTIME_R -DHAVE_LOCALE -DHAVE_STRTOF_L) \
	$(if $(filter mac,$(PLATFORM)),-DHAVE_XLOCALE -DHAVE_STRLCPY)
MGBA_CPPFLAGS := $(MGBA_DEFS) -isystem $(MGBA_DIR)/include $(if $(filter nx,$(PLATFORM)),-I$(LIBNX)/include) \
	$(if $(filter win,$(PLATFORM)),-include include/nx_win.h)
MGBA_SRCS := $(shell find $(MGBA_DIR)/src -name '*.c' | LC_ALL=C sort) $(MGBA_DIR)/version.c
MGBA_OBJS := $(patsubst $(MGBA_DIR)/%.c,$(BUILD)/mgba/%.o,$(MGBA_SRCS))
GB_BOARD_OBJS := $(patsubst %,$(BUILD)/gb_board/%.o,gb_board gb_physics gb_cry)
GAMEBOY_OBJS := $(MGBA_OBJS) $(GB_BOARD_OBJS)

# (Not this port's code: its warnings are its own.)
$(BUILD)/mgba/%.o: $(MGBA_DIR)/%.c gameboy.mk Makefile
	@mkdir -p $(dir $@)
	$(CC) $(PLATFORM_DEFS) $(MGBA_CPPFLAGS) -I$(MGBA_DIR)/src $(CFLAGS) $(OPT_CFLAGS) -fno-strict-aliasing -w -MMD -MP -c $< -o $@

$(GB_BOARD_OBJS): $(BUILD)/gb_board/%.o: tools/gb_board/%.c gameboy.mk Makefile
	@mkdir -p $(dir $@)
	$(CC) $(PLATFORM_DEFS) $(MGBA_CPPFLAGS) $(CFLAGS) $(OPT_CFLAGS) $(WARN) -MMD -MP -c $< -o $@

-include $(GAMEBOY_OBJS:.o=.d)

# Only this part, to try a platform's compiler on it.
.PHONY: gameboy
gameboy: $(GAMEBOY_OBJS)
