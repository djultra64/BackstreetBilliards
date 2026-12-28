// Backstreet Billiards PC port by djultra64.
#pragma once

#include "canvas.hpp"
#include "audio/music_playback.h"

namespace billiards::port {
void drawDeck(const ui::Canvas& c,float center,float y,
              const backstreet::audio::detail::Playback::Status& status,
              float left,float right);
} // namespace billiards::port
