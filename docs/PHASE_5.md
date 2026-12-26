# GH3-NS Launcher — Phase 5: Custom Songs Manager & Wireless Transfer

**Fecha:** 2026-12-26  
**Estado:** Completado — detenido en espera de autorización expresa antes de Phase 6 o fusiones a `main`.  
**Política de evidencia:** Cada hallazgo se clasifica como `CONFIRMADO`, `HIPÓTESIS`, `DESCARTADO` o `PENDIENTE`. Ningún cambio fue publicado en remotos ni se inició Phase 6.

---

## 1. Consolidación de Phase 4.2 y Estado de Ramas

| Repositorio | Estado de consolidación | Rama activa / Commit | Observaciones |
| --- | --- | --- | --- |
| `gh3-ns-launcher` | `CONFIRMADO` — `main` consolidado mediante `--ff-only` (`b4f9a92..516dfc17ecec22cc429c3ad8f546728f4f4386e0`), rama `feature/custom-songs-manager` creada desde `main`. | `feature/custom-songs-manager` *(commit local de cierre de Phase 5)* | Sin divergencias; preserva Phase 1–4.2 intactos. |
| `gh3-ns` (Candidato A+B) | `CONFIRMADO` (rama limpia) / `PENDIENTE` (fast-forward sobre root `main`) | `feature/p41-release-candidate` (`30fb6b21f8616deb915cf423dd9017845bb0b417`) | El worktree raíz `gh3-ns` (`b0b06a6`, 50 commits detrás de `origin/main`) contiene archivos modificados/sin rastrear preexistentes de diciembre (`AGENTS.md`, `src/gh3_app.h`, etc.). Conforme a la Sección 1, **se detuvo la consolidación sobre ese worktree sucio** para no sobrescribir ni perder cambios locales, manteniendo limpio el Candidato A+B en `gh3-ns-p42-candidate` (`30fb6b21`). Motion Strumming (`b9e150c6`) permanece excluido. |
| `gh3-ns-installer` | Intacto (`git diff` vacío) | `main` (`8fa5e33389e675742ce25defc16229cf28c23b6a`) | Sin modificaciones. |

### Artefacto NRO Reproducible (Phase 5)

| Artefacto | Tamaño (bytes) | SHA-256 completo | Verificación |
| --- | ---: | --- | --- |
| `build/p5switch/gh3-ns-launcher.nro` | `9,314,360` | `3fadf8b9b4756703cb86db74a69cd15c76d9b7da724d70d607b70499698e5e88` | `CONFIRMADO` (`build/p5switch == build/p5repeat` bit a bit; `tools/check.py` PASS; `-Wall -Wextra -Werror -fno-exceptions -fno-rtti`) |

---

## 2. Arquitectura Seleccionada (Principio de Mínima Complejidad)

Se diseñó el módulo independiente `src/songs/` reutilizando exclusivamente infraestructura ya presente (`zlib` ya enlazado en host y Switch, sockets POSIX de `libnx`, `install/paths.hpp` e `install/filesystem.hpp`), sin agregar dependencias externas, sin bases de datos paralelas y sin modificar GH3-NS:

1. **[`src/songs/pak_metadata.hpp`](../src/songs/pak_metadata.hpp) (Phase 5.1):** Lector binario solo lectura con validación estricta de límites para contenedores Neversoft PAK + sección big-endian QB `download_songlist_props`. Extrae `title`, `artist`, `year`, `name` (`songId`) y `checksum` directamente de `dl<digits>_text.pak.xen` (~8 KiB por canción), usando `Unknown Title` / `Unknown Artist` si algún campo falta.
2. **[`src/songs/zip_extract.hpp`](../src/songs/zip_extract.hpp) (Phase 5.3):** Lector ZIP endurecido sobre `zlib` (`STORED=0` y `DEFLATED=8`), compatible directamente con el formato `.zip` producido por el Web Converter oficial (`<dlc_id>/<archivos>.xen`) y con ZIP planos. Rechaza rutas absolutas, traversal (`..`, `\`, `:`), symlinks POSIX, archivos cifrados, >64 entradas, >128 MiB comprimidos o >192 MiB descomprimidos, y valida CRC-32 por entrada en streaming de 32 KiB.
3. **[`src/songs/manager.hpp`](../src/songs/manager.hpp) / [`src/songs/manager.cpp`](../src/songs/manager.cpp) (Phase 5.1–5.3):**
   - Ruta autorizada verificada contra código e instalaciones: `<user_data_root>/0000000000000000/415607F7/00000002/`.
   - **Enumeración (`listSongs`):** refleja directamente los paquetes instalados; ignora `_gh3ns_catalog_cache`, entradas ocultas y symlinks; ordena alfabéticamente por título.
   - **Eliminación directa (`deleteSong`):** valida pertenencia estricta a `00000002/`, rechaza `_gh3ns_catalog_cache`, traversal y subdirectorios anidados inesperados, elimina exclusivamente los archivos del paquete y su carpeta, detecta eliminaciones parciales (`PartialDelete`), y deja que `SyncCatalog` de GH3 actualice el catálogo al arrancar.
   - **Instalación validada (`validateAndInstallZip`):** recibe y extrae fuera del escaneo de GH3 (`<user_data_root>/.gh3ns_transfer_tmp/`), valida espacio libre, archivos obligatorios (`dl<N>.pak.xen`, `dl<N>_text.pak.xen`, `*_song.pak.xen`, `*.fsb.xen`, `*.dat.xen`), encabezados PAK/QB, duplicados de carpeta/`songId`/`checksum`/`dl<N>` sin sobrescribir, e instala por `rename` atómico en `00000002/<dir>`.
4. **[`src/songs/transfer_server.hpp`](../src/songs/transfer_server.hpp) / [`src/songs/transfer_server.cpp`](../src/songs/transfer_server.cpp) (Phase 5.3):** Servidor HTTP local mínimo en hilo dedicado (`select()` 100 ms), apagado por defecto, activado solo dentro de `Transfer Songs` y detenido al salir, abrir Diagnostics, salir del launcher o lanzar GH3 por `NextLoad`. En Switch usa `socketInitializeDefault()` + `nifmGetCurrentIpAddress()` con limpieza completa (`socketExit()`). Expone únicamente `GET /` (página HTML/JS embebida de ~3 KiB sin dependencias externas) y `POST /upload` con cabecera obligatoria `X-Session-Code` (código numérico temporal de 6 dígitos), cuerpo ZIP crudo (`xhr.send(file)` con progreso real) y limpieza inmediata ante desconexiones o errores.

---

## 3. Experimento Mínimo de Eliminación y `SyncCatalog` (Phase 5.2)

Ejecutado previamente a la integración de UI sobre instalación aislada `/switch/p5-iso/` con Candidato A+B (`dc79da7a...`) y copia exacta de las 7 canciones personalizadas + `Progress/s000.d` (`03dac860...`) y `toc.dat` (`31729960...`). Fuente: `evidence/p5/p52_exp/p52-audit.json`.

| Paso | Acción en `/switch/p5-iso/` | Traza `SyncCatalog` en GH3-NS | `.manifest_sig` SHA-256 | `Progress/s000.d` + `toc.dat` | Resultado |
| --- | --- | --- | --- | --- | --- |
| **Boot 1 (base)** | 7 paquetes instalados | `custom_songs: 7 DLC package(s), 7 merged song(s) (rebuilt=true, removed=false)` | `fced3544fc41de26...` | `03dac860...` / `31729960...` | `CONFIRMADO` |
| **Boot 2 (eliminación)** | Borrado exclusivo de `custom_test_01/` (sin tocar `_gh3ns_catalog_cache`) | `custom_songs: 6 DLC package(s), 6 merged song(s) (rebuilt=true, removed=false)` | `a820487839901d4f...` | `03dac860...` / `31729960...` *(intactos)* | `CONFIRMADO` |
| **Boot 3 (reincorporación)** | Re-copia exacta de los 9 archivos de `custom_test_01/` | `custom_songs: 7 DLC package(s), 7 merged song(s) (rebuilt=true, removed=false)` | `c0ee5d0f2ce41bf3...` | `03dac860...` / `31729960...` *(intactos)* | `CONFIRMADO` |

- **Conclusión (`CONFIRMADO`):** `SyncCatalog` actualiza automáticamente `_gh3ns_catalog_cache` al eliminar y reincorporar paquetes sin edición manual ni cambios en GH3-NS.

---

## 4. Validación Automatizada en Host (ASan + UBSan)

- `ctest --test-dir build/p5host`: **`7/7 PASS`** (`1.53 s`), incluyendo `custom_songs` (`tests/songs.cpp`, `0.43 s`) y `navigation` (`tests/navigation.cpp`).
- `ctest --test-dir build/p5uihost`: **`8/8 PASS`** (`2.05 s`), incluyendo renderizado SDL2 de las 3 nuevas pantallas (`evidence/p5/previews/22_songs_library.png`, `23_songs_delete_confirm.png`, `24_songs_transfer.png`).
- **Cobertura negativa y funcional verificada (`CONFIRMADO`):** biblioteca vacía, múltiples canciones y ordenamiento, metadatos faltantes (`Unknown Title` / `Unknown Artist`), análisis de los 7 paquetes reales de la Switch + `Synthetic Riff` real, traversal y rutas inseguras (`../`, `_gh3ns_catalog_cache`, ZIP traversal), paquetes incompletos, duplicados de carpeta y de `dl<N>`/`songId`, fallo de eliminación parcial (inyección de fallos en `FaultSongFs`), espacio insuficiente (`InsufficientSpace`), cancelación de eliminación antes de confirmar (`Cancel` seleccionado por defecto), servidor loopback HTTP (`GET /` 200, `GET /etc/passwd` 404, `DELETE /upload` 405, código inválido `403`, transferencia interrumpida con limpieza de temporal, transferencia válida `200`, duplicado `409`, cierre limpio de socket y limpieza de `.gh3ns_transfer_tmp`).

---

## 5. Validación Integral en Nintendo Switch Física (Ciclo Completo de 17 Pasos)

Ejecutada sobre Nintendo Switch OLED (`192.168.1.43`, 720p portátil, frecuencias stock `1020.0 / 460.8 / 1331.2 MHz`) con el NRO final `build/p5switch/gh3-ns-launcher.nro` (`3fadf8b9...`) apuntando exclusivamente a la instalación aislada `/switch/p5-iso/` (Candidato A+B `dc79da7a...`). Evidencia completa en `evidence/p5/p54_e2e/p54-e2e-summary.json`.

| Paso | Operación ejecutada en hardware real | Evidencia / Captura | Resultado |
| --- | --- | --- | --- |
| 1–2 | Detección de las 7 canciones existentes (`33.3 MiB`) y consulta de metadatos reales (`American Idiot`, `Giving In To The Love`, `La Cancion De Gary`, `Rosa Pastel`, `Second Synth Jam`, `Switch Test Riff`, `We Will Rock You`) | `p54-01-library-7songs.jpg`, `p54-02-song-details.jpg` | `CONFIRMADO` |
| 3–4 | Inicio de `Transfer Songs` (`http://192.168.1.43:8080`, código `292581`) y apertura real en Google Chrome | `p54-03-transfer-ready.jpg`, `p54-04-browser-upload-page.png` (`31,290` B) | `CONFIRMADO` |
| Pruebas negativas en vivo | `GET /etc/passwd -> 404`, `DELETE /upload -> 405`, código `000000 -> 403`; transferencia interrumpida al 40 % -> limpieza automática de temporal sin corromper `00000002/` | `p54-05-transfer-interrupted.jpg` (`Transfer interrupted; temporary file cleaned up`) | `CONFIRMADO` |
| 5–6 | Transferencia de `Long Riff` (`1.57 MiB`, `200 OK`, `2,560 ms`, `0.614 MiB/s`) y `Synthetic Riff` (`271.8 KiB`, `200 OK`, `1,303.9 ms`); intento de duplicado -> `409 Conflict` sin sobrescritura | `p54-06-transfer-installed.jpg`, `p54-07-library-after-transfer.jpg`, `p54-08-library-8songs-synth.jpg` | `CONFIRMADO` |
| 7 | Detención del servidor (`Stop Server & Back`) -> puerto `8080` cerrado de inmediato (`server_closed_after_stop: true`) | `p54-e2e-summary.json` | `CONFIRMADO` |
| 8–10 | Lanzamiento de GH3 Candidato A+B mediante `NextLoad` -> `SyncCatalog: 8 DLC package(s), 8 merged song(s) (rebuilt=true)` -> `Synthetic Riff (SYNTH UNIT, 2026)` visible en Downloads junto a puntuación preservada de `Second Synth Jam (3,516)` -> partida completada hasta pantalla de resultados | `p54-09-gh3-downloads-8songs.jpg`, `p54-10-gh3-synth-gameplay.jpg`, `p54-11-gh3-synth-results.jpg` | `CONFIRMADO` |
| 11–14 | Regreso al launcher -> confirmación y borrado exclusivo de `Synthetic Riff` (`7 packages`, `33.3 MiB`) -> `NextLoad` a GH3 -> `SyncCatalog: 7 DLC package(s), 7 merged song(s) (rebuilt=true)` -> `Synthetic Riff` ausente y 7 originales + puntuaciones intactas | `p54-12-delete-confirm.jpg`, `p54-13-deleted-7songs.jpg`, `p54-14-gh3-downloads-7songs.jpg` | `CONFIRMADO` |
| 15–17 | Re-transferencia de `Synthetic Riff` (`200 OK`, `1,924.9 ms`) -> `8 packages` -> captura de Diagnostics -> `NextLoad` a GH3 (`SyncCatalog: 8 DLC package(s)`) confirmando reaparición con misma identidad -> restauración limpia de `/switch/p5-iso/` a las 7 canciones originales (`temp_dir_exists_after: false`) | `p54-15-retransfer-ready.jpg`, `p54-16-retransferred-8songs.jpg`, `p54-17-launcher-diagnostics.jpg`, `p54-18-gh3-downloads-retransferred.jpg` | `CONFIRMADO` |

---

## 6. Métricas de Rendimiento y Recursos (Switch OLED, Stock `1020.0 / 460.8 / 1331.2 MHz`, 720p)

Fuente: captura real de Diagnostics en Switch (`evidence/p5/p54_e2e/p54-17-launcher-diagnostics.jpg`) + tiempos de transferencia medidos en `p54-e2e-summary.json`.

| Métrica | Valor medido | Referencia / Observación |
| --- | ---: | --- |
| **FPS promedio de interfaz (sesión completa con transferencia activa)** | `56.241 FPS` (`822` frames) | `mean = 17.781 ms`, `p95 = 16.773 ms`, `p99 = 16.842 ms` (cadencia 60 Hz estable durante navegación y red; la media incluye el frame único de escaneo inicial). |
| **FPS durante servidor inalámbrico activo** | **`56.805 FPS`** | **`p95 = 16.762 ms`**, **`p99 = 16.835 ms`** — interfaz completamente responsiva durante la recepción HTTP. |
| **Latencia de navegación (media a presentación)** | `16.648 ms` | 1 frame a 60 Hz. |
| **Inicio del launcher (SDL init / texturas / listo)** | `102.8 / 174.5 / 732.3 ms` | Consistente con Phase 3–4 (`~0.73 s`). |
| **Enumeración de biblioteca + lectura de metadatos (8 paquetes)** | `323.95 ms` | Incluye `stat` de todos los archivos + lectura/parseo QB de `dl*_text.pak.xen`. |
| **Velocidad de transferencia inalámbrica (`Long Riff`, `1.57 MiB`)** | `0.614 MiB/s` (`2,560 ms` end-to-end) | Incluye red Wi-Fi (`192.168.1.43`), extracción ZIP `zlib`, CRC-32, validación PAK/QB e instalación atómica. Recepción pura de `Synthetic Riff` (`271.8 KiB`): `466 ms` en servidor. |
| **Memoria (heap asignado / proceso)** | `125.49 MiB / 3281.11 MiB` | Sin fugas; buffers de transferencia acotados a `16–32 KiB`. |
| **Relojes verificados (CPU / GPU / EMC)** | `1020.0 / 460.8 / 1331.2 MHz` | Frecuencias stock verificadas. |
| **Liberación de recursos SDL y red antes de `NextLoad` / salida** | `SDL resources released: Yes`, puerto `8080` cerrado | `RESOURCE CLEANUP PASS` (`CONFIRMADO`). |

---

## 7. Auditoría de Integridad (78/78 Archivos Protegidos)

- **Herramienta:** `build/p4switch/inventory.nro` ejecutado en Switch física tras concluir todas las pruebas de Phase 5 -> `evidence/p5/after.log`, comparado contra `evidence/p42/after.log` mediante `tools/compare.py`.
- **Resultado (`evidence/p5/final-inventory.json`):**
  - Archivos antes: **`78`**
  - Archivos después: **`78`**
  - Cambios (`changes`): **`[]`** (**0 archivos alterados, 0 eliminados, 0 agregados**)
  - `sdmc:/switch/gh3-nx/gh3-nx.nro`, `gh3.toml`, `default.xex`, las 7 canciones personalizadas, `_gh3ns_catalog_cache`, `Progress/s000.d`, `toc.dat`, `415607F7.toml` y `sdmc:/config/sys-clk/config.ini` permanecen **100 % idénticos byte a byte**.

---

## 8. Matriz de Criterios de Aceptación (Sección 10)

| Criterio | Estado | Clasificación | Evidencia |
| --- | --- | --- | --- |
| `BUILD PASS` | **PASS** | `CONFIRMADO` | NRO reproducible `3fadf8b9...` (`p5switch == p5repeat`), cero warnings `-Werror`. |
| `HOST TEST PASS` | **PASS** | `CONFIRMADO` | `7/7` `p5host` + `8/8` `p5uihost` bajo ASan + UBSan. |
| `HARDWARE PASS` | **PASS** | `CONFIRMADO` | Ciclo completo de 17 pasos ejecutado en Switch OLED física (`exit 0`). |
| `SONG DISCOVERY PASS` | **PASS** | `CONFIRMADO` | `7/7` canciones reales + `Long Riff` + `Synthetic Riff` detectadas en Switch y host. |
| `METADATA PASS` | **PASS** | `CONFIRMADO` | Títulos, artistas, años, IDs, carpetas y tamaños reales extraídos de `dl*_text.pak.xen`; fallback `Unknown Title`/`Unknown Artist` probado. |
| `DELETE SONG PASS` | **PASS** | `CONFIRMADO` | Confirmación explícita (`Cancel` por defecto), borrado exclusivo de `ch_syntheticrif_8caac1e7/` y `ch_longriff_775c5b29/`, pruebas negativas y de fallo parcial. |
| `WIRELESS TRANSFER PASS` | **PASS** | `CONFIRMADO` | Página servida en Chrome (`p54-04-browser-upload-page.png`), `200 OK` en `Long Riff`, `Synthetic Riff` y re-transferencia. |
| `PACKAGE VALIDATION PASS` | **PASS** | `CONFIRMADO` | ZIP CRC-32, límites de tamaño/entradas, estructura GH3 obligatoria, encabezados PAK/QB y rechazo de duplicados (`409`). |
| `CATALOG SYNC PASS` | **PASS** | `CONFIRMADO` | `SyncCatalog` reconstruyó automáticamente `7 -> 6 -> 7` (Phase 5.2) y `8 -> 7 -> 8` (Phase 5.4). |
| `SCORE PRESERVATION PASS` | **PASS** | `CONFIRMADO` | `Progress/s000.d` y `toc.dat` idénticos byte a byte; puntuación `3,516` (`Second Synth Jam`) y `42,545` (`Slow Ride`) preservadas. |
| `NETWORK SAFETY PASS` | **PASS** | `CONFIRMADO` | Apagado por defecto, código de sesión de 6 dígitos (`403`), solo `GET /` y `POST /upload` (`404`/`405`), limpieza en transferencia interrumpida (`p54-05`), cierre de puerto al salir. |
| `RESOURCE CLEANUP PASS` | **PASS** | `CONFIRMADO` | `transferServer.stop()` + `socketExit()` + `SDL resources released: Yes` verificados antes de `NextLoad` y salida. |
| `GAMEPLAY PASS` | **PASS** | `CONFIRMADO` | `Synthetic Riff` importada inalámbricamente, lanzada vía `NextLoad` y completada hasta resultados en GH3 (`p54-11`). |
| `UI RESPONSIVENESS PASS` | **PASS** | `CONFIRMADO` | `56.805 FPS` (`p95=16.762 ms`, `p99=16.835 ms`, latencia de navegación `16.648 ms`) durante transferencia activa. |
| `INTEGRITY PASS` | **PASS** | `CONFIRMADO` | `78/78` huellas SHA-256 intactas (`changes: []`). |

---

## 9. Roadmap y Registro de Riesgos Actualizados

### Roadmap del Launcher
- **Phase 1–2 (Core, Diagnostics, SDL2 UI, NextLoad):** Completado y consolidado en `main`.
- **Phase 3 (Installation Manager):** Completado y consolidado en `main`.
- **Phase 4 / 4.1 / 4.2 (Settings Manager, Save Compatibility A+B, Independent Motion):** Completado y consolidado en `main` del launcher; Candidato A+B validado en `feature/p41-release-candidate` (`30fb6b21`).
- **Phase 5 (Custom Songs Manager & Wireless Transfer — absorbido de Phase 9):** Completado en `feature/custom-songs-manager`.
- **Phase 6+ (pendiente de autorización):** Updates / Achievements / Backup & Restore (según alcance que autorice el usuario).

### Registro de Riesgos Pendientes
1. **`combined4` 4 canciones previo a publicación pública (`PENDIENTE`):** La batería desatendida de 4 canciones (`799.4 s`) en Candidato A+B sigue pendiente sobre una red estable (`p99 < 20 ms`) antes de publicación pública (no se repitió en Phase 5 al no haber cambios en GH3-NS).
2. **Worktree raíz sucio de `gh3-ns` (`CONFIRMADO`):** `/Users/erickhernandezgutierrez/Developer/GH3-NS/gh3-ns` (`main` en `b0b06a6`) tiene cambios previos sin confirmar; requiere revisión/limpieza explícita del usuario antes de consolidar `30fb6b21` en `gh3-ns/main`.
3. **Motion Strumming (`PENDIENTE`):** Permanece aislado en `feature/motion-strumming-research` (`b9e150c6`), fuera del candidato A+B y bloqueado en `Controller`.
4. **Cierre temprano de socket en `POST /upload` con código incorrecto (`HIPÓTESIS` menor de UX):** Si un navegador sube un `.zip` grande con código de sesión erróneo, el rechazo temprano `403` antes de drenar el cuerpo puede manifestarse como error de red en algunos navegadores; no compromete la seguridad (cero escritura en disco) y puede suavizarse opcionalmente si se observa en uso real.
5. **Escaneo de biblioteca muy grande (`HIPÓTESIS`):** Con 8 canciones el escaneo toma `324 ms` en Switch SD; si un usuario instala >100 canciones personalizadas en el futuro, mover `listSongs()` al worker en segundo plano evitaría micro-pausas al abrir la pantalla.

---

## 10. Veredicto para Phase 6

**VEREDICTO: GO**

Todos los criterios de aceptación de Phase 5 (`BUILD`, `HOST TEST`, `HARDWARE`, `SONG DISCOVERY`, `METADATA`, `DELETE SONG`, `WIRELESS TRANSFER`, `PACKAGE VALIDATION`, `CATALOG SYNC`, `SCORE PRESERVATION`, `NETWORK SAFETY`, `RESOURCE CLEANUP`, `GAMEPLAY`, `UI RESPONSIVENESS` e `INTEGRITY`) han pasado con evidencia verificada en host (ASan/UBSan) y en Nintendo Switch OLED física, preservando los 78 archivos protegidos sin tocar GH3-NS ni GH3-NS Installer.

---

*Detenido al cierre de Phase 5 en espera de autorización expresa.*
