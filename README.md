# Backstreet Billiards Recompiled

Port para PC por **djultra64** · Linux y Windows x86-64 · Edición estadounidense de PS1 `SLUS-00659`.

## Jugar

Extrae el paquete completo en una carpeta con permiso de escritura. En Linux abre
`BackstreetBilliards`. En Windows abre `BackstreetBilliards.exe`. El juego busca el
CHD en la subcarpeta `disc` y usa el OpenBIOS incluido. Conserva la carpeta
`saves` si actualizas una instalación existente.

Abre los ajustes con **F10** o **Ctrl+L**. Con mando, mantén View o Back en Xbox,
Share o Create en PlayStation, o − en Switch, y pulsa el stick izquierdo.
Para usar los ajustes, el explorador y los avisos del port en español, elige
**Menu language → Español → Apply**. Los textos originales del disco siguen en inglés.

## Imagen y movimiento

- La mesa amplía el campo de visión en **16:9** o **21:9**. Al elegir ultrawide
  en una pantalla más estrecha aparecen franjas arriba y abajo. Los vídeos
  y los menús dibujados del disco mantienen sus proporciones.
- El juego arranca con PGXP, corrección de perspectiva, resolución interna
  4×, filtro bilineal, mipmaps, anisotrópico 16× y FXAA HQ. Puedes elegir
  desde 2× hasta 12× y probar bilineal estable o xBR. El aumento de resolución
  mejora los bordes de la geometría. El detalle de las texturas sigue limitado
  por las imágenes del disco.
- La opción predeterminada sigue la frecuencia del monitor. **120 Hz** y
  **Sin límite** vuelven a dibujar la mesa entre dos estados consecutivos del
  juego. El reloj de la simulación continúa a la cadencia NTSC original.
  Los cortes, los menús y los vídeos conservan su cadencia. El rendimiento
  depende de la GPU y de la resolución interna.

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

Apunta con las flechas, la cruceta o el stick izquierdo. **Controles** permite
reasignar cada acción y elegir la familia del mando si falla la detección.
Las indicaciones siguen el último dispositivo activo. Junto a **POWER CHANGE**
solo cambia el icono. Si una tecla es demasiado larga, su nombre aparece debajo
de la mesa. Los avisos usan letras extraídas del marcador durante la compilación
y caracteres adaptados al mismo estilo.

## Música local

Durante la partida abre **Pause → Music**. Esta entrada ocupa el lugar de
**CD Change**. Añade archivos o una carpeta y elige una pista en la lista de
reproducción. Al volver a la mesa se siguen oyendo la lista y los efectos
del juego. Detén la lista para recuperar la música original.

Se admiten MP3, WAV, FLAC, Ogg Vorbis, AAC, M4A, Opus, WMA y AIFF. Los cuatro
primeros tienen decodificador integrado. El resto usan la copia de FFmpeg en
`tools`. La lista y su volumen duran la sesión.

## Compilar desde el disco

El proyecto usa [PSXRecomp](https://github.com/RetroPortingToolKit/psxrecomp)
y [recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui). El script fija
las revisiones, aplica los parches, recompila el ejecutable de arranque y
`CAROM2.EXE` y genera la tipografía desde el disco. La compilación inicial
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
[la fuente de la mesa](src/scenes/HUD_FONT.md).
