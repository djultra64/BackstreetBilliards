# Backstreet Billiards Recompiled

<img src="docs/images/features.jpg" alt="Port nativo no oficial para Windows y Linux, con sus funciones principales">

[English](README.md)

Port para PC por **djultra64** · Linux y Windows x86-64 · Edición estadounidense de PS1 `SLUS-00659`.

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

## Jugar

Necesitas tu copia estadounidense de **Backstreet Billiards** para PlayStation
(`SLUS-00659`). Los paquetes nuevos se entregan sin el disco.

**Con RecompLauncher**, agrega el AppImage de Linux o la carpeta extraída del ZIP
de Windows como compilación local. En **Easy Setup** elige tu CHD o el CUE junto
a su BIN. También se aceptan BIN e ISO. Para conservar el audio XA y los
videos, usa una copia completa de la pista. **Play** abre el juego directamente.
Puedes elegir idioma, modo de ventana, ancho, sincronización vertical y volumen
desde el lanzador. Big Picture inicia en pantalla completa sin cambiar el modo
de ventana guardado.

**En Linux sin lanzador**, da permiso de ejecución al AppImage y ábrelo. La primera vez
aparece una ventana para elegir tu CHD o CUE, y después el juego recuerda el archivo.
También puedes usar `--disc "/ruta/Backstreet Billiards.cue"`. Necesita glibc 2.35 o posterior.
El TAR.GZ contiene los mismos archivos para usarlos desde una carpeta.

**En Windows sin lanzador, o con el TAR.GZ**, extrae el paquete en una carpeta con
permiso de escritura y coloca tu copia en `disc/Backstreet Billiards (USA).chd`.
Abre `BackstreetBilliards.exe` o `BackstreetBilliards`. También puedes usar `--disc`.
Conserva la carpeta `saves` al actualizar.

**Partidas y preferencias.** El juego guarda partidas, `settings.toml`, controles,
mods y registros en una sola carpeta.

| Cómo lo abres | Carpeta |
| --- | --- |
| RecompLauncher | `recompdata/` de esa instalación |
| AppImage sin lanzador | `~/.local/share/djultra64/Backstreet Billiards/` |
| ZIP o TAR.GZ | La del programa. El idioma, la cámara y Music Assistant usan la carpeta de usuario |

La sincronización de partidas excluye las claves de Music Assistant.

**Registros.** Cada sesión crea en `logs/` un archivo con fecha
(`backstreet-billiards-AAAAMMDD-HHMMSS.log`) y un informe `.json` al terminar. Se
conservan las diez últimas sesiones. Si abres el juego desde una terminal,
los mensajes salen en ella. Adjunta ambos archivos al reportar un problema.

**Logros.** El juego es compatible con
[Recomp Achievements](https://github.com/elripalda/RecompAchievements). La
[lista propuesta](src/achievements/README.md) tiene 20 logros y tres tablas de tiempos
del modo Velocidad. Aparecerán en RecompLauncher cuando su equipo apruebe la lista.
Fuera del lanzador esta función no hace nada.

Abre **Opciones** desde el menú principal. **Pantalla** reúne los ajustes de
imagen y movimiento. **Controles** permite cambiar los botones. En **Idioma**,
usa izquierda o derecha para elegir español latino, inglés, portugués de Brasil,
francés, italiano o alemán. El cambio es inmediato y se guarda para el próximo
inicio. La primera vez el juego abre en inglés, sin importar el idioma del sistema.
**Salir del juego**, al final del menú principal, pide confirmación antes de cerrar.

Para actualizar desde 0.1.0, cierra ambas versiones y guarda una copia de las dos
carpetas de partidas. Conserva las partidas guardadas, que están en los archivos
`saves/card1.mcd` y `saves/card2.mcd`. Los estados instantáneos de 0.1.0 usan otra
configuración del recompilador. Para cargar una partida guardada, usa
**Opciones → Partidas → Cargar** dentro del juego.

Por defecto se acelera el arranque hasta que el título acepta **Start**. Para
ver la introducción a velocidad original, define la variable de entorno
`BB_FULL_INTRO=1` antes de abrir el juego. Las partidas recuperadas y los
turnos conservan su velocidad normal.

## Imagen y movimiento

- Desde 0.2.0, un motor 3D propio de OpenGL dibuja la partida. Obtiene los modelos
  antes de la proyección de PS1 y utiliza las texturas del disco. Dibuja las bolas,
  la mesa, el taco, las sombras y el entorno en perspectiva. La precisión de la
  geometría es independiente de PGXP.
- **Pantalla → Vista** permite ampliar el campo horizontal en **16:9** o **21:9**.
  En pantallas más estrechas, la vista ultrapanorámica deja márgenes arriba y abajo.
  Los vídeos mantienen sus proporciones.
- El modo **Historia** se presenta a la resolución de la pantalla y a todo lo ancho de
  la vista. Las imágenes salen del disco y se amplían al momento. Los textos, los
  recuadros, los comandos y el panel del taco se redibujan, y los avisos muestran
  los botones del dispositivo activo. En 16:9 y 21:9 el mapa enseña más ciudad.
  **Start** abre un menú con Pantalla, Controles, Idioma y Salir del juego, y vuelve
  a la misma escena. En las narraciones, **Start** las salta.
- **Pantalla → Imagen de historia** decide qué ocupa los lados de las imágenes y vídeos
  4:3 del modo historia: **Extendida** (por defecto) continúa la propia imagen y
  **Marco del billar** la enmarca con paneles de sala de billar. Los logotipos y
  vídeos anteriores al título usan siempre la extensión.
- La resolución interna **Automática** parte de 4× y sigue el alto de la imagen hasta
  un presupuesto de 8.3 millones de píxeles. El ajuste inicial incluye el filtro
  **Más cercano** y **MSAA 4×**. También hay resoluciones fijas de 2× a 12×.
- **Filtro de texturas** cambia la mesa, la historia y el fondo de los menús al elegir
  **Aplicar**. **Más cercano**, el predeterminado, deja los píxeles cuadrados y **Bilineal** los suaviza.
  **Mejorado** quita el grano del disco y marca los contornos. **Detalle fino** limpia
  los contornos y conserva parte del grano. La resolución aumenta el detalle
  de los contornos. El detalle de las texturas depende del material del disco.
- En **Pantalla → Cuadros por segundo**, **Sincronizar con pantalla** sigue la
  frecuencia del monitor. Este ajuste, **120 Hz** y **Sin límite** dibujan
  posiciones intermedias durante la vuelta inicial alrededor de la mesa, el
  movimiento del taco y la trayectoria de las bolas. El taco y su sombra se
  mueven juntos. En **Tiros de fantasía**, el juego calcula la pose después de
  dibujarla. La interpolación en este modo retrasa la vista y el taco un cuadro
  de simulación (unos 17 ms). **Ritmo original** muestra solo los cuadros de la
  simulación.
  La GPU determina la tasa efectiva. La lógica, el turno y la potencia conservan
  el reloj original. El motor conserva la posición del juego en los tramos de
  trayectoria que no puede verificar. Las repeticiones y los vídeos conservan
  su cadencia.
- El medidor usa la última muestra de potencia presentada que corresponda al
  jugador y al modo de tiro. Si la muestra caduca o no coincide, se usa la lectura
  original. En **Arrime** se marca por separado la potencia confirmada de cada
  jugador humano.

## Controles

| Acción | Teclado | Xbox | PlayStation | Switch |
| --- | --- | --- | --- | --- |
| Confirmar o tirar | Z | A | Cruz | B |
| Cancelar o mover la blanca | X | B | Círculo | A |
| Ángulo del taco | C | Y | Triángulo | X |
| Punto de impacto o cambio de potencia | V | X | Cuadrado | Y |
| Iniciar o pausar | Intro | Menu | Options | + |
| Vista cenital | Tab | View | Share / Create | − |
| Acercar o alejar | Q / E | LB / RB | L1 / R1 | L / R |
| Números de las bolas | 1 | LT | L2 | ZL |
| Cámara libre | 3 | RT | R2 | ZR |

Durante el tiro, el borde inferior muestra qué hace cada botón.

Apunta con las flechas, la cruceta o el stick izquierdo. Mueve el **stick derecho**
para mirar alrededor de la blanca sin desviar el taco. Púlsalo para centrar la
vista. Puedes hacerlo cuando apuntas desde detrás de la blanca y al elegir la
potencia. La cámara del juego retoma el control al iniciar el tiro.

Las indicaciones cambian con el último dispositivo activo. En **Controles** puedes
reasignar las acciones, incluida **Centrar cámara**, y seleccionar manualmente la
familia del mando. Los menús, los avisos y la barra de potencia usan tipografía
escalable. El juego conserva las fotografías y el logotipo del disco.

## Música local

Durante la partida abre **Pausa → Música**. Esta entrada ocupa el lugar de
**CD Change**. Recorre la lista con la cruceta o el stick izquierdo. Mantén arriba
o abajo para avanzar más rápido. A izquierda y derecha ajustas el volumen.

| Acción en Música | Teclado | Xbox | PlayStation | Switch |
| --- | --- | --- | --- | --- |
| Abrir carpeta o reproducir ahora | Z | A | Cruz | B |
| Regresar | X | B | Círculo | A |
| Añadir archivo o carpeta | V | X | Cuadrado | Y |
| Opciones | C | Y | Triángulo | X |
| Cambiar de pestaña | Q / E | LB / RB | L1 / R1 | L / R |
| Pista anterior o siguiente | 1 / 3 | LT / RT | L2 / R2 | ZL / ZR |
| Reproducir o pausar | Intro | Menu | Options | + |
| Volver directamente a Pausa | Tab | View | Share / Create | − |

**Reproducir ahora** añade el archivo y lo reproduce. **Agregar a la lista** lo pone en la
cola sin interrumpir la pista actual. **Agregar carpeta** pide confirmación antes de
incluir subcarpetas. **Opciones → Ubicaciones** da acceso a otras unidades y
carpetas. Un archivo marcado ya está en la lista.

Al regresar a la mesa se siguen oyendo la lista y los efectos del juego. En
**Lista**, el botón de añadir pasa a ser **Detener** y restaura la música
del juego. Vaciar la lista conserva los archivos originales.

Se admiten MP3, WAV, FLAC, Ogg Vorbis, AAC, M4A, Opus, WMA y AIFF. Los cuatro
primeros tienen decodificador integrado. El resto usan la copia de FFmpeg en
`tools`. La lista y su volumen duran la sesión.

## Music Assistant

La tercera pestaña de Música convierte el juego en un altavoz de
[Music Assistant](https://www.music-assistant.io/) con el protocolo Sendspin.
Le envías música desde el teléfono, la música del juego se apaga y la pantalla
muestra carátula, título, artista, avance y las agujas VU. El juego y el
servidor deben estar en la misma red. Es el juego el que se conecta al
servidor, así que no abre puertos. Viene apagado y apagado no usa la red.

1. Abre **Pausa → Música**, ve a **Music Assistant** y elige **Encender**. Si hay
   varios servidores, elige uno.
2. En Music Assistant entra en **Settings → Players**, busca **Backstreet
   Billiards** e inicia su configuración. Escribe allí el código de seis cifras
   que aparece en el juego. Si el juego muestra **Ver código**,
   confírmalo para ver el código.
3. Elige **Backstreet Billiards** como reproductor y manda lo que quieras.

Usa las acciones de reproducción y cambio de pista de la tabla anterior.
Izquierda y derecha ajustan el volumen que muestra Music Assistant.
**Opciones** permite elegir servidor, olvidar el emparejamiento o apagarlo. Una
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

Coloca los dos archivos de tu copia en `game/Backstreet Billiards/`.

- `Backstreet Billiards.cue`
- `Backstreet Billiards.bin` con una pista MODE2/2352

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

El entorno de Linux usa Ubuntu 22.04 para que el juego funcione también en sistemas
con glibc 2.35. El empaquetador crea el AppImage y el TAR.GZ de Linux, o el ZIP de
Windows, con `recomplauncher.json` en la raíz. La primera vez descarga el arranque
oficial de AppImage y comprueba su huella SHA-256. El parámetro opcional `--chd` solo
verifica la imagen local. Los paquetes contienen código
recompilado, sin el disco. Git excluye los paquetes, los datos del juego, las partidas y el
código generado. Los avisos y licencias de los componentes
externos se incluyen en `licenses/` dentro de cada paquete.

Consulta la [elección del toolkit](docs/seleccion-toolkit-ps1.md), la
[validación de la versión](docs/validacion.md) y las notas sobre
[la presentación a alta frecuencia](patches/cadence/README.md).

## Licencia

El código propio usa [PolyForm Noncommercial 1.0.0](LICENSE), la misma licencia de
PSXRecomp. Los componentes de terceros conservan la suya. Proyecto independiente
hecho con ayuda de IA, sin relación con los dueños del juego original.
