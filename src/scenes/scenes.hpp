// Backstreet Billiards PC port by djultra64.
#pragma once

#include "../input/input.hpp"

namespace billiards::scenes {

struct SceneState {
    input::GameplayPrompts prompts;
    // Aim only: holding Triangle would let this player move the cue ball.
    bool cueBallInHand = false;
};

// Reads guest memory without side effects. Emulation thread only.
SceneState readScene();
// First interactive title tick or a later mode. Guest thread only.
bool pastFirstLoad();

// Call update() once per guest VBlank on the emulation thread.
class SceneDetector {
public:
    // A scene must be read on two consecutive calls before it is returned.
    // Hidden is returned at once.
    SceneState update();
    // Call after a reset or a loaded state.
    void reset() { candidate_ = {}; }

private:
    SceneState candidate_;
};

} // namespace billiards::scenes
