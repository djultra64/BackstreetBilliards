# Native widescreen

This module selects the aspect ratio for the native table and frontend. It also
keeps the original guest draw and clipping state available for scenes that still
use the console renderer. Starting with 0.2.0 the port projects its own table and
room meshes and lays out the HUD and main menus in the full wide viewport.
The guest renderer details and capture notes below describe the fallback path.

The player has two choices: Wide (16:9, the default) and Ultrawide (21:9). There
is no 4:3 option.

Wide, Ultrawide and switching between them were checked in play. Window
captures include the idle cursor fix and the placement of the remapped button
on the power gauge, also with Ultrawide letterboxed on a 16:9 display.

## Files

| File | Purpose |
| --- | --- |
| `bb_wide.c` | Plugin: view choice, scene test, fade and wipe handling |
| `bb_wide.h` | View functions for the title UI and renderers |
| `bb_wide_sites.h` | Facing-test table bound at activation |
| `mods/packages/bb.native-widescreen/1.0.0/manifest.toml` | Feature and saved choice |
| `tools/check_sites.py` | Compares the sites in `game.toml` with your disc |

`game.toml` is the only copy of the code sites. After changing them, regenerate the
game and its overlays, then run
`python3 -I src/wide/tools/check_sites.py DISC.bin game.toml`. The recompiler skips
a wrong word in an overlay without an error.

## Wiring

- `title.toml` lists `src/wide/mods` in `catalog_roots` and `bb_wide.c` in
  `hook_sources`. The native renderer projects its own coordinates. The build
  sets `pgxp = false`.
- `mod_function_entry_funcs` in `game.toml` needs `0x80081CE4` (fades) and
  `0x80083514` (cursor). The high-refresh plugin also uses the second.
- The SDK keeps the default console raster for fallback scenes. The plugin
  selects a 16:9 or 21:9 viewport. The native scene and menus use that viewport.
- The plugin reads the window through `bb_psx_input_window()`, which
  `patches/input/psxrecomp-controller.patch` exports. It needs no other patch.
- Use the OpenGL renderer. Its projection recovery and camera-plane clipping are
  missing in software and Vulkan, and Vulkan has no native-wide output.

The SDK has no "required" flag for a feature. The manifest uses the closest
setting, enabled by default and hidden. `hide_hidden_mod_features = true` in
`game.toml` stops the launcher from listing it and offering to turn it off. The
launcher then shows no view option either, so the title UI must offer it. A
`mods/state.toml` that already has the feature turned off keeps it off, so delete
that entry from test profiles.

## Changing the view

```c
int bb_wide_is_ultrawide(void);
int bb_wide_set_ultrawide(int enabled);
float bb_wide_aspect(float output_aspect);
```

Call the setter from the main thread. The other two are safe from any thread.

`bb_wide_aspect` takes the output's width divided by its height and returns the
aspect of the table picture: 16:9 for Wide, and the output's own aspect limited to
21:9 through 12:5 for Ultrawide. It follows the view in effect, so after a live
switch it changes with the picture. It returns 4:3 before a session starts, or if
widescreen could not start.

The setter saves the choice and returns 1 if the
running game will change. It returns 0 if the choice waits for the next start, so
show a restart message then. Before a session starts it always returns 0.

A live change is applied at the next guest VBlank, never at the moment of the call.
The runtime refreshes the projection and margins right after that VBlank, as it does
when a window is resized. The game code, memory and flag mask are the same in both
views. If the game is part way through building a frame, that one frame can have
incomplete sides.

## Views

| Choice | Window | View | Extra columns per side (of 512) |
| --- | --- | --- | --- |
| Wide | any | 16:9 | 85 |
| Ultrawide | up to 21:9, including 16:9 screens | 21:9 | 192 |
| Ultrawide | 2560x1080 | 64:27, fills the screen | 199 |
| Ultrawide | 3440x1440 | 43:18, fills the screen | 203 |
| Ultrawide | 12:5 or wider | 12:5 with side bars | 205 |

The SDK's adaptive view has no lower limit except 4:3, so on a 16:9 screen it would
turn Ultrawide into Wide. The plugin uses a fixed 21:9 view and changes to the
adaptive one only while the window is wider than 21:9. The 12:5 cap keeps the
widened fade within the GPU's 1023-pixel limit.

Switching does not resize the window. Ultrawide in a 16:9 window has bars above and
below.

## Findings

All addresses are in `CAROM2.EXE`, which the boot program starts after the logo
movie. `SLUS_006.59` contains none of this code.

- **Scenes.** `0x800E1BD8` is the game state. States 5, 6, 9, 10 and 11 run the
  table at 512x240. Everything else runs at 320x240. The scene test also needs a
  512-pixel libgs width at `0x8016FB00` and the expected word at `0x80078174`.
- **Coordinates.** Table drawing is centred on (0, 0), with X from -256 to 255.
  Several SDK layout heuristics assume a top-left origin, so they stay off.
- **Room sectors.** `0x80078174` tests six bounding quads per stage and drops
  sectors outside X -256..256. Only the room drawing code reads the result.
- **Mesh faces.** The renderer at `0x8007DB30` has 20 primitive types, each with
  its own X tests. With the sectors, that is 74 right-edge and 74 left-edge tests.
  All widen by the visible margin. The Y tests are unchanged.
- **Saturated faces.** The GTE clamps X at about 1023 pixels, and the renderer then
  drops the whole face. That would leave holes in large walls and floors near the
  side of a wide view. The wide view keeps these faces, and the renderer recovers
  their real positions. Faces with depth or divide errors are still dropped.
- **Facing.** Clamped vertices can flip a facing test. The 20 mesh tests and the
  sector test use the recovered winding in the wide view.
- **Balls.** They have no X test. Their detail level uses projected size, which
  native-wide does not alter.
- **Packet space.** Packets live inside the model data at a fixed size, so drawing
  more faces cannot overflow them.
- **Fades.** Full-screen fades are one 512x240 box through `GsSortBoxFill`
  (`0x80081CE4`). The plugin widens only that exact box.
- **Iris wipe.** The wipe shrinks the draw clip, which stops the runtime filling
  the sides. The sides stay black during it, then open over 16 vblanks.

## Captures checked

The 37 RAM dumps in `.local/qa/scenes` agree with the scene test. Every table dump
has state 5 and width 512. Menu and intro dumps have width 320, and the three boot
dumps have width 0. No dump covers states 6, 9, 10 or 11.

`projection_vertices=0` with `nclip_rescues=2389` is not a fault by itself. The
`wide_aim` packet list has no vertex clamped in X, so there was nothing to recover.
It would be a fault if a packet had X at -1024 or 1023 and the count stayed at 0.

## Light gun cursor

The red block near the top left of the table is a cursor for a light gun in
controller port 2. It is hidden while it is idle.

- The function at `0x80079F3C` draws it every frame as an 8x8 tile. The packets are
  at `0x800E7D50` and `0x800E7D5C`, one per frame buffer, with the drawing words
  `0x70000080` and `0xFF84FEFC`.
- Its position is the gun position at `0x8017C7DC` minus (260, 124). Only the
  controller code for type 3, a light gun, writes that position, and only this tile
  reads it.
- With no gun the tile stays at (-260, -124). The original picture shows a 4x4
  corner of it, and the wide views would show 8x4.

`bb_wide_hide_idle_cursor` runs at `GsDrawOt` (`0x80083514`) and replaces the two
drawing words with GPU no-operations, only if both match exactly in a wide table
scene. The game writes the whole packet again for each frame. A cursor moved by a
gun does not match and stays visible.

The high-refresh plugin copies the scene in its own `GsDrawOt` hook, which the SDK
runs first because plugins run in package name order. It must call
`bb_wide_hide_idle_cursor()` before it copies.

## Unknowns that need a trace

1. **Holes at the far sides in Ultrawide.** Faces crossing the near plane are still
   dropped, as on the console, and rooms may not extend past the original view.
   Needed: a 21:9 capture with the camera low and close to a wall, in each stage.
2. **libgs subdivision.** Functions from `0x800915D4` to `0x80098D60` clip to the
   original width. No code found enables them. If any runs during play, its clip
   edges need sites too.
3. **Untextured faces.** Projection recovery covers textured faces. A flat face
   with a clamped vertex may bend at the side.
4. **Closing wipe.** The sides turn black at once when a closing wipe starts.
5. **Game speed.** Drawing more faces costs emulated CPU time. If a heavy
   Ultrawide scene misses a VBlank that Wide does not, it would run slower.

If the `[mod_immediate]` table is missing, the plugin leaves widescreen off and logs
it. The relaxed face test is only safe with the flag mask it selects.
