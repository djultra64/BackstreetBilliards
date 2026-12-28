# Trayectoria de las bolas entre ticks

## Lo que ejecuta el juego

En CAROM2.EXE (SLUS-00659), `0x8006F348` calcula la tirada completa durante el golpe de taco. Cada vuelta llama una vez al paso físico (`0x80047268` → `0x80046B60`) y escribe una fila en `0x8006F05C`. El paso incrementa el contador físico en `0x1F80000C`. Ese contador se usa también en la lista de estadísticas de contacto de `0x8010D880`. La lista mide ticks enteros. El límite de generación es 781 pasos para esta ruta.

La tabla comienza en `0x80119E88`. Cada fila ocupa 352 bytes, con 16 entradas de 22 bytes. El juego escribe X, altura y Z mundiales como s16 en +0/+2/+4, dirección y magnitud de giro en +6/+8, flags en +10, un indicador de retirada en +12, sonido y volumen en +14/+16 y velocidad escalar truncada en +18. La fila conserva el resultado del tick. Los tiempos internos de contacto y las velocidades vectoriales se pierden al escribirla.

En una tirada normal, `0x8006F420` aplica una fila por llamada y avanza el cursor. Copia las posiciones al registro de dibujo `0x8017A860 + bola * 0xD0`, en +0x28/+0x2C/+0x30. `0x800E1DC0` identifica la fila aplicada, `0x800E1A70` apunta a la siguiente y `0x800E1B04` cuenta las filas. Asimismo, el juego puede mantener la última fila y cambiar la cadencia durante una repetición. La ruta de tirada normal tiene un paso físico por tick dibujado. El submuestreo aquí utiliza el tiempo de los contactos que calcula ese paso.

## Captura y evaluación

El registro lógico `0x8017D328 + bola * 0x1C8` usa Q12 en décimas de milímetro. Tiene posición en +0x88, +0x8C, +0x90, candidato del paso en +0x94, +0x98, +0x9C y desplazamiento en +0x78, +0x7C, +0x6C. Esos campos se leen mientras se está calculando la tirada. Al reproducirla ya contienen el estado final.

| Hook, antes de ejecutar la instrucción | Datos |
| --- | --- |
| `0x8006F39C` | Posición anterior al paso y número de fila que se escribirá. La fila cero comienza una captura nueva. |
| `0x80046BD0` | Desplazamiento y candidato del integrador (`0x80045D54`), antes de comprobar bandas. |
| `0x80046C4C` | Candidato después de bandas y aterrizajes. Los caminos `0x8003BD70` y `0x8003DD8C` marcan banda en +0xD0 y guardan su tiempo Q12 en +0xD4. |
| `0x80044E64` | El resolvedor de pares ordena por tiempo Q12 y escribe el punto de contacto. $s1 indica la bola, $s2 apunta al registro. Se leen el tiempo de +0x12C, el punto calculado y el desplazamiento que se guardó en +0x14, +0x18 y +0x1C. |
| `0x8006F3A4` | Resultado lógico del paso, inmediatamente antes de guardar la fila visible. |
| `0x8006F3C0` | Fin del bucle de generación. Habilita la captura cuando llegó la secuencia completa. |

El tramo libre usa la posición inicial y el desplazamiento que escogió el integrador. Para contactos de pares se comprueba el avance Q12 y se conserva el punto alcanzado hasta el fin del tick. En una banda recta el juego fija el eje normal en el plano de contacto del centro de la bola. En el otro eje aplica el cociente Q12 de distancia normal entre desplazamiento normal. Se comprueba ese cálculo contra un segmento de la tabla de bandas y contra el punto que efectivamente quedó al final del tick. La evaluación alcanza ese plano en el instante que indica la componente normal. El tiempo en +0xD4 sirve al invitado para ordenar el contacto. Por ejemplo, el registro `0x800C1F64` de práctica sitúa el centro a 285 décimas de milímetro, exactamente 1167360 en Q12.

Los saltos, las troneras y los contactos que no se pueden comprobar conservan la pose que entregó el invitado para esa bola. También se conserva la pose de sus parejas de choque y de las bolas que, al avanzar, invadirían la posición de una bola retenida. El resto puede avanzar de manera independiente.

`captureTrajectory` entrega por valor el tramo de la fila mostrada `n` hacia `n+1`, grabado cuando el juego ejecutó el integrador para la fila `n+1`. Comprueba que la pose inicial concuerda con la fila `n` y con los centros de dibujo actuales. Se habilita en la fase 8 de los modos 5, 6 y 11, y en los modos 9 y 10 mientras se ejecuta el tiro (`0x800E1C04` distinto de cero). Se excluyen las repeticiones. Los valores 0 y 1 de la fracción conservan la conversión entera del invitado. Dentro del intervalo se conservan las fracciones del centro físico. El render recibe coordenadas del mundo X/Y/Z y puede aplicar su desplazamiento al centro de la bola y de su sombra. La evaluación en render usa únicamente la copia.

El giro libre toma los datos angulares escritos al precalcular el paso, en +6/+8 de su registro. `0x800631DC` prepara la base desde la matriz actual, `0x8006F634` resta la magnitud de giro y `0x80063384` aplica el equivalente de `Ry(dirección) · Rx(-magnitud) · Ry(-dirección)` en aritmética de matriz. `sampleTrajectoryRoll` produce el eje y el ángulo para premultiplicar en coordenadas mundiales. Se usa solo en muestras adicionales de un tramo libre. Las orientaciones de los ticks enteros siguen llegando del invitado, incluida su normalización de matriz.

## Comprobación

`python3 .local/trajectory/check_dumps.py` comprobó 16 volcados de fase 8. Las 160 posiciones de dibujo coincidieron exactamente con la fila aplicada. Las 160 posiciones lógicas finales, convertidas con la fórmula entera observada en `0x8006F05C`, coincidieron con la última fila. Las tres tiradas de 211, 279 y 358 pasos mantuvieron constante la diferencia entre el contador de frame de modo y la fila aplicada en sus volcados. Los registros +12 valían cero en las tiradas analizadas incluso cuando +14/+16 indicaban sonido de contacto. El golpe sin reproducción de `shot1` seguía en fase 5.

La HTPC confirmó los seis hooks con una tirada de 220 pasos. De esos pasos, 215 pasaron la validación inicial. Uno tuvo un estado de bola fuera del alcance del evaluador y cuatro tuvieron contactos de banda cuya posición exacta difería del avance cortado a tiempo Q12. La versión con cálculo por plano y retención por bola se puede comprobar con `trajectoryStatus`. `ball_steps` cuenta las entradas rechazadas durante la generación y `visible_balls` las poses retenidas entre las visibles al capturar escenas. En `0x800627EC` es suficiente copiar el resultado de `captureTrajectory`, usando el mismo estado invitado que la escena. El registro de hooks se hace una vez y la caché se reinicia en el hilo invitado al cargar un estado, reiniciar o desactivar la función.
