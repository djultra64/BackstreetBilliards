# Native table presentation

Backstreet Billiards PC port by djultra64, built on PSXRecomp `229ab6d`.

## Two clocks

`CAROM2.EXE` owns input, rules, shot strength, sound events and physics. The port
keeps the NTSC game clock. The original game precomputes a shot before playing
it back. That makes its physics available to the 3D renderer at finer times
than the visible rows of the shot.

`bb.high-refresh` keeps the existing settings identifier. Its `cadence` option
selects the presentation clock for the table.

| Setting | Action |
| --- | --- |
| Game clock | Draw each new game scene once. |
| Match display | Request extra views up to the screen refresh rate. Default. |
| 120 Hz | Request views at 120 Hz during supported movement. |
| Unlimited | Request as many as the host can schedule, with a 1000 Hz scheduler ceiling. |

A static view needs no extra renders. A late or invalid optional view is skipped.
The frame rate depends on the display path and GPU budget. Original menus,
video and recorded replay keep their own timing. Game clock still uses the same
3D renderer and the same power confirmation path.

## Frame ownership

1. `src/native/game.cpp` intercepts the table loop at `0x800627EC`. It copies
   model instances, camera parameters, geometry, ball states, a matching
   texture memory image and HUD evidence. A slot becomes visible only after all
   the data has been captured. A newer complete slot can replace a waiting one.
2. At `0x8006EB0C`, the main match loop supplies the camera and cue poses
   computed by the next logic step. The game thread publishes this data once
   per slot, with a separate atomic update for shot power. Trick
   Shot runs its logic after the wait and uses two consecutive completed
   poses. The original trajectory stays read-only. The right stick changes
   the view independently of the shot.
3. `src/native/renderer.cpp` draws the scene with depth testing, perspective
   texture coordinates and optional MSAA. Automatic starts at 960 lines and
   follows the viewport within a 4K pixel budget. The other options request
   240 times the selected multiplier in lines. If buffers cannot be allocated,
   the renderer lowers MSAA and then resolution. UI stays at output resolution.
   The original console pass runs separately at 2x on a fresh profile.
   The display thread never reads the game's live RAM.
4. The scheduler draws another view only if there is a verified movement,
   there is no newer waiting scene and the presentation slot is still usable.
   It evaluates the camera, ball trajectory and cue transform at that instant,
   projects the cue shadow onto the cloth and draws the HUD again. Camera cuts
   and changes of cue ball end the corresponding interpolation.
5. A display slot carries the exact meter value drawn with it. A completed swap
   publishes that value to the input path. Power is never estimated between
   game ticks. See [Power gauge](../../src/native/gauge.md).

The shot evaluator uses the original displacement and sub-tick contact times.
A ball whose step cannot be validated retains the game's pose for that step.
The guard also handles affected contact partners. See
[Trajectory](../../src/native/trajectory.md) and [Camera](../../src/native/camera.md).

## Build

Run `scripts/build.py` from the project. It prepares the pinned SDK in order,
including `patches/cadence/apply.py` before
`patches/engine/native-gameplay.patch`. The four numbered patches provide
optional display slots, the guest texture and FXAA presentation paths, and
the separate render window on Linux. The native patch adds the scene draw,
the HUD pass, immediate base presentation and the per-slot power stamp.
Both render and present threads are enabled in `game.toml`.

Regenerate the game after changing instruction sites, function hooks or compiler
settings. `--reuse-generated` is for an identical game and code generation setup.

## Diagnostics

In a diagnostic build, `native_status` reports captured and drawn scenes,
capture failures, size, sample count, power and optional views. The `extra`
counter counts successful draws before the scheduler checks the final deadline.
It does not measure physical scanout. `trajectory_status` reports validated and
held ball steps. Comparing live state across presentation settings requires
identical inputs at the same game ticks. See the [validation notes](../../docs/validacion.md).
