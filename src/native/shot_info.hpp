// Backstreet Billiards PC port by djultra64.
#pragma once

#include "layers.hpp"

#include <array>
#include <vector>

namespace billiards::native {

struct ShotPoint {
    float x = 0, y = 0;                 // pixels of Layers, 512x240
};

struct ShotInfo {
    // L2 held: each object ball is a flat white disc with its number, which is
    // always Ball::index (1..15). The cue ball, index 0, never changes. See
    // kNumberDisc for the size. BallCapture already owns these packets, so
    // they never reach Layers.
    bool numbers = false;

    // The POINT / ANGLE panel is on screen and has been hidden to be redrawn.
    bool adjusting = false;
    bool movingPoint = false;           // Square held: the pad moves the contact point
    bool movingAngle = false;           // Circle held (Square wins): the pad tilts the cue

    // These hold with the panel closed too.
    // Contact point over the ball's radius, right and up positive. The game
    // keeps its length within 32/38 = 0.842.
    float spinX = 0, spinY = 0;
    float angle = 0;                    // degrees the butt of the cue is raised, 0..90
    int angleTenths = 0;                // as the panel prints it, cut short: 361 is "36.1"

    // Where the panel's parts go, only while adjusting.
    LayerRect panel;                    // whole artwork, with the ball at its left
    LayerRect number;                   // the angle's digits, point included
    ShotPoint ball, ballRadius;         // the drawn ball, an ellipse in 512x240 pixels
    ShotPoint contact;                  // center of the dot
    std::array<ShotPoint, 3> pointer;   // red arrowhead around the ball, the tip is the last
};

// Half the side of the number disc's square, in the units of Ball::radius (38).
// It is parallel to the screen and centered on the ball.
constexpr float kNumberDisc = 44;

// Emulation thread, once the table scene is sealed (0x800627EC) and with the
// Layers captured from it. Only reads guest RAM. Marks in hidden the panel's
// primitives, all of them or none, and keeps any other mark.
void readShotInfo(const Layers& layers, ShotInfo& out, std::vector<bool>& hidden);

} // namespace billiards::native
