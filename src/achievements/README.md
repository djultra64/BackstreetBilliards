# Recomp Achievements

`achievements.cpp` conecta el juego con
[Recomp Achievements](https://github.com/elripalda/RecompAchievements). Lee la RAM del
juego una vez por VBlank. Solo funciona cuando RecompLauncher abre el juego.

`recomp-achievements.json` es la lista propuesta: 20 logros, tres tablas de tiempos y la
línea "Now playing". RecompLauncher la aloja, así que no va en los paquetes. Para publicarla:

1. Reclama el proyecto en <https://recomplauncher.com/dev>.
2. Cambia `game` por el identificador que le asigne el catálogo. El valor actual es provisional.
3. Sube la lista en el [List Builder](https://recomplauncher.com/achievements/make). El
   equipo de RecompLauncher la revisa antes de activarla.

Para probarla sin lanzador:

```sh
RL_ACH_TEST=src/achievements/recomp-achievements.json RL_ACH_TEST_LOG=/tmp/logros.log ./BackstreetBilliards
```

## Memoria del juego

Las direcciones son desplazamientos en la RAM de `SLUS-00659`.

| Dirección | Contenido |
| --- | --- |
| `0e1bd8` | Modo: 5 partida, 7 victoria de Historia, 10 tiros de fantasía, 17 final, 19 los 36 tiros, 20 Técnica completada |
| `0e1c6c` | Etapa de Historia, de 0 a 11. Todas las rutas pasan por 0, por una de 1 a 4, por una de 5 a 7 y por 8 a 11 |
| `0e1aec` | Opción del menú principal. 0 es Historia |
| `0e12b4` | Tipo de juego |
| `0e12b8`, `0e1dc8`, `0e1d90` | Fase (12 es resultado), aviso (12 es victoria del jugador 1) y modo siguiente |
| `0c57ec` | Rival. 0 es una persona |
| `0bdb24` a `0bdb28` | Un bit por tiro de fantasía superado |
| `0e155c`, `0e1da4`, `0e1b34` | Curso de Velocidad, etapas completadas y tiempo total en centésimas |

Cargar una tarjeta de memoria llama a `rl_ach_save_loaded`. Restaurar un estado instantáneo
marca el resto de la sesión como Casual.
