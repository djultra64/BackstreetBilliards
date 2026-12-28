// Backstreet Billiards PC port by djultra64.
#pragma once

#include <imgui.h>

namespace billiards::port {
// Owns the table's entire overlay for this draw if a native view is ready.
bool drawGameHud(ImDrawList& list, ImVec2 size);
} // namespace billiards::port
