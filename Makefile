.DEFAULT_GOAL := all
ifeq ($(strip $(DEVKITARM)),)
$(error Ejecutar desde devkitPro MSYS2)
endif
include $(DEVKITARM)/3ds_rules

KS_PERFIL ?= OLD
ifeq ($(filter $(KS_PERFIL),OLD OLD_NEW),)
$(error KS_PERFIL debe ser OLD u OLD_NEW)
endif
TARGET := KatawaShoujo3DS
BUILD := build/$(KS_PERFIL)
VENDOR := vendor/moflex
ARCH := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
COMMON := -O2 -g -Wall -Wextra -ffunction-sections -fdata-sections -fstack-usage $(ARCH) -D__3DS__ -Isource -I$(BUILD) -I$(VENDOR) -I$(CTRULIB)/include
CFLAGS := -std=c11 -Werror $(COMMON)
CXXFLAGS := -std=c++11 -Werror -fno-exceptions -fno-rtti $(COMMON)
LDFLAGS := -specs=packaging/3ds_old.specs $(ARCH) -Wl,--gc-sections,--no-wchar-size-warning,-Map,$(BUILD)/$(TARGET).map
UNITY_FAST := C:/Program Files/Unity/Editor/Data/PlaybackEngines/N3DS/Libs/libmw_mo_MobiclipVideoDecoder.fast.a
UNITY_FAST_DEP := C:/Program\ Files/Unity/Editor/Data/PlaybackEngines/N3DS/Libs/libmw_mo_MobiclipVideoDecoder.fast.a
SOURCES_C := $(shell find source -name '*.c')
SOURCES_CPP := $(shell find source -name '*.cpp')
HEADERS := $(shell find source -name '*.h') $(wildcard $(VENDOR)/*.h) $(BUILD)/perfil_generado.h
OBJECTS := $(patsubst source/%.c,$(BUILD)/app/%.o,$(SOURCES_C)) \
           $(patsubst source/%.cpp,$(BUILD)/app/%.o,$(SOURCES_CPP)) \
           $(patsubst $(VENDOR)/%.c,$(BUILD)/vendor/%.o,$(wildcard $(VENDOR)/*.c)) \
           $(BUILD)/fade_shbin.o
RESOURCES := $(shell find romfs -type f)

.PHONY: all
all: $(BUILD)/$(TARGET).3dsx

$(BUILD)/app/%.o: source/%.c $(HEADERS) Makefile
	mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/app/%.o: source/%.cpp $(HEADERS) Makefile
	mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) -MMD -MP -c $< -o $@

$(BUILD)/vendor/%.o: $(VENDOR)/%.c Makefile
	mkdir -p $(dir $@)
	$(CC) -std=gnu11 $(COMMON) -MMD -MP -c $< -o $@

$(BUILD)/fade.shbin: source/platform/3ds/fade.v.pica Makefile
	mkdir -p $(BUILD)
	picasso -o $@ $<

$(BUILD)/fade_shbin.o: $(BUILD)/fade.shbin Makefile
	cd $(BUILD) && bin2s fade.shbin > fade.s
	$(CC) $(ARCH) -x assembler-with-cpp -c $(BUILD)/fade.s -o $@

$(BUILD)/$(TARGET).elf: $(OBJECTS) $(UNITY_FAST_DEP) Makefile packaging/3ds_old.specs
	$(CXX) $(LDFLAGS) $(OBJECTS) "$(UNITY_FAST)" -L$(CTRULIB)/lib -lcitro3d -lctru -lm -o $@

$(BUILD)/$(TARGET).3dsx: $(BUILD)/$(TARGET).elf $(BUILD)/$(TARGET).smdh $(RESOURCES)
	3dsxtool $< $@ --smdh=$(BUILD)/$(TARGET).smdh --romfs=romfs

-include $(OBJECTS:.o=.d)
