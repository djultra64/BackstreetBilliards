// Native table detail for Backstreet Billiards, by djultra64.
// Rounds the edges, pockets and sights of the original table models.
#pragma once

#include "world_data.hpp"

#include <cstdint>

namespace billiards::native {

// The sights along the rails: untextured, `color` is the final colour (255 is full).
inline constexpr Surface kInlaySurface = Surface(15);

// Refines one part of a table, in the model's own coordinates. `type` is the game's table
// number and `part` the part's index, as in Instance::index. Call it once, after the mesh has
// its batches and before it is published.
//
// Returns false and leaves the mesh untouched when the part has nothing to refine or is not
// laid out as expected. `low` and `high` always stay those of the original model.
//
// All parts of a table must go through here together: neighbours share the new edges, and
// each one computes them from the vertices they already had in common.
bool refineTableMesh(Mesh &mesh, std::uint32_t type, int part);

} // namespace billiards::native
