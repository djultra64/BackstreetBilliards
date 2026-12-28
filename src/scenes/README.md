# Scene detection

Reports which controls the game accepts right now, and from which seat, for
`billiards::input::publishGameplayPrompts`. It only reads guest memory.

The rules match the 37 labelled RAM captures. During play, the input layer
combines the detector result with the sprites on the presented GPU page.
See [Table lettering](HUD_FONT.md) for the origin and metrics of the letters.

The power gauge already contains a PlayStation square and the POWER CHANGE
legend. A square binding keeps the whole sprite. Other bindings replace only
the area of the square. A name too long for it moves to the hint below the
table. The CAMERA pictogram is part of the game artwork and stays in place.

## Wiring

1. Add `src/scenes/scenes.cpp` to the game target. It needs C++17 and the SDK's
   `runtime/include` directory for `psx_memory.h`.
2. Call the detector once per guest VBlank on the emulation thread:

   ```cpp
   #include "scenes/scenes.hpp"

   static billiards::scenes::SceneDetector scenes;
   const auto state = scenes.update();
   billiards::input::publishGameplayPrompts(state.prompts);
   ```

3. Call `scenes.reset()` after a console reset or a loaded state.

A new scene appears on its second consecutive reading, so there is one Hidden
VBlank between two scenes. Hidden is immediate. No guest patch is needed.

`BallPlacement` is reported only while Triangle is held, because the D-pad aims
otherwise. `cueBallInHand` is set during `Aim` when holding Triangle would work.
Use it to show the "hold to place" hint in advance.

## Rules

Addresses belong to `CAROM2.EXE` (SLUS-00659, SHA-256 `a67d5ebd354b0282...`), not
to the boot program `SLUS_006.59`. Values are u32 unless noted. Anything that does
not match is Hidden.

| Scene | Conditions |
| --- | --- |
| All | FNV-1a over words: `0x8001F730..0x8001F77C` = `0x10481A04`, `0x800B3138..0x800B31F0` = `0x789FC719`; `0x800E1BAC` (frames in mode) != 0 |
| PressStart | mode `0x800E1BD8` = 1, `0x800E170C` = 1, `0x800E1700` = 0, fade settled |
| Menu | mode 2, `0x800E17EC` = -1, `0x800E14E0`, `0x800E1814`, `0x800E17F4`, `0x800E1D70` = 0, fade settled |
| Match, all | mode 5, replay `0x800E1A64` = 0, iris `0x800E1C40` = 0 |
| Menu (pause) | `0x800E1D60` = 1 or 2, and window `0x800E18F4` open: `0x800E3168 + n * 0x6C` != 0 with +8 = 1 |
| Match, a turn | pause = 0, balls moving `0x1F800000` = 0, `0x800E153C`, `0x800E1CC8`, `0x800E1CCC`, `0x800E1538`, camera move `0x800E1CF8` = 0, player is human |
| FreeCamera | phase `0x800E12B8` = 2, 3 or 4, and `0x800E1D58` != 0 |
| BallPlacement | same phases, `0x800E1B74` != 0, Triangle (`0x10`) held in u16 `0x80172138[pad]` |
| Aim | same phases, neither of the above |
| ShotPower | phase 5, `0x800E1DD0` = 0 (gauge live; later values are the stroke) |

Fade settled: s16 `0x800E1704` = 128 and s16 `0x800E1706` = 0.

Seat: current player `0x800E1544`; CPU flag `0x800C57E8[player]`; game pad
`0x800B3128[player]`. Pad 0 is seat 0 and pad 4 (port 2) is seat 1. The pause
menu uses the pad that opened it, `0x800E1C64`. Title and main menu use
`kMenuSeat`.

## What the captures cover

Every match capture is from Practice, with one player on port 1.

| Result | Captures |
| --- | --- |
| PressStart | `after_intro`, `press_start` |
| Menu | `menu4`, `menu_practice`, `practice1`, `practice2`; `pause` |
| Aim | `practice6`, `ball_in_hand`, `next_aim`, `placement`, `top`, `wide_aim` |
| BallPlacement | `hold_triangle` |
| FreeCamera | `camera`, `camera_pan` |
| ShotPower | `after_cross`, `power1`, `power_change` |
| Hidden | boot and loading, title build-up, card autoload, table fly-in, racking, frozen gauge and stroke, balls moving, turn change |

From code only, not captured:

- Seat 1, and Hidden during CPU turns. Capture a two-player match with a
  controller in each port, and a match against the CPU.
- Aim without ball in hand (phase 4).
- The pause confirmation page (2).
- Hidden during replays, notices, scripted shots and videos.
- Balls-moving at `0x1F800000`: scratchpad is not in the RAM captures.
- Match rules other than practice. They share the same turn code in mode 5.

## Always Hidden

- Videos (modes 12, 13, 14, 22) and the attract and how-to-play demos (6, 11).
- Trick modes (9, 10), the story map, dialogue, shop and result screens. Their
  controls differ or have no capture.
- The order shot, called-ball and choice prompts (phases 0, 6, 7, 10, 11).
- The original disc player (pause page 3). The Music row below replaces it.
- Multitap pads B to D. A build with a multitap on port 1 must also recheck the
  seat for pad 4.

## Music in the pause menu

`music_menu.cpp` turns Pause > CD Change into Pause > Music. Confirming it plays the
game's usual sound, reports one request to the host, and leaves the pause menu open on
the same row. All other rows are unchanged.

Checked in a running Linux build. Selecting Music opened the local file
browser. Returning to the game kept the same pause row selected.

### Wiring

1. Add `src/scenes/music_menu.cpp` to the game target.
2. In `game.toml`, under `[recompiler]`, then regenerate the game and its overlays:

   ```toml
   mod_instruction_sites = ["0x8006DCD4"]
   ```

3. Ship the package `src/scenes/mods/packages/bb.music-menu` with the other built-in
   packages. The hook runs only while that package is active.
4. In the guest VBlank callback:

   ```cpp
   if (billiards::scenes::updateMusicMenu())
       billiards::port::requestMusicBrowser();
   ```

5. Call `billiards::scenes::resetMusicMenu()` after a reset or a loaded state.

While the browser is open, keep its input away from the game, and hold back buttons
that are still down when it closes. Otherwise Triangle also closes the pause menu.

Steps 2 and 3 are both needed. If either is missing, the row says Music but still opens
the original disc player.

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
