# OpenSpades PS2 port.
#
#   make          builds build/openspades.elf (needs ps2dev: PS2DEV, PS2SDK, GSKIT)
#   make host     builds build/host, the same game on a PC for testing
#   make clean

BUILD := build
SRC   := ../Sources
MAP   := ../Resources/Maps/Title.vxl

# OpenSpades' own code, compiled as it is (GameMap and Math have small
# OPENSPADES_PS2 switches).
CORE := Client/GameMap Client/Player Client/World Client/Weapon Client/Grenade \
        Core/Math Core/Exception Core/IStream Core/MemoryStream Core/RandomAccessAdaptor
PORT := game render hud map_wrapper hittest_stub platform_stubs

DEFS := -DOPENSPADES_PS2 -DNDEBUG
CXXSTD := -std=gnu++17 -fsingle-precision-constant

ifeq ($(filter host,$(MAKECMDGOALS)),)
ifeq ($(MAKECMDGOALS),clean)
all:
else

EE_BIN  := $(BUILD)/openspades.elf
EE_OBJS := $(patsubst %,$(BUILD)/core/%.o,$(CORE)) \
           $(patsubst %,$(BUILD)/port/%.o,$(PORT) main_ps2) \
           $(BUILD)/map_data.o
EE_INCS     := -I$(SRC) -I$(GSKIT)/include -Isrc
EE_CXXFLAGS := $(DEFS) $(CXXSTD) -fexceptions -frtti -ffunction-sections -fdata-sections
EE_OPTFLAGS := -O3
EE_LDFLAGS  := -L$(GSKIT)/lib -Wl,--gc-sections
EE_LIBS     := -lgskit -ldmakit -lpad -lpatches -ldebug

all: $(EE_BIN)
	$(EE_STRIP) --strip-all $(EE_BIN)

include $(PS2SDK)/samples/Makefile.pref
include $(PS2SDK)/samples/Makefile.eeglobal_cpp

$(BUILD)/core/%.o: $(SRC)/%.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) $(EE_INCS) -c $< -o $@

$(BUILD)/port/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(EE_CXX) $(EE_CXXFLAGS) $(EE_INCS) -c $< -o $@

# the map is built into the ELF, so nothing else has to be read from USB
$(BUILD)/map_data.c: $(MAP)
	@mkdir -p $(dir $@)
	$(PS2SDK)/bin/bin2c $< $@ map_vxl

$(BUILD)/map_data.o: $(BUILD)/map_data.c
	$(EE_CC) $(EE_CFLAGS) -c $< -o $@

endif
endif

HOST_CXX ?= g++
HOST_OBJS := $(patsubst %,$(BUILD)/host-obj/core/%.o,$(CORE)) \
             $(patsubst %,$(BUILD)/host-obj/port/%.o,$(PORT))
HOST_FLAGS := $(DEFS) $(CXXSTD) -O2 -g -I$(SRC) -Isrc

host: $(BUILD)/host

$(BUILD)/host: $(HOST_OBJS) host/host_main.cpp
	$(HOST_CXX) $(HOST_FLAGS) $^ -o $@

$(BUILD)/host-obj/core/%.o: $(SRC)/%.cpp
	@mkdir -p $(dir $@)
	$(HOST_CXX) $(HOST_FLAGS) -c $< -o $@

$(BUILD)/host-obj/port/%.o: src/%.cpp
	@mkdir -p $(dir $@)
	$(HOST_CXX) $(HOST_FLAGS) -c $< -o $@

clean:
	rm -rf $(BUILD)

.PHONY: all host clean
