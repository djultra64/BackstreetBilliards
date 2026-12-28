# Power gauge

How the port reads the power gauge of `CAROM2.EXE` (SLUS-00659), draws it, and gives
the shot the power that was on screen when the player pressed Confirm.

- `gauge.cpp`: reads the gauge and runs the two confirmation hooks.
- `game.cpp`: stores the gauge with each scene and gives it to the HUD.
- `src/port/game_hud.cpp`: draws it.
- `src/input/runtime.cpp`: reports when Confirm is pressed.
- `patches/engine/native-gameplay.patch`: reports which frame has been shown.

Reading and drawing never change the game. The confirmation can replace one CPU
register before the game stores it. It writes no guest memory.

## Wiring

`game.toml` lists these under `mod_instruction_sites`. Regenerate the game and its
overlays after changing them. Each hook runs before its instruction and checks the
expected word.

| Address | Word | Use |
| --- | --- | --- |
| `0x800627EC` | `0x8FBF0028` | The table is built: `finishScene()` calls `captureGauge()` |
| `0x80064E68` | `0xAF830A64` | Normal shot: `v1` is about to be stored as the taken power |
| `0x80072478` | `0xAE350000` | Lag for break: the same, two instructions before the store |

`beforeSync()` uses the entry of `0x8006EB0C`, which needs no instruction site.

## Timing

Each pass of the table loop in modes 5, 6 and 11 (`0x8006A688`):

| Order | Step | Address |
| --- | --- | --- |
| 1 | Read the pads | `0x80020DB8` |
| 2 | Confirm, or advance the power by one | `0x80064B24`; lag `0x800721F8` |
| 3 | `beforeSync()`, then wait for the VBlank | `0x8006EB0C`, `ra` = `0x8006A6F8` |
| 4 | Swap buffers and send the ordering table of the **previous** pass | `0x80083514` |
| 5 | Build this pass's ordering table | `0x8007AA78` |
| 6 | `finishScene()` copies the scene and the gauge | `0x800627EC` |

Modes 9 and 10 (`0x8006C514`) update, build and then wait, so the scene already has
the newest power. `beforeSync()` recognises the first loop by its return address and
does nothing in these two.

- The power does not change between steps 2 and 6. The gauge belongs to the same pass
  as the ordering table finished at step 6, `0x801090B8 + read32(0x800E1A84) * 20`.
- At step 3 the game has already moved the bar, but the scene on display is from the
  pass before. `beforeSync()` hands it the new position. It is used only if HARD and
  the maximum have not changed.
- Do not read the gauge at step 4. The game rules run inside step 5 (`0x8005EF58`) and
  can still change the phase and the player.

The bar on screen is always a position the game has reached. It is never interpolated
or predicted, even when extra frames are drawn between passes. It moves one unit per
pass, about 4 of its 256 original pixels.

## Confirming the power on screen

A picture reaches the player after the game has moved on, so the game would normally
take a later position than the one seen. The port corrects this as follows:

1. **Stamp.** When the HUD draws a moving bar, `stageGauge()` packs its scene number,
   power, maximum, human seats, HARD and lag flags into 64 bits.
2. **Show.** The stamp travels with that image's display slot. It becomes the visible
   one right after the window swap returns. Skipped images never do.
3. **Press.** The first moment Confirm is seen held, from an SDL event or a pad read,
   keeps the visible stamp. Holding the button does not renew it.
4. **Route.** The stamp becomes pending when the press reaches the emulated pad. A
   press that the game never receives is dropped.
5. **Take.** When the game accepts the shot, `takePower()` puts the pending power in
   `v1`. The game stores it as its own.

For a normal shot, the UI keeps a separate copy of the routed power for any frame
already in flight when the game consumes the press. It uses the same lifetime and
seat checks as the game hook. Only the pending copy can change the shot. The lag bar
keeps moving while a diamond marks each human player's confirmed power.

The replacement happens only if all of this is true:

- Mode 5, or modes 9 and 10 with `0x800E1C04` != 0. No pause, replay or example shot.
- Phase 5 for a normal shot, or phase 0 for the lag.
- The player is human, on pad 0 (seat 0) or pad 4 (seat 1), and the stamp has that seat.
- HARD, lag and maximum are the same as when it was drawn.
- The stamp is at most 4 scenes old, and at most 4 units from the current power.

**Fallback.** If anything fails, `v1` is left alone and the game takes its own current
position, as on the console. This also covers a press with no gauge on screen yet, the
original renderer, multitap pads B to D and CPU players.

Pending presses are dropped when the port's menu opens, focus is lost, a control is
being bound or a gamepad is removed. Leaving the table, resetting or loading a state
also drops the visible stamp and moves the scene number on by 8, so images still queued
are too old to count.

**Limits.**

- "Shown" means that the swap returned. The delay of the screen, and of the controller
  before SDL, is not measured or corrected.
- The correction covers up to 4 passes, about 67 ms at 60 passes per second.
- Only the taken position changes. The moment the shot is accepted, the movement of the
  bar, the strength formula and the physics stay as they were.

## State

Values are s32.

| Data | Address |
| --- | --- |
| Position, 0 to maximum | `0x800E1CD0` |
| Direction, 1 or -1 | `0x800E1CD8` |
| Maximum | `0x800E1C14` |
| Position taken at the confirmation | `0x800E1D10`; in the lag, one per player: `+ 4 * player` |
| HARD, by player | `0x801865C8[player]`, player in `0x800E1544` |
| Step | `0x800E1DD0`: 0 moving, 1 or more confirmed, -1 finished; in the lag, `+ 4 * player` |
| CPU player | `0x800C57E8[player]` |
| Pad | `0x800B3128[player]`, also in the lag: 0 is seat 0, 4 is seat 1 |
| Power given to the shot | `0x8018317C` |

- **Movement.** The position goes from 0 to the maximum and back, both included.
- **Maximum.** 60, except for a human turn in mode 5 with `0x800E1AEC` = 0. Then it is
  `60 + (stat - 10) * 60 / 16`, rounded toward zero, with the u8 stat at `0x80174B75`
  limited to 16. That gives 23 to 82. A higher maximum makes a slower bar.
- **Confirm.** Cross copies the position to `0x800E1D10` before advancing it, and the
  position then stays still. The port may replace the copy, so after a confirmation
  `captureGauge()` reads `0x800E1D10` and not `0x800E1CD0`.
- **HARD.** Square switches it. In that pass the bar also advances. Cross wins if
  both are pressed.
- **Result.** At step 15 the shot gets `taken * 1000 / maximum`, or `* 2000` in HARD,
  rounded down. Example from the captures: 43 of 60 in HARD gives 1433.
- **Visible.** Phase `0x800E12B8` = 5, or phase 0 with no camera move (`0x800E1CF8`,
  `0x800E1C18`) and at least one of the two lag steps not finished. It stays visible
  during the stroke and disappears when the balls start to move (phase 8).
- **CPU, demos and replays.** They use the same bar, so `active` does not mean that a
  player may press a button. `seats` has one bit for each human who can confirm now.

### Lag for break

`0x800721F8` runs one bar for two independent shots.

- The bar keeps moving until both players have confirmed. The first power taken
  stays in `locked[player]`, and the HUD marks it on the scale (human players only).
- The only button read is Cross (`0x80072450`). There is no HARD here: `0x80072094`
  clears the flag that the bar uses, and Square is read only in the normal shot. The
  HUD must not offer "Change power".
- The CPU does not wait for the player. It confirms once the power passes a random
  value from 20 to 39 (`0x800723BC`).
- The maximum is 60 and the shot gets `taken * 1000 / 60`.
- The branch at `0x800723B4` loads the high half of the pad table in its delay slot, so
  the table is `0x800B3128`. A linear reading gives `0x800E4E38`, which is wrong.

## Port HUD

The bar is drawn in C++ with ImGui, at the resolution of the window. It uses no
artwork from the disc.

- `readTableUI()` sets `ui.power` when the gauge is visible and the original panel was
  found in the ordering table. It then removes the panel and the bar together from the
  copied foreground. If the panel is not found, the original stays.
- `tableHud()` gives the HUD the newest position, and `power()` in `game_hud.cpp` draws
  the bar, its scale, the percentage and the marks of the lag.
- The scale is 0 to 100, or 0 to 200 in HARD. The percentage is
  `power / maximum * 100`, or `* 200`.
- "Confirm power" appears only when the scene is ShotPower and `seats` is not 0.
  "Change power" also needs a normal shot. See `src/scenes/README.md`.

## Original artwork

Used to recognise what the port replaces, and still shown by the original renderer.

Coordinates are pixels of the 512x240 picture, shown at 4:3. Ends are exclusive.

### Bar

- Rectangle: x from 128 to `128 + fill`, y from 192 to 198.
  `fill = power * 256 / maximum`, rounded down.
- Horizontal gradient over the filled part only, so its right end always has the full
  colour. Normal: (0,0,64) to (0,0,255). HARD: (64,0,0) to (255,0,0).
- Opaque, drawn after the panel. The groove behind it is (24,24,24) and belongs to
  the panel.

It is one `0x38` polygon whose first vertex is (-128, 72), before the (256, 120) offset.

### Panel

About 288x36 pixels at x 112 to 400, y 180 to 216. Two red marbled strips, (165,57,41),
frame a beige metal body, (189,165,140), with dark vents at both ends. A dark plate
at the lower left, (99,16,0) at its centre, holds HARD in pale yellow, (247,239,148).
To its right are the pink Square in a dark oval and POWER CHANGE in navy, (33,41,99).
Two dark tabs, (41,8,0), carry the scale in white. A mark at x 256 shows half power.

The pieces are `0x64` sprites with texture page command `0xE100028B` (8-bit, VRAM
704,0) and CLUT `0x7FC0`:

| Piece | Screen x, y | Size | U, V | When |
| --- | --- | --- | --- | --- |
| Left half with the empty plate | 112, 184 | 128x32 | 0, 112 | always |
| Centre with its tab | 240, 180 | 32x36 | 128, 108 | always |
| Square and POWER CHANGE | 272, 184 | 96x32 | 160, 112 | always |
| Right end, tab edge | 368, 180 | 28x4 | 128, 108 | always |
| Right end, top | 368, 184 | 32x16 | 160, 96 | always |
| Right end, bottom | 368, 200 | 32x16 | 192, 96 | always |
| HARD | 132, 200 | 98x10 | 4, 144 | HARD |
| 50 | 248, 182 | 12x8 | 132, 144 | normal |
| 100, centre | 246, 182 | 16x8 | 144, 144 | HARD |
| 100, right | 374, 182 | 16x8 | 144, 144 | normal |
| 200 | 374, 182 | 16x8 | 160, 144 | HARD |

Menus also use CLUT `0x7FC0`, so the texture page and the position are checked too.

## Checked

An earlier version of `captureGauge()`, before the lag marks and the confirmation, was
run against 70 memory captures, all of them of normal shots:

- `visible` matched whether the bar was drawn, in all the captures with GP0 data.
- With a still bar, `fill` was equal to the width in the picture.
- With a moving bar, the original picture was three samples behind memory, and the
  captured GP0 list two.

Read directly from memory captures, without running this code:

- `nBankGauge`: the CPU has confirmed (step 1, taken 23) and the player has not.
- `nBankMove`: both steps are -1, with 40 and 23 taken.
- `trickMoving`: mode 10 uses the same step, position and taken power as mode 5.

From the code only: two human players in the lag, CPU turns, replays, a maximum other
than 60, and modes 6, 9 and 11.
