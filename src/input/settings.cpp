// Backstreet Billiards PC port by djultra64.
#include "input_detail.hpp"

#include <fstream>

#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace billiards::input::detail {
namespace {

constexpr PadBind stickUp{PadKind::AxisNegative, SDL_GAMEPAD_AXIS_LEFTY};
constexpr PadBind stickDown{PadKind::AxisPositive, SDL_GAMEPAD_AXIS_LEFTY};
constexpr PadBind stickLeft{PadKind::AxisNegative, SDL_GAMEPAD_AXIS_LEFTX};
constexpr PadBind stickRight{PadKind::AxisPositive, SDL_GAMEPAD_AXIS_LEFTX};
constexpr PadBind noAlternate{PadKind::None, 0};

bool validPad(PadBind binding) {
    switch (binding.kind) {
    case PadKind::Default:
    case PadKind::None:
        return binding.code == 0;
    case PadKind::Button:
        return binding.code >= 0 && binding.code < SDL_GAMEPAD_BUTTON_COUNT;
    case PadKind::AxisPositive:
    case PadKind::AxisNegative:
        return binding.code >= 0 && binding.code < SDL_GAMEPAD_AXIS_COUNT &&
               (binding.kind != PadKind::AxisNegative ||
                binding.code < SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
    }
    return false;
}

template <typename Write>
SettingsError writeSettingsFile(const std::filesystem::path& path, Write write) {
    if (path.empty()) return SettingsError::Directory;
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) return SettingsError::Directory;
#ifdef _WIN32
    const auto pid = _getpid();
#else
    const auto pid = getpid();
#endif
    auto temporary = path;
    temporary += "." + std::to_string(pid) + ".tmp";
    std::ofstream file(temporary, std::ios::trunc);
    write(file);
    file.close();
    if (file) {
        std::filesystem::rename(temporary, path, ec);
        if (!ec) return SettingsError::None;
    }
    std::filesystem::remove(temporary, ec);
    return SettingsError::Save;
}

} // namespace

// Active-high masks from the PS1 serial word. The runtime bridge clears
// these bits in the active-low word sent to the guest.
const std::array<ActionSpec, kActionCount> actionSpecs{{
    {"Up",    0x0010, SDL_SCANCODE_UP,    SDL_GAMEPAD_BUTTON_DPAD_UP,    stickUp},
    {"Down",  0x0040, SDL_SCANCODE_DOWN,  SDL_GAMEPAD_BUTTON_DPAD_DOWN,  stickDown},
    {"Left",  0x0080, SDL_SCANCODE_LEFT,  SDL_GAMEPAD_BUTTON_DPAD_LEFT,  stickLeft},
    {"Right", 0x0020, SDL_SCANCODE_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT, stickRight},
    {"Confirm / shoot",
                        0x4000, SDL_SCANCODE_Z,      SDL_GAMEPAD_BUTTON_SOUTH,         noAlternate},
    {"Cancel / move cue ball",
                        0x1000, SDL_SCANCODE_X,      SDL_GAMEPAD_BUTTON_NORTH,         noAlternate},
    {"Cue angle",
                        0x2000, SDL_SCANCODE_C,      SDL_GAMEPAD_BUTTON_EAST,          noAlternate},
    {"Cue contact / power mode",
                        0x8000, SDL_SCANCODE_V,      SDL_GAMEPAD_BUTTON_WEST,          noAlternate},
    {"Start / pause",
                        0x0008, SDL_SCANCODE_RETURN, SDL_GAMEPAD_BUTTON_START,         noAlternate},
    {"Overhead view",
                        0x0001, SDL_SCANCODE_TAB,    SDL_GAMEPAD_BUTTON_BACK,          noAlternate},
    {"Zoom in",
                        0x0400, SDL_SCANCODE_Q,      SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, noAlternate},
    {"Zoom out",
                        0x0800, SDL_SCANCODE_E,      SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, noAlternate},
    {"Ball numbers",
                        0x0100, SDL_SCANCODE_1,      SDL_GAMEPAD_BUTTON_INVALID,       noAlternate},
    {"Free camera",
                        0x0200, SDL_SCANCODE_3,      SDL_GAMEPAD_BUTTON_INVALID,       noAlternate}
}};

Settings defaultSettings() {
    Settings settings;
    for (std::size_t i = 0; i < kActionCount; ++i) settings.keys[i] = actionSpecs[i].key;
    return settings;
}

PadBind defaultPad(Action action) {
    switch (action) {
    case Action::BallNumbers: return {PadKind::AxisPositive, SDL_GAMEPAD_AXIS_LEFT_TRIGGER};
    case Action::FreeCamera: return {PadKind::AxisPositive, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER};
    default: return {PadKind::Button, actionSpecs[index(action)].button};
    }
}

PadBind orbitCenterBinding(const Settings& settings) {
    return settings.orbitCenter.kind == PadKind::Default
        ? PadBind{PadKind::Button, SDL_GAMEPAD_BUTTON_RIGHT_STICK}
        : settings.orbitCenter;
}

bool sameGuestSettings(const Settings& a, const Settings& b) {
    if (a.family != b.family || a.keys != b.keys) return false;
    for (std::size_t i = 0; i < a.pads.size(); ++i) {
        if (!samePad(a.pads[i], b.pads[i])) return false;
    }
    return true;
}

bool sameSettings(const Settings& a, const Settings& b) {
    return sameGuestSettings(a, b) && samePad(a.orbitCenter, b.orbitCenter);
}

SettingsError readSettings(const std::filesystem::path& path, Settings& settings) {
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) && !ec) return SettingsError::None;
    std::ifstream file(path);
    std::string marker;
    int version = 0;
    int family = -1;
    if (file >> marker >> version >> family &&
        marker == "BB_INPUT" && version == 1 &&
        family >= static_cast<int>(Family::Automatic) && family <= static_cast<int>(Family::Nintendo)) {
        Settings loaded;
        loaded.family = static_cast<Family>(family);
        loaded.orbitCenter = settings.orbitCenter;
        std::size_t i = 0;
        for (; i < kActionCount; ++i) {
            int action, key, kind, code;
            if (!(file >> action >> key >> kind >> code) || action != static_cast<int>(i) ||
                key < 0 || key >= SDL_SCANCODE_COUNT ||
                kind < static_cast<int>(PadKind::Default) || kind > static_cast<int>(PadKind::AxisNegative))
                break;
            const PadBind binding{static_cast<PadKind>(kind), code};
            if (!validPad(binding)) break;
            loaded.keys[i] = static_cast<SDL_Scancode>(key);
            loaded.pads[i] = binding;
        }
        std::string extra;
        if (i == kActionCount && !(file >> extra) && file.eof() && !file.bad()) {
            settings = loaded;
            return SettingsError::None;
        }
    }
    return SettingsError::Read;
}

SettingsError writeSettings(const std::filesystem::path& path, const Settings& settings) {
    return writeSettingsFile(path, [&](std::ofstream& file) {
        file << "BB_INPUT 1 " << static_cast<int>(settings.family) << '\n';
        for (std::size_t i = 0; i < kActionCount; ++i) {
            const PadBind bind = settings.pads[i];
            file << i << ' ' << static_cast<int>(settings.keys[i]) << ' '
                 << static_cast<int>(bind.kind) << ' ' << bind.code << '\n';
        }
    });
}

SettingsError readOrbitSettings(const std::filesystem::path& controlsPath, Settings& settings) {
    if (controlsPath.empty()) return SettingsError::Directory;
    const auto path = controlsPath.parent_path() / "orbit-controls.ini";
    std::error_code ec;
    if (!std::filesystem::exists(path, ec) && !ec) return SettingsError::None;

    std::ifstream file(path);
    std::string marker, extra;
    int version, kind, code;
    if (file >> marker >> version >> kind >> code &&
        marker == "BB_ORBIT" && version == 1 &&
        kind >= static_cast<int>(PadKind::Default) && kind <= static_cast<int>(PadKind::Button) &&
        !(file >> extra) && file.eof() && !file.bad()) {
        const PadBind binding{static_cast<PadKind>(kind), code};
        if (validPad(binding)) {
            settings.orbitCenter = binding;
            return SettingsError::None;
        }
    }
    return SettingsError::Read;
}

SettingsError writeOrbitSettings(const std::filesystem::path& controlsPath, PadBind center) {
    if (controlsPath.empty()) return SettingsError::Directory;
    return writeSettingsFile(controlsPath.parent_path() / "orbit-controls.ini", [&](std::ofstream& file) {
        file << "BB_ORBIT 1 " << static_cast<int>(center.kind) << ' ' << center.code << '\n';
    });
}

} // namespace billiards::input::detail
