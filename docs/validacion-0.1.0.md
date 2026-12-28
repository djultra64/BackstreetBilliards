# Validación de Backstreet Billiards 0.1.0

28 de diciembre de 2026 · Port para PC por djultra64

## Disco y compilación

Se comprobó el CHD del usuario con `chdman` y se comparó su pista extraída
con el BIN original. Ambas pistas coincidieron byte por byte. El disco
corresponde a la edición estadounidense `SLUS-00659`.

| Archivo | SHA-256 |
| --- | --- |
| BIN | `226cc5953454710b12015ab3ffff1989e59ca10282a53dce5c44df23a30a8cc2` |
| CHD | `3d61f512e206657aaa33d986c533ae169707a4829911d740a5fe77b07a43b8a7` |

La HTPC compiló primero Linux con Clang y después Windows con MinGW-w64.
El ejecutable Linux requiere glibc 2.38 o posterior, zlib y OpenGL. El
ejecutable Windows se probó en Windows x64. Ambos usan SDL3 y OpenBIOS.
El motor generó 29 289 variantes de código nativo para `CAROM2.EXE`.
Conserva el intérprete de respaldo. En las repeticiones medidas, el 99,992 %
de las instrucciones del juego se ejecutó como código nativo.

## Imagen y cadencia

La comprobación se centró en una partida de Practice. Se usaron capturas de
la imagen presentada y una repetición de entradas desde el mismo estado de
partida. Las imágenes intermedias se comprobaron por separado de los estados
de la simulación.

- En Linux se comprobó la transición de 16:9 a 21:9 durante la partida.
  La vista de la mesa pasó de 682 a 896 columnas antes del escalado.
  El ángulo vertical y los marcadores conservaron su disposición.
- En la HTPC se revisaron XWayland y Wayland nativo. A 120 Hz con FXAA HQ
  se alternaron imágenes originales e intermedias. Durante el movimiento,
  las bolas cambiaron de posición en las imágenes intermedias. El modo
  sin límite también generó imágenes adicionales.
- En **16:9**, la reproducción a 120 Hz en Linux y Windows coincidió con
  la referencia de Linux a velocidad original en los nueve controles de
  memoria de un tiro de 501 fotogramas.
- En **21:9**, Linux a 120 Hz coincidió con la referencia del mismo formato
  en los 16 controles de un tiro de 909 fotogramas. En Windows hubo
  diferencias de memoria con ambas frecuencias. Para aislarlas se tomaron
  muestras en cada lectura del mando de la repetición, en una compilación
  privada de diagnóstico de cada plataforma.

En esas **909 muestras**, Linux a velocidad original y Windows a 120 Hz
coincidieron en las posiciones físicas y dibujadas de las 16 bolas, la fase,
el turno, el jugador, la bola blanca, el estado del medidor y el contador
de la partida. La comparación cubre 14 544 pares de posiciones por tipo.
La diferencia de memoria completa se limitó, en los 16 puntos de control, a
la dirección de retorno en el bucle de espera (`0x80009118`), una lectura
del temporizador (`0x800EF6B8`) y tres enlaces de las listas gráficas
(`0x801D3414`, `0x801DA684`, `0x801DA6D4`). El muestreo adicional queda
fuera de los ejecutables entregados.

## Mandos e interfaz

En Linux se comprobó la detección de un mando físico identificado como
`Generic X-Box pad`. Para accionar los botones de forma controlada se usaron
mandos virtuales SDL3 de Xbox, PlayStation y Switch. Se verificaron la
acción de potencia, el cambio de dispositivo, el atajo de ajustes y el
regreso al teclado. Con Switch, B confirma y Y cambia la potencia.

La comparación de las capturas de 1280×720 localizó todos los cambios de
la zona del botón en x614–647 e y602–631. Los píxeles de **POWER CHANGE**
coincidieron con los originales. El cuadrado de PlayStation se conservó.
También se revisaron los acentos y la colocación de los avisos en ultrawide.

## Música

En Linux se abrió **Music** desde la fila que ocupaba **CD Change**, se
añadió una carpeta, se reprodujo una pista y se volvió a la misma fila de
pausa. En ambos sistemas el mezclador consumió audio de prueba en MP3, WAV,
FLAC, Ogg Vorbis, AAC, M4A, Opus, WMA y AIFF. Se usó una salida de audio
virtual. Queda pendiente comprobar la mezcla escuchándola en altavoces.

## Alcance

Estas comprobaciones cubren los tiros y equipos indicados. Quedan sin
recorrer todos los escenarios, el modo de trucos y las modalidades con
bolas adicionales. Tampoco se comprobaron manualmente todas las acciones
con mandos físicos de las tres familias. La tasa efectiva de presentación
depende del equipo, la pantalla y la carga de cada escena.
