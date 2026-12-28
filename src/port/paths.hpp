// Backstreet Billiards PC port by djultra64.
#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace billiards {

// SDL returns UTF-8 on both platforms. A narrow path constructor would
// use the system code page on Windows, including for non-ASCII user names.
inline std::filesystem::path pathFromUtf8(std::string_view path) {
    return std::filesystem::path(std::u8string(path.begin(), path.end()));
}

} // namespace billiards
