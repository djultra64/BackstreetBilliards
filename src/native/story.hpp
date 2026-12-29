// Backstreet Billiards PC port by djultra64.
// The story mode as one description per picture, read from the ordering table the game draws.
#pragma once

#include "picture.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <variant>
#include <vector>

namespace billiards::native {

// All boxes are in the game's own 320x240 picture.
struct StoryBox {
    int x = 0, y = 0, w = 0, h = 0;
};

enum class StoryBlend : std::uint8_t { Over, Half, Add, Subtract };

enum class StoryPictureRole : std::uint8_t {
    Sprite,   // at its place in the 4:3 picture
    Backdrop, // covers the whole picture. Gets the sides of a wider view
    Map,      // wider than the picture and scrolled: the city panorama
    Fog,      // repeats along x every box.w
    Item,     // 64x64 picture of a cue or object, shown in a frame
    Cursor,   // the LOOK mode's red tick
};

struct StoryPicture {
    StoryPictureRole role = StoryPictureRole::Sprite;
    StoryBox box;
    std::array<std::uint8_t, 3> tint{128, 128, 128}; // 128 leaves the picture as it is
    StoryBlend blend = StoryBlend::Over;
    std::shared_ptr<const MenuImage> art;  // enlarged, premultiplied
    std::shared_ptr<const MenuImage> wide; // Backdrop: art continued to the view's shape
    std::string paint; // names the words that may be painted in it, to translate them
};

// Untextured rectangle: fades and anything that is not part of a window.
struct StoryShade {
    StoryBox box;
    std::array<std::uint8_t, 3> rgb{};
    StoryBlend blend = StoryBlend::Over;
};

struct StoryLine {
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    std::array<std::uint8_t, 3> rgb{};
};

// The dark box with a thin ivory frame: dialogue and choices.
struct StoryWindow {
    StoryBox box;
    float light = 1; // of its frame
};

// The red bar on the selected line of a choice.
struct StoryHighlight {
    StoryBox box;
};

// One run of the game's own font, rebuilt from its sprites. Codes are cells of the font sheet:
// ASCII, 0x15 cancel button, 0x16 confirm button, 0x18 to 0x1F arrows.
struct StoryText {
    int x = 0, y = 0; // top left of a line 13 high
    std::string text;
    float light = 1;
};

// The words of one of the game's text tasks, whole from the first frame they show.
struct StoryPassage {
    int x = 0, y = 0, pitch = 12;   // of its first line
    std::vector<std::string> parts; // the page as the game holds it, in the pieces it joins
    std::vector<StoryText> runs;    // the same words as the game draws them
};

enum class StoryCommand : std::uint8_t { Look, Talk, Cue, Item, Move, Save };

struct StoryPlaque {
    StoryBox box;
    StoryCommand command = StoryCommand::Look;
    float light = 1; // 1 selected, about half for the others
};

struct StoryBar {
    StoryBox box;
    bool bonus = false; // added by the cue
};

// POWER, TECHNIQUE and MENTALITY.
struct StoryStatus {
    StoryBox box;
    std::array<int, 3> value{};
    std::vector<StoryBar> bars;
    float light = 1;
};

struct StoryEquipped {
    StoryBox box;
    float light = 1;
};

using StoryElement = std::variant<StoryPicture, StoryShade, StoryLine, StoryWindow, StoryHighlight,
                                  StoryText, StoryPassage, StoryPlaque, StoryStatus,
                                  StoryEquipped>;

// One immutable picture of the story mode, back to front, over black.
struct StoryFrame {
    bool map = false;
    bool waiting = false; // the words wait for a button to go on
    std::vector<StoryElement> elements;
};

// Emulation thread, at the entry of GsDrawOt. True if its return address is a story screen's.
bool isStoryDraw(std::uint32_t returnAddress);
// The GsOT in a0 of that call.
void captureStory(std::uint32_t orderingTable);
// Emulation thread, each VBlank: blank screens and the end of the story screens.
void checkStory();
void closeStory();
// Null: show the game's own picture.
std::shared_ptr<const StoryFrame> currentStory();
// Drawing thread: width over height of the view the backdrops have to fill.
void setStoryView(float aspect);

} // namespace billiards::native
