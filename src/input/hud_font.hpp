// Backstreet Billiards PC port by djultra64.
#pragma once

#include <imgui.h>

namespace billiards::hud {

// Build together with the menu's atlas, before the GL backend uploads it.
void install(ImFontAtlas& atlas);

// A capital letter occupies [origin.y, origin.y + height]. Accents, descenders
// and the optional black edge may extend above or below that interval.
float measure(const char* utf8, float height);
void draw(ImDrawList& list, ImVec2 origin, const char* utf8, float height, ImU32 color,
          bool outline = true);

} // namespace billiards::hud
