// Backstreet Billiards PC port by djultra64.
#pragma once

#include "input.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <filesystem>
#include <utility>

namespace billiards::input::detail {

enum class Family : int { Automatic, Xbox, PlayStation, Nintendo };
enum class PadStyle { Generic, Xbox360, Xbox, PS3, PS4, PS5, Switch };
enum class PadKind : int { Default, None, Button, AxisPositive, AxisNegative };

struct PadBind {
    PadKind kind = PadKind::Default;
    int code = 0;
};

constexpr bool samePad(PadBind a, PadBind b) {
    return a.kind == b.kind && a.code == b.code;
}

struct Settings {
    Family family = Family::Automatic;
    std::array<SDL_Scancode, kActionCount> keys{};
    std::array<PadBind, kActionCount> pads{};
    PadBind orbitCenter;
};

struct ActionSpec {
    const char* label;
    std::uint16_t psxBit;
    SDL_Scancode key;
    SDL_GamepadButton button;
    PadBind alternate;
};

constexpr std::size_t index(Action action) {
    return static_cast<std::size_t>(action);
}

extern const std::array<ActionSpec, kActionCount> actionSpecs;

Settings defaultSettings();
bool sameGuestSettings(const Settings& a, const Settings& b);
bool sameSettings(const Settings& a, const Settings& b);
enum class SettingsError { None, Read, Directory, Save };
SettingsError readSettings(const std::filesystem::path& path, Settings& settings);
SettingsError writeSettings(const std::filesystem::path& path, const Settings& settings);
SettingsError readOrbitSettings(const std::filesystem::path& controlsPath, Settings& settings);
SettingsError writeOrbitSettings(const std::filesystem::path& controlsPath, PadBind center);
PadBind orbitCenterBinding(const Settings& settings);
bool orbitCenterConflicts(const Settings& settings);

enum class CaptureStage { Idle, Keyboard, Gamepad, Release };

struct EditorView {
    Settings draft;
    PadStyle style;
    bool dirty;
    CaptureStage capture;
    SettingsError error;
    bool capturingOrbitCenter = false;
};

enum class CaptureDevice { Keyboard, Gamepad };

EditorView editorView();
void beginCapture(Action action, CaptureDevice device);
void beginOrbitCenterCapture();
void cancelCapture();
void setDraftKey(Action action, SDL_Scancode key);
void setDraftPad(Action action, PadBind pad);
void setDraftOrbitCenter(PadBind pad);
void setDraftFamily(Family family);
void applyControlsEdits();
enum EmbeddedPrompt : std::uint8_t {
    EmbeddedStart = 1u << 0,
    EmbeddedMenu = 1u << 1,
    EmbeddedPower = 1u << 2
};

struct GameplayFrame {
    GameplayPrompts prompts;
    Glyphs bound;
    unsigned embedded;
    bool table;
    Glyph center;
    PadStyle style;
};

GameplayFrame gameplaySnapshot();
// Glyphs of the last device used, for the menus that every pad can control.
// Its scene and seat are not those of the match.
GameplayFrame menuSnapshot();
// The settings chord always belongs to P1, even when P2 is navigating.
struct MenuShortcut {
    Glyph first;
    Glyph second;
    PadStyle style = PadStyle::Generic;
};
MenuShortcut menuShortcutKeys();
bool presentingTable();

Glyph keyboardGlyph(SDL_Scancode key);
Glyph gamepadGlyph(PadStyle style, PadBind binding);
PadBind defaultPad(Action action);

} // namespace billiards::input::detail

// Called by patches/input/psxrecomp-controller.patch on the emulation thread.
extern "C" {
int bb_input_activate(int enabled);
void bb_input_shutdown();
int bb_input_event(const SDL_Event* event);
int bb_input_menu_chord();
SDL_Window* bb_psx_input_window();
SDL_Gamepad* bb_psx_assigned_gamepad(unsigned player);
int bb_psx_keyboard_usable();
}
