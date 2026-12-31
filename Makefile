ifndef DEVKITPRO
$(error Set DEVKITPRO to the devkitPro installation)
endif
OUT ?= build/switch
VER ?= 1.0.2
PORT ?= $(if $(wildcard $(DEVKITPRO)/portlibs/switch/lib/libSDL2.a),$(DEVKITPRO)/portlibs/switch,build/deps/opt/devkitpro/portlibs/switch)
PYTHON ?= $(if $(wildcard build/env/bin/python),build/env/bin/python,python3)
ASSETS ?= $(HOME)/Downloads/gh3_ns_launcher_assets
NX := $(DEVKITPRO)/libnx
CXX := $(DEVKITPRO)/devkitA64/bin/aarch64-none-elf-g++
TOOLS := $(DEVKITPRO)/tools/bin
FLAGS := $(EXTRA) -std=c++17 -O2 -Wall -Wextra -Werror -fno-exceptions -fno-rtti -fPIE \
 -march=armv8-a+crc+crypto -mtune=cortex-a57 -D__SWITCH__ -DGH3_LAUNCHER_VERSION=\"$(VER)\" -isystem $(NX)/include \
 -Isrc -I$(OUT) -specs=$(NX)/switch.specs -ffile-prefix-map=$(CURDIR)=.
LIBS := -L$(NX)/lib -lnx
ENTRY ?= src/platform/switch/main.cpp
ICON ?= resources/icon.jpg
APP := $(OUT)/gh3-ns-launcher
INSTALL_HDRS := src/install/sha256.hpp src/install/paths.hpp src/install/manifest.hpp src/install/filesystem.hpp src/install/manager.hpp src/install/worker.hpp
SETTINGS_HDRS := src/settings/toml.hpp src/settings/storage.hpp src/settings/manager.hpp
SONGS_HDRS := src/songs/pak_metadata.hpp src/songs/zip_extract.hpp src/songs/manager.hpp src/songs/transfer_server.hpp
UPDATE_HDRS := src/update/version.hpp src/update/json_min.hpp src/update/http_client.hpp src/update/manager.hpp src/update/worker.hpp
ACH_HDRS := src/achievements/manager.hpp
BACKUP_HDRS := src/backup/manager.hpp src/backup/worker.hpp
.PHONY: all audit
all: $(APP).nro
	python3 tools/check.py $<

$(OUT):
	mkdir -p $@
$(OUT)/catalog.hpp: resources/i18n/en.json tools/catalog.py | $(OUT)
	python3 tools/catalog.py $< $@
$(OUT)/art.hpp: tools/pack.py tools/art.py $(OUT)/catalog.hpp $(wildcard resources/fonts/*.ttf) $(wildcard $(ASSETS)/0[1-8]*/*.png) | $(OUT)
	$(PYTHON) -B tools/pack.py "$(ASSETS)" $(OUT)
$(APP).elf: src/ui/view.cpp src/ui/pack.S src/ui/view.hpp src/ui/navigation.hpp $(OUT)/art.hpp src/app/core.cpp src/install/manager.cpp src/settings/manager.cpp src/songs/manager.cpp src/songs/transfer_server.cpp src/update/http_client.cpp src/update/manager.cpp src/backup/manager.cpp src/achievements/manager.cpp $(INSTALL_HDRS) $(SETTINGS_HDRS) $(SONGS_HDRS) $(UPDATE_HDRS) $(ACH_HDRS) $(BACKUP_HDRS) $(ENTRY) src/app/core.hpp $(OUT)/catalog.hpp Makefile
	$(CXX) $(FLAGS) -isystem $(PORT)/include/SDL2 -isystem $(PORT)/include $(filter %.cpp %.S,$^) \
	 -L$(PORT)/lib -lSDL2 -lEGL -lglapi -ldrm_nouveau -lcurl -lz $(LIBS) -o $@
$(APP).nacp: Makefile | $(OUT)
	$(TOOLS)/nacptool --create 'GH3-NS Launcher' 'erigold' '$(VER)' $@
$(APP).nro: $(APP).elf $(APP).nacp $(ICON)
	$(TOOLS)/elf2nro $< $@ --icon=$(ICON) --nacp=$(APP).nacp

audit: $(OUT)/inventory.nro
$(OUT)/inventory.nro: tests/switch/inventory.cpp Makefile | $(OUT)
	$(CXX) $(FLAGS) $< $(LIBS) -o $(OUT)/inventory.elf
	$(TOOLS)/elf2nro $(OUT)/inventory.elf $@

.PHONY: backup-audit
backup-audit: $(OUT)/backup-audit.nro
$(OUT)/backup-audit.nro: tests/switch/backup.cpp src/backup/manager.cpp src/install/manager.cpp src/backup/manager.hpp $(INSTALL_HDRS) $(SETTINGS_HDRS) | $(OUT)
	$(CXX) $(FLAGS) $(filter %.cpp,$^) $(LIBS) -o $(OUT)/backup-audit.elf
	$(TOOLS)/elf2nro $(OUT)/backup-audit.elf $@
