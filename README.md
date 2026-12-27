# GH3-NS Launcher

English, Nintendo Switch homebrew front end for GH3-NS 0.5.0-69d4437,
Candidate A+B (`0.5.0-p42-candidate`), Phase 7 Achievements (`0.5.0-p7-achievements`),
and the tested Multi5 revision. See
[Phase 8](docs/PHASE_8.md), [Phase 7](docs/PHASE_7.md), [Phase 6](docs/PHASE_6.md), [Phase 5](docs/PHASE_5.md),
[Phase 4.2](docs/PHASE_4_2.md), [Phase 4](docs/PHASE_4.md),
[Phase 3](docs/PHASE_3.md), [Phase 2](docs/PHASE_2.md), and the independent
[save-language compatibility report](docs/SAVE_LANGUAGE_COMPATIBILITY.md).
The game, installer, reference image, private UI art and telemetry are excluded
from Git. Update Manager queries trusted HTTPS manifests on demand (strict TLS
validation enabled) for launcher self-updates and GH3-NS version checks.

Manual backups stay on the same SD card under
`sdmc:/switch/gh3-ns-launcher/backups/manual/`. Keep this folder during a
reinstallation and use the same installation path. SD card failure or formatting
can destroy both copies. If recovery is pending, reopen the launcher with
the same installation and retry with X before starting GH3.

## Run

Open hbmenu in Application Mode. Run the standalone NRO from its own folder
or use NetLoader. Fast installation discovery runs at startup (~0.7 s) and
releases held controls.

* D-pad or left stick moves the yellow pick. Hold to repeat.
* A opens a panel. Launch Game requires a second, separate A press and runs
  mandatory pre-launch cryptographic verification before teardown.
* Inside Installation Status, Left/Right selects Verify Installation (or
  Cancel Verification while running), Refresh, or Back.
* Inside Settings, Up/Down selects Motion Whammy, Motion Star Power,
  Strumming Mode (Controller; Joy-Con Motion not in 0.5.0), Game Language
  (editable only on verified Candidate A+B; read-only on 0.5.0-69d4437), or
  the action bar (Apply Changes, Discard Changes, Restore Previous, Back).
  Changes remain in memory until explicitly applied with SHA-256 verified
  backup and journal.
* Inside Custom Songs, Up/Down selects an installed custom song package to
  inspect its real PAK/QB metadata (title, artist, year, song ID, folder,
  size, and chart/audio status), and Left/Right selects Transfer Songs,
  Delete Song (permanent with confirmation), Refresh, or Back. Transfer Songs
  starts a local LAN HTTP server protected by a temporary 6-digit session
  code so converted `.zip` song packages can be uploaded from a browser and
  validated before atomic installation; exiting stops the server immediately.
* Inside Updates, Left/Right selects Check for Updates (or Cancel while
  running), Download & Install (switches to Restart Launcher after verified
  installation), or Back. Launcher updates stream over strict HTTPS with
  SHA-256, NRO/NACP product validation, a verified `.nro.bak` backup, automatic
  rollback on failure, and `NextLoad` self-restart. GH3-NS automatic NRO
  downloads remain blocked (`public_binaries_authorized: false`); Updates shows
  installed/latest GH3-NS versions and links to the official installer.
* Inside Achievements, Up/Down browses original Guitar Hero III achievements
  read strictly read-only from `<user_data_root>/achievements/names.toml`
  (exported standalone by GH3-NS) and ReXGlue's `415607F7.toml`, showing
  progress, Gamerscore, unlock dates, descriptions, secret-achievement masking
  while locked, and All / Unlocked / Locked filters (Left/Right).
* In Backup & Restore, use Left/Right to select Create Backup, Restore Backup
  or Back. Review the installation and press A again to confirm. B cancels
  before replacement starts. Keep the console on while it finishes.
  X rescans the data and verifies the backup. A manual backup replaces the
  previous one for that installation. Restore replaces the entire supported
  set, including removing newer saves, profile files, achievements and settings
  missing from the snapshot. See [the file list and limits](docs/PHASE_8.md).
  Songs, game resources and names.toml stay untouched.
* B returns to the previous view/main menu without auto-saving. X refreshes.
* Y ends the graphics session and shows diagnostics. Plus exits.
* Reconnect a missing controller and release buttons to resume safely.

Installation Status inspects `sdmc:/switch/gh3-nx/` (plus bounded depth-1
alternative detection under `sdmc:/switch/`) strictly read-only. Settings
Manager writes only authorized motion/language keys in
`sdmc:/switch/gh3-nx/gh3.toml` using span-preserving TOML patching, SHA-256
verified backups under `sdmc:/switch/gh3-ns-launcher/backups/`, journaling,
and crash recovery. Custom Songs Manager operates strictly inside
`gh3/0000000000000000/415607F7/00000002/` (staging transfers outside it in
`.gh3ns_transfer_tmp/`) and relies on GH3-NS `SyncCatalog` to keep the merged
catalog synchronized. Never modifies saves or achievements.

## Build and test

Host core tests need Python 3.9+, CMake 3.20+, C++17, zlib and libcurl. No
private files required.

```sh
cmake -S . -B build/host -DSANITIZE=ON
cmake --build build/host
ctest --test-dir build/host --output-on-failure
```

For the NRO set DEVKITPRO and use the [tested versions](THIRD_PARTY.md).
Install Switch SDL2, Mesa, libdrm_nouveau, libcurl and zlib portlibs. Set PORT to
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
Embedded labels and the ASCII glyph atlas are built from resources/i18n/en.json.
Keep catalog keys in sync and verify glyph coverage and layout before adding
another language. No runtime font or JSON library is required.

Optional host preview needs pkg-config, SDL2, libcurl and zlib. It renders
BMPs under build/uihost/art, including all selections, Installation Status,
Settings states, Custom Songs, Updates, panels and a failure.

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
