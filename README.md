# GH3-NS Launcher

Phase 1 is a standalone, English diagnostic NRO for Nintendo Switch homebrew.
There is no installer, updater, game payload, game artwork or write path into
the game installation. Only the tested Multi5 revision and port build
0.5.0-69d4437 are accepted. Do not use it with an installation under repair.

## Build and test

Use Python 3.9+, CMake 3.20+, a C++17 compiler and Make on macOS or Linux.
The desktop target simulates an unavailable loader. No game data is required.

```sh
cmake -S . -B build/host -DSANITIZE=ON
cmake --build build/host
ctest --test-dir build/host --output-on-failure
build/host/diagnostic
```

For the target use the tool versions in [THIRD_PARTY.md](THIRD_PARTY.md).
Set DEVKITPRO to the installation root. Run from the repository root.

```sh
make
make OUT=build/repeat
cmp build/switch/gh3-ns-launcher.nro build/repeat/gh3-ns-launcher.nro
```

Each build checks the ELF machine, NRO layout and NACP and prints SHA-256.
Use fresh output directories when changing toolchains or flags. CI checks
host builds. Its Switch job waits for an audited devkitpro/devkita64 image
pinned by digest in the DEVKITA64_IMAGE repository variable. Nothing publishes.

## Diagnostic controls

Open hbmenu in Application Mode and run the NRO through NetLoader or from its
own folder. The launcher verifies the SHA-256 of the installed NRO and XEX
and checks the DATA directory. It does not validate all contents. Wait for
the check to finish. X refreshes, B or + exits and A verifies again then
queues the installed NRO at sdmc:/switch/gh3-nx/gh3-nx.nro with the same
absolute path as argv[0]. A successful request ends the launcher. The game
may write its own progress, logs and caches. No automatic return is promised.

The core keeps five typed events in RAM. English text is compiled from
resources/i18n/en.json. A sparse catalog falls back to English. The temporary
libnx console is intended for English ASCII. UTF-8 storage does not establish
font coverage. See [hardware testing](docs/HARDWARE.md) for private test tools.
