// Backstreet Billiards PC port by djultra64.
#include "input_detail.hpp"
#include "native/gauge.hpp"
#include "port/paths.hpp"

#include "host_overlay.h"
#include "mod_plugins.h"
#include "psx_memory.h"
#include "sio.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <map>
#include <mutex>
#include <optional>

namespace billiards::input {
namespace {

using namespace detail;

constexpr int kStickEnter = 16000;
constexpr int kStickRelease = 11000;
constexpr int kTriggerEnter = 15500;
constexpr int kTriggerRelease = 10500;
constexpr float kOrbitDeadZone = 0.18f;
constexpr int kOrbitActivityStep = 256;
constexpr std::uint64_t kOrbitAvailable = 1ull << 32;
constexpr std::uint64_t kOrbitCenter = 1ull << 33;
constexpr unsigned kOrbitGateShift = 34;
constexpr std::uint32_t kOrbitGateMask = (1u << (64 - kOrbitGateShift)) - 1;

struct PublishedOrbit {
    std::atomic<std::uint64_t> value{0};
};
std::array<PublishedOrbit, PSX_MAX_PLAYERS> orbitSamples;
// Bit 0 is capture, and the remaining bits invalidate snapshots on transitions.
std::atomic<std::uint32_t> orbitUiGate{0};

bool orbitSampleUsable(std::uint64_t value, std::uint32_t gate) {
    return !(gate & 1u) && (value & kOrbitAvailable) && (value >> kOrbitGateShift) == gate;
}

// CAROM2.EXE draws two vertically stacked 240-line buffers. Keep the
// identification on the back buffer it was drawn into until it is presented.
struct PromptPage {
    std::uint32_t drawFrame = 0;
    std::uint32_t menuHash = 0x811c9dc5u;
    unsigned menuGlyphs = 0;
    unsigned flags = 0;
};

std::array<PromptPage, 2> promptPages;
thread_local std::uint32_t presentedPrompts = 0;

int promptPageIndex(int y) {
    return y == 0 ? 0 : y == 240 ? 1 : -1;
}

struct Pad {
    SDL_Gamepad* handle = nullptr;
    PadStyle style = PadStyle::Generic;
    std::uint64_t lastActivity = 0;
    std::uint64_t lastGuestActivity = 0;
    std::array<bool, SDL_GAMEPAD_BUTTON_COUNT> availableButtons{};
    std::array<bool, SDL_GAMEPAD_AXIS_COUNT> availableAxes{};
    std::array<bool, SDL_GAMEPAD_BUTTON_COUNT> buttons{};
    std::array<int, SDL_GAMEPAD_AXIS_COUNT> axes{};
    std::array<std::int16_t, SDL_GAMEPAD_AXIS_COUNT> rawAxes{};
    int orbitActivityX = 0;
    int orbitActivityY = 0;
    bool orbitStickArmed = false;
    bool orbitCenterArmed = false;
};

struct Capture {
    std::optional<Action> action;  // Empty for the host-only camera action.
    CaptureDevice device;
};

struct PadRelease {
    SDL_JoystickID id;
    PadBind binding;
};

struct OrbitState {
    std::array<SDL_JoystickID, PSX_MAX_PLAYERS> routes{};
    std::uint32_t gate = 0;
    std::uint64_t pointerActivity = 0;
    bool sdkCaptured = false;
    bool horizontal = true;
    bool vertical = true;
    PadBind center{PadKind::None, 0};
};

struct State {
    std::mutex mutex;
    bool active = false;
    bool enumerated = false;
    bool focused = false;
    bool hasFocusedWindow = false;
    bool keyNamesReady = false;
    bool editorOpen = false;
    std::uint64_t activity = 0;
    std::uint64_t keyboardActivity = 0;
    std::map<SDL_JoystickID, Pad> pads;
    std::array<SDL_JoystickID, PSX_MAX_PLAYERS> assigned{};
    std::array<bool, SDL_SCANCODE_COUNT> keys{};
    std::array<std::string, SDL_SCANCODE_COUNT> keyNames;
    std::array<bool, PSX_MAX_PLAYERS> resuming{};
    std::array<ActionMask, PSX_MAX_PLAYERS> suppressed{};
    GameplayPrompts gameplay;
    std::filesystem::path settingsPath;
    Settings settings = defaultSettings();
    Settings draft = settings;
    std::optional<Capture> capture;
    std::optional<PadRelease> padRelease;
    SDL_Scancode keyRelease = SDL_SCANCODE_UNKNOWN;
    SettingsError settingsError = SettingsError::None;
    SettingsError orbitSettingsError = SettingsError::None;
    OrbitState orbit;
};

State& state() {
    static State instance;
    return instance;
}

PadStyle styleForType(SDL_GamepadType type) {
    switch (type) {
    case SDL_GAMEPAD_TYPE_XBOX360: return PadStyle::Xbox360;
    case SDL_GAMEPAD_TYPE_XBOXONE: return PadStyle::Xbox;
    case SDL_GAMEPAD_TYPE_PS3: return PadStyle::PS3;
    case SDL_GAMEPAD_TYPE_PS4: return PadStyle::PS4;
    case SDL_GAMEPAD_TYPE_PS5: return PadStyle::PS5;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return PadStyle::Switch;
    default: return PadStyle::Generic;
    }
}

PadStyle padStyle(SDL_Gamepad* handle) {
    const auto hardware = styleForType(SDL_GetRealGamepadType(handle));
    if (hardware != PadStyle::Generic) return hardware;
    const auto mapped = styleForType(SDL_GetGamepadType(handle));
    if (mapped != PadStyle::Generic) return mapped;

    // SDL can supply a face layout even if the controller is absent from its
    // hardware list. ABXY is also SDL's default, so require a matching name
    // before assigning Xbox labels to a device with no other identification.
    const auto south = SDL_GetGamepadButtonLabel(handle, SDL_GAMEPAD_BUTTON_SOUTH);
    const auto west = SDL_GetGamepadButtonLabel(handle, SDL_GAMEPAD_BUTTON_WEST);
    if (south == SDL_GAMEPAD_BUTTON_LABEL_CROSS && west == SDL_GAMEPAD_BUTTON_LABEL_SQUARE)
        return PadStyle::PS4;
    if (south == SDL_GAMEPAD_BUTTON_LABEL_B && west == SDL_GAMEPAD_BUTTON_LABEL_Y)
        return PadStyle::Switch;
    const char* name = SDL_GetGamepadName(handle);
    if (name && south == SDL_GAMEPAD_BUTTON_LABEL_A && west == SDL_GAMEPAD_BUTTON_LABEL_X &&
        (SDL_strcasestr(name, "x-box") || SDL_strcasestr(name, "xbox") ||
         SDL_strcasestr(name, "xinput"))) {
        return SDL_strcasestr(name, "360") ? PadStyle::Xbox360 : PadStyle::Xbox;
    }
    return PadStyle::Generic;
}

PadStyle effectiveStyle(Family family, PadStyle detected) {
    switch (family) {
    case Family::Xbox:
        return detected == PadStyle::Xbox360 ? detected : PadStyle::Xbox;
    case Family::PlayStation:
        return detected == PadStyle::PS3 || detected == PadStyle::PS5 ? detected : PadStyle::PS4;
    case Family::Nintendo: return PadStyle::Switch;
    case Family::Automatic: return detected;
    }
    return detected;
}

int axisDirection(int axis, int raw, int previous) {
    const bool trigger = axis >= SDL_GAMEPAD_AXIS_LEFT_TRIGGER;
    const int enter = trigger ? kTriggerEnter : kStickEnter;
    const int release = trigger ? kTriggerRelease : kStickRelease;
    if (raw >= (previous == 1 ? release : enter)) return 1;
    if (!trigger && raw <= -(previous == -1 ? release : enter)) return -1;
    return 0;
}

float normalizedStick(int raw) {
    return raw / (raw < 0 ? 32768.0f : 32767.0f);
}

bool outsideOrbitDeadZone(int rawX, int rawY) {
    const float x = normalizedStick(rawX);
    const float y = normalizedStick(rawY);
    return x * x + y * y > kOrbitDeadZone * kOrbitDeadZone;
}

bool orbitStickMoved(Pad& pad, int axis) {
    if (axis != SDL_GAMEPAD_AXIS_RIGHTX && axis != SDL_GAMEPAD_AXIS_RIGHTY) return false;
    const int x = pad.rawAxes[SDL_GAMEPAD_AXIS_RIGHTX];
    const int y = pad.rawAxes[SDL_GAMEPAD_AXIS_RIGHTY];
    const bool outside = outsideOrbitDeadZone(x, y);
    const bool moved = outside && (!outsideOrbitDeadZone(pad.orbitActivityX, pad.orbitActivityY) ||
                                   std::abs(x - pad.orbitActivityX) >= kOrbitActivityStep ||
                                   std::abs(y - pad.orbitActivityY) >= kOrbitActivityStep);
    if (moved || !outside) {
        pad.orbitActivityX = x;
        pad.orbitActivityY = y;
    }
    return moved;
}

void pollPad(Pad& pad) {
    for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i)
        pad.buttons[i] = pad.availableButtons[i] &&
                         SDL_GetGamepadButton(pad.handle, static_cast<SDL_GamepadButton>(i));
    for (int i = 0; i < SDL_GAMEPAD_AXIS_COUNT; ++i) {
        pad.rawAxes[i] = pad.availableAxes[i]
            ? SDL_GetGamepadAxis(pad.handle, static_cast<SDL_GamepadAxis>(i)) : 0;
        pad.axes[i] = pad.availableAxes[i] ? axisDirection(i, pad.rawAxes[i], pad.axes[i]) : 0;
    }
}

void refreshMapping(Pad& pad) {
    pad.style = padStyle(pad.handle);
    for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i)
        pad.availableButtons[i] = SDL_GamepadHasButton(pad.handle, static_cast<SDL_GamepadButton>(i));
    for (int i = 0; i < SDL_GAMEPAD_AXIS_COUNT; ++i)
        pad.availableAxes[i] = SDL_GamepadHasAxis(pad.handle, static_cast<SDL_GamepadAxis>(i));
    pad.axes.fill(0);
    pollPad(pad);
    pad.orbitActivityX = pad.rawAxes[SDL_GAMEPAD_AXIS_RIGHTX];
    pad.orbitActivityY = pad.rawAxes[SDL_GAMEPAD_AXIS_RIGHTY];
    pad.orbitStickArmed = pad.orbitCenterArmed = false;
}

Pad* ensurePad(State& s, SDL_JoystickID id) {
    if (!id) return nullptr;
    const auto existing = s.pads.find(id);
    if (existing != s.pads.end()) return &existing->second;

    SDL_Gamepad* handle = SDL_OpenGamepad(id);
    if (!handle) return nullptr;
    Pad& pad = s.pads[id];
    pad.handle = handle;
    refreshMapping(pad);
    return &pad;
}

void enumeratePads(State& s) {
    if (s.enumerated || !(SDL_WasInit(SDL_INIT_GAMEPAD) & SDL_INIT_GAMEPAD)) return;
    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (!ids) return;
    for (int i = 0; i < count; ++i) ensurePad(s, ids[i]);
    SDL_free(ids);
    s.enumerated = true;
}

void updateKeyNames(State& s);

void initializeKeyLayout(State& s) {
    if (!s.keyNamesReady && bb_psx_input_window() && SDL_WasInit(SDL_INIT_VIDEO))
        updateKeyNames(s);
}

void synchronizeRoutes(State& s) {
    initializeKeyLayout(s);
    enumeratePads(s);
    for (auto it = s.pads.begin(); it != s.pads.end();) {
        if (SDL_GamepadConnected(it->second.handle)) {
            ++it;
        } else {
            if (s.padRelease && s.padRelease->id == it->first) s.padRelease.reset();
            SDL_CloseGamepad(it->second.handle);
            it = s.pads.erase(it);
        }
    }
    for (unsigned i = 0; i < s.assigned.size(); ++i) {
        SDL_Gamepad* handle = bb_psx_assigned_gamepad(i);
        s.assigned[i] = handle && SDL_GamepadConnected(handle) ? SDL_GetGamepadID(handle) : 0;
        ensurePad(s, s.assigned[i]);
    }
}

Pad* assignedPad(State& s, unsigned seat) {
    const auto pad = s.pads.find(s.assigned[seat]);
    return pad == s.pads.end() ? nullptr : &pad->second;
}

std::uint64_t padActivity(const Pad& pad, bool guest) {
    return guest ? pad.lastGuestActivity : pad.lastActivity;
}

Pad* latestPad(State& s, bool primaryOnly, bool guest = false) {
    Pad* latest = nullptr;
    for (auto& [id, pad] : s.pads) {
        if (primaryOnly && std::find(s.assigned.begin() + 1, s.assigned.end(), id) != s.assigned.end())
            continue;
        if (!latest || padActivity(pad, guest) > padActivity(*latest, guest)) latest = &pad;
    }
    return latest;
}

Pad* primaryPad(State& s, bool guest = false) {
    Pad* last = latestPad(s, true, guest);
    if (last && padActivity(*last, guest)) return last;
    if (Pad* assigned = assignedPad(s, 0)) return assigned;
    return last;
}

struct Device {
    bool keyboard;
    Pad* pad;
};

Device promptDevice(State& s, int seat) {
    if (seat > 0 && static_cast<std::size_t>(seat) < s.assigned.size())
        return {false, assignedPad(s, static_cast<unsigned>(seat))};
    Pad* pad = seat == kMenuSeat ? latestPad(s, false) : primaryPad(s);
    if (seat == kMenuSeat && (!pad || !pad->lastActivity)) {
        if (Pad* primary = primaryPad(s)) pad = primary;
    }
    if (pad && (!s.keyboardActivity || pad->lastActivity > s.keyboardActivity)) return {false, pad};
    return {true, nullptr};
}

bool validKey(int key) {
    return key > SDL_SCANCODE_UNKNOWN && key < SDL_SCANCODE_COUNT;
}

void updateKeyNames(State& s) {
    // SDL's scancode names are available without a video keymap. Once video
    // is up, prefer the character printed by the user's configured layout.
    const bool videoReady = SDL_WasInit(SDL_INIT_VIDEO) != 0;
    for (int i = 1; i < SDL_SCANCODE_COUNT; ++i) {
        const auto scancode = static_cast<SDL_Scancode>(i);
        const char* name = nullptr;
        if (videoReady) {
            const auto key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false);
            if (key != SDLK_UNKNOWN) name = SDL_GetKeyName(key);
        }
        if (!name || !*name) name = SDL_GetScancodeName(scancode);
        s.keyNames[i] = name && *name ? name : "";
    }
    s.keyNamesReady = videoReady && bb_psx_input_window();
}

std::string fallbackKeyName(SDL_Scancode scancode) {
    if (scancode >= SDL_SCANCODE_A && scancode <= SDL_SCANCODE_Z)
        return std::string(1, static_cast<char>('A' + scancode - SDL_SCANCODE_A));
    if (scancode >= SDL_SCANCODE_1 && scancode <= SDL_SCANCODE_9)
        return std::string(1, static_cast<char>('1' + scancode - SDL_SCANCODE_1));
    if (scancode >= SDL_SCANCODE_F1 && scancode <= SDL_SCANCODE_F12)
        return "F" + std::to_string(scancode - SDL_SCANCODE_F1 + 1);
    if (scancode >= SDL_SCANCODE_F13 && scancode <= SDL_SCANCODE_F24)
        return "F" + std::to_string(scancode - SDL_SCANCODE_F13 + 13);
    switch (scancode) {
    case SDL_SCANCODE_0: return "0";
    case SDL_SCANCODE_RETURN: return "Enter";
    case SDL_SCANCODE_TAB: return "Tab";
    case SDL_SCANCODE_SPACE: return "Space";
    case SDL_SCANCODE_ESCAPE: return "Esc";
    case SDL_SCANCODE_UP: return "Up";
    case SDL_SCANCODE_DOWN: return "Down";
    case SDL_SCANCODE_LEFT: return "Left";
    case SDL_SCANCODE_RIGHT: return "Right";
    default: return "Key " + std::to_string(scancode);
    }
}

Glyph keyGlyph(const State& s, SDL_Scancode scancode) {
    if (!validKey(scancode)) return {};
    const auto& label = s.keyNames[scancode];
    return {GlyphShape::Key, label.empty() ? fallbackKeyName(scancode) : label};
}

bool available(const Pad& pad, PadBind bind) {
    switch (bind.kind) {
    case PadKind::Button: return pad.availableButtons[bind.code];
    case PadKind::AxisNegative:
    case PadKind::AxisPositive: return pad.availableAxes[bind.code];
    default: return false;
    }
}

bool held(const Pad& pad, PadBind bind) {
    switch (bind.kind) {
    case PadKind::Button: return pad.buttons[bind.code];
    case PadKind::AxisPositive: return pad.axes[bind.code] == 1;
    case PadKind::AxisNegative: return pad.axes[bind.code] == -1;
    default: return false;
    }
}

struct PadBindings {
    PadBind primary;
    PadBind alternate;
};

PadBindings bindingsFor(const Settings& settings, Action action) {
    const PadBind bind = settings.pads[index(action)];
    if (bind.kind != PadKind::Default) return {bind, {PadKind::None, 0}};
    return {defaultPad(action), actionSpecs[index(action)].alternate};
}

bool reservedByGuest(const Settings& settings, PadBind control) {
    if (control.kind == PadKind::None) return false;
    const auto matches = [control](PadBind bind) {
        if (control.code != bind.code) return false;
        if (control.kind == PadKind::Button) return bind.kind == PadKind::Button;
        return bind.kind == PadKind::AxisPositive || bind.kind == PadKind::AxisNegative;
    };
    for (std::size_t i = 0; i < kActionCount; ++i) {
        const auto binds = bindingsFor(settings, static_cast<Action>(i));
        if (matches(binds.primary) || matches(binds.alternate)) return true;
    }
    return false;
}

void updateOrbitBindings(State& s) {
    s.orbit.horizontal = !reservedByGuest(s.settings, {PadKind::AxisPositive, SDL_GAMEPAD_AXIS_RIGHTX});
    s.orbit.vertical = !reservedByGuest(s.settings, {PadKind::AxisPositive, SDL_GAMEPAD_AXIS_RIGHTY});
    const PadBind center = orbitCenterBinding(s.settings);
    s.orbit.center = reservedByGuest(s.settings, center) ? PadBind{PadKind::None, 0} : center;
}

ActionMask actionsDown(const State& s, bool keyboard, const Pad* pad) {
    ActionMask result = 0;
    for (std::size_t i = 0; i < kActionCount; ++i) {
        const auto action = static_cast<Action>(i);
        const auto key = s.settings.keys[i];
        const PadBindings binds = bindingsFor(s.settings, action);
        if ((keyboard && validKey(key) && s.keys[key]) ||
            (pad && (held(*pad, binds.primary) || held(*pad, binds.alternate))))
            result |= actionBit(action);
    }
    return result;
}

Glyphs makeGlyphs(State& s, int seat) {
    Glyphs result{};
    const Device device = promptDevice(s, seat);
    for (std::size_t i = 0; i < result.size(); ++i) {
        if (device.keyboard) {
            result[i] = keyGlyph(s, s.settings.keys[i]);
        } else if (device.pad) {
            const PadBindings binds = bindingsFor(s.settings, static_cast<Action>(i));
            const PadBind preferred = available(*device.pad, binds.primary) ? binds.primary : binds.alternate;
            if (available(*device.pad, preferred))
                result[i] = gamepadGlyph(effectiveStyle(s.settings.family, device.pad->style), preferred);
        }
    }
    return result;
}

void inhibitHeldOnResume(State& s) {
    native::clearConfirm();
    s.resuming.fill(true);
}

CaptureStage captureStage(const State& s) {
    if (s.capture)
        return s.capture->device == CaptureDevice::Keyboard ? CaptureStage::Keyboard : CaptureStage::Gamepad;
    if (s.padRelease || s.keyRelease != SDL_SCANCODE_UNKNOWN) return CaptureStage::Release;
    return CaptureStage::Idle;
}

void inhibitOrbit(State& s) {
    s.orbit.routes.fill(0);
    for (auto& entry : s.pads) {
        auto& pad = entry.second;
        pad.orbitStickArmed = pad.orbitCenterArmed = false;
    }
    for (auto& sample : orbitSamples) sample.value.store(0, std::memory_order_relaxed);
}

std::uint32_t synchronizeOrbitGate(State& s) {
    const auto gate = orbitUiGate.load(std::memory_order_acquire);
    if (gate != s.orbit.gate) {
        s.orbit.gate = gate;
        inhibitOrbit(s);
    }
    return gate;
}

bool orbitEnabled(const State& s, std::uint32_t gate) {
    return s.active && s.focused && !s.orbit.sdkCaptured && !(gate & 1u) &&
           captureStage(s) == CaptureStage::Idle;
}

void trackOrbitRelease(const OrbitState& orbit, Pad& pad) {
    const int x = orbit.horizontal && pad.availableAxes[SDL_GAMEPAD_AXIS_RIGHTX]
        ? pad.rawAxes[SDL_GAMEPAD_AXIS_RIGHTX] : 0;
    const int y = orbit.vertical && pad.availableAxes[SDL_GAMEPAD_AXIS_RIGHTY]
        ? pad.rawAxes[SDL_GAMEPAD_AXIS_RIGHTY] : 0;
    pad.orbitStickArmed |= !outsideOrbitDeadZone(x, y);
    if (available(pad, orbit.center) && !held(pad, orbit.center)) pad.orbitCenterArmed = true;
}

void publishOrbit(State& s) {
    const auto gate = synchronizeOrbitGate(s);
    if (!orbitEnabled(s, gate)) {
        inhibitOrbit(s);
        return;
    }

    Pad* primary = primaryPad(s);
    const auto desktopActivity = std::max(s.keyboardActivity, s.orbit.pointerActivity);
    if (primary && desktopActivity && desktopActivity >= primary->lastActivity) primary = nullptr;

    for (unsigned seat = 0; seat < s.assigned.size(); ++seat) {
        Pad* pad = seat == 0 ? primary : assignedPad(s, seat);
        const SDL_JoystickID id = pad ? SDL_GetGamepadID(pad->handle) : 0;
        auto& route = s.orbit.routes[seat];
        auto& sample = orbitSamples[seat].value;
        if (route != id) {
            route = id;
            sample.store(0, std::memory_order_relaxed);
        }
        if (!id) continue;

        const bool horizontal = s.orbit.horizontal && pad->availableAxes[SDL_GAMEPAD_AXIS_RIGHTX];
        const bool vertical = s.orbit.vertical && pad->availableAxes[SDL_GAMEPAD_AXIS_RIGHTY];
        const bool canCenter = available(*pad, s.orbit.center);
        if (!horizontal && !vertical && !canCenter) {
            sample.store(0, std::memory_order_relaxed);
            continue;
        }

        const bool centerDown = canCenter && held(*pad, s.orbit.center);
        const bool centerEdge = centerDown && pad->orbitCenterArmed;
        if (centerDown) pad->orbitCenterArmed = false;
        const int x = horizontal && pad->orbitStickArmed ? pad->rawAxes[SDL_GAMEPAD_AXIS_RIGHTX] : 0;
        const int y = vertical && pad->orbitStickArmed ? pad->rawAxes[SDL_GAMEPAD_AXIS_RIGHTY] : 0;
        const auto value = (std::uint64_t{gate} << kOrbitGateShift) | kOrbitAvailable
            | (static_cast<std::uint64_t>(y + 32768) << 16)
            | static_cast<std::uint64_t>(x + 32768)
            | (centerEdge ? kOrbitCenter : 0ull);
        // Preserve an unread press, but do not recreate one consumed by GL.
        auto previous = sample.load(std::memory_order_relaxed);
        for (;;) {
            const auto next = value | (previous & kOrbitCenter);
            if ((!centerEdge && previous == next) ||
                sample.compare_exchange_strong(previous, next, std::memory_order_release,
                                               std::memory_order_relaxed)) break;
        }
    }

    // Track releases even on pads that are currently inactive. The event that
    // makes one of them active can then use its first stick move or click.
    for (auto& entry : s.pads) trackOrbitRelease(s.orbit, entry.second);
}

void clearCapture(State& s) {
    s.capture.reset();
    s.padRelease.reset();
    s.keyRelease = SDL_SCANCODE_UNKNOWN;
}

void loseFocus(State& s) {
    s.focused = false;
    s.keys.fill(false);
    clearCapture(s);
    inhibitHeldOnResume(s);
    inhibitOrbit(s);
}

bool updateFocus(State& s) {
    SDL_Window* window = bb_psx_input_window();
    const bool focused = window && SDL_GetKeyboardFocus() == window;
    if (s.focused && !focused) loseFocus(s);
    if (focused && !s.hasFocusedWindow) {
        updateKeyNames(s);
        s.hasFocusedWindow = true;
    }
    s.focused = focused;
    return focused;
}

void prepareOrbitEvent(State& s, Pad& pad) {
    updateFocus(s);
    const auto gate = synchronizeOrbitGate(s);
    // After capture, inspect the previous state before this event can move
    // a neutral stick out of the dead zone or press the center button.
    if (orbitEnabled(s, gate)) trackOrbitRelease(s.orbit, pad);
}

bool notePadActivity(State& s, Pad& pad, bool guest) {
    // An offscreen window can stay unfocused for its entire lifetime.
    // Learn which glyphs to show before focus without enabling gameplay.
    if (s.focused || !s.hasFocusedWindow) {
        pad.lastActivity = ++s.activity;
        // A gentle turn updates the prompts without changing the PS1 input route.
        if (guest) pad.lastGuestActivity = pad.lastActivity;
    }
    return s.focused;
}

void sampleKeyboard(State& s) {
    s.keys.fill(false);
    if (!bb_psx_keyboard_usable()) return;
    int count = 0;
    const bool* keys = SDL_GetKeyboardState(&count);
    const int limit = std::min(count, static_cast<int>(s.keys.size()));
    if (keys) std::copy_n(keys, limit, s.keys.begin());
}

int transform(const PSXModPadFrame* frame, PSXModPadOutput* out) {
    if (frame->host_flags & PSX_MOD_PAD_HOST_SOURCE || frame->player >= PSX_MAX_PLAYERS)
        return 0;
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.active) return 0;
    synchronizeRoutes(s);
    const auto seat = frame->player;
    out->buttons = 0xffff;
    out->lx = out->ly = out->rx = out->ry = 0x80;
    if (out->type != PSX_MOD_PAD_DUALSHOCK) out->type = PSX_MOD_PAD_DIGITAL;

    s.orbit.sdkCaptured = psx_host_ui_capture_active() != 0;
    if (!updateFocus(s) || s.orbit.sdkCaptured || captureStage(s) != CaptureStage::Idle) {
        inhibitHeldOnResume(s);
        publishOrbit(s);
        return 1;
    }
    Pad* pad = seat == 0 ? primaryPad(s, true) : assignedPad(s, seat);
    if (pad) pollPad(*pad);
    if (seat == 0) sampleKeyboard(s);
    const ActionMask heldNow = actionsDown(s, seat == 0, pad);
    if (s.resuming[seat]) {
        s.suppressed[seat] = heldNow;
        s.resuming[seat] = false;
    }
    s.suppressed[seat] &= heldNow;
    const ActionMask guest = heldNow & ~s.suppressed[seat];
    native::sampleConfirm(seat, (guest & actionBit(Action::Confirm)) != 0, true);
    for (std::size_t i = 0; i < kActionCount; ++i) {
        if (guest & actionBit(static_cast<Action>(i))) out->buttons &= ~actionSpecs[i].psxBit;
    }
    publishOrbit(s);
    return 1;
}

bool capturePadControl(State& s, SDL_JoystickID id, PadBind binding) {
    if (!s.capture || s.capture->device != CaptureDevice::Gamepad) return false;
    if (s.capture->action) {
        s.draft.pads[index(*s.capture->action)] = binding;
    } else {
        if (binding.kind != PadKind::Button) return false;
        s.draft.orbitCenter = binding;
    }
    s.capture.reset();
    s.padRelease = PadRelease{id, binding};
    inhibitHeldOnResume(s);
    return true;
}

int observeEvent(State& s, const SDL_Event& event) {
    if (!s.active) return 0;
    switch (event.type) {
    case SDL_EVENT_GAMEPAD_ADDED:
        ensurePad(s, event.gdevice.which);
        return 0;
    case SDL_EVENT_GAMEPAD_REMOVED: {
        native::clearConfirm();
        if (s.padRelease && s.padRelease->id == event.gdevice.which) s.padRelease.reset();
        const auto pad = s.pads.find(event.gdevice.which);
        if (pad != s.pads.end()) {
            SDL_CloseGamepad(pad->second.handle);
            s.pads.erase(pad);
        }
        return 0;
    }
    case SDL_EVENT_GAMEPAD_REMAPPED:
        if (Pad* pad = ensurePad(s, event.gdevice.which)) refreshMapping(*pad);
        if (s.padRelease && s.padRelease->id == event.gdevice.which) s.padRelease.reset();
        for (unsigned seat = 0; seat < s.assigned.size(); ++seat) {
            if (s.orbit.routes[seat] == event.gdevice.which) {
                s.orbit.routes[seat] = 0;
                orbitSamples[seat].value.store(0, std::memory_order_relaxed);
            }
        }
        return 0;
    case SDL_EVENT_KEYMAP_CHANGED:
        updateKeyNames(s);
        return 0;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        if (SDL_Window* window = bb_psx_input_window();
            window && SDL_GetWindowID(window) == event.window.windowID)
            loseFocus(s);
        return 0;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        updateFocus(s);
        return 0;
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP: {
        SDL_Window* window = bb_psx_input_window();
        if (!window || event.key.windowID != SDL_GetWindowID(window) ||
            !updateFocus(s) || !validKey(event.key.scancode))
            return 0;
        const bool down = event.type == SDL_EVENT_KEY_DOWN;
        s.keys[event.key.scancode] = down;
        if (!down && s.keyRelease == event.key.scancode) {
            s.keyRelease = SDL_SCANCODE_UNKNOWN;
            return 1;
        }
        if (down && s.keyRelease == event.key.scancode) return 1;
        if (!down || event.key.repeat) return 0;
        s.keyboardActivity = ++s.activity;
        if (s.capture && (s.capture->device == CaptureDevice::Keyboard ||
                          event.key.scancode == SDL_SCANCODE_ESCAPE)) {
            if (s.capture->action && event.key.scancode != SDL_SCANCODE_ESCAPE)
                s.draft.keys[index(*s.capture->action)] = event.key.scancode;
            s.capture.reset();
            s.keyRelease = event.key.scancode;
            inhibitHeldOnResume(s);
            return 1;
        }
        return 0;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_WHEEL: {
        if (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.x == 0 && event.wheel.y == 0)
            return 0;
        const auto windowId = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN
            ? event.button.windowID : event.wheel.windowID;
        if (SDL_Window* window = bb_psx_input_window();
            window && windowId == SDL_GetWindowID(window) && updateFocus(s))
            s.orbit.pointerActivity = ++s.activity;
        return 0;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        const int button = event.gbutton.button;
        if (button >= SDL_GAMEPAD_BUTTON_COUNT) return 0;
        Pad* pad = ensurePad(s, event.gbutton.which);
        if (!pad) return 0;

        prepareOrbitEvent(s, *pad);
        const bool down = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        pad->buttons[button] = down;
        if (!down && s.padRelease && s.padRelease->id == event.gbutton.which &&
            s.padRelease->binding.kind == PadKind::Button && s.padRelease->binding.code == button)
            s.padRelease.reset();
        if (!down || !notePadActivity(s, *pad, true)) return 0;
        return capturePadControl(s, event.gbutton.which, {PadKind::Button, button});
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        const int axis = event.gaxis.axis;
        if (axis >= SDL_GAMEPAD_AXIS_COUNT) return 0;
        Pad* pad = ensurePad(s, event.gaxis.which);
        if (!pad) return 0;

        prepareOrbitEvent(s, *pad);
        const int previous = pad->axes[axis];
        pad->rawAxes[axis] = event.gaxis.value;
        const int direction = axisDirection(axis, event.gaxis.value, previous);
        pad->axes[axis] = direction;
        if (s.padRelease && s.padRelease->id == event.gaxis.which &&
            s.padRelease->binding.kind != PadKind::Button &&
            s.padRelease->binding.code == axis && !held(*pad, s.padRelease->binding))
            s.padRelease.reset();
        const bool digitalActivity = direction && direction != previous;
        const bool orbitActivity = orbitStickMoved(*pad, axis);
        if ((!digitalActivity && !orbitActivity) || !notePadActivity(s, *pad, digitalActivity) ||
            !digitalActivity) return 0;
        const PadKind kind = direction > 0 ? PadKind::AxisPositive : PadKind::AxisNegative;
        return capturePadControl(s, event.gaxis.which, {kind, axis});
    }
    default: return 0;
    }
}

void reset(State& s) {
    native::clearConfirm();
    inhibitOrbit(s);
    if (s.active) {
        for (unsigned i = 0; i < s.assigned.size(); ++i)
            psx_mod_set_pad_transform(i, nullptr);
    }
    for (const auto& entry : s.pads) SDL_CloseGamepad(entry.second.handle);
    s.pads.clear();
    s.active = s.enumerated = s.focused = s.hasFocusedWindow = s.keyNamesReady = s.editorOpen = false;
    s.activity = s.keyboardActivity = 0;
    s.gameplay = {};
    clearCapture(s);
    s.assigned.fill(0);
    s.keys.fill(false);
    s.resuming.fill(false);
    s.suppressed.fill(0);
    s.orbit = {};
}

} // namespace

const char* actionName(Action action) {
    if (index(action) >= kActionCount) return "";
    return actionSpecs[index(action)].label;
}

Glyphs glyphs(int seat) {
    State& s = state();
    std::lock_guard lock(s.mutex);
    return makeGlyphs(s, seat);
}

detail::MenuShortcut detail::menuShortcutKeys() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    const Device device = promptDevice(s, 0);
    if (device.keyboard || !device.pad ||
        !device.pad->availableButtons[SDL_GAMEPAD_BUTTON_BACK] ||
        !device.pad->availableButtons[SDL_GAMEPAD_BUTTON_LEFT_STICK])
        return {Glyph{GlyphShape::Key, "F10"}, Glyph{}};
    const auto style = effectiveStyle(s.settings.family, device.pad->style);
    return {gamepadGlyph(style, {PadKind::Button, SDL_GAMEPAD_BUTTON_BACK}),
            gamepadGlyph(style, {PadKind::Button, SDL_GAMEPAD_BUTTON_LEFT_STICK}), style};
}

std::string menuShortcut() {
    const auto keys = detail::menuShortcutKeys();
    if (keys.second.shape == GlyphShape::Unbound) return keys.first.label;
    return keys.first.label + " + " + keys.second.label;
}

ActionMask menuActionsDown() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.active || !s.focused || captureStage(s) != CaptureStage::Idle) return 0;
    const Device device = promptDevice(s, kMenuSeat);
    return actionsDown(s, device.keyboard, device.pad);
}

OrbitInput orbitInput(int seat) {
    if (seat < 0 || static_cast<std::size_t>(seat) >= orbitSamples.size()) return {};
    const auto gate = orbitUiGate.load(std::memory_order_acquire);
    if (gate & 1u) return {};

    auto& sample = orbitSamples[static_cast<unsigned>(seat)].value;
    auto value = sample.load(std::memory_order_acquire);
    if (value & kOrbitCenter) value = sample.fetch_and(~kOrbitCenter, std::memory_order_acquire);
    if (!orbitSampleUsable(value, gate) ||
        orbitUiGate.load(std::memory_order_acquire) != gate) return {};

    const float x = normalizedStick(static_cast<int>(value & 0xffffu) - 32768);
    const float y = normalizedStick(static_cast<int>((value >> 16) & 0xffffu) - 32768);
    const bool center = (value & kOrbitCenter) != 0;
    const float lengthSquared = x * x + y * y;
    if (lengthSquared <= kOrbitDeadZone * kOrbitDeadZone) return {0, 0, center, true};

    const float length = std::sqrt(lengthSquared);
    const float t = (std::min(length, 1.0f) - kOrbitDeadZone) / (1.0f - kOrbitDeadZone);
    const float scale = t * (0.75f + 0.25f * t) / length;
    return {x * scale, y * scale, center, true};
}

void setOrbitUiCaptured(bool captured) {
    const auto bit = static_cast<std::uint32_t>(captured);
    auto gate = orbitUiGate.load(std::memory_order_relaxed);
    while ((gate & 1u) != bit) {
        const auto next = (((gate & ~1u) + 2u) & kOrbitGateMask) | bit;
        if (orbitUiGate.compare_exchange_strong(gate, next, std::memory_order_release,
                                                std::memory_order_relaxed)) break;
    }
}

void publishGameplayPrompts(GameplayPrompts prompts) {
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (s.gameplay.seat != prompts.seat ||
        (s.gameplay.scene != GameplayScene::Hidden && prompts.scene == GameplayScene::Hidden)) {
        for (auto& sample : orbitSamples) sample.value.fetch_and(~kOrbitCenter, std::memory_order_relaxed);
    }
    s.gameplay = prompts;
}

namespace detail {

bool orbitCenterConflicts(const Settings& settings) {
    return reservedByGuest(settings, orbitCenterBinding(settings));
}

bool presentingTable() {
    return (presentedPrompts & (1u << 25)) != 0;
}

GameplayFrame gameplaySnapshot() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    const auto frame = presentedPrompts;
    const GameplayPrompts prompts{
        static_cast<GameplayScene>((frame >> 8) & 0xffu),
        static_cast<int>((frame >> 16) & 0xffu) - 1,
        (frame & (1u << 24)) != 0
    };
    Glyph center;
    const auto device = promptDevice(s, prompts.seat);
    const auto style = effectiveStyle(s.settings.family, device.pad ? device.pad->style : PadStyle::Generic);
    if (prompts.seat >= 0 && static_cast<std::size_t>(prompts.seat) < s.assigned.size()) {
        const auto seat = static_cast<unsigned>(prompts.seat);
        const auto gate = orbitUiGate.load(std::memory_order_acquire);
        const auto sample = orbitSamples[seat].value.load(std::memory_order_acquire);
        const auto pad = s.pads.find(s.orbit.routes[seat]);
        if (orbitSampleUsable(sample, gate) && pad != s.pads.end() && available(pad->second, s.orbit.center))
            center = gamepadGlyph(effectiveStyle(s.settings.family, pad->second.style), s.orbit.center);
    }
    return {prompts, makeGlyphs(s, prompts.seat), frame & 0x0fu, presentingTable(), std::move(center), style};
}

GameplayFrame menuSnapshot() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    const auto device = promptDevice(s, kMenuSeat);
    const auto style = effectiveStyle(s.settings.family, device.pad ? device.pad->style : PadStyle::Generic);
    return {{GameplayScene::Menu, kMenuSeat}, makeGlyphs(s, kMenuSeat), 0, presentingTable(), Glyph{}, style};
}

Glyph keyboardGlyph(SDL_Scancode scancode) {
    State& s = state();
    std::lock_guard lock(s.mutex);
    return keyGlyph(s, scancode);
}

EditorView editorView() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.editorOpen) {
        s.editorOpen = true;
        s.draft = s.settings;
    }
    const Pad* pad = latestPad(s, false);
    const PadStyle style = effectiveStyle(s.draft.family, pad ? pad->style : PadStyle::Generic);
    const auto error = s.settingsError != SettingsError::None ? s.settingsError : s.orbitSettingsError;
    const bool orbitCapture = s.capture && !s.capture->action;
    return {s.draft, style, !sameSettings(s.draft, s.settings), captureStage(s), error, orbitCapture};
}

void beginCapture(Action action, CaptureDevice device) {
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (captureStage(s) == CaptureStage::Idle) {
        s.capture = Capture{action, device};
        inhibitOrbit(s);
    }
}

void beginOrbitCenterCapture() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (captureStage(s) == CaptureStage::Idle) {
        s.capture = Capture{std::nullopt, CaptureDevice::Gamepad};
        inhibitOrbit(s);
    }
}

void cancelCapture() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (s.capture) s.capture.reset();
}

void setDraftKey(Action action, SDL_Scancode key) {
    State& s = state();
    std::lock_guard lock(s.mutex);
    s.draft.keys[index(action)] = key;
}

void setDraftPad(Action action, PadBind pad) {
    State& s = state();
    std::lock_guard lock(s.mutex);
    s.draft.pads[index(action)] = pad;
}

void setDraftOrbitCenter(PadBind pad) {
    if (pad.kind == PadKind::Default || pad.kind == PadKind::None) {
        pad.code = 0;
    } else if (pad.kind != PadKind::Button || pad.code < 0 || pad.code >= SDL_GAMEPAD_BUTTON_COUNT) {
        return;
    }
    State& s = state();
    std::lock_guard lock(s.mutex);
    s.draft.orbitCenter = pad;
}

void setDraftFamily(Family family) {
    State& s = state();
    std::lock_guard lock(s.mutex);
    s.draft.family = family;
}

void applyControlsEdits() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (captureStage(s) != CaptureStage::Idle) return;
    if (!sameGuestSettings(s.settings, s.draft) || s.settingsError != SettingsError::None) {
        s.settingsError = writeSettings(s.settingsPath, s.draft);
        if (s.settingsError == SettingsError::None) {
            s.settings.family = s.draft.family;
            s.settings.keys = s.draft.keys;
            s.settings.pads = s.draft.pads;
            inhibitHeldOnResume(s);
        }
    }
    if (!samePad(s.settings.orbitCenter, s.draft.orbitCenter) ||
        s.orbitSettingsError != SettingsError::None) {
        s.orbitSettingsError = writeOrbitSettings(s.settingsPath, s.draft.orbitCenter);
        if (s.orbitSettingsError == SettingsError::None) s.settings.orbitCenter = s.draft.orbitCenter;
    }
    updateOrbitBindings(s);
    inhibitOrbit(s);
}

} // namespace detail

bool closeControlsEditor() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.editorOpen) return true;
    if (captureStage(s) != CaptureStage::Idle) return false;
    if (!sameSettings(s.settings, s.draft)) return false;
    clearCapture(s);
    s.editorOpen = false;
    inhibitHeldOnResume(s);
    return true;
}

bool controlsDirty() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    return s.editorOpen && !sameSettings(s.settings, s.draft);
}

void discardControlsEdits() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    s.draft = s.settings;
    clearCapture(s);
}

bool controlsCaptureActive() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    return captureStage(s) != CaptureStage::Idle;
}

} // namespace billiards::input

extern "C" int bb_input_activate(int enabled) {
    using namespace billiards::input;
    State& s = state();
    std::lock_guard lock(s.mutex);
    reset(s);
    if (!enabled) return 1;

    s.settings = detail::defaultSettings();
    s.settingsPath.clear();
    s.settingsError = detail::SettingsError::None;
    s.orbitSettingsError = detail::SettingsError::None;
    if (char* pref = SDL_GetPrefPath("djultra64", "Backstreet Billiards")) {
        s.settingsPath = billiards::pathFromUtf8(pref) / "controls.ini";
        SDL_free(pref);
        s.settingsError = detail::readSettings(s.settingsPath, s.settings);
        s.orbitSettingsError = detail::readOrbitSettings(s.settingsPath, s.settings);
    } else {
        s.settingsError = detail::SettingsError::Directory;
    }
    s.draft = s.settings;
    updateOrbitBindings(s);
    updateKeyNames(s);
    synchronizeRoutes(s);
    const PSXModPadTransform hook{
        sizeof(PSXModPadTransform),
        PSX_MOD_PAD_TYPE_BIT(PSX_MOD_PAD_DIGITAL) | PSX_MOD_PAD_TYPE_BIT(PSX_MOD_PAD_DUALSHOCK),
        PSX_MOD_PAD_DIGITAL, transform
    };
    s.active = true;
    for (unsigned i = 0; i < s.assigned.size(); ++i) {
        if (!psx_mod_set_pad_transform(i, &hook)) {
            reset(s);
            std::fprintf(stderr, "Backstreet Billiards: controller transform registration failed.\n");
            return 0;
        }
    }
    return 1;
}

extern "C" void bb_input_shutdown() {
    using namespace billiards::input;
    State& s = state();
    std::lock_guard lock(s.mutex);
    reset(s);
}

extern "C" int bb_input_event(const SDL_Event* event) {
    using namespace billiards::input;
    if (!event) return 0;
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.active) return 0;
    s.orbit.sdkCaptured = psx_host_ui_capture_active() != 0;
    if (s.orbit.sdkCaptured) inhibitHeldOnResume(s);
    const int handled = observeEvent(s, *event);
    if (!handled && s.focused && !s.orbit.sdkCaptured && captureStage(s) == CaptureStage::Idle &&
        (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event->type == SDL_EVENT_GAMEPAD_BUTTON_UP ||
         event->type == SDL_EVENT_GAMEPAD_AXIS_MOTION || event->type == SDL_EVENT_KEY_DOWN ||
         event->type == SDL_EVENT_KEY_UP)) {
        for (unsigned seat=0; seat<2 && seat<s.assigned.size(); ++seat) {
            if (s.resuming[seat]) continue;
            const Pad* pad = seat == 0 ? primaryPad(s,true) : assignedPad(s,seat);
            const auto mask = actionsDown(s,seat==0,pad) & ~s.suppressed[seat];
            billiards::native::sampleConfirm(seat,(mask & actionBit(Action::Confirm)) != 0,false);
        }
    }
    publishOrbit(s);
    return handled;
}

extern "C" int bb_input_menu_chord() {
    using namespace billiards::input;
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.active) return -1;
    synchronizeRoutes(s);
    const bool focused = updateFocus(s);
    s.orbit.sdkCaptured = psx_host_ui_capture_active() != 0;
    publishOrbit(s);
    if (!focused || captureStage(s) != detail::CaptureStage::Idle) return 0;
    Pad* pad = primaryPad(s, true);
    return pad && SDL_GetGamepadButton(pad->handle, SDL_GAMEPAD_BUTTON_BACK) &&
           SDL_GetGamepadButton(pad->handle, SDL_GAMEPAD_BUTTON_LEFT_STICK);
}

// PSXRecomp's title patch calls these on the emulation thread. The OpenGL
// compositor copies the compact result through its present queue when active.
extern "C" void bb_input_clear_prompt_pages() {
    billiards::input::promptPages = {};
}

extern "C" void bb_input_clear_prompt_page(int x, int y, int w, int h) {
    using namespace billiards::input;
    const int page = promptPageIndex(y);
    if (x == 0 && page >= 0 && w >= 320 && h >= 240) promptPages[page] = {};
}

extern "C" void bb_input_note_prompt_sprite(const std::uint32_t* words, unsigned texpage,
                                             int clipY, int dx, int dy, std::uint32_t frame) {
    using namespace billiards::input;
    const int page = promptPageIndex(clipY);
    if (page < 0) return;
    const std::uint32_t draw = words[0];
    const std::uint32_t xy = words[1];
    const std::uint32_t uv = words[2];
    const std::uint32_t wh = words[3];
    const bool menu =
        dx == 0 && dy == clipY && draw == 0x64808080u && texpage == 0x1du &&
        (xy >> 16) == 204u && (uv >> 16) == 0x7fe1u && (wh >> 16) == 13u;
    const bool start =
        dx == 0 && dy == clipY && xy == 0x00a00038u && wh == 0x002000d0u &&
        ((draw == 0x64808080u && texpage == 0x17u && uv == 0x7fd4c000u) ||
         ((draw >> 24) == 0x66u && texpage == 0xb7u && uv == 0x7f00a000u));
    const bool table = dx == 256 && dy == clipY + 120 && draw == 0x64808080u;
    const bool power = table && texpage == 0x8bu &&
        xy == 0x00400010u && uv == 0x7fc070a0u && wh == 0x00200060u;
    if (!menu && !start && !power) return;

    auto& observed = promptPages[page];
    if (observed.drawFrame != frame) {
        observed = {};
        observed.drawFrame = frame;
    }
    if (menu) {
        // The whole row's indexed glyph sequence is identical in the mode and
        // table menus. Hash position, texture/CLUT and size in GPU draw order.
        ++observed.menuGlyphs;
        for (unsigned i = 1; i < 4; ++i)
            observed.menuHash = (observed.menuHash ^ words[i]) * 0x01000193u;
    }
    if (start) observed.flags |= detail::EmbeddedStart;
    if (power) observed.flags |= detail::EmbeddedPower;
}

extern "C" std::uint32_t bb_input_record_prompt_frame(int x, int y, int w, int h,
                                                        std::uint32_t frame) {
    using namespace billiards::input;
    const int page = promptPageIndex(y);
    if (x != 0 || page < 0 || h != 240 || (w != 320 && w != 512)) return 0;
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.active) return 0;
    initializeKeyLayout(s);
    // CAROM2.EXE rather than its boot loader, including during savestate
    // transitions. The full press/menu/turn predicates belong to src/scenes.
    if (psx_peek_word_untraced(0x8001f730u) != 0x3c02800bu ||
        psx_peek_word_untraced(0x800b3138u) != 0x800271e0u) return 0;
    const auto mode = psx_peek_word_untraced(0x800e1bd8u);
    if ((w == 320 && mode != 1 && mode != 2) || (w == 512 && mode != 5)) return 0;

    unsigned flags = 0;
    const auto& observed = promptPages[page];
    if (frame - observed.drawFrame <= 2u) {
        if (mode == 1) flags = observed.flags & detail::EmbeddedStart;
        if (mode == 2 && observed.menuGlyphs == 30 && observed.menuHash == 0xa2cd38beu)
            flags = detail::EmbeddedMenu;
        if (mode == 5) flags = observed.flags & detail::EmbeddedPower;
    }
    const auto& p = s.gameplay;
    return flags | (static_cast<std::uint32_t>(p.scene) << 8) |
           (static_cast<std::uint32_t>(p.seat + 1) << 16) |
           (p.cueBallInHand ? (1u << 24) : 0u) | (w == 512 ? (1u << 25) : 0u);
}

extern "C" void bb_input_select_prompt_frame(std::uint32_t frame) {
    billiards::input::presentedPrompts = frame;
}
