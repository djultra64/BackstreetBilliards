# Camera and cue between ticks

PC port by djultra64. Addresses are for CAROM2.EXE (SLUS-00659).

The game moves the camera, the cue and the balls 60 times per second, in whole units. The renderer redraws the table in 3D for every screen frame, with the pose for that instant. It does not blend frames or guess the next tick, and it does not write to the game's memory.

## What the game does

The table describes one pass of the loop for modes 5, 6 and 11 (`0x8006A688`).

| Step | Address |
| --- | --- |
| Reads the controllers | `0x80020DB8` |
| Logic: camera, cue, meter and balls | `0x80068FC4` |
| Waits for VBlank | `0x8006EB0C`, with `$ra` = `0x8006A6F8` |
| Camera matrix and scene | `0x80073224`, `0x8007AA78` |
| End of scene (seal) | `0x800627EC` |

On entering the wait, the logic of the next tick has already finished and the sealed tick has not been shown yet. Its final pose is exact data.

Modes 9 and 10 (`0x8006C514`) calculate after the wait. There, the path drawn goes from the previous pose to the one just sealed, with a one-tick delay for the camera and the cue. The original setting has no delay.

| Camera | Address |
| --- | --- |
| Eye and look-at point, relative to the pivot | `0x800EF880`, `0x800EF88C` (3 × s32) |
| Eye adjustment already used by the scene | `0x800E1BE8` (3 × s16) |
| Pivot in the world | `0x8010CA00` (3 × s32) |
| Pitch and yaw, 4096 per turn | `0x8010CA38`, `0x8010CA3A` (s16) |
| Step of the game's own movement | `0x800E1CF8`, 0 if there is none |
| The scene will still move the eye | `0x800E1AA0` other than 0 |

| Cue `i` (0 or 1) | Address |
| --- | --- |
| Object: position, tilt and yaw | `0x8015EB40 + 0xD0*i`: `+0x28`, `+0x60`, `+0x62` |
| Side and vertical contact | `0x800E1CA8`, `0x800E1CAC` |
| Pullback | `0x800E1CB0 + 4*i` |
| Step of the shot | `0x800E1DD0` |
| Shadow outline | `0x800C6AC4` (4 × SVECTOR) |

The tip is at `ball + Ry(yaw) * Rx(tilt) * (side, vertical, -(radius + pullback))`.

## Use

1. At the seal, `captureCamera` and `captureCue` read the controls. They are valid only if they give the sealed matrix bit for bit and the cue position within 2 units. `CameraPath::seal` and `CuePath::seal` return the pose drawn at fraction 0.
2. On entering `0x8006EB0C` with `$ra` = `0x8006A6F8`, `captureNextCamera`, `captureCue` and `ballCentre` read the next tick. `advance` returns the pose at fraction 1 and whether there is motion, rest or a cut. The result is published once per scene, in `Slot::next`.
3. When drawing, `between` interpolates the controls and `turnedCamera` builds the view. The cue, its shadow and balls without a trajectory use the same fraction. The guide and the ghost balls follow the yaw of the first cue.

The engine interpolates the camera parameters and calculates the matrix for each frame. Fraction 1 gives the same pose as the next tick at fraction 0. If a scene stays on screen for more than one tick, it holds at fraction 1 and does not go back.

## What is smoothed

The game cuts some movements short. The following corrections affect only the view and keep the game's final pose.

- **Opening orbit** (`0x800725F8`). It covers `step / 6000` of what is left at each of its 270 steps. At the end the integers slow it down, it stays still for several ticks and jumps 22 units of yaw. The same curve is used without rounding, with that remainder spread over the whole orbit. It differs from the game's by 35 units at most, near the end.
- **Other movements of the game's own.** They end with a jump of up to 10 units, and some begin by moving the pivot abruptly. A single jump is recovered with a critically damped spring.
- **Eye adjustment** (`0x80073224`). It comes from tables with steps of up to 16 units. It is calculated in floating point.
- **Cue tilt.** When turning, the game lifts the cue over balls and cushions and drops it abruptly. The speed of the rise is kept. On the way down it covers 30% of what is left on each tick, and at least 12 units. It is never lower than in the game.
- **The computer's shot.** On its first tick the pullback goes to 19 and returns. The power is used, as on the neighboring ticks.

## Orbiting with the right stick

The renderer integrates both axes in presentation time. It discards the orbit when the turn
changes, a shot begins, the camera is centered or the controller is lost. The inspection angle only
changes the view. The cue and the guide stay on the shot direction the player chose. It is not
available while the game moves the camera.

## When there are no in-between poses

- The overhead view and the Trick Shot editor use the sealed camera. The cue is still interpolated.
- A change of more than 128 units or 64 of angle in one tick is a cut. During one of the game's own movements the limits are 512 and 128. For the cue it is 64 and for a ball, 256.
- If `0x800E1AA0` is not zero, the eye of the next tick is unknown and everything waits for it.
- The game's pauses, such as the computer's decision or the calculation before the shot, are still pauses.

## Checks

Nine Ball against the computer, on the Linux test PC, 1920×1080 at 120 Hz. The pose of every drawn frame was recorded with the same inputs before and after the change. "Jerk" is the mean change (RMS) in on-screen speed between two consecutive frames, in 1080p pixels per tick.

| Section | Frames, before → now | Point measured | Jerk, before → now |
| --- | ---: | --- | ---: |
| Opening orbit | 323 → 644 | table | 6.80 → 0.93 |
| Lowering the cue angle | 84 → 139 | butt | 6.58 → 2.76 |
| Raising the cue angle | 84 → 134 | butt | 3.05 → 2.12 |
| Shot and follow | 351 → 398 | table | 96.0 → 15.2 |
| Computer's turn | 1052 → 1577 | table | 5.98 → 0.72 |

- The interpolated cue position is within 0.05 units of the straight line to the next tick.
- During a turn, the frame at fraction 1 and the next tick's frame match with a PSNR of 75 dB.
- Of the 269 steps measured in the opening orbit, 6 did not move the camera. Now it is 1. The last on-screen jump of the table drops from 11.7 to 0.25 pixels.
- At 60 Hz there are no in-between frames. The jerk of the opening orbit drops from 6.80 to 1.46, and that of the computer's turn from 5.32 to 1.38.
- With the same inputs, the game's main memory is identical byte for byte at 11 checkpoints, including a full shot.
