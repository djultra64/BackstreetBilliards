// Native detail for the Little Cherry diner (table type 1), by djultra64.
#pragma once

#include "world_data.hpp"

namespace billiards::native {

// Rounds the diner's furniture and gives depth to what is painted on its walls. Works like
// refineRoomMesh(): the model's own coordinates, once per mesh, after its batches are made
// and before it is published. Any other room is left alone, and so is every object that is not
// found where it should be. Materials follow the notes in room_detail.hpp; vessels and wall
// mouldings use kMetalSurface with a texture.
//
// The bar: six round stools, chrome edge, crockery and bottles, shelves, worktop, cupboards,
// extractor hood, neon frame and menu boards.
// The walls: chair rail, skirting, tiles and seven picture frames.
//
// Only the stools replace triangles. The rest is added in front of the original walls.
void refineDinerMesh(Mesh &mesh);

} // namespace billiards::native
