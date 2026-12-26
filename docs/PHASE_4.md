# Phase 4 · Settings Manager & Joy-Con Motion Controls

Local branch `feature/settings-manager` branched from fast-forwarded `main`
at `b4f9a92fbcefc05791b30c3261bb42275a1b401a` (Phase 3 closeout).
All evidence paths below are relative to the gitignored `evidence/`
directory. No remote repository, push, port modification, installer edit,
language-editing unlock, DLC manager or automatic updater is part of this
phase.

Independent cross-language save compatibility investigation:
[SAVE_LANGUAGE_COMPATIBILITY.md](SAVE_LANGUAGE_COMPATIBILITY.md).

## 1. Consolidation and Build (`CONFIRMADO`)

* Phase 3 commit `b4f9a92fbcefc05791b30c3261bb42275a1b401a` was integrated
  into `main` via fast-forward (`9b5949b..b4f9a92`) with a clean working
  tree. Local branch `feature/settings-manager` was created from `main`.
* Synchronous `Refresh` (`382.1 ms` main-thread pause in Phase 3) was moved
  to the existing background `VerificationWorker` (`startDiscover()`),
  eliminating main-thread frame stalls during refresh (**60.001 FPS** during
  async refresh on hardware).
* macOS arm64, C++17 (`-fno-exceptions -fno-rtti -Wall -Wextra -Werror`),
  devkitA64 GCC 16.1.0, libnx 4.12.0, zero new external runtime libraries.
* Three independent builds (`build/p4switch`, `build/p4repeat`,
  `build/switch`) were byte-identical (`cmp` exit 0) and passed
  `tools/check.py` (ELF64 AArch64, NRO0 segments, ASET bounds, NACP `0.4.0`).
  * Normal NRO (`9,195,576` bytes): SHA-256
    `4fd53f9dc248ebe0292c0d7be0ecf3c8b12ede1fb665f7216177c7f18df14945`.
  * Audit inventory NRO (`188,416` bytes): SHA-256
    `dc32aaf8efb6bcc00eb8e7057bc49832574cdffd1abfb2bd96dd2cc76716e2b1`.

## 2. Recovered Joy-Con Motion Research & Parameter Mapping (`CONFIRMADO`)

Inspected directly in `gh3-ns-joycon-motion` (`feature/joycon-motion`,
commits `762d132`, `69d4437`, `5e4b43d`, tag `v2026.12.21.1`, stable NRO
`0.5.0-69d4437` SHA-256 `cdc70107...`):
`docs/sessions/2026-12-20-joycon-motion-investigation.md`,
`docs/sessions/2026-12-20-joycon-motion-implementation.md`,
`sdk/src/input/input_system.cpp`,
`sdk/include/rex/input/switch/guitar_motion_sensor.h`, and
`sdk/src/input/switch/switch_input_driver.cpp`.

### Exact TOML Mapping for Stable Build `0.5.0-69d4437`

|UI Option|UI Values|`gh3.toml` Root Parameters Written|Runtime Behavior in `0.5.0-69d4437`|
|---|---|---|---|
|Motion Whammy|`Enabled` / `Disabled`|`input_guitar_alt`, `input_guitar_motion_physical`|Coupled with Motion Star Power on detached `NpadJoyDual` (Right Joy-Con Y inverted, deadzone `10°`, full `30°`; right stick RX fallback preserved via `max()`).|
|Motion Star Power|`Enabled` / `Disabled`|`input_guitar_alt`, `input_guitar_motion_physical`|Coupled with Motion Whammy on detached `NpadJoyDual` (Left Joy-Con fused orientation X inverted, threshold `25°`; Minus/Back fallback preserved).|
|Strumming Mode|`Controller` (Motion blocked)|None (read-only notice)|**Not implemented** in `0.5.0-69d4437`. Only controller/guitar D-Pad strum exists.|
|Game Language|Read-only (`English`, etc.)|Never modified (`user_language` read-only)|Editing strictly locked pending cross-language save fix (see independent report).|

### Verified Dependencies & Explicit Capability Blocks

* **Required master flag**: `input_guitar_alt = true` is mandatory for
  `ConfiguredGuitarMotion()` to activate physical motion (`input_guitar_motion_physical = true`).
  When disabling motion, Settings Manager writes both `input_guitar_alt = false`
  and `input_guitar_motion_physical = false` so conventional gamepad controls
  remain clean.
* **Provider conflict guard**: `ConflictingGuitarMotionProviders()` disables
  motion if more than one of `input_guitar_motion_physical`,
  `input_guitar_motion_synthetic`, or `input_guitar_motion_dual_synthetic` is
  `true`. Settings Manager detects active synthetic providers and refuses to
  silently overwrite them (`ConflictingProviders`).
* **Coupled Whammy / Star Power block (`CONFIRMADO`)**: `0.5.0-69d4437` has
  **no** independent per-channel enable CVAR (`SwitchInputDriver::GuitarMotionWorker`
  always polls both Left and Right handles in `NpadJoyDual`). Settings Manager
  explicitly rejects split combinations (`motionWhammy != motionStarPower` ->
  `IncompatibleCombination`) without inventing nonexistent parameters.
* **Strumming Mode block (`CONFIRMADO`)**: Joy-Con motion strumming does not
  exist in `0.5.0-69d4437`. Settings Manager displays `Controller (Joy-Con Motion not in 0.5.0)`
  and rejects `StrummingMode::JoyConMotion` (`UnsupportedFeature`).

### Independent Technical Proposal for GH3-NS (Future Port Update)

To unlock independent Whammy/Star Power toggles and Joy-Con motion strumming
in a future authorized GH3-NS release (without touching the stable port now):

1. Add two init-only boolean CVARs in `sdk/src/input/input_system.cpp`
   (default `true` for full backwards compatibility when
   `input_guitar_motion_physical = true`):
   * `input_guitar_motion_physical_star_power` (`bool`, default `true`)
   * `input_guitar_motion_physical_whammy` (`bool`, default `true`)
   Gate `PollChannel(left, ...)` / `PollChannel(right, ...)` in
   `GuitarMotionWorker::Run()` on those flags (publishing rest values when
   disabled).
2. For optional **Joy-Con Motion Strumming** (`input_guitar_motion_physical_strum`,
   `bool`, default `false`):
   * Use high-rate `angular_velocity` peak/zero-crossing detection on detached
     Joy-Con R (orthogonal axis to Whammy twist, e.g. Z/X forearm flick)
     with refractory debounce (~45–60 ms) emitting `DPAD_DOWN` / `DPAD_UP`
     pulses while preserving D-Pad fallback.
   * Requires dedicated Switch hardware testing for latency, false-positive
     cross-activation with Whammy twist, and fast alt-strumming before being
     promoted from experimental to stable.

## 3. Safe Transactional `gh3.toml` Writer & Switch Persistence (`CONFIRMADO`)

Implemented in `src/settings/` (`toml.hpp`, `storage.hpp`, `manager.hpp`,
`manager.cpp`):

* **Strict TOML Parser & Span-Preserving Patcher (`toml.hpp`)**:
  * Validates syntax, table scopes, quoted/bare keys, value types, and
    rejects duplicate keys or invalid control bytes.
  * Edits only authorized root keys (`input_guitar_alt`,
    `input_guitar_motion_physical`) via exact byte-span replacement (or
    uncomments matching `# key = ...` lines, or appends cleanly to root).
  * Preserves comments, formatting, CRLF/LF endings, unknown keys, tables,
    thresholds, and `user_language` byte-for-byte; re-parses and asserts
    semantic equality of every untouched key before writing.
* **Switch Filesystem Persistence Analysis (`CONFIRMADO`)**:
  * On Nintendo Switch (`libnx` `fs_dev` over Horizon `fsp-srv` FAT32/exFAT):
    `fsync(fd)` flushes file buffers via `fsFileFlush()`, **but**
    `rename(src, dst)` does **not** atomically overwrite an existing file
    (returns `EEXIST` / `0x402`).
  * Therefore, replacing `gh3.toml` cannot rely on atomic rename alone:
    1. Detect external modifications (SHA-256 of on-disk `gh3.toml` must
       match loaded baseline SHA-256).
    2. Preflight SD free space (`>= 64 KiB + 4 × file size`).
    3. Stage backup in launcher-owned directory
       (`sdmc:/switch/gh3-ns-launcher/backups/gh3.toml.bak.tmp`), `fsync`,
       re-read & verify SHA-256, promote to `gh3.toml.bak` + write
       `gh3.toml.bak.meta`. Never delete the only valid backup.
    4. Stage new config to `gh3.toml.launcher.tmp`, `fsync`, re-read &
       verify SHA-256.
    5. Persist `journal.txt` (`state=COMMITTING`, `old_sha256`, `new_sha256`)
       with `fsync` **before** modifying `gh3.toml`.
    6. Replace target (`rename`, or `unlink` + `rename` on Switch `EEXIST`),
       re-read & verify final SHA-256; on any failure immediately roll back
       from verified `gh3.toml.bak`.
    7. Finalize `journal.txt` (`state=COMMITTED`).
  * **Crash / power-loss recovery (`recoverIfNeeded()`)**: reconciles
    interrupted `COMMITTING` journals on next startup/open — restoring
    `gh3.toml` from verified `gh3.toml.bak` if power failed between `unlink`
    and `rename`, finalizing if `new_sha256` is already on disk, or refusing
    automatic overwrite if an unexpected third hash is present.

## 4. Host Safety, Fault-Injection & Preview Tests (`CONFIRMADO`)

CTest passed **6/6** (`build/p4host`) and **7/7** (`build/p4uihost` with
SDL2 software preview rendering 21 BMPs) under ASan + UBSan:

* `settings_manager` (`tests/settings.cpp`, 11 isolated test groups):
  1. Invalid TOML syntax, duplicate keys, unclosed strings/tables -> rejected.
  2. Legacy TOML without motion keys, CRLF, comments, unknown keys, custom
     `[section]`, `user_language = 5` -> edited cleanly, untouched keys and
     language preserved, exact byte-for-byte restore via `restorePrevious()`.
  3. Commented-out template keys (`# input_guitar_alt = true`) -> uncommented
     in place while preserving tilt thresholds.
  4. Incompatible split combinations (`whammy != starPower`), unsupported
     motion strumming, and conflicting synthetic providers -> rejected.
  5. External modification of `gh3.toml` between `load()` and `apply()` ->
     refused without overwriting external changes.
  6. Insufficient free space (`1,024 B` injected) -> refused before any write.
  7. Backup staging write failure -> target untouched.
  8. Incomplete/corrupted temporary write -> SHA-256 check fails, target
     untouched.
  9. Switch FAT32 `EEXIST` replace path + injected rename failure after
     `unlink` -> automatic rollback restores exact pre-failure bytes.
  10. Interrupted transaction recovery (simulated power loss with
      `state=COMMITTING` and missing `gh3.toml`) -> exact original restored
      from verified backup, backup preserved.
  11. Wrong value type (`input_guitar_alt = "not_a_bool"`) -> rejected.
* `navigation` (`tests/navigation.cpp`): extended for Settings rows `0..4`,
  Left/Right and `A` toggles, and Action bar (`Apply`, `Discard`, `Restore`,
  `Back`) without auto-saving on navigation.
* `installation_manager`, `lifecycle`, `host_smoke`, `resources_and_binary`,
  and `render` (`tools/preview.cpp`): all passing without regressions.

## 5. Hardware Validation on Nintendo Switch (`CONFIRMADO` / `PENDIENTE`)

Executed on physical Nintendo Switch (`192.168.1.39`, hbmenu 3.6.1 /
nx-hbloader 2.4.5, Application Mode `01006A800016E000`, stock handheld
clocks `1020.0 / 460.8 / 1331.2 MHz`). Evidence under `evidence/p4/`:

* **Session 1 — Settings UI, Validation, Discard, Apply & Async Refresh**
  (`p4/session1_apply/`, contact sheet `p4/settings-flow-sheet.jpg`):
  * Exercised async `Refresh` (`X`): **60.001 FPS** (`p95 16.749 / p99 16.784 ms`).
  * Opened `Settings`: displayed `SAVED`, `Motion Whammy: Disabled`,
    `Motion Star Power: Disabled`, `Strumming Mode: Controller (Joy-Con Motion not in 0.5.0)`,
    `Game Language: English - Read-only (temporarily disabled)`.
  * Toggled Whammy only -> amber coupled warning -> `Apply Changes` refused
    cleanly (`ERROR`).
  * Verified blocked notice on `Strumming Mode` and locked notice on
    `Game Language`.
  * Tested `Discard Changes` -> returned to `SAVED` / `Disabled` cleanly.
  * Enabled both `Motion Whammy` and `Motion Star Power` -> `Apply Changes`
    (`143.36 ms`) -> `Settings saved & SHA-256 verified. Launch GH3 to apply.`
    and `Verified backup available (SHA-256)`.
  * Mid-session inventory (`p4/mid-diff.json`): **only**
    `sdmc:/switch/gh3-nx/gh3.toml` changed (`5,200` -> `5,260` bytes, exact
    +60 bytes; SHA-256 `9f0a10e6...` -> `16eab876...`). All 77 other
    protected files were untouched.
* **Session 2 — Persistence Across Restart & Effective Application in GH3**
  (`p4/session2_launch/`, contact sheet `p4/launch-gameplay-sheet.jpg`):
  * Re-launched launcher -> opened `Settings` (`screen-003.jpg`): confirmed
    `SAVED`, both `Motion Whammy: Enabled` and `Motion Star Power: Enabled`,
    and `Verified backup available (SHA-256)`.
  * Launched GH3 via mandatory pre-launch verification (`screen-004.jpg`) +
    NextLoad.
  * GH3 booted cleanly, loaded saves and 7 custom songs, reached Main Menu
    (`screen-017.jpg`) and Quickplay Setlist (`screen-018.jpg`), where GH3
    displayed **Guitar Controller fret & strum-bar button prompts** (confirming
    `input_guitar_alt = true` took effect inside the game!), and entered live
    highway gameplay in *Slow Ride* (`screen-019.jpg`).
  * Exited cleanly without saving scores and returned to hbmenu (`screen-035.jpg`).
* **Session 3 — Restore Previous Configuration & Full Verification**
  (`p4/session3_restore/`):
  * Selected `Restore Previous` (`82.83 ms`): `Previous configuration restored & SHA-256 verified.`,
    both motion toggles back to `Disabled`, backup preserved.
  * Ran `Verify Installation` (`READY`, `59.999 FPS`) and Diagnostics
    (`screen-002.jpg`), then returned cleanly to hbmenu.
* **Physical Detached Joy-Con Gesture Testing (`PENDIENTE` for fresh Phase 4 pass)**:
  * Per Section 9, automated input alone cannot certify physical Joy-Con
    gestures (`MOTION WHAMMY PASS` / `MOTION STAR POWER PASS`). While the
    exact unchanged `0.5.0-69d4437` binary (`cdc70107...`) previously passed
    physical detached Joy-Con gameplay validation in Phase 7.2
    (`29.950 FPS`, fused Star Power L, proportional Whammy R, simultaneous
    L+R, disconnect/reconnect), a fresh manual detached Joy-Con hands-on pass
    launched directly from the Phase 4 launcher remains **`PENDIENTE`**.

## 6. Performance Measurements (Switch Handheld, Stock Clocks) (`CONFIRMADO`)

|Metric|Phase 3 Reference|Phase 4 Apply Session|Phase 4 Restore + Verify Session|
|---|---:|---:|---:|
|Entry to first connected present (startup)|705.9 ms|719.1 ms|753.7 ms|
|SDL init / texture decode & upload|102.7 / 174.0 ms|104.7 / 172.2 ms|137.7 / 173.2 ms|
|Discovery / Verify time|382.1 / 3,483.4 ms|416.7 / — ms|426.4 / 3,566.8 ms|
|Settings load / apply / restore|n/a|**22.87 / 143.36 / — ms**|**16.01 / — / 82.83 ms**|
|FPS during background worker (Refresh / Verify)|59.999 FPS|**60.001 FPS** (Refresh)|**59.999 FPS** (Verify)|
|Worker p95 / p99 frametime|16.746 / 16.800 ms|**16.749 / 16.784 ms**|**16.728 / 16.798 ms**|
|Overall session FPS|59.329 FPS|**59.795 FPS** (1,188 f)|**59.953 FPS** (2,646 f)|
|Overall mean / p95 / p99 frametime|16.855 / 16.769 / 16.836 ms|16.724 / 16.785 / 16.860 ms|16.680 / 16.785 / 16.817 ms|
|Navigation latency (mean to present)|16.624 ms|16.643 ms (13 samples)|16.623 ms (9 samples)|
|Idle main thread CPU (first 3 s)|2.79 %|2.90 %|5.51 % (with background activity)|
|Allocated heap / process memory|125.48 / 3,281.11 MiB|125.47 / 3,281.11 MiB|125.48 / 3,281.11 MiB|
|CPU / GPU / EMC clocks|1,020 / 460.8 / 1,331.2 MHz|1,020 / 460.8 / 1,331.2 MHz|1,020 / 460.8 / 1,331.2 MHz|
|SDL resources released|Yes|Yes|Yes|

## 7. Integrity Verification (`CONFIRMADO`)

* `p4/since2.json` (Phase 2 baseline -> Phase 4 before): **78/78 unchanged**, `changes: []`.
* `p4/mid-diff.json` (Phase 4 before -> after `Apply Changes`): **only `gh3.toml` modified** (`5,200 -> 5,260 B`); **77/77 other protected files unchanged**.
* `p4/final-inventory.json` (Phase 4 before -> after `Restore Previous`): **78/78 unchanged**, `changes: []` (`gh3.toml` restored to exact `5,200 B`, SHA-256 `9f0a10e6101b339eff32499c2eeb213b61dfdbe94da25999a4edf074eae422e8`).
* `p4/vs-phase2-inventory.json` (Phase 2 baseline -> Phase 4 after): **78/78 unchanged**, `changes: []`.

## 8. Acceptance Criteria Matrix

|Criterion|Classification|Status / Evidence|
|---|---|---|
|BUILD PASS|CONFIRMADO|Deterministic `9,195,576`-byte NRO (`4fd53f9d...`), 3-way `cmp` match, `tools/check.py` OK|
|HOST TEST PASS|CONFIRMADO|CTest 6/6 (`p4host`) and 7/7 (`p4uihost`) with ASan + UBSan|
|SETTINGS READ PASS|CONFIRMADO|Host + Switch (`16.01–22.87 ms`), reads motion flags + read-only language|
|SETTINGS WRITE PASS|CONFIRMADO|Switch (`143.36 ms`), exact `+60 B` patch, SHA-256 verified, persisted across restart, active in GH3|
|BACKUP PASS|CONFIRMADO|Verified backup (`gh3.toml.bak` + `.meta` SHA-256) in launcher dir, retained after restore|
|ROLLBACK PASS|CONFIRMADO|Host fault-injection rollback on post-unlink rename failure restores exact original bytes|
|RECOVERY PASS|CONFIRMADO|Host interrupted-journal recovery restores missing `gh3.toml` from verified backup|
|CONFIGURATION PRESERVATION PASS|CONFIRMADO|Comments, unknown keys, tables, CRLF/LF, `user_language` preserved; exact byte-for-byte restore (`82.83 ms`)|
|STRUMMING MODE|CONFIRMADO (BLOCKED)|Explicitly blocked in `0.5.0-69d4437`; independent GH3-NS technical proposal documented|
|LANGUAGE LOCKED|CONFIRMADO|Read-only in UI and parser; independent saves report emitted (`NO-GO` for unlock)|
|GAMEPLAY PASS|CONFIRMADO|GH3 booted from launcher-written `gh3.toml` with guitar subtype `0x07` active -> Quickplay -> Slow Ride live highway|
|INTEGRITY PASS|CONFIRMADO|78/78 protected SHA-256 fingerprints identical before and after (`p4/final-inventory.json`)|
|HARDWARE PASS (Launcher & NextLoad)|CONFIRMADO|All Settings UI, async Refresh (`60.001 FPS`), Apply, Persist, Launch, Restore, Verify (`59.999 FPS`) verified on Switch|
|MOTION WHAMMY / STAR POWER PASS (Physical detached Joy-Con)|PENDIENTE|Coupled in `0.5.0-69d4437`; historically verified on same binary in Phase 7.2, pending fresh manual detached Joy-Con pass launched from Phase 4 launcher (per Section 9, not declared from automated inputs)|

## 9. Classification and Pending Risks

* **CONFIRMADO**: Safe transactional Settings Manager, TOML parser/span patcher, async Refresh at 60 FPS, Apply/Persist/Restore on physical Switch, GH3 `0x07` guitar activation from launcher-written `gh3.toml`, 78/78 SHA-256 integrity preservation, root cause of cross-language save split (`memcard_content_name` `0x628A4E84`).
* **DESCARTADO**: Existence of independent per-channel Whammy/Star Power CVARs or motion strumming in `0.5.0-69d4437`; atomic overwrite semantics of `rename()` on Switch FAT32/exFAT; silent `user_language` modification.
* **HIPÓTESIS**: Binary save payloads (`s000.d`, `toc.dat`) appear language-invariant statically (`GH3Progress` / `0xDDFE0DB9`), pending isolated 5-language Switch validation before implementing port-side container normalization.
* **PENDIENTE**:
  * Fresh hands-on physical detached Joy-Con gesture pass launched from the Phase 4 launcher (Whammy, Star Power, simultaneous, cross-activation check, disconnect/reconnect).
  * Definitive GH3 `combined4` performance battery prior to public release.
  * Dock 1080p scaling, non-OLED models, artwork/license audit, remote CI.
  * Future GH3-NS port updates for independent Whammy/Star Power toggles, experimental motion strumming, and canonical save container normalization.

## 10. Verdicts

* **Save-Language Compatibility Investigation**: **`NO-GO`** for unlocking `user_language` in Phase 4; **`GO`** for separate, authorized `gh3-ns` port-side fix and isolated 5-language hardware validation ([SAVE_LANGUAGE_COMPATIBILITY.md](SAVE_LANGUAGE_COMPATIBILITY.md)).
* **Phase 5 Readiness**: **`CONDITIONAL GO` for Phase 5** subject to explicit user authorization, maintaining the fresh hands-on detached Joy-Con motion check and definitive `combined4` performance battery as pending validation gates. Phase 5 has not started.
