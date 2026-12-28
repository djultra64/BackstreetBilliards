// Backstreet Billiards PC port by djultra64.
#pragma once

#include <imgui.h>

namespace billiards::port {
// False: the game is not on a story screen that can be drawn here.
bool drawStory(ImDrawList& list, ImVec2 size);
void closeStoryHud();
} // namespace billiards::port
