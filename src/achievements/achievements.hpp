// Backstreet Billiards PC port by djultra64.
#pragma once

namespace billiards::achievements {

// Once per guest VBlank. Connects to RecompLauncher on the first call.
void update();
// A restored state makes the rest of the session Casual.
void stateLoaded();

} // namespace billiards::achievements
