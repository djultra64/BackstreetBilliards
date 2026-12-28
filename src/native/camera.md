# Giro de la cámara dentro del tick

Crédito: djultra64. Direcciones de CAROM2.EXE (SLUS-00659).

## Qué hace el juego

En los modos 5, 6 y 11 (`0x8006A688`), cada vuelta sigue este orden:

| Paso | Dirección |
| --- | --- |
| Lee los mandos | `0x80020DB8` |
| Lógica: suma el paso del mando al giro y al cabeceo, y gira el taco | `0x80068FC4` |
| Espera el VBlank | `0x8006EB0C`, con `$ra` = `0x8006A6F8` |
| Matriz de cámara y escena | `0x80073224`, `0x8007AA78` |
| Fin de escena (sello) | `0x800627EC` |

Al entrar en la espera, la lógica ya ha leído el mando y ha sumado su paso angular. El tick sellado aún no ha terminado de mostrarse. No hace falta suponer ninguna pulsación.

| Dato | Dirección |
| --- | --- |
| Ojo y punto de mira, relativos al pivote | `0x800EF880`, `0x800EF88C` (3 × s32) |
| Ajuste del ojo que ya usó la escena | `0x800E1BE8` (3 × s16) |
| Pivote en el mundo | `0x8010CA00` (3 × s32) |
| Cabeceo y giro, 4096 por vuelta | `0x8010CA38`, `0x8010CA3A` (s16) |
| Giro del taco dibujado | `0x8015EBA2` (s16) |
| Movimiento de cámara en curso | `0x800E1CF8` distinto de 0 |

El paso máximo es 30 por tick. Un botón mantenido sube hasta 60 (`0x800E12C6`) y el juego usa la mitad. El giro de la máquina tiene el mismo límite (`0x80066918`).

## Uso

1. En `0x800627EC`, `captureCamera(scene.camera, pose)`. Borra también el paso anterior.
2. Al entrar en `0x8006EB0C` con `$ra` = `0x8006A6F8`, y si el sello de esa vuelta dio una pose, `captureTurn(pose, turn)`.
3. Al dibujar, `turnedCamera(sealed, pose, turn, fraction, aim)`. Sin paso, usa `CameraTurn{}`: da la cámara del tick en coma flotante.

Si `captureCamera` devuelve false, se dibuja la cámara sellada.

El ángulo es `ángulo del tick + paso * fracción`. La vista se construye con él en coma flotante. Ojo, mira, pivote y proyección no cambian. No se mezclan matrices, posiciones ni restos de redondeo. Fracción 1 da la misma cámara que el tick siguiente con fracción 0.

`aim` gira en el mundo, alrededor de la bola blanca, lo que acompaña a la cámara: taco, sombra y guía. En la cámara libre el taco no gira y `aim` es la identidad. El punto donde termina la guía depende de un choque y solo se conoce en los ticks enteros.

## Órbita con el stick derecho

El renderizador integra los dos ejes en tiempo de presentación. Al cambiar de turno,
iniciar un tiro, centrar la cámara o perder el mando, descarta la órbita. El ángulo
de inspección solo cambia la vista. El taco y la guía continúan en la dirección
de tiro que eligió el jugador. En Trick Shot se puede girar alrededor de una
vista válida aunque el bucle de ese modo no entregue el giro anticipado de la mira.

## Cuándo se usa la cámara del juego

- Seguimiento de la tirada, vuelta al apuntado y cualquier movimiento propio del juego.
- Vista superior y editor de Trick Shot (modo 9).
- Controles que no dan la matriz sellada bit a bit.

El giro no avanza entre ticks si también cambian el ojo, la mira o el pivote, si `0x800E1AA0` no es cero o si el paso pasa de 30.

La cámara sin redondeo se aparta de la matriz del juego hasta unos 2 píxeles de 512×240. Esa diferencia aparece una vez al pasar de una a otra.

## Comprobación

El código original de la cámara se ejecutó en un intérprete privado sobre las capturas. Generó giros y cabeceos de 1 a 40 unidades por tick, con y sin ajuste del ojo, y las transiciones.

- El módulo reconoce bit a bit las 2020 poses sin movimiento propio y rechaza las 205 de transición.
- En los 1595 giros de hasta 30 unidades, fracción 1 y el tick siguiente coinciden con menos de 1e-11 píxeles de diferencia. Los de 40 se rechazan.
- `aim` deja quieto en pantalla lo que gira con la cámara, con el mismo margen.
- De las 45 capturas con cámara de mesa, reconoce las 29 quietas y deja con la cámara del juego las 16 en movimiento.

Falta verlo en el juego en marcha. Ninguna captura contiene un giro en curso, y tampoco hay de los modos 6 y 11.
