// Instantaneous table state. One writer (game), one reader (GL).
#pragma once

#include "balls.hpp"
#include "camera.hpp"
#include "interface.hpp"
#include "layers.hpp"
#include "trajectory.hpp"
#include "world_data.hpp"
#include <array>
#include <atomic>
#include <cstdint>

namespace billiards::native {

struct Snapshot {
    Scene scene;
    Layers layers;
    std::vector<Ball> balls;
    std::vector<GhostBall> ghosts;
    Gauge gauge;
    TableUI ui;
    TrajectoryFrame trajectory;
    CameraPose camera;
    std::array<std::uint16_t, 1024 * 512> vram;
    std::uint32_t prompts = 0;
    std::uint64_t serial = 0;
    unsigned session = 0;
    int iris = 60;
    int phase = 0;
    bool moving = false;
    bool canTurn = false;
};

// The pad has been read and the game has applied it just before VSync.
// Carry one complete update on the same slot without touching mesh data.
struct Controls {
    std::int8_t yaw = 0, pitch = 0;
    std::uint8_t withCue = 0, power = 255;
    bool turns() const { return yaw || pitch; }
    CameraTurn turn() const { return {pitch, yaw, withCue != 0}; }
};
static_assert(std::atomic<Controls>::is_always_lock_free);

struct Settings {
    int scale = 0; // automatic, or an explicit multiplier of 240 lines
    int filter = 2;
    int smoothing = 2;
    Orbit orbit;
};

struct Statistics {
    std::atomic<unsigned> presented{0}, extra{0}, submitted{0}, missed{0}, worldFailed{0},
        layersFailed{0}, motion{0}, movingTicks{0}, shownPower{0}, capturedPower{0}, taken{0},
        turned{0}, precise{0}, updates{0};
    std::atomic<int> width{0}, height{0}, msaa{0}, balls{0}, objects{0}, phase{-1};
    std::atomic<unsigned> failedAddress{0}, layerError{0};
};
extern Statistics stats;

bool render(const Snapshot& frame, int width, int height, double fraction, Settings settings,
            Controls controls, std::vector<NumberTag>& numbers);
void closeRenderer();

} // namespace billiards::native
