# GH3-NS — Phase 4.1 Block A: Save Language Compatibility Validation

**Branch:** `feature/save-language-compat` (worktree `gh3-ns-p41-save-compat`, based on `5e4b43d` / `v2026.12.21.1`)  
**Commit:** `f2210808a2c780debbeced8f8b5d6f357207a385`  
**Experimental Switch NRO:** `gh3-p41-save-compat.nro` (`65,759,286` B, SHA-256 `82dd79d9a5acacbbda58b0eb4f51739082bab6303eb37d45ec267836979754f1`)  
**Baseline stable installation (`sdmc:/switch/gh3-nx/`):** Never modified (strictly read-only `game/` mount during isolated trials).

## Verdict

- **Block A.1 (Binary Compatibility):** **`CONFIRMADO` — PASS** across all 5 Multi5 languages (`EN`, `DE`, `FR`, `ES`, `IT`).
- **Block A.2 (Container Normalization & Conflict Safety):** **`CONFIRMADO` — `SAVE LANGUAGE COMPATIBILITY PASS`** across all 5 Multi5 languages + negative conflict preservation verified on physical Nintendo Switch.
- **Launcher `user_language` Unlock Status:** Remains **read-only / locked** in `gh3-ns-launcher` pending express user authorization per Phase 4.1 Bloque D policy.

---

## 1. Root Cause Recap (`CONFIRMADO`)

As established in [SAVE_LANGUAGE_COMPATIBILITY.md](SAVE_LANGUAGE_COMPATIBILITY.md):
- Multi5 `DATA/COMPRESSED/PAK/qb{,_g,_f,_s,_i}.pab.xen` translate `memcard_content_name` (`0x628A4E84`) into five container folder names:
  - English (`user_language = 1`): `Progress`
  - German (`user_language = 3`): `Fortschritt`
  - French (`user_language = 4`): `Progression`
  - Spanish (`user_language = 5`): `Progreso`
  - Italian (`user_language = 6`): `Progresso`
- `memcard_file_name` (`0xD80F11DB` = `"GH3Progress"`), `toc.dat` header (`0x04a15733`, v4, `0xddfe0db9`), and `s000.d` payload format are identical across all five languages.
- Stock `0.5.0-69d4437` mapped `data.file_name()` directly in `ContentManager::ResolvePackagePath()`, causing non-English boots to miss `Progress/` and create a separate localized directory under `00000001/`.

---

## 2. Phase A.1 — Binary Compatibility Validation on Physical Switch (`CONFIRMADO`)

### Setup
- Binary: Unmodified stable `0.5.0-69d4437` (`cdc70107d79b70643365ddf0d8527a2b7cbca4c5e99371ada88fcbad76d976d7`).
- Isolated SD roots: `/switch/p41-a1/{en,de,fr,es,it}/gh3/` and `/switch/p41-a1/rt-{de,fr,es,it}/gh3/`, seeded from the verified backup of the real English save (`s000.d` = `03dac860d8fe02649f21cb8ec45757f11b0b88b3930a4ed55d95d858bc4fcdbb`, `toc.dat` = `3172996087418cbebf0abf76f0a3586ad548fcbcb900f88b51d0c75d25d23dc7`, `__thumbnail.png` = `95bfb466c62d6152be15768fd327cf3d1f891717732a23316bc19ee840a35efb`) placed into each language's localized container folder.
- Clocks: Stock handheld 720p (`--gh3_switch_gpu_boost=false --switch_gpu_mhz=0`).

### Results Matrix

| Language (`user_language`) | Container | Load Existing Score (`Slow Ride`, 3★) | Create Career Band `"A"` & Explicit Save (`Options -> Save/Load -> Save Game`) | Mutated `s000.d` SHA-256 (prefix) | Mutated `toc.dat` SHA-256 (prefix) | Persistence After Restart (`boot2`) | Round-Trip Back to English (`user_language = 1`) | Status |
|---|---|---|---|---|---|---|---|---|
| English (`1`) | `Progress` | `42,545` (3★) | Baseline reference | `03dac860...` | `31729960...` | N/A (seed) | Reference | **CONFIRMADO** |
| German (`3`) | `Fortschritt` | `42.545` (3★) | Band `"A"` -> `ÜBERSCHREIBEN` | `3b88b73c...` | `fd839516...` | `42.545` + `BAND WÄHLEN` (`LEICHT 0 VON 42 SONGS`) | `42,545` + `CHOOSE BAND` (`EASY 0 OF 42 SONGS`) | **CONFIRMADO** |
| French (`4`) | `Progression` | `42 545` (3★) | Band `"A"` -> `ÉCRASER` | `16135b25...` | `b8bbb06c...` | `42 545` + `CHOISIR GROUPE` (`FACILE 0 SUR 42 CHANSONS`) | `42,545` + `CHOOSE BAND` (`EASY 0 OF 42 SONGS`) | **CONFIRMADO** |
| Spanish (`5`) | `Progreso` | `42.545` (3★) | Band `"A"` -> `SOBREESCRIBIR` | `0691b8cd...` | `ec530f4b...` | `42.545` + `ELEGIR GRUPO` (`FÁCIL 0 DE 42 TEMAS`) | `42,545` + `CHOOSE BAND` (`EASY 0 OF 42 SONGS`) | **CONFIRMADO** |
| Italian (`6`) | `Progresso` | `42.545` (3★) | Band `"A"` -> `SOVRASCRIVI` | `21dfe74c...` | `1d87ee5b...` | `42.545` + `SCEGLI GRUPPO` (`FACILE 0 CANZONI SU 42`) | `42,545` + `CHOOSE BAND` (`EASY 0 OF 42 SONGS`) | **CONFIRMADO** |

**Conclusion A.1 (`CONFIRMADO`):** GH3's `s000.d` / `toc.dat` binary format is 100% interoperable across English, German, French, Spanish, and Italian for loading, saving new career progress, persisting across restarts, and round-tripping back to English without corruption or data loss.

---

## 3. Phase A.2 — Container Normalization in Compatibility Layer (`CONFIRMADO`)

### Implementation
Patch: `patches/rexglue-local/0018-gh3-save-language-container-compat.patch` (registered in `patches/rexglue-local/series`).
- New header `include/rex/system/xam/gh3_save_compat.h` + localized hooks in `include/rex/system/xam/content_manager.h` and `src/system/xam/content_manager.cpp`.
- **ABI safety:** Instance layout (`sizeof(ContentManager)`) is kept identical to `0.5.0-69d4437`; sticky `CREATE_ALWAYS` container tracking and one-shot conflict-log state live in a mutex-guarded side map in `content_manager.cpp` (cleaned in `~ContentManager()`).
- **Strict scope:** Applies ONLY when `title_id == 0x415607F7`, `content_type == XContentType::kSavedGame` (`00000001`), and `file_name` is in the closed 5-element Multi5 allowlist (`Progress`, `Fortschritt`, `Progression`, `Progreso`, `Progresso`). DLC (`00000002`) and all other titles/containers are completely unaffected.
- **Resolution rules:**
  1. **Single valid container on disk (e.g. `Progress/`):** All 5 languages transparently resolve `ResolvePackagePath`, header read/write, delete/recreate (`CREATE_ALWAYS` sticky tracking), and `ListContent` enumeration to that single container without moving or renaming the directory on disk.
  2. **Zero containers on disk:** Creates the requested localized container normally; subsequent language changes reuse that single container.
  3. **Conflict (`>= 2` valid localized containers, e.g. `Progress/` + `Progreso/`):** Logs an explicit `REXLOG_WARN`, refuses silent merge or overwrite, disables aliasing in both path resolution and enumeration, and falls back to exact requested physical paths so every historical save remains intact and recoverable.

### Host Unit Tests (`CONFIRMADO`)
- Test suite: `tests/test_save_language_compat.py` (compiled C++23 `-Wall -Wextra`).
- Verified: single English container from all 5 languages, single Spanish container from all 5 languages, zero-container creation, sticky `CREATE_ALWAYS` container name preservation, dual-container conflict detection & non-aliasing, and scope isolation (other title ID, DLC `00000002`, non-allowlisted save name).
- Result: **`1 passed in 0.80s`** + `git apply --check` PASS.

### Physical Nintendo Switch Validation (`CONFIRMADO`)

#### Positive Test: Single Shared Container Across All 5 Languages (`/switch/p41-a2/shared/gh3`)
Initial disk state under `00000001/`: **ONLY `Progress/`** (English save `03dac860...`, no Career band).
Executed sequentially on the **same `user_data_root`** with `gh3-p41-save-compat.nro`:

| Step | Language (`user_language`) | Log Resolution | Observed Quickplay | Observed Career |
|---|---|---|---|---|
| 1 | Spanish (`5`) | `'Progreso' -> 'Progress'` | `Slow Ride` `42.545` (3★) | Created Band `"A"` & saved via `SOBREESCRIBIR` |
| 2 | German (`3`) | `'Fortschritt' -> 'Progress'` | `Slow Ride` `42.545` (3★) | `BAND WÄHLEN` -> `LEICHT 0 VON 42 SONGS` |
| 3 | French (`4`) | `'Progression' -> 'Progress'` | `Slow Ride` `42 545` (3★) | `CHOISIR GROUPE` -> `FACILE 0 SUR 42 CHANSONS` |
| 4 | Italian (`6`) | `'Progresso' -> 'Progress'` | `Slow Ride` `42.545` (3★) | `SCEGLI GRUPPO` -> `FACILE 0 CANZONI SU 42` |
| 5 | English (`1`) | Direct `Progress` | `Slow Ride` `42,545` (3★) | `CHOOSE BAND` -> `EASY 0 OF 42 SONGS` |

Final FTP directory audit of `/switch/p41-a2/shared/gh3/B13EBABEBABEBABE/415607F7/00000001/`:
- Containers present: **`["Progress"]`** ONLY (zero duplicate localized directories created!).
- `Progress/s000.d`: `262,144` B, SHA-256 `2faffaa8245d6cde07dd263254ff3e97ba6a3ca9b518404ab715d86ad53e5199`.
- `Progress/toc.dat`: `16,384` B, SHA-256 `ad4b8864517d168bc06212015b069eb71185161095f7c951dacab5b718f39424`.

#### Negative Test: Multi-Save Conflict Preservation (`/switch/p41-a2/conflict/gh3`)
Seeded BOTH `Progress/` (original English save `03dac860...`, no Band `"A"`) AND `Progreso/` (distinct Spanish save `0691b8cd...`, with Band `"A"`). Booted in Spanish (`user_language = 5`):
- Logged explicit warning:
  `[warning] gh3-save-compat: multiple localized save containers [Progress, Progreso] under /switch/p41-a2/conflict/gh3/B13EBABEBABEBABE/415607F7/00000001; listing exact physical containers without aliasing`
- Spanish loaded its exact `Progreso/` save (`ELEGIR GRUPO` -> `FÁCIL 0 DE 42 TEMAS`, `42.545`).
- Post-run FTP SHA-256 audit confirmed **BOTH containers preserved byte-for-byte**:
  - `Progress/s000.d` = `03dac860d8fe02649f21cb8ec45757f11b0b88b3930a4ed55d95d858bc4fcdbb` (unchanged!)
  - `Progreso/s000.d` = `0691b8cd7bf3f26fceadcfe8a11cfcf24f06e712757809bbf4c4e711bd8eccb0` (unchanged!)

---

## 4. Evidence & Captures

- A.1 stage & boot captures/logs: `gh3-ns-p41-save-compat/out/a1/` (`boot1-en/`, `boot1write-{de,fr,es,it}/`, `boot2-{de,fr,es,it}/`, `rt-from-{de,fr,es,it}-en/`, `inspect-report.json`).
- A.2 shared 5-language & conflict captures/logs: `gh3-ns-p41-save-compat/out/a2/` (`a2-shared-{1-es..5-en}/`, `a2-conflict-es-es/`, `a2-summary.json`).

## 5. Pending Risks & Next Gate

- **Risk (`CONFIRMADO`, mitigated):** If a user previously booted an unpatched build in another language and already has two save folders (e.g. `Progress` and `Progreso`), the patch safely refuses automatic merge and logs a warning; manual user selection/backup would be needed for conflict resolution in a future Backup/Save Manager.
- **Gate (`PENDIENTE`):** Unlocking `user_language` editing in `gh3-ns-launcher` requires (1) integrating `0018-gh3-save-language-container-compat.patch` into a signed/approved GH3-NS release build and (2) **express user authorization**.
