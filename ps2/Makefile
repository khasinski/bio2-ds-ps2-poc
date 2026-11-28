# Resident Evil 2 DS -> PS2 native port: EE build.
#
# Run from the repository root through ps2/build.sh (it starts the ps2dev/ps2dev container):
#   ps2/build.sh                 disc 1 (Leon)
#   ps2/build.sh DISC=2          disc 2 (Claire)
#   ps2/build.sh objs            compile only
#   ps2/build.sh clean
#   ps2/build.sh WARN=1          show compiler warnings for the game code
#
# Output: build/ps2/DISC<n>/  - one .o per game unit (same unit list and -D flags as the PS1
# Makefile, see ps2/units.awk) and bio2.elf: main executable + all overlays + the PSY-Q mocks.

DISC   ?= 1
ifeq ($(DEBUG),1)
BUILD_SUFFIX := /debug
else ifeq ($(TRACE),1)
BUILD_SUFFIX := /trace
endif
OUT    ?= build/ps2/DISC$(DISC)$(BUILD_SUFFIX)
.DEFAULT_GOAL := all

EE_PREFIX = mips64r5900el-ps2-elf-
CC        = $(EE_PREFIX)gcc
LD        = $(EE_PREFIX)gcc

PS2SDK   ?= /usr/local/ps2dev/ps2sdk

ifeq ($(DISC),2)
DISCOPT = -DDISC2
else ifeq ($(DISC),1)
DISCOPT =
else
$(error DISC must be 1 or 2)
endif

# Game code and the PSY-Q mock layer: PS1-era C. gnu89 keeps K&R-style "()" declarations and
# implicit int meaning what they meant in 1998; -fpermissive downgrades GCC 14+'s new
# hard errors (int<->pointer, incompatible pointer types) back to warnings; -fcommon keeps
# tentative definitions shared across units as PSYLINK did; -fno-strict-aliasing and -fwrapv
# because the decompiled code type-puns and relies on two's-complement wraparound everywhere.
# -fno-builtin-catan/csin/ccos: those are PSY-Q fixed-point trig functions, not the C99 complex
# builtins GCC would otherwise assume. -fno-aggressive-loop-optimizations: a few loops index one
# element past their array (EM25.C, STATUS.C); GCC 2.7 compiled them literally, GCC 15 would use
# the undefined behaviour to rewrite them.
# Warnings are off by default (thousands, mostly int<->pointer casts); WARN=1 shows them.
GAME_CFLAGS  = -D_EE -DPLATFORM_PS2 $(DISCOPT) -O2 -G0 -std=gnu89 -fpermissive -fcommon \
               -fno-strict-aliasing -fwrapv -fno-builtin-printf -fno-builtin-catan -fno-builtin-csin \
               -fno-builtin-ccos -fno-aggressive-loop-optimizations $(if $(filter 1,$(WARN)),,-w)
GAME_INCS    = -Ips2/include/psyq -Ips2/include/bridge -iquote Bio2/prog
# The game's Copy() (SCE1.C, the scenario "copy" opcode) collides with the PS2SDK kernel
# syscall stub of the same name pulled in by crt0; renamed for the game units only.
GAME_CFLAGS += -DCopy=bio2_Copy
# printf from game and mock code goes to the EE serial port (ps2/src/native/ps2_log.c)
GAME_CFLAGS += -Dprintf=psx_printf
# EXTRA supplies additional compiler flags to game and platform code.
GAME_CFLAGS += $(EXTRA)
DEPFLAGS     = -MMD -MP
# DEBUG=1: record every game function entry (ps2/src/native/ps2_trace.c) for stall diagnosis
ifeq ($(DEBUG),1)
GAME_UNIT_EXTRA = -finstrument-functions
endif
# TRACE=1: instrument only the in-game core units (much cheaper than DEBUG=1)
ifeq ($(TRACE),1)
TRACE_UNITS ?= PLAYER PL_WEP PL_WEP2 SCA SND ROOM GAME MAIN SUB JOINT ROOT_CK SCE0 SCE1 SCE2 SCE_AT \
               PC_SYS PC_EVENT CD OM OMA OBA EM_SUB EM_SUB2 EM_SET DOOR STATUS MD_SUB SABUN
endif
unit_extra = $(if $(filter $(1),$(TRACE_UNITS)),-finstrument-functions,$(GAME_UNIT_EXTRA))

# PS2-native glue (entry point, logging): PS2SDK headers only, never the PSY-Q directory
# (KERNEL.H/LIBGS.H/LIBPAD.H would shadow PS2SDK's kernel.h/libgs.h/libpad.h on the
# case-insensitive mount).
NATIVE_CFLAGS = -D_EE -O2 -G0 -Wall $(EXTRA)
NATIVE_INCS   = -I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include -Ips2/include/bridge

LDFLAGS  = -T$(PS2SDK)/ee/startup/linkfile -L$(PS2SDK)/ee/lib -Wl,-zmax-page-size=128 \
           -Wl,--gc-sections
LIBS     = -lmc -lcdvd -lsdr -laudsrv -lgraph -ldma -ldebug -lpad -lpatches -leedebug -lkernel -lc -lm -lgcc

$(OUT)/units.mk: Makefile ps2/units.awk
	@mkdir -p $(dir $@)
	@set -e; tmp=$$(mktemp "$@.XXXXXX"); trap 'rm -f "$$tmp"' EXIT; \
	    awk -f ps2/units.awk Makefile > "$$tmp"; mv "$$tmp" "$@"

include $(OUT)/units.mk

OVERLAYS   = $(sort $(foreach u,$(UNITS),$(OVL_$(u))))
GAME_OBJS  = $(foreach u,$(UNITS),$(OUT)/obj/$(u).o)

MOCK_SRCS  = $(wildcard ps2/src/mock/*.c)
MOCK_OBJS  = $(patsubst ps2/src/mock/%.c,$(OUT)/mock/%.o,$(MOCK_SRCS))
NATIVE_SRCS := $(wildcard ps2/src/native/*.c)
ifneq ($(BUILD_SUFFIX),)
GAME_CFLAGS += -DPS2_DIAGNOSTICS
NATIVE_CFLAGS += -DPS2_DIAGNOSTICS
LDFLAGS += -Wl,--wrap=memcpy
else
NATIVE_SRCS := $(filter-out $(addprefix ps2/src/native/,gs_prof.c ps2_debug.c ps2_exc.c ps2_trace.c),$(NATIVE_SRCS))
endif
IOP_MODULES := audsrv libsd sdrdrv mcserv
IOP_OBJECTS := $(addprefix $(OUT)/native/,$(addsuffix _irx.o,$(IOP_MODULES)))
NATIVE_OBJS = $(patsubst ps2/src/native/%.c,$(OUT)/native/%.o,$(NATIVE_SRCS)) $(IOP_OBJECTS)

.PHONY: all objs elf clean report
all: elf report

objs: $(GAME_OBJS) $(MOCK_OBJS) $(NATIVE_OBJS)

# one compile rule per game unit, with that unit's own -D flags
define UNIT_RULE
$(OUT)/obj/$(1).o: $(SRC_$(1)) $(OUT)/units.mk ps2/Makefile
	@mkdir -p $$(dir $$@)
	@echo "  CC   $(1)  ($(SRC_$(1))$(if $(OVL_$(1)), -> overlay $(OVL_$(1)))$(if $(DEFS_$(1)), $(DEFS_$(1))))"
	@$(CC) -x c $(GAME_CFLAGS) $(call unit_extra,$(1)) $(DEPFLAGS) $(DEFS_$(1)) $(GAME_INCS) -c $$< -o $$@
endef
$(foreach u,$(UNITS),$(eval $(call UNIT_RULE,$(u))))

$(OUT)/mock/%.o: ps2/src/mock/%.c
	@mkdir -p $(dir $@)
	@echo "  CC   mock/$*"
	@$(CC) $(GAME_CFLAGS) $(DEPFLAGS) $(GAME_INCS) -c $< -o $@

# Embed the audio drivers and the legacy memory-card server supplied by PS2SDK.
$(OUT)/native/mcserv_irx.c: $(PS2SDK)/iop/irx/mcserv-old.irx
$(OUT)/native/audsrv_irx.c: $(PS2SDK)/iop/irx/audsrv.irx
$(OUT)/native/libsd_irx.c:  $(PS2SDK)/iop/irx/libsd.irx
$(OUT)/native/sdrdrv_irx.c: $(PS2SDK)/iop/irx/sdrdrv.irx

$(IOP_OBJECTS:.o=.c):
	@mkdir -p $(dir $@)
	@bin2c $< $@ $(basename $(notdir $@)) >/dev/null

$(IOP_OBJECTS): $(OUT)/native/%.o: $(OUT)/native/%.c
	@$(CC) $(NATIVE_CFLAGS) -c $< -o $@

$(OUT)/native/%.o: ps2/src/native/%.c
	@mkdir -p $(dir $@)
	@echo "  CC   native/$*"
	@$(CC) $(NATIVE_CFLAGS) $(DEPFLAGS) $(NATIVE_INCS) -c $< -o $@

# One ELF holds the main executable and every overlay: no two units define the same global
# symbol, so the PS1 overlay groups (loaded from CD into shared fixed addresses) can all be
# linked in at once on the PS2. The PS1 overlay load areas the game still addresses by symbol
# (_TITLE_obj..., EM_BIN_0_id) point at the same offsets inside psx_ram, the PS1 RAM stand-in.
OVL_ADDR_TITLE    = 0x190000
OVL_ADDR_DIEDEMO  = 0x190000
OVL_ADDR_ENDING   = 0x11A000
OVL_ADDR_MEM_CARD = 0x1BFA18
OVL_ADDR_SELECT   = 0x1BFA18
OVL_ADDR_CONFIG   = 0x1BFA18
OVL_ADDR_OPENING  = 0x1BFA18
OVL_ADDR_STAGE1   = 0x11A000
OVL_ADDR_RESULT   = 0x158000
OVL_ADDR_EM_BIN_0 = 0x100000

OVL_DEFSYMS = $(foreach o,TITLE DIEDEMO ENDING MEM_CARD SELECT CONFIG OPENING STAGE1 RESULT, \
                -Wl,--defsym=_$(o)_obj=psx_ram+$(OVL_ADDR_$(o))) \
              -Wl,--defsym=EM_BIN_0_id=psx_ram+$(OVL_ADDR_EM_BIN_0)

elf: $(OUT)/bio2.elf

$(OUT)/bio2.elf: ps2/Makefile $(GAME_OBJS) $(MOCK_OBJS) $(NATIVE_OBJS)
	@echo "  LD   $@"
	@$(LD) $(LDFLAGS) -o $@ $(GAME_OBJS) $(MOCK_OBJS) $(NATIVE_OBJS) $(OVL_DEFSYMS) \
	    -Wl,-Map,$(OUT)/bio2.map $(LIBS)

report: $(OUT)/bio2.elf
	@echo
	@echo "bio2.elf: $$(stat -c %s $(OUT)/bio2.elf) bytes; $(words $(UNITS)) game units ($(words $(OVERLAYS)) PS1 overlays linked in)"

clean:
	rm -rf $(OUT)

-include $(GAME_OBJS:.o=.d) $(MOCK_OBJS:.o=.d) $(NATIVE_OBJS:.o=.d)
