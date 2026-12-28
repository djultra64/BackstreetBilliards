// Backstreet Billiards PC port by djultra64.
#pragma once

#include <array>
#include <cstdint>

namespace billiards::native {

struct Option {
    const char* value;
    const char* label;
    int multiplier = 0;
};

inline constexpr std::array resolutionOptions{
    Option{"auto", "Automatic (4x minimum)", 0},
    Option{"2x", "2x  (480p)", 2},
    Option{"3x", "3x  (720p)", 3},
    Option{"4x", "4x  (960p)", 4},
    Option{"5x", "5x  (1200p)", 5},
    Option{"6x", "6x  (1440p)", 6},
    Option{"8x", "8x  (1920p)", 8},
    Option{"10x", "10x  (2400p)", 10},
    Option{"12x", "12x  (2880p)", 12}
};
inline constexpr std::array filterOptions{
    Option{"nearest", "Nearest"},
    Option{"bilinear", "Bilinear"},
    Option{"enhanced", "Enhanced"},
    Option{"detail", "Fine detail"}
};
inline constexpr std::array smoothingOptions{
    Option{"off", "Off"},
    Option{"2x", "MSAA 2x"},
    Option{"4x", "MSAA 4x"}
};

// Indices in the arrays above. Only the game thread applies a change.
// The compositor and the settings panel read a single published copy.
struct TableOptions {
    std::uint8_t resolution = 0;
    std::uint8_t filter = 2;
    std::uint8_t smoothing = 2;
    std::uint8_t reserved = 0;
};
TableOptions tableOptions();

} // namespace billiards::native
