# Phase 3 · Installation Manager

Local branch `feature/installation-manager` branched from fast-forwarded
`main` at `9b5949bce3817e7cfc1ed07da1e78c5aaf4df36f` (Phase 2 closeout).
All evidence paths below are relative to the gitignored `evidence/`
directory. No remote repository, push, automatic repair, game write,
configuration editor, updater or DLC manager is part of this phase.

## CONFIRMADO · Consolidation and Build

* Phase 2 commit `9b5949bce3817e7cfc1ed07da1e78c5aaf4df36f` was verified
  clean and integrated into `main` via fast-forward (`1bc00f6..9b5949b`).
  Local branch `feature/installation-manager` was created from `main`.
* macOS arm64, C++17 (`-fno-exceptions -fno-rtti -Wall -Wextra -Werror`),
  devkitA64 GCC 16.1.0, libnx 4.12.0 and Phase 2 portlibs (no new runtime
  dependencies added). A build-time NotoSans ASCII glyph atlas (95 glyphs)
  was added to `tools/pack.py`, increasing uncompressed RGBA texture payload
  from 8,356,944 to 8,502,688 bytes (+145,744 bytes).
* Three separate builds (`build/switch`, `build/p3switch`, `build/p3repeat`)
  were byte-identical (`cmp` exit 0) and passed `tools/check.py` (ELF64
  AArch64, NRO0 segments, ASET bounds, NACP `0.3.0`).
  * Normal NRO (`9,130,040` bytes): SHA-256
    `c2b734e7d84b405656dedd5dbd90c45410aee0619ba9c02b1dfab9d0e8474628`.
  * Visual fixtures NRO (`9,031,736` bytes, `tests/switch/screens.cpp`):
    SHA-256 `45f516227b6e528c373c43a15c8ec7bcfdf42770637c069fa340ee32bde91a5a`.
  * Audit inventory NRO (`188,416` bytes, `tests/switch/inventory.cpp`):
    SHA-256 `dc32aaf8efb6bcc00eb8e7057bc49832574cdffd1abfb2bd96dd2cc76716e2b1`.

## CONFIRMADO · Architecture and Module Capabilities

Implemented a strictly read-only, portable `src/install/` foundation for
future Settings, Custom Songs, Update and Backup managers:

* **Discovery (`install::Manager::discover`)**:
  * Primary root: `sdmc:/switch/gh3-nx/`.
  * Identifies NRO executable, `gh3.toml`, `default.xex` (standard
    `game/default.xex` and flat `default.xex` fallback), `DATA` and 11
    required subdirectories, multi-profile save data (`gh3/<16-hex>/415607F7/00000001`),
    achievements (`gh3/achievements/415607F7.toml`), custom song packages
    (`gh3/0000000000000000/415607F7/00000002/<pkg>/dl<digits>_text.pak.xen`,
    matching the port's `IsDlTextPakName` rule), merged catalog cache
    (`_gh3ns_catalog_cache`), optional `LICENSES.txt`, SD free space
    (`fsFsGetFreeSpace` on Switch, `statvfs` on host) and port version.
  * **Bounded alternative discovery**: inspects only immediate depth-1
    subdirectories of `sdmc:/switch` (capped at 64 dirs, max 16 alternatives,
    zero recursive microSD traversal). On hardware, detected `(+1 alt)`
    alongside `sdmc:/switch/gh3-nx`.
* **Separated Validation & States**:
  * Separates file existence, structural validity (NRO0 magic/version/4 KiB
    segment alignment/size/ASET bounds/NACP display version; XEX2 magic,
    optional header bounds, title ID, media ID and entry point), known
    revision compatibility (`x360-multi5` supported vs `x360-usa-rev1`
    unsupported), version identification (trusted manifest SHA-256 vs
    unverified NACP header hint) and cryptographic/manifest verification.
  * Distinct states: `READY`, `NOT FOUND`, `INCOMPLETE`, `CORRUPTED`,
    `UNSUPPORTED`, `UNKNOWN BUILD`, `VERIFICATION ERROR`, plus `UNVERIFIED`
    after fast discovery so unhashed checks are never presented as verified.
  * Structurally valid unknown NRO hashes classify as `UNKNOWN BUILD`, never
    as `CORRUPTED` or `UNSUPPORTED`.
  * Built-in trusted manifest (`manifest.hpp`, schema 1 / `2026.12.21.2`)
    covers all 6 known NRO SHA-256 digests, known XEX revisions, 11 required
    `DATA` directories and 8 core `DATA` file byte sizes. Verification scope
    is explicitly labeled `NRO+XEX SHA-256 & core DATA (partial)` and never
    claims full byte-level hashing of all 3.58 GB of game data.
* **Path Containment & Read-Only Safety**:
  * `paths.hpp` rejects `..`, `.`, `\`, control chars, NUL, prefix confusion,
    whitespace in executable paths and paths > 511 bytes.
  * `gh3.toml` `game_data_root` / `user_data_root` overrides escaping the
    selected installation root are rejected (`VERIFICATION ERROR`).
  * `PosixReadOnlyFs` exposes only read-only operations and rejects symlinks
    on host (`lstat`).
* **Non-Blocking Verification & Pre-Launch Gate**:
  * Incremental 64 KiB streaming `VerificationJob` runs on a dedicated
    read-only worker thread (`VerificationWorker`, libnx `Thread` on core 1
    with 64 KiB stack on Switch; `std::thread` on host) using libnx hardware
    SHA-256 on Switch and portable FIPS 180-4 SHA-256 on host.
  * Startup uses fast discovery only; full verification is user-triggered
    from Installation Status (`Verify Installation`) and cancellable via
    `Cancel Verification`; `Launch Game` enforces mandatory pre-launch
    cryptographic verification (cancellable via `B` before teardown), joins
    the worker thread, verifies SDL teardown (`SDL_WasInit(0) == 0`) and
    queues `sdmc:/switch/gh3-nx/gh3-nx.nro` via `envSetNextLoad`.

## CONFIRMADO · Host Tests and Negative Matrix

CTest passed **5/5** (`build/p3host`) and **6/6** (`build/p3uihost` with
host SDL2 software preview rendering 19 BMPs) under ASan + UBSan with
`-Wall -Wextra -Wpedantic -Werror`:

* `lifecycle` (`tests/core.cpp`): core state machine, capability gating,
  exact NextLoad arguments, localization fallback.
* `host_smoke` (`src/platform/host/main.cpp`): portable startup/exit.
* `resources_and_binary` (`tests/validation.py`): strict English catalog
  validation, inventory parser, swap recount, NRO layout checks.
* `navigation` (`tests/navigation.cpp`): menu navigation, repeat,
  disconnect/reconnect, and Installation Status Left/Right action navigation
  (`Verify Installation`, `Cancel Verification`, `Refresh`, `Back`).
* `installation_manager` (`tests/install.cpp`):
  * NIST SHA-256 vectors and arbitrary-chunk streaming equivalence.
  * Safe path normalization, containment and executable checks.
  * Positive full fixture: fast discovery (`UNVERIFIED`, 7 custom songs,
    merged catalog, 3 save files / 1 profile, achievements, SD free space,
    bounded 1 alternative without deep recursion) -> incremental verification
    (`READY`, `CorePartial` scope, manifest version, flat alternative layout).
  * Negative scenarios (all on isolated temporary fixtures, never touching
    the real installation):
    1. Nonexistent installation -> `NOT FOUND`.
    2. Missing NRO -> `INCOMPLETE`.
    3. Truncated NRO -> `CORRUPTED`.
    4. Missing `gh3.toml` -> `INCOMPLETE`.
    5. Incomplete resources (missing `DATA/STREAMS` dir, missing core file ->
       `INCOMPLETE`; wrong core file byte size -> `CORRUPTED`).
    6. Incorrect Multi5 XEX SHA-256 -> `CORRUPTED`.
    7. Unsupported XEX revision (`USA Rev 1`) -> `UNSUPPORTED`.
    8. Structurally valid unknown NRO build -> `UNKNOWN BUILD` (never
       corrupted/unsupported).
    9. Mid-stream I/O read fault (`FaultFs`) -> `VERIFICATION ERROR`.
    10. Invalid root path, escaping `gh3.toml` override, and symlink NRO ->
        `VERIFICATION ERROR`.
    11. Mid-hash synchronous and worker-thread cancellation -> `Cancelled`,
        `UNVERIFIED` (never `READY`).
    12. Alternative flat installation discovered cleanly alongside default.
* `render` (`tools/preview.cpp`): truncated pack rejection, 17 main/modal
  frames plus `17_verifying.bmp` and `18_unknown.bmp`.

## CONFIRMADO · Hardware Validation on Nintendo Switch

Tested on physical Nintendo Switch in hbmenu 3.6.1 / nx-hbloader 2.4.5
Application Mode (`01006A800016E000`) at stock handheld clocks
(`1020.0 / 460.8 / 1331.2 MHz`). Evidence under `evidence/p3/`:

* **UI & Installation Status session** (`p3/session1/`, contact sheet
  `p3/session1-sheet.jpg`):
  * Fast startup landed at `UNVERIFIED` (`screen-003.jpg`) without blocking
    for SHA-256.
  * Opened Installation Status (`screen-005.jpg`): displayed real data:
    `UNVERIFIED`, `0.5.0-69d4437 (NACP hint, unverified)`,
    `sdmc:/switch/gh3-nx (+1 alt)`, `Valid NRO (SHA-256 not run) - 62.7 MiB`,
    `Multi5 XEX header (unverified) (11/11 dirs)`,
    `7 packages (merged catalog)`, `Found (3 files, 1 profile)`,
    `Found (415607F7.toml, 192 B)`, `95.39 GiB free`,
    `Not verified yet (fast check only)`.
  * Pressed `Verify Installation` (`screen-006.jpg`): live progress bar
    (`10% - Hashing gh3-nx.nro`) with button switched to `Cancel Verification`;
    D-pad Right/Left navigated across actions smoothly during active hashing.
  * Verification completed (`screen-007.jpg`): `READY`,
    `0.5.0-69d4437 (manifest SHA-256)`,
    `Valid NRO (SHA-256 matched) - 62.7 MiB`,
    `Multi5 XEX + core DATA verified (11/11 dirs, 8/8 core)`,
    `NRO+XEX SHA-256 & core DATA (partial)`.
  * Exercised `Refresh` (`screen-008.jpg`), mid-hash `Cancel Verification`
    (`screen-009.jpg`, showing `Verification cancelled` / `UNVERIFIED`),
    re-verification to `READY` (`screen-010.jpg`), `Back` to main menu
    showing `READY TO PLAY` (`screen-011.jpg`), `Y` Diagnostics
    (`screen-012.jpg`) and `+` clean exit to hbmenu (`screen-013.jpg`).
* **Visual negative fixtures on Switch** (`p3/fixtures/`, contact sheet
  `p3/fixtures-sheet.jpg`): rendered all 7 injected states (`NOT FOUND`,
  `INCOMPLETE`, `CORRUPTED`, `UNSUPPORTED`, `UNKNOWN BUILD`,
  `VERIFICATION ERROR`, `RECONNECT A CONTROLLER`) and exited cleanly to
  hbmenu.
* **Launch Game via NextLoad & GH3 functional regression** (`p3/launch/`,
  `p3/downloads/`, contact sheet `p3/launch-sheet.jpg`):
  * Launched from `UNVERIFIED` landing -> `A` confirmation modal
    (`screen-004.jpg`) -> `A` mandatory pre-launch verification
    (`screen-005.jpg`, `Verifying installation before launch...`,
    `15% - Hashing gh3-nx.nro`, `Press B to cancel`) -> SDL teardown ->
    `envSetNextLoad`.
  * GH3 booted cleanly, loaded saves and downloadable content, reached
    main menu (`screen-017.jpg`), entered Quickplay -> Easy -> Setlist
    (`screen-019.jpg`, preserving prior score `42,545` on `Slow Ride`),
    and opened Downloads (`p3/downloads/screen-002.jpg`), confirming custom
    songs loaded from the 7 packages (`American Idiot`,
    `Giving In To The Love`, `La Cancion De Gary`, `Rosa Pastel`, etc.).
  * Exited cleanly without saving or modifying scores and returned to
    hbmenu (`p3/downloads/screen-006.jpg`).
  * Per Phase 3 scope, the full `combined4` battery was not repeated because
    the NextLoad transfer contract and renderer lifecycle teardown were
    unchanged.

## CONFIRMADO · Performance Measurements (Switch Handheld, Stock Clocks)

Source: `evidence/p3/session1/screen-012.jpg`.

|Metric|Phase 2 Reference|Phase 3 Observed|
|---|---:|---:|
|Entry to first connected present (startup)|3,153.1 ms|705.9 ms (−77.6%)|
|SDL init / texture decode & upload|137.2 / 171.5 ms|102.7 / 174.0 ms|
|Fast discovery time|n/a (coupled to hash)|382.1 ms|
|Full verification time (76.6 MiB SHA-256 + DATA)|~2,844 ms (blocking)|3,483.4 ms (non-blocking worker)|
|FPS during active verification|n/a (blocked renderer)|59.999 FPS|
|Frametime p95 / p99 during verification|n/a|16.746 / 16.800 ms|
|Overall session FPS (1,729 frames, incl. 1 sync Refresh)|60.032 FPS|59.329 FPS|
|Overall mean / p95 / p99 frametime|16.658 / 16.771 / 16.815 ms|16.855 / 16.769 / 16.836 ms|
|Safe cancellation latency|n/a|16.7 ms (1 frame)|
|Navigation latency (mean to present)|16.650 ms (11 samples)|16.624 ms (9 samples)|
|Idle main thread CPU (first uninterrupted 3 s)|2.53% of 1 core|2.79% of 1 core|
|Allocated heap / OS process memory|125.01 / 3,281.11 MiB|125.48 / 3,281.11 MiB|
|CPU / GPU / EMC clocks|1,020 / 460.8 / 1,331.2 MHz|1,020 / 460.8 / 1,331.2 MHz|
|SDL resources released|Yes|Yes|

Note: The single synchronous `Refresh` (`382.1 ms`) caused one main-thread
frame stall in the 1,729-frame session (moving overall mean from 16.66 ms to
16.855 ms while p95/p99 stayed 16.769/16.836 ms). Moving `Refresh` to the
same worker thread is a trivial optional follow-up if needed, while
`Verify Installation` already runs completely off-thread at **59.999 FPS**.

## CONFIRMADO · Integrity Inventory

Read-only SHA-256 inventory (`tests/switch/inventory.cpp`) ran before
(`p3/before.log`) and after (`p3/after.log`) all Phase 3 hardware sessions.

* `p3/since2.json` (Phase 2 baseline -> Phase 3 before): **78/78 unchanged**,
  `changes: []`.
* `p3/final-inventory.json` (Phase 3 before -> Phase 3 after):
  **78/78 unchanged**, `changes: []`.
* `p3/vs-phase2-inventory.json` (Phase 2 baseline -> Phase 3 after):
  **78/78 unchanged**, `changes: []`.

## Acceptance Criteria Summary

|Gate|Status|Evidence|
|---|---|---|
|BUILD PASS|CONFIRMADO|Deterministic `9,130,040`-byte NRO (`c2b734e7...`), `cmp` match, `tools/check.py` OK|
|HOST TEST PASS|CONFIRMADO|CTest 5/5 (`p3host`) and 6/6 (`p3uihost`) under ASan + UBSan|
|HARDWARE PASS|CONFIRMADO|Physical Switch hbmenu 3.6.1 App Mode, stock clocks, clean return|
|INSTALLATION DISCOVERY PASS|CONFIRMADO|Real path, `+1 alt`, NRO, TOML, XEX, 11/11 DATA dirs, 7 custom songs + merged catalog, 3 saves / 1 profile, achievements, 95.39 GiB SD space|
|INSTALLATION VALIDATION PASS|CONFIRMADO|Separated presence/structure/compatibility/version/crypto, 7+1 states, explicit partial scope, unknown build preserved|
|NEGATIVE TEST PASS|CONFIRMADO|12 isolated host fixture groups + 7 injected Switch visual fixture states|
|UI RESPONSIVENESS PASS|CONFIRMADO|59.999 FPS (p95 16.746 / p99 16.800 ms) during SHA-256 verification, 16.7 ms cancel, 16.624 ms nav latency|
|LAUNCH GAME PASS|CONFIRMADO|Mandatory pre-launch verification, SDL cleanup `Yes`, NextLoad -> GH3 -> Quickplay & Downloads|
|INTEGRITY PASS|CONFIRMADO|78/78 protected SHA-256 fingerprints unchanged (`p3/final-inventory.json`, `p3/vs-phase2-inventory.json`)|

## Classification and Updated Pending Risks

* **CONFIRMADO** — All 9 Phase 3 acceptance criteria above; fast startup
  discovery (705.9 ms vs 3,153.1 ms in Phase 2); non-blocking off-thread
  SHA-256 verification at 59.999 FPS with 16.7 ms cancellation; preservation
  of all 78 protected SHA-256 hashes, saves, achievements and 7 custom songs.
* **DESCARTADO** — Renderer blocking during SHA-256 hashing; automatic
  misclassification of unknown valid NRO builds as corrupted/unsupported;
  recursive full-SD scanning; regressions in NextLoad handoff or custom song
  catalog loading.
* **HIPÓTESIS** — Moving fast `Refresh` (`382.1 ms`) onto the background
  worker would eliminate the single-frame refresh hiccup in overall session
  FPS; not required for Phase 3 acceptance and left as an optional refinement.
* **PENDIENTE (Updated Risk Register)**:
  * **GH3 definitive `combined4` performance validation** (from Phase 1/2):
    mandatory prerequisite before public release (R13 / PERF PASS still open).
  * **Hardware matrix**: dock 1080p scaling, physical controller hot-plug
    disconnect/reconnect feel, non-OLED models (R13).
  * **Full 3.58 GB DATA integrity**: current verification covers NRO+XEX
    SHA-256 plus 11 `DATA` directories and 8 core `DATA` file sizes
    (explicitly labeled partial); optional full 658-file CRC/size scan may
    be considered in Phase 8.
  * **Future write-capable phases (R3, R4, R5, R8, R9)**: Settings, Custom
    Songs, Updates and Backups will require atomic backup/journal transactions
    before enabling any write operations.
  * **Distribution & CI (R1, R2, R10, R11, R14)**: artwork rights ledger,
    static link notice audit, license choice, and remote CI authorization
    remain pending before any public distribution.

## Verdict for Phase 4

**CONDITIONAL GO for Phase 4 (Settings Manager)** subject to explicit user
authorization and preservation of the pending public-release gates above
(specifically including definitive `combined4` performance validation prior
to public release). Phase 4 has not started.
