// Backstreet Billiards PC port by djultra64
#pragma once

#include <memory>

namespace backstreet::audio { class LocalMusic; }

namespace billiards::port {
void connectMusic(std::shared_ptr<backstreet::audio::LocalMusic> music);
void requestMusicBrowser();
bool takeMusicRequest();
}

extern "C" void bb_port_vblank(void);
extern "C" void bb_scene_reset();
void bb_install_port_menu();
