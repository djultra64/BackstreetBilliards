// Backstreet Billiards PC port by djultra64.
#pragma once

#include <imgui.h>

namespace billiards::port {
bool drawFrontend(ImDrawList& list, ImVec2 size);
bool drawStreet(ImDrawList& list, ImVec2 size);
void closeFrontend();
} // namespace billiards::port
