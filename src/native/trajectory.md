# Ball trajectories between ticks

## What the game runs

In CAROM2.EXE (SLUS-00659), `0x8006F348` calculates the whole shot during the cue strike. Each pass calls the physics step once (`0x80047268` → `0x80046B60`) and writes a row in `0x8006F05C`. The step increments the physics counter at `0x1F80000C`. That counter is also used in the contact statistics list at `0x8010D880`. The list measures whole ticks. The generation limit is 781 steps for this path.

The table starts at `0x80119E88`. Each row takes 352 bytes, with 16 entries of 22 bytes. The game writes world X, height and Z as s16 at +0/+2/+4, roll direction and magnitude at +6/+8, flags at +10, a removal marker at +12, sound and volume at +14/+16 and truncated scalar speed at +18. The row keeps the result of the tick. Internal contact times and vector velocities are lost when it is written.

In a normal shot, `0x8006F420` applies one row per call and advances the cursor. It copies the positions to the drawing record `0x8017A860 + ball * 0xD0`, at +0x28/+0x2C/+0x30. `0x800E1DC0` identifies the applied row, `0x800E1A70` points to the next one and `0x800E1B04` counts the rows. The game can also hold the last row and change the pace during a replay. The normal shot path has one physics step per drawn tick. Subsampling here uses the contact times that step calculates.

## Capture and evaluation

The logic record `0x8017D328 + ball * 0x1C8` uses Q12 in tenths of a millimeter. It has the position at +0x88, +0x8C, +0x90, the step's candidate at +0x94, +0x98, +0x9C and the displacement at +0x78, +0x7C, +0x6C. Those fields are read while the shot is being calculated. By the time it plays back they already hold the final state.

| Hook, before the instruction runs | Data |
| --- | --- |
| `0x8006F39C` | Position before the step and the number of the row to be written. Row zero starts a new capture. |
| `0x80046BD0` | Displacement and candidate from the integrator (`0x80045D54`), before cushions are checked. |
| `0x80046C4C` | Candidate after cushions and landings. Paths `0x8003BD70` and `0x8003DD8C` mark a cushion at +0xD0 and store its Q12 time at +0xD4. |
| `0x80044E64` | The pair resolver sorts by Q12 time and writes the contact point. $s1 is the ball, $s2 points to the record. The time at +0x12C, the calculated point and the displacement stored at +0x14, +0x18 and +0x1C are read. |
| `0x8006F3A4` | Logic result of the step, right before the visible row is saved. |
| `0x8006F3C0` | End of the generation loop. Enables the capture when the full sequence arrived. |

The free segment uses the initial position and the displacement the integrator chose. For pair contacts, the Q12 advance is checked and the point reached is kept until the end of the tick. On a straight cushion the game fixes the normal axis at the contact plane of the ball's center. On the other axis it applies the Q12 quotient of normal distance over normal displacement. That calculation is checked against a segment in the cushion table and against the point actually left at the end of the tick. The evaluation reaches that plane at the instant the normal component indicates. The time at +0xD4 is used by the guest to order the contact. For example, the Practice record `0x800C1F64` puts the center at 285 tenths of a millimeter, exactly 1167360 in Q12.

Jumps, pockets and contacts that cannot be checked keep the pose the guest gave for that ball. So do its collision partners and any balls that, by advancing, would enter the position of a held ball. The rest can advance independently.

`captureTrajectory` returns by value the segment from the displayed row `n` to `n+1`, recorded when the game ran the integrator for row `n+1`. It checks that the initial pose agrees with row `n` and with the current drawing centers. It is enabled in phase 8 of modes 5, 6 and 11, and in modes 9 and 10 while the shot runs (`0x800E1C04` other than zero). Replays are excluded. Fraction values 0 and 1 keep the guest's integer conversion. Within the interval, the fractions of the physical center are kept. The renderer receives world X/Y/Z coordinates and can apply its offset to the center of the ball and of its shadow. Evaluation in the renderer uses only the copy.

Free roll takes the angular data written when the step is precalculated, at +6/+8 of its record. `0x800631DC` prepares the basis from the current matrix, `0x8006F634` subtracts the roll magnitude and `0x80063384` applies the equivalent of `Ry(direction) · Rx(-magnitude) · Ry(-direction)` in matrix arithmetic. `sampleTrajectoryRoll` produces the axis and angle to premultiply in world coordinates. It is used only for extra samples of a free segment. Orientations at whole ticks still come from the guest, including its matrix normalization.

## Checks

A private script checked 16 phase 8 dumps. The 160 drawing positions matched the applied row exactly. The 160 final logic positions, converted with the integer formula seen in `0x8006F05C`, matched the last row. The three shots of 211, 279 and 358 steps kept a constant difference between the mode's frame counter and the applied row in their dumps. The +12 fields were zero in the analyzed shots even when +14/+16 indicated a contact sound. The strike without playback in `shot1` was still in phase 5.

The six hooks were confirmed on the Linux test PC with a 220-step shot. Of those steps, 215 passed the initial validation. One had a ball state outside the evaluator's reach, and four had cushion contacts whose exact position differed from the advance cut at Q12 time. The version that calculates by plane and holds individual balls can be checked with `trajectoryStatus`. `ball_steps` counts the entries rejected during generation and `visible_balls` the held poses among those visible when capturing scenes. At `0x800627EC` it is enough to copy the result of `captureTrajectory`, using the same guest state as the scene. Hooks are registered once, and the cache is reset on the guest thread when a state is loaded, on restart or when the feature is turned off.
