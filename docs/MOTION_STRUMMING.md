# GH3-NS — Phase 4.1 Block C: Motion Strumming Research & Prototype

**Branch:** `feature/motion-strumming-research` (worktree `gh3-ns-p41-motion-strumming`, based on `5e4b43d` / `v2026.12.21.1`)  
**Commit:** `b9e150c6013f065d1dc47f93f227b71c24d5d705`  
**Experimental Switch NRO:** `gh3-p41-strum-proto.nro` (`65,738,806` B, SHA-256 `adba6bb28a3acceba6283e20c6a80bcee2b33868948019999b8dc750c7c7af01`)

## Verdict

- **Block C.1 (Signal, Sampling, Path & Interference Investigation):** **`CONFIRMADO`**
- **Block C.2 (Isolated Off-by-Default Prototype & Host Verification):** **`CONFIRMADO`** (algorithmic prototype implemented, off by default, host benchmark & Switch 200 Hz performance overhead verified).
- **Block C.3 (Physical Gameplay Certification — Including Fast / Expert):** **`PENDIENTE` — BLOCKED FOR PRODUCTION / LAUNCHER EXPOSURE**
- **Launcher Strumming Mode Policy:** **`Controller` remains the sole enabled default option** (`StrummingMode::JoyConMotion` remains blocked in `gh3-ns-launcher`) until physical detached Joy-Con gameplay trials across Easy/Medium/Hard/Expert songs confirm acceptable hit-rate, false-positive rate, and wrist-recoil rejection.

---

## 1. C.1 Technical Investigation (`CONFIRMADO`)

### Available IMU Signals & Effective Sampling Rate
- `libnx` `hidGetSixAxisSensorStates(handle, states, count)` reads a lock-free **17-entry LIFO ring buffer** in Horizon HID shared memory sampled at **~200 Hz (`5.0 ms` per sample)** with zero IPC overhead.
- Each `HidSixAxisSensorState` exposes:
  - `acceleration` (`HidVector`, units of `1G`),
  - `angular_velocity` (`HidVector`, units of `turns/s` = `360°/s`),
  - `angle` (integrated turns),
  - `direction` (3×3 fused orientation matrix).
- Stock `GuitarMotionWorker` polls `count = 1` every `16 ms` (`62.5 Hz`), discarding 2–3 samples per tick. Draining all `17` samples chronologically recovers the full 200 Hz gyro waveform, and reducing the active worker sleep to `5 ms` (`200 Hz`) cuts worker wake latency from `0..16 ms` (avg `8 ms`) to `0..5 ms` (avg `2.5 ms`).

### Conventional Strum Path & Pulse-Width Constraint
- Conventional strumming delivers `X_INPUT_GAMEPAD_DPAD_UP` (`0x0001`, Strum Up) and `X_INPUT_GAMEPAD_DPAD_DOWN` (`0x0002`, Strum Down) through `GuitarAltState()` into guest `XInputGetState`.
- At **30 FPS stock handheld (`33.33 ms/frame`)**, any synthesized digital strum pulse shorter than `~34 ms` risks falling completely between guest frame polls. Therefore the prototype holds the emitted `DPAD_DOWN`/`DPAD_UP` bit for **`36 ms`** (`pulse_hold_ns = 36'000'000`), while allowing an opposite-direction strum to preempt immediately so rapid alternating strums incur zero artificial hold dead time.

### Cross-Axis Interference Analysis (Whammy & Star Power)
- **Left Joy-Con (fret hand):** Star Power uses fused gravity orientation around the **X-axis** (`25°`). Physically decoupled from the strumming hand.
- **Right Joy-Con (strumming hand):** Whammy uses gravity inclination around the **Y-axis** (`10°..30°`, slow wrist roll).
- **Strum gesture:** Rapid wrist flick up/down along **`angular_velocity.x`** (orthogonal to Whammy's Y-axis roll and invariant to static gravity pose).
- **Hardest physical problem (`CONFIRMADO`):** Mechanical wrist **stop-recoil**. Stopping a fast down-strum produces an immediate opposite-sign deceleration impulse (`-wx`) peaking `15–25 ms` after onset. Naively triggering on threshold crossings causes double-strums, whereas a long blind lockout (`>100 ms`) prevents Expert 16th-note alt-strumming (`83.3 ms` per note at 180 BPM; `71.4 ms` at 210 BPM).

---

## 2. C.2 Isolated Prototype Architecture (`CONFIRMADO`)

Patch: `patches/rexglue-local/0018-xinput-guitar-motion-strumming-prototype.patch` (registered in `patches/rexglue-local/series`, **off by default**).

### New Experimental CVARs
- `input_guitar_motion_physical_strum` (`bool`, default **`false`**, `kInitOnly`)
- `input_guitar_motion_physical_strum_tps` (`double`, default `0.45` turns/s = `162°/s`, range `0.15..1.50`)
- `input_guitar_motion_physical_strum_invert` (`bool`, default `false`)

### Detector Algorithm (`include/rex/input/switch/guitar_motion_strum.h`)
1. **200 Hz LIFO drain:** Processes all new `HidSixAxisSensorState` samples in ascending `sampling_number` order.
2. **Spike rejection:** Requires `>= 2` consecutive 200 Hz samples (`10 ms`) above `trigger_tps` (`0.45 tps`).
3. **Whammy crosstalk guard:** Suppresses strum confirmation when `|angular_velocity.y| > 0.75 * max(|wx|, 0.05)`.
4. **Two-stage asymmetric anti-recoil gate:**
   - Hard blanking for `25 ms` immediately after firing (eliminates primary mechanical stop-recoil peak).
   - Elevated opposite-direction reversal window (`25..75 ms`): requires `1.35 * trigger_tps` (`~219°/s`) sustained for `3` consecutive samples (`15 ms`), separating deliberate Expert alternating strokes from weaker passive wrist bounce.
   - Same-direction refractory: `65 ms` (up to `15.3` same-direction strums/s) + gyro return below release hysteresis (`0.15 tps`).
5. **Non-destructive conventional fallback:** `GuitarAltState` OR-merges `motion.strum_buttons` with conventional `state.gamepad.buttons`, preserving D-Pad strumming and fret buttons at all times.
6. **Disconnect/reconnect safety:** Loss of `HidSixAxisSensorAttribute_IsConnected` or timestamp gap `> 150 ms` immediately resets pending state and clears active pulses.

### Quantitative Latency Budget vs Conventional D-Pad (`CONFIRMADO` Analytical + Host)

| Stage | Conventional D-Pad | Motion Strumming Prototype (200 Hz) |
|---|---|---|
| Physical actuation / threshold crossing | `~1–3 ms` mechanical switch travel | `5–10 ms` (2 samples at 200 Hz from `0.45 tps` crossing; `15 ms` inside reversal guard) |
| Worker / HID polling delay | `0 ms` (read directly in `XInputGetState`) | `0–5 ms` (avg `2.5 ms` at 5 ms worker tick) |
| Guest poll cadence (30 FPS handheld) | `0–33.3 ms` (avg `16.7 ms`) | `0–33.3 ms` (avg `16.7 ms`) |
| **Added delta vs conventional** | `0 ms` (reference) | **`+7.5 to +17.5 ms`** algorithmic + polling delta |

GH3 timing hit window is roughly `±50–70 ms` (varies slightly by engine/difficulty). An added `+7.5..17.5 ms` algorithmic delta is theoretically inside the Easy/Medium/Hard window and borderline-tight for dense Expert 16th-note streams where human wrist kinematics and stop-recoil variance dominate real-world precision.

### Host Verification Suite (`tests/test_joycon_motion_strumming.py` — `CONFIRMADO`)
Compiled C++23 (`-Wall -Wextra`), result: **`1 passed in 0.62s`**:
- Single down-strum with simulated stop-recoil (`-0.50 tps`): **1/1 detected**, **0 double triggers**, `5 ms` from threshold crossing, pulse survives `33 ms` (30 FPS) and clears by `40 ms`.
- Single up-strum with recoil: **1/1 detected**, **0 double triggers**.
- Rapid alternating Expert 16th notes (`16` strokes at `85 ms` spacing ≈ 176 BPM 16ths): **16/16 detected** in exact alternating `+1/-1` sequence, detection latency `<= 15 ms`.
- Rapid consecutive same-direction (`10` down-strums at `100 ms` spacing = 10 strums/s): **10/10 detected**.
- Rest tremor + isolated 5 ms spikes (`2,000` samples = 10 s): **0 false positives**.
- Aggressive simultaneous Whammy Y-axis pumping (`0.90 tps` Y with `0.48 tps` X bleed, `400` samples): **0 false strums**.
- Disconnect mid-stroke & clean reconnect + `GuitarAltState` OR-merge with frets/D-Pad: **PASS**.

### Switch 200 Hz Worker Performance Check (`CONFIRMADO`)
Measured on physical Nintendo Switch OLED (`192.168.1.39`, stock handheld 720p, *Slow Ride* steady-state 20 s, `input_guitar_motion_physical_strum=true`):
- **Fresh FPS:** **`29.850 FPS`** (`p50 = 33.331 ms`, `p95 = 33.527 ms`, `p99 = 33.657 ms`, `max = 66.852 ms`, `3` frames `>50 ms`).
- **Audio:** `3,003` PCM packets, **`0` invalid**.
- **Conclusion:** Draining the 17-entry 200 Hz HID LIFO at a 5 ms worker cadence has **zero measurable FPS or audio cost** on Switch stock clocks.

---

## 3. C.3 Physical Gameplay Validation Block (`PENDIENTE`)

Per Phase 4.1 C.3 acceptance rules:
- `MOTION STRUMMING PASS` **cannot** be certified via T16C automation or synthetic host waveforms alone.
- Real human wrist kinematics (grip angle, forearm inertia, strumming endurance, high-BPM Expert alt-strum recoil vs slow ballad false triggers) must be measured on physical Nintendo Switch with detached Joy-Con R across Easy, Medium, Hard, and Expert tracks, logging: physical strokes attempted, `guitar-strum` events fired, notes hit, missed strums, false triggers, and perceived latency.
- **Proposed Quantitative Acceptance Criteria for Future Physical Trial:**
  - Detection recall `>= 98%` on Medium/Hard sustained passages and `>= 95%` on Expert 16th-note alt-strum bursts (`>= 160 BPM`).
  - False-positive / double-trigger rate `<= 1%` across full songs (and `0` cross-triggers during Whammy holds).
  - End-to-end added latency `<= 20 ms` vs conventional D-Pad.
- **Current Decision:** Keep `Controller` as the sole exposed strumming mode in `gh3-ns-launcher` and keep `input_guitar_motion_physical_strum = false` by default.
