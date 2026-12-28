// Backstreet Billiards PC port by djultra64.
#pragma once

#include "canvas.hpp"

#include <cstdint>

namespace billiards::port {

// What fills a wide screen beside the story pictures and the movies.
enum class StorySides : std::uint8_t { Extended, PoolHall };
StorySides storySides();                      // current setting, any thread
void setStorySides(StorySides sides);         // any thread; the menu saves the choice

// Pool hall panels at both sides of a centred 4:3 picture. Draws nothing when the view is not wider than 4:3.
void drawSidePanels(const ui::Canvas& canvas, float alpha = 1.f);

// Guest VBlank: notes what kind of picture the game is showing.
void updateStoryScreen();
// Thread that draws, before its ImGui lists are rendered: fills beside a 4:3
// movie, and keeps the panels up between two story pictures.
void drawStorySides(ImDrawList& list, ImVec2 size);
void closeStorySides();

} // namespace billiards::port
