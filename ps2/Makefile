# OpenSpades PS2 port.
#
#   make          builds build/openspades.elf (needs ps2dev: PS2DEV, PS2SDK, GSKIT)
#   make host     builds build/host, the same game on a PC for testing
#   make clean
#
# WEBRTC=1 with either of the first two also joins a friend's game by its code. It needs
# webrtc/get.sh first, and a `make clean` when it changes.
#
# Both need PS2SDK (for its sound encoder), Python 3 with numpy and Pillow, and
# ffmpeg. Run `./downloadpak.sh` in Resources/ first: the models, sounds and fonts
# come from the package that it downloads.

BUILD := build
SRC   := ../Sources
RES   := ../Resources
MAP   := $(RES)/Maps/Title.vxl
PAK   ?= $(RES)/pak000-Nonfree.pak

# OpenSpades' own code, compiled as it is (GameMap and Math have small
# OPENSPADES_PS2 switches).
CORE := Client/GameMap Client/Player Client/World Client/Weapon Client/Grenade \
        Core/Math Core/Exception Core/IStream Core/MemoryStream Core/RandomAccessAdaptor \
        Core/VoxelModel \
        Client/NetClient Client/PieMenu Client/Teamplay Client/GameProperties Client/IGameMode Client/CTFGameMode \
        Client/TCGameMode Core/CP437 Core/DeflateStream \
        json/json_reader json/json_value json/json_writer
ENET := callbacks compress host list packet peer protocol
PORT := aim_assist app assets atmosphere audio block_mesh bodies bricks camera clouds controls controls_screen corpse damage_numbers dots effects flashes flashlights game grass \
        hittest_stub horizon hud key_names keyboard language lens_flare map_loader map_screen map_tracers map_wrapper menu messages \
        model network offline_game online_game online_screens pace pie_menu platform_stubs room server_list \
        settings shadow smoothing surface_map team_marks tint title_scene ui view_weapon water world_view

DEFS := -DOPENSPADES_PS2 -DNDEBUG
CXXSTD := -std=gnu++17 -fsingle-precision-constant
ifdef WEBRTC
include webrtc/webrtc.mk
DEFS += -DOPENSPADES_WEBRTC
endif
INCS   := -I. -Isrc/stubs -I$(SRC) -Isrc -I$(BUILD)/gen -I$(SRC)/ENet/include -I$(SRC)/json/include
GEN    := $(BUILD)/gen/assets.bin

ifeq ($(filter host,$(MAKECMDGOALS)),)
ifeq ($(MAKECMDGOALS),clean)
all:
else

EE_BIN  := $(BUILD)/openspades.elf
EE_OBJS := $(patsubst %,$(BUILD)/core/%.o,$(CORE)) \
           $(patsubst %,$(BUILD)/port/%.o,$(PORT) atomics_ps2 audio_ps2 gfx_ps2 main_ps2 math_ps2 memory_card_ps2 network_ps2) \
           $(BUILD)/map_data.o $(BUILD)/asset_data.o $(BUILD)/audsrv_irx.o \
           $(BUILD)/freesd_irx.o $(BUILD)/echo_irx.o $(BUILD)/vu_program.o \
           $(patsubst %,$(BUILD)/%_irx.o,ps2dev9 netman smap adapter_probe) \
           $(BUILD)/enet/enet_socket.o \
           $(patsubst %,$(BUILD)/enet/%.o,$(ENET))
EE_OBJS     += $(patsubst %,$(BUILD)/webrtc/%,$(WEBRTC_OBJS)) \
               $(if $(WEBRTC),$(BUILD)/webrtc/own/system_ps2.o)
EE_INCS     := $(INCS) -I$(GSKIT)/include -I$(PS2SDK)/ports/include
EE_CXXFLAGS := $(DEFS) $(CXXSTD) -include src/fast_math.h -MMD -MP -fexceptions -frtti -ffunction-sections -fdata-sections
# The compiler looks at the whole program at once (-flto). Among 28 players that saves
# about a tenth of the main processor's work, also because less code is in the cache's way.
EE_OPTFLAGS := -O2 -flto=auto
EE_DVP ?= dvp-as
EE_LDFLAGS  := -L$(GSKIT)/lib -L$(PS2SDK)/ports/lib -Wl,--gc-sections
EE_LINKFILE := $(BUILD)/linkfile
# our own code for the IOP: this, and echo.irx below
IOP_BIN      := $(BUILD)/adapter_probe.irx
IOP_OBJS     := adapter_probe.o imports.o
IOP_SRC_DIR  := src/iop/
IOP_INC_DIR  := src/iop/
IOP_OBJS_DIR := $(BUILD)/iop/
EE_LIBS     := -lz -lgskit -ldmakit -laudsrv -lpad -lmc -lnetman -lps2ip -lpatches -ldebug

all: $(BUILD)/stripped

# Without complete tables, every exception ends the program, which looks like a freeze.
$(BUILD)/stripped: $(EE_BIN)
	@$(EE_CXX:g++=objdump) -h $< | awk '$$2 == ".eh_frame" { print $$4 " r __EH_FRAME_BEGIN__" }' | \
	  grep . > $(BUILD)/tables && $(EE_CXX:g++=nm) $< | grep -q -f $(BUILD)/tables || \
	  { echo "the tables for exceptions are missing or incomplete" >&2; exit 1; }
	$(EE_STRIP) --strip-all $<
	@touch $@

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal_cpp
include $(PS2SDK)/samples/Makefile.iopglobal

# --gc-sections throws the tables for exceptions away unless the linker script asks for them.
# crtbegin.o says where they start, so it has to be the first, and crtend.o has their end.
$(EE_LINKFILE): $(PS2SDK)/ee/startup/linkfile Makefile
	@mkdir -p $(dir $@)
	sed 's/^\t\.gcc_except_table .*/\t.gcc_except_table ALIGN(128): { *(.gcc_except_table .gcc_except_table.*) }\n\t.eh_frame ALIGN(16): { KEEP(*crtbegin*.o(.eh_frame)) KEEP(*(EXCLUDE_FILE(*crtend*.o) .eh_frame)) KEEP(*(.eh_frame)) }/' $< > $@

$(EE_BIN): $(EE_LINKFILE)
# other flags need other objects
$(EE_OBJS): Makefile

# These have what the compiler itself asks for, which it does not find in files made with
# -flto. The others are only data.
$(BUILD)/port/atomics_ps2.o $(BUILD)/port/math_ps2.o: EE_CXXFLAGS += -fno-lto
$(BUILD)/map_data.o $(BUILD)/asset_data.o $(BUILD)/%_irx.o: EE_CFLAGS += -fno-lto

$(BUILD)/core/%.o: $(SRC)/%.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) $(EE_INCS) -c $< -o $@

$(BUILD)/port/%.o: src/%.cpp $(GEN)
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) $(EE_INCS) -c $< -o $@

$(BUILD)/port/gfx_ps2.o: $(BUILD)/gen/vu_program.h

$(BUILD)/gen/vu_program.h: tools/make_vu_program.py src/vu_layout.h
	@mkdir -p $(dir $@)
	python3 tools/make_vu_program.py --layout src/vu_layout.h \
	  --program $(BUILD)/gen/vu_program.vsm --header $@

$(BUILD)/vu_program.o: $(BUILD)/gen/vu_program.h
	$(EE_DVP) $(BUILD)/gen/vu_program.vsm -o $@

$(BUILD)/enet/%.o: $(SRC)/ENet/%.c
	@mkdir -p $(dir $@)
	$(EE_CC) $(EE_CFLAGS) $(DEFS) -MMD -MP -w $(EE_INCS) -c $< -o $@

$(BUILD)/enet/enet_socket.o: src/enet_socket.c
	@mkdir -p $(dir $@)
	$(EE_CC) $(EE_CFLAGS) $(DEFS) -MMD -MP $(EE_INCS) -c $< -o $@

$(eval $(call WEBRTC_RULES,$(BUILD)/webrtc,$(EE_CC),$(EE_CXX),$$(EE_CFLAGS) -ffunction-sections -fdata-sections -Iwebrtc/ps2 -I$(PS2SDK)/ee/include -I$(PS2SDK)/common/include))

# everything is built into the ELF, so nothing else has to be read from USB
$(BUILD)/map_data.c: $(MAP)
	@mkdir -p $(dir $@)
	$(PS2SDK)/bin/bin2c $< $@ map_vxl

$(BUILD)/asset_data.c: $(GEN)
	$(PS2SDK)/bin/bin2c $< $@ asset_pack

$(BUILD)/adapter_probe_irx.c: $(IOP_BIN)
	$(PS2SDK)/bin/bin2c $< $@ adapter_probe_irx

$(BUILD)/echo_irx.c: $(BUILD)/echo.irx
	$(PS2SDK)/bin/bin2c $< $@ echo_irx

$(BUILD)/echo.irx: $(BUILD)/iop/echo/echo.o $(BUILD)/iop/echo/imports.o
	$(IOP_C_COMPILE) -T$(IOP_LINKFILE) $(IOP_OPTFLAGS) -o $(BUILD)/iop/echo/echo.elf $^ $(IOP_LDFLAGS)
	$(IOP_STRIP) --strip-unneeded --remove-section=.pdr --remove-section=.comment \
	  --remove-section=.mdebug.abi32 --remove-section=.gnu.attributes $(BUILD)/iop/echo/echo.elf
	iopfixup $(IOP_SRXFIXUP_FLAGS) -o $@ $(BUILD)/iop/echo/echo.elf

$(BUILD)/iop/echo/echo.o $(BUILD)/port/audio_ps2.o: src/iop/echo/echo.h

$(BUILD)/iop/echo/imports.o: src/iop/echo/imports.lst src/iop/echo/irx_imports.h
	@mkdir -p $(dir $@)
	(echo '#include "echo/irx_imports.h"'; cat $<) > $(BUILD)/iop/echo/imports.c
	$(IOP_C_COMPILE) $(IOP_IETABLE_CFLAGS) -c $(BUILD)/iop/echo/imports.c -o $@

$(BUILD)/%_irx.c: $(PS2SDK)/iop/irx/%.irx
	@mkdir -p $(dir $@)
	$(PS2SDK)/bin/bin2c $< $@ $*_irx

$(BUILD)/%.o: $(BUILD)/%.c
	$(EE_CC) $(EE_CFLAGS) -c $< -o $@

endif
endif

$(GEN): tools/make_assets.py $(PAK)
	@mkdir -p $(dir $@)
	python3 tools/make_assets.py --resources $(RES) --pak $(PAK) \
	  --adpenc $(PS2SDK)/bin/adpenc --out $(dir $@)

TEXTS := $(BUILD)/gen/translations_gen.h
$(BUILD)/port/language.o $(BUILD)/host-obj/port/language.o: $(TEXTS)
$(TEXTS): tools/make_translations.py translations.txt
	@mkdir -p $(dir $@)
	python3 tools/make_translations.py translations.txt $@

$(PAK):
	@echo "$(PAK) is missing: run ./downloadpak.sh in Resources/ first" >&2
	@false

HOST_CXX ?= g++
HOST_CC ?= gcc
HOST_OBJS := $(patsubst %,$(BUILD)/host-obj/core/%.o,$(CORE)) \
             $(patsubst %,$(BUILD)/host-obj/port/%.o,$(PORT)) \
             $(patsubst %,$(BUILD)/host-obj/enet/%.o,$(ENET) unix) \
             $(patsubst %,$(BUILD)/host-obj/webrtc/%,$(WEBRTC_OBJS)) \
             $(if $(WEBRTC),$(BUILD)/host-obj/webrtc/own/system_host.o)
HOST_ENET := -DHAS_SOCKLEN_T -DHAS_FCNTL -DHAS_POLL -DHAS_INET_PTON -DHAS_INET_NTOP -DHAS_MSGHDR_FLAGS
HOST_FLAGS := $(DEFS) $(CXXSTD) -MMD -MP -O2 -g $(INCS)

host: $(BUILD)/host

$(BUILD)/host: $(HOST_OBJS) $(filter-out $(if $(WEBRTC),,host/webrtc_check.cpp),$(wildcard host/*.cpp))
	$(HOST_CXX) $(HOST_FLAGS) $^ -lz -o $@

$(BUILD)/host-obj/core/%.o: $(SRC)/%.cpp
	@mkdir -p $(dir $@)
	$(HOST_CXX) $(HOST_FLAGS) -c $< -o $@

$(BUILD)/host-obj/enet/%.o: $(SRC)/ENet/%.c
	@mkdir -p $(dir $@)
	$(HOST_CC) $(DEFS) $(HOST_ENET) -MMD -MP -O2 -g -w -I$(SRC)/ENet/include -c $< -o $@

$(BUILD)/host-obj/port/%.o: src/%.cpp $(GEN)
	@mkdir -p $(dir $@)
	$(HOST_CXX) $(HOST_FLAGS) -c $< -o $@

$(eval $(call WEBRTC_RULES,$(BUILD)/host-obj/webrtc,$(HOST_CC),$(HOST_CXX),-O2 -g))

clean:
	rm -rf $(BUILD)

-include $(EE_OBJS:.o=.d) $(HOST_OBJS:.o=.d)

.PHONY: all host clean
