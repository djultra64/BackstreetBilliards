# Backstreet Billiards 0.1.0 test record

December 28, 2026 · PC port by djultra64

## Disc and build

The CHD was checked with `chdman` and its extracted track was compared with the original BIN. Both
tracks matched byte for byte. The disc is the USA release, `SLUS-00659`.

| File | SHA-256 |
| --- | --- |
| BIN | `226cc5953454710b12015ab3ffff1989e59ca10282a53dce5c44df23a30a8cc2` |
| CHD | `3d61f512e206657aaa33d986c533ae169707a4829911d740a5fe77b07a43b8a7` |

The Linux test PC first built Linux with Clang and then Windows with MinGW-w64. The Linux executable
needs glibc 2.38 or newer, zlib and OpenGL. The Windows executable was tested on Windows x64. Both
use SDL3 and OpenBIOS. The engine generated 29,289 native code variants for `CAROM2.EXE` and keeps
the fallback interpreter. In the measured replays, 99.992% of the game's instructions ran as native
code.

## Picture and frame pacing

The check focused on a Practice game. It used captures of the presented picture and a replay of
inputs from the same game state. In-between frames were checked separately from the simulation
states.

- On Linux, the switch from 16:9 to 21:9 was checked during a game. The table view went from 682 to
  896 columns before scaling. The vertical angle and the scoreboards kept their layout.
- XWayland and native Wayland were reviewed on the Linux test PC. At 120 Hz with FXAA HQ, original
  and in-between frames alternated. While moving, the balls changed position in the in-between
  frames. Uncapped mode also generated extra frames.
- In **16:9**, playback at 120 Hz on Linux and Windows matched the Linux reference at original speed
  at all nine memory checkpoints of a 501-frame shot.
- In **21:9**, Linux at 120 Hz matched the reference in the same format at all 16 checkpoints of a
  909-frame shot. On Windows, memory differed at both rates. To isolate the differences, samples
  were taken at each controller read of the replay, in a private diagnostic build for each platform.

In those **909 samples**, Linux at original speed and Windows at 120 Hz matched in the physical and
drawn positions of the 16 balls, the phase, the turn, the player, the cue ball, the state of the
meter and the game counter. The comparison covers 14,544 pairs of positions of each kind. At the 16
checkpoints, the full memory difference was limited to the return address in the wait loop
(`0x80009118`), a timer read (`0x800EF6B8`) and three links in the graphics lists (`0x801D3414`,
`0x801DA684`, `0x801DA6D4`). The extra sampling is not in the released executables.

## Controllers and interface

On Linux, a physical controller identified as `Generic X-Box pad` was detected. Virtual SDL3
controllers for Xbox, PlayStation and Switch were used to press buttons in a controlled way. The
power action, switching devices, the settings shortcut and returning to the keyboard were verified.
On Switch, B confirms and Y changes the power.

Comparing the 1280×720 captures placed all changes in the button area at x614–647 and y602–631. The
pixels of **POWER CHANGE** matched the originals. The PlayStation square was kept. Accented letters
and the position of the notices in ultrawide were also reviewed.

## Music

On Linux, **Music** was opened from the row that held **CD Change**, a folder was added, a track was
played, and closing it returned to the same pause row. On both systems the mixer consumed test audio
in MP3, WAV, FLAC, Ogg Vorbis, AAC, M4A, Opus, WMA and AIFF. A virtual audio output was used.
Listening to the mix on speakers is still to be done.

## Scope

These checks cover the shots and computers listed. Not all venues, the trick shot mode or the game
types with additional balls were covered. Not every action was checked by hand with physical
controllers from the three families. The actual presentation rate depends on the computer, the
display and the load of each scene.
