# Launcher v1.0.2 · Compatibilidad de instalación

## Investigación

| Uso de SHA-256 | Antes | Después |
| --- | --- | --- |
| NRO del juego en Installation Status y NextLoad | Se leía el NRO entero. Su huella y tamaño se cruzaban con el catálogo para distinguir `Ready` de `Unknown build`. La pantalla principal incluso ocultaba la confirmación para el segundo caso, aunque el gestor ya podía entregarlo a NextLoad. | Se comprueban NRO0, segmentos y límites de ASET, rutas, archivos necesarios y tamaños del subconjunto de archivos principales. Las mismas comprobaciones se aplican a cada compilación. |
| Versión instalada y Settings | La versión del manifiesto tenía prioridad sobre el NACP y las opciones editables dependían de la coincidencia en el catálogo. | Se muestra la versión de lanzamiento del campo de versión NACP. Si falta, la vista indica `Version unavailable`. Settings busca los nombres completos de las opciones en el segmento de solo lectura, bajo los nombres de configuración que usa el port. |
| Backup & Restore | El respaldo rechazaba una instalación cuyo NRO carecía de entrada de catálogo. | El gestor valida la estructura y la ruta, y usa el NACP como metadato del respaldo. Conserva el inventario, los sellos de archivos y las verificaciones de las transacciones. |
| Datos del juego | Se comprobaban el encabezado y la huella de `default.xex` Multi5. | Se conserva la comprobación de la revisión exacta al verificar o antes de NextLoad. El propio GH3-NS exige la coincidencia del ejecutable del disco con una revisión para la que se compiló. [Comprobación en GH3-NS v0.7.1](https://github.com/erigold/gh3-ns/blob/v0.7.1/src/dump_gate.h) |
| Updates de GH3-NS | Comparaba la huella instalada con las del manifiesto publicado. Las compilaciones propias podían salir como versión desconocida. | Compara la versión NACP con la versión del manifiesto existente. GH3-NS sigue actualizándose mediante el instalador. El manifiesto se sigue usando para el texto de notas de la última publicación. |
| Actualización del Launcher | HTTPS con TLS, tamaño, SHA-256 de descarga y archivo temporal, estructura NRO y NACP, respaldo y comprobación final. | Conserva las mismas comprobaciones, incluido el rechazo de huellas incorrectas y la restauración tras un fallo. |
| Huellas de datos y herramientas | Settings usa huellas para detectar modificaciones externas, verificar el TOML escrito y restaurar copias exactas. Backup & Restore usa SHA-256 para validar el contenido, el inventario y los journals. Las herramientas de build, inventario y reproducción lo usan para cotejar evidencias. | Se conservan. El SHA-256 de esta compilación se entrega para identificar el archivo distribuido. |

El NACP de GH3-NS usa un número de versión seguido, según el proceso de compilación, de un identificador de código o la etiqueta del builder. El Launcher muestra el número de versión y conserva el campo original en Diagnostics. La versión es informativa. Para Settings se requieren las opciones antiguas del port, y características como Guitar Tap, movimiento independiente y sensibilidad se habilitan cuando aparecen sus opciones correspondientes. Un NRO con solo una versión declarada no habilita esas opciones. No se usa esta lectura como prueba de autenticidad ni como garantía del comportamiento de una compilación experimental. [Empaquetado Switch de GH3-NS](https://github.com/erigold/gh3-ns/blob/v0.7.1/cmake/switch.cmake) · [Empaquetado del builder](https://github.com/erigold/gh3-ns/blob/v0.7.1/tools/build_runtime_sdk.py)

## Cambios en el Launcher

- `src/install/manager.cpp`, `src/install/manager.hpp`, `src/install/manifest.hpp` y `src/install/worker.hpp` retiran el catálogo SHA-256 de NRO, comprueban la instalación local y conservan la verificación incremental de `default.xex`. El escaneo de opciones de control se ejecuta en segundo plano al entrar a Settings.
- `src/platform/switch/main.cpp`, `src/ui/view.cpp`, `resources/i18n/en.json` y `tools/catalog.py` conectan la detección con la navegación y muestran el mismo estado `Ready to play` para las dos procedencias. Los detalles técnicos van en Diagnostics.
- `src/update/manager.cpp`, `src/update/manager.hpp` y `src/update/version.hpp` identifican la versión local de GH3-NS desde el NACP. `src/backup/manager.cpp` usa el NACP en el respaldo y conserva los controles de ruta e integridad. `Makefile` enlaza el verificador de NRO en la herramienta de auditoría de respaldos.
- `tests/install.cpp`, `tests/settings.cpp`, `tests/update.cpp`, `tests/switch/screens.cpp` y `tools/preview.cpp` reflejan los estados de instalación, casos de regresión y capturas. `README.md` documenta el comportamiento.

## Pruebas en host

| Escenario | Resultado |
| --- | --- |
| NRO de referencia y fixture de compilación propia con bytes distintos | Mismo estado listo y mismo permiso de NextLoad tras verificar los datos. |
| Versión futura y NRO estructural sin NACP | Ambos alcanzan el permiso de NextLoad. El segundo conserva el campo de versión vacío. |
| NACP con versión futura sin las opciones nuevas | El permiso de lanzamiento permanece. Settings conserva los controles documentados por las opciones encontradas. |
| NRO inexistente, truncado, Launcher colocado como juego y datos faltantes | Faltante/incompleto, inválido o incompatible, según el defecto. |
| Disco de revisión incompatible, datos dañados, errores de lectura o cancelación | No se produce la entrega a NextLoad. |
| Descarga de actualización con SHA-256 incorrecto | `Sha256Mismatch`. La suite también confirma que los bytes previos sobreviven a los casos negativos. |
| Red no disponible durante comprobación de actualizaciones | El error de red queda en Updates. La ruta normal de instalación local y lanzamiento no consulta la red. Las pruebas de instalación se ejecutan con fixtures locales. |

**11/11 PASS** con ASan, UBSan y render de host. La prueba de actualización comprobó tanto el rechazo de la huella incorrecta como la conservación del archivo instalado tras las pruebas negativas. [Log de CTest](../build/install-compat-evidence/launcher-ctest.log) · [Casos de Installation Manager](../tests/install.cpp) · [Rechazo de huella incorrecta](../tests/update.cpp#L566)

## Nintendo Switch

Se usaron dos directorios de pruebas separados de la instalación principal para los NRO y sus perfiles. Ambos compartieron los datos del disco en solo lectura. El NRO alternativo es una compilación de GH3-NS archivada durante la validación del hotfix de render, copiada sin cambios y releída desde la microSD. Su NACP es `0.7.0-bcb483d`. Su huella `85df238472d7ab910a05e230399bfb9d5ec658238c52396c2c8a3e5389243d57` nunca estuvo en el catálogo del Launcher. La copia oficial de referencia es GH3-NS 0.7.1, `be63761bf34dfe94ec2746de37f619ace797920f24680c0ec27ba6ec3f9f2f8a`. [Procedencia de la compilación alternativa](../../gh3-ns/out/runs/menu-rendering/CIERRE-MENU-PRINCIPAL-v0.7.1.md) · [Lectura de vuelta](../build/install-compat-evidence/switch-stage.json)

- Ambas mostraron `Ready to play`, su respectiva versión y las dos sensibilidades en Settings. La propia mostró los tres modos. T16C aplicó las cuatro combinaciones de Guitar Tap y reabrió Settings con 50% y 200%. Backup & Restore permitió inspeccionarla. [Instalación oficial](../build/install-compat-evidence/switch-official/installation-status.jpg) · [Instalación propia](../build/install-compat-evidence/switch-local/installation-status.jpg) · [Settings con la compilación propia](../build/install-compat-evidence/switch-local/tap-reopened.jpg) · [Backup & Restore](../build/install-compat-evidence/switch-local/backup-status.jpg)
- La compilación propia arrancó por NextLoad y consiguió 5 884 puntos y una racha de 33 notas en 35 segundos de *Slow Ride* en Easy. Los 65 eventos de entrada de T16C durante ese tramo solo usaron botones de traste. La partida usó una compilación del Launcher que difiere del candidato final únicamente en la puntuación de dos mensajes de espera. [Captura de la partida](../build/install-compat-evidence/switch-gameplay/song-score.jpg) · [Eventos T16C](../build/install-compat-evidence/switch-gameplay/frets-delivered.json)
- El runtime arrancó con los valores de sensibilidad 0.50 y 2.00 que se habían aplicado. Tras el ensayo, los 17 archivos protegidos de la instalación principal coincidieron con las huellas previas. Se retiraron los parámetros temporales de captura de audio del TOML del directorio aislado. [Log del runtime](../build/install-compat-evidence/switch-readback/runtime-input.log) · [Lectura del TOML e integridad posterior](../build/install-compat-evidence/switch-readback/results.json)
- El candidato final volvió a mostrar el mismo estado y los mismos controles con los dos NRO. Con la compilación propia conservó Guitar Tap y las sensibilidades de 50% y 200% tras reiniciar el Launcher. Con la versión oficial completó la salida por NextLoad y la consola quedó ejecutando el GH3-NS 0.7.1 de prueba. [Menú con la compilación propia](../build/install-compat-evidence/final-local/main.jpg) · [Settings persistente](../build/install-compat-evidence/final-local/settings.jpg) · [Arranque oficial](../build/install-compat-evidence/final-official/official-runtime-boot.jpg)

## Límites y veredicto

**GO para distribución.** La validación final con Joy-Con desacoplados confirmó el funcionamiento de Whammy y Star Power al 50% y al 200%, la diferencia entre ambas sensibilidades y el comportamiento de Guitar Tap con ambos efectos apagados. [Validación física](SETTINGS_HOTFIX_1_0_2.md#pruebas-en-nintendo-switch)

La revisión exacta del disco y el diseño de los archivos del juego siguen siendo requisitos de compatibilidad. La comprobación de archivos principales es parcial. El contenido ejecutable nuevo puede arrancar con los mismos requisitos, sin registrarlo por huella. Las pruebas en Switch usaron red local para T16C y FTP y no se desconectó Internet en la consola. Los escenarios de metadatos ausentes, versión futura y red de actualizaciones no disponible se cubrieron en host.

El NRO definitivo mantiene la versión 1.0.2. Su SHA-256 es `59c43dd1d3cce47bc8dac9aadd184962f9e7c3bada9c7ec7a00ea67b1cf2af42`. La compilación limpia de publicación coincide byte por byte con el NRO validado en Switch. [NRO](https://github.com/erigold/gh3-ns-launcher/releases/download/v1.0.2/gh3-ns-launcher.nro) · [SHA256SUMS](https://github.com/erigold/gh3-ns-launcher/releases/download/v1.0.2/SHA256SUMS)
