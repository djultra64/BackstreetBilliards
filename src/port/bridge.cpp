// Backstreet Billiards PC port by djultra64
#include "bridge.hpp"
#include "music_bus.h"
#include "audio/local_music.h"
#include "input/input.hpp"
#include "scenes/scenes.hpp"
#include "scenes/music_menu.hpp"

#include <atomic>
#include <utility>

namespace {
billiards::scenes::SceneDetector detector;
std::atomic<std::shared_ptr<backstreet::audio::LocalMusic>> player;
std::atomic<bool> browserRequested{false};
}

int bb_local_music_audible = 0;

namespace billiards::port {
void connectMusic(std::shared_ptr<backstreet::audio::LocalMusic> music) {
    player.store(std::move(music));
}
void requestMusicBrowser() { browserRequested.store(true); }
bool takeMusicRequest() { return browserRequested.exchange(false); }
} // namespace billiards::port

void bb_scene_reset() {
    detector.reset();
    billiards::scenes::resetMusicMenu();
    browserRequested.store(false);
    billiards::input::publishGameplayPrompts({});
}

extern "C" void bb_port_vblank() {
    if (billiards::scenes::updateMusicMenu()) billiards::port::requestMusicBrowser();
    auto state = detector.update();
    state.prompts.cueBallInHand = state.cueBallInHand;
    billiards::input::publishGameplayPrompts(state.prompts);
    const auto music = player.load();
    bb_local_music_audible = music && music->isPlaying();
}
