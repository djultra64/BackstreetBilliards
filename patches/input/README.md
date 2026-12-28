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

- Open the menu with the existing runtime Ctrl+L or F10 shortcuts, or the active P1 pad's Back/View/Share/Create/Minus plus left-stick click. Let the runtime handle those events. Escape cancels a binding capture.
- Call `setLanguage(Language::English)` or `setLanguage(Language::Spanish)` from the host language setting. The editor and gameplay text follow that setting.
- Call `drawControlsEditor()` inside the existing ImGui window and frame. The host holds `psx_host_set_ui_capture(1)` while the overlay owns input. Gate every overlay close and departure from the controls panel through `closeControlsEditor()`. It returns false for an active capture or pending edits. Use `controlsCaptureActive()` and `controlsDirty()` to report which condition applies. After a user-confirmed discard, call `discardControlsEdits()` and then close. Call `drawControlsFooter()` outside the scrolling list for Apply and Discard.
- When using `feedMenuNavigation(menuOpen)`, disable the SDL3 ImGui backend's raw controller feed once after backend initialization via `ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_Manual, nullptr, 0)`. Call the adapter after the backend NewFrame and before `ImGui::NewFrame()`. Feed `false` when closing or when another widget owns navigation so ImGui gets release events. The adapter waits for controls held at open to be released. Alternatively, a custom host menu can read `menuActionsDown()` and implement its own navigation. Use one action path for each menu widget.
- For inline hints use `drawMenuPrompt(action, label)`. Use `glyphs()` for labels in another presentation layer. The default seat sentinel uses the last active input across connected pads and the keyboard. Explicit zero-based seat numbers select the corresponding gameplay device.

## Guest menus and gameplay HUD

The title builds `bb_hud_font.h` from its own disc with
[`extract_hud.py`](../../scripts/extract_hud.py). After installing the regular
menu fonts, call `billiards::hud::install(*atlas)` before uploading the atlas on
each resize. The two layers store the letter fill and its dark one-pixel edge.

Call `publishGameplayPrompts({scene, seat, cueBallInHand})` once per guest VBlank from the SLUS-00659 scene/seat detector. The last field is optional. If the detector returns a separate `cueBallInHand` flag, copy it into `state.prompts.cueBallInHand` before publishing. Pass `GameplayScene::Hidden` until input is known and during demos, loading, FMV, and other scenes without verified inputs.

Call `drawGameplayPrompts(drawList, min, max)` inside the host's ImGui HUD frame even with the host menu closed. Pass the untrimmed, centered **original 4:3 rectangle**, in ImGui coordinates. It is the full 2D menu picture in both Wide and Ultrawide and the original central HUD area for the wider table. Supply the same kind of rectangle for both. The code uses the captured 320×240 menu or 512×240 table coordinates internally. It needs neither a separate menu/game flag nor a second rectangle.

The prompt patch observes the original GP0 linked-list packets after the draw-area check and leaves the guest and its VRAM intact. The OpenGL present record carries that evidence with its framebuffer page when the renderer is threaded. The HUD only covers an original instruction when that frame has matching packet evidence and the title's current executable/mode matches. Original art stays visible on an unrecognized page or unsupported renderer.

| Supplied captures | Identification and replacement |
| --- | --- |
| `press_start`, `after_intro` | Original prompt sprite and its glow, TEX page 0x17 or 0xb7. The host draws the bound Start prompt within x60–260 / y164–188, above the credits. |
| `menu_practice`, `practice1` | Verified ordered 30-glyph sequence on TEX page 0x1d / CLUT 0x7fe1 at y204. The replacement stays in the footer, below the menu description. `menu4` and `practice2` have no matching footer. |
| `power1`, `power_change`, `power_gauge`, `shot1` | Exact 96×32 right-hand gauge SPRT (TEX page 0x8b / CLUT 0x7fc0 / UV 160,112). A PlayStation square binding keeps the full original sprite. Other bindings replace just the square at x242.3–260.6 / y200.5–210.65. POWER CHANGE, HARD and the bar stay in place. Long names move to the lower row. |
| `camera`, `camera_pan` | The camera pictogram and CAMERA text are original artwork. The exit button goes on the row below. |

Other table feedback is a single compact lower-left row at y220–238, below the camera badge and clear of the right-hand Ball In Hand label. The HUD requires the native OpenGL present path. FMV and CPU diagnostic presents do not carry the GPU proof. A freshly restored save needs the guest to redraw its prompt before the replacement can be identified.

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
3. Open the overlay using keyboard and controller. Navigate to controls with both, then check capture, release, Apply, Discard, close with pending edits and focus loss. Check that a captured or held button does not become a shot on resume.
4. At 480p and larger, compare title, Practice menu, table-select, live/stroke power gauge, camera and Ball In Hand in Wide and Ultrawide. Check that centered menu descriptions, credits, the live bar and HARD remain visible, and that the animated stroke has no legacy Square. Repeat controller and settings checks on Windows after the Linux integration passes.
