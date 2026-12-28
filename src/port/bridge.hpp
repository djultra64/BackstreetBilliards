// Backstreet Billiards PC port by djultra64
#pragma once

#include <memory>

namespace backstreet::audio {
class LocalMusic;
class SendspinPlayer;
}

namespace billiards::port {
void connectMusic(std::shared_ptr<backstreet::audio::LocalMusic> music);
void connectSpeaker(std::shared_ptr<backstreet::audio::SendspinPlayer> speaker);
void requestMusicBrowser();
bool takeMusicRequest();
void clearScenePrompts();
}

extern "C" void bb_port_vblank(void);
extern "C" void bb_scene_reset();
bool bb_first_load_active();
void bb_install_port_menu();
