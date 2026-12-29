# Cámara y taco entre ticks

Port para PC por djultra64. Las direcciones corresponden a CAROM2.EXE (SLUS-00659).

El juego mueve la cámara, el taco y las bolas 60 veces por segundo y en unidades enteras. El renderizador vuelve a dibujar la mesa en 3D para cada imagen de la pantalla, con la pose que corresponde a su instante. No mezcla imágenes ni adivina el tick siguiente, y no escribe en la memoria del juego.

## Qué hace el juego

La tabla describe una vuelta del bucle de los modos 5, 6 y 11 (`0x8006A688`).

| Paso | Dirección |
| --- | --- |
| Lee los mandos | `0x80020DB8` |
| Lógica: cámara, taco, medidor y bolas | `0x80068FC4` |
| Espera el VBlank | `0x8006EB0C`, con `$ra` = `0x8006A6F8` |
| Matriz de cámara y escena | `0x80073224`, `0x8007AA78` |
| Fin de escena (sello) | `0x800627EC` |

Al entrar en la espera, la lógica del tick siguiente ya ha terminado y el tick sellado aún no se ha mostrado. Su pose final es un dato exacto.

Los modos 9 y 10 (`0x8006C514`) calculan después de la espera. Ahí se dibuja el camino de la pose anterior a la recién sellada, con un tick de retraso en la cámara y el taco. Con el ajuste original no hay retraso.

| Cámara | Dirección |
| --- | --- |
| Ojo y punto de mira, relativos al pivote | `0x800EF880`, `0x800EF88C` (3 × s32) |
| Ajuste del ojo que ya usó la escena | `0x800E1BE8` (3 × s16) |
| Pivote en el mundo | `0x8010CA00` (3 × s32) |
| Cabeceo y giro, 4096 por vuelta | `0x8010CA38`, `0x8010CA3A` (s16) |
| Paso del movimiento propio del juego | `0x800E1CF8`, 0 si no lo hay |
| La escena aún moverá el ojo | `0x800E1AA0` distinto de 0 |

| Taco `i` (0 o 1) | Dirección |
| --- | --- |
| Objeto: posición, inclinación y giro | `0x8015EB40 + 0xD0*i`: `+0x28`, `+0x60`, `+0x62` |
| Contacto lateral y vertical | `0x800E1CA8`, `0x800E1CAC` |
| Retroceso | `0x800E1CB0 + 4*i` |
| Paso del tiro | `0x800E1DD0` |
| Contorno de la sombra | `0x800C6AC4` (4 × SVECTOR) |

La punta está en `bola + Ry(giro) * Rx(inclinación) * (lateral, vertical, -(radio + retroceso))`.

## Uso

1. En el sello, `captureCamera` y `captureCue` leen los controles. Valen solo si dan la matriz sellada bit a bit y la posición del taco con menos de 2 unidades de diferencia. `CameraPath::seal` y `CuePath::seal` devuelven la pose que se dibuja con fracción 0.
2. Al entrar en `0x8006EB0C` con `$ra` = `0x8006A6F8`, `captureNextCamera`, `captureCue` y `ballCentre` leen el tick siguiente. `advance` devuelve la pose de la fracción 1 y si hay movimiento, reposo o corte. El resultado se publica una sola vez por escena, en `Slot::next`.
3. Al dibujar, `between` interpola los controles y `turnedCamera` construye la vista. El taco, su sombra y las bolas sin trayectoria usan la misma fracción. La guía y las bolas fantasma siguen el giro del primer taco.

El motor interpola los parámetros de la cámara y calcula la matriz para cada imagen. La fracción 1 da la misma pose que el tick siguiente con fracción 0. Si una escena se queda más de un tick en pantalla, se mantiene en la fracción 1 y no retrocede.

## Qué se suaviza

El juego corta algunos movimientos. Las siguientes correcciones afectan únicamente a la vista y conservan la pose final del juego.

- **Vuelta de entrada** (`0x800725F8`). Recorre `paso / 6000` de lo que falta en cada uno de sus 270 pasos. Al final los enteros la frenan, queda quieta varios ticks y salta 22 unidades de giro. Se usa la misma curva sin redondeo, con ese resto repartido en toda la vuelta. Se aparta como mucho 35 unidades de la del juego, cerca del final.
- **Otros movimientos propios.** Acaban con un salto de hasta 10 unidades y algunos empiezan moviendo el pivote de golpe. Un salto aislado se recupera con un muelle con amortiguamiento crítico.
- **Ajuste del ojo** (`0x80073224`). Sale de tablas con escalones de hasta 16 unidades. Se calcula en coma flotante.
- **Inclinación del taco.** Al girar, el juego levanta el taco sobre bolas y bandas y lo baja de golpe. Se conserva la velocidad de subida. Al bajar recorre en cada tick el 30 % de lo que falta, y al menos 12 unidades. Nunca queda más bajo que en el juego.
- **Tiro de la máquina.** En su primer tick el retroceso pasa a 19 y vuelve. Se usa la fuerza, como en los ticks vecinos.

## Órbita con el stick derecho

El renderizador integra los dos ejes en tiempo de presentación. Al cambiar de turno,
iniciar un tiro, centrar la cámara o perder el mando, descarta la órbita. El ángulo
de inspección solo cambia la vista. El taco y la guía continúan en la dirección
de tiro que eligió el jugador. No está disponible mientras el juego mueve la cámara.

## Cuándo no hay poses intermedias

- La vista superior y el editor de Trick Shot usan la cámara sellada. El taco sí se interpola.
- Un cambio de más de 128 unidades o 64 de ángulo en un tick es un corte. Durante un movimiento propio del juego los límites son 512 y 128. Para el taco es 64 y para una bola, 256.
- Si `0x800E1AA0` no es cero, el ojo del tick siguiente no se conoce y todo espera a él.
- Las pausas del juego, como la decisión de la máquina o el cálculo previo del tiro, siguen siendo pausas.

## Comprobación

Nine Ball contra la máquina, HTPC, 1920×1080 a 120 Hz. Se registró la pose de cada imagen dibujada con las mismas entradas antes y después del cambio. «Sacudida» es el cambio medio (RMS) de la velocidad en pantalla entre dos imágenes seguidas, en píxeles de 1080p por tick.

| Tramo | Imágenes, antes → ahora | Punto medido | Sacudida, antes → ahora |
| --- | ---: | --- | ---: |
| Vuelta de entrada | 323 → 644 | mesa | 6.80 → 0.93 |
| Bajar el ángulo del taco | 84 → 139 | culata | 6.58 → 2.76 |
| Subir el ángulo del taco | 84 → 134 | culata | 3.05 → 2.12 |
| Tiro y seguimiento | 351 → 398 | mesa | 96.0 → 15.2 |
| Turno de la máquina | 1052 → 1577 | mesa | 5.98 → 0.72 |

- La posición interpolada del taco se aparta menos de 0.05 unidades de la recta hacia el tick siguiente.
- Durante un giro, la imagen de la fracción 1 y la del tick siguiente coinciden con 75 dB de PSNR.
- De los 269 pasos medidos en la vuelta de entrada, 6 no movían la cámara. Ahora es 1. El último salto de la mesa en pantalla baja de 11.7 a 0.25 píxeles.
- A 60 Hz no hay imágenes intermedias. La sacudida de la vuelta de entrada baja de 6.80 a 1.46, y la del turno de la máquina, de 5.32 a 1.38.
- Con las mismas entradas, la memoria principal del juego es idéntica byte a byte en 11 puntos de control, con un tiro completo incluido.
