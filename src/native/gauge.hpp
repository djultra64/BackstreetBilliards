// Backstreet Billiards PC port by djultra64.
#pragma once
#include <cstdint>

namespace billiards::native {

struct Gauge {
    bool visible = false; // the game shows the power gauge
    bool active = false;  // the bar is moving; false once confirmed or paused
    bool hard = false;    // HARD: red bar, 100/200 scale
    float fraction = 0;   // power / maximum
    int power = 0;        // raw position, 0..maximum
    int maximum = 0;      // usually 60; depends on the player's attributes
    std::uint8_t seats = 0; // human players who can confirm this sample
    bool banking = false;
    int locked[2] = {-1,-1}; // accepted human banking powers in player order
    int fill = 0;         // width of the bar in game pixels, 0..256
};

// Reads the newest power sample, without changing the game. Call it on the guest
// thread at 0x800627EC, when the table loop has just built its ordering table, and
// draw it in the image made from that same table. See gauge.md.
Gauge captureGauge();

// The HUD paints the sample in its current slot. Only the swap thread publishes
// the slot, and only a mapped, unsuppressed human press can select it.
void stageGauge(Gauge& gauge, std::uint32_t serial);
void resetStagedGauge();
void sampleConfirm(unsigned seat, bool pressed, bool routed);
void clearConfirm();
void registerPowerHooks(const char* plugin);
void advancePowerClock(std::uint32_t serial);
void resetPowerClock();

} // namespace billiards::native
