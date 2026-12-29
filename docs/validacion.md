# Validación de Backstreet Billiards 0.5.5

Actualizado el 29 de diciembre de 2026 · Port para PC por djultra64

## Inicio desde RecompLauncher en 0.5.5

El AppImage incluye `BackstreetBilliards` en la raíz, un enlace a `AppRun`. RecompLauncher lo
busca con el nombre de su perfil. Se desempaquetó y se inició por ese enlace en Linux: el juego
arrancó y escribió sus datos en la carpeta del lanzador. No se probó dentro de RecompLauncher.

## Windows nativo en 0.5.4

El ZIP se abrió en Windows 11 con una RTX 2060. El juego dibujó unos 3400 cuadros en 32
segundos y cerró con código 0. No se miró la imagen ni se jugó una partida.

## Indicaciones de los menús en 0.5.3

Elegir y Atrás aparecen fijos, más chicos y abajo a la derecha. Se revisaron tres momentos
del menú principal y la pantalla de Opciones en una sesión de Linux.

## Filtros, sonidos y botones en 0.5.2

29 de diciembre de 2026, en una sesión de Linux en la HTPC sin mostrar ventanas.

- **Filtros.** Se capturó la misma imagen con los cuatro filtros en el menú, la mesa y la
  historia. Antes, el menú y la historia usaban siempre el mismo realce. Ahora los cuatro
  se distinguen. En la mesa el cambio es discreto porque muchas superficies se dibujan de
  nuevo en alta resolución.
- **Aplicar.** El filtro elegido desde Pantalla se guardó y cambió la imagen al momento.
- **Sonidos.** En Pantalla, mover, cambiar un valor, confirmar y regresar llamaron a la
  rutina de sonido del juego. No se escuchó la salida de audio.
- **Idioma.** Sin idioma guardado y con el sistema en español, el juego abrió en inglés.
- **Regresar con B.** Cambió la asignación inicial. No se probó con un mando físico.

## AppImage, registros y logros en 0.5.0

29 de diciembre de 2026. Las pruebas se hicieron en la HTPC sin mostrar ventanas en su pantalla.

- **AppImage.** Arrancó montado y desempaquetado, con el directorio de trabajo en otra
  carpeta y sin `APPIMAGE`. Las huellas de todos los archivos desempaquetados fueron
  iguales antes y después, y todo lo que escribió el juego quedó en la carpeta de datos.
  El ejecutable pide como máximo
  glibc 2.35.
- **Elegir el disco (0.5.1).** La 0.5.0 se cerraba sin avisar si no encontraba el disco.
  Ahora abre una ventana de archivos. Con la de KDE se eligió el CHD y el juego
  llegó al título. Con un Zenity simulado también arrancó, y al abrirlo otra vez no volvió a preguntar.
- **Windows.** El paquete arrancó con Proton 10 hasta entrar al juego. Escribió los
  datos y el registro en una ruta con acentos y no cambió su propia carpeta. No se
  probó en Windows nativo.
- **Registros.** Con 15 registros antiguos y uno reciente, al iniciar quedaron diez sesiones.
- **Logros.** La biblioteca aceptó las 20 reglas y las tres tablas. Se escribieron en la
  memoria los valores que el juego usa en cada caso y cada regla respondió una vez. Una
  derrota no dio el logro de victoria. Con un lanzador simulado el juego se conectó y cargó
  la lista de prueba. Falta ganar cada logro jugando y probar con RecompLauncher.
- El perfil volvió a pasar el esquema oficial.

## Movimiento e idiomas en 0.4.0

En una sesión de diagnóstico de Linux en la HTPC, con ventana de 1280×720,
mesa a 1707×960, MSAA 4× y el ajuste de 120 Hz, se midió el modo Técnica.
El contador del renderizador distinguió las escenas del juego y las vistas
adicionales. Los intervalos de captura empiezan y terminan entre cuadros.

| Tramo | Duración | Cuadros del juego dibujados | Vistas adicionales |
| --- | ---: | ---: | ---: |
| Vuelta inicial de la cámara | 2.205 s | 132 | 132 |
| Movimiento del taco con el medidor de fuerza activo | 2.408 s | 145 | 145 |
| Vista quieta antes de elegir la fuerza | 1.505 s | 91 | 0 |

La [prueba de Bola nueve](../src/native/camera.md) comparó los mismos movimientos
antes y después del cambio a 1080p. La memoria del juego coincidió byte por byte
en once puntos de control, incluido un tiro completo.

En los intervalos de Técnica el motor pudo preparar todas las escenas. Se comprobó
también el cambio de inclinación del taco con mando. Las cifras corresponden
al renderizador en la HTPC. La pantalla de la ROG Ally X queda por medir.

Se recorrieron los seis idiomas desde Opciones y se revisaron los ajustes de
pantalla, los controles, el inicio de Historia, el guardado, el medidor de fuerza,
la pausa y las tres pestañas de Música. Con mandos virtuales de Xbox,
PlayStation y Switch se avanzó en el diálogo con el botón sur y se verificó
que se mostrara A, cruz y B, respectivamente. Back y el clic del stick
izquierdo juntos dejaron el menú principal en su sitio.

En los paquetes de Linux y Windows (este último bajo Wine) se llegó con
teclado a la última fila del menú principal, se confirmó la salida y se
comprobó que el proceso terminara correctamente.

En Windows nativo se probó el arranque de la 0.4.0 en la Maquinita antes
del último ajuste del editor. El juego creó el contexto OpenGL en la RTX 2060,
completó la primera carga en 7.75 s y terminó con código 0. La ventana estuvo
oculta y el audio desactivado. Esta comprobación no mide la fluidez en pantalla.

Se revisaron las 18 lecciones de Demostración en español y las lecciones 2 a 18
en los otros cinco idiomas. Se comprobó en Linux que el editor de Tiros de
fantasía muestra las 16 bolas, las ocho posiciones y el aviso de carga en
español. La validación del catálogo comprueba columnas, claves y botones.
Queda pendiente revisar en contexto cada diálogo de Historia en cada idioma.

## Menú, Cochabamba y RecompLauncher

Se comprobaron las nueve filas del menú principal en español y la posición de
la última fila dentro del trazo negro. En dos vistas del giro de entrada de
Bola nueve en Cochabamba se revisó la ciudad detrás de los dos ventanales.
La vista nueva usa el mismo plano de fondo para ambos y conserva el marco
completo de la ventana derecha.

El perfil pasó el esquema oficial de RecompLauncher con JSON Schema Draft 7.
La pista local coincidió con `game.toml` (456553776 bytes, CRC32 `9c7177e7`).
El TAR.GZ y el ZIP contienen el perfil en la raíz, el programa de la plataforma
y OpenBIOS. Se comprobaron las huellas de ambos archivos y la ausencia de
imágenes del disco, partidas, preferencias y claves de emparejamiento.

En Linux se reprodujeron los argumentos del perfil con un CHD externo, una
ruta con espacios, `APPDIR` asignado y `APPIMAGE` ausente. La primera carga
terminó y se crearon las partidas dentro de `recompdata/saves`. Otra ejecución
sin los argumentos ni las variables del lanzador usó el CHD de `disc/` y
`saves/`. Ambas usaron una ventana oculta y terminaron con código 0.
La integración de Windows se compiló y se inspeccionó en el ZIP. No se probó
en la aplicación RecompLauncher, en Proton ni en Steam Deck.

Las siguientes secciones de arranque, mesa y menús se midieron con la 0.2.0.
Las de Story, Music Assistant y partidas guardadas corresponden a la 0.3.0.

## Arranque

La HTPC compiló primero Linux x86-64 en Ubuntu 24.04 y luego Windows x86-64 con
MinGW-w64. Ambos paquetes se extrajeron en carpetas separadas con sus propios
directorios de partidas, OpenBIOS y el CHD de la edición estadounidense
`SLUS-00659`. La [validación anterior](validacion-0.1.0.md) conserva la comparación
del CHD con la pista BIN original.

En la HTPC con Radeon RX 9070 XT se midieron los siguientes intervalos.
Las mediciones de diagnóstico arrancan desde el inicio del proceso y las de
distribución desde la entrada en `main`. Terminan cuando el título permite
confirmar Start. La lectura de tarjetas después de pulsar Start queda fuera.

| Ejecución desde cero | Tiempo hasta Start |
| --- | ---: |
| Linux de diagnóstico, antes de optimizar | 42.846 s |
| Mismo entorno, sin la lectura completa del CHD al resolver los módulos | 32.362 s |
| Mismo entorno, con la fase inicial acelerada | 5.808 s |
| Paquete Linux final | 4.719 s |
| Paquete Windows final, Wine de Proton 10 sobre Linux | 4.844 s |

Son observaciones individuales. El tiempo depende del procesador, del
almacenamiento y del sistema. El reloj interno de Wine excluye el arranque del
entorno de compatibilidad. La máquina Windows estaba ocupada.
La verificación de Windows de esta versión se limitó a Wine en la HTPC.

Las tres capturas de diagnóstico llegaron al mismo estado del título en el
VBlank 1970, con modo 1, contador 241, animación 7 y brillo 128. En la ejecución
acelerada, después del título transcurrieron 360 VBlanks entre 8.951 y 14.965 s
aproximadamente. Se conserva así el ritmo NTSC. El paquete Linux respondió a
Start con la transición al modo 2. En Windows bajo Wine se observaron también
la pantalla de tarjeta y el menú Mode Select.

La comprobación original de los módulos consumía 10.508 s al descomprimir y
procesar cada sector del disco. Los módulos incluidos son declarativos y no
dependen de esa lectura completa. El SDK ahora aplica su ruta para módulos
independientes del contenido. La comprobación del serial utiliza el BOOT de
`SYSTEM.CNF` y conserva la búsqueda de respaldo si falta la identificación
esperada. El empaquetador sigue verificando el CHD completo.

La [aceleración de arranque](../patches/engine/startup.patch) deja correr el
programa de arranque, el vídeo y la inicialización de `CAROM2.EXE`. Durante
ese intervalo se presenta el rótulo de carga en HD y se descarta la salida
acelerada de audio. El emulador sigue actualizando el procesador de sonido y el
lector. El [detector del título](../src/scenes/scenes.cpp) devuelve el control
al reloj habitual antes de la primera confirmación. También hay una salida al
cargar un estado, al entrar en otro modo o al agotar el límite de 2100 VBlanks.
`BB_FULL_INTRO=1` permite ver la introducción original. Con
`PSX_LAUNCHER_BOOT_TIMING=1` el motor registra la marca
`host:first_load_complete` al abandonar la aceleración.

## Mesa, cámara y potencia

Se compararon en Linux 21 muestras del mismo tiro a la frecuencia original,
a 120 Hz en 16:9 y a 120 Hz en 21:9. Los tres registros de 8736 bytes
coincidieron. Su SHA-256 fue
`6b14ca5185bf08b2088e5d8b12674cb99849054fea4bfbb71cf7c4b48b3c299d`.

Durante un tramo de Trick Shot se contaron 288 presentaciones en 2.402 s,
144 correspondientes a la simulación y 144 adicionales. Esto equivale a unas
119.9 presentaciones por segundo. La cifra describe ese tramo en la HTPC.
Las [muestras de trayectoria](../src/native/trajectory.md) se calculan con
la información del tiro y sus contactos. Si el motor no puede verificar un
tramo, conserva la posición del juego. Las repeticiones usan su propio reloj.

Se observó que la [potencia confirmada](../src/native/gauge.md) coincidió con
el valor presentado en la subida normal (30), la bajada fuerte (56), los dos
jugadores de Banking (28 y 8) y Trick Shot (20). Se revisaron el giro independiente
de la cámara, el centrado con el stick derecho y los glifos del mando activo.

## Menús y música

Las capturas de título, Mode Select, selección de oponente, opciones, tarjetas,
pausa y avisos se compararon con los recursos del disco. El port conserva el
logotipo y las fotografías. La tipografía se genera en la resolución de salida
a partir de fuentes incrustadas. En pantallas no reconocidas se mantiene el
dibujo del juego.

Se usaron mandos SDL virtuales de Xbox, PlayStation y Switch. En Music Select
se comprobó la entrada desde Pause, la selección de archivos y subcarpetas,
la recuperación del cursor, el cambio de pestaña, la adición sin duplicados,
la pausa y el volumen. También se canceló el vaciado de una lista y se volvió
a la misma fila de Pause. Una señal estéreo de prueba mostró niveles distintos
en los dos medidores. Las comprobaciones se hicieron con audio virtual.

## Modo Story

Se compararon con el dibujo original la apertura, el mapa, las escenas con sus
comandos (Look, Talk, Cue, Item, Move y Save), los retratos, las opciones, los
mensajes de guardado, la tienda y el texto previo al jefe. Las
capturas se hicieron a 1920×1080, 2560×1080 y 1440×1080 en la HTPC, con las
dos opciones de **Story picture**. Si una pantalla usa una primitiva que el port
no representa, se mantiene el dibujo del juego. La pantalla Game Over se abrió
escribiendo el modo en la memoria. Las de técnica y Trick Shot superados usan la
misma rutina y no se abrieron. No se recorrió la historia hasta el final.

Con **Pool hall frame** se revisó también 1280×800. El guardado dentro de la
historia se completó con los mensajes que ya no nombran la Memory Card.

## Music Assistant y partidas guardadas

Contra un servidor Sendspin de prueba se comprobaron el descubrimiento, el
emparejamiento, la reconexión, la pista en curso, los controles, el volumen y el
cambio entre fuentes, con audio virtual. No se probó con un servidor real de
Music Assistant, ni el sonido, ni la sincronía con otros altavoces de un grupo.

Se guardó desde la historia y desde **Save Data**, y se cargó la partida tras
reiniciar. Los mensajes de error (datos dañados o falta de espacio) no se
provocaron.

En 0.5.4 se corrigió el reloj de reproducción de la música de Sendspin. Un
programa de prueba, con el servidor de audio pidiendo bloques de 2048 muestras,
midió 544 saltos de más de 5 ms antes del cambio y ninguno después, con un
error máximo de 0.5 ms. La prueba usó silencio y no pasó por Music Assistant.

No se recorrió cada combinación de mesa y modalidad ni se probaron las tres
familias de mando físicas. La frecuencia y la latencia de la pantalla de la
ROG Ally X quedan fuera de estas mediciones.
