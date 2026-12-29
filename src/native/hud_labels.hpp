// Backstreet Billiards PC port by djultra64.
#pragma once

#include "layers.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace billiards::native {

enum class HudLabelKind : std::uint8_t {
    Heading, PlayerName, Mode, Free, TargetBall, BallInHand, Turn, Break, Foul, Notice, Indicator,
    TotalTime, StageTime, StageNumber
};

enum class HudLabelVariant : std::uint8_t { Normal, Orange, Red, Blue, Light, Dark };
enum class HudLabelIcon : std::uint8_t { None, DownOutlineArrow, Camera, Play };

struct HudLabel {
    HudLabelKind kind = HudLabelKind::Heading;
    std::string text;
    LayerRect bounds;             // original text bounds, inclusive in guest pixels
    LayerRect panel;              // empty when the item has no frame
    std::array<std::uint8_t, 3> modulation{128, 128, 128};
    int number = -1;              // ball, player or stage number when known
    HudLabelVariant variant = HudLabelVariant::Normal;
    LayerRect icon;               // original miniature ball bounds, inclusive
    std::size_t order = 0;        // index of the last replaced primitive in Layers::foreground
    HudLabelIcon iconKind = HudLabelIcon::None;
    float opacity = 1.0f;         // intensity of an original additive notice, normalized to [0,1]
    std::string value;            // full readout for a timer, e.g. 00' 05" 07
};

struct HudLabels {
    std::vector<HudLabel> items;   // in foreground draw order
};

// Emulation thread, at the same seal as Layers. Keeps any existing hidden
// entries and adds only complete matches that have an equivalent HudLabel.
void readHudLabels(const Layers& layers, HudLabels& out, std::vector<bool>& hidden);

// Identifies the dedicated screen-space ball packets from the HUD sorter.
// Returns a guest ball index or -1. Call only for front-layer target or editor icons.
int hudMiniatureBall(std::uint32_t source, const LayerMaterial& material);

} // namespace billiards::native
