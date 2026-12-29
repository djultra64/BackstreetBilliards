// Backstreet Billiards PC port by djultra64.
#pragma once

#include "dialogs.hpp"
#include "gauge.hpp"
#include "hud_labels.hpp"
#include "shot_info.hpp"
#include <span>

namespace billiards::native {

// The window of the guided demo, mode 11.
struct Tutorial {
    bool window = false;
    int lesson = -1;            // 0..17 while the disc is showing its text
    LayerRect box, fullBox;     // the frame in this scene and fully open
};

struct EditorLabel {
    std::string key;
    int y;
    bool selected;
    int slot = -1;
};

struct TableUI {
    std::vector<EditorLabel> editor;
    int demoPoints = -1, demoGoal = -1;
    Tutorial tutorial;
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
