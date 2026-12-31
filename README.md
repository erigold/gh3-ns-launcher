# GH3-NS Launcher (v1.0.2)

English Nintendo Switch homebrew companion and manager for **GH3-NS 0.7.1** (and prior verified releases including `0.7.0`, `0.6.0`, and `0.5.0-69d4437`).
Licensed under **GPL-3.0** (see [LICENSE](LICENSE) and [THIRD_PARTY.md](THIRD_PARTY.md)).
GH3-NS runs independently without the launcher; the launcher contains zero proprietary game files.

**Maintenance mode:** Active feature development is concluded; future updates are limited to concrete, reproducible defect fixes.

## Installation

1. Copy `gh3-ns-launcher.nro` from the official [GitHub Releases](https://github.com/erigold/gh3-ns-launcher/releases/latest) to `sdmc:/switch/gh3-ns-launcher/gh3-ns-launcher.nro`.
2. Open the Homebrew Menu in **Application Mode** (hold **R** while launching an installed title — Applet/Album mode does not have enough memory).
3. Launch **GH3-NS Launcher**.

## Features

- **Launch Game** checks the game NRO structure, required files and supported Multi5 disc data before handing off via `envSetNextLoad`. Local builds use the same checks as official releases, with no network requirement.
- **Installation Status** shows the release version from the NRO metadata when available, the local installation layout, custom songs, saves, achievements and SD card space. Verify Installation checks the exact Multi5 disc revision and core `DATA/` files.
- **Settings Manager**:
  - **Control Mode** includes `Controller` (default frets `ZL/L/R/ZR/A`, no strum, motion off), `Guitar Strumming` (`A/B/Y/X/L`, D-Pad strum and optional Joy-Con motion), and `Guitar Tap` (Controller frets without strum, with optional Joy-Con motion).
  - **Motion Effects & Sensitivity** depend on the settings exposed by the installed runtime. GH3-NS 0.7.1 supports independent `Motion Whammy` and `Motion Star Power` toggles in both Guitar modes, plus sensitivity adjustments from `50%` to `200%`. `Reset Sens.` sets both to `100%` in the draft.
  - **Transactional Writes** use span-preserving TOML edits and verified configuration backups. `Apply` saves the draft and `Discard` returns to the saved settings. `Restore Previous` restores the exact backup when its language setting matches the active configuration.
- **Custom Songs & Wireless Transfer**: Browse installed packages with parsed PAK/QB metadata, delete songs with confirmation, or start a local LAN HTTP server protected by a 6-digit session code (`csrngGetRandomBytes`) to upload converted `.zip` song packages from a desktop/mobile browser.
- **Update Manager** compares the installed game release with the existing installer manifest and directs game updates to the web installer. Launcher self-updates require HTTPS, a matching SHA-256 and size, valid NRO and NACP metadata, and a verified backup for rollback.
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

For the reproducible Switch NRO (`VER=1.0.2`, requires devkitA64, libnx, SDL2/Mesa/libdrm_nouveau/libcurl/zlib portlibs, and Pillow 13.0.0):

```sh
make OUT=build/run1 VER=1.0.2
make OUT=build/run2 VER=1.0.2
cmp build/run1/gh3-ns-launcher.nro build/run2/gh3-ns-launcher.nro
```
