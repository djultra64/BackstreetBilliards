// Backstreet Billiards PC port by djultra64.
#pragma once

#include "canvas.hpp"
#include <cstddef>
#include <optional>

namespace billiards::port {
// What the lamp, counter and clock under the meters show.
struct DeckView {
    const char* state = "STOPPED";
    bool playing = false;
    std::optional<std::size_t> track;
    int seconds = 0;
};
void drawDeck(const ui::Canvas& c,float center,float y,const DeckView& view,
              float left,float right);
} // namespace billiards::port
