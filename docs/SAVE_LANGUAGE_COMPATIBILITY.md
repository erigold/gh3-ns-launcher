# Investigation Report · Cross-Language Save Compatibility in GH3-NS

Independent technical investigation conducted against the local `gh3-ns`
recompilation tree, the patched ReXGlue SDK (`gh3-ns-joycon-motion/sdk`),
Multi5 disc localized QB scripts (`DATA/COMPRESSED/PAK/qb*.pab.xen`), and
archived Phase 9.2 / 9.3 hardware validation evidence (`gh3-ns-shader-cache-prewarm`).
No real save files or port binaries were modified.

## 1. Original Incident Recovery (`CONFIRMADO`)

* **Source reports**:
  * `gh3-ns-joycon-motion/docs/sessions/2026-12-21-multilanguage-hardware-validation.md` (Phase 9.2)
  * `gh3-ns-installer/docs/VALIDATION-LANGUAGE.md` (Phases 9.3 and 9.4)
  * `gh3-ns-shader-cache-prewarm/out/phase92/save-namespace.json`
* **Observed symptoms**:
  * On `0.5.0-69d4437` (`cdc70107...`), changing `user_language = 1` (English)
    to `user_language = 5` (Spanish) localized menus, HUD and messages, and
    preserved custom songs (`7` packages merged).
  * However, the game failed to load the existing English save container
    `sdmc:/switch/gh3-nx/gh3/B13EBABEBABEBABE/415607F7/00000001/Progress/`
    (`s000.d`, `toc.dat`, `__thumbnail.png`).
  * The runtime log recorded missing files inside the mounted `SAVE:\`
    container:
    `Switch VFS open: parent '\Device\Content\1\' has no child 's000.d' for 'SAVE:\s000.d'`
    and `'SAVE:\toc.dat'`.
  * GH3 created a brand new save container at
    `.../415607F7/00000001/Progreso/` (`s000.d` = `262,144` B, `toc.dat` = `16,384` B,
    `__thumbnail.png` = `2,048` B) while leaving `Progress/` untouched with its
    original SHA-256 digests (`03dac860...`, `31729960...`, `95bfb466...`).
* **Prior resolution status**:
  * **Unresolved** for existing installations. Phase 9.3/9.4 approved the web
    installer language selector **only for clean installations** (`VALIDATION-LANGUAGE.md`),
    leaving `user_language` changes blocked on existing profiles.

## 2. Root Cause Analysis (`CONFIRMADO`)

Inspecting all five localized Multi5 QB archives (`qb.pab.xen`, `qb_g.pab.xen`,
`qb_f.pab.xen`, `qb_s.pab.xen`, `qb_i.pab.xen`, raw DEFLATE decompressed in
memory), the recompiled Xbox 360 guest code (`gh3-ns/generated/default/`), and
ReXGlue's XAM content layer (`sdk/src/system/xam/content_manager.cpp`) confirms
the exact mechanism:

### 2.1 Localized Container Name in Game QB Scripts

In every localized `qb*.pab.xen`, the memory-card script table defines two
adjacent UTF-16BE string globals plus an invariant type checksum:

|Language|`user_language`|Archive|`memcard_content_name` (`0x628A4E84`)|`memcard_file_name` (`0xD80F11DB`)|Type key (`0xDDFE0DB9`)|
|---|---:|---|---|---|---|
|English|1|`qb.pab.xen`|`Progress`|`GH3Progress`|`progress`|
|German|3|`qb_g.pab.xen`|`Fortschritt`|`GH3Progress`|`progress`|
|French|4|`qb_f.pab.xen`|`Progression`|`GH3Progress`|`progress`|
|Spanish|5|`qb_s.pab.xen`|`Progreso`|`GH3Progress`|`progress`|
|Italian|6|`qb_i.pab.xen`|`Progresso`|`GH3Progress`|`progress`|

### 2.2 Guest `XCONTENT_DATA` Construction and XAM Content Resolution

1. In `sub_822B4EA0` (`gh3_recomp.120.cpp:7630`), the guest populates the
   308-byte `XCONTENT_DATA` structure before invoking `sub_824AC310` ->
   `sub_824ABFF8` -> `__imp__XamContentCreateEx` (`gh3_recomp.46.cpp:9568`,
   `gh3_recomp.100.cpp:8501`, `gh3_recomp.136.cpp:2374`):
   * Copies 42 ASCII bytes from `r30 + 43` into `XCONTENT_DATA.file_name` (+264),
     derived from **`memcard_content_name`** (localized per language).
   * Copies 256 UTF-16BE bytes from `r30 + 0` into `XCONTENT_DATA.display_name`
     (+8), also derived from `memcard_content_name`.
   * Sets `content_type = 1` (`XContentType::kSavedGame`).
2. In ReXGlue `ContentManager::ResolvePackagePath()`
   (`sdk/src/system/xam/content_manager.cpp:102`):
   ```cpp
   return ResolvePackageRoot(used_xuid, data.content_type, data.title_id)
          / rex::to_path(data.file_name());
   ```
   This maps `data.file_name()` directly to a physical directory name under
   `<user_data_root>/<xuid>/415607F7/00000001/`.
3. Consequently, **the root cause is container identification/location driven
   by localized QB resources (`memcard_content_name`)**: each language asks
   XAM to open/create a different physical directory (`Progress`, `Fortschritt`,
   `Progression`, `Progreso`, `Progresso`).

### 2.3 Internal Save Payload Analysis (`toc.dat` and `s000.d`)

* Static inspection of `Progress/toc.dat` (`16,384` B, from Phase 9.2 backup):
  * Bytes `0x00..0x03`: `04a15733` (checksum/header)
  * Bytes `0x04..0x07`: `04000000` (format version 4)
  * Bytes `0x08..0x0B`: `ddfe0db9` (`QbKeyCrc("progress")`, **language-invariant**)
  * Bytes `0x0C..0x17`: `47483350726f677265737300` (`"GH3Progress"`,
    `memcard_file_name`, **language-invariant**)
* Static inspection of all `__imp__XGetLanguage` call sites in `gh3-ns/generated/`:
  * Only two guest call sites exist: `0x82550218` (`gh3_recomp.0.cpp:19784`,
    Xbox Live/network metadata) and `0x82136820` (`gh3_recomp.23.cpp:1412`,
    startup localized PAK selection).
  * Neither call site participates in `s000.d` or `toc.dat` binary
    serialization/deserialization.
* **Classification**:
  * **CONFIRMADO**: Container path mismatch (`Progress` vs `Progreso` vs
    `Fortschritt` / `Progression` / `Progresso`) caused by localized
    `memcard_content_name` passed as `XCONTENT_DATA.file_name`.
  * **HIPÓTESIS (pendiente de experimento en Switch física con copias aisladas)**:
    Because `toc.dat` and `s000.d` use invariant keys (`GH3Progress` / `0xDDFE0DB9`)
    and identical file sizes across EN and ES (`262,144` / `16,384` / `2,048` B),
    the binary save payload is likely cross-language compatible once mapped to
    the same physical container. This **cannot** be declared confirmed until
    tested on isolated save copies across all 5 languages on real Switch hardware
    verifying career progress, Quickplay scores, unlocks, shop items and
    achievements.

## 3. Independent Technical Proposal for GH3-NS (Port Side)

Do **not** modify disc `qb*.pab.xen` archives and do **not** perform destructive
in-place save directory renames from the launcher.

Proposed isolated fix in `gh3-ns` (for a future authorized port release):

1. **Title-scoped container alias in `ContentManager` (for `title_id == 0x415607F7`, `content_type == kSavedGame`)**:
   * Recognize the closed allowlist of known GH3 Multi5 localized save container
     names: `{"Progress", "Fortschritt", "Progression", "Progreso", "Progresso"}`.
   * When `ResolvePackagePath()` / `ListContent()` / `XamContentCreateEx`
     receives any name in that set:
     * Inspect `00000001/` for existing directories in that allowlist.
     * If **exactly one** valid container exists (contains `s000.d` and `toc.dat`),
       resolve the request transparently to that existing container (and mirror
       the requested `file_name` in enumeration so the guest sees its expected
       slot).
     * If **zero** containers exist, create the canonical container (`Progress`,
       or the requested name) normally.
     * If **two or more** distinct containers exist (e.g. a user already has both
       `Progress` and `Progreso`), **do not merge or overwrite automatically** —
       fall back to exact requested `file_name` and log a warning so no progress
       is lost.
2. **Required validation before unlocking `user_language` in Launcher**:
   * Isolated Switch hardware matrix using **copies** of a populated English
     save (`s000.d` + `toc.dat` + `__thumbnail.png`) booted across all 5
     supported languages (`1, 3, 4, 5, 6`), verifying career progress, Quickplay
     scores, band/character unlocks, save-back round-trip back to English, and
     zero achievement or DLC regressions.

## 4. Independent Verdict

* **For unlocking `user_language` in Phase 4**: **`NO-GO`** (`CONFIRMADO` —
  stable `0.5.0-69d4437` still splits saves into separate localized folders;
  `Game Language` must remain strictly read-only in Settings Manager).
* **For the proposed GH3-NS port-side container normalization fix**:
  **`GO` for separate, explicitly authorized port investigation/validation**
  using isolated save copies across all 5 languages on physical Switch hardware.
