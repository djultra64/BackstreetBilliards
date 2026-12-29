# Scene detection

Reports which controls the game accepts right now, and from which seat. It only reads
guest memory.

## Who uses it

- **Table drawn by the port.** `src/native/game.cpp` calls `readScene()` when a table is
  finished (`0x800627EC`) and stores the result with that scene. The HUD gets it when
  the scene is drawn, so the prompts always match the picture.
- **Everything else.** `bb_port_vblank()` in `src/port/bridge.cpp` calls
  `SceneDetector::update()` once per guest VBlank and publishes the result with
  `billiards::input::publishGameplayPrompts`. The input layer attaches it to the
  original picture on display. Tables get this only in mode 5.

`SceneDetector` returns a new scene on its second consecutive reading, so there is one
Hidden VBlank between two scenes. Hidden is immediate. `readScene()` has no such delay.
`clearScenePrompts()` clears the detector when the menu attaches. A state load also calls `bb_scene_reset()` to end accelerated startup.

Add `src/scenes/scenes.cpp` to the game target. It needs the SDK's `runtime/include`
directory for `psx_memory.h`, and no guest patch.

`BallPlacement` is reported only while Triangle is held, because the D-pad aims
otherwise. `cueBallInHand` is set during `Aim` when holding Triangle would work.
Use it to show the "hold to place" hint in advance.

## The HUD

`src/port/menu.cpp` picks the first of these that applies, while its own menu is closed:

1. `drawGameHud()`, over a table drawn by the port.
2. `drawFrontend()`, for the title and the menus redrawn by the port.
3. `drawGameplayPrompts()`, over the original picture. It replaces only the button
   symbols and adds a small row of prompts.

`drawGameHud()` uses the embedded Bree Serif, Risque and Lato faces. It
draws names, notices, timers, the target ball, the power gauge, the cue adjustment
panel, dialogs and prompts. Labels use the current language. Coordinates are for a height
of 720 and scale with the window.

`readTableUI()` removes an element from the copied foreground only after recognising it in
the game's own drawing list. Anything else stays on screen as the original. See [Power gauge](../native/gauge.md) for the
bar and how a press takes the power on screen. The letters of the disc are described in
[Table lettering](HUD_FONT.md). The port's HUD does not use them.

## Table modes

| Mode | What it is | Prompts | Orbit | Dialogs | Smooth ball movement | Confirm on screen power |
| --- | --- | --- | --- | --- | --- | --- |
| 5 | Matches, practice, speed, technical | yes | yes | yes | yes | yes |
| 6 | Attract demo, CPU against CPU | no | no | no | yes | no |
| 9 | Trick shot editor | no | no | no | trying the shot | trying the shot |
| 10 | Trick shot | yes | yes | yes | yes | yes |
| 11 | Guided demo with recorded input | no | no | no | yes | no |

The port draws the table and the gauge in all five.

- Modes 9 and 10 need `0x800E1C04` != 0, except for dialogs. The editor clears it while
  a shot is being set up, and it leaves phase 8 set with no shot running.
- Mode 6 has no human turn. Mode 11 marks its player as human, so reading it as a match
  would show false prompts.
- Mode 9 sets `0x800E1C04` before its window has closed and the turn accepts input, so it
  has no prompts.
- Orbit also needs a camera that `captureCamera()` can match. The editor is excluded.
  Trick Shot supports independent orbit from its sealed view. Its loop builds the
  scene before the wait and does not supply an advance turn.
- Smooth movement stops in replays (`0x800E1A64` != 0), which can hold a row for several
  passes.

## Rules

Addresses belong to `CAROM2.EXE` (SLUS-00659, SHA-256 `a67d5ebd354b0282...`), not
to the boot program `SLUS_006.59`. Values are u32 unless noted. Anything that does
not match is Hidden.

| Scene | Conditions |
| --- | --- |
| All | FNV-1a over words: `0x8001F730..0x8001F77C` = `0x10481A04`, `0x800B3138..0x800B31F0` = `0x789FC719`; `0x800E1BAC` (frames in mode) != 0 |
| PressStart | mode `0x800E1BD8` = 1, `0x800E170C` = 1, `0x800E1700` = 0, fade settled |
| Menu | mode 2, `0x800E17EC` = -1, `0x800E14E0`, `0x800E1814`, `0x800E17F4`, `0x800E1D70` = 0, fade settled |
| Match, all | mode 5, or mode 10 with `0x800E1C04` != 0; replay `0x800E1A64` = 0, iris `0x800E1C40` = 0 |
| Menu (pause) | `0x800E1D60` = 1 or 2, and window `0x800E18F4` open: `0x800E3168 + n * 0x6C` != 0 with +8 = 1 |
| Match, a turn | pause = 0, balls moving `0x1F800000` = 0, `0x800E153C`, `0x800E1CC8`, `0x800E1CCC`, `0x800E1538`, camera move `0x800E1CF8` = 0, player is human |
| FreeCamera | phase `0x800E12B8` = 2, 3 or 4, and `0x800E1D58` != 0 |
| BallPlacement | same phases, `0x800E1B74` != 0, Triangle (`0x10`) held in u16 `0x80172138[pad]` |
| Aim | same phases, neither of the above |
| ShotPower | phase 5, `0x800E1DD0` = 0 (gauge live; later values are the stroke) |
| ShotPower (lag for break) | pause = 0, phase 0, camera moves `0x800E1CF8` and `0x800E1C18` = 0, and a human player `i` (0 or 1) with `0x800E1DD0 + 4 * i` = 0. Notices do not block it |

Fade settled: s16 `0x800E1704` = 128 and s16 `0x800E1706` = 0.

Seat: current player `0x800E1544`; CPU flag `0x800C57E8[player]`; game pad
`0x800B3128[player]`. Pad 0 is seat 0 and pad 4 (port 2) is seat 1. In
the lag, the first player who has yet to confirm gives the seat. The pause menu uses the
pad that opened it, `0x800E1C64`. Title and main menu use `kMenuSeat`.

## What the captures cover

The rules were first checked against 37 labelled captures, all of the matches being
Practice with one player on port 1:

| Result | Captures |
| --- | --- |
| PressStart | `after_intro`, `press_start` |
| Menu | `menu4`, `menu_practice`, `practice1`, `practice2`; `pause` |
| Aim | `practice6`, `ball_in_hand`, `next_aim`, `placement`, `top`, `wide_aim` |
| BallPlacement | `hold_triangle` |
| FreeCamera | `camera`, `camera_pan` |
| ShotPower | `after_cross`, `power1`, `power_change` |
| Hidden | boot and loading, title build-up, card autoload, table fly-in, racking, frozen gauge and stroke, balls moving, turn change |

Later captures were compared with the rules by reading their memory:

- `nBankGauge`: lag, the player can still confirm (ShotPower).
- `nBankMove`, `nBankEnd`: lag, both have confirmed (Hidden).
- `nQuitAsk`, `nQuitOptions`: pause confirmation page (2), opening (Hidden) and open (Menu).
- `speedStart`: speed game, phase 2 (Aim, with the cue ball in hand).
- `trickTable`: mode 10, phase 4, aiming without ball in hand (Aim).
- `trickMoving`: mode 10, phase 8 (Hidden).
- `trickEnd`: mode 10, phase 13, with the Continue / Example / Exit dialog (Hidden).

From code only, not captured:

- Seat 1, and Hidden during normal CPU turns.
- Hidden during replays, notices, trick shot examples and videos.
- Balls moving at `0x1F800000`: scratchpad is not in the RAM captures.

## Always Hidden

- Videos (modes 12, 13, 14, 22) and the attract and how-to-play demos (6, 11).
- The trick shot editor (9), the story map, dialogue, shop and result screens. Their
  controls differ or have no capture.
- Called-ball and choice prompts (phases 6, 7, 10, 11).
- End-of-match dialogs (phase 13). The HUD draws them with their own prompts.
- The original disc player (pause page 3). The Music row below replaces it.
- Multitap pads B to D. A build with a multitap on port 1 must also recheck the
  seat for pad 4.

## Music in the pause menu

`music_menu.cpp` turns Pause > CD Change into Pause > Music, which opens the port's own
music player. The bundled game loads the hook before the pause menu becomes available.

### From the row to the sound

1. The player confirms the row. The hook at `0x8006DCD4` blocks the disc player and
   notes the request. The game plays its usual sound and stays on the same row.
2. At the next guest VBlank, `bb_port_vblank()` gets the request from
   `updateMusicMenu()` and calls `requestMusicBrowser()`.
3. `src/port/menu.cpp` pauses the game, captures input and opens `MusicScreen`.
   The browser uses the current menu action bindings for navigation and prompts.
   Its file and playlist cursors survive subsequent visits. The first visit creates
   the `LocalMusic` player, which lives until shutdown. See [Local music](../audio/README.md).
4. Closing the page resumes the game. Buttons still held are ignored until released.
   Otherwise Triangle would also close the pause menu.
5. At every VBlank, `bb_port_vblank()` copies `isPlaying()` to `bb_local_music_audible`.
   While it is set, the sound mixer fades out the game's own music over 512 samples, and
   fades it back in afterwards. Sound effects and videos are not affected.

The game's music is recognised by its disc sectors, 68219 to 193962, in
`src/port/music_bus.h`. `patches/engine/music-bus.patch` connects it to the mixer.

### Wiring

- `src/scenes/music_menu.cpp` in the game target.
- `"0x8006DCD4"` in `mod_instruction_sites`, in `game.toml`.
- The package `src/scenes/mods/packages/bb.music-menu`, shipped with the other built-in
  packages. The hook runs only while that package is active.
- `resetMusicMenu()` after a reset or a loaded state, from `bb_scene_reset()`.

The site and the package are both needed. If either is missing, the row says Music but
still opens the original disc player.

The Linux navigation check covered Music Select, folder browsing, playback,
switching controller families, adding a folder with duplicate tracks, canceling
a playlist clear and returning to the same pause row.

### How it works

- **Blocking.** `0x8006DCD4` (`0x2C62000A`, `sltiu v0, v1, 10`) checks the confirmed row
  before the jump table at `0x8001C414`. The hook changes row 5 to 10 in `v1` only, so
  the game takes its own "no such row" exit at `0x8006E310`.
- **Drive.** That row is the only way into the disc player. Only the player sets
  `0x800E1C30` to a non-zero value (`0x8006D8CC`), and `0x80022A80` needs it before any
  disc swap or audio CD code runs. The "Please insert the Back Street Billiards CD"
  prompt needs it too.
- **Label.** Row 5 is sprite `0xED`, whose table entry is at `0x800C40A8`. It now points
  to four pieces of the menu's own texture: M from Menu, "us" from Pause, i from Quit
  and c from Recall. It keeps the font, fade and highlight of the other rows.
  The native HUD always calls that choice "Music", including the first frame of the window.
- **Storage.** The four pieces use 64 bytes at `0x80172650`, the end of the disc
  player's track list. The label is checked every VBlank and is written only if the
  original table is recognised.

Mode Select > Option has no disc change. Its BGM row plays tracks from the game disc
and is left alone. The pause menu has no explanatory text for this row.

## Balls

For checking table state in captures. The detector does not use these.

| Data | Location |
| --- | --- |
| Logical ball `n` | `0x8017D328 + n * 0x1C8`: +0x00 on table, +0x88 X, +0x8C Y, s32 with 12 fraction bits, in 0.1 mm |
| Drawn ball `n` | `0x8017A860 + n * 0xD0`: +0x28 X, +0x2C height, +0x30 Z, s32 |
| Cue ball index | `0x800E1ACC` |

The pocket table spans X 0 to 25400 and Y 0 to 12700. At rest,
`drawn X = (X - 12700) / 7.62` and `drawn Z = (6350 - Y) / 7.62`.

The game works out the whole shot at once. In `shot2` the logical positions already
equal the final layout, while the drawn balls are still moving toward it. Compare
drawn positions with the screen, and logical positions with the result. The meaning
of +0x00 after a ball is pocketed has no capture.
