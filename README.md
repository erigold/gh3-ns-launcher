# GH3-NS Launcher

English, read-only Nintendo Switch homebrew front end for GH3-NS
0.5.0-69d4437 and the tested Multi5 revision. See [Phase 2](docs/PHASE_2.md).
The game, installer, reference image, private UI art and telemetry are excluded
from Git. This repository has no update or download feature.

## Run

Open hbmenu in Application Mode. Run the standalone NRO from its own folder
or use NetLoader. Wait for the installation check and release held controls.

* D-pad or left stick moves the yellow pick. Hold to repeat.
* A opens a panel. Launch Game requires a second, separate A press.
* B returns to the same row. X reruns the local checks. Plus exits.
* Y ends the graphics session and shows diagnostics. Press Plus to exit.
* Reconnect a missing controller and release buttons to resume safely.

Installation Status checks SHA-256 for the NRO and XEX and presence of the
DATA directory. It does not certify all game data. About lists credits.
The other five panels are read-only previews. Before dispatch, the launcher
checks the files again, tears down SDL and queues
`sdmc:/switch/gh3-nx/gh3-nx.nro` as both executable and argv[0].
The game manages its own saves, caches and logs.

## Build and test

Host core tests need Python 3.9+, CMake 3.20+ and C++17. No private files required.

```sh
cmake -S . -B build/host -DSANITIZE=ON
cmake --build build/host
ctest --test-dir build/host --output-on-failure
```

For the NRO set DEVKITPRO and use the [tested versions](THIRD_PARTY.md).
Install Switch SDL2, Mesa, libdrm_nouveau and zlib portlibs. Set PORT to
a private extracted Switch portlibs directory if needed. The Makefile
checks the SDK first and then build/deps/opt/devkitpro/portlibs/switch.
Supply the original UI pack in ~/Downloads/gh3_ns_launcher_assets or set
ASSETS to its absolute directory. Fonts and their licenses are included.
Use a fresh OUT when changing flags, entry point, SDK or asset root.

```sh
python3.13 -m venv build/env
build/env/bin/python -m pip install Pillow==13.0.0
make
make OUT=build/repeat
cmp build/switch/gh3-ns-launcher.nro build/repeat/gh3-ns-launcher.nro
```

Both builds verify ELF architecture, NRO layout and NACP and print SHA-256.
Embedded labels are built from resources/i18n/en.json. Keep catalog keys
in sync and verify glyph coverage and layout before adding another language.
No runtime font or JSON library is required.

Optional host preview needs pkg-config, SDL2 and zlib. It renders 17 BMPs
under build/uihost/art, including all selections, panels and a failure.

```sh
cmake -S . -B build/uihost -DPREVIEW=ON -DSANITIZE=ON \
  -DPython3_EXECUTABLE="$PWD/build/env/bin/python"
cmake --build build/uihost
ctest --test-dir build/uihost --output-on-failure
```

CI runs host checks. Switch CI is opt-in with a digest-pinned
DEVKITA64_IMAGE containing the authorized private inputs, Pillow and SDK.
Set LAUNCHER_ASSETS to the in-container pack directory. No publishing step.
See [hardware testing](docs/HARDWARE.md) for local-only tools.
