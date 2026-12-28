// High-refresh presentation for Backstreet Billiards, by djultra64.
// Connects the scene reader and the presenter to the game and the runtime.
#include "cadence.h"
#include "high_refresh_scene.hpp"
#include "wide/bb_wide.h"

#include "cpu_state.h"
#include "mod_plugins.h"
#include "presentation_gpu.h"

#include <atomic>
#include <cinttypes>
#include <cstdio>
#include <cstring>

namespace {

using billiards::video::Frame;
using billiards::video::Presenter;
using billiards::video::SceneCapture;

constexpr const char *kPlugin = "bb.high-refresh"; // package and plugin id
constexpr const char *kFeature = "high-refresh";
constexpr const char *kOption = "cadence";

// CAROM2.EXE (USA).
constexpr std::uint32_t kGsDrawOt = 0x80083514u;
constexpr std::uint32_t kTableDrawReturn = 0x80062638u; // the game loop's GsDrawOt call
constexpr std::uint32_t kObjectSorter = 0x8007DB30u;
constexpr std::uint32_t kLibraryObjectSorter = 0x80085DA4u;
constexpr std::uint32_t kBallSorter = 0x8007B98Cu;
constexpr std::uint32_t kGsGetLs = 0x80084074u;
constexpr std::uint32_t kGsGetLws = 0x80084344u;
constexpr std::uint32_t kGsSetLsMatrix = 0x80082A10u;
constexpr std::uint32_t kRotTransPers = 0x80089994u;
constexpr std::uint32_t kRotAverage4 = 0x800899F4u;

struct CadenceInfo {
    const char *id;
    int target; // images per second, 0 = the display's refresh rate
};
constexpr CadenceInfo kCadences[BB_CADENCE_COUNT] = {
    {"original", 0}, {"auto", 0}, {"120", 120}, {"uncapped", 1000}};

constexpr const char *kRefusalCounters[] = {
    "bb.high-refresh.scenes",          "bb.high-refresh.not_resident",
    "bb.high-refresh.no_camera",       "bb.high-refresh.environment",
    "bb.high-refresh.ordering_table",  "bb.high-refresh.command",
    "bb.high-refresh.draw_area",       "bb.high-refresh.feedback",
};
static_assert(sizeof kRefusalCounters / sizeof *kRefusalCounters ==
              std::size_t(SceneCapture::Refusal::Count));

SceneCapture s_capture;
Presenter s_presenter;
std::uint64_t s_sequence = 0;
bool s_installed = false; // provider and callbacks are registered
bool s_inSession = false; // the feature is part of the running plan
std::atomic<int> s_cadence{BB_CADENCE_AUTO};
std::atomic<bool> s_active{false};
std::atomic<std::uint64_t> s_scenes{0}, s_refused{0};

int provide(void *user, int x, int y, int width, int height, int, int *) {
    static_cast<Presenter *>(user)->provide(x, y, width, height);
    return 0; // native images are always shown exactly as the game drew them
}

std::uint64_t prepare(void *user, double alpha) {
    return static_cast<Presenter *>(user)->prepare(alpha);
}

void uninstall() {
    s_active = false;
    s_capture.reset();
    if (!s_installed)
        return;
    s_installed = false;
    psx_presentation_gpu_acquire();
    psx_presentation_gpu_set_display_rate(nullptr); // also clears the target and the wide opt-in
    psx_presentation_gpu_set_native_display_rate(0);
    psx_presentation_gpu_set_provider(nullptr, nullptr);
    s_presenter.clear();
}

void applyCadence() {
    const int cadence = s_cadence;
    if (cadence == BB_CADENCE_ORIGINAL) {
        uninstall();
        return;
    }
    if (!s_installed) {
        s_capture.reset();
        psx_presentation_gpu_set_provider(provide, &s_presenter);
        psx_presentation_gpu_set_display_rate(prepare);
        psx_presentation_gpu_set_native_display_rate(1);
        psx_presentation_gpu_set_wide_display_rate(1);
        s_installed = true;
    }
    (void)psx_presentation_gpu_set_target_fps(kCadences[cadence].target);
    s_active = true;
}

void onActivate() {
    char value[16];
    BBCadence cadence = BB_CADENCE_AUTO;
    if (psx_mod_current_option_value(kOption, value, sizeof value))
        (void)bb_cadence_parse(value, &cadence);
    s_cadence = cadence;
    s_inSession = true;
    applyCadence();
}

void onSessionReset() {
    uninstall();
    s_inSession = false;
}

int onOptionChanged(const char *option, const char *value) {
    BBCadence cadence;
    if (std::strcmp(option, kOption) != 0 || !bb_cadence_parse(value, &cadence))
        return 0;
    s_cadence = cadence;
    if (s_inSession)
        applyCadence();
    return 1;
}

// A restored state is a different moment: nothing before it may be paired.
void onStateRestored() {
    s_capture.reset();
    ++s_sequence;
    if (!s_installed)
        return;
    psx_presentation_gpu_acquire();
    s_presenter.clear();
}

void onDrawOt(CPUState *cpu, std::uint32_t) {
    bb_wide_hide_idle_cursor(); // its own hook can run after this one
    if (!s_installed)
        return;
    ++s_sequence;
    if (cpu->gpr[31] == kTableDrawReturn) {
        if (Frame *frame = s_presenter.acquire()) {
            const SceneCapture::Refusal refusal = s_capture.seal(cpu->gpr[4], *frame);
            psx_mod_counter_add(kRefusalCounters[int(refusal)], 1);
            if (refusal == SceneCapture::Refusal::None) {
                frame->sequence = s_sequence;
                s_scenes.fetch_add(1, std::memory_order_relaxed);
                s_presenter.submit(frame);
            } else {
                s_refused.fetch_add(1, std::memory_order_relaxed);
                s_presenter.discard(frame);
            }
        }
    }
    s_capture.reset();
}

void onGetLs(CPUState *cpu, std::uint32_t) {
    if (s_installed)
        s_capture.onLocalMatrix(cpu->gpr[4], cpu->gpr[5]);
}

void onGetLws(CPUState *cpu, std::uint32_t) {
    if (s_installed)
        s_capture.onLocalMatrix(cpu->gpr[4], cpu->gpr[6]);
}

void onSetLsMatrix(CPUState *cpu, std::uint32_t) {
    if (s_installed)
        s_capture.onSetMatrix(*cpu);
}

void onObjectSorter(CPUState *cpu, std::uint32_t) {
    if (s_installed)
        s_capture.onObject(*cpu);
}

void onLibraryObjectSorter(CPUState *cpu, std::uint32_t) {
    if (s_installed)
        s_capture.onLibraryObject(*cpu);
}

void onBallSorter(CPUState *cpu, std::uint32_t) {
    if (s_installed)
        s_capture.onBalls(*cpu);
}

void onRotTransPers(CPUState *cpu, std::uint32_t) {
    if (s_installed)
        s_capture.onPoints(*cpu, 1);
}

void onRotAverage4(CPUState *cpu, std::uint32_t) {
    if (s_installed)
        s_capture.onPoints(*cpu, 4);
}

// Debug server: {"cmd":"mod_cmd","name":"hr_status"}. Runs on its own thread.
int statusCommand(const char *, char *reply, int cap) {
    BBCadenceStatus s;
    bb_cadence_status(&s);
    return std::snprintf(reply, std::size_t(cap),
                         "cadence=%s active=%d scenes=%" PRIu64 " refused=%" PRIu64
                         " pairs=%" PRIu64 " cuts=%" PRIu64 " samples=%" PRIu64 " dropped=%" PRIu64
                         " moving=%" PRIu32 " triangles=%" PRIu32 " build_us=%" PRIu32
                         " presents=%" PRIu64 " late=%" PRIu64 " gaps=%" PRIu64
                         " mismatched=%" PRIu64 " uncopied=%" PRIu64,
                         bb_cadence_id(bb_cadence_get()), s.active, s.scenes, s.refused, s.pairs,
                         s.cuts, s.samples, s.dropped, s.moving_objects, s.triangles,
                         s.build_microseconds, s.presents, s.late, s.gaps, s.mismatched,
                         s.uncopied);
}

} // namespace

extern "C" BBCadence bb_cadence_get(void) { return BBCadence(s_cadence.load()); }

extern "C" int bb_cadence_set(BBCadence cadence) {
    const char *id = bb_cadence_id(cadence);
    if (!id || !psx_mod_feature_set_option(kPlugin, kFeature, kOption, id))
        return 0;
    return psx_mod_set_option_live(kPlugin, kFeature, kOption, id) == 1;
}

extern "C" const char *bb_cadence_id(BBCadence cadence) {
    return unsigned(cadence) < BB_CADENCE_COUNT ? kCadences[cadence].id : nullptr;
}

extern "C" int bb_cadence_parse(const char *id, BBCadence *out) {
    for (int i = 0; id && i < BB_CADENCE_COUNT; ++i)
        if (std::strcmp(id, kCadences[i].id) == 0) {
            *out = BBCadence(i);
            return 1;
        }
    return 0;
}

extern "C" void bb_cadence_status(BBCadenceStatus *out) {
    const auto &p = s_presenter.status;
    out->active = s_active;
    out->scenes = s_scenes;
    out->refused = s_refused;
    out->pairs = p.pairs;
    out->cuts = p.cuts;
    out->samples = p.samples;
    out->dropped = p.dropped;
    out->moving_objects = p.moving;
    out->triangles = p.triangles;
    out->build_microseconds = p.buildMicros;
    out->presents = p.presents;
    out->late = p.late;
    out->gaps = p.gaps;
    out->mismatched = p.mismatched;
    out->uncopied = p.uncopied;
}

PSX_MOD_CONSTRUCTOR(bb_high_refresh_register) {
    (void)psx_mod_register_session_reset_plugin(kPlugin, onSessionReset);
    (void)psx_mod_register_activation_plugin(kPlugin, onActivate);
    (void)psx_mod_register_option_changed_plugin(kPlugin, onOptionChanged);
    (void)psx_mod_register_savestate_plugin(kPlugin, onStateRestored);
    (void)psx_mod_register_function_entry_plugin(kPlugin, kGsDrawOt, onDrawOt);
    (void)psx_mod_register_function_entry_plugin(kPlugin, kObjectSorter, onObjectSorter);
    (void)psx_mod_register_function_entry_plugin(kPlugin, kLibraryObjectSorter,
                                                 onLibraryObjectSorter);
    (void)psx_mod_register_function_entry_plugin(kPlugin, kBallSorter, onBallSorter);
    (void)psx_mod_register_function_entry_plugin(kPlugin, kGsGetLs, onGetLs);
    (void)psx_mod_register_function_entry_plugin(kPlugin, kGsGetLws, onGetLws);
    (void)psx_mod_register_function_entry_plugin(kPlugin, kGsSetLsMatrix, onSetLsMatrix);
    (void)psx_mod_register_function_entry_plugin(kPlugin, kRotTransPers, onRotTransPers);
    (void)psx_mod_register_function_entry_plugin(kPlugin, kRotAverage4, onRotAverage4);
    (void)psx_mod_register_command("hr_status", statusCommand);
}
