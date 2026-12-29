// Backstreet Billiards PC port by djultra64.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

struct ImDrawList;
struct ImVec2;

namespace billiards::input {

enum class Action : std::uint8_t {
    Up, Down, Left, Right,
    Confirm, Cancel, CueAngle, CueContact,
    Start, TopView, ZoomIn, ZoomOut, BallNumbers, FreeCamera,
    Count
};

using ActionMask = std::uint16_t;
constexpr std::size_t kActionCount = static_cast<std::size_t>(Action::Count);
static_assert(kActionCount <= sizeof(ActionMask) * 8);
constexpr int kMenuSeat = -1;
constexpr ActionMask actionBit(Action action) {
    return static_cast<ActionMask>(1u << static_cast<unsigned>(action));
}

enum class GlyphShape : std::uint8_t {
    Key, Button, Cross, Circle, Square, Triangle, Unbound
};

struct Glyph {
    GlyphShape shape = GlyphShape::Unbound;
    std::string label = "Unbound";
};

using Glyphs = std::array<Glyph, kActionCount>;

const char* actionName(Action action);
const char* bindingLabel(const Glyph& glyph);
// Zero-based PS1 seat, or kMenuSeat for the last active device across all seats.
Glyphs glyphs(int seat = kMenuSeat);
// A host menu that shows these prompts should use the same remapped action bits.
ActionMask menuActionsDown();
// Actions that reach the game's pad. A host row inside a game menu keeps the rest;
// a button kept that way stays away from the game until it is released.
void setGuestActions(ActionMask allowed);
// Call after the ImGui SDL backend's NewFrame and before ImGui::NewFrame.
// The host disables the backend's raw gamepad feeds when using this adapter.
void feedMenuNavigation(bool enabled);

struct OrbitInput {
    float x = 0;
    float y = 0;
    bool center = false;
    bool available = false;
};

// Read from the GL thread for a zero-based PS1 seat. Right/down are positive.
// center is consumed on read. Poll once per camera update for the active seat.
OrbitInput orbitInput(int seat);
// Pair with host overlay capture changes to suppress orbit immediately.
void setOrbitUiCaptured(bool captured);

enum class GameplayScene : std::uint8_t {
    Hidden, PressStart, Menu, BallPlacement, Aim, ShotPower, FreeCamera
};

struct GameplayPrompts {
    GameplayScene scene = GameplayScene::Hidden;
    int seat = 0;
    bool cueBallInHand = false;
};

// Publish from verified guest scene/turn hooks on the emulation thread.
void publishGameplayPrompts(GameplayPrompts prompts);

// Call inside the host's existing ImGui frame. drawMenuPrompt also needs a window.
void drawMenuPrompt(Action action, const char* label, int seat = kMenuSeat);
// Draw a single prompt at a host-defined position, for verified guest HUD call sites.
ImVec2 drawPrompt(ImDrawList& drawList, const ImVec2& position, const Glyph& glyph,
                  const char* label);
// Supply the untrimmed, centered 4:3 game rectangle in ImGui coordinates.
// The same rectangle anchors the original HUD on a wide table.
void drawGameplayPrompts(ImDrawList& drawList, const ImVec2& min, const ImVec2& max);

// These work inside an existing host controls window or tab. Closing is
// refused while edits are pending. An explicit discard allows closing.
void drawControlsEditor();
void drawControlsFooter();
bool closeControlsEditor();
bool controlsDirty();
void discardControlsEdits();
bool controlsCaptureActive();

} // namespace billiards::input
