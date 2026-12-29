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
#include <optional>

namespace billiards::native {

struct Snapshot {
    Scene scene;
    Layers layers;
    std::vector<Ball> balls;
    std::vector<GhostBall> ghosts;
    Gauge gauge;
    TableUI ui;
    TrajectoryFrame trajectory;
    CameraView view;              // from its controls, if hasCamera
    std::array<CuePose, 2> cues;
    CuePose aimed;                // the first cue where the guide was built
    std::array<std::uint16_t, 1024 * 512> vram;
    std::uint32_t prompts = 0;
    std::uint64_t serial = 0;
    unsigned session = 0;
    int iris = 60;
    int phase = 0;
    bool moving = false;
    bool hasCamera = false;
    bool canTurn = false; // by the player: the game is not moving it
};

// Where everything is at the next tick.
struct Motion {
    CameraView view;
    std::array<CuePose, 2> cues;
    std::array<Vec3, 16> balls; // by number, for those without a trajectory
    bool moves = false;
};

struct Settings {
    int scale = 0; // automatic, or an explicit multiplier of 240 lines
    int filter = 3;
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

// `next` is null while the next tick is not known. `power` replaces the captured one.
bool render(const Snapshot& frame, const Motion* next, int width, int height, double fraction,
            Settings settings, std::optional<int> power, std::vector<NumberTag>& numbers);
void closeRenderer();

} // namespace billiards::native
