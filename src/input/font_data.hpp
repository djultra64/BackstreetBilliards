// Backstreet Billiards PC port by djultra64.
#pragma once

#include <span>

namespace billiards::hud::data {
using Font = std::span<const unsigned char>;
extern const Font lato, latoBold, bree, stix, liberation, risque, amarante;
} // namespace billiards::hud::data
