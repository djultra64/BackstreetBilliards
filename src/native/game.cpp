// Native table renderer for SLUS-00659, by djultra64.
// Observe the simulation while it builds the scene. Never wait for a second
// image, write to game memory or run game code on the graphics thread.
#include "display.h"
#include "display_options.hpp"
#include "snapshot.hpp"
#include "menu_frame.hpp"
#include "story.hpp"
#include "world.hpp"
#include "input/input_detail.hpp"
#include "scenes/scenes.hpp"
#include "video/cadence.h"
#include "wide/bb_wide.h"

#include "cpu_state.h"
#include "gpu.h"
#include "mod_plugins.h"
#include "presentation_gpu.h"

#include <SDL3/SDL_timer.h>
#include <algorithm>
#include <cstdio>
#include <cstring>

extern "C" void bb_input_select_prompt_frame(std::uint32_t frame);

namespace billiards::native {
Statistics stats;

namespace {
// Preserve the original package id and option values for existing save files.
constexpr char plugin[] = "bb.high-refresh";
constexpr char cadenceOption[] = "cadence";
struct Rate { const char* name; int frames; };
constexpr Rate rates[] = {{"original", 0}, {"auto", 0}, {"120", 120}, {"uncapped", 1000}};
static_assert(std::size(rates) == BB_CADENCE_COUNT);
std::atomic<int> rate{BB_CADENCE_AUTO};
std::atomic<TableOptions> settings{TableOptions{}};
static_assert(std::atomic<TableOptions>::is_always_lock_free);
std::atomic<bool> enabled{false}, active{false};

// The pad has been read and the game has applied it just before VSync, when the
// scene is already on its way. That update follows it on the same slot.
struct Slot {
    std::atomic<bool> owned{false};
    std::atomic<int> power{-1}; // gauge, if newer than the scene
    std::atomic<bool> known{false}; // `next` is complete and does not change again
    Motion next;
    Snapshot frame;

    const Motion* motion() const {
        return known.load(std::memory_order_acquire) ? &next : nullptr;
    }
    std::optional<int> latestPower() const {
        const int value = power.load();
        return value < 0 ? std::nullopt : std::optional(value);
    }
};
// One currently drawing, one available for display and one being built.
// Superseded states go back to the pool, never into a FIFO.
Slot pool[3];
std::atomic<Slot*> ready{nullptr};
Slot* current = nullptr; // GL only
bool held = false; // GL only: `current` stays for more than its tick
Slot* lastBuilt = nullptr; // guest thread only

void release(Slot* slot) {
    if (slot) slot->owned.store(false, std::memory_order_release);
}

Slot* acquire() {
    for (auto& slot : pool) {
        bool free = false;
        if (slot.owned.compare_exchange_strong(free, true, std::memory_order_acquire)) return &slot;
    }
    return nullptr;
}

// The render thread owns the inspection view. Its clock is independent of
// both simulation steps and the number of swaps the GPU can complete.
struct Inspection {
    Orbit angle;
    std::uint64_t time = 0;
    unsigned session = 0;
    int seat = -1;
    bool available = false;

    void sample(const Snapshot& frame) {
        const auto now = SDL_GetTicksNS();
        const double dt = time ? double(now-time)*1e-9 : 0;
        time = now;
        using S = input::GameplayScene;
        const auto mode = S((frame.prompts >> 8) & 255);
        const int player = int((frame.prompts >> 16) & 255)-1;
        const bool allow = frame.canTurn && (mode == S::Aim || mode == S::BallPlacement ||
                                              mode == S::FreeCamera || mode == S::ShotPower);
        if (frame.session != session || seat != player || !allow) angle = {};
        session = frame.session;
        seat = player;
        const auto device = allow ? input::orbitInput(player) : input::OrbitInput{};
        available = device.available;
        if (!available || device.center) angle = {};
        else angle.advance(frame.view, dt, device.x, device.y);
    }
};
Inspection inspection;
bool composed = false;
std::vector<NumberTag> numbers;
unsigned session = 1;
World world;
BallCapture balls;
CameraPath cameraPath;
std::array<CuePath, 2> cuePaths;
std::uint64_t sequence = 0;
bool building = false;
bool installed = false;
bool inTable = false;

void leaveTable() {
    closeMenu();
    closeStory();
    active = false;
    release(ready.exchange(nullptr));
    ++session;
    inTable = building = false;
    lastBuilt = nullptr;
    world.reset();
    balls.reset();
    cameraPath.reset();
    cuePaths = {};
    resetTrajectory();
    sequence += 8; // expire any in-flight swaps across a load or a scene change
    advancePowerClock(std::uint32_t(sequence));
    resetPowerClock();
}

void checkTable() {
    if (!inTable) return;
    const unsigned mode = psx_mod_read_word(0x800E1BD8u);
    if ((mode != 5 && mode != 6 && mode != 9 && mode != 10 && mode != 11) ||
        psx_mod_read_half(0x8016FB00u) != 512)
        leaveTable();
}

std::atomic<MenuSound> menuSound{MenuSound::None};

// The game's sound routine takes the sound and the volume of the effects.
void soundMenu(CPUState* cpu) {
    constexpr std::uint32_t play = 0x800244E8u, volume = 0x800E1AE8u;
    const auto sound = menuSound.exchange(MenuSound::None);
    if (sound == MenuSound::None) return;
    const CPUState saved = *cpu;
    cpu->pc = 0;
    cpu->gpr[4] = std::uint32_t(sound);
    cpu->gpr[5] = psx_mod_read_half(volume);
    psx_dispatch_call(cpu, play, saved.gpr[31]);
    *cpu = saved;
}

void onDrawOt(CPUState* cpu, std::uint32_t) {
    if (!enabled) return;
    if (isStoryDraw(cpu->gpr[31])) {
        if (inTable) leaveTable();
        closeMenu();
        building = false;
        soundMenu(cpu);
        captureStory(cpu->gpr[4]);
        return;
    }
    closeStory();
    if (cpu->gpr[31] == kFrontendDrawReturn || cpu->gpr[31] == kTitleDrawReturn) {
        if (inTable) leaveTable();
        building = false;
        if (cpu->gpr[31] == kTitleDrawReturn) captureTitle();
        else {
            soundMenu(cpu);
            captureMenu();
        }
        return;
    }
    building = cpu->gpr[31] == 0x80062638u && psx_mod_read_half(0x8016FB00u) == 512;
    if (building) {
        closeMenu();
        inTable = true;
        world.beginScene();
    } else if (inTable && psx_mod_read_half(0x8016FB00u) != 512) {
        leaveTable();
    }
}

void onLocal(CPUState* cpu, std::uint32_t) {
    if (!building) return;
    balls.onLocalMatrix(cpu->gpr[4], cpu->gpr[5]);
}

void onSet(CPUState* cpu, std::uint32_t) {
    if (building) balls.onSetMatrix(cpu->gpr[4]);
}
void onObject(CPUState* cpu, std::uint32_t) { if (building) world.onObject(*cpu); }
void onBalls(CPUState*, std::uint32_t) { if (building) balls.onBalls(); }
void onPoint(CPUState* cpu, std::uint32_t) { if (building) world.onPoint(*cpu); }
void onQuad(CPUState* cpu, std::uint32_t) { if (building) world.onQuad(*cpu); }

std::uint32_t tablePrompts(bool powerGlyph) {
    const auto state = scenes::readScene();
    const auto& p = state.prompts;
    return (1u << 25) | (state.cueBallInHand ? 1u << 24 : 0u) |
        (std::uint32_t(p.seat + 1) << 16) | (std::uint32_t(p.scene) << 8) |
        (powerGlyph ? unsigned(input::detail::EmbeddedPower) : 0u);
}

Motion resting(const Snapshot& frame) {
    Motion next{frame.view, frame.cues, {}, false};
    for (const Ball& ball : frame.balls) next.balls[ball.index] = ball.centre;
    return next;
}

// The controls as the last logic tick left them, at the end of the drawn motion.
Motion follow(const Snapshot& frame, const CameraPose* pose) {
    Motion next = resting(frame);
    if (pose) {
        const Step step = cameraPath.advance(*pose, next.view);
        if (step == Step::Cut) return next;
        next.moves = step == Step::Moves;
    }
    for (const Ball& ball : frame.balls) {
        constexpr double replaced = 256; // no ball is so fast
        const Vec3 centre = ballCentre(ball.index);
        const double way = length(centre - ball.centre);
        if (way == 0 || way > replaced) continue;
        next.balls[ball.index] = centre;
        next.moves = true;
    }
    for (int i = 0; i < 2; ++i)
        next.moves |= cuePaths[i].advance(captureCue(i), next.cues[i]) == Step::Moves;
    return next;
}

void sealMotion(Slot& slot) {
    auto& frame = slot.frame;
    slot.known = false;
    slot.power = -1;
    CameraPose pose;
    frame.hasCamera = captureCamera(frame.scene.camera, pose);
    frame.canTurn = frame.hasCamera && pose.move == 0;
    if (frame.hasCamera) ++stats.precise;
    // The Trick Shot loop runs its logic after the wait. Show the way from the last
    // pose to this one there, instead of guessing the next.
    const auto mode = psx_mod_read_word(0x800E1BD8u);
    if ((mode == 9 || mode == 10) && rate.load() != BB_CADENCE_ORIGINAL) {
        frame.view = cameraPath.drawn();
        for (int i = 0; i < 2; ++i) frame.cues[i] = cuePaths[i].drawn();
        slot.next = follow(frame, frame.hasCamera ? &pose : nullptr);
        slot.known = slot.next.moves;
    }
    CameraView view;
    if (frame.hasCamera) view = cameraPath.seal(pose);
    else cameraPath.reset();
    std::array<CuePose, 2> cues;
    for (int i = 0; i < 2; ++i) cues[i] = cuePaths[i].seal(captureCue(i));
    if (!slot.known) {
        frame.view = view;
        frame.cues = cues;
    }
    frame.aimed = captureCue(0);
}

void finishScene(CPUState*, std::uint32_t) {
    if (!building) return;
    building = false;
    lastBuilt = nullptr;
    Slot* slot = acquire();
    if (!slot) { ++stats.missed; return; }
    auto& frame = slot->frame;
    const auto fail = [&]() {
        active = false;
        release(ready.exchange(nullptr));
        release(slot);
    };
    const auto index = psx_mod_read_word(0x800E1A84u);
    if (index > 1 || !world.seal(frame.scene)) {
        ++stats.worldFailed;
        return fail();
    }
    balls.seal();
    const auto ot = 0x801090B8u + index * 20u;
    if (!captureLayers(ot, frame.layers, LayerCaptureStage::Built, &world, &balls)) {
        ++stats.layersFailed;
        stats.failedAddress = frame.layers.failedSource;
        stats.layerError = unsigned(frame.layers.error);
        return fail();
    }
    frame.balls = balls.balls();
    frame.ghosts = balls.ghosts();
    frame.gauge = captureGauge();
    sealMotion(*slot);
    frame.prompts = tablePrompts(frame.layers.powerGlyph.present);
    frame.phase = int(psx_mod_read_word(0x800E12B8u));
    // Same 0..60 iris that 0x80062868 applies to the previous display buffer.
    frame.iris = std::clamp(int(psx_mod_read_word(0x800E1C50u)), 0, 60);
    frame.ui.ready = false;
    if (frame.iris > 0) readTableUI(frame.layers,frame.gauge,frame.ui);
    frame.session = session;
    frame.moving = captureTrajectory(frame.trajectory);
    if (frame.phase == 8) ++stats.movingTicks;
    if (frame.moving) ++stats.motion;
    // The disc uploads and CLUTs are in the CPU image. Never read pixels back
    // from the GPU or hand a live guest pointer to the compositor.
    std::memcpy(frame.vram.data(), gpu_get_vram(), sizeof(frame.vram));
    frame.serial = ++sequence;
    advancePowerClock(std::uint32_t(sequence));
    stats.capturedPower = frame.gauge.power;
    stats.taken = psx_mod_read_word(0x800E1D10u);
    stats.phase = frame.phase;
    stats.balls = int(frame.balls.size());
    stats.objects = int(frame.scene.instances.size());
    ++stats.submitted;
    lastBuilt = slot;
    release(ready.exchange(slot));
    active = true;
}

void beforeSync(CPUState* cpu, std::uint32_t) {
    if (cpu->gpr[31] != 0x8006A6F8u || !lastBuilt || !active) return;
    const auto& frame = lastBuilt->frame;
    if (!lastBuilt->known) {
        // The logic of the next tick is done, so its pose is exact and not a guess.
        CameraPose pose;
        const bool ready = !frame.hasCamera || captureNextCamera(pose);
        lastBuilt->next = ready ? follow(frame, frame.hasCamera ? &pose : nullptr) : resting(frame);
        lastBuilt->known.store(true, std::memory_order_release);
        if (lastBuilt->next.moves) ++stats.turned;
    }
    if (frame.gauge.active) {
        const Gauge latest = captureGauge();
        if (latest.visible && latest.maximum == frame.gauge.maximum &&
            latest.hard == frame.gauge.hard && latest.power < 255) {
            lastBuilt->power = latest.power;
            stats.capturedPower = latest.power;
            if (!latest.active) stats.taken = psx_mod_read_word(0x800E1D10u);
        }
    }
    ++stats.updates;
}

// The engine's display scheduler supplies times and present-thread slots.
// The title's OpenGL compositor fills the drawable directly.
int displaySource(void*, int, int, int, int, int, int*) { return 0; }
std::uint64_t noGuestFrame(void*, double) { return 0; }

void setRate(int next) {
    rate = next;
    const bool extra = next != BB_CADENCE_ORIGINAL;
    if (extra && !installed) {
        psx_presentation_gpu_set_provider(displaySource, nullptr);
        psx_presentation_gpu_set_display_rate(noGuestFrame);
        psx_presentation_gpu_set_native_display_rate(1);
        psx_presentation_gpu_set_wide_display_rate(1);
        installed = true;
    } else if (!extra && installed) {
        psx_presentation_gpu_acquire();
        psx_presentation_gpu_set_display_rate(nullptr);
        psx_presentation_gpu_set_native_display_rate(0);
        psx_presentation_gpu_set_provider(nullptr, nullptr);
        installed = false;
    }
    if (extra) (void)psx_presentation_gpu_set_target_fps(rates[next].frames);
}

int changeOption(const char* option, const char* value) {
    if (!option || !value) return 0;
    if (!std::strcmp(option,cadenceOption)) {
        for (int i=0; i<BB_CADENCE_COUNT; ++i)
            if (!std::strcmp(value,rates[i].name)) { setRate(i); return 1; }
        return 0;
    }
    auto next = settings.load();
    auto choose = [&](const auto& choices,std::uint8_t& index) {
        for (std::size_t i=0; i<choices.size(); ++i) {
            if (std::strcmp(value,choices[i].value)) continue;
            index = std::uint8_t(i);
            settings.store(next);
            return 1;
        }
        return 0;
    };
    if (!std::strcmp(option,"resolution")) return choose(resolutionOptions,next.resolution);
    if (!std::strcmp(option,"filter")) return choose(filterOptions,next.filter);
    if (!std::strcmp(option,"smoothing")) return choose(smoothingOptions,next.smoothing);
    return 0;
}

void activate() {
    settings.store({});
    char value[24]{};
    if (!psx_mod_current_option_value(cadenceOption, value, sizeof value) ||
        !changeOption(cadenceOption, value)) setRate(BB_CADENCE_AUTO);
    for (const auto* name : {"resolution","filter","smoothing"})
        if (psx_mod_current_option_value(name,value,sizeof value)) changeOption(name,value);
    enabled = true;
}

void deactivate() {
    enabled = false;
    leaveTable();
    setRate(BB_CADENCE_ORIGINAL);
}

int status(const char*, char* reply, int cap) {
    return std::snprintf(reply, std::size_t(cap),
        "active=%d rate=%s scene=%u drawn=%u missed=%u rejected_world=%u rejected_hud=%u "
        "error=%u address=%08x res=%dx%d msaa=%d objects=%d balls=%d phase=%d "
        "power=%u shown=%u taken=%u motion=%u/%u extra=%u turn=%u/%u sync=%u",
        int(active.load()), rates[rate.load()].name, stats.submitted.load(), stats.presented.load(),
        stats.missed.load(), stats.worldFailed.load(), stats.layersFailed.load(),
        stats.layerError.load(), stats.failedAddress.load(), stats.width.load(), stats.height.load(),
        stats.msaa.load(), stats.objects.load(), stats.balls.load(), stats.phase.load(),
        stats.capturedPower.load(), stats.shownPower.load(), stats.taken.load(),
        stats.motion.load(), stats.movingTicks.load(), stats.extra.load(), stats.turned.load(),
        stats.precise.load(), stats.updates.load());
}

PSX_MOD_CONSTRUCTOR(bb_register_table_renderer) {
    psx_mod_register_session_reset_plugin(plugin, deactivate);
    psx_mod_register_activation_plugin(plugin, activate);
    psx_mod_register_option_changed_plugin(plugin, changeOption);
    psx_mod_register_savestate_plugin(plugin, leaveTable);
    psx_mod_register_function_entry_plugin(plugin, 0x80083514u, onDrawOt);
    psx_mod_register_function_entry_plugin(plugin, 0x80084074u, onLocal);
    psx_mod_register_function_entry_plugin(plugin, 0x80082A10u, onSet);
    psx_mod_register_function_entry_plugin(plugin, 0x8007DB30u, onObject);
    psx_mod_register_function_entry_plugin(plugin, 0x8007B98Cu, onBalls);
    psx_mod_register_function_entry_plugin(plugin, 0x80089994u, onPoint);
    psx_mod_register_function_entry_plugin(plugin, 0x800899F4u, onQuad);
    psx_mod_register_function_entry_plugin(plugin, 0x8006EB0Cu, beforeSync);
    if (!psx_mod_register_instruction_plugin(plugin, 0x800627ECu, 0x8FBF0028u, finishScene))
        std::fprintf(stderr, "Table renderer: missing end-of-scene hook\n");
    registerTrajectoryHooks(plugin);
    registerPowerHooks(plugin);
    psx_mod_register_command("native_status", status);
    psx_mod_register_command("trajectory_status",
        [](const char*, char* out, int cap) { return trajectoryStatus(out,cap); });
}
} // namespace

TableOptions tableOptions() { return settings.load(); }
void playMenuSound(MenuSound sound) { menuSound = sound; }
extern "C" BBCadence bb_cadence_get() { return BBCadence(rate.load()); }
extern "C" void bb_native_vblank() { checkTable(); checkMenu(); checkStory(); }
extern "C" int bb_native_pending() { return active; }

extern "C" int bb_native_has_motion() {
    if (!active || !current || ready.load() || rate.load() == BB_CADENCE_ORIGINAL) return false;
    const Motion* next = current->motion();
    return inspection.angle.moving || (!held && (current->frame.moving || (next && next->moves)));
}

extern "C" int bb_native_draw(int w, int h, double fraction) {
    composed = false;
    resetStagedGauge();
    const bool extra = fraction > 0;
    if (!active || w < 1 || h < 1) return 0;
    if (!extra) {
        if (Slot* next = ready.exchange(nullptr)) {
            release(current);
            current = next;
            held = false;
        } else held = rate.load() != BB_CADENCE_ORIGINAL;
    } else if (!bb_native_has_motion()) return 0;
    if (!current || !active) return 0;
    auto& frame = current->frame;
    const auto quality = tableOptions();
    const auto power = current->latestPower();
    inspection.sample(frame);
    const Settings options{resolutionOptions[quality.resolution].multiplier,
                           quality.filter,quality.smoothing,inspection.angle};
    if (held) fraction = 1; // where its motion ends
    if (!render(frame, current->motion(), w, h, fraction, options, power, numbers))
        return 0;
    composed = true;
    bb_input_select_prompt_frame(frame.prompts);
    stats.shownPower = power.value_or(frame.gauge.power);
    if (extra) ++stats.extra;
    else ++stats.presented;
    return 1;
}

HudView tableHud() {
    if (!composed || !active || !current || !current->frame.ui.ready) return {};
    const auto& frame = current->frame;
    auto gauge = frame.gauge;
    // Read once more after the scene pass. This is the latest input sample
    // from the game, including a completed confirmation, never an estimate.
    const auto latest = current->latestPower();
    if (latest && gauge.visible && gauge.maximum > 0) {
        gauge.power = *latest;
        gauge.fraction = float(gauge.power) / float(gauge.maximum);
        gauge.fill = gauge.power * 256 / gauge.maximum;
    }
    if (frame.ui.power) stageGauge(gauge, std::uint32_t(frame.serial));
    stats.shownPower = gauge.power;
    return {&frame.ui, gauge, inspection.angle.displaced(), inspection.available, numbers, float(frame.iris)/60.f};
}

extern "C" void bb_native_shutdown_gl() {
    composed = false;
    inspection = {};
    closeRenderer();
    release(current);
    current = nullptr;
}
} // namespace billiards::native
