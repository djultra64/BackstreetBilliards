// Backstreet Billiards PC port by djultra64.
// The selection menus outside a match, as text and state instead of sprites.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace billiards::native {

// The game draws these menus at 320x240. Brightness goes from 0 to 128, which is full.
inline constexpr int kFrontendWidth = 320, kFrontendHeight = 240, kFrontendFull = 128;

// $ra at the entry of GsDrawOt (0x80083514) when the menu loop calls it. Nothing else
// returns there, and memory then matches the ordering table about to be drawn.
inline constexpr std::uint32_t kFrontendDrawReturn = 0x80033ED0u;

enum class FrontendPhase : std::uint8_t {
    Idle,     // takes input
    Entering, // rows slide in from the right and light up
    Leaving,  // rows slide out to the left and go dark, or the whole picture fades
};

// A place on the 320x240 screen.
struct FrontendBox {
    int x = 0, y = 0, width = 0, height = 0;
};

// A piece of the red scratch below the row in use, or a scroll arrow. The scratch is
// MenuFrame::underline, added to the picture. Each piece starts again at its left edge.
struct FrontendMark {
    int x = 0, y = 0, width = 0, height = 0;
    int brightness = 0; // 0: not drawn
};

// Sliding rows leave copies behind that fade out. They go below the rows.
struct FrontendEcho {
    const char *text = ""; // empty: only the mark
    int x = 0, y = 0;      // as in FrontendRow
    int brightness = 0;
    std::vector<FrontendBox> letters;
    FrontendMark mark;
};

// Text in the game's small font: the description, the prompt and the Memory Card.
struct FrontendText {
    // May have '\n'. As unsigned char, 0xB4 is the confirm button, 0xB3 cancel, 0xB9 an arrow.
    std::string text;
    int x = 0, y = 0;     // top left of the first line, 13 high
    int lineHeight = 0;
    std::vector<int> pen; // left edge of each character of text, spaces and '\n' included
};

enum class FrontendRowKind : std::uint8_t {
    Item,       // a line of the menu
    Heading,    // a second title, or the player who is choosing. Never selected
    Players,    // 1P to 4P and EDIT, side by side
    Controller, // one per player, side by side
};

struct FrontendValue {
    std::string text;
    int x = 0; // same line as its row
    int brightness = 0;
    bool selected = false; // the one in use, where there are several
    std::vector<FrontendBox> letters; // see FrontendRow
};

struct FrontendRow {
    FrontendRowKind kind = FrontendRowKind::Item;
    const char *text = ""; // English literal, also good as a translation key
    int id = 0;            // position in the whole list, scrolled or not
    int x = 0, y = 0;      // top left of a line 16 high; x includes the slide
    int brightness = 0;    // the game eases it: full if selected, half if not
    bool selected = false;
    bool enabled = true;  // false: the game ignores the confirm button here
    bool checked = false; // red tick: trick already cleared, or already picked
    std::vector<FrontendValue> values;
    int level = 0, levelMax = 0; // sliders; levelMax is 0 on any other row
    // Ink of each letter of text, without the spaces. It follows the slide.
    // Empty if it was not measured: place the text at x, y.
    std::vector<FrontendBox> letters;
};

// A picture in VRAM, 8 bits per texel. Colour 0x0000 is transparent.
struct FrontendImage {
    bool present = false;
    int vramX = 0, vramY = 0; // in 16-bit words: a row takes width / 2 of them
    int width = 0, height = 0;
    int clutX = 0, clutY = 0; // 256 colours
    int x = 0, y = 0;
    int brightness = 0;
    bool additive = false; // colours with bit 15 set are added to the picture
};

struct Frontend {
    int screen = 0; // the game's number, 0 is MODE SELECT
    FrontendPhase phase = FrontendPhase::Idle;

    const char *title = ""; // empty while the menus close to start a match
    int titleX = 0, titleY = 0, titleBrightness = 0; // top left of the letters, 21 high

    std::vector<FrontendRow> rows; // only those in view
    int selected = 0;              // FrontendRow::id
    int section = 0;               // NUMBER OF PLAYERS: 0 players, 1 controllers
    int first = 0, visible = 0, total = 0;
    bool above = false, below = false; // more rows out of view

    std::string description; // may have '\n'. Empty when the game shows none
    bool prompt = false;     // "Press X To Select. Press Triangle To Cancel." It blinks

    std::vector<FrontendBox> titleLetters; // as in FrontendRow. The title does not slide
    std::vector<FrontendMark> marks;       // the red scratches
    std::vector<FrontendEcho> echoes;
    FrontendMark arrowUp, arrowDown;       // more rows out of view. They blink
    FrontendText descriptionText;
    FrontendText promptText;               // empty while it blinks

    FrontendImage photo;    // the game's own, with its black bands and without lettering
    FrontendImage portrait; // CPU SELECT
};

// Reads guest memory, never writes it. Emulation thread, at the call described above.
// False means that some part of the picture is not known: show the game's own.
bool readFrontend(Frontend &out);

// Shared with the save and records pages, which can use a black background.
bool readMenuPhoto(int screen, FrontendImage &out);

// Shared with menu_dialogs.cpp. A sprite is a number in the table of the menus, and dx, dy
// is what the game adds to its place.
std::vector<FrontendBox> menuLetters(int sprite, int dx, int dy);
void addMenuMarks(std::vector<FrontendMark> &out, int sprite, int dx, int dy, int brightness);
std::vector<FrontendEcho> readMenuEchoes();
bool readMenuText(std::uint32_t widget, FrontendText &out);

// The scratch: 128x4, 4 bits per texel and 16 colours. False if it is not loaded.
bool readMenuScratch(FrontendImage &out);

} // namespace billiards::native
