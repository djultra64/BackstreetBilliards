// Native ball trajectory sampling for Backstreet Billiards, by djultra64.
#pragma once

#include <array>
#include <cstdint>

namespace billiards::native {

struct TrajectoryPosition {
    double x = 0.0, y = 0.0, z = 0.0;
};

struct TrajectoryRoll {
    TrajectoryPosition axis;
    double radians = 0.0;
};

// Value owned by the render frame. Physics vectors are Q12 in guest axis
// order (table length, table width, elevation). World results use X/Y/Z.
struct TrajectoryFrame {
    struct Ball {
        std::array<std::int32_t, 3> start{}, step{}, finish{};
        double stop = 1.0;
        bool valid = false, canRoll = false;
        std::uint16_t rollDirection = 0, rollAmount = 0;
    };

    static constexpr unsigned maxBalls = 16;
    std::array<Ball, maxBalls> balls{};
    unsigned count = 0;
    std::int32_t worldWidth = 0, worldDepth = 0, centerHeight = 0;
    std::int32_t tableWidth = 0, tableDepth = 0; // 0.1 mm
};

// Register once. Capture and reset on the guest thread. A rejected capture
// empties out. Use the original draw when a capture or sample is rejected.
void registerTrajectoryHooks(const char *plugin);
void resetTrajectory();
bool captureTrajectory(TrajectoryFrame &out);

// Cumulative diagnostics. The command thread reads a snapshot of atomic counters.
int trajectoryStatus(char *out, int max);

// The displayed native tick is fraction 0. Fraction 1 gives the exact native
// center of the next tick. False leaves this ball on its captured draw pose.
bool sampleTrajectory(const TrajectoryFrame &frame, unsigned ball, double fraction,
                      TrajectoryPosition &out);

// Optional world-space rotation to premultiply onto the current ball's
// orientation for an extra draw. Original tick orientations come from the guest.
bool sampleTrajectoryRoll(const TrajectoryFrame &frame, unsigned ball, double fraction,
                          TrajectoryRoll &out);

} // namespace billiards::native
