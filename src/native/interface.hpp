// Backstreet Billiards PC port by djultra64.
#pragma once

#include "dialogs.hpp"
#include "gauge.hpp"
#include "hud_labels.hpp"
#include "shot_info.hpp"
#include <span>

namespace billiards::native {

struct TableUI {
    HudLabels labels;
    Dialogs dialogs;
    ShotInfo shot;
    bool power = false;
    bool ready = false;
};

// Called once per complete ordering table on the game thread. Recognised
// elements are removed from the guest foreground only after they decode.
void readTableUI(Layers& layers, const Gauge& gauge, TableUI& ui);

// Called on the GL thread after composing the scene and before presenting.
// This is a borrow from the current scene. Do not carry it past this draw.
struct NumberTag {
    int number;
    float x, y, radius, depth;  // centred viewport, height 720
};

struct HudView {
    const TableUI* ui = nullptr;
    Gauge gauge;
    bool orbiting = false;
    bool canOrbit = false;
    std::span<const NumberTag> numbers;
    float aperture = 1.f;
};
HudView tableHud();
} // namespace billiards::native
