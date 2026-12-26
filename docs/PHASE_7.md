# GH3-NS Launcher — Phase 7: Achievements Integration & Viewer

## 1. Consolidation & Artifacts (`CONFIRMADO`)

- **GH3-NS Launcher**:
  - `main` fast-forwarded (`--ff-only`) to approved Phase 6 commit `e020e3e0cfa988423628022fbe36dfe9022af0ee`.
  - Feature branch: `feature/achievements-viewer`.
  - Reproducible Switch NRO: `build/p7switch/gh3-ns-launcher.nro` (`build/p7switch == build/p7repeat`, `tools/check.py` PASS).
  - Size: `9,883,704` bytes.
  - SHA-256: `0264623e0622f7558c3374aedab62d581b4df56a17cd408421f6f4ad0462b968`.
- **GH3-NS**:
  - Isolated worktree `gh3-ns-p7-achievements` on branch `feature/achievements-integration` from approved Candidate A+B (`30fb6b21f8616deb915cf423dd9017845bb0b417`); Motion Strumming excluded; dirty root `gh3-ns` checkout preserved untouched.
  - Reproducible Switch NRO: `gh3-p7-achievements.nro` (`run1 == run2`, `65,816,630` bytes, SHA-256 `47e6093d28967d78a88d12fc556ab1b6030db69a65afc0b03e17b1f596e40aff`).
  - Independent report: `gh3-ns-p7-achievements/docs/ACHIEVEMENTS_INTEGRATION.md`.
- **GH3-NS Installer**: Untouched (`CONFIRMADO`).

## 2. Phase 7.1 — Technical Discovery (`CONFIRMADO`)

### Community Contract
- **Exact Issue**: [`guillermedev75/gh3-nx#1`](https://github.com/guillermedev75/gh3-nx/issues/1) — *"names.toml for achievement names in PortZone"* (opened `2026-12-03` by `JohnUzoka`, open, 0 comments).
- **Reference Producer**: `WriteNamesLocked()` in `recomp-nx/fnxf_xiii` (`app/src/renut_engine/gpu/backend/achievement_popup.cpp:155-228`).
- **Reference Consumer**: `JohnUzoka/portzone-nx` `v0.2.0` (`src/achievements.cpp`, `src/achievements.hpp`, `portzone.nro` SHA-256 `7ebdd2de8cddc3241545477900f1919cdafa00c317fc3d73b26b077dfde90312`).
- **Contract**: `<user_data_root>/achievements/names.toml` beside ReXGlue's `<user_data_root>/achievements/415607F7.toml`, holding `title_id = "415607F7"` and `[[achievements]]` entries with `id`, `gamerscore`, `flags`, and localized `label_<lang>`, `description_<lang>`, `locked_<lang>`.

### Real `default.xex` XDBF & Switch `415607F7.toml` Mapping
- Extracted from authorized `default.xex` (`dd2ca1ab...`): **59 achievements**, **`1,000G` total**, all 5 languages (`english`, `german`, `french`, `spanish`, `italian`), with **56 public** (`flags=0x9`, `show_unachieved` set) and **3 secret** (`flags=0x1`: ID `51` *Tail Between Your Legs* `0G`, ID `52` *Almost Got It* `5G`, ID `53` *Blowin' It* `5G`, all with empty `unachieved_description`).
- Read-only inspection of the real Switch `sdmc:/switch/gh3-nx/gh3/achievements/415607F7.toml` (`192 B`, SHA-256 `9c49390331508190e5f9beded9fa3108c35fa4e70809031180fdde947d0b9da7`) mapped all 3 real unlocks unambiguously:
  - ID `46`: **Perfectionist** (`10G`) — *"100% a song"* (`2026-12-08 20:26:44 UTC`)
  - ID `36`: **Silver Streaker** (`10G`) — *"Earn a 250 note streak in Career or Quick Play"* (`2026-12-08 00:52:05 UTC`)
  - ID `35`: **Bronze Streaker** (`5G`) — *"Earn a 100 note Streak in Career or Quick Play"* (`2026-01-05 02:48:58 UTC`)

## 3. Phase 7.2 — GH3-NS Standalone Integration (`CONFIRMADO`)

- Implemented in `gh3-ns-p7-achievements` (`src/achievements_names.{h,cpp}`, wired once in `Gh3App::OnPostSetup()`).
- Strictly standalone: zero dependency on Launcher or PortZone, fail-safe on errors, auto-repairs corrupt `names.toml` (`58.41 ms`), idempotently skips writes when unchanged (`17.35 ms` / `25.83 ms`), zero gameplay-loop I/O, and leaves ReXGlue's `415607F7.toml` as sole unlock authority.
- Verified with a genuine gameplay unlock on an isolated fresh profile: 10 real fails in *Talk Dirty to Me* unlocked Secret Achievement **ID 53 (`Blowin' It`, `5G`)** via ReXGlue (`filetime = 134428000662508419`), persisting byte-for-byte across GH3 reboot.

## 4. Phase 7.3 — Community & PortZone Validation

| Check | Status | Classification | Details |
|---|---|---|---|
| Format compatibility (`portzone-nx` `v0.2.0` `src/achievements.cpp`, unmodified, ASan+UBSan) | **PASS** | CONFIRMADO | Parsed real Switch-exported `names.toml` (`57,740 B`) + real `415607F7.toml` in all 5 locales (`en-US`, `de`, `fr`, `es`, `it`): `named=true`, `59` entries, `3` unlocked (`Perfectionist`, `Silver Streaker`, `Bronze Streaker`), `25G / 1000G`, locked secret descriptions empty. |
| Real PortZone `v0.2.0` on physical Switch (`portzone.nro`) | **BLOCKED (external upstream)** | CONFIRMADO | `portzone.nro` `v0.2.0` ran cleanly on Switch, but upstream `JohnUzoka/portzone-nx` `store/manifests.json["manifests"]["gh3-nx"]` is `null` (no `portzone.json` manifest upstream). Without a manifest or a PortZone `InstallRecord`, `pz::portFolders()` returns empty and PortZone cannot discover `sdmc:/switch/gh3-nx/gh3/achievements/`. |

**Important Distinction**: `COMMUNITY FORMAT COMPATIBILITY PASS` is **confirmed** against PortZone's own unmodified C++ parser; `PORTZONE INTEGRATION` on live Switch is honestly reported as **BLOCKED** by the external upstream store manifest dependency (no PortZone modification or external PR opened).

## 5. Phase 7.4 — Launcher Achievements Viewer (`CONFIRMADO`)

### Architecture
- Strictly read-only module in `src/achievements/manager.{hpp,cpp}` using `install::ReadOnlyFs` (cannot open files for writing, never migrates/repairs/rewrites `415607F7.toml` or `names.toml`).
- Supports both ReXGlue progress formats: current `[unlocked.<id>] filetime = ...` and legacy `unlocked = [id, ...]`.
- Distinguishes all states without conflating unknown progress with 0 unlocked: `Ready`, `InstallNotFound`, `MetadataMissing`, `MetadataInvalid`, `ProgressInvalid`, `NoProgressYet` (0 unlocked with valid metadata).
- Respects Xbox 360 secret semantics (`flags & 0x8 == 0`): locked secret achievements display `"Secret Achievement"` and `"Unlock this achievement to reveal details."` without leaking title or description until unlocked.
- Manifest registration (`src/install/manifest.hpp`): registered `0.5.0-p7-achievements` (`47e6093d...`) with `{independentMotion=true, motionStrumming=false, saveLanguageCompat=true}` capabilities so Settings Manager and Installation Status recognize it cleanly.
- UI (`src/ui/view.{hpp,cpp}`, `src/platform/switch/main.cpp`, `resources/i18n/en.json`):
  - Active menu slot `Achievements` (only `Backup & Restore` remains "Coming soon").
  - Displays progress bar, `unlocked / total (%)`, `earnedG / totalG`, filter tabs (`All`, `Unlocked`, `Locked` via Left/Right), generic unlocked/locked status indicators, per-item Gamerscore, unlock UTC date (`YYYY-MM-DD`), selected description, ID, and Refresh (`X`) / Back (`B`).
  - Added `Achievements scan (ms)` metric to Diagnostics (`Y`).

## 6. Phase 7.5 — Host & Hardware Validation (`CONFIRMADO`)

### Host Automated Suites (ASan + UBSan)
- `gh3-ns-p7-achievements` `test_achievements_names`: **PASS** (0 leaks, 0 UB).
- `gh3-ns-launcher` `build/p7host`: **9/9 PASS** (including new `achievements` suite covering valid metadata/TOML, legacy array format, 0/partial/all unlocked, unknown IDs, duplicate IDs, incomplete metadata, missing/truncated/corrupt files, secret hiding & reveal, progress % and Gamerscore math, filters, and byte-for-byte read-only preservation).
- `gh3-ns-launcher` `build/p7uihost` (SDL2 preview + UI tests): **10/10 PASS**; visual previews `evidence/p7/previews/28_achievements_viewer.png` and `29_achievements_secret_locked.png` verified.
- `evidence/p7/portzone/test_portzone_compat` (unmodified PortZone `v0.2.0` `src/achievements.cpp`, ASan+UBSan): **PASS** across all 5 languages + upstream null-manifest reproduction + `InstallRecord` case.

### Physical Nintendo Switch Validation (`192.168.1.43`, Isolated `/switch/p7-*`)
1. **Legacy Install (No `names.toml`, Real `415607F7.toml`)** — `evidence/p7/p75_e2e/p75-04-launcher-legacy-no-names.jpg`:
   - Shown gracefully as `3 unlocked (no names.toml)` (`Achievement #46`, `#36`, `#35` with real dates; not flagged as corrupted).
2. **Full Metadata + Real 3-Unlock Profile** — `p75-05-launcher-ach-all.jpg`, `p75-06-launcher-ach-unlocked.jpg`, `p75-07-launcher-ach-locked.jpg`:
   - `3 / 59 (5%) | 25G / 1000G`, `Perfectionist` (`10G`, `2026-12-08`), `Silver Streaker` (`10G`, `2026-12-08`), `Bronze Streaker` (`5G`, `2026-01-05`).
   - Filters `All (59)`, `Unlocked (3)`, `Locked (56)` verified live.
3. **Real Gameplay Unlock Reflected in Viewer (Secret ID 53 Revealed)** — `p75-09-launcher-ach-fresh-id53.jpg`:
   - `1 / 59 (1%) | 5G / 1000G`, `Blowin' It | 5G | Unlocked 2026-12-26`, `Fail any song 10 times | ID: 53 | 5G | Unlocked 2026-12-26`.
4. **Read-Only Preservation**:
   - SHA-256 of `415607F7.toml` verified identical before and after all viewer queries on `u_legacy`, `u_real3`, and `u_fresh`.
5. **Launcher Regression & NextLoad**:
   - `Updates` (`p75-reg-updates.jpg`), `Custom Songs` (`p75-reg-custom_songs.jpg`), `Settings` (`p75-reg-settings.jpg`), and `Installation Status` (`p75-reg-installation_status.jpg`) all opened cleanly.
   - `Launch Game` via `NextLoad` launched `gh3-p7-achievements.nro` cleanly into GH3 Main Menu (`p75-10-nextload-gh3-p7.jpg`).

## 7. Performance Metrics (`CONFIRMADO`)

### Launcher (Diagnostics `p75-08-launcher-diagnostics.jpg`, Stock Clocks `1020.0 / 460.8 / 1331.2 MHz`)
- **FPS**: **`60.057 FPS`** (`1,372` frames)
- **Frametime mean / p95 / p99**: **`16.651 / 16.765 / 16.841 ms`**
- **Achievements scan (57.7 KiB `names.toml` + `415607F7.toml` + 59-entry sort)**: **`41.21 ms`**
- **Startup ready**: `749.8 ms` (`SDL init 104.1 ms`, `textures 166.9 ms`, `discovery 460.9 ms`)
- **Navigation mean to present**: `16.648 ms` (7 samples)
- **Idle main thread CPU**: `2.82%` of one core
- **Allocated heap / process**: `125.49 / 3281.11 MiB`
- **SDL resources released**: `Yes`

### GH3-NS Controlled Comparison (Warm Cache, *Slow Ride* Easy, 720p Stock Clocks)
- **Candidate A+B (`dc79da7a`)**: `30.000 FPS`, mean `33.333 ms`, p95 `33.430 ms`, p99 `33.583 ms`, `0` invalid audio packets.
- **Phase 7 (`47e6093d`, first export `written=true`)**: `29.799 FPS`, mean `33.558 ms`, p95 `33.509 ms`, p99 `33.752 ms`, `achievements_names` `59.01 ms`, `0` invalid audio packets.
- **Phase 7 (`47e6093d`, cached `unchanged=true`)**: `29.950 FPS`, mean `33.389 ms`, p95 `33.529 ms`, p99 `33.678 ms` (`Δp95 = +0.099 ms`), `achievements_names` `25.83 ms`, `0` invalid audio packets, zero gameplay-loop I/O.

## 8. Integrity Inventory (`CONFIRMADO`)

- Final `inventory.nro` scan (`evidence/p7/after.log`) compared via `tools/compare.py` against Phase 6 baseline (`evidence/p6/after.log`) -> `evidence/p7/final-inventory.json`:
  - **`before`: 78 files**
  - **`after`: 78 files**
  - **`changes`: `[]` (0 modified, 0 added, 0 removed)**
- All temporary Phase 7 Switch directories (`/switch/p7-iso`, `/switch/p7-unlock`, `/switch/p7-u53`, `/switch/p7-perf`, `/switch/p7-portzone.nro`, `/config/portzone`) removed cleanly.

## 9. Acceptance Matrix

### GH3-NS
- `BUILD PASS` — **PASS** (`CONFIRMADO`)
- `HOST TEST PASS` — **PASS** (`CONFIRMADO`)
- `HARDWARE PASS` — **PASS** (`CONFIRMADO`)
- `ACHIEVEMENT METADATA PASS` — **PASS** (`CONFIRMADO`)
- `ACHIEVEMENT ID MAPPING PASS` — **PASS** (`CONFIRMADO`)
- `REXGLUE PROGRESS PASS` — **PASS** (`CONFIRMADO`)
- `REAL ACHIEVEMENT UNLOCK PASS` — **PASS** (`CONFIRMADO`)
- `STANDALONE GAME PASS` — **PASS** (`CONFIRMADO`)
- `GAMEPLAY REGRESSION PASS` — **PASS** (`CONFIRMADO`)
- `INTEGRITY PASS` — **PASS** (`CONFIRMADO`)

### GH3-NS Launcher
- `BUILD PASS` — **PASS** (`CONFIRMADO`)
- `HOST TEST PASS` — **PASS** (`CONFIRMADO`)
- `HARDWARE PASS` — **PASS** (`CONFIRMADO`)
- `ACHIEVEMENTS VIEWER PASS` — **PASS** (`CONFIRMADO`)
- `PROGRESS CALCULATION PASS` — **PASS** (`CONFIRMADO`)
- `FILTER PASS` — **PASS** (`CONFIRMADO`)
- `READ-ONLY PASS` — **PASS** (`CONFIRMADO`)
- `UI RESPONSIVENESS PASS` — **PASS** (`CONFIRMADO`, `60.057 FPS`, `p99=16.841 ms`)
- `REGRESSION PASS` — **PASS** (`CONFIRMADO`)
- `INTEGRITY PASS` — **PASS** (`CONFIRMADO`, `78/78`)

### Community Integration
- `COMMUNITY FORMAT COMPATIBILITY PASS` — **PASS** (`CONFIRMADO`, unmodified PortZone `v0.2.0` `src/achievements.cpp`, 5 languages)
- `PORTZONE INTEGRATION PASS` — **BLOCKED** (`PENDIENTE` — external upstream `portzone-nx` `store/manifests.json["manifests"]["gh3-nx"] == null`)

## 10. Updated Roadmap & Risk Register

- **Phase 8 (Next)**: Backup & Restore (only remaining "Coming soon" menu slot; awaits express authorization).
- **Pending Risks / Gates**:
  1. **`combined4` full performance gate** (`PENDIENTE`): mandatory before any public release of GH3-NS / Launcher.
  2. **PortZone live discovery** (`PENDIENTE` / external): requires upstream `portzone.json` manifest in `guillermedev75/gh3-nx` / `JohnUzoka/portzone-nx` store.
  3. **GH3-NS direct NRO update** (`BLOCKED` / accepted in Phase 6): `public_binaries_authorized: false`; Updates continues to refer users to the official web installer.
  4. **GH3-NS root checkout consolidation** (`PENDIENTE`): dirty local changes in root `gh3-ns` remain untouched and separate from isolated worktrees.
  5. **Motion Strumming** (`PENDIENTE` / deferred): remains excluded on its separate experimental branch.

## 11. Verdict for Phase 8

**Verdict: `CONDITIONAL GO` for Phase 8 (Backup & Restore)**

- All **10/10 GH3-NS criteria**, all **10/10 GH3-NS Launcher criteria**, and **`COMMUNITY FORMAT COMPATIBILITY PASS`** are **PASS (`CONFIRMADO`)** with fresh host ASan/UBSan and physical Switch hardware evidence and `78/78` protected file integrity intact.
- Condition noted explicitly: live end-to-end **PortZone Switch integration** remains **`BLOCKED`** solely by an external upstream dependency (`portzone-nx` lacks a `portzone.json` manifest for `gh3-nx`), and `combined4` remains a pre-publication gate. Neither blocks proceeding to Phase 8 once expressly authorized.
