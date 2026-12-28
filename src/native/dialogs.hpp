// Backstreet Billiards PC port by djultra64.
#pragma once

#include "layers.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace billiards::native {

enum class DialogKind : std::uint8_t {
    Pause,        // the pause menu, ten rows
    QuitConfirm,  // "Are You Sure ?" on the disc
    MatchEnd,     // Continue / Settings / End, or Continue / Example / Exit in trick shot
    CueBall,      // where to put the cue ball
    TargetBall    // where to put the target ball, same window as CueBall
};

enum class DialogItem : std::uint8_t {
    Replay, Background, Vibration, Camera, Guide, Music, BgmVolume, SeVolume, QuitGame, ExitMenu,
    Yes, No,
    Continue, Setting, End, Example, Exit,
    HeadLine, CenterSpot, FootSpot, KeepPosition
};

struct DialogRow {
    DialogItem item{};
    const char *label = "", *value = "";            // value is empty on rows without one
    int number = 0, minimum = 0, maximum = 0; // the setting behind value (On is 1)
    bool adjustable = false;            // changes with left and right
    bool enabled = true;                // false: the cursor skips it (no replay to show)
    bool selected = false;
    float glow = 0;                     // 0 dimmed, 1 highlighted, with the game's own easing
    LayerRect labelBox, valueBox;       // where the disc's lettering goes
};

struct Dialog {
    DialogKind kind{};
    LayerRect box;                      // outline in this frame, scaled while it opens or closes
    LayerRect fullBox;                  // outline when open: lay the text out against this one
    float open = 0;                     // box/fullBox, 0..1
    bool closing = false;
    // The game only writes the text once the box is fully open. The texts, rows
    // and rectangles below are already final before that, so nothing moves
    // when textVisible turns true.
    bool textVisible = false;
    float textOpacity = 1;              // CueBall and TargetBall fade between each other
    const char *title = "";
    float titleGlow = 1;
    LayerRect titleBox;                 // empty on MatchEnd, which has no title on the disc
    int rowCount = 0;
    std::array<DialogRow, 10> rows;
};

struct Dialogs {
    int count = 0;                      // two while one window closes and the next opens
    std::array<Dialog, 8> items;
};

// Emulation thread, once the table scene is sealed (0x800627EC) and with the
// Layers captured from it. Only reads guest RAM. Rectangles use the pixels of
// Layers (512x240, inclusive).
//
// Sets hidden[i] for each foreground primitive that the returned dialogs
// replace: fill, outline and lettering. Other marks are kept. A window that is
// unknown, or whose primitives aren't exactly the expected ones, is neither
// returned nor hidden, so the original stays on screen.
void readDialogs(const Layers& layers, Dialogs& out, std::vector<bool>& hidden);

} // namespace billiards::native
