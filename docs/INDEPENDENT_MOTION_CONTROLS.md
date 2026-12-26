# GH3-NS — Phase 4.1 Block B: Independent Motion Controls

**Branch:** `feature/independent-motion-controls` (worktree `gh3-ns-p41-independent-motion`, based on `5e4b43d` / `v2026.12.21.1`)  
**Commit:** `adc03a6245d8d9fe3b747f2317870f650281b2d8`  
**Experimental Switch NRO:** `gh3-p41-indep-motion.nro` (`65,738,806` B, SHA-256 `52f419aac46810df64950f66952ffee953f11e7b594bc6244684b753d3a177ed`)

## Independent Verdicts & Acceptance Criteria

| Criterion | Classification | Status | Notes |
|---|---|---|---|
| `INDEPENDENT CONFIGURATION PASS` | **CONFIRMADO** | **PASS** | All 4 channel combinations (`off/off`, `whammy-only`, `star-power-only`, `both`) verified in C++23 host suite and live Nintendo Switch traces (`gh3-p41-indep-motion.nro`). |
| `LEGACY CONFIGURATION PASS` | **CONFIRMADO** | **PASS** | Legacy `gh3.toml` (`input_guitar_alt = true`, `input_guitar_motion_physical = true`, new keys omitted) defaults to `(star_power=true, whammy=true)`, matching `0.5.0-69d4437`. |
| `MOTION WHAMMY PASS` (detached physical Joy-Con R) | **PENDIENTE** | **PENDING MANUAL PHYSICAL TEST** | Underlying `PhysicalGuitarTilt` accel-Y Whammy math (`10°..30°`, inverted) is unchanged from validated `0.5.0-69d4437`; per Phase 4.1 rules, physical certification is NOT declared from T16C automation alone and requires hands-on detached Joy-Con validation. |
| `MOTION STAR POWER PASS` (detached physical Joy-Con L) | **PENDIENTE** | **PENDING MANUAL PHYSICAL TEST** | Underlying `PhysicalGuitarTilt` fused-X Star Power math (`25°`, neutral `±15°`, inverted) is unchanged from validated `0.5.0-69d4437`; requires hands-on detached Joy-Con validation of the 4 independent combinations. |
| **Overall Block B Verdict** | — | **CONDITIONAL GO** | Runtime architecture, host tests, Switch automated matrix, legacy parity, and 30 FPS stock performance are **PASS**; final release promotion awaits brief physical detached Joy-Con hands-on confirmation of all 4 combinations. |

---

## 1. Runtime Design & Parameters (`CONFIRMADO`)

Patch: `patches/rexglue-local/0018-xinput-guitar-independent-motion.patch` (registered in `patches/rexglue-local/series`).

Modified SDK files:
- `include/rex/input/switch/guitar_motion_sensor.h`
- `include/rex/input/switch/switch_input_driver.h`
- `src/input/input_system.cpp`
- `src/input/switch/switch_input_driver.cpp`

### New Runtime CVARs (Following Existing Naming Conventions)

| CVAR (`gh3.toml`) | Type | Default | Lifecycle | Semantics |
|---|---|---|---|---|
| `input_guitar_motion_physical_whammy` | `bool` | `true` | `kInitOnly` | Enables detached Right Joy-Con Whammy motion when guitar motion is active. |
| `input_guitar_motion_physical_star_power` | `bool` | `true` | `kInitOnly` | Enables detached Left Joy-Con Star Power tilt motion when guitar motion is active. |

### Master Flags, Legacy Parity & Fallback Guarantees
- **Legacy compatibility:** Setting only `input_guitar_alt = true` and `input_guitar_motion_physical = true` (omitting both new flags) initializes `star_power = true, whammy = true` — 100% identical to `0.5.0-69d4437`.
- **Zero wasted sensor polling:**
  - When both `star_power = false` and `whammy = false`, `CreateDefaultInputSystem()` does **not** spawn `GuitarMotionWorker` (zero worker thread / zero SixAxis polling overhead).
  - When only Whammy is enabled (`star_power = false, whammy = true`), `GuitarMotionWorker` opens/polls only `handles[1]` (Right Joy-Con) and publishes `ry = kGuitarAltRestRy`.
  - When only Star Power is enabled (`star_power = true, whammy = false`), `GuitarMotionWorker` opens/polls only `handles[0]` (Left Joy-Con) and publishes `whammy = 0`.
- **Historical thresholds preserved unchanged:** Star Power `25.0°` (neutral `±15°`), Whammy `10.0°` deadzone / `30.0°` full travel.
- **Conventional fallbacks preserved:** `X_INPUT_GAMEPAD_BACK` (Minus) for Star Power and `thumb_rx` (`max(stick_rx, motion.whammy)`) for Whammy remain active in all four combinations.

---

## 2. Host Unit Tests (`CONFIRMADO`)

- `tests/test_joycon_independent_motion.py`: Verifies all 4 combinations (`off/off`, `whammy-only`, `star-power-only`, `both`), legacy default constructor parity, `BACK` Star Power fallback, and `thumb_rx` Whammy fallback.
- `tests/test_joycon_dual_motion.py`: Existing Phase 7.2 regression suite (sensor recovery, accelerated lift, quick physical gestures, synthetic gameplay).
- Result: **`2 passed in 0.94s`** + `git apply --check` PASS.

---

## 3. Switch Runtime Validation (`CONFIRMADO` Automated / `PENDIENTE` Physical)

Executed on physical Nintendo Switch OLED (`192.168.1.39`, stock handheld 720p) with `gh3-p41-indep-motion.nro` against isolated `/switch/p41-b/` roots (`b_runner.py`). Stimulus: synthetic neutral calibration (1.0 s), simultaneous `LEFT=(30000, 30000)` (`~82°` on both left Star Power and right Whammy channels), neutral return, then conventional `RIGHT=(24000, 0)` Whammy fallback.

| Case | Runtime Flags | Observed `guitar-dual-synthetic` / `guitar-motion` | Observed `guitar-alt` (`rx`) | Conventional Stick Fallback (`RIGHT 24000`) | Result |
|---|---|---|---|---|---|
| `combo-off-off` | `sp=false, wh=false` | `ry=-13057, whammy=0` (both motion channels gated off) | `-27903` (rest) | `rx=23041` | **CONFIRMADO** |
| `combo-whammy-only` | `sp=false, wh=true` | `ly=30000 lx=30000 -> ry=-13057, whammy=32767` | `rx=32513` (full Whammy, SP suppressed) | `rx=23041` | **CONFIRMADO** |
| `combo-sp-only` | `sp=true, wh=false` | `ly=30000 lx=30000 -> ry=32767, whammy=0` | `-27903` (SP full, Whammy suppressed) | `rx=23041` | **CONFIRMADO** |
| `combo-both` | `sp=true, wh=true` | `ly=30000 lx=30000 -> ry=32767, whammy=32767` | `rx=32513` (both active) | `rx=23041` | **CONFIRMADO** |
| `legacy-physical` | `input_guitar_motion_physical=true` (new flags omitted) | `physical channels enabled (star_power=true, whammy=true)` | `subtype=0x07 mask=0xF13F` | `rx=23041` | **CONFIRMADO** |

### Performance Impact (Stock Clocks, 720p Handheld, *Slow Ride* Steady-State 20 s)

| Build | Fresh FPS | Mean (ms) | p50 (ms) | p95 (ms) | p99 (ms) | Frames >50 ms | PCM Audio Packets (`invalid`) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `baseline-69d4437` (cold gameplay shader cache) | 23.870 | 41.894 | 33.335 | 33.540 | 66.904 | 13 | 3,051 (`0`) |
| `indep-motion` (warm, `sp=true, wh=true`) | **29.725** | **33.642** | **33.332** | **33.491** | **33.661** | **2** | **3,067 (`0`)** |

Zero measurable FPS, frametime, or audio regression versus stock 30 FPS reference. Full `combined4` performance certification remains preserved as a public-release prerequisite.

---

## 4. Evidence & Manual Physical Test Protocol (`PENDIENTE`)

- Evidence artifacts: `gh3-ns-p41-independent-motion/out/hw/` (`b-matrix-summary.json`, `combo-*.log`, `legacy-physical.log`) and `gh3-ns-p41-independent-motion/out/perf/` (`perf-parsed.json`, `indep-motion.bin`, `indep-motion/pcm/manifest.json`).
- **Required physical hands-on check before promoting `MOTION WHAMMY PASS` / `MOTION STAR POWER PASS`:** Boot `gh3-p41-indep-motion.nro` with detached Joy-Con L/R and manually play through all 4 settings combinations verifying (1) Whammy-only responds to Right Joy-Con twist while Left tilt does not fire Star Power, (2) Star Power-only responds to Left Joy-Con lift while Right twist does not modulate Whammy, (3) Both active works simultaneously without cross-triggering, (4) Off/Off disables both sensors while Minus and Right Stick RX continue working, plus disconnect/reconnect recovery.
