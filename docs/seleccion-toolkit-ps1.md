# Backstreet Billiards · Elección del toolkit de PS1

28 de diciembre de 2026 · Evaluación técnica de djultra64

**Elegimos [PSXRecomp de RetroPortingToolKit](https://github.com/RetroPortingToolKit/psxrecomp/tree/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7) con [recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui/tree/809838c623b526032a841ad6513312cf32e4c4ed) y OpenGL para este port.** La prioridad es que las bandas se mantengan estables al mover la cámara, las bolas conserven su forma y el tiro llegue al lugar indicado por la guía.

## Qué ofrece cada opción

| Herramienta | Evidencia y decisión |
| --- | --- |
| [PSXRecomp](https://github.com/RetroPortingToolKit/psxrecomp/blob/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7/README.md#status) | Integra PGXP, soporte panorámico, OpenBIOS, tarjetas de memoria y herramientas para varios juegos. El [modelo de ejecución](https://github.com/RetroPortingToolKit/psxrecomp/blob/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7/docs/EXECUTION_MODEL.md) recompila el programa principal a C, compila y guarda en caché código cargado durante la partida y conserva un intérprete de respaldo. Está en beta. |
| [RecompOne](https://github.com/BlackLabelHQ/RecompOne) | Segunda opción. Usa C# y .NET 10 con [licencia MIT](https://github.com/BlackLabelHQ/RecompOne/blob/master/LICENSE). [MediEvil](https://github.com/BlackLabelHQ/MediEvilRecomp/releases) demuestra PGXP y panorámico. Sus autores [documentan trabajo propio de adaptación](https://github.com/BlackLabelHQ/MediEvilRecomp#how-was-this-made). Preferimos las funciones compartidas y verificables de PSXRecomp para arrancar. |
| [PS1Recomp](https://github.com/PS1Recomp/ps1-recomp/blob/49c4a5164149a0b0eeaf1299f7cffa56d5ee1df1/README.md#status) | Su analizador de PsyQ y sus repeticiones deterministas son útiles. Declara un juego validado, *Crash Bandicoot*, y decodificación de vídeo MDEC incompleta. El [proyecto homónimo de nihirunoherr](https://github.com/nihirunoherr/PS1Recomp) se describe como prueba de concepto. |
| [ps-recomp](https://github.com/plaught-armor/ps-recomp/blob/main/docs/games.md) | Su lista de PS1 documenta un port de *Breath of Fire IV* y la introducción de *Metal Gear Solid*. Menos evidencia para nuestro objetivo gráfico. |
| [PsyCross](https://github.com/OpenDriver2/PsyCross) y [OpenPETE](https://github.com/tyscorp/openpete) | PsyCross ofrece PGXP-Z para proyectos con código compatible con Psy-Q. OpenPETE tiene un renderizador hecho para la trilogía *Spyro*. Son referencias útiles si en el futuro se sustituye el renderizado. |

La elección presupone distribución gratuita. PSXRecomp usa [PolyForm Noncommercial 1.0.0](https://github.com/RetroPortingToolKit/psxrecomp/blob/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7/LICENSE) con [permisos adicionales](https://github.com/RetroPortingToolKit/psxrecomp/blob/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7/PERMISSIONS.md) que excluyen cobrar por acceso, contenido o acceso anticipado. Si se necesita una licencia permisiva para el framework, reconsiderar RecompOne. Los recursos del juego quedan fuera de estas licencias.

## Evaluación inicial

Se compiló el recompilador de PSXRecomp [`229ab6d`](https://github.com/RetroPortingToolKit/psxrecomp/commit/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7) en Linux x86-64 con GCC 16.2 y CMake 3.31.6. Se revisó la documentación de recomp-ui [`809838c`](https://github.com/RetroPortingToolKit/recomp-ui/commit/809838c623b526032a841ad6513312cf32e4c4ed). El script de compilación fija ambas revisiones.

- **Pasaron las 39 pruebas seleccionadas.** Siete cubren la generación de código, PGXP y el descarte de objetos en los bordes. Las otras 32 cubren proyección 3D, precisión, interfaz, fondos y resolución. Las 32 se compilaron por separado y se ejecutaron sin ventana, añadiendo el enlace explícito con `libm` en dos pruebas. Para ejecutar `pgxp_baseline_products` se facilitaron `libc.a` y `libm.a` en un directorio temporal. Así, la prueba reconoció las funciones estándar de C y matemáticas sin modificar el framework.
- En una **prueba adicional de un vértice**, la coordenada entera pasó por 5 posiciones y PGXP conservó las 17 muestras separadas por ¼ de píxel. El estado del procesador de geometría (GTE) visible para el juego coincidió en todas. La medición termina antes de dibujar. En la partida, el beneficio dependerá de cuántos vértices puedan rastrearse desde su proyección.
- Las alternativas se compararon a partir de sus documentos y ports publicados. Las pruebas con el disco de Backstreet Billiards se hicieron con PSXRecomp.

<details>
<summary>Cómo se midió el movimiento subpíxel</summary>

Se usó el [entorno de pruebas del GTE](https://github.com/RetroPortingToolKit/psxrecomp/blob/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7/runtime/tests/test_gte_register_access.cpp) con rotación identidad, centro (160, 120), distancia focal 256 y profundidad 1024. Para cada X de 0 a 16 se ejecutó `gte_rtps` con y sin corrección. Se comparó el estado completo de `GTEState`, se guardó la proyección del registro 14 mediante `gte_precision_store_word` y se leyó con `pgxp_get_precise_vertex`, sin recurrir a la caché por posición. Todas las lecturas devolvieron `PGXP_SRC_DATAFLOW`. En el paso 7, por ejemplo, el juego recibió X = 161 y el renderizador pudo obtener X = 161.75.

</details>

## Decisión para Backstreet Billiards

En la edición estadounidense `SLUS-00659`, el ejecutable inicial deja el control a
`CAROM2.EXE`. El proyecto identifica ese segundo programa y genera su código de
antemano. Queda disponible el intérprete de respaldo del motor. El arranque usa
OpenBIOS y el CHD del usuario.

La primera versión empleó [PGXP y perspectiva de texturas](https://github.com/RetroPortingToolKit/psxrecomp/blob/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7/docs/ENHANCEMENTS.md).
Desde 0.2.0, el motor propio del port obtiene la geometría en coordenadas 3D antes
de proyectarla. PSXRecomp mantiene el reloj, la lógica del juego y la lectura de
los datos originales. Se ofrecen las vistas 16:9 y 21:9. La
[presentación de alta frecuencia](../patches/cadence/README.md) utiliza las
trayectorias calculadas por el juego y una cámara renderizada en tiempo real.

La [validación con el disco](validacion.md) recoge los resultados de Linux y
Windows y los límites de las comprobaciones.
