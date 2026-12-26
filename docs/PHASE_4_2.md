# GH3-NS — Phase 4.2: Candidate Consolidation & Physical Validation

**Fecha:** 2026-12-26  
**Estado:** Completado — detenido en espera de autorización expresa antes de Phase 5 o fusiones a `main`.  
**Política de evidencia:** Cada hallazgo se clasifica como `CONFIRMADO`, `HIPÓTESIS`, `DESCARTADO` o `PENDIENTE`. Ningún cambio fue fusionado a `main` ni publicado en remotos.

---

## 1. Artefactos, Ramas, Commits y Huellas SHA-256

| Componente | Repositorio / Worktree | Rama local | Commit | Artefacto NRO | Tamaño (bytes) | SHA-256 completo | Reproducibilidad |
| --- | --- | --- | --- | --- | ---: | --- | --- |
| **Candidato A+B (GH3-NS)** | `gh3-ns-p42-candidate` | `feature/p41-release-candidate` | `30fb6b21f8616deb915cf423dd9017845bb0b417` | `out/builds/run1/p42-candidate/gh3-p42-candidate.nro` | `65,763,382` | `dc79da7ac75c077b1660308942058119b90fc546ded86e10cd889f6832ac73fb` | `CONFIRMADO` (`run1 == run2`, bit-exacto; ELF `f0923c4a08dd82d3360f5334da857d7448982a5740bc6b54388bc7826bf742fa`) |
| **Prototipo Motion Strumming (aislado)** | `gh3-ns-p41-motion-strumming` | `feature/motion-strumming-research` | `b9e150c6013f065d1dc47f93f227b71c24d5d705` | `out/builds/p41-strum-proto/gh3-p41-strum-proto.nro` | `65,738,806` | `adba6bb28a3acceba6283e20c6a80bcee2b33868948019999b8dc750c7c7af01` | `CONFIRMADO` (excluido del candidato A+B; desactivado por defecto) |
| **GH3-NS Launcher (Settings Manager)** | `gh3-ns-launcher` | `feature/settings-p42-candidate` | *(commit de cierre de Phase 4.2 sobre `54bd54717480f6405f6f476809cb629c15de797c`)* | `build/p42switch/gh3-ns-launcher.nro` | `9,195,576` | `2fcab457cb1f632ae5305fc31df4e7257d7dbc2bf748a5c8bae3e7da71a4076f` | `CONFIRMADO` (`build/p42switch == build/p42repeat`, bit-exacto) |
| **Base estable de referencia (GH3-NS)** | `gh3-ns-joycon-motion` | `feature/joycon-motion` (`v2026.12.21.1`) | `5e4b43d` (`0.5.0-69d4437`) | `sdmc:/switch/gh3-nx/gh3-nx.nro` | `65,734,710` | `cdc70107d79b70643365ddf0d8527a2b7cbca4c5e99371ada88fcbad76d976d7` | `CONFIRMADO` (intacto en microSD) |

---

## 2. Consolidación del Candidato A+B (`feature/p41-release-candidate`)

- **Base:** `5e4b43d` (`v2026.12.21.1`, equivalente al release estable `0.5.0-69d4437`).
- **Parches integrados exclusivamente:**
  1. `patches/rexglue-local/0018-gh3-save-language-container-compat.patch` (proveniente de `f2210808a2c780debbeced8f8b5d6f357207a385`, normalizado con encabezados `a/` y `b/` en `30fb6b21`).
  2. `patches/rexglue-local/0019-xinput-guitar-independent-motion.patch` (proveniente de `adc03a6245d8d9fe3b747f2317870f650281b2d8`).
- **Exclusiones verificadas:** Motion Strumming (`b9e150c6`) **no** fue incluido (`strings` en `gh3-p42-candidate.nro` confirma presencia de `gh3-save-compat: resolved localized container`, `input_guitar_motion_physical_whammy` e `input_guitar_motion_physical_star_power`, y ausencia de código de rasgueo por movimiento).
- **Conflictos entre A y B:** Ninguno (`0018` modifica `content_manager.cpp` / `xam_content.cpp`; `0019` modifica `guitar_motion_sensor.h` / `input_system.cpp` / `switch_input_driver.cpp`).
- **Pruebas host (`pytest`):** `3 passed in 1.90s` (`test_save_language_compat.py`, `test_joycon_independent_motion.py`, `test_joycon_dual_motion.py`) — `CONFIRMADO`.
- **Nota de build resuelta:** Se detectó que `git -C out/sdk apply` dentro de un subdirectorio `out/` ignorado por `.gitignore` omitía silenciosamente los parches; se corrigió aplicando `0018` y `0019` con `patch -p1 -d out/sdk`, verificando símbolos con `strings` y confirmando identidad SHA-256 entre dos compilaciones limpias (`run1 == run2`).

---

## 3. Validación Adicional de Partidas Guardadas y Conflictos

Ejecutada en Nintendo Switch física sobre copias completamente aisladas bajo `/switch/p42-saves2/` (`gh3-ns-p42-candidate/out/p42_saves.py`; auditoría completa en `gh3-ns-p42-candidate/out/p42-saves/p42-saves-audit.json`), sin tocar `/switch/gh3-nx/`.

| Escenario | Estado inicial en `00000001/` | Prueba ejecutada en hardware | Comportamiento observado y trazas | Contenedores finales | Clasificación |
| --- | --- | --- | --- | --- | --- |
| **Solo `Progress/`** | `Progress/` (`s000.d` `03dac860...`, score `42,545`) | Arranque en ES (`user_language=5`) y regreso a EN (`1`) | ES registró `resolved localized container 'Progreso' -> 'Progress'`, cargó perfil y puntuación `42.545`; EN cargó directamente `Progress/` (complementando escritura ES->EN/DE/FR/IT validada en Phase 4.1). | `['Progress']` | `CONFIRMADO` |
| **Solo `Progreso/`** | `Progreso/` (`s000.d` `0691b8cd...`, Band `"A"`, `42,545`) | Arranque en EN (`1`), guardado (`OVERWRITE`), reinicio en ES (`5`) | EN registró `resolved localized container 'Progress' -> 'Progreso'`, cargó `CHOOSE BAND -> EASY 0 OF 42 SONGS`, guardó directamente sobre `Progreso/` (`s000.d` `60b668901987...`, `toc.dat` `02b0c4f0ea48...`); tras reiniciar en ES conservó `42.545` y `ELEGIR GRUPO`. | `['Progreso']` | `CONFIRMADO` |
| **Solo `Fortschritt/` (DE)** | `Fortschritt/` (`s000.d` `3b88b73c...`) | Arranque en FR (`4`) | FR registró `resolved localized container 'Progression' -> 'Fortschritt'`, cargó Band `"A"` y `42 545`, cero duplicados. | `['Fortschritt']` | `CONFIRMADO` |
| **Solo `Progression/` (FR)** | `Progression/` (`s000.d` `16135b25...`) | Arranque en IT (`6`) | IT registró `resolved localized container 'Progresso' -> 'Progression'`, cargó Band `"A"` y `42.545`, cero duplicados. | `['Progression']` | `CONFIRMADO` |
| **Solo `Progresso/` (IT)** | `Progresso/` (`s000.d` `21dfe74c...`) | Arranque en DE (`3`) | DE registró `resolved localized container 'Fortschritt' -> 'Progresso'`, cargó Band `"A"` y `42.545`, cero duplicados. | `['Progresso']` | `CONFIRMADO` |
| **Conflicto (`Progress/` + `Progreso/`)** | `Progress/` sin banda (`03dac860...`, `toc` `31729960...`) **+** `Progreso/` con Band `"A"` (`0691b8cd...`) | Arranque y guardado en ES (`5`), seguido de lectura en EN (`1`) | Ambos idiomas registraron `[warning] gh3-save-compat: multiple localized save containers [Progress, Progreso] ... listing exact physical containers without aliasing`. ES cargó y guardó **exclusivamente** en `Progreso/` (`s000.d` `60b668901987...`, `toc.dat` `4013e387901e...`); EN cargó su `Progress/` intacto (`ENTER BAND NAME`, `s000.d=03dac860d8fe...`, `toc.dat=317299608741...`, **idénticos byte a byte**). | `['Progreso', 'Progress']` | `CONFIRMADO` |
| **Instalación nueva sin partidas** | `00000001/` vacío | Creación de partida en ES (`5`), reinicio y carga en EN (`1`) | ES creó únicamente `Progreso/` (`s000.d` `2d02a5cad888...`); al reiniciar en EN resolvió `'Progress' -> 'Progreso'` y cargó `CHOOSE BAND -> EASY 0 OF 42 SONGS` sin crear `Progress/`. | `['Progreso']` | `CONFIRMADO` |

### Respuesta explícita ante conflictos (Sección 3)
- **Qué partida carga:** Cuando coexisten ≥ 2 contenedores localizados bajo `00000001/`, el aliasing se desactiva de forma determinista con aviso en log (`multiple localized save containers ... without aliasing`), por lo que cada idioma carga estrictamente su contenedor físico exacto (`Progreso/` en ES, `Progress/` en EN).
- **Dónde guarda el nuevo progreso:** Exclusivamente en el contenedor físico correspondiente al idioma activo (`Progreso/` en ES), sin tocar ni sobrescribir el otro contenedor (`Progress/` permaneció byte a byte inalterado).
- **Seguridad:** Cero fusiones automáticas, cero eliminaciones, cero pérdidas de acceso al progreso histórico.

---

## 4. Validación Física con Joy-Con Desacoplados (Candidato A+B)

Ejecutada manualmente por el usuario en Nintendo Switch física con Joy-Con izquierdo y derecho desacoplados sobre instalación aislada (`/switch/p42-phys/`, script `gh3-ns-p42-candidate/out/p42_phys_ab.py`; logs completos y resumen en `gh3-ns-p42-candidate/out/p42-phys-ab/ab-physical-summary.json`). **No se sustituyó con T16C.**

| Modo | Configuración (`whammy` / `star_power`) | Log `guitar-motion` | Muestras IMU (`side=L` / `side=R`) | Eventos activos IMU / guest | Confirmación física del usuario | Clasificación |
| --- | --- | --- | --- | --- | --- | --- |
| **1A `whammy-only`** | `true` / `false` | `physical channels enabled (star_power=false, whammy=true)` | `L = 0` / `R = 1,872` | `r_active = 922` (`relative_deg=10.2..19.8°`, `output=263..15,974`); `rx_mod = 3,689`; `l_active = 0`; `back_0x20 = 1` (`11:19:25.363`, fallback `-`) | Whammy por movimiento funcionó continuo; inclinar Joy-Con izquierdo **no** activó Star Power; fallback `-` funcionó. *(Nota ergonómica abajo.)* | `CONFIRMADO` |
| **1B `sp-only`** | `false` / `true` | `physical channels enabled (star_power=true, whammy=false)` | `L = 578` / `R = 0` | `l_active = 3` (`relative_deg=38.6° / 31.7°`, `output=32767`); `r_active = 0`; `rx_mod = 0` | Star Power por movimiento del Joy-Con izquierdo funcionó; Joy-Con derecho **no** activó Whammy. | `CONFIRMADO` |
| **1C `both-on` + desconexión/reconexión** | `true` / `true` | `physical channels enabled (star_power=true, whammy=true)` | `L = 870` / `R = 778` | `r_active = 38` (`output=3,415..30,056`), `l_active = 6` (`output=32767`), `rx_mod = 125`; `starts = 8 / stops = 5` (reconexiones R `11:35:11`/`11:35:14` y L `11:35:25`/`11:35:28` seguidas de eventos válidos `L 11:35:44` y `R 11:36:21`) | Ambos modos funcionaron simultáneamente sin activaciones cruzadas y se recuperaron correctamente tras desconectar y reconectar ambos Joy-Con. | `CONFIRMADO` |
| **1D `both-off` + fallbacks** | `false` / `false` | `physical motion disabled by independent channel flags (star_power=false, whammy=false)` | `L = 0` / `R = 0` | `starts = 0`, `r_active = 0`, `l_active = 0`, `rx_mod = 0`, `guitar_alt_events = 169`, `back_0x20 = 1` (`12:22:23.821`) | Ningún canal de movimiento se activó; controles convencionales y fallback `-` funcionaron conforme a lo esperado. | `CONFIRMADO` |

- **Hallazgo ergonómico físico (`CONFIRMADO`):** Con los Joy-Con desacoplados en agarre de guitarra, el usuario confirmó que el fallback de Whammy mediante stick derecho (`RX`) es físicamente impráctico de alcanzar durante una canción; el fallback de Star Power mediante botón `Minus (-)` (`0x0020`) sí es accesible y quedó verificado en hardware. El código del fallback `RX` permanece preservado para Pro Controller / handheld y no sufrió regresiones.

---

## 5. Motion Strumming (Evaluación Independiente)

- **Estado de la rama:** `feature/motion-strumming-research` (`b9e150c6013f065d1dc47f93f227b71c24d5d705`), NRO experimental aislado `gh3-p41-strum-proto.nro` (`65,738,806` B, SHA-256 `adba6bb28a3acceba6283e20c6a80bcee2b33868948019999b8dc750c7c7af01`), desactivado por defecto y **no integrado** en el candidato A+B.
- **Sesión física 2:** El usuario instruyó explícitamente omitir esta sesión (`"nos saltaremos esta prueba. continuemos"`).
- **Resultado (`PENDIENTE`):** Al no existir evidencia física humana de rasgueo ascendente/descendente, alternado, secuencias rápidas, falsos positivos ni gameplay en Expert, **no** se declara `MOTION STRUMMING PASS`.
- **Contención:** `Strumming Mode` permanece bloqueado en `Controller` en Settings Manager y Motion Strumming continúa fuera del candidato A+B.

---

## 6. Integración con Settings Manager (`gh3-ns-launcher`)

### Mapeo por huella SHA-256 (detección de capacidades)

| Build reconocido | SHA-256 (`gh3-nx.nro`) | `independentMotion` | `motionStrumming` | `crossLanguageSaves` | Comportamiento en UI |
| --- | --- | :---: | :---: | :---: | --- |
| `0.5.0-p42-candidate` | `dc79da7ac75c077b1660308942058119b90fc546ded86e10cd889f6832ac73fb` (`65,763,382` B) | `true` | `false` | `true` | Motion Whammy y Motion Star Power independientes; **Game Language editable** (`English`, `German`, `French`, `Spanish`, `Italian` -> `user_language = 1/3/4/5/6`); Strumming Mode bloqueado en `Controller`. |
| `0.5.0-69d4437` (estable) | `cdc70107d79b70643365ddf0d8527a2b7cbca4c5e99371ada88fcbad76d976d7` (`65,734,710` B) | `false` | `false` | `false` | Comportamiento acoplado legado (`input_guitar_motion_physical`); **Game Language solo lectura** (`English - Read-only (temporarily disabled)`); Strumming Mode bloqueado en `Controller`. |
| Cualquier otro build / no verificado | *(otro)* | `false` | `false` | `false` | Modo conservador seguro (solo lectura en idioma, acoplado en movimiento, Controller en rasgueo). |

### Verificación ejecutada
- **Pruebas unitarias y de UI host (ASan + UBSan):**
  - `ctest --test-dir build/p4host`: **`6/6 PASS`** (`0.65 s`), incluyendo `settings_manager` (bloqueo de `user_language` en builds legados con `UnsupportedFeature`, escritura transaccional de `user_language = 1/3/4/5/6` en `0.5.0-p42-candidate`, preservación de comentarios y parámetros ajenos, detección de modificación externa, backup SHA-256, rollback y recuperación).
  - `ctest --test-dir build/p4uihost`: **`7/7 PASS`** (`0.93 s`), incluyendo `render`.
- **Compilación determinista Switch NRO:** `build/p42switch/gh3-ns-launcher.nro == build/p42repeat/gh3-ns-launcher.nro` (`9,195,576` B, SHA-256 `2fcab457cb1f632ae5305fc31df4e7257d7dbc2bf748a5c8bae3e7da71a4076f`) — `CONFIRMADO`.
- **Evidencia visual:**
  - Selector editable para `0.5.0-p42-candidate`: `evidence/p42/settings-language-selector-preview.png` (`Motion Whammy: Enabled`, `Motion Star Power: Disabled`, `Strumming Mode: Controller (Joy-Con Motion not in 0.5.0)`, `Game Language: < Spanish >`).
  - Bloqueo en hardware real sobre la instalación estable `0.5.0-69d4437`: `evidence/p42/switch-launcher/screen-004.jpg`, `screen-005.jpg`, `screen-006.jpg` (al pulsar `A` en `Game Language` muestra `"Language editing disabled pending save compatibility fix."` sin modificar `gh3.toml`).

---

## 7. Validación de Rendimiento

### 7.1 Comparación equivalente Cold-Cache y Warm-Cache (`CONFIRMADO` paridad exacta)

Condiciones idénticas en Nintendo Switch OLED física: *Slow Ride* (Easy), `input_guitar_alt=true`, `input_guitar_motion_physical=true`, frecuencias stock (`--gh3_switch_gpu_boost=false --switch_gpu_mhz=0`), 720p portátil, ventana de 20 s en estado estable (`GH3SWAP1`) + sonda PCM UDP, cachés separados (`cache-base-1798304702` vs `cache-cand-1798304702`). Fuente: `gh3-ns-p42-candidate/out/p42-perf/perf-equiv-summary.json`.

| Corrida | Build | Estado caché | Cuadros frescos | FPS frescos | Frametime mean / p50 / p95 / p99 / max (ms) | Cuadros >50 ms | Paquetes PCM (inválidos) |
| --- | --- | --- | ---: | ---: | --- | ---: | ---: |
| `base-cold` | `0.5.0-69d4437` | 0 KiB (frío) | `478` | `23.890` | `41.859 / 33.336 / 33.554 / 66.719 / 2216.788` | `12` | `4,043 (0)` |
| `cand-cold` | `0.5.0-p42-candidate` | 0 KiB (frío) | `462` | `23.069` | `43.348 / 33.337 / 33.574 / 67.004 / 2216.817` | `16` | `3,769 (0)` |
| `base-warm` | `0.5.0-69d4437` | Caliente | **`595`** | **`29.724`** | **`33.642 / 33.335 / 33.490 / 33.572 / 183.442`** | `2` | `3,049 (0)` |
| `cand-warm` | `0.5.0-p42-candidate` | Caliente | **`595`** | **`29.724`** | **`33.642 / 33.332 / 33.502 / 33.651 / 183.566`** | `2` | `2,981 (0)` |

- **Resultado A/B equivalente:** Delta en caché caliente de **`0.000 FPS`** (`29.724` vs `29.724 FPS`, `595` vs `595` cuadros frescos, `33.642` vs `33.642 ms` de media), corrigiendo la limitación metodológica frío-vs-caliente de Phase 4.1.

### 7.2 Corridas completas a frecuencias stock y estado de `combined4` (`RESERVA JUSTIFICADA`)

Se ejecutó la batería `combined4` (`gh3-ns-p42-candidate/out/p42_combined4.py`) con exactamente las mismas banderas `perf-flags-noprof`, caché caliente `cache-d5lod`, perfil `user-clean`, 720p portátil y relojes stock verificados (`1020.0 / 460.8 / 1331.2 MHz`, `110` muestras de `rex_perfil.log`, `sys-clk` stock SHA-256 `5a1942cc...` intacto antes y después). Fuente: `gh3-ns-p42-candidate/out/p42-combined4/p42-fullsong-summary.json`.

| Corrida (`Hit Me With Your Best Shot`, Easy, `167.121 s`, `5,014` swaps) | Cuadros frescos | FPS frescos | `no_resolve` (`/1k`) | p50 / p95 / p99 / max (ms) | Worst 1 s | Gaps ≥ 100 ms | Peak SoC / Board | Underruns |
| --- | ---: | ---: | ---: | --- | ---: | ---: | --- | ---: |
| Referencia histórica `d65-combined4-bf-fix-r2` (`run1_hitme`) | `5,000` | `29.918` | `14 (2.79)` | `33.333 / 33.513 / 33.640 / 66.975` | `27` | `0` | `42.6 / 43.6 °C` | `0` |
| **Candidato A+B `p42-cand-combined4-r2`** | **`5,007`** | **`29.960`** | **`7 (1.40)`** | **`33.336 / 33.488 / 33.603 / 67.207`** | **`27`** | **`0`** | `41.8 / 42.8 °C` | `0` |
| **Candidato A+B `p42-cand-combined4-r3`** | **`4,996`** | **`29.895`** | **`18 (3.59)`** | **`33.333 / 33.499 / 33.644 / 67.069`** | **`27`** | **`0`** | `42.1 / 43.1 °C` | `0` |
| **Candidato A+B `p42-cand-combined4-r4`** | **`4,999`** | **`29.912`** | **`15 (2.99)`** | **`33.335 / 33.490 / 33.640 / 66.871`** | **`27`** | **`0`** | `42.3 / 42.7 °C` | `0` |
| **Agregado 3 canciones completas (`501.363 s`, `15,042` swaps)** | **`15,002`** | **`29.922`** *(mediana `29.912`)* | **`40 (2.66)`** | **`33.335 / 33.490 / 33.640 / 67.207`** | **`27`** | **`0`** | **`≤ 42.3 °C`** | **`0`** |

- **Reserva explícitamente justificada para el agregado desatendido de 4 canciones (`combined4`, `799.437 s`):**
  - En las 3 corridas completas de `run1_hitme` (`501.363 s`), el Candidato A+B alcanzó **`29.922 FPS` agregados (mediana `29.912 FPS`)**, `0` pausas ≥ 100 ms y `0` underruns de audio en dispositivo, en paridad con la mediana histórica de 3 corridas completas (`29.918 FPS` en `2026-12-20-stock-30fps-release.md`).
  - Sin embargo, la red Wi-Fi actual (`192.168.1.43`) presentó picos severos de latencia y pérdida de paquetes durante la ejecución desatendida (`p90 = 177.5 ms`, `p99 = 561.6 ms`, `máx = 852.8 ms` en `run2_slowride`, y `30,726–191,472` frames PCM UDP perdidos en red pese a `0` underruns en Switch — ~30× peor que el jitter de `p90 = 10.6 ms / p99 = 18.0 ms / máx = 28.0 ms` medido en `d65-combined4-bf-fix-r2`). Estos picos de red retrasaron los comandos remotos T16C fuera de la ventana de acierto de GH3 (`±100 ms`), causando `SONG FAILED` en `run2_slowride` (22–24 %) e impidiendo completar las 4 canciones seguidas de forma desatendida.
  - **Compromiso:** El agregado completo de 4 canciones `combined4` (`799.4 s`) **se mantiene como requisito obligatorio previo a publicación pública**, a ejecutarse en un enlace LAN/Wi-Fi estable (`p99 < 20 ms`), sin relajar el umbral histórico de `29.900 FPS`.

---

## 8. Auditoría de Integridad (78/78 Archivos Protegidos)

- **Herramienta:** `build/p4switch/inventory.nro` ejecutado en Nintendo Switch física (`192.168.1.43`) -> `evidence/p42/after.log`, comparado contra línea base `evidence/p4/after.log` mediante `tools/compare.py`.
- **Resultado (`evidence/p42/final-inventory.json`):**
  - Archivos antes: **`78`**
  - Archivos después: **`78`**
  - Cambios detectados (`changes`): **`[]`** (**0 modificaciones**, **0 faltantes**, **0 agregados**)
  - `sdmc:/switch/gh3-nx/gh3-nx.nro`: `cdc70107d79b70643365ddf0d8527a2b7cbca4c5e99371ada88fcbad76d976d7` (intacto)
  - `sdmc:/switch/gh3-nx/gh3.toml`: `9f0a10e6101b339eff32499c2eeb213b61dfdbe94da25999a4edf074eae422e8` (intacto)
  - `sdmc:/switch/gh3-nx/gh3/B13EBABEBABEBABE/415607F7/00000001/Progress/s000.d`: `03dac860d8fe02649f21cb8ec45757f11b0b88b3930a4ed55d95d858bc4fcdbb` (intacto)
  - `sdmc:/switch/gh3-nx/gh3/achievements/415607F7.toml`: `9c49390331508190e5f9beded9fa3108c35fa4e70809031180fdde947d0b9da7` (intacto)
  - `sdmc:/config/sys-clk/config.ini`: `5a1942cc16bb31f56dde4284d59552e9f59dee0b808740fe56e55cfc83bcbe29` (stock intacto)
- **Repositorios protegidos:** `gh3-ns-installer` sin cambios rastreados (`git diff` vacío); cero pushes, cero publicaciones, cero fusiones a `main`.

---

## 9. Matriz de Criterios de Aceptación (Sección 9)

| Criterio | Estado | Clasificación | Evidencia |
| --- | --- | --- | --- |
| `BUILD PASS` | **PASS** | `CONFIRMADO` | Candidato A+B `dc79da7a...` (`run1 == run2`) y Launcher `2fcab457...` (`p42switch == p42repeat`); `3/3` pytest + `6/6` `p4host` + `7/7` `p4uihost`. |
| `SAVE LANGUAGE COMPATIBILITY PASS` | **PASS** | `CONFIRMADO` | EN/DE/FR/ES/IT en Phase 4.1 + 7 escenarios adicionales en `p42-saves-audit.json`. |
| `LEGACY SAVE ACCESS PASS` | **PASS** | `CONFIRMADO` | `only-progress`, `only-progreso`, `only-de`, `only-fr`, `only-it` resueltos transparentemente sin duplicación. |
| `SAVE CONFLICT SAFETY PASS` | **PASS** | `CONFIRMADO` | `conflict-write` (`Progress/` + `Progreso/`): aviso explícito, sin aliasing, ES guarda solo en `Progreso/`, `Progress/` intacto byte a byte. |
| `INDEPENDENT CONFIGURATION PASS` | **PASS** | `CONFIRMADO` | 4 modos (`whammy-only`, `sp-only`, `both-on`, `both-off`) verificados en pruebas host y hardware físico. |
| `LEGACY CONFIGURATION PASS` | **PASS** | `CONFIRMADO` | `0.5.0-69d4437` mantiene modo acoplado e idioma solo lectura en Launcher (`screen-005`/`screen-006`) y pruebas host `settings_manager`. |
| `MOTION WHAMMY PHYSICAL PASS` | **PASS** | `CONFIRMADO` | Usuario validó `1A` (`R=1,872`, `r_active=922`, `rx_mod=3,689`, `L=0`) y `1C` con reconexión. |
| `MOTION STAR POWER PHYSICAL PASS` | **PASS** | `CONFIRMADO` | Usuario validó `1B` (`L=578`, `l_active=3`, `R=0`, `rx_mod=0`) y `1C` con reconexión. |
| `LANGUAGE SETTINGS PASS` | **PASS** | `CONFIRMADO` | Selector 5 idiomas habilitado solo para `dc79da7a...` (`settings-language-selector-preview.png`, CTest `settings_manager`); bloqueado en `cdc70107...` (`screen-006.jpg`). |
| `CAPABILITY DETECTION PASS` | **PASS** | `CONFIRMADO` | Detección determinista por SHA-256 en `src/install/manifest.hpp` + `src/settings/manager.cpp`. |
| `GAMEPLAY PASS` | **PASS** | `CONFIRMADO` | 4 sesiones físicas jugables con Joy-Con desacoplados + 3 canciones completas *Hit Me With Your Best Shot* aprobadas en Switch física (`12,502–15,243`). |
| `INTEGRITY PASS` | **PASS** | `CONFIRMADO` | `78/78` huellas SHA-256 idénticas (`changes: []`) + `sys-clk` stock intacto. |
| `PERF PASS` o reserva justificada | **RESERVA JUSTIFICADA** | `CONFIRMADO` (paridad) / `PENDIENTE` (`combined4` 4 canciones) | Paridad exacta warm-cache (`29.724` vs `29.724 FPS`) y `3/3` canciones completas a stock (`29.922 FPS`, `0` gaps ≥ 100 ms, `0` underruns); `combined4` 4 canciones diferido a enlace de red `<20 ms` p99 antes de publicación pública. |
| **Motion Strumming (independiente)** | **NO-GO / PENDIENTE** | `PENDIENTE` | Sesión física 2 omitida por instrucción del usuario; permanece aislado en `b9e150c6` y bloqueado en `Controller`. |

---

## 10. Veredictos Independientes

1. **Candidato A+B (`feature/p41-release-candidate`, `30fb6b21`, SHA-256 `dc79da7a...`):** **GO (CONDICIONAL A `combined4` ANTES DE PUBLICACIÓN PÚBLICA)** — Todas las pruebas funcionales de compatibilidad de saves (EN/DE/FR/ES/IT, contenedores legados, conflictos, instalación nueva) y controles físicos independientes de movimiento (Whammy, Star Power, simultáneo, reconexión y desactivado) pasaron en hardware real con `0.000 FPS` de regresión medida y build reproducible bit a bit. Queda listo para consolidación local cuando el usuario autorice, manteniendo `combined4` 4 canciones como compuerta previa a publicación pública.
2. **Motion Strumming (`feature/motion-strumming-research`, `b9e150c6`, SHA-256 `adba6bb2...`):** **NO-GO / PENDIENTE** — Sesión física 2 omitida por decisión del usuario; no cuenta con validación física y permanece estrictamente aislado, desactivado por defecto y bloqueado en `Controller`.
3. **Settings Manager (`gh3-ns-launcher`, `feature/settings-p42-candidate`, SHA-256 `2fcab457...`):** **GO** — Detección de capacidades por SHA-256 consolidada, selector de 5 idiomas habilitado exclusivamente para el Candidato A+B y bloqueado en modo solo lectura para `0.5.0-69d4437` y builds desconocidos, con `6/6` + `7/7` pruebas host (ASan/UBSan) y build Switch determinista.
4. **Rendimiento:** **CONDITIONAL GO (RESERVA EXPLÍCITA EN `combined4`)** — Paridad exacta confirmada en A/B equivalente (`29.724` vs `29.724 FPS` warm-cache) y en `3/3` canciones completas a frecuencias stock (`29.922 FPS` agregados, `p95=33.490 ms`, `p99=33.640 ms`, `0` gaps ≥ 100 ms, `0` underruns, `≤ 42.3 °C` SoC). La ejecución desatendida completa de 4 canciones `combined4` quedó limitada exclusivamente por jitter de red Wi-Fi (`561.6 ms` p99 / `852.8 ms` máx) y debe completarse en una red estable (`<20 ms` p99) antes de cualquier publicación pública.
5. **Autorización recomendada para Phase 5 (Custom Songs Manager):** **GO** — Settings Manager, Installation Manager, integridad `78/78` y la detección por capacidades están estables y verificados; el proyecto está en condiciones de iniciar Phase 5 una vez recibida la autorización expresa del usuario.

---

*Detenido al cierre de Phase 4.2 en espera de autorización expresa.*
