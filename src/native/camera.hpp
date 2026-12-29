// Backstreet Billiards PC port by djultra64.
// The table camera from its own controls, at any time between two logic ticks.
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
    std::array<std::int32_t, 3> seat{};        // eye as the scene used it
    std::int32_t move = 0;                     // step of the game's own movement, 0 at rest
    std::int32_t phase = 0;
};

// The same controls as they are drawn, without the game's rounding.
struct CameraView {
    Vec3 eye, look, pivot;
    double pitch = 0, yaw = 0;
};
CameraView between(const CameraView &a, const CameraView &b, double t);

// Offsets are in the same units as the game's angles, but never quantised
// or written back. The player can inspect the shot without turning the cue.
struct Orbit {
    double pitch = 0, yaw = 0;
    bool moving = false;
    bool displaced() const { return pitch != 0 || yaw != 0; }
    void advance(const CameraView &view, double seconds, float x, float y);
};

// Guest thread, read only.
//
// captureCamera: at 0x800627EC. False in other views, or unless the controls give
// the sealed matrix bit for bit: draw with the sealed camera then.
bool captureCamera(const Camera &sealed, CameraPose &out);

// captureNextCamera: entry of 0x8006EB0C, only when $ra is 0x8006A6F8. The logic
// has already moved the camera, before the VBlank. False when the scene will still
// adjust it.
bool captureNextCamera(CameraPose &out);

// Guest thread. Follows the camera from tick to tick and evens out what the game's
// integer steps break up: the tail of its movements and the jumps at their ends.
// At rest it is always the game's own pose.
class CameraPath {
public:
    void reset() { *this = {}; }
    // The pose of a new scene.
    CameraView seal(const CameraPose &pose);
    // The pose after it. A cut leaves `out` alone.
    Step advance(const CameraPose &next, CameraView &out);
    const CameraView &drawn() const { return drawn_; }

private:
    using Axes = std::array<double, 11>; // eye, look, pivot, pitch, yaw
    static Axes axes(const CameraPose &pose);
    static CameraView view(const Axes &a);
    static double apart(std::size_t axis, double from, double to);
    CameraView flight(int move) const;

    CameraPose pose_;
    CameraView drawn_;
    Axes step_{};              // the last step, without the jumps in it
    std::array<bool, 11> jumped_{}; // that step had one
    Axes offset_{}, speed_{};  // still to be made up
    Axes start_{};             // of the opening flight
    int first_ = 0;            // step in which the flight was first seen, 0 outside it
    bool valid_ = false, ahead_ = false;
};

// Any thread. The projection keeps the sealed centre.
Camera turnedCamera(const Camera &sealed, const CameraView &view, const Orbit &orbit);

} // namespace billiards::native
