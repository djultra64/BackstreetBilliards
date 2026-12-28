// Native cue detail for Backstreet Billiards, by djultra64.
#pragma once

#include "world_data.hpp"

namespace billiards::native {

// Textured materials whose gloss varies with the finish of the cue.
inline constexpr Surface kCueTipSurface = Surface(28);     // leather with blue chalk, matte
inline constexpr Surface kCueFerruleSurface = Surface(29); // white, smooth
inline constexpr Surface kCueJointSurface = Surface(30);   // light rings, painted as metal
inline constexpr Surface kCueWrapSurface = Surface(31);    // linen, matte
inline constexpr Surface kCueBumperSurface = Surface(32);  // dark rubber, satin

// Turns the game's eight-sided cue into a round one, with a domed tip, a ferrule, the rings of
// the joint and a rubber bumper where the texture paints them. Length, taper, texture and
// painted light are the model's own. Call it once, when the mesh has its batches and before
// it is published. A mesh that is not exactly the game's cue stays as it is.
void refineCueMesh(Mesh &mesh);

} // namespace billiards::native
