// Backstreet Billiards PC port by djultra64.
#pragma once

namespace billiards::native {

// A PC has no Memory Cards: the game's messages only speak of saved games.
// Call once per vblank; it writes guest RAM only while an original message is there.
void updateSaveTexts();

} // namespace billiards::native
