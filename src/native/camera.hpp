// Backstreet Billiards PC port by djultra64.
// The table camera from its own controls, turned by the step the logic took.
#pragma once

#include "world_data.hpp"

#include <array>
#include <cstdint>

namespace billiards::native {

// The game's camera controls. Angles use 4096 units per turn.
struct CameraPose {
    std::array<std::int32_t, 3> eye{}, look{}; // around the pivot, before turning
    std::array<std::int32_t, 3> pivot{};       // world
    std::int32_t pitch = 0, yaw = 0;
    std::int32_t cue = 0;                      // turn of the cue as drawn
    std::array<std::int32_t, 3> seat{};        // eye as the scene used it
};

// Angle the last logic tick added. Zero holds the camera.
struct CameraTurn {
    std::int32_t pitch = 0, yaw = 0;
    bool cue = false; // the cue took the same turn
};

// Offsets are in the same units as the game's angles, but never quantised
// or written back. The player can inspect the shot without turning the cue.
struct Orbit {
    double pitch = 0, yaw = 0;
    bool moving = false;
    bool displaced() const { return pitch != 0 || yaw != 0; }
    void advance(const CameraPose &pose, double seconds, float x, float y);
};

// Guest thread, read only.
//
// captureCamera: at 0x800627EC. False while the game moves the camera by itself,
// in other views, or unless the controls give the sealed matrix bit for bit:
// draw with the sealed camera then.
bool captureCamera(const Camera &sealed, CameraPose &out);

// captureTurn: entry of 0x8006EB0C, only when $ra is 0x8006A6F8. The logic has
// already applied the pad to the camera, before the VBlank. `now` is the pose of
// the last seal. False when anything but the angles changed, or nothing did.
bool captureTurn(const CameraPose &now, CameraTurn &out);

// Any thread. The view at angle + step * fraction, in floating point. Fraction 0
// is the tick itself. The projection is the sealed one.
//
// `aim` is the world turn of the cue, its shadow and the guide: apply it before
// the view. Identity unless the cue turns with the camera.
Camera turnedCamera(const Camera &sealed, const CameraPose &pose, const CameraTurn &turn,
                    double fraction, Affine &aim, const Orbit &orbit);

} // namespace billiards::native
