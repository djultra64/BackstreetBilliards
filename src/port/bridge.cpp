// Backstreet Billiards PC port by djultra64
#include "bridge.hpp"
#include "story_sides.hpp"
#include "achievements/achievements.hpp"
#include "native/display.h"
#include "native/save_texts.hpp"
#include "music_bus.h"
#include "audio/local_music.h"
#include "audio/sendspin_player.h"
#include "input/input.hpp"
#include "scenes/scenes.hpp"
#include "scenes/music_menu.hpp"

#include <atomic>
#include <cstdlib>
#include <utility>

namespace {
billiards::scenes::SceneDetector detector;
std::atomic<std::shared_ptr<backstreet::audio::LocalMusic>> player;
std::atomic<std::shared_ptr<backstreet::audio::SendspinPlayer>> speaker;
std::atomic<bool> browserRequested{false};

// One cold boot only. The game normally accepts Start at VBlank 1970.
// Stop early for unexpected modes or a restored state. The bound prevents
// a missing disc, changed revision or stalled load from running unpaced.
constexpr unsigned bootLimit = 2100;
std::atomic<bool> firstLoad{true};
}

int bb_local_music_audible = 0;

namespace billiards::port {
void connectMusic(std::shared_ptr<backstreet::audio::LocalMusic> music) {
    player.store(std::move(music));
}
void connectSpeaker(std::shared_ptr<backstreet::audio::SendspinPlayer> network) {
    speaker.store(std::move(network));
}
void requestMusicBrowser() { browserRequested.store(true); }
bool takeMusicRequest() { return browserRequested.exchange(false); }
} // namespace billiards::port

bool bb_first_load_active() {
    static const bool keepIntro = [] {
        const char* value = std::getenv("BB_FULL_INTRO");
        return value && value[0]=='1' && value[1]==0;
    }();
    return !keepIntro && firstLoad.load(std::memory_order_relaxed);
}

void billiards::port::clearScenePrompts() {
    detector.reset();
    billiards::scenes::resetMusicMenu();
    browserRequested.store(false);
    billiards::input::publishGameplayPrompts({});
}

void bb_scene_reset() {
    // Loading a state must never fast-forward the saved match.
    firstLoad.store(false, std::memory_order_relaxed);
    billiards::port::clearScenePrompts();
    billiards::achievements::stateLoaded();
}

extern "C" void bb_port_vblank() {
    bb_native_vblank();
    billiards::achievements::update();
    billiards::port::updateStoryScreen();
    billiards::native::updateSaveTexts();
    if (billiards::scenes::updateMusicMenu()) billiards::port::requestMusicBrowser();
    auto state = detector.update();
    if (bb_first_load_active()) {
        static unsigned bootFrames = 0;
        if (++bootFrames >= bootLimit || billiards::scenes::pastFirstLoad())
            firstLoad.store(false, std::memory_order_relaxed);
    }
    state.prompts.cueBallInHand = state.cueBallInHand;
    billiards::input::publishGameplayPrompts(state.prompts);
    const auto music = player.load();
    const auto network = speaker.load();
    bb_local_music_audible = (music && music->isPlaying()) || (network && network->isPlaying());
}
