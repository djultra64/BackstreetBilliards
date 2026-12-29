> This project was created with AI assistance. If that's not your cup of tea, feel free to move along.

# Backstreet Billiards Recompiled

<img src="docs/images/features.jpg" alt="Backstreet Billiards, unofficial native PC port for Windows and Linux. Features: true 3D tables, up to 4K, 16:9 and 21:9, six languages, high frame rates, texture filters, wide story mode, free look, controller prompts, your own music, Music Assistant and RecompLauncher.">

[Español](README.es.md)

An unofficial native PC port of **Backstreet Billiards** for PlayStation (USA, `SLUS-00659`), by **djultra64**. It uses static recompilation with [PSXRecomp](https://github.com/RetroPortingToolKit/psxrecomp) and its own OpenGL 3D renderer. Linux and Windows, x86-64.

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

> **Bring your own disc.** You need your own copy of the USA release. No disc image, game artwork, music or video is included.

## Features

- Tables, balls and cues drawn in real 3D perspective, in 16:9 or 21:9, at 2× to 12× internal resolution with optional MSAA.
- Extra frames between the game's own at 120 Hz, at your display's rate or uncapped. Shot timing stays original.
- Four texture filters: Nearest (default), Bilinear, Fine detail and Enhanced.
- Story mode across the full width of the screen, with redrawn text.
- English, Latin American Spanish, Brazilian Portuguese, French, Italian and German.
- Prompts that follow the last device you used: keyboard, Xbox, PlayStation or Switch. Actions can be remapped.
- Look around the cue ball with the right stick without moving your aim.
- Your own music during a match, from local files or [Music Assistant](https://www.music-assistant.io/).

## Download and play

Get the package for your system from [Releases](https://github.com/djultra64/BackstreetBilliards/releases/latest). `SHA256SUMS` lists the checksums. CHD, CUE with its BIN, BIN and ISO images are accepted. Use a full disc dump to keep the voices, music and movies.

| Package | How to start |
| --- | --- |
| RecompLauncher | Choose your disc in **Easy Setup**, then press **Play** |
| Linux AppImage | Make it executable and open it. It asks for your disc the first time |
| Linux TAR.GZ | Extract it, put your disc at `disc/Backstreet Billiards (USA).chd` and run `BackstreetBilliards` |
| Windows ZIP | Extract it, put your disc at `disc/Backstreet Billiards (USA).chd` and open `BackstreetBilliards.exe` |

You can also pass any disc with `--disc "path"`. On Linux the game needs glibc 2.35 or newer, the version in Ubuntu 22.04. Both systems need OpenGL 3.3. Use folders you can write to.

### Controls

| Action | Keyboard | Xbox | PlayStation | Switch |
| --- | --- | --- | --- | --- |
| Confirm or shoot | Z | A | Cross | B |
| Cancel or place the cue ball | X | B | Circle | A |
| Cue angle | C | Y | Triangle | X |
| Cue contact or power mode | V | X | Square | Y |
| Start or pause | Enter | Menu | Options | + |
| Overhead view | Tab | View | Share / Create | − |
| Zoom | Q / E | LB / RB | L1 / R1 | L / R |
| Ball numbers | 1 | LT | L2 | ZL |
| Free camera | 3 | RT | R2 | ZR |

Aim with the arrow keys, D-pad or left stick. In story mode, Start opens the options. The [player guide](scripts/play-en.txt) covers settings, music and Music Assistant pairing.

### Saves and logs

| How you play | Where your data is |
| --- | --- |
| RecompLauncher | `recompdata/` in that installation |
| AppImage | `~/.local/share/djultra64/Backstreet Billiards/` |
| ZIP or TAR.GZ | The game folder. Language, camera and Music Assistant settings use your user folder |

Keep `saves/` when you update by hand. If you [report a problem](https://github.com/djultra64/BackstreetBilliards/issues), attach the newest `.log` and `.json` from `logs/`. Never share `music-assistant.keys`.

## Status

Playable and still in development. The full story has not been played from start to finish, and physical controllers have not been tested across all three families. Achievements are built in, but they need approval from the RecompLauncher team before they appear.

## Build it yourself

You need your own disc as a CUE and a single-track MODE2/2352 BIN, in `game/Backstreet Billiards/`, and Podman. The scripts pin the toolkit versions, apply the [patches](patches) and generate the code from your disc.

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

For Windows, use `scripts/Containerfile.windows` and replace `linux` with `windows` in the three commands. Technical notes are in Spanish: [full guide](README.es.md), [toolkit choice](docs/seleccion-toolkit-ps1.md) and [test records](docs/validacion.md).

## License and credits

Original port code is licensed under [PolyForm Noncommercial 1.0.0](LICENSE), the same license as PSXRecomp, which this port builds on under its [additional permissions](https://github.com/RetroPortingToolKit/psxrecomp/blob/229ab6d9ba693bf2f021b5cdce28e8b18abe57a7/PERMISSIONS.md). Third-party components keep their own licenses, included in `licenses/` in every package.

Thanks to [PSXRecomp](https://github.com/RetroPortingToolKit/psxrecomp), [recomp-ui](https://github.com/RetroPortingToolKit/recomp-ui), [Recomp Achievements](https://github.com/elripalda/RecompAchievements), SDL, Dear ImGui, libchdr, FFmpeg and miniaudio.

Independent fan project, free of charge. Not affiliated with or endorsed by the owners of the original game or by Sony. All trademarks belong to their owners.
