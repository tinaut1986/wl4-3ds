#---------------------------------------------------------------------------------
# Wario Land 4 3DS: the Nintendo 3DS build (devkitARM, libctru, citro3d, citro2d).
#
#   make              the CIA (and the ELF)
#   make clean
#
# There is no 3DSX: the game's data symbols are absolute addresses (the ROM at 0x08000000, RAM in
# the GBA block), which the 3DSX's relocatable format cannot hold, and the Homebrew Launcher
# would not give the game the memory map it needs anyway.
#
# The game is the decompilation's src/ built natively (PORTABLE + WL4_3DS), with the PC port's
# runtime (port/src) and this directory's frontend. See platform/3ds/README.md.
#---------------------------------------------------------------------------------

ifeq ($(strip $(DEVKITPRO)),)
  DEVKITPRO := /opt/devkitpro
endif
ifeq ($(strip $(DEVKITARM)),)
  DEVKITARM := $(DEVKITPRO)/devkitARM
endif

CTRULIB   := $(DEVKITPRO)/libctru
PORTLIBS  := $(DEVKITPRO)/portlibs/3ds
CC        := $(DEVKITARM)/bin/arm-none-eabi-gcc
LD        := $(DEVKITARM)/bin/arm-none-eabi-gcc
READELF   := $(DEVKITARM)/bin/arm-none-eabi-readelf
OBJDUMP   := $(DEVKITARM)/bin/arm-none-eabi-objdump
PICASSO   := $(DEVKITPRO)/tools/bin/picasso
BIN2S     := $(DEVKITPRO)/tools/bin/bin2s
PYTHON    ?= python3

ROOT      := $(abspath $(CURDIR)/../..)
BUILD     := $(CURDIR)/build
TARGET    := $(CURDIR)/wl4-3ds

ifeq ($(strip $(TMP)),)
  export TMP  := $(BUILD)/tmp
  export TEMP := $(BUILD)/tmp
  $(shell mkdir -p $(BUILD)/tmp)
endif

# vX.Y.Z from an exact tag, else X.Y.Z-dev.N+hash from the release branch (tools/version.sh).
VERSION   ?= $(shell sh $(CURDIR)/tools/version.sh)
CHANNEL   ?= dev

APP_TITLE        := Wario Land 4 3DS
APP_DESCRIPTION   = $(shell printf '%s %s' "Native 3DS port of Wario Land 4" "$(VERSION)" | cut -c1-64)
APP_AUTHOR       := Tinaut1986 (TsilaAllaoui decomp)

#---------------------------------------------------------------------------------
# Sources
#---------------------------------------------------------------------------------

# The game: src/ without the ROM data in src/data/ (read from the player's ROM), except the
# function pointer tables there, which hold native addresses (as CMakeLists.txt does).
SRCS_GAME := $(shell find $(ROOT)/src -type f -name '*.c' -not -path '$(ROOT)/src/data/*') \
	$(ROOT)/src/data/color_fading_pointers.c \
	$(ROOT)/src/data/stage_end_pointers.c \
	$(ROOT)/src/data/tile_fn_pointers.c \
	$(ROOT)/port/src/m4a_native.c \
	$(ROOT)/port/src/rumble_snapshot.c \
	$(ROOT)/port/src/view.c \
	$(ROOT)/port/src/wide_room.c \
	$(ROOT)/port/src/bench.c

# The PC port's runtime that the 3DS shares.
SRCS_RUNTIME := \
	$(ROOT)/port/src/audio.c \
	$(ROOT)/port/src/bios.c \
	$(ROOT)/port/src/frame.c \
	$(ROOT)/port/src/game_thread.c \
	$(ROOT)/port/src/gba_functions.c \
	$(ROOT)/port/src/gba_io.c \
	$(ROOT)/port/src/gba_runtime.c \
	$(ROOT)/port/src/input_script.c \
	$(ROOT)/port/src/md5.c \
	$(ROOT)/port/src/rom.c \
	$(ROOT)/port/src/rom_validate.c \
	$(ROOT)/port/src/save.c \
	$(ROOT)/port/src/save_state.c \
	$(ROOT)/port/generated/gba_functions.c \
	$(ROOT)/port/generated/gba_stubs.c \
	$(ROOT)/port/generated/lz77_sources.c

SRCS_3DS := $(wildcard $(CURDIR)/source/*.c) $(wildcard $(CURDIR)/source/gpu/*.c)
ASMS_3DS := $(wildcard $(CURDIR)/source/*.s)

# The GPU renderer's vertex shader, compiled and embedded (its header is generated).
SHADER_PICA := $(CURDIR)/source/gpu/ppu_gpu_3ds.v.pica
SHADER_BIN  := $(BUILD)/ppu_gpu_3ds_shader.shbin
SHADER_HDR  := $(BUILD)/ppu_gpu_3ds_shader_shbin.h
SHADER_ASM  := $(BUILD)/ppu_gpu_3ds_shader_shbin.s

# The game's data symbols, moved into the GBA block (include/gba/gba_hw.h).
SYMBOLS_ASM := $(BUILD)/gba_symbols_3ds.s

#---------------------------------------------------------------------------------
# Flags
#---------------------------------------------------------------------------------

# Game code is built as ARM, not Thumb: the I/O trap decodes the faulting load or store
# (source/arm_access.c), and only ARM encodings are handled.
ARCH     := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft -marm
# MODE1_GBA_*: the GPU renderer's capacity, the 400x240 of Full View (port/include/port/view.h);
# each frame gives its own size.
DEFINES  := -D__3DS__ -DPORTABLE -DWL4_3DS -DVERSION_US -DMODE1_GBA_WIDTH=400 -DMODE1_GBA_HEIGHT=240 \
            -DWL4_3DS_VERSION='"$(VERSION)"' -DWL4_3DS_CHANNEL='"$(CHANNEL)"' -DPORT_AUDIO_RATE=32768 -DPORT_SAVE_SLICES=8
# FTP=1: the in-game FTP server on port 5000 with SITE INSTALL and the remote control
# (source/ftp_server_3ds.h). On while the port is in development; docs/PLAN.md P6.2 decides how
# a release build offers it.
FTP ?= 1
ifeq ($(FTP),1)
DEFINES  += -DWL4_3DS_FTP
endif
# PROFILE=1 (with FTP): the renderer's phase timing (PPU_GPU3DS_PROFILE) for SITE PHASES. Its
# timestamps are system calls, some per decoded tile, so it slows the build it measures a little;
# for measuring only.
ifeq ($(PROFILE),1)
DEFINES  += -DPPU_GPU3DS_PROFILE
endif
INCLUDES := -I$(ROOT)/include -I$(ROOT)/port/include -I$(ROOT)/port/third_party/minicoro \
            -I$(CURDIR)/source -I$(CURDIR)/source/gpu -I$(BUILD) -I$(CTRULIB)/include -I$(PORTLIBS)/include
CFLAGS_COMMON := -O2 -g -fomit-frame-pointer -mword-relocations -ffunction-sections -fdata-sections \
            $(ARCH) $(DEFINES) $(INCLUDES)

# Ours: the 3DS frontend.
CFLAGS   := $(CFLAGS_COMMON) -std=gnu11 -Wall -Wextra -Wno-unused-parameter

# The PC port's runtime: as it is built on the PC.
CFLAGS_RUNTIME := $(CFLAGS_COMMON) -std=gnu11 -Wall -Wno-unused-parameter -Wno-sign-compare

# The decompiled game, with agbcc's semantics (CMakeLists.txt, wl4_game_flags): unsigned char,
# no type-based aliasing, wrapping signed overflow, dereferenceable null pointers. GCC 14 made
# some old-C diagnostics errors; the decompilation is old C, and the PC port's clang build only
# warns about them, so they are warnings here too.
# No dead store elimination: the game fills memory by DMA from a local variable, and the store that gives
# it its value looks unread to GCC (the DMA's registers only get its address as a number). It dropped
# the last one of a function, and that DMA filled with the value before (the car in the dark, in the intro).
CFLAGS_GAME := $(CFLAGS_COMMON) -std=gnu89 -funsigned-char -fno-strict-aliasing -fwrapv \
            -fno-delete-null-pointer-checks -fno-tree-dse -fno-dse -fpermissive -w \
            -Werror=return-type -Werror=implicit-function-declaration

LDFLAGS  := -specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(BUILD)/wl4-3ds.map -Wl,--gc-sections
LIBS     := -L$(CTRULIB)/lib -L$(PORTLIBS)/lib -lcitro2d -lcitro3d -lctru -lm

MAKEROM    ?= $(firstword $(wildcard $(CURDIR)/tools/bin/makerom) $(shell which makerom 2>/dev/null))
BANNERTOOL ?= $(firstword $(wildcard $(CURDIR)/tools/bin/bannertool) $(shell which bannertool 2>/dev/null))

CIA_VERSION = $(shell echo '$(VERSION)' | awk '{ M = m = u = 0; if (match($$0, /[0-9]+\.[0-9]+(\.[0-9]+)?/)) { n = split(substr($$0, RSTART, RLENGTH), v, "."); M = v[1] + 0; m = v[2] + 0; if (n > 2) u = v[3] + 0 } if (M > 63) M = 63; if (m > 63) m = 63; if (u > 15) u = 15; printf "-major %d -minor %d -micro %d", M, m, u }')

#---------------------------------------------------------------------------------
# Objects
#---------------------------------------------------------------------------------

obj_of = $(patsubst $(ROOT)/%,$(BUILD)/obj/%,$(1:.c=.o))
OBJS_GAME    := $(call obj_of,$(SRCS_GAME))
OBJS_RUNTIME := $(call obj_of,$(SRCS_RUNTIME))
OBJS_3DS     := $(call obj_of,$(SRCS_3DS))
OBJS_ASM     := $(patsubst $(ROOT)/%,$(BUILD)/obj/%,$(ASMS_3DS:.s=.o)) $(BUILD)/obj/gba_symbols_3ds.o \
                $(BUILD)/obj/ppu_gpu_3ds_shader_shbin.o
OBJS         := $(OBJS_GAME) $(OBJS_RUNTIME) $(OBJS_3DS) $(OBJS_ASM)

.PHONY: all clean cia elf print-version
.SUFFIXES:

all: $(TARGET).cia

cia: $(TARGET).cia
elf: $(TARGET).elf

print-version:
	@echo $(VERSION)

$(SYMBOLS_ASM): $(ROOT)/port/generated/gba_symbols.s $(ROOT)/include/gba/gba_hw.h $(CURDIR)/tools/translate_symbols.py
	@mkdir -p $(dir $@)
	@$(PYTHON) $(CURDIR)/tools/translate_symbols.py $(ROOT)/include/gba/gba_hw.h $< $@

$(BUILD)/obj/gba_symbols_3ds.o: $(SYMBOLS_ASM)
	@mkdir -p $(dir $@)
	@$(CC) $(ARCH) -c $< -o $@

$(OBJS_GAME): $(BUILD)/obj/%.o: $(ROOT)/%.c
	@mkdir -p $(dir $@)
	@echo "CC  $*.c"
	@$(CC) -MMD -MP $(CFLAGS_GAME) -c $< -o $@

$(OBJS_RUNTIME): $(BUILD)/obj/%.o: $(ROOT)/%.c
	@mkdir -p $(dir $@)
	@echo "CC  $*.c"
	@$(CC) -MMD -MP $(CFLAGS_RUNTIME) -c $< -o $@

$(SHADER_BIN): $(SHADER_PICA)
	@mkdir -p $(dir $@)
	@echo "PICA $(notdir $<)"
	@$(PICASSO) -o $@ $<

$(SHADER_HDR) $(SHADER_ASM) &: $(SHADER_BIN)
	@$(BIN2S) -a 4 -H $(SHADER_HDR) $< > $(SHADER_ASM)

$(BUILD)/obj/ppu_gpu_3ds_shader_shbin.o: $(SHADER_ASM)
	@mkdir -p $(dir $@)
	@$(CC) $(ARCH) -c $< -o $@

$(OBJS_3DS): $(BUILD)/obj/%.o: $(ROOT)/%.c | $(SHADER_HDR)
	@mkdir -p $(dir $@)
	@echo "CC  $*.c"
	@$(CC) -MMD -MP $(CFLAGS) -c $< -o $@

# The files that carry the version are compiled again when it changes: a commit alone changes it, and
# bench.csv, the save states and the menu kept the version of their own last change.
VERSION_STAMP := $(BUILD)/version.txt
$(shell mkdir -p $(BUILD); [ "$$(cat $(VERSION_STAMP) 2>/dev/null)" = "$(VERSION) $(CHANNEL)" ] || \
	echo "$(VERSION) $(CHANNEL)" > $(VERSION_STAMP))
$(addprefix $(BUILD)/obj/platform/3ds/source/,bench_3ds.o bottom_3ds.o main_3ds.o states_3ds.o): $(VERSION_STAMP)

$(BUILD)/obj/platform/3ds/source/%.o: $(CURDIR)/source/%.s
	@mkdir -p $(dir $@)
	@echo "AS  $*.s"
	@$(CC) $(ARCH) -mfpu=vfpv2 -c $< -o $@

$(TARGET).elf: $(OBJS)
	@echo "LD  $(notdir $@)"
	@printf '%s\n' $(OBJS) > $(BUILD)/objects.rsp
	@$(LD) $(LDFLAGS) @$(BUILD)/objects.rsp $(LIBS) -o $@
	@# The image must end below 0x02000000: GBA addresses start there, and the translation
	@# tells them from host ones by range (include/gba/gba_hw.h).
	@$(READELF) -lW $@ | $(PYTHON) -c "import sys; e = max(int(f[2], 16) + int(f[5], 16) for f in (l.split() for l in sys.stdin) if f and f[0] == 'LOAD'); print('    image ends at 0x%08X' % e); sys.exit(e > 0x02000000)"
	@# The game's accesses to the I/O registers, for the program to patch at start.
	@$(PYTHON) $(CURDIR)/tools/io_sites.py $(OBJDUMP) $@

$(BUILD)/wl4-3ds.smdh: $(CURDIR)/assets/icon-48.png
	@$(BANNERTOOL) makesmdh -s "$(APP_TITLE)" -l "$(APP_DESCRIPTION)" -p "$(APP_AUTHOR)" -i $< -o $@

$(BUILD)/banner.bnr: $(CURDIR)/assets/banner.png $(CURDIR)/assets/banner.wav
	@$(BANNERTOOL) makebanner -i $(CURDIR)/assets/banner.png -a $(CURDIR)/assets/banner.wav -o $@

$(TARGET).cia: $(TARGET).elf $(BUILD)/wl4-3ds.smdh $(BUILD)/banner.bnr
	@echo "CIA $(notdir $@) ($(VERSION))"
	@$(MAKEROM) -f cia -o $@ -elf $(TARGET).elf -rsf $(CURDIR)/cia/wl43ds.rsf $(CIA_VERSION) \
		-icon $(BUILD)/wl4-3ds.smdh -banner $(BUILD)/banner.bnr -DAPP_ROMFS=$(CURDIR)/romfs

clean:
	@rm -rf $(BUILD) $(TARGET).elf $(TARGET).cia

-include $(shell find $(BUILD)/obj -name '*.d' 2>/dev/null)
