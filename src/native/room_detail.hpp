// Native room detail for Backstreet Billiards, by djultra64.
// Turns what the bar room only paints on its walls into real geometry.
#pragma once

#include "world_data.hpp"

namespace billiards::native {

// What the added geometry is made of. The values continue Surface from 20 on.
//
// Vertex data follows the rules of any other Mesh. On top of them:
//  - Textured pieces keep the page, CLUT and texels the game painted there. `uv` is
//    projected from the wall, so the art stays where it was. `uvMin`/`uvMax` close in on
//    the object (one bottle, one cue), which keeps a filter from picking up the
//    background. As in sampleDisc(), texel centres are whole numbers.
//  - `color` is the wall's own light, 128 being neutral, times a mild shade for the side a
//    face looks to. Untextured pieces carry their final colour, 255 being full.
//  - No material here is translucent, raw or lit by the game.
// Without any special handling they look right as `base`; the notes are for the shader.
inline constexpr Surface kBottleSurface = Surface(20);  // textured; glass: sharp highlight, dark rim
inline constexpr Surface kShelfSurface = Surface(21);   // textured; pale painted board, satin
inline constexpr Surface kLeatherSurface = Surface(22); // plain; stool cushions, broad soft sheen
inline constexpr Surface kMetalSurface = Surface(23);   // plain; chrome rings, posts, trim and brackets
inline constexpr Surface kLacquerSurface = Surface(24); // both; bar top edge, bar panels, stools, TV bezel
inline constexpr Surface kScreenSurface = Surface(25);  // plain; convex switched-off picture tube
inline constexpr Surface kWoodSurface = Surface(26);    // textured; picture frames, blackboard, cues, rack
inline constexpr Surface kLampSurface = Surface(27);    // plain; light source: show `color` unshaded
inline constexpr Surface kPanelSurface = Surface(34);   // plain; dark wood panelling, dim and satin
inline constexpr Surface kCarpetSurface = Surface(35);  // plain; carpet around the lit floor. It has to
                                                        // stay close to `color` where the two meet

// Adds the detail to a room model, in its own coordinates. Call it once, when the mesh has
// its batches and before it is published. It works on any mesh and leaves alone whatever it
// does not recognise: every object is matched by position and by the texture under it.
//
// The bar: shelves with depth, bottles in the round (34), trim beside the niches, a rounded
// bar top, raised panels, foot rail, four round stools and two television sets.
// The walls: two picture frames, the blackboard with its lamp, and the cue rack.
// What the game leaves empty, in the same room only: it has no wall between the lit panels and
// no floor beyond x = 4000, z = 2667. Dark panelling fills the first, a carpet the second, and
// a cornice and a skirting run along the walls.
//
// Only the stools and the television screens replace triangles. The rest is added in front
// of the original wall; where a painted object would show behind its solid copy, a patch six
// units off the wall (Surface::Wall) covers it with the texels next to it.
void refineRoomMesh(Mesh &mesh);

} // namespace billiards::native
