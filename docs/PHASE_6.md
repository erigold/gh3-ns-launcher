# GH3-NS Launcher — Phase 6: Update Manager

**Fecha:** 2026-12-26  
**Estado:** Completado — detenido en espera de autorización expresa antes de Phase 7 o cualquier fusión/publicación.  
**Política de evidencia:** Cada hallazgo se clasifica como `CONFIRMADO`, `HIPÓTESIS`, `DESCARTADO` o `PENDIENTE`. Ningún binario fue publicado ni se realizó `push` a remotos.

---

## 1. Consolidación de Phase 5 y Estado de Ramas

| Repositorio | Estado de consolidación | Rama activa / Commit | Observaciones |
| --- | --- | --- | --- |
| `gh3-ns-launcher` | `CONFIRMADO` — `main` consolidado mediante `--ff-only` al commit aprobado de Phase 5 (`d42e5f28721219d9cce6c2c6543c972942f8e191`); rama `feature/update-manager` creada desde `main`. | `feature/update-manager` *(commit local de cierre de Phase 6)* | Sin divergencias; preserva Phase 1–5 intactos. |
| `gh3-ns` (Candidato A+B) | `CONFIRMADO` (preservado) / `PENDIENTE` (consolidación separada del worktree raíz sucio) | `feature/p41-release-candidate` (`30fb6b21f8616deb915cf423dd9017845bb0b417`) | No se tocaron ni descartaron los cambios locales preexistentes del worktree principal `gh3-ns`. Motion Strumming (`b9e150c6`) permanece excluido. |
| `gh3-ns-installer` | Intacto (`git diff` vacío) | `main` (`8fa5e33389e675742ce25defc16229cf28c23b6a`) | Sin modificaciones. |

### Artefactos NRO Reproducibles (Phase 6)

| Artefacto | Versión (`VER`) | Tamaño (bytes) | SHA-256 completo | Verificación |
| --- | --- | ---: | --- | --- |
| `build/p6switch/gh3-ns-launcher.nro` *(producción)* | `0.4.0` | `9,764,920` | `d32cdeca927b0842f3f7da206944a6a02f26832a327aaa2e8195a790c73dcf3e` | `CONFIRMADO` (`p6switch == p6repeat` bit a bit; `tools/check.py` PASS; `-Wall -Wextra -Werror -fno-exceptions -fno-rtti`) |
| `build/p6v050/gh3-ns-launcher.nro` *(objetivo controlado de prueba)* | `0.5.0` | `9,769,016` | `816c6373cee180a51a4c4fe9dd8440878c6f2a732397baf8123815624fc91d9e` | `CONFIRMADO` (`tools/check.py` PASS; NACP `GH3-NS Launcher` / `0.5.0`) |

---

## 2. Phase 6.1 — Investigación Técnica y Distribución Autorizada de GH3

### 2.1 Auditoría de `public_binaries_authorized: false` (`CONFIRMADO`)

Se revisaron `gh3-ns-installer/release/manifest.json`, `gh3-ns-installer/docs/RELEASES.md` y `gh3-ns-installer/lib/release.js`:

- `distribution.public_binaries_authorized` es explícitamente **`false`** (`schema: 1`, `manifest_version: "2026.12.21.2"`).
- **Causa legal/técnica:** `gh3-nx.nro` incorpora código guest recompilado estáticamente (ReXGlue) derivado del `default.xex` de Guitar Hero III del usuario; por ello, el NRO completo **no puede distribuirse públicamente** y el sitio estático de GitHub Pages (`https://erigold.github.io/gh3-ns-installer/`) excluye `release/builds/*.nro` (devuelve HTTP 404).
- **Artefactos legalmente publicables y descargables por HTTPS:**
  - `https://erigold.github.io/gh3-ns-installer/release/manifest.json` (solo metadatos, versiones, tamaños, SHA-256 y revisiones compatibles — verificado en vivo desde Switch OLED: HTTP 200, `7,675` B).
  - `gh3-ns-launcher.nro` (100 % código homebrew propio + SDL2 + libcurl/libnx + zlib, cero código propietario del juego).

### 2.2 Evaluación de Alternativas para Actualizar GH3-NS

| Alternativa | Viabilidad | Complejidad / Riesgo | Veredicto |
| --- | --- | --- | --- |
| 1. Descarga directa de `gh3-nx.nro` | **Bloqueada** (`public_binaries_authorized: false`; sin URL pública autorizada) | No permitida legalmente | `DESCARTADO` / `BLOCKED` |
| 2. Parche binario / re-enlazado local en Switch | No autorizada; exigiría toolchain/parches diferenciales y validación de origen | Alta complejidad fuera de alcance (Sección 3) | `DESCARTADO` (sin autorización) |
| 3. Consulta HTTPS del manifiesto + notificación clara y referencia al instalador oficial (`https://erigold.github.io/gh3-ns-installer/`) | **100 % viable y legalmente segura** | Mínima complejidad; reutiliza `manifest.json` y `install::Manager` | **`CONFIRMADO` (seleccionada)** |

### 2.3 Capacidades HTTPS/TLS en Switch y Experimento Mínimo de Autoactualización con 2 NRO (`CONFIRMADO`)

- **Biblioteca HTTPS:** `build/deps/opt/devkitpro/portlibs/switch/lib/libcurl.a` (`libcurl 7.69.1`) ya está presente en el entorno y compilada sobre el backend nativo `Curl_ssl_libnx` (servicio `ssl` de Horizon OS + almacén de CA integrado del sistema + soporte `CURLOPT_CAINFO`). No se añadieron dependencias nuevas ni se implementó TLS manual.
- **Experimento previo de 2 NRO en Switch física (`evidence/p6/p61_exp/p61-exp-summary.json`, aislado en `/switch/p6-exp/`):**
  1. `PUBLIC_HTTPS_RC=0`, `HTTP 200`, `7,675 B`, `PUBLIC_HTTPS_HAS_FLAG=1`: `v1.nro` consultó `https://erigold.github.io/gh3-ns-installer/release/manifest.json` validando el certificado con las CA integradas de Horizon OS.
  2. `UNTRUSTED_LOCAL_RC=60` (`CURLE_PEER_FAILED_VERIFICATION`): un servidor HTTPS local sin CA confiable fue rechazado estrictamente.
  3. `LOCAL_CA_RC=0`, `HTTP 200`, `151,552 B`, `LOCAL_CA_FSYNC=0`: descarga streaming a disco con `CURLOPT_CAINFO` + `fsync()`.
  4. `BACKUP_COPY_OK=1`, `SELF_UNLINK_RC=0`, `SELF_RENAME_RC=0`, `NEXTLOAD_RC=0`: `v1.nro` sustituyó **su propio archivo** (`app.nro -> app.nro.bak`, `app.nro.new -> app.nro`) mientras estaba en ejecución y reinició directamente en `v2.nro` mediante `envSetNextLoad()`.
  5. `v2_booted.txt`: `VERSION=2.0.0`, `ARGV0=sdmc:/switch/p6-exp/app.nro`, `LAST_LOAD_RESULT=0x00000000`, `app_nro_matches_v2: true`, `bak_nro_matches_v1: true`.
- **Conclusión (`CONFIRMADO`):** **No se requiere un tercer NRO updater dedicado**; el propio launcher puede descargarse, verificarse, respaldarse, sustituirse y reiniciarse de forma segura mediante `NextLoad`.

---

## 3. Arquitectura Implementada (`src/update/`)

1. **[`src/update/version.hpp`](../src/update/version.hpp):** Versión compilada (`GH3_LAUNCHER_VERSION`, por defecto `0.4.0`), comparador SemVer estricto (impide downgrade automático) y validador `isSafeHttpsUrl()` (`https://` obligatorio).
2. **[`src/update/json_min.hpp`](../src/update/json_min.hpp):** Parser JSON mínimo sin dependencias externas (`-fno-exceptions -fno-rtti`, profundidad máxima 16, límite 256 KiB).
3. **[`src/update/http_client.hpp`](../src/update/http_client.hpp) / [`src/update/http_client.cpp`](../src/update/http_client.cpp):** Cliente `CurlHttpClient` estrictamente HTTPS (`CURLPROTO_HTTPS`, redirecciones solo HTTPS, `CURLOPT_SSL_VERIFYPEER=1`, `CURLOPT_SSL_VERIFYHOST=2` permanentes sin opción para desactivarlos). Descarga incremental directa a disco + `install::Sha256` en streaming + `fsync()` + cancelación inmediata en `CURLOPT_XFERINFOFUNCTION` y `CURLOPT_WRITEFUNCTION`. En Switch administra `socketInitializeDefault()` / `curl_global_init()` / `curl_global_cleanup()` / `socketExit()` por alcance.
4. **[`src/update/manager.hpp`](../src/update/manager.hpp) / [`src/update/manager.cpp`](../src/update/manager.cpp):**
   - **Manifiestos:** Reutiliza `gh3-ns-installer/release/manifest.json` (`schema: 1`) para GH3-NS e introduce un manifiesto mínimo `schema: 1` para el launcher (`product`, `version`, `url`, `size`, `sha256`, `notes`, opcionales `min_launcher_version` / `min_hos_version`).
   - **Estados diferenciados:** `UpToDate`, `UpdateAvailable`, `UnknownInstalledVersion`, `UnableToCheck`, `UpdateUnavailable`, `IncompatibleUpdate`. Un error de red/DNS/TLS/HTTP/JSON siempre devuelve `UnableToCheck`, nunca `UpToDate`.
   - **Protocolo de autoactualización segura:**
     1. Comprobación de espacio libre (`>= size * 2 + 4 MiB`).
     2. Descarga streaming a `.gh3ns-launcher-update.nro.tmp` (nunca en RAM completa) y limpieza inmediata ante error o cancelación.
     3. Validación estricta antes de tocar el ejecutable actual: tamaño exacto, SHA-256 doble (streaming + relectura en disco), estructura `NRO0` + `ASET` + `NACP` mediante `install::Manager::validateNroHeader`, identidad de producto (`GH3-NS Launcher`) y coincidencia de versión NACP.
     4. Respaldo verificado del binario actual en `<self>.nro.bak` + `<self>.nro.bak.sha256` (`copy + fsync + SHA-256 == original`), sin eliminar un respaldo válido previo hasta verificar el nuevo.
     5. Sustitución en FAT32/exFAT (`unlink(self)` + `rename(tmp, self)`) seguida de verificación SHA-256 en disco; ante cualquier fallo de sustitución o verificación posterior, rollback automático inmediato desde `.nro.bak`.
     6. **Vía mínima de recuperación independiente del nuevo ejecutable:** `<self>.nro.bak` + `.nro.bak.sha256` se preservan junto al NRO; si el nuevo binario no arranca, `hbmenu` vuelve al menú sin bloquear la consola y renombrar `.nro.bak` restaura la versión anterior. Además, `recoverIfNeeded()` limpia `.tmp` huérfanos y restaura automáticamente un ejecutable dañado desde `.nro.bak` verificado.
5. **[`src/update/worker.hpp`](../src/update/worker.hpp):** Hilo de trabajo asíncrono para `Check for Updates` y `Download & Install`, manteniendo la interfaz SDL2 a **60 FPS** durante red, TLS, hashing y escritura.
6. **UI `Updates` (`nav.selected == 4`):** Paneles independientes para **GH3-NS** (sin botón de descarga cuando está bloqueado, con URL oficial del instalador) y **GH3-NS Launcher** (versión instalada/disponible, estado, notas, barra de progreso y botones `Check for Updates` / `Cancel`, `Download & Install` / `Restart Launcher`, `Back`).

---

## 4. Validación en Host (ASan + UBSan)

- `ctest --test-dir build/p6host`: **`8/8 PASS`** (`0.97 s`), incluyendo `update_manager` (`tests/update.cpp`) y `navigation` (`tests/navigation.cpp`).
- `ctest --test-dir build/p6uihost`: **`9/9 PASS`** (`2.43 s`), incluyendo renderizado SDL2 de las 3 nuevas pantallas (`evidence/p6/previews/25_updates_available.png`, `26_updates_downloading.png`, `27_updates_restart.png`).
- **Cobertura funcional y negativa verificada (`CONFIRMADO`):** versión actualizada, actualización disponible, prevención de downgrade, versión desconocida, manifiesto inválido, error DNS, error TLS, timeout, rechazo de URL `http://`/`file://`, descarga interrumpida, tamaño incorrecto, SHA-256 incorrecto, NRO corrupto, NRO de producto distinto (`GH3-NX`), versión NACP incompatible, `min_launcher_version` / `min_hos_version` incompatibles, espacio insuficiente, cancelación durante descarga, fallo de `rename` con rollback exacto, fallo de verificación post-instalación con rollback exacto, recuperación `recoverIfNeeded()` ante ejecutable dañado y preservación byte a byte de archivos no relacionados.

---

## 5. Validación en Nintendo Switch Física (Ciclo de 15 Pasos + Pruebas Negativas)

Ejecutada sobre Nintendo Switch OLED (`192.168.1.43`, 720p portátil, frecuencias stock `1020.0 / 460.8 / 1331.2 MHz`), aislada en `/switch/p6-iso/` y `/switch/p5-iso/` (Candidato A+B `30fb6b21` + 7 canciones de prueba). Evidencia completa en `evidence/p6/p65_e2e/p65-e2e-summary.json` y `p65-followup-summary.json`.

### Pruebas Negativas en Hardware Real (`CONFIRMADO`)

| Prueba negativa en Switch | Comportamiento observado | Evidencia | Resultado |
| --- | --- | --- | --- |
| **Error TLS + Manifiesto público GH3 en vivo** | Sin `--ca-cert`, servidor local rechazado (`Unable to check` / `TLS certificate validation failed`); simultáneamente, `https://erigold.github.io/gh3-ns-installer/release/manifest.json` resolvió `0.5.0-69d4437` vía CA nativas de Horizon OS | `p65-fu1-tls-reject-and-public-gh3.jpg` | `CONFIRMADO` |
| **Descarga HTTPS interrumpida al 35 %** | Servidor cortó el flujo al 35 % -> `Network transfer error`, temporal eliminado, `launcher.nro` `0.4.0` intacto | `p65-fu2-interrupted-download.jpg` | `CONFIRMADO` |
| **SHA-256 incorrecto (`0000...`)** | Tras descargar `9.77 MiB`, rechazó el artefacto (`SHA-256 verification failed`), limpió temporal y conservó `0.4.0` | `p65-neg3-bad-sha256.jpg` | `CONFIRMADO` |
| **Recuperación ante ejecutable dañado** | `rec_test.nro` sobrescrito con `CORRUPT_NRO_DATA` + `.nro.bak` válido -> `recoverIfNeeded()` restauró `0.4.0` exacto (`d32cdeca...`) en SD real | `p65-e2e-summary.json` (`neg_recovery_pass: true`) | `CONFIRMADO` |

### Ciclo Completo de 15 Pasos en Switch Física (`CONFIRMADO`)

| Pasos | Operación ejecutada en hardware real | Evidencia / Captura | Resultado |
| --- | --- | --- | --- |
| 1–2 | Arranque de `0.4.0` (`d32cdeca...`) -> `Updates` -> `Check for Updates` -> detectó `0.5.0` disponible + GH3 `0.5.0-69d4437` (`Auto-update blocked. Use official installer: https://erigold.github.io/gh3-ns-installer/`) | `p65-01-v040-main-menu.jpg`, `p65-02-updates-idle.jpg`, `p65-03-updates-available-050.jpg` | `CONFIRMADO` |
| 3–5 | `Download & Install` sobre HTTPS TLS verificado (`9,769,016` B) -> progreso en vivo -> verificación SHA-256 + NRO + NACP -> respaldo `.nro.bak` -> sustitución y verificación final -> botón `Restart Launcher` | `p65-04-updates-downloading.jpg`, `p65-05-updates-restart-ready.jpg` | `CONFIRMADO` |
| 6–8 | `Restart Launcher` (`NextLoad`) -> arrancó **`VERSION 0.5.0`** -> `Check for Updates` confirmó **`Up to date`**; verificación FTP en SD confirmó `launcher.nro == 816c6373...` (`0.5.0`), `launcher.nro.bak == d32cdeca...` (`0.4.0`) y `sd_temp_cleaned: true` | `p65-06-v050-booted-main.jpg`, `p65-07-v050-updates-uptodate.jpg`, `p65-e2e-summary.json` | `CONFIRMADO` |
| 9–12 | Regresión completa desde **`0.5.0`**: `Installation Status`, `Settings`, `Custom Songs` (`7 packages`), transferencia inalámbrica en vivo de `Synthetic Riff` (`HTTP 200`, `1,167.5 ms`) y borrado limpio | `p65-08-v050-install-status.jpg`, `p65-09-v050-settings.jpg`, `p65-10-v050-custom-songs.jpg`, `p65-11-v050-transfer-server.jpg`, `p65-12-v050-diagnostics.jpg` | `CONFIRMADO` |
| 13–15 | `Launch Game` vía `NextLoad` desde `0.5.0` -> arranque de GH3 Candidato A+B -> `Quickplay` -> `Downloads` (`American Idiot`, `Giving In To The Love`, `La Cancion De Gary`, `Rosa Pastel`... intactas) -> limpieza total de `/switch/p6-iso/` | `p65-13-gh3-main-menu.jpg`, `p65-14-gh3-downloads.jpg` | `CONFIRMADO` |

---

## 6. Métricas de Rendimiento y Recursos (Switch OLED, Stock `1020.0 / 460.8 / 1331.2 MHz`, 720p)

Fuente: capturas reales de Diagnostics en Switch durante descarga e instalación completa (`evidence/p6/p65_e2e/p65-fu3-install-diagnostics.jpg`, `p65-diag-during-download.jpg` y `p65-12-v050-diagnostics.jpg`).

| Métrica | Valor medido | Referencia / Observación |
| --- | ---: | --- |
| **FPS promedio de interfaz (sesión con descarga e instalación)** | **`60.032 FPS`** (`1,863` frames) | `mean = 16.658 ms`, `p95 = 16.758 ms`, `p99 = 16.820 ms`. |
| **FPS durante descarga HTTPS + verificación + instalación activa** | **`59.999 FPS`** | **`p95 = 16.748 ms`**, **`p99 = 16.843 ms`** — cero bloqueo del hilo de renderizado. |
| **Tiempo de consulta de versiones (`Check for Updates`)** | `2,787 ms` | Incluye SHA-256 del NRO de GH3 (`65.7 MB`) + 2 consultas HTTPS TLS. |
| **Tiempo y velocidad de descarga HTTPS (`9,769,016` B = `9.32 MiB`)** | `5,618 ms` (**`1.66 MiB/s`**) | Streaming directo a SD con SHA-256 incremental (`10,967 ms` / `0.85 MiB/s` en corrida anterior con capturas concurrentes). |
| **Tiempo de verificación + respaldo `.bak` + instalación + post-verificación** | `3,993 ms` | Incluye `fsync()`, validación NRO/NACP, copia verificada de `9.31 MiB` y doble SHA-256 en SD. |
| **Inicio del launcher (SDL init / texturas / listo)** | `103.5 / 166.6 / 739.6 ms` | Consistente con Phases 3–5 (`~0.73 s`). |
| **Memoria (heap asignado / proceso)** | `125.55 MiB / 3281.11 MiB` | Sin fugas; descarga completamente en streaming. |
| **CPU hilo principal en reposo / latencia de navegación** | `2.78 %` / `16.662 ms` | 1 frame a 60 Hz; relojes stock `1020.0 / 460.8 / 1331.2 MHz`. |
| **Liberación de recursos SDL y red antes de `NextLoad` / salida** | `SDL resources released: Yes` | `socketExit()` + `curl_global_cleanup()` por alcance (`RESOURCE CLEANUP PASS`). |

---

## 7. Auditoría de Integridad (78/78 Archivos Protegidos)

- **Herramienta:** `build/p4switch/inventory.nro` ejecutado en Switch física tras concluir todas las pruebas de Phase 6 -> `evidence/p6/after.log`, comparado contra `evidence/p5/after.log` mediante `tools/compare.py`.
- **Resultado (`evidence/p6/final-inventory.json`):**
  - Archivos antes: **`78`**
  - Archivos después: **`78`**
  - Cambios (`changes`): **`[]`** (**0 archivos alterados, 0 eliminados, 0 agregados**)
  - `sdmc:/switch/gh3-nx/` completo y `sdmc:/config/sys-clk/config.ini` permanecen **100 % idénticos byte a byte**.

---

## 8. Matriz de Criterios de Aceptación (Sección 11)

| Criterio | Estado | Clasificación | Evidencia |
| --- | --- | --- | --- |
| `BUILD PASS` | **PASS** | `CONFIRMADO` | NRO reproducible `d32cdeca...` (`p6switch == p6repeat`), `-Wall -Wextra -Werror`. |
| `HOST TEST PASS` | **PASS** | `CONFIRMADO` | `8/8` `p6host` + `9/9` `p6uihost` bajo ASan + UBSan. |
| `HARDWARE PASS` | **PASS** | `CONFIRMADO` | Ciclo de 15 pasos + 4 pruebas negativas ejecutadas en Switch OLED física. |
| `VERSION DETECTION PASS` | **PASS** | `CONFIRMADO` | SemVer launcher (`0.4.0` / `0.5.0`) + SHA-256 GH3 (`0.5.0-69d4437`), rechazo de downgrade y desconocidas. |
| `UPDATE CHECK PASS` | **PASS** | `CONFIRMADO` | Manifiesto público vivo (`erigold.github.io`) + manifiesto launcher; errores mapeados a `UnableToCheck`. |
| `HTTPS VALIDATION PASS` | **PASS** | `CONFIRMADO` | `Curl_ssl_libnx` con CA de Horizon OS (`200 OK` público), rechazo TLS estricto sin CA (`CURLE_PEER_FAILED_VERIFICATION`), rechazo de `http://`. |
| `DOWNLOAD PASS` | **PASS** | `CONFIRMADO` | Streaming incremental de `9.32 MiB` a disco (`1.66 MiB/s`) con progreso y cancelación. |
| `ARTIFACT INTEGRITY PASS` | **PASS** | `CONFIRMADO` | Tamaño exacto, doble SHA-256, `NRO0`/`ASET`/`NACP`, identidad `GH3-NS Launcher` + versión NACP; SHA-256 corrupto rechazado en Switch y host. |
| `LAUNCHER SELF-UPDATE PASS` | **PASS** | `CONFIRMADO` | `0.4.0 -> 0.5.0` instalado en sitio con `.nro.bak` verificado (`d32cdeca...`) y `.nro` nuevo (`816c6373...`). |
| `RESTART PASS` | **PASS** | `CONFIRMADO` | `Restart Launcher` vía `NextLoad` arrancó `VERSION 0.5.0` en vivo (`p65-06-v050-booted-main.jpg`). |
| `FAILURE RECOVERY PASS` | **PASS** | `CONFIRMADO` | Rollback en fallo de `rename`/hash en host + recuperación real de `rec_test.nro` dañado en Switch desde `.nro.bak`. |
| `UI RESPONSIVENESS PASS` | **PASS** | `CONFIRMADO` | `59.999 FPS` (`p95 = 16.748 ms`, `p99 = 16.843 ms`) durante descarga e instalación activas. |
| `RESOURCE CLEANUP PASS` | **PASS** | `CONFIRMADO` | `SDL resources released: Yes`, cierre de worker/curl/socket antes de `NextLoad`. |
| `REGRESSION PASS` | **PASS** | `CONFIRMADO` | Desde `0.5.0`: Installation Status, Settings, Custom Songs, Wireless Transfer (`HTTP 200`), Delete y GH3 Quickplay/Downloads. |
| `INTEGRITY PASS` | **PASS** | `CONFIRMADO` | `78/78` archivos protegidos intactos (`changes: []`). |
| `GH3 UPDATE PASS` | **BLOCKED** | `PENDIENTE` / `BLOCKED` | `public_binaries_authorized: false` impide distribuir públicamente `gh3-nx.nro`; el launcher consulta versiones en vivo e instruye al usuario a usar `https://erigold.github.io/gh3-ns-installer/`. |

---

## 9. Registro de Riesgos y Decisiones Pendientes

1. **`[BLOCKED / DECISIÓN REQUERIDA]` Actualización automática de GH3-NS:** Permanece bloqueada porque `gh3-nx.nro` contiene código guest recompilado (`public_binaries_authorized: false`). Para habilitar actualización directa en el futuro se requeriría decidir y autorizar expresamente un modelo compatible con las restricciones legales (p. ej., continuar con el instalador web oficial como flujo canónico o autorizar un diseño separado en una fase dedicada).
2. **`[PENDIENTE]` Publicación de `launcher-manifest.json` en origen público:** El endpoint predeterminado (`https://erigold.github.io/gh3-ns-installer/release/launcher-manifest.json`) todavía no está publicado porque no se han autorizado publicaciones públicas en esta fase; al publicar `gh3-ns-launcher`, bastará desplegar ese JSON mínimo de esquema 1 junto al NRO firmado por SHA-256.
3. **`[PENDIENTE]` Consolidación del worktree raíz `gh3-ns` y compuerta `combined4`:** La fusión del Candidato A+B (`30fb6b21`) sobre el worktree raíz de `gh3-ns` y la batería `combined4` completa siguen siendo obligatorias antes de cualquier publicación pública.
4. **`[PENDIENTE]` Motion Strumming (`b9e150c6`):** Permanece diferido en su rama experimental, fuera del launcher y del Candidato A+B.

---

## 10. Veredicto para Phase 7

**Veredicto: `CONDITIONAL GO`**

Todos los criterios del launcher (**15/15 PASS**, incluida autoactualización HTTPS real `0.4.0 -> 0.5.0` con reinicio vía `NextLoad`, verificación estricta TLS/SHA-256/NRO/NACP, recuperación verificada, regresión completa e integridad `78/78`) han sido confirmados en host y Nintendo Switch física. Conforme a la Sección 11, el veredicto es **`CONDITIONAL GO`** debido a que la actualización automática de **GH3-NS** permanece **`BLOCKED`** por `public_binaries_authorized: false` (requiriendo decisión expresa sobre mantener el flujo de consulta + instalador web oficial o aprobar un mecanismo distinto), además de mantener `combined4` como compuerta previa a publicación pública.

Se detiene la ejecución a la espera de autorización expresa para consolidar Phase 6 o iniciar Phase 7.
