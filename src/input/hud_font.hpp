// Backstreet Billiards PC port by djultra64.
#pragma once

#include <imgui.h>
#include <string>

namespace billiards::hud {

enum class Face { Text, Title, Display, Menu, Dialog, Credits, Plaque, Count };
// Called after clearing the GL atlas.
void build(ImFontAtlas& atlas, float pixels);

// Use a shared cap-height baseline across typefaces, keycaps and pad symbols.
float measure(const char* utf8, float height, Face face = Face::Text);
std::string elide(const std::string& text, float height, float maxWidth, Face face = Face::Text);
void draw(ImDrawList& list, ImVec2 origin, const char* utf8, float height, ImU32 color,
          bool shadow = true, Face face = Face::Text, float stretch = 1);
// Draw a single outline at the position and size of a painted menu letter.
void letter(ImDrawList& list, Face face, ImWchar ch, ImVec2 min, ImVec2 max, ImU32 color);
} // namespace billiards::hud
