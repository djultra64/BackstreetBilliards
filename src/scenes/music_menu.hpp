// Backstreet Billiards PC port by djultra64.
#pragma once

namespace billiards::scenes {

// Turns the pause menu's CD Change row into Music. The original disc player
// never opens, and the pause menu stays as it was.
//
// Call once per guest VBlank on the emulation thread. Returns true once each
// time the player confirms Music. The host then opens its music browser.
bool updateMusicMenu();

// Drops a pending request. Call after a reset or a loaded state.
void resetMusicMenu();

} // namespace billiards::scenes
