# GH3-NS — Phase 4.1 Summary Report: Save Compatibility & Native Motion Controls

**Date:** 2026-12-25  
**Launcher Reference Commit:** `76e7d922b95b0b713ba1382813e38deccd436ac8` (`feature/settings-manager`)  
**GH3-NS Baseline Commit:** `5e4b43d1efce07a5566575ed1a092f69b4b51f09` (`v2026.12.21.1`, NRO `0.5.0-69d4437`, SHA-256 `cdc70107d79b70643365ddf0d8527a2b7cbca4c5e99371ada88fcbad76d976d7`)  
**Hardware:** Physical Nintendo Switch OLED (`192.168.1.39`, stock handheld 720p, hbmenu v3.6.1 Application Mode)

---

## 1. Executive Verdicts by Block

| Block | Branch / Worktree | Local Commit | Artifact / NRO SHA-256 | Independent Verdict | Key Finding Classification |
|---|---|---|---|---|---|
| **Bloque A — Save Language Compatibility** | `feature/save-language-compat` (`gh3-ns-p41-save-compat`) | `f2210808a2c780debbeced8f8b5d6f357207a385` | `gh3-p41-save-compat.nro` (`65,759,286` B) `82dd79d9a5acacbbda58b0eb4f51739082bab6303eb37d45ec267836979754f1` | **GO — `SAVE LANGUAGE COMPATIBILITY PASS`** | **CONFIRMADO** across all 5 languages (`EN`, `DE`, `FR`, `ES`, `IT`) + negative conflict preservation on physical Switch. |
| **Bloque B — Independent Motion Controls** | `feature/independent-motion-controls` (`gh3-ns-p41-independent-motion`) | `adc03a6245d8d9fe3b747f2317870f650281b2d8` | `gh3-p41-indep-motion.nro` (`65,738,806` B) `52f419aac46810df64950f66952ffee953f11e7b594bc6244684b753d3a177ed` | **CONDITIONAL GO** | `INDEPENDENT CONFIGURATION PASS` & `LEGACY CONFIGURATION PASS` **CONFIRMADO**; physical detached Joy-Con hands-on check of the 4 combos **`PENDIENTE`**. |
| **Bloque C — Motion Strumming** | `feature/motion-strumming-research` (`gh3-ns-p41-motion-strumming`) | `b9e150c6013f065d1dc47f93f227b71c24d5d705` | `gh3-p41-strum-proto.nro` (`65,738,806` B) `adba6bb28a3acceba6283e20c6a80bcee2b33868948019999b8dc750c7c7af01` | **NO-GO FOR LAUNCHER / `PENDIENTE` PHYSICAL C.3** | C.1 research & C.2 off-by-default 200 Hz prototype **CONFIRMADO** (0 FPS overhead); C.3 physical Expert gameplay precision **`PENDIENTE`** -> `Controller` stays default. |
| **Bloque D — Launcher Capability Integration** | `feature/settings-p41-capabilities` (`gh3-ns-launcher`) | *(see commit recorded at close)* | `gh3-ns-launcher.nro` (`9,195,576` B, deterministic) `433fecf47e6b11bf2b9a3bca6550114f9501398223b4fda460d19b27034ac96f` | **GO (CONSERVATIVE)** | Capability detection by verified SHA-256 **CONFIRMADO** (`p4host` 6/6, `p4uihost` 7/7 ASan/UBSan, Switch smoke PASS); `user_language` stays **read-only/locked** awaiting express authorization; `StrummingMode::JoyConMotion` stays blocked. |

Detailed per-block technical reports:
- [SAVE_LANGUAGE_COMPATIBILITY_VALIDATION.md](SAVE_LANGUAGE_COMPATIBILITY_VALIDATION.md)
- [INDEPENDENT_MOTION_CONTROLS.md](INDEPENDENT_MOTION_CONTROLS.md)
- [MOTION_STRUMMING.md](MOTION_STRUMMING.md)

---

## 2. Bloque D — Launcher Capability Detection Summary (`CONFIRMADO`)

Implemented on branch `feature/settings-p41-capabilities` in `gh3-ns-launcher`:
- Added `install::BuildCapabilities { independentMotion, motionStrumming, crossLanguageSaves }` to `src/install/manifest.hpp`, keyed strictly by **cryptographically verified NRO SHA-256** (`install::capabilitiesForVerifiedSha256()`):
  - `0.5.0-69d4437` (`cdc70107...`): `{false, false, false}` — preserves exact Phase 4 coupled motion behavior.
  - `0.5.0-p41-indep-motion` (`52f419aa...`): `{true, false, false}` — enables independent `Motion Whammy` & `Motion Star Power` writing `input_guitar_alt`, `input_guitar_motion_physical`, `input_guitar_motion_physical_whammy`, `input_guitar_motion_physical_star_power` via the existing transactional TOML backup/journal writer while reading legacy `gh3.toml` cleanly.
  - `0.5.0-p41-save-compat` (`82dd79d9...`): `{false, false, true}` — recognized in manifest; **`user_language` remains strictly read-only** until express authorization.
  - Any unverified or unknown NRO: conservative `{false, false, false}` — never exposes unsupported options.
- Host test suites (ASan + UBSan):
  - `build/p4host`: **6/6 PASS** (`1.35 s`)
  - `build/p4uihost`: **7/7 PASS** (`1.55 s`)
- Deterministic Switch build (`build/p41switch` vs `build/p41repeat`): **identical SHA-256** `433fecf47e6b11bf2b9a3bca6550114f9501398223b4fda460d19b27034ac96f` (`9,195,576` B).
- Live Switch smoke test on `sdmc:/switch/gh3-nx/` (`0.5.0-69d4437`): Settings screen renders `Motion Whammy: Disabled`, `Motion Star Power: Disabled`, `Strumming Mode: Controller (Joy-Con Motion not in 0.5.0)`, `Game Language: English - Read-only (temporarily disabled)`, verified backup available, clean exit without mutating `gh3.toml`.

---

## 3. Performance Validation (Stock Handheld 720p)

Executed on physical Switch OLED (`192.168.1.39`) at stock clocks (`--gh3_switch_gpu_boost=false --switch_gpu_mhz=0`) playing *Slow Ride* (steady-state 20 s `GH3SWAP1` window + UDP PCM audio probe):

| Build | Fresh FPS | Mean (ms) | p50 (ms) | p95 (ms) | p99 (ms) | Frames >50 ms | Audio Packets (`invalid`) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `baseline-69d4437` (cold gameplay shader cache) | 23.870 | 41.894 | 33.335 | 33.540 | 66.904 | 13 | 3,051 (`0`) |
| `indep-motion` (`gh3-p41-indep-motion.nro`, warm) | **29.725** | **33.642** | **33.332** | **33.491** | **33.661** | **2** | **3,067 (`0`)** |
| `strum-proto-200hz` (`gh3-p41-strum-proto.nro`, warm) | **29.850** | **33.501** | **33.331** | **33.527** | **33.657** | **3** | **3,003 (`0`)** |

- **Finding (`CONFIRMADO`):** Neither independent motion channel gating nor 200 Hz HID LIFO sensor polling introduces measurable FPS, frametime, or audio degradation at stock 720p handheld clocks.
- **Public-Release Gate (`PENDIENTE`):** Full `combined4` multi-venue performance validation remains preserved as a prerequisite prior to any public release.

---

## 4. Integrity & Non-Destructive Preservation (`CONFIRMADO`)

- **78/78 protected SD files verified unchanged** via `inventory.nro` + `tools/compare.py` (`evidence/p4/after.log` vs `evidence/p41/after.log` -> `evidence/p41/final-inventory.json`: **`"changes": []`**):
  - `sdmc:/switch/gh3-nx/gh3-nx.nro`: `cdc70107...` (`65,734,710` B) — untouched.
  - `sdmc:/switch/gh3-nx/gh3.toml`: `9f0a10e6...` (`5,200` B) — untouched.
  - Real English save (`Progress/{s000.d, toc.dat, __thumbnail.png}`): `03dac860...`, `31729960...`, `95bfb466...` — untouched.
  - All 7 custom song DLC packages + merged catalog + achievements (`415607F7.toml`) + `sys-clk/config.ini` — untouched.
- `gh3-ns-installer`: untouched.
- No experimental branches merged into `main`, no pushes, no remote repositories created, Phase 5 (Custom Songs Manager) not started.

---

## 5. Pending Risks & Decisions Awaiting Express Authorization

1. **Combined GH3-NS Release Build (`PENDIENTE`):** Combining `0018-gh3-save-language-container-compat.patch` (Bloque A) and `0018-xinput-guitar-independent-motion.patch` (Bloque B) into a single release candidate build requires express authorization and subsequent `combined4` validation before replacing `0.5.0-69d4437`.
2. **Enabling `user_language` Editing in Launcher (`PENDIENTE`):** Bloque A achieved `SAVE LANGUAGE COMPATIBILITY PASS` across all 5 languages, but unlocking `user_language` editing in `gh3-ns-launcher` awaits express user authorization and a release build carrying the Bloque A patch.
3. **Physical Detached Joy-Con Hands-On Validation (`PENDIENTE`):** Required for final physical sign-off of Bloque B's 4 independent combinations (`MOTION WHAMMY PASS`, `MOTION STAR POWER PASS`) and Bloque C's experimental strumming prototype (`MOTION STRUMMING PASS`) on real songs including Expert.
4. **Temporary Switch Test Directories (`INFO`):** Isolated test sandboxes under `sdmc:/switch/p41-{a1,a2,b,perf}` remain outside `sdmc:/switch/gh3-nx/` for auditability and can be removed on request.

**Status:** Stopped at Phase 4.1 completion. Awaiting express user authorization for next steps.
