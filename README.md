# Backstreet Billiards Recompiled

Port para PC por **djultra64** · Linux y Windows x86-64 · Edición estadounidense de PS1 `SLUS-00659`.

## Jugar

Extrae el paquete completo en una carpeta con permiso de escritura. En Linux abre
`BackstreetBilliards`. En Windows abre `BackstreetBilliards.exe`. El juego busca el
CHD en la subcarpeta `disc` y usa el OpenBIOS incluido. Conserva la carpeta
`saves` si actualizas una instalación existente.

El juego y los menús del port están en inglés. Abre los ajustes con **F10** o
**Ctrl+L**. Con mando, mantén View o Back en Xbox, Share o Create en PlayStation,
o − en Switch, y pulsa el stick izquierdo. Guarda los cambios con **Apply**.

Para actualizar desde 0.1.0, cierra ambas versiones y guarda una copia de las dos
carpetas de partidas. Conserva las partidas guardadas, que están en los archivos
`saves/card1.mcd` y `saves/card2.mcd`. Los estados instantáneos de 0.1.0 usan otra
configuración del recompilador. Para cargar una partida guardada, usa
**Option → Save Data → Load** dentro del juego.

Por defecto se acelera el arranque hasta que el título acepta **Start**. Para
ver la introducción a velocidad original, define la variable de entorno
`BB_FULL_INTRO=1` antes de abrir el juego. Las partidas recuperadas y los
turnos conservan su velocidad normal.

## Imagen y movimiento

- Desde 0.2.0, un motor 3D propio de OpenGL dibuja la partida. Obtiene los modelos
  antes de la proyección de PS1 y utiliza las texturas del disco. Dibuja las bolas,
  la mesa, el taco, las sombras y el entorno en perspectiva. La precisión de la
  geometría es independiente de PGXP.
- **Display → View** permite ampliar el campo horizontal en **16:9** o **21:9**.
  En pantallas más estrechas, la vista ultrapanorámica deja márgenes arriba y abajo.
  Los vídeos mantienen sus proporciones.
- El modo **Story** se presenta a la resolución de la pantalla y a todo lo ancho de
  la vista. Las imágenes salen del disco y se amplían al momento. Los textos, los
  recuadros, los comandos y el panel del taco se redibujan, y los avisos muestran
  los botones del dispositivo activo. En 16:9 y 21:9 el mapa enseña más ciudad.
- **Display → Story picture** decide qué ocupa los lados de las imágenes y vídeos
  4:3 del modo historia: **Extended** (por defecto) continúa la propia imagen y
  **Pool hall frame** la enmarca con paneles de sala de billar. Los logotipos y
  vídeos anteriores al título usan siempre la extensión.
- La resolución interna **Automatic** parte de 4× y sigue el alto de la imagen hasta
  un presupuesto de 8.3 millones de píxeles. El ajuste inicial incluye filtrado
  **Enhanced** y **MSAA 4×**. También hay resoluciones fijas de 2× a 12× y cuatro
  filtros. La resolución aumenta el detalle
  de los contornos. El detalle de las texturas depende del material del disco.
- **Match display** sigue el monitor. **120 Hz** y **Unlimited** dibujan muestras
  adicionales de la trayectoria calculada por el juego y de los giros de cámara.
  La GPU determina la tasa efectiva. La lógica, el turno y la potencia conservan
  el reloj original. El motor conserva la posición del juego en los tramos de
  trayectoria que no puede verificar. Las repeticiones y los vídeos conservan
  su cadencia.
- El medidor usa la última muestra de potencia presentada que corresponda al
  jugador y al modo de tiro. Si la muestra caduca o no coincide, se usa la lectura
  original. En **Banking** se marca por separado la potencia confirmada de cada
  jugador humano.

## Controles

| Acción | Teclado | Xbox | PlayStation | Switch |
| --- | --- | --- | --- | --- |
| Confirmar o tirar | Z | A | Cruz | B |
| Cancelar o mover la blanca | X | Y | Triángulo | X |
| Ángulo del taco | C | B | Círculo | A |
| Punto de impacto o cambio de potencia | V | X | Cuadrado | Y |
| Iniciar o pausar | Intro | Menu | Options | + |
| Vista cenital | Tab | View | Share / Create | − |
| Acercar o alejar | Q / E | LB / RB | L1 / R1 | L / R |
| Números de las bolas | 1 | LT | L2 | ZL |
| Cámara libre | 3 | RT | R2 | ZR |

Apunta con las flechas, la cruceta o el stick izquierdo. Mueve el **stick derecho**
para mirar alrededor de la blanca sin desviar el taco. Púlsalo para centrar la
vista. Puedes hacerlo cuando apuntas desde detrás de la blanca y al elegir la
potencia. La cámara del juego retoma el control al iniciar el tiro.

Las indicaciones cambian con el último dispositivo activo. En **Controls** puedes
reasignar las acciones, incluido **Center camera**, y seleccionar manualmente la
familia del mando. Los menús, los avisos y la barra de potencia usan tipografía
escalable. El juego conserva las fotografías y el logotipo del disco.

## Música local

Durante la partida abre **Pause → Music**. Esta entrada ocupa el lugar de
**CD Change**. Recorre la lista con la cruceta o el stick izquierdo. Mantén arriba
o abajo para avanzar más rápido. A izquierda y derecha ajustas el volumen.

| Acción en Music Select | Teclado | Xbox | PlayStation | Switch |
| --- | --- | --- | --- | --- |
| Abrir carpeta o reproducir ahora | Z | A | Cruz | B |
| Regresar | X | Y | Triángulo | X |
| Añadir archivo o carpeta | V | X | Cuadrado | Y |
| Opciones | C | B | Círculo | A |
| Cambiar de pestaña | Q / E | LB / RB | L1 / R1 | L / R |
| Pista anterior o siguiente | 1 / 3 | LT / RT | L2 / R2 | ZL / ZR |
| Reproducir o pausar | Intro | Menu | Options | + |
| Volver directamente a Pause | Tab | View | Share / Create | − |

**Play now** añade el archivo y lo reproduce. **Add to playlist** lo pone en la
cola sin interrumpir la pista actual. **Add folder** pide confirmación antes de
incluir subcarpetas. **Options → Locations** da acceso a otras unidades y
carpetas. Un archivo marcado ya está en la lista.

Al regresar a la mesa se siguen oyendo la lista y los efectos del juego. En
**Playlist**, el botón de añadir pasa a ser **Stop** y restaura la música
del juego. Vaciar la lista conserva los archivos originales.

Se admiten MP3, WAV, FLAC, Ogg Vorbis, AAC, M4A, Opus, WMA y AIFF. Los cuatro
primeros tienen decodificador integrado. El resto usan la copia de FFmpeg en
`tools`. La lista y su volumen duran la sesión.

## Music Assistant

La tercera pestaña de Music Select convierte el juego en un altavoz de
[Music Assistant](https://www.music-assistant.io/) con el protocolo Sendspin.
Le envías música desde el teléfono, la música del juego se apaga y la pantalla
muestra carátula, título, artista, avance y las agujas VU. El juego y el
servidor deben estar en la misma red. Es el juego el que se conecta al
servidor, así que no abre puertos. Viene apagado y apagado no usa la red.

1. Abre **Pause → Music**, ve a **Music Assistant** y elige **Turn on**. Si hay
   varios servidores, elige uno.
2. En Music Assistant entra en **Settings → Players**, busca **Backstreet
   Billiards** e inicia su configuración. Escribe allí el código de seis cifras
   que aparece en el juego. Si el juego muestra **Show pairing code**,
   confírmalo para ver el código.
3. Elige **Backstreet Billiards** como reproductor y manda lo que quieras.

Confirmar o Menu reproduce y pausa, LT y RT cambian de pista y la izquierda y la
derecha ajustan el volumen, que es el mismo que muestra Music Assistant.
**Options** permite elegir servidor, olvidar el emparejamiento o apagarlo. Una
vez emparejado vuelve a conectarse solo al abrir el juego. Solo suena una fuente. Al reproducir un
archivo local el juego sale de lo que esté sonando en Music Assistant (los
demás altavoces de un grupo siguen), y al enviar música desde él la lista local
se pausa. El emparejamiento se guarda en
`music-assistant.keys`, junto a las demás preferencias del port. No compartas
ese archivo.

## Compilar desde el disco

El proyecto usa [PSXRecomp](https://github.com/RetroPortingToolKit/psxrecomp)
y [recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui). El script fija
las revisiones, aplica los parches, recompila el ejecutable de arranque y
`CAROM2.EXE` y enlaza el motor gráfico del port. La compilación inicial
necesita conexión a Internet para descargar dependencias.

Coloca los tres archivos de tu copia en `game/Backstreet Billiards/`.

- `Backstreet Billiards.cue`
- `Backstreet Billiards.bin` con una pista MODE2/2352
- `Backstreet Billiards (USA).chd` para el paquete final

En Linux con Podman, desde la raíz del repositorio, crea el entorno y genera
primero la versión de Linux.

```sh
podman build -t localhost/backstreet-billiards:linux -f scripts/Containerfile.linux scripts
podman run --rm --userns=keep-id --security-opt label=disable \
  -v "$PWD:/bb/project" -e CCACHE_DIR=/bb/project/build/ccache \
  localhost/backstreet-billiards:linux bash -ec '
    python3 scripts/build.py --target linux
    bash scripts/build_audio_tool.sh linux
    python3 scripts/package.py linux --archive
  '
```

Para Windows puedes reutilizar el código generado con el mismo disco y la
misma revisión del proyecto. El entorno de compilación cruzada usa MinGW-w64.

```sh
podman build -t localhost/backstreet-billiards:cross -f scripts/Containerfile.windows scripts
podman run --rm --userns=keep-id --security-opt label=disable \
  -v "$PWD:/bb/project" -e CCACHE_DIR=/bb/project/build/ccache \
  localhost/backstreet-billiards:cross bash -ec '
    python3 scripts/build.py --target windows --reuse-generated
    bash scripts/build_audio_tool.sh windows
    python3 scripts/package.py windows --archive
  '
```

Si cambia el disco, la configuración del recompilador, los puntos de enganche o
las recetas de overlays, vuelve a generar el código. Para proteger las partidas,
el empaquetador rechaza un destino existente. Usa `--out dist/otro-directorio`
para generar una copia independiente.

Los paquetes de `dist/` son privados. Contienen el CHD, gráficos y código
derivado del disco. Git excluye esos paquetes, los datos del juego, las
partidas y el código generado. Los avisos y licencias de los componentes
externos se incluyen en `licenses/` dentro de cada paquete.

Consulta la [elección del toolkit](docs/seleccion-toolkit-ps1.md), la
[validación de la versión](docs/validacion.md) y las notas sobre
[la presentación a alta frecuencia](patches/cadence/README.md).
