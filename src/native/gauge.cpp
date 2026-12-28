// Backstreet Billiards PC port by djultra64.
#include "gauge.hpp"

#include <algorithm>
#include <cstdint>
#include <atomic>
#include <bit>
#include <cstdio>
#include <cstdlib>
#include "cpu_state.h"
#include "display.h"

#include "mod_plugins.h"

// All addresses belong to CAROM2.EXE from SLUS-00659. See gauge.md.
namespace billiards::native {
namespace {

// The gauge routine's load of the power position identifies CAROM2.EXE.
constexpr std::uint32_t kGaugeCode = 0x8007A5C0, kGaugeWord = 0x8C421CD0;

constexpr std::uint32_t kMode = 0x800E1BD8;
constexpr std::uint32_t kPhase = 0x800E12B8;        // 0: order shot, 5: shot
constexpr std::uint32_t kStep = 0x800E1DD0;         // s32[2]; 0: moving, -1: finished
constexpr std::uint32_t kCameraMove = 0x800E1CF8;
constexpr std::uint32_t kCameraMoveBefore = 0x800E1C18;
constexpr std::uint32_t kPause = 0x800E1D60;
constexpr std::uint32_t kPlayer = 0x800E1544;
constexpr std::uint32_t kHard = 0x801865C8;         // u32[4], by player
constexpr std::uint32_t kPower = 0x800E1CD0;
constexpr std::uint32_t kMaximum = 0x800E1C14;

constexpr std::uint32_t kTaken = 0x800E1D10;
constexpr std::uint32_t kReplay = 0x800E1A64, kScripted = 0x800E1538;
constexpr std::uint32_t kCpu = 0x800C57E8, kPad = 0x800B3128;
constexpr int kBarWidth = 256;
constexpr std::uint32_t kMaxAge = 4;

struct Sample {
    std::uint32_t serial;
    std::uint8_t power, maximum, seats, mode; // mode bit 0 hard, bit 1 banking
};
static_assert(sizeof(Sample)==8);
using Stamp = std::uint64_t;
Stamp staged; // composing thread
std::atomic<Stamp> visible, pending[2];
// A still-active frame may already be in the GL queue when the guest
// consumes the press. Give that frame the same result without letting it
// submit a second confirmation. The serial/seat checks limit both copies.
std::atomic<Stamp> feedback[2];
std::uint32_t clockSerial; // simulation thread
struct Press {
    bool held = false;
    Stamp edge = 0;
};
Press confirm[2]; // input mutex

int word(std::uint32_t address) {
    return static_cast<std::int32_t>(psx_mod_read_word(address));
}

bool tableMode(int mode) {
    return mode == 5 || mode == 6 || (mode >= 9 && mode <= 11);
}

bool playerControls() {
    const int mode = word(kMode);
    // The guided demo plays recorded input with its CPU flag clear.
    return mode == 5 || ((mode == 9 || mode == 10) && word(0x800E1C04) != 0);
}

int humanSeat(unsigned player, bool banking) {
    if (player >= (banking ? 2u : 4u) || word(kCpu + 4*player)) return -1;
    // Both paths read the port array at 0x800B3128. Banking loads its
    // high half in the branch delay slot at 0x800723B8.
    const int pad = word(kPad + 4*player);
    return pad == 0 ? 0 : pad == 4 ? 1 : -1;
}

bool matches(Sample sample, unsigned seat, unsigned serial, int power, int maximum, int mode) {
    return (sample.seats & (1u << seat)) && sample.mode == mode &&
        sample.maximum == maximum && sample.power <= maximum &&
        serial - sample.serial <= kMaxAge && std::abs(power - int(sample.power)) <= int(kMaxAge);
}

void takePower(CPUState* cpu, std::uint32_t pc) {
    const bool banking = pc == 0x80072478u;
    if (!playerControls() || word(kPhase) != (banking ? 0 : 5) ||
        word(kPause) || word(kReplay) || word(kScripted)) return;
    if (banking && (cpu->gpr[18] > 4 || (cpu->gpr[18] & 3) ||
        cpu->gpr[2] != kTaken + cpu->gpr[18])) return;
    const unsigned player = banking ? cpu->gpr[18] / 4 : psx_mod_read_word(kPlayer);
    const int seat = humanSeat(player, banking);
    if (seat < 0) return;
    Stamp ticket = pending[seat].exchange(0);
    const auto sample = std::bit_cast<Sample>(ticket);
    const int power = word(kPower);
    const unsigned current = psx_mod_read_word(kPlayer);
    const int mode = (banking ? 2 : 0) | int(current < 4 && word(kHard + 4*current));
    if (power < 0 || cpu->gpr[3] != unsigned(power) ||
        !matches(sample, seat, clockSerial, power, word(kMaximum), mode)) {
        feedback[seat].compare_exchange_strong(ticket,0);
        return;
    }

    // This is v1 immediately before the game's store to kTaken. Leave the
    // oscillator, acceptance timing, strength calculation and physics alone.
    cpu->gpr[3] = sample.power;
}

void setPower(Gauge& gauge, int power) {
    gauge.power = std::clamp(power, 0, gauge.maximum);
    gauge.fill = gauge.power * kBarWidth / gauge.maximum;
    gauge.fraction = float(gauge.power) / float(gauge.maximum);
}
} // namespace

void registerPowerHooks(const char* plugin) {
    if (!psx_mod_register_instruction_plugin(plugin, 0x80064E68u, 0xAF830A64u, takePower) ||
        !psx_mod_register_instruction_plugin(plugin, 0x80072478u, 0xAE350000u, takePower))
        std::fprintf(stderr, "Missing shot power hook\n");
}

void clearConfirm() {
    for (auto& press : confirm) press = {};
    for (auto& ticket : pending) ticket.store(0);
    for (auto& lock : feedback) lock.store(0);
}

void sampleConfirm(unsigned seat, bool pressed, bool routed) {
    if (seat >= 2) return;
    auto& key = confirm[seat];
    if (!pressed) { key = {}; return; }
    // An SDL edge can arrive between two game pad reads. Polling also works
    // if there was no event, including a trigger mapped to Confirm.
    if (!key.held) {
        key.held = true;
        key.edge = visible.load();
    }
    if (routed && key.edge) {
        const auto sample = std::bit_cast<Sample>(key.edge);
        if (sample.seats & (1u << seat)) {
            feedback[seat].store(key.edge);
            pending[seat].store(key.edge);
        }
        key.edge = 0;
    }
}

void advancePowerClock(std::uint32_t serial) { clockSerial = serial; }
void resetPowerClock() {
    visible.store(0);
    for (auto& ticket : pending) ticket.store(0);
    for (auto& lock : feedback) lock.store(0);
}

void resetStagedGauge() { staged = 0; }
void stageGauge(Gauge& gauge, std::uint32_t serial) {
    if (!gauge.active || !gauge.seats || gauge.maximum < 1 || gauge.maximum > 255) return;
    const auto mode = std::uint8_t((gauge.banking ? 2 : 0) | int(gauge.hard));
    for (unsigned seat=0; seat<2 && !gauge.banking; ++seat) {
        const auto sample = std::bit_cast<Sample>(feedback[seat].load());
        if ((gauge.seats & (1u << seat)) &&
            matches(sample,seat,serial,gauge.power,gauge.maximum,mode))
            setPower(gauge, sample.power);
    }
    staged = std::bit_cast<Stamp>(Sample{serial,std::uint8_t(gauge.power),
        std::uint8_t(gauge.maximum),gauge.seats,mode});
}

extern "C" std::uint64_t bb_native_power_stamp() { return staged; }
extern "C" void bb_native_power_visible(std::uint64_t stamp) { visible.store(stamp); }

Gauge captureGauge() {
    if (psx_mod_read_word(kGaugeCode) != kGaugeWord || !tableMode(word(kMode))) return {};

    // Same test as the game's gauge routine at 0x8007A544.
    const int phase = word(kPhase);
    const int step = word(kStep), otherStep = word(kStep + 4);
    const bool orderShot = phase == 0 && word(kCameraMove) == 0 &&
                           word(kCameraMoveBefore) == 0 && (step != -1 || otherStep != -1);
    const int maximum = word(kMaximum);
    if ((phase != 5 && !orderShot) || maximum <= 0) return {};

    Gauge gauge;
    gauge.visible = true;
    // The order shot has one step per player and a single shared bar.
    gauge.active = word(kPause) == 0 && (step == 0 || (orderShot && otherStep == 0));
    const auto player = psx_mod_read_word(kPlayer);
    gauge.hard = player < 4 && word(kHard + player * 4) != 0;
    gauge.maximum = maximum;
    gauge.banking = orderShot;
    if (orderShot && playerControls() && !word(kReplay) && !word(kScripted)) {
        // Both seats see the oscillator. Keep the first player's result on
        // the scale while the other player completes the lag.
        for (unsigned i = 0; i < 2; ++i) {
            if (word(kStep + 4*i) == 0 || humanSeat(i,true) < 0) continue;
            const int power = word(kTaken + 4*i);
            if (power >= 0 && power <= maximum) gauge.locked[i] = power;
        }
    }
    if (gauge.active && playerControls() && !word(kReplay) && !word(kScripted)) {
        const auto add = [&](unsigned p) {
            const int seat = humanSeat(p, orderShot);
            if (seat >= 0) gauge.seats |= std::uint8_t(1u << seat);
        };
        if (!orderShot) add(player);
        else {
            if (!step) add(0);
            if (!otherStep) add(1);
        }
    }
    setPower(gauge, !orderShot && step > 0 ? word(kTaken) : word(kPower));
    return gauge;
}

} // namespace billiards::native
