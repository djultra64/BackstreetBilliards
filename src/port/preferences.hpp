// Backstreet Billiards PC port by djultra64.
#pragma once

#include "paths.hpp"
#include "host_data_dir.h"
#include <SDL3/SDL.h>

namespace billiards {

// Use the same absolute, writable data directory as the SDK. Keep SDL's
// per-user directory for standalone games and never import another profile.
inline std::filesystem::path preferenceDirectory() {
    if (auto data = psx_host_data_dir(); !data.empty()) return data;
    char* pref = SDL_GetPrefPath("djultra64", "Backstreet Billiards");
    if (!pref) return {};
    auto path = pathFromUtf8(pref);
    SDL_free(pref);
    return path;
}

} // namespace billiards
