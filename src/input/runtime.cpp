// Backstreet Billiards PC port by djultra64.
#include "input_detail.hpp"

#include "host_overlay.h"
#include "mod_plugins.h"
#include "psx_memory.h"
#include "sio.h"

#include <algorithm>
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
    std::array<bool, SDL_GAMEPAD_BUTTON_COUNT> availableButtons{};
    std::array<bool, SDL_GAMEPAD_AXIS_COUNT> availableAxes{};
    std::array<bool, SDL_GAMEPAD_BUTTON_COUNT> buttons{};
    std::array<int, SDL_GAMEPAD_AXIS_COUNT> axes{};
};

struct Capture {
    Action action;
    CaptureDevice device;
};

struct PadRelease {
    SDL_JoystickID id;
    PadBind binding;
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

void pollPad(Pad& pad) {
    for (int i = 0; i < SDL_GAMEPAD_BUTTON_COUNT; ++i)
        pad.buttons[i] = pad.availableButtons[i] &&
                         SDL_GetGamepadButton(pad.handle, static_cast<SDL_GamepadButton>(i));
    for (int i = 0; i < SDL_GAMEPAD_AXIS_COUNT; ++i) {
        pad.axes[i] = pad.availableAxes[i]
            ? axisDirection(i, SDL_GetGamepadAxis(pad.handle, static_cast<SDL_GamepadAxis>(i)),
                            pad.axes[i])
            : 0;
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

Pad* latestPad(State& s, bool primaryOnly) {
    Pad* latest = nullptr;
    for (auto& [id, pad] : s.pads) {
        if (primaryOnly && std::find(s.assigned.begin() + 1, s.assigned.end(), id) != s.assigned.end())
            continue;
        if (!latest || pad.lastActivity > latest->lastActivity) latest = &pad;
    }
    return latest;
}

Pad* primaryPad(State& s) {
    Pad* last = latestPad(s, true);
    if (last && last->lastActivity) return last;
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
    case SDL_SCANCODE_SPACE: return local("Space", "Espacio");
    case SDL_SCANCODE_ESCAPE: return "Esc";
    case SDL_SCANCODE_UP: return local("Up", "Arriba");
    case SDL_SCANCODE_DOWN: return local("Down", "Abajo");
    case SDL_SCANCODE_LEFT: return local("Left", "Izquierda");
    case SDL_SCANCODE_RIGHT: return local("Right", "Derecha");
    default: return local("Key ", "Tecla ") + std::to_string(scancode);
    }
}

Glyph keyGlyph(const State& s, SDL_Scancode scancode) {
    if (!validKey(scancode)) return {GlyphShape::Unbound, local("Unbound", "Sin asignar")};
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
    Glyphs result;
    const Device device = promptDevice(s, seat);
    for (std::size_t i = 0; i < result.size(); ++i) {
        result[i].label = local("Unbound", "Sin asignar");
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
    s.resuming.fill(true);
}

CaptureStage captureStage(const State& s) {
    if (s.capture)
        return s.capture->device == CaptureDevice::Keyboard ? CaptureStage::Keyboard : CaptureStage::Gamepad;
    if (s.padRelease || s.keyRelease != SDL_SCANCODE_UNKNOWN) return CaptureStage::Release;
    return CaptureStage::Idle;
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

bool notePadActivity(State& s, Pad& pad) {
    const bool focused = updateFocus(s);
    // An offscreen window can stay unfocused for its entire lifetime.
    // Learn which glyphs to show before focus without enabling gameplay.
    if (focused || !s.hasFocusedWindow) pad.lastActivity = ++s.activity;
    return focused;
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

    if (!updateFocus(s) || psx_host_ui_capture_active() || captureStage(s) != CaptureStage::Idle) {
        inhibitHeldOnResume(s);
        return 1;
    }
    Pad* pad = seat == 0 ? primaryPad(s) : assignedPad(s, seat);
    if (pad) pollPad(*pad);
    if (seat == 0) sampleKeyboard(s);
    const ActionMask heldNow = actionsDown(s, seat == 0, pad);
    if (s.resuming[seat]) {
        s.suppressed[seat] = heldNow;
        s.resuming[seat] = false;
    }
    s.suppressed[seat] &= heldNow;
    const ActionMask guest = heldNow & ~s.suppressed[seat];
    for (std::size_t i = 0; i < kActionCount; ++i) {
        if (guest & actionBit(static_cast<Action>(i))) out->buttons &= ~actionSpecs[i].psxBit;
    }
    return 1;
}

bool capturePadControl(State& s, SDL_JoystickID id, PadBind binding) {
    if (!s.capture || s.capture->device != CaptureDevice::Gamepad) return false;
    s.draft.pads[index(s.capture->action)] = binding;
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
            if (event.key.scancode != SDL_SCANCODE_ESCAPE)
                s.draft.keys[index(s.capture->action)] = event.key.scancode;
            s.capture.reset();
            s.keyRelease = event.key.scancode;
            inhibitHeldOnResume(s);
            return 1;
        }
        return 0;
    }
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP: {
        const int button = event.gbutton.button;
        if (button >= SDL_GAMEPAD_BUTTON_COUNT) return 0;
        Pad* pad = ensurePad(s, event.gbutton.which);
        if (!pad) return 0;

        const bool down = event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        pad->buttons[button] = down;
        if (!down && s.padRelease && s.padRelease->id == event.gbutton.which &&
            s.padRelease->binding.kind == PadKind::Button && s.padRelease->binding.code == button)
            s.padRelease.reset();
        if (!down || !notePadActivity(s, *pad)) return 0;
        return capturePadControl(s, event.gbutton.which, {PadKind::Button, button});
    }
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        const int axis = event.gaxis.axis;
        if (axis >= SDL_GAMEPAD_AXIS_COUNT) return 0;
        Pad* pad = ensurePad(s, event.gaxis.which);
        if (!pad) return 0;

        const int previous = pad->axes[axis];
        const int direction = axisDirection(axis, event.gaxis.value, previous);
        pad->axes[axis] = direction;
        if (s.padRelease && s.padRelease->id == event.gaxis.which &&
            s.padRelease->binding.kind != PadKind::Button &&
            s.padRelease->binding.code == axis && !held(*pad, s.padRelease->binding))
            s.padRelease.reset();
        if (!direction || direction == previous || !notePadActivity(s, *pad)) return 0;
        const PadKind kind = direction > 0 ? PadKind::AxisPositive : PadKind::AxisNegative;
        return capturePadControl(s, event.gaxis.which, {kind, axis});
    }
    default: return 0;
    }
}

void reset(State& s) {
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
}

} // namespace

const char* actionName(Action action) {
    if (index(action) >= kActionCount) return "";
    const auto& spec = actionSpecs[index(action)];
    return local(spec.label, spec.labelEs);
}

Glyphs glyphs(int seat) {
    State& s = state();
    std::lock_guard lock(s.mutex);
    return makeGlyphs(s, seat);
}

std::string menuShortcut() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    const Device device = promptDevice(s, 0);
    if (device.keyboard || !device.pad ||
        !device.pad->availableButtons[SDL_GAMEPAD_BUTTON_BACK] ||
        !device.pad->availableButtons[SDL_GAMEPAD_BUTTON_LEFT_STICK])
        return "F10";
    const auto style = effectiveStyle(s.settings.family, device.pad->style);
    return gamepadGlyph(style, {PadKind::Button, SDL_GAMEPAD_BUTTON_BACK}).label + " + " +
           gamepadGlyph(style, {PadKind::Button, SDL_GAMEPAD_BUTTON_LEFT_STICK}).label;
}

ActionMask menuActionsDown() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.active || !s.focused || captureStage(s) != CaptureStage::Idle) return 0;
    const Device device = promptDevice(s, kMenuSeat);
    return actionsDown(s, device.keyboard, device.pad);
}

void publishGameplayPrompts(GameplayPrompts prompts) {
    State& s = state();
    std::lock_guard lock(s.mutex);
    s.gameplay = prompts;
}

namespace detail {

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
    return {prompts, makeGlyphs(s, prompts.seat), frame & 0x0fu, presentingTable()};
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
    return {s.draft, style, !sameSettings(s.draft, s.settings), captureStage(s), s.settingsError};
}

void beginCapture(Action action, CaptureDevice device) {
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (captureStage(s) == CaptureStage::Idle) s.capture = Capture{action, device};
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

void setDraftFamily(Family family) {
    State& s = state();
    std::lock_guard lock(s.mutex);
    s.draft.family = family;
}

void applyControlsEdits() {
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (captureStage(s) != CaptureStage::Idle) return;
    s.settingsError = writeSettings(s.settingsPath, s.draft);
    if (s.settingsError != SettingsError::None) return;
    s.settings = s.draft;
    inhibitHeldOnResume(s);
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
    if (char* pref = SDL_GetPrefPath("djultra64", "Backstreet Billiards")) {
        s.settingsPath = std::filesystem::u8path(pref) / "controls.ini";
        SDL_free(pref);
        s.settingsError = detail::readSettings(s.settingsPath, s.settings);
    } else {
        s.settingsError = detail::SettingsError::Directory;
    }
    s.draft = s.settings;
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
    if (s.active && psx_host_ui_capture_active()) inhibitHeldOnResume(s);
    return observeEvent(s, *event);
}

extern "C" int bb_input_menu_chord() {
    using namespace billiards::input;
    State& s = state();
    std::lock_guard lock(s.mutex);
    if (!s.active) return -1;
    synchronizeRoutes(s);
    if (!updateFocus(s) || captureStage(s) != detail::CaptureStage::Idle) return 0;
    Pad* pad = primaryPad(s);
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
