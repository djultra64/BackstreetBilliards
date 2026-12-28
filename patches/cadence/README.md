# High refresh rate

Code by djultra64, against PSXRecomp `229ab6d` and recomp-ui `809838c`.

The game draws one new table scene per VBlank (59.94 Hz). This module draws extra
images between two of those scenes, up to the display's refresh rate. Each extra
image is the table's real geometry, drawn again with the camera, balls, cue and
guide line at their positions for that instant. Nothing is blended or repeated.

The HTPC ran the patched renderer under XWayland and native Wayland with FXAA HQ.
For the 16:9 practice break, the input replay matched the original-speed RAM
hashes at all nine checkpoints on both Linux and Windows at 120 Hz. The mode
with sixteen extra balls has not been tested.

## Wiring

1. SDK copy: `python3 patches/cadence/apply.py <psxrecomp>`. It works before or after the
   other patches here, and on a copy that already has some of these: it adds what is
   missing. If a patch does not fit, it changes nothing and stops.

   | Patch | Purpose | Without it |
   | --- | --- | --- |
   | `0001-display-rate-slots` | One missed slot no longer ends all remaining slots of that VBlank | Unlimited gives few extra images |
   | `0002-presentation-texture-lod` | Extra images use mipmaps and anisotropic filtering | Distant textures shimmer between native and extra images |
   | `0003-display-rate-fxaa` | FXAA and FXAA HQ also run on extra images. `present_seq` also records native wide images | Either FXAA setting turns all extra images off |
   | `0004-present-thread-window` | On Linux, the render thread uses its own hidden window | Native Wayland has no present thread, so no extra images. On X11, the start of the render thread can crash |

2. `game.toml`, then regenerate the game and the overlays:

   ```toml
   [recompiler]
   mod_function_entry_funcs = [
     "0x80081CE4", # widescreen, already there
     "0x80083514", "0x8007DB30", "0x80085DA4", "0x8007B98C", "0x80084074",
     "0x80084344", "0x80082A10", "0x80089994", "0x800899F4",
   ]

   [video]
   render_thread = true
   present_thread = true
   ```

   Both threads are required. Without them the runtime never asks for an extra image.

3. `CMakeLists.txt`: add to `target_sources(psx-runtime PRIVATE ...)`

   ```
   src/video/high_refresh_capture.cpp
   src/video/high_refresh_present.cpp
   src/video/high_refresh_plugin.cpp
   ```

   They need C++17 and the SDK's `runtime/include`.

4. `title.toml`: `src/video/mods` in `catalog_roots`, and `src` in `include_directories`.
   The plugin also calls `bb_wide_hide_idle_cursor()` from `src/wide`.

Steps 2 to 4 are already in the project.

## Settings API

[`src/video/cadence.h`](../../src/video/cadence.h), C and C++, main thread:

```c
bb_cadence_set(BB_CADENCE_AUTO); /* ORIGINAL, AUTO, 120, UNCAPPED */
bb_cadence_get();
bb_cadence_status(&status);      /* totals for a performance panel */
```

A change applies at once. Call `psx_mod_save_selection()` to keep it, as for the
widescreen option.

| Choice | Images per second | Vertical sync |
| --- | --- | --- |
| Original | 59.94. The module is fully off | Any |
| Auto (default) | The display's refresh rate | On, or off with a VRR display |
| 120 | 120 | Off, unless the display runs at a multiple of 120 Hz |
| Unlimited | Up to 1000, as far as the GPU goes | Off. With it on, the display is the limit |

On a 60 Hz display, Auto adds nothing. Unlimited keeps the GPU busy, so Auto
should stay the default.

## How it works

- `high_refresh_capture.cpp` watches the game's own draw calls. At `GsDrawOt` it reads
  the ordering table and links each polygon to its model record. This works because the
  packets live inside the model data, so a packet's address names its polygon. Each
  link is confirmed by projecting the vertices again. It writes no guest memory itself.
  `onDrawOt` first calls `bb_wide_hide_idle_cursor()`, so that the copy matches what the
  game draws. That call also happens with Original, from the widescreen code.
- The sixteen extra balls go through the libgs sorter, which copies packets to a work
  buffer. They are linked by walking the model and the buffer together.
- `high_refresh_present.cpp` keeps the last scenes with a GPU copy of their textures. The
  game submits scene N+1 while N is on screen, so both ends are known when N is shown and
  no delay is added. Native images are always shown unchanged.
- Panels, gauge and text are drawn from scene N, the one on screen. The port's button
  prompts are chosen for that same image and drawn over every extra image, so prompt and
  panel always match. The game's light gun cursor packet marks where the panels start.
- On Linux, the present thread is the only user of the game window. The render thread draws
  into textures and holds a hidden 16x16 window, created on the main thread and destroyed
  when the render thread stops. SDL ignores hidden windows when the game window is closed.
  Windows and macOS are unchanged.
- Rotations follow the shortest arc and positions move in a straight line, in world space.
  The new view is then projected with the GTE's own formula.

## Limits

- Table scenes only. Menus, map, dialogue and videos stay at the original rate.
- Panels, power gauge, text and any polygon that cannot be linked are present in every
  image but change at 59.94 Hz.
- Extra images pause, and the picture falls back to 59.94 Hz, while the settings menu, a
  notification or the FPS counter is shown, and with bloom, a custom post shader or FSR
  sharpening on.
- A polygon the game culled from scene N+1 is missing from the images just before it. It
  could show at the picture's edge during fast camera turns.
- A bounce off a rail or ball is a straight line between the two scenes around it.
- Camera cuts and jumps are not interpolated. If the game misses a VBlank, its picture
  is held.
- Scenes with an unknown command keep the original rate.
- The mode with sixteen extra balls is written from the disassembly. No capture has it.
- OpenGL only. The runtime also turns extra images off in fast-forward.

## Diagnostics

`{"cmd":"mod_cmd","name":"hr_status"}` returns running totals. Read it twice during a
shot and compare.

| What grows | Meaning |
| --- | --- |
| `pairs`, `samples` | Working. At 120 Hz each grows by about 60 per second |
| `scenes`, but not `presents` | The runtime is not asking: a blocking effect, menu, notification, FPS counter, or a thread setting |
| `pairs`, but not `samples` | No present thread (see below), no free display slot (60 Hz display with Auto, vertical sync), or the draw was rejected |
| `refused` | The scene could not be read. `{"cmd":"mod_counters"}` names the reason |
| `dropped`, `uncopied` | The renderer is behind, or the texture copy failed |
| `late` | An image was shown with no new scene. Normal in menus |
| `gaps` | Two scenes were not consecutive |
| `mismatched` | The image shown is not the first scene of the pair, or the wide view just changed |
| `cuts` | Camera jumps |

The start of the log tells whether the present thread runs. On Linux it must have both
`present thread: composing on a hidden window (wayland)` (or `x11`, `offscreen`) and
`present thread on (3 slots)`. If not, the line before `start failed` gives SDL's reason.

`presents` = `pairs` + `cuts` + `late` + `gaps` + `mismatched`.

`{"cmd":"present_seq","start":16}` records 16 images: kind 0 is native, kind 1 is extra.
They are taken before FXAA and before the button prompts, so check those on screen or in
a window capture.

## Validation

Replay the same recorded shot from the same state with Original and with 120, at 16:9
with FXAA HQ on.

1. Keep the aspect ratio fixed for full RAM comparisons. Changing it changes
   the amount of geometry in the game's draw buffers. When comparing different
   views, check the ball positions and turn state separately.
2. `pairs` and `samples` must grow as in the table above.
3. In a `present_seq` taken during the break, kinds 0 and 1 alternate and every moving
   ball lies between its positions in the two native images around it.
4. In a window capture while the power gauge is up, the panel and the replaced button
   prompts must be in every image, with no flicker.

## Useful captures

None is needed to integrate. These would close the open cases. For each, dump RAM on
entry to `GsDrawOt` (`0x80083514`, `$ra` = `0x80062638`) together with that scene's GP0
list. The existing dumps were taken later, after the poses had moved.

- Two consecutive scenes while the camera turns, and two during the break.
- One scene in modes 9 and 10 (trick shots).
- One scene with sixteen extra balls (`0x800E12B4` = `0xE`). This one matters most.
