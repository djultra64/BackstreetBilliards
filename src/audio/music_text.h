#pragma once

#include <string>

namespace backstreet::audio::detail {

struct MusicText {
    const char* english = "";
    const char* spanish = "";

    const char* get(bool useSpanish) const noexcept { return useSpanish ? spanish : english; }
    bool empty() const noexcept { return *english == '\0'; }
};

struct MusicNotice {
    MusicText text;
    std::string detail;

    bool empty() const noexcept { return text.empty() && detail.empty(); }

    std::string get(bool spanish) const
    {
        std::string result = text.get(spanish);
        if (!detail.empty()) {
            if (!result.empty()) {
                result += ' ';
            }
            result += detail;
        }
        return result;
    }
};

} // namespace backstreet::audio::detail
