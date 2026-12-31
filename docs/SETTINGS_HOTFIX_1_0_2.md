# GH3-NS Launcher v1.0.2 · Settings

## Investigación

| Síntoma | Causa y evidencia |
| --- | --- |
| Whammy y Star Power marcados en 100% | Al iniciar, Launcher 1.0.1 solo descubre la instalación. Settings consulta las capacidades de una verificación por SHA-256 ya terminada y, sin ella, usa el perfil conservador. El render de 1.0.1 imprimía 100% en ese perfil independientemente del valor del TOML. El NRO 0.7.0 instalado ya tenía su entrada en el catálogo. El NRO oficial 0.7.1 carecía de entrada, por lo que en 1.0.1 habría seguido bajo el perfil conservador aun después de verificarlo. |
| Aviso de movimiento acoplado | La restricción entró en el Settings Manager para 0.5.0. El texto era fijo y también aparecía para NRO sin identificar. GH3-NS 0.7.1 ya expone controles independientes. El Launcher mantiene la restricción cuando el NRO verificado la necesita o cuando desconoce sus capacidades. |
| Cambio de modo al alternar movimiento | El código de 1.0.1 asignaba Guitar Strumming si el borrador estaba en Controller y se activaba un efecto. El manejador publicado conserva un borrador que ya está en Guitar Tap. La captura de la incidencia muestra Guitar Strumming con Whammy encendido, pero carecemos de una secuencia que muestre la transición desde Tap. Existe otra vía observable: el lector muestra un Guitar Tap guardado aun con el perfil conservador, mientras que el selector queda limitado a dos modos hasta verificar el NRO. |
| Referencias de fase y Game Language | Las referencias venían del catálogo heredado en inglés. La fila de idioma siempre se dibujaba y recibía foco. Con el perfil conservador, la mostraba en modo de solo lectura. |

El tag publicado `v1.0.1` apunta a `b8636b25ac7e458f4e034406e902d3b2396d817b`. Se revisó el historial de `main` y `fix/allow-unknown-nro-launch`, sin commits de merge en el historial del Launcher. `76e7d92` incorporó Settings, `54bd547` introdujo las capacidades por huella, `516dfc1` habilitó movimiento independiente para NRO conocidos, `b19d94c` incorporó sensibilidad, `9aaa7bb` agregó Guitar Tap y `b8636b2` registró 0.7.0. Launcher 1.0.1 separaba el permiso para lanzar un NRO estructuralmente válido de la habilitación de capacidades de Settings. El manifiesto del instalador `2026.12.30.1` vincula la distribución de GH3-NS 0.7.1 con el tag del runtime `87470a3437e2949c16c0763b4d4c2f6df9862807`. Entre 0.7.0 y 0.7.1 no cambiaron los archivos de entrada ni la serie de parches de ReXGlue. [Release del Launcher](https://github.com/erigold/gh3-ns-launcher/releases/tag/v1.0.1) · [Manifiesto del instalador](https://erigold.github.io/gh3-ns-installer/release/manifest.json) · [Release del runtime](https://github.com/erigold/gh3-ns/releases/tag/v0.7.1)

El NRO de Launcher 1.0.1 releído de la microSD coincide byte a byte con la reconstrucción local desde el tag. Su huella también coincide con el archivo publicado. La huella de GH3-NS 0.7.0 corresponde a la instalación principal. La copia aislada del runtime oficial 0.7.1 y el candidato 1.0.2 se cotejaron por lectura de vuelta desde la consola.

| NRO | Bytes | SHA-256 |
| --- | ---: | --- |
| Launcher 1.0.1 instalado, reconstruido y publicado | 10 380 978 | `32cbd3893d66cdca1259448df774d50c9a738eb428e154e2ef6cc222c3d028b0` |
| GH3-NS 0.7.0 instalado | 65 075 254 | `27975200e72f7b7598016e0472b4c96ebd21160b034dd1e2cf171ca9a6527358` |
| GH3-NS 0.7.1 publicado y releído de la carpeta de pruebas | 65 075 254 | `be63761bf34dfe94ec2746de37f619ace797920f24680c0ec27ba6ec3f9f2f8a` |
| Launcher 1.0.2, primer candidato de Settings | 10 376 882 | `251e74dc640af29d4efe4a5d05f646edad982f864b50c31d353f64268a12a041` |
| Launcher 1.0.2, NRO definitivo | 10 360 498 | `59c43dd1d3cce47bc8dac9aadd184962f9e7c3bada9c7ec7a00ea67b1cf2af42` |

## Compatibilidad de GH3-NS 0.7.1

La tabla indica las combinaciones implementadas en el runtime. Las 12 celdas se comprobaron en el gestor de Settings del Launcher en host. Los parches 0019 a 0022 de ReXGlue muestran rutas separadas para cada efecto y permiten activarlas tanto en Guitar Strumming como en Guitar Tap. Controller mantiene la lógica de frets del mando y el runtime no activa sus sensores de guitarra. Guitar Tap usa los mismos frets sin rasgueo, inyecta Whammy en el eje derecho y Star Power en la entrada Back. [Parches del tag v0.7.1](https://github.com/erigold/gh3-ns/tree/v0.7.1/patches/rexglue-local)

| Control Mode | Ambos apagados | Solo Whammy | Solo Star Power | Ambos encendidos |
| --- | --- | --- | --- | --- |
| Controller | Sí | Bloqueado | Bloqueado | Bloqueado |
| Guitar Strumming | Sí | Sí | Sí | Sí |
| Guitar Tap | Sí | Sí | Sí | Sí |

El TOML registra `input_control_mode`, con precedencia sobre `input_guitar_alt`. Si el modo explícito está ausente, el valor legado conserva su efecto. Para los dos modos Guitar, el interruptor maestro `input_guitar_motion_physical` se enciende cuando hay al menos un efecto habilitado. Las dos sensibilidades corresponden a `input_guitar_motion_whammy_sensitivity` y `input_guitar_motion_star_power_sensitivity`, con rango de 0.50 a 2.00, valor predeterminado 1.00 y lectura al iniciar GH3. Con los umbrales base del TOML, Star Power activa a 40°, 25° y 17° respectivamente en 50%, 100% y 200%. Whammy llega a saturación a 48°, 30° y 18° en esos niveles. Las fórmulas y la modulación se ejecutaron con entrada sintética en host. [CVar y escala de sensibilidad](https://github.com/erigold/gh3-ns/blob/v0.7.1/patches/rexglue-local/0020-xinput-guitar-motion-sensitivity.patch)

## Cambios del primer candidato

La compilación definitiva identifica la versión desde el NACP y detecta los controles que el runtime expone. [Compatibilidad de instalación](INSTALLATION_COMPATIBILITY_1_0_2.md)

- `src/install/manifest.hpp` registra el binario oficial de 0.7.1 por tamaño y SHA-256.
- `src/platform/switch/main.cpp` inicia la verificación existente al abrir Settings si aún hace falta. Pulsar X dentro de Settings vuelve a verificar. El modo cambia desde su selector y un intento de activar movimiento en Controller deja la selección intacta.
- `src/ui/navigation.hpp`, `src/ui/view.cpp`, `src/ui/view.hpp`, `resources/i18n/en.json` y `tools/catalog.py` eliminan la fila de idioma, los identificadores internos y los pasos de navegación hacia opciones ocultas. Ocultan las sensibilidades y Reset Sens. para binarios sin capacidad verificada.
- `src/settings/manager.cpp` y `src/settings/manager.hpp` preservan el ajuste de idioma al aplicar. Restore Previous conserva la restauración exacta y bloquea un backup legado si su clave de idioma difiere.
- `Makefile`, `src/update/version.hpp` y `README.md` identifican la versión. `tests/navigation.cpp`, `tests/settings.cpp` y `tools/preview.cpp` cubren la regresión y las vistas corregidas.

## Pruebas automatizadas

- Launcher con ASan, UBSan y render SDL2 de host. **11/11 PASS**. Incluye la matriz, persistencia tras instanciar otra vez el gestor, navegación en ambas direcciones sin los controles ocultos, Reset Sens., Restore Previous por igualdad de bytes, protección del idioma y verificaciones de instalación, backup, canciones, logros y actualización.
- Pruebas de entrada del runtime de referencia. **9/9 PASS**. Incluyen Guitar Tap, sensibilidad, movimiento independiente, entrada dual, multijugador y valores del TOML de la distribución.
- Compilación Switch con devkitA64 y verificación de NRO/ASET. **PASS**. Dos compilaciones del candidato en directorios distintos coinciden byte a byte.

## Pruebas en Nintendo Switch

- **Confirmado.** T16C 2.5 capturó el fallo de 1.0.1 en la consola. La captura muestra el modo Guitar Strumming con solo Motion Whammy en el borrador, las dos sensibilidades bloqueadas y el aviso heredado debajo de Game Language. [Captura original](../build/v1.0.2-evidence/initial-switch.jpg)
- **Confirmado.** T16C recuperó el control en hbmenu, inició el candidato y abrió Settings directamente desde el arranque. Probó Apply para Controller, Guitar Strumming y Guitar Tap. Controller siguió seleccionado al intentar activar Whammy. Guitar Tap conservó el modo al aplicar las cuatro combinaciones. No aparecieron el idioma ni las referencias internas en las capturas. [Controller en Switch](../build/v1.0.2-evidence/screenshots/switch-controller.jpg) · [Guitar Strumming en Switch](../build/v1.0.2-evidence/screenshots/switch-guitar-strumming.jpg) · [Guitar Tap en Switch](../build/v1.0.2-evidence/screenshots/switch-guitar-tap-both-on.jpg)
- **Confirmado.** Se guardaron 50% de Whammy y 200% de Star Power y se recuperaron tras reiniciar el Launcher. Discard descartó un cambio de movimiento. Reset Sens. guardó ambos valores al 100%. Restore Previous devolvió 50% y 200%. La lectura por FTP confirmó que el TOML restaurado coincide byte a byte con el backup y conservó la línea de idioma. [Después del reinicio](../build/v1.0.2-evidence/hardware/restart/10-restart-persisted.jpg) · [Reset aplicado](../build/v1.0.2-evidence/hardware/restart/13-reset-applied.jpg) · [Restore Previous](../build/v1.0.2-evidence/hardware/restart/14-restore.jpg) · [Lectura del TOML y del NRO](../build/v1.0.2-evidence/hardware/readback/results.json)
- **Confirmado.** El NRO oficial 0.7.1 y su configuración se guardaron en `sdmc:/switch/gh3-nx-hotfix-study/settings-v102-rc` y se verificaron por lectura de vuelta. Tras el ensayo de Settings coincidieron los 17 archivos cotejados de la instalación principal, entre configuración, guardado, logros y una muestra de canciones personalizadas. [Huellas iniciales](../build/v1.0.2-evidence/hardware/installed-before.json) · [Lectura del runtime aislado](../build/v1.0.2-evidence/hardware/isolated-runtime.json) · [Integridad tras el ensayo](../build/v1.0.2-evidence/hardware/readback/results.json)
- **Confirmado.** Launcher 1.0.2 inició GH3-NS 0.7.1 por NextLoad. Con Guitar Tap y ambos efectos configurados, T16C tocó los primeros 35 segundos de *Slow Ride* en Easy, con 5 867 puntos y una racha de 33 notas. La entrada registrada durante la canción solo contiene pulsaciones y liberaciones de frets `ZL`, `L` y `R`. [Captura del gameplay](../build/v1.0.2-evidence/hardware/gameplay-from-menu/song-score.jpg) · [Eventos de entrada](../build/v1.0.2-evidence/hardware/gameplay-from-menu/frets-delivered.json)
- **Confirmado.** El log de GH3 registró Guitar Tap, ambos efectos activos, Whammy al 50% con recorrido efectivo de 12° a 48° y Star Power al 200% con umbral de 17°. Los 17 archivos protegidos coincidieron también después de la partida. Quité los parámetros temporales de la captura de audio del TOML aislado y devolví la consola a hbmenu en modo aplicación. [Log del runtime](../build/v1.0.2-evidence/hardware/gameplay-readback-retry/input-log.txt) · [Integridad posterior](../build/v1.0.2-evidence/hardware/gameplay-readback-retry/integrity.json)
- **PASS en el NRO definitivo.** Con Joy-Con físicos desacoplados y Guitar Tap, Whammy respondió con menor intensidad al 50% que al 200%. Star Power se activó con una inclinación de 28,5° al 200%. Al 50% quedó inactivo a 30,8° y se activó a 46,1°. Con ambos efectos deshabilitados, los gestos quedaron inactivos y Guitar Tap siguió funcionando. Los 17 archivos protegidos conservaron sus huellas y el TOML aislado se restauró byte por byte. [Incidencia gráfica de GH3-NS v0.7.1](https://github.com/erigold/gh3-ns/issues/2)

## Publicación

**GO para distribución.** La compilación de publicación coincide byte por byte con el NRO de la validación física final.

- [Release del Launcher](https://github.com/erigold/gh3-ns-launcher/releases/tag/v1.0.2) · [NRO](https://github.com/erigold/gh3-ns-launcher/releases/download/v1.0.2/gh3-ns-launcher.nro) · [SHA256SUMS](https://github.com/erigold/gh3-ns-launcher/releases/download/v1.0.2/SHA256SUMS)
- Capturas de la interfaz renderizada en host. [Controller](../build/v1.0.2-evidence/screenshots/controller-host.png) · [Guitar Strumming](../build/v1.0.2-evidence/screenshots/guitar-strumming-host.png) · [Guitar Tap](../build/v1.0.2-evidence/screenshots/guitar-tap-host.png) · [Runtime legado](../build/v1.0.2-evidence/screenshots/legacy-host.png)
