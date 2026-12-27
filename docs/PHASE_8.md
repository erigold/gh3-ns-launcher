# Phase 8 · Backup & Restore

## Alcance y procedencia

**CONFIRMADO.** El launcher estaba limpio. La comparación de main con
`cd162555207a5abf7993576ab17f052c8eff9831` dio 0 commits exclusivos de main y
1 de Phase 7. Tras revisar los 16 archivos de ese cambio se hizo fast-forward local
y se abrió `feature/backup-restore`. No se publicó ningún binario.
GH3-NS permaneció en el worktree aislado de Phase 7, commit
`8e3ccd593cb7347e1c18e8b57aa174c1a2d2dd1b`, NRO
`47e6093d28967d78a88d12fc556ab1b6030db69a65afc0b03e17b1f596e40aff`.
Se conserva la autonomía del juego. El bloqueo de recuperación sólo se puede
hacer cumplir desde el launcher.

## Inventario y evidencia

Todas las rutas siguientes son relativas a la raíz de la instalación. La
instalación normal es `sdmc:/switch/gh3-nx`. Se acepta la pareja de prueba
`--user-root=sdmc:/switch/p8-iso/gh3 --nro=sdmc:/switch/p8-iso/gh3.nro`
con recursos compartidos de sólo lectura. Una raíz de usuario distinta de
`<instalación>/gh3` queda fuera del contrato de esta versión. La búsqueda de
alternativas de Installation Status sigue siendo informativa.

| Archivos admitidos | Criterio |
| --- | --- |
| `gh3.toml` | Bytes exactos, incluso si el TOML es inválido. Ausencia explícita. |
| `gh3/achievements/415607F7.toml` | Registro de desbloqueos de ReXGlue. |
| `gh3/<XUID>/415607F7/00000001/<contenedor>/{sNNN.d,toc.dat,__thumbnail.png}` | Todos los XUID de 16 dígitos hexadecimales. NNN son tres dígitos decimales. |
| `gh3/<XUID>/415607F7/Headers/00000001/<contenedor>.header` | Cabecera XAM opcional por contenedor. |
| `gh3/415607F7/profile/<nombre>/<ID>` | Ajustes por título. ID hexadecimal de ocho dígitos con `(ID & 0x3f00) == 0x3f00`. Un segmento seguro de hasta 64 bytes para el nombre. |

**CONFIRMADO.** [Installation Manager](PHASE_3.md) y
`inspectSavesAndAchievements` identifican los XUID y el tipo SavedGame.
[Save Language Compatibility](SAVE_LANGUAGE_COMPATIBILITY.md) y el parche
0018 de Phase 7 identifican Progress, Progreso, Fortschritt, Progression y
Progresso. Se preservan simultáneamente, sin cambiar nombres ni resolver
conflictos. En el SDK local, `xam_content.cpp` llama a
`WriteContentHeaderFile` al crear contenido. `content_manager.cpp` define
`ResolvePackageHeaderPath` y `ResolveGameUserContentPath`.
`user_profile.cpp` implementa SaveSetting y LoadSetting, con los ajustes
63E83FFD, 63E83FFE y 63E83FFF registrados. El filtro de título procede de
`user_profile.h`. Las cabeceras y ajustes son opcionales y se probaron en host.
[Settings](PHASE_4.md), [Updates](PHASE_6.md) y [Achievements](PHASE_7.md)
documentan los límites de los archivos internos y la función de names.toml.

**HIPÓTESIS.** La extensión de s000.d a s001.d…s999.d cubre slots numerados
adicionales. La muestra física confirma s000.d, toc.dat y __thumbnail.png.
No se ha demostrado que todos los slots puedan generarse mediante gameplay.

**DESCARTADO.** Copiar árboles completos, migrar partidas, reserializar TOML o
incluir cualquier ruta ajena a la tabla. Se excluyen los NRO, default.xex,
DATA, DLC y canciones de 00000002, names.toml, cachés, logs, telemetría,
temporales y archivos internos de otros managers. No se borran directorios.
Las carpetas vacías pueden permanecer. No se importan respaldos ni se comprimen.

## Protocolo de disco

La base es `sdmc:/switch/gh3-ns-launcher/backups/manual/<id>/`. El ID es el
SHA-256 hexadecimal de la raíz normalizada, con ASCII en minúsculas en Switch.
El manifiesto exige coincidencia exacta de la raíz. Se comprueba el XEX
soportado del informe de instalación y el SHA-256 del NRO contra el catálogo.
El ID de versión permite identificar el productor. Se conserva la compatibilidad
entre builds GH3 conocidos del mismo título sin migración.

`manifest` es texto canónico terminado en LF. Sus seis primeras líneas son
`GH3-NS 1`, raíz, versión o `unknown`, fecha UTC `YYYY-MM-DD HH:MM:SS`,
generación de publicación y máscara decimal. Los bits 1, 2 y 4 indican partidas
y perfiles, logros y configuración, respectivamente. Un cero indica ausencia.
Cada línea siguiente contiene tamaño decimal, espacio, SHA-256 de 64 caracteres,
espacio y ruta relativa. El orden lexicográfico determina el índice de
`0.bin`, `1.bin`, etc. El lector reconstruye el texto canónico, exige una
ruta admitida por registro y rechaza duplicados, alias de mayúsculas, saltos
de directorio, enlaces y discrepancias de tamaño o hash. Máximos de 1024
archivos, 4096 entradas por directorio, 256 KiB de manifiesto y 4 GiB menos
un byte por archivo. El tamaño de la UI suma los datos sin metadatos.

La operación prepara el conjunto en el espacio libre entre `a` y `b`. Comprueba
espacio, copia en bloques de 32 KiB, sincroniza cada archivo, verifica la copia
y vuelve a enumerar y comprobar los originales. El archivo `seal` contiene el
SHA-256 del manifiesto y se escribe al final. Si coinciden dos publicaciones
tras una interrupción, se selecciona la generación válida más alta. Se limpia
la anterior al publicar. No hay historial seleccionable ni dependencia de
rename atómico.

Al confirmar, se vuelve a verificar la instalación y el contenido. La
confirmación queda vinculada a la raíz, al sello y al inventario con hashes
actuales. El respaldo ya verificado se mantiene inmutable como origen.
`undo/` guarda temporalmente todos los datos actuales, su manifiesto y
`plan` con las rutas de destino. `journal` concatena los dos SHA-256 del
manifiesto y del plan. Sólo entonces se crea el marcador vacío `pending`.
La sustitución elimina exclusivamente archivos permitidos que estaban en
el inventario confirmado y faltan en el respaldo. Esto incluye perfiles
posteriores y categorías ausentes. Se verifica el conjunto final antes de
retirar el marcador. Ante fallo se reescribe y verifica el estado previo.
Si la recuperación no es segura, el marcador impide NextLoad y Settings.
El arranque reintenta la recuperación y X permite reintentar desde la pantalla.
Un archivo de usuario nuevo ajeno al plan bloquea la recuperación automática.

## Reproducción

Con las dependencias locales del README, ejecutar desde el launcher.

```sh
cmake -S . -B build/p8host -DPREVIEW=ON -DSANITIZE=ON -DPython3_EXECUTABLE="$PWD/build/env/bin/python"
cmake --build build/p8host -j 8
ctest --test-dir build/p8host --output-on-failure
make OUT=build/p8release all backup-audit
make OUT=build/p8repeat
cmp build/p8release/gh3-ns-launcher.nro build/p8repeat/gh3-ns-launcher.nro
shasum -a 256 build/p8release/*.nro
```

`backup-audit.nro` es una utilidad separada de prueba. Ejecutarla dos veces
por nxlink con servidor de salida, en orden, con `/switch/p8-fault` y
`/switch/p8-fault-store` inicialmente inexistentes. La primera ejecución
termina deliberadamente con una sustitución incompleta. La segunda usa el
mismo código de recuperación del launcher y verifica los resultados.

## Pruebas host

**CONFIRMADO.** ASan y UBSan con SDL2, 11/11 suites. Registro local en
`evidence/p8/host.log` y ejecución detallada en `fault-host.log`.
Se cubrieron snapshots vacíos, TOML con NUL, categorías ausentes, dos XUID,
cinco idiomas simultáneos, perfiles con espacios, cabeceras, exclusiones,
cancelación, mutación concurrente del mismo tamaño, errores de lectura y
escritura, falta de espacio, archivos ausentes, corrupción con tamaño correcto,
rutas no autorizadas, enlaces, manifiestos malformados con sello recalculado,
otra instalación, fallos de sustitución y eliminación, interrupción con
recreación del Job y bloqueo por datos posteriores ajenos al plan. Los fallos
de espacio y E/S se inyectaron en puntos controlados. No se llenó la SD.

## Registro de riesgos

| Clasificación | Riesgo y tratamiento |
| --- | --- |
| CONFIRMADO | Una SD formateada o perdida destruye las dos copias. El respaldo protege frente a cambios dentro de la instalación. |
| CONFIRMADO | SHA-256 detecta alteración accidental. No autentica a un tercero capaz de reescribir también los sellos. No existe flujo de importación. |
| CONFIRMADO | El perfil completo se reemplaza. La UI exige confirmación y muestra cuántos archivos del conjunto actual se retirarán. |
| CONFIRMADO | Una raíz, manifiesto o journal ilegible requiere intervención. Evitar ejecutar GH3 directamente si hay una recuperación pendiente. No cambiar la carpeta de instalación durante la operación. |
| HIPÓTESIS | Un fallo de la SD podría perder escrituras de directorio pese a fsync. Se preserva el rollback verificado y se bloquea el lanzamiento ante ambigüedad. |
| PENDIENTE | Pérdida física de energía, variantes no observadas de slots y efectos de contenedores vacíos en instalaciones sin payload. No se forzaron cortes. |
| PENDIENTE | Combined4 continúa como requisito de publicación pública. Phase 9 requiere una autorización independiente. |

## Evidencia en consola

Los archivos citados están en `evidence/p8/`, excluido de Git como en las
fases anteriores. Las capturas JPG proceden de la consola física. El árbol
aislado inicial recibió una copia del TOML y los datos de prueba históricos.
Se registraron hashes tras arrancar el NRO independiente, sin launcher.
La instalación inicial contenía tres archivos en Progress, logros y configuración.
No había Headers ni ajustes binarios por título en esa muestra.

| Prueba | Evidencia local | Resultado |
| --- | --- | --- |
| Arranque independiente | standalone.jpg, standalone.log, initial.json | CONFIRMADO |
| Primera copia | screen.jpg, created.jpg, manifest-a.txt | CONFIRMADO. 285968 B, cinco archivos, verificación adicional por FTP de cada tamaño y SHA-256 y del sello. |
| Cancelación del reemplazo | replace-prompt.jpg, cancelled.json | CONFIRMADO. Cinco hashes sin cambios. |
| Quickplay | gameplay.log, play.log, gameplay.json, gameplay-3-fail10-unlock.jpg | CONFIRMADO. Diez fallos en Talk Dirty to Me en Easy. El log del juego registra ID 53 y filetime 134428071765393261 en el TOML. Quickplay por sí solo no cambió s000.d ni toc.dat. |
| Visor | achievements-changed.jpg | CONFIRMADO. 4/59, 30G, Blowin' It visible. |
| Transferencia | wireless.jpg, transferred.jpg, songs-installed.jpg | CONFIRMADO. Synthetic Riff pasó del ZIP local de prueba al directorio aislado por el servidor del launcher. |
| Ajustes | settings-before.jpg, applied.jpg | CONFIRMADO. Se activaron conjuntamente Motion Whammy y Motion Star Power mediante Apply Changes. Strumming quedó en Controller. |

### Inyección de fallos en la Switch

**CONFIRMADO.** `audit-first.log` y `audit-restart.log` registran dos
procesos del NRO de pruebas sobre una segunda instalación sintética aislada.
Se comprobó el sello anterior tras un error de staging, cancelación sin cambios
y rollback tras el primer archivo escrito. Una segunda sustitución dejó
deliberadamente un TOML nuevo junto con la partida anterior y el marcador activo.
El siguiente proceso revirtió el conjunto en 1320,990 ms y comprobó el archivo
excluido. Después restauró en 878,537 ms, reemplazó el respaldo en 560,951 ms
y rechazó un payload alterado del mismo tamaño. Datos de prueba de 262149 B.
No se cortó la alimentación ni se usó la instalación principal para estas pruebas.

### Restauración en la instalación aislada

**CONFIRMADO.** Tras Quickplay se usó NextLoad, se cambió Band de 11 a 9
en Options y se guardó desde Save / Load dentro del juego. Ver
`audio-before.jpg`, `audio-change.jpg`, `save-prompt.jpg` y `save-done.jpg`.
Cambió el SHA-256 de cuatro de los cinco archivos. La miniatura se mantuvo.
En el primer intento el launcher interpretó erróneamente el journal terminado de
Settings como una operación pendiente. Se negó a restaurar antes de escribir.
La corrección comprueba el estado de la transacción y añade una regresión host
para COMMITTING frente a COMMITTED. La segunda prueba conservó los datos
cambiados hasta la confirmación real en `restore-confirm.jpg`.

| Archivo | SHA-256 inicial y restaurado | SHA-256 antes de restaurar |
| --- | --- | --- |
| `gh3.toml` | `9f0a10e6101b339eff32499c2eeb213b61dfdbe94da25999a4edf074eae422e8` | `16eab876d92de687f7257c1c3434cd7ded252961a57e4de0c029e1aa6d3062c7` |
| `415607F7.toml` | `9c49390331508190e5f9beded9fa3108c35fa4e70809031180fdde947d0b9da7` | `5078ceb368b244e0012d35e3383dda7136639023c34e977ce778ffe30c6c9745` |
| `s000.d` | `03dac860d8fe02649f21cb8ec45757f11b0b88b3930a4ed55d95d858bc4fcdbb` | `912b69d3edd02ee180ea5808a436fa97d226b6a2facc108153cf5c37ede22239` |
| `toc.dat` | `3172996087418cbebf0abf76f0a3586ad548fcbcb900f88b51d0c75d25d23dc7` | `cec5e1b29937d369ac9f22638cf5e708f97dc1a1f5cab097850f658b62f0518b` |
| `__thumbnail.png` | `95bfb466c62d6152be15768fd327cf3d1f891717732a23316bc19ee840a35efb` | `95bfb466c62d6152be15768fd327cf3d1f891717732a23316bc19ee840a35efb` |

Los registros `initial.json`, `changed.json` y `restored.json` proceden de
lecturas independientes por FTP. Los nueve hashes de `changed-song.json` y
`restored-song.json` se compararon también con el ZIP original. Coincidieron
names.toml y el log excluido en los dos inventarios auxiliares. El visor recuperó
3/59 y 25G y Settings volvió a mostrar ambos controles desactivados. Véanse
`restored.jpg`, `achievements-after.jpg` y `settings-after.jpg`.

**CONFIRMADO.** `nextload.jpg` y `audio-restored.jpg` muestran el arranque
y el valor 11 recuperado dentro de GH3. Tras reiniciar se volvieron a leer los
cinco archivos y los nueve de la canción. Los resultados de `reboot.json`
y `reboot-song.json` coinciden con los originales pertinentes. El log
`reboot.log` confirma un paquete DLC detectado. Se comprobó integridad de
los archivos, sin exigir reproducción de la canción de prueba.

La primera creación usó un build intermedio de Phase 8 y registró versión
`unknown`. El build final verificó el NRO del candidato, restauró esa copia y
posteriormente la reemplazó mediante Create Backup sobre los datos recuperados.
La comprobación externa de `manifest-b.txt` confirmó la versión
`0.5.0-p7-achievements`, generación 2, máscara 7 y los mismos cinco SHA-256.
Los directorios a y undo quedaron vacíos. Ver `replacement.jpg` y
`replacement-done.jpg`. Se repitió la inyección con la utilidad final
(`final-first.log`, `final-restart.log`). La segunda ejecución recuperó
el estado en 675,703 ms y rechazó la corrupción. Se retiraron los archivos
de la prueba sintética. La instalación aislada y su copia manual permanecen en SD.

## Rendimiento y recursos

Switch portátil, 1280×720, frecuencias observadas 1020 / 460,8 / 1331,2 MHz.
Las capturas originales son `create-metrics.jpg` y `restore-metrics.jpg`.
Los percentiles están en la fila Verify, que acumula los frames de trabajo
asíncrono, incluida la inspección del respaldo al abrir el panel. Las dos
sesiones se midieron por separado y sin otras operaciones de fondo.

| Operación, 285968 B | Enumeración ms | Verificación previa ms | Total ms | FPS activos | p95 / p99 ms | Heap / proceso MiB |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Create Backup con reemplazo | 148,11 | 172,88 | 4061,88 | 59,997 | 16,760 / 16,809 | 125,47 / 3281,11 |
| Restore Backup | 129,12 | 144,28 | 4343,27 | 59,999 | 16,759 / 16,862 | 125,48 / 3281,11 |

Totales del worker con verificación del ejecutable incluida. La verificación
previa mide la lectura y validación del respaldo publicado. La memoria es
una lectura al abrir diagnóstico, sin estimar un pico. En ambas sesiones
SDL informó recursos liberados. El código une el hilo antes de cerrar SDL
y NextLoad exige que el cierre termine correctamente. El arranque real se
comprobó además desde el menú. El log de juego `play.log` contiene 21062
frames en 716,95 s entre muestras de present fence, equivalentes a 29,38 FPS
agregados incluyendo menús, cargas y reintentos. La media de 71 intervalos
fue 29,49 FPS (`gh3-fps.txt`). No se extrapolan percentiles del juego de
estos contadores agregados.

## Artefactos e integridad

- **CONFIRMADO.** El NRO final del launcher, `build/p8release/gh3-ns-launcher.nro`,
  mide 10346552 bytes. SHA-256
  `1c41e3c61fc205425b6fee88cf07768f2cce82792f99d855a12f29324bb9e97b`.
  Coincide byte a byte con `build/p8repeat/gh3-ns-launcher.nro`.
  Los dos pasaron `tools/check.py`. Se mantuvo la versión local 0.4.0.
- **CONFIRMADO.** La utilidad separada `build/p8release/backup-audit.nro` tiene SHA-256
  `06f1a2e325e721df9fe55b36af92753b6a27b47f1aa0eefdfe257f7f52157721`.
  No forma parte del launcher.
- La salida bruta inicial `before.log` contiene un mensaje de stderr de nxlink
  intercalado en una ruta. Se conservó el original. Se eliminó únicamente
  la secuencia literal `recv: Connection reset by peer` con su LF en la copia
  `before.stdout`. El resultado coincide byte a byte con `evidence/p7/after.log`.
  Se separaron ambos canales a partir de ese momento. `first-comparison.json`
  confirma 78/78 antes y después del ciclo físico, incluyendo sys-clk y los
  paquetes originales. El inventario histórico no es un hash integral de DATA.

**CONFIRMADO.** Después de la última consulta HTTPS se retiró la CA de
pruebas y se repitió el inventario desde la consola. El comando
`python3 tools/compare.py evidence/p8/before.stdout evidence/p8/final.log`
dio **78/78 y cero diferencias** en `final-inventory.json`. Una tercera
compilación limpia en `build/p8clean` reprodujo ambos NRO byte por byte.

## Regresión y decisión

Installation Status llegó a READY para la instalación principal en modo
de sólo lectura, con SHA-256 de NRO y XEX y validación parcial de DATA
(`install-verified.jpg`). En este modo de prueba Installation Status y el
diálogo heredado de Launch siguen mostrando la versión principal. La ruta
de Backup & Restore, la escritura de Settings y el destino efectivo del juego
fueron los del árbol aislado. El manifiesto b identifica el candidato por su
SHA-256. Se comprobó el arranque por NextLoad con recuperaciones ya cerradas.

Update Manager consultó el manifiesto público de GH3 correctamente.
El del launcher devolvió error HTTP (`update-check-result.jpg`).
Con el servidor TLS controlado de Phase 6, una CA de prueba y el manifiesto
del build local se obtuvo HTTP 200 y Up to date para ambos productos
(`tls-checked.jpg`). La regresión cubre la consulta y el manejo del error.
No se instaló una actualización ni se publicó un manifiesto. La disponibilidad
del endpoint público del launcher sigue **PENDIENTE**.

| Criterios | Resultado | Clasificación |
| --- | --- | --- |
| BUILD, HOST TEST | PASS | CONFIRMADO, tres builds y 11/11 suites |
| HARDWARE, BACKUP CREATION, BACKUP VERIFICATION, BACKUP REPLACEMENT | PASS | CONFIRMADO, Switch física y hashes independientes |
| RESTORE, SAVE DATA PRESERVATION, ACHIEVEMENT PRESERVATION, SETTINGS PRESERVATION | PASS | CONFIRMADO, ciclo con gameplay y reinicio |
| FAILURE RECOVERY, NEGATIVE TEST | PASS | CONFIRMADO con inyección controlada y reinicio de proceso |
| UI RESPONSIVENESS, RESOURCE CLEANUP | PASS | CONFIRMADO en las dos sesiones medidas y NextLoad |
| REGRESSION | PASS en el alcance probado | CONFIRMADO, se mantiene la dependencia externa de Updates |
| INTEGRITY | PASS | CONFIRMADO, 78/78 protegidos y 9/9 archivos de prueba |

**CONDITIONAL GO para Phase 9.** La evidencia permite avanzar con autorización
expresa. Permanecen abiertos Combined4 antes de publicación pública, el
manifiesto público del launcher y los límites registrados arriba. No se inició
Phase 9. No hay push ni publicación.
