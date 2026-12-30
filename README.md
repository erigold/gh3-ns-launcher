# GH3-NS Launcher (v1.0.1)

English Nintendo Switch homebrew companion and manager for **GH3-NS 0.7.0** (and prior verified releases including `0.6.0`, `0.5.0-69d4437`, `0.5.0-a2d52a3`, and `0.5.0-78d777e`).
Licensed under **GPL-3.0** (see [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md)).
GH3-NS runs independently without the launcher; the launcher contains zero proprietary game files.

**Maintenance mode:** Active feature development is concluded; future updates are limited to concrete, reproducible defect fixes.

## Installation

1. Copy `gh3-ns-launcher.nro` from the official [GitHub Releases](https://github.com/erigold/gh3-ns-launcher/releases/latest) to `sdmc:/switch/gh3-ns-launcher/gh3-ns-launcher.nro`.
2. Open the Homebrew Menu in **Application Mode** (hold **R** while launching an installed title — Applet/Album mode does not have enough memory).
3. Launch **GH3-NS Launcher**.

## Features

- **Launch Game**: Validates that `sdmc:/switch/gh3-nx/gh3-nx.nro` exists and is structurally valid (`NRO0`), closes SDL2/sockets cleanly, and hands off via `envSetNextLoad` — allowing compatible custom, experimental, and future GH3-NS builds to launch even when their SHA-256 is not in the known catalog.
- **Installation Status**: Read-only discovery and SHA-256 verification of `gh3-nx.nro`, `default.xex` (`x360-multi5`), core `DATA/` files, custom songs, saves, achievements, and SD card space.
- **Settings Manager**:
  - **Control Mode**: `Controller` (default gamepad frets `ZL/L/R/ZR/A`, no strum, motion off), `Guitar Strumming` (`A/B/Y/X/L` + D-Pad strum + optional Joy-Con motion), and `Guitar Tap` (Controller frets without strum + Joy-Con motion Whammy & Star Power).
  - **Motion Effects & Sensitivity**: Independent `Motion Whammy` and `Motion Star Power` toggles, independent sensitivity sliders (`50%` – `200%`, default `100%`), and `Reset Sens.`.
  - **Game Language**: English, German, French, Spanish, Italian (enabled on verified builds with unified Multi5 saves such as `0.7.0` and `0.6.0`; read-only on `0.5.0-69d4437`).
  - **Transactional Writes**: Span-preserving TOML patching with SHA-256 verified backups, journaling, external-edit detection, `Discard`, and `Restore Previous`.
- **Custom Songs & Wireless Transfer**: Browse installed packages with parsed PAK/QB metadata, delete songs with confirmation, or start a local LAN HTTP server protected by a 6-digit session code (`csrngGetRandomBytes`) to upload converted `.zip` song packages from a desktop/mobile browser.
- **Update Manager**: Queries strict HTTPS manifests (`https://erigold.github.io/gh3-ns-installer/release/launcher-manifest.json` and `manifest.json`) with TLS verification, SHA-256/NRO/NACP validation, automatic `.nro.bak` backup, rollback on fault, and `NextLoad` self-restart for Launcher updates. GH3-NS NRO downloads remain blocked (`public_binaries_authorized: false`) and link to the official web installer.
- **Achievements Viewer**: Strictly read-only browser over `achievements/names.toml` (exported by GH3-NS) and `415607F7.toml` with All / Unlocked / Locked filters and secret-achievement masking.
- **Backup & Restore**: Manual SHA-256 verified snapshots of saves, profile settings, achievements (`415607F7.toml`), and `gh3.toml` under `sdmc:/switch/gh3-ns-launcher/backups/manual/`, with transactional restore and crash recovery. Songs, game data, and `names.toml` remain untouched.

## Manual Recovery Procedure

- **If a Launcher self-update prevents the new NRO from booting:**
  1. Insert the microSD card into a computer (or open FTP/hekate UMS).
  2. Navigate to `sdmc:/switch/gh3-ns-launcher/`.
  3. Delete the broken `gh3-ns-launcher.nro` (and any leftover `.gh3ns-launcher-update.nro.tmp`).
  4. Rename `gh3-ns-launcher.nro.bak` back to `gh3-ns-launcher.nro` (or copy a fresh `gh3-ns-launcher.nro` from GitHub Releases).
  5. Note: GH3-NS itself (`sdmc:/switch/gh3-nx/gh3-nx.nro`) can always be launched directly from hbmenu even if the launcher is unavailable.
- **If a Backup/Restore operation was interrupted by power loss:** reopen GH3-NS Launcher with the same installation and press **X** in Backup & Restore to let the journal finish recovery before starting GH3.
- **If a Settings write was interrupted:** reopen Settings; the launcher automatically reconciles `journal.txt` and recovers `gh3.toml` from its SHA-256 verified backup.

## Build & Host Verification

```sh
cmake -S . -B build/host -DSANITIZE=ON
cmake --build build/host
ctest --test-dir build/host --output-on-failure
```

For the reproducible Switch NRO (`VER=1.0.1`, requires devkitA64, libnx, SDL2/Mesa/libdrm_nouveau/libcurl/zlib portlibs, and Pillow 13.0.0):

```sh
make OUT=build/run1 VER=1.0.1
make OUT=build/run2 VER=1.0.1
cmp build/run1/gh3-ns-launcher.nro build/run2/gh3-ns-launcher.nro
```
