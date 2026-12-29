# Backstreet Billiards controller integration

PC port code by `djultra64`. Target SDK revisions are PSXRecomp `229ab6d` and recomp-ui `809838c`.

## Build and runtime

- Apply `psxrecomp-controller.patch` and `psxrecomp-prompts.patch` from the root of the writable SDK copy used by this title. The patches link directly to the title's code and affect separate SDK source files.
- Add `src/input/runtime.cpp`, `src/input/settings.cpp`, `src/input/hud_font.cpp` and `src/input/ui.cpp` to the SDL3 game target. Use C++20, the PSXRecomp runtime headers and the same `PSX_MAX_PLAYERS` definition as the runtime. Compile or link the existing recomp-ui ImGui implementation once. Add its `src/third_party/imgui` directory to the include path.
- Keep a stock controller endpoint configured for P1, using the keyboard or auto device. Keep `[controller]`'s digital default for original behavior. Configure secondary pads through PSXRecomp's seat settings if desired. A controller assigned to P2 or later stays on that seat. P1 accepts the keyboard and the most recently used controller among the remaining devices.
- The patch calls into the title during runtime activation, event polling and teardown. The title registers the SDK's `psx_mod_set_pad_transform` per seat. This transform replaces the active-low stock button word rather than merging remaps with stock keys. It leaves plain debug pad overrides and controller-source frames to the runtime. P1 also honors the SDK's Steam desktop keyboard echo guard.
- The title's mapping is active for interactive offline play. Use the SDK's guest-PS1-word injection for headless diagnostics. A gamepad assigned to a seat continues to use that SDK seat for vibration. An unassigned pad that takes over P1 has no title-specific rumble route.

The settings file is `SDL_GetPrefPath("djultra64", "Backstreet Billiards")/controls.ini`. Apply writes a temporary file in the same directory and replaces the saved file before publishing the new bindings. Cancelled editing and unsuccessful saves leave the live bindings in place. The gamepad remap stores an SDL button position or signed axis, so a remap follows the same physical location when switching families.

## Host menu

Use `src/input/input.hpp` from the host UI.

- The port has no menu shortcut. Its settings are rows of the game's Option screen, and MODE SELECT ends in Quit Game. Such a row keeps buttons from the game with `setGuestActions()`. Escape cancels a binding capture.
- The game, controls editor and music browser use the language selected on the Option screen. Physical key names, controller labels and local filenames keep their spelling. The editor retains a binding for each navigation action so the player can get back to Options.
- Call `drawControlsEditor()` inside the existing ImGui window and frame. The host holds `psx_host_set_ui_capture(1)` while the overlay owns input. Gate every overlay close and departure from the controls panel through `closeControlsEditor()`. It returns false for an active capture or pending edits. Use `controlsCaptureActive()` and `controlsDirty()` to report which condition applies. After a user-confirmed discard, call `discardControlsEdits()` and then close. Call `drawControlsFooter()` outside the scrolling list for Apply and Discard.
- When using `feedMenuNavigation(menuOpen)`, disable the SDL3 ImGui backend's raw controller feed once after backend initialization via `ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, nullptr, 0)`. Call the adapter after the backend NewFrame and before `ImGui::NewFrame()`. Feed `false` when closing or when another widget owns navigation so ImGui gets release events. The adapter waits for controls held at open to be released. Alternatively, a custom host menu can read `menuActionsDown()` and implement its own navigation. Use one action path for each menu widget.
- For inline hints use `drawMenuPrompt(action, label)`. Use `glyphs()` for labels in another presentation layer. The default seat sentinel uses the last active input across connected pads and the keyboard. Explicit zero-based seat numbers select the corresponding gameplay device.

## Guest menus and gameplay HUD

The title builds a font atlas after a drawable resize. It uses STIX Two Text
and Liberation Sans for the menus, Risque for dialogs, Bree Serif for the
table and Lato for controls and body text. The native HUD is rendered at output
resolution after the 3D pass. See `src/port/canvas.cpp`, `src/port/game_hud.cpp`
and `src/port/frontend_hud.cpp`. Music Select uses the same glyphs and logical
actions with its own file, playlist and dialog focus.

The guest thread captures a scene and seat with each table. The GL thread takes
the current device and its active bindings when drawing that scene. Menu and game
prompts use the same action mapping. The right stick controls a separate view
of the table. A signed right-stick axis used by a game binding is reserved for
that action. Center camera defaults to the right stick button and has a separate
setting in `orbit-controls.ini`.

The press that confirms a shot is tracked at the device edge and again when the
logical action reaches the game's pad. See [Power gauge](../../src/native/gauge.md).
The original GP0 evidence in the prompts patch remains available to the fallback
HUD on pages that have no native replacement.

## Default face bindings

| Logical action | PS1 input | Physical position | Xbox | PlayStation | Switch |
| --- | --- | --- | --- | --- | --- |
| Confirm or shoot | Cross | Bottom | A | Cross | B |
| Cancel or move cue ball | Triangle | Top | Y | Triangle | X |
| Adjust cue angle | Circle | Right | B | Circle | A |
| Adjust cue contact or power mode | Square | Left | X | Square | Y |

Directions default to both the D-pad and matching left-stick directions. Stick and trigger hysteresis filters incidental movement. Remapping a directional action replaces both defaults for that action. When the SDL type is generic, the title checks the face labels and the name of an XInput device. If the layout remains ambiguous it uses physical positions. The manual family control covers ambiguous devices and virtual pads, provided their SDL mapping describes the real physical positions.

The PS1 face-button semantics, digital controls and controller-port details come from the [US manual, controller overview](https://www.videogamemanual.com/ps1/Backstreet%20Billiards%20%28USA%29.pdf#page=5), [cue placement and camera](https://www.videogamemanual.com/ps1/Backstreet%20Billiards%20%28USA%29.pdf#page=14) and [shot controls](https://www.videogamemanual.com/ps1/Backstreet%20Billiards%20%28USA%29.pdf#page=17). Physical face-button positions use [SDL3's normalized gamepad button contract](https://wiki.libsdl.org/SDL3/SDL_GamepadButton).

## Proposed integration checks

1. On Linux with real Xbox, PlayStation and Switch Pro pads, verify each of the four physical face positions against its displayed glyph and resulting guest action. Repeat for one remapped face button, one trigger and one key after relaunch. Exercise the manual family selector on an SDL virtual gamepad.
2. Alternate keyboard, Xbox, PlayStation and Switch activity. Confirm idle stick drift, key repeats, and plug-in alone leave the current icon set in place. Unplug the active pad while a button is held, then try the keyboard and a second pad. In local versus, confirm an assigned P2 pad never drives P1.
3. Open Option from the main menu using keyboard and controller. Navigate to controls with both, then check capture, release, Apply, Discard, close with pending edits and focus loss. Check that a captured or held button does not become a shot on resume.
4. At 480p and larger, compare title, Practice menu, table-select, live/stroke power gauge, camera and Ball In Hand in Wide and Ultrawide. Check that centered menu descriptions, credits, the live bar and HARD remain visible, and that the animated stroke has no legacy Square. Repeat controller and settings checks on Windows after the Linux integration passes.
