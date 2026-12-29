// Backstreet Billiards PC port by djultra64.
#include "achievements.hpp"

#include "rl_achievements.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>

extern "C" uint8_t* g_psx_ram;

namespace {
constexpr uint32_t ramSize = 0x200000;
constexpr uint32_t modeAddress = 0x0e1bd8;
constexpr uint32_t lastMenuMode = 2;

// What the memory card restores: speed records and tricks, then the story.
constexpr uint32_t recordsAddress = 0x0bdadc;
constexpr uint32_t recordsSize = 0x4d;
constexpr uint32_t storyAddress = 0x174ae0;
constexpr uint32_t storySize = 0x40;
using SavedData = std::array<uint8_t, recordsSize + storySize>;

uint32_t readRam(uint32_t address, uint8_t* buffer, uint32_t size, void*) {
    if (address >= ramSize || size > ramSize - address) return 0;
    std::memcpy(buffer, g_psx_ram + address, size);
    return size;
}

bool start() {
    rl_ach_set_info(nullptr, BB_VERSION);
    rl_ach_init("psx", readRam, nullptr);
    std::atexit(rl_ach_shutdown);
    return true;
}

// The game only changes this data in its menus when it reads a memory card.
void watchMemoryCard() {
    static SavedData known{};
    SavedData now;
    std::memcpy(now.data(), g_psx_ram + recordsAddress, recordsSize);
    std::memcpy(now.data() + recordsSize, g_psx_ram + storyAddress, storySize);
    if (now == known) return;
    known = now;
    uint32_t mode;
    std::memcpy(&mode, g_psx_ram + modeAddress, sizeof mode);
    const bool empty = std::all_of(now.begin(), now.end(), [](uint8_t value) { return value == 0; });
    if (mode <= lastMenuMode && !empty) rl_ach_save_loaded();
}
} // namespace

void billiards::achievements::update() {
    static const bool started = start();
    if (!started) return;
    watchMemoryCard();
    rl_ach_frame();
}

void billiards::achievements::stateLoaded() {
    rl_ach_save_loaded();
    rl_ach_casual("save_state");
}
