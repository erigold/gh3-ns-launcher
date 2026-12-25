ifndef DEVKITPRO
$(error Set DEVKITPRO to the devkitPro installation)
endif
OUT ?= build/switch
NX := $(DEVKITPRO)/libnx
CXX := $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-g++
TOOLS := $(DEVKITPRO)/tools/bin
FLAGS := $(EXTRA) -std=c++17 -O2 -Wall -Wextra -Werror -fno-exceptions -fno-rtti -fPIE \
 -march=armv8-a+crc+crypto -mtune=cortex-a57 -D__SWITCH__ -isystem $(NX)/include \
 -Isrc -I$(OUT) -specs=$(NX)/switch.specs -ffile-prefix-map=$(CURDIR)=.
LIBS := -L$(NX)/lib -lnx
APP := $(OUT)/gh3-ns-launcher
.PHONY: all audit
all: $(APP).nro
	python3 tools/check.py $<

$(OUT):
	mkdir -p $@
$(OUT)/catalog.hpp: resources/i18n/en.json tools/catalog.py | $(OUT)
	python3 tools/catalog.py $< $@
$(APP).elf: src/app/core.cpp src/platform/switch/main.cpp src/app/core.hpp $(OUT)/catalog.hpp Makefile
	$(CXX) $(FLAGS) $(filter %.cpp,$^) $(LIBS) -o $@
$(APP).nacp: Makefile | $(OUT)
	$(TOOLS)/nacptool --create 'GH3-NS Launcher' 'erigold' '0.1.0' $@
$(APP).nro: $(APP).elf $(APP).nacp
	$(TOOLS)/elf2nro $< $@ --nacp=$(APP).nacp

audit: $(OUT)/inventory.nro
$(OUT)/inventory.nro: tests/switch/inventory.cpp Makefile | $(OUT)
	$(CXX) $(FLAGS) $< $(LIBS) -o $(OUT)/inventory.elf
	$(TOOLS)/elf2nro $(OUT)/inventory.elf $@
