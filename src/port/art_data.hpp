// Backstreet Billiards PC port by djultra64.
#pragma once

#include <span>

// Original artwork of this port, embedded as JPEG by scripts/embed_fonts.py.
namespace billiards::port::art {
extern const std::span<const unsigned char> panelLeft, panelRight;
extern const std::span<const unsigned char> storyTextbox; // grain of the story text boxes
} // namespace billiards::port::art
