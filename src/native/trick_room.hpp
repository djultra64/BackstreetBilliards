// Native room for the Trick Shot table, by djultra64.
#pragma once

#include "world_data.hpp"

namespace billiards::native {

// The game has no room for its table number 9: the model it loads is empty. This is a billiard
// club of our own around it, with panelled walls, warm lamps and seats, in world coordinates.
// Does nothing when the scene already has a room.
//
// Only for that table, and only with Background on: the caller checks both. The meshes are
// built the first time and shared from then on, so a scene costs six instances.
void addTrickRoom(Scene &scene);

} // namespace billiards::native
