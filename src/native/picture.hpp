// Backstreet Billiards PC port by djultra64.
#pragma once

#include "menu_frame.hpp" // MenuImage: RGBA8, premultiplied

namespace billiards::native::picture {

// Photo: opaque dithered 15-bit or 8-bit picture. Cutout: portrait or object with transparent surround.
// Ink: lettering or strokes in one colour family (text pictures, handwritten titles, place names).
enum class Kind : std::uint8_t { Photo, Cutout, Ink };

MenuImage enlarge(const MenuImage& source, int factor, Kind kind); // factor 2..6

// Picture of the same height and round(height*aspect) width: the source in the centre, untouched,
// and both sides continued from the same picture. Returns the source when it is already as wide.
MenuImage widen(const MenuImage& source, float aspect);

} // namespace billiards::native::picture
