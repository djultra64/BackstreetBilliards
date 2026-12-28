// Backstreet Billiards PC port by djultra64.
// The menu screens that readFrontend leaves out: Memory Card, DATA 1-3 and RECORDS.
#pragma once

#include "frontend.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace billiards::native {

enum class MenuPageKind : std::uint8_t {
    AutoLoad, // start of the game: only the notice, on black
    List,     // a title and its rows, on the photo
    Records,  // the table of times, on black
};

struct MenuPageRow {
    const char *label = "";  // English literal
    const char *value = "";  // what a DATA row holds. Empty on other rows
    int id = 0;
    int x = 0, y = 0;        // top left of a line 16 high; x includes the slide
    int valueX = 0;
    int brightness = 0;      // 0 to 128, as in FrontendRow
    bool selected = false;
    bool enabled = true;     // false: NO DATA, the game ignores the confirm button
    std::vector<FrontendBox> letters, valueLetters; // as in FrontendRow
};

// RECORDS keeps every label in one sprite, so its layout is fixed. It never slides.
inline constexpr const char *kRecordColumns[3]{"COURSE A", "COURSE B", "COURSE C"};
inline constexpr const char *kRecordRows[6]{"TOTAL", "ST.1", "ST.2", "ST.3", "ST.4", "ST.5"};
inline constexpr const char *kRecordExit = "PRESS ANY BUTTON";
inline constexpr int kRecordColumnX[3]{64, 152, 240};             // 00'00"00 is 64 wide
inline constexpr int kRecordRowY[6]{84, 108, 124, 140, 156, 172}; // lines 16 high
inline constexpr int kRecordHeaderY = 64, kRecordLabelX = 20, kRecordExitX = 104,
                     kRecordExitY = 200;

// All of the picture but the notice.
struct MenuPage {
    MenuPageKind kind = MenuPageKind::List;
    int screen = 0;
    FrontendPhase phase = FrontendPhase::Idle;
    FrontendImage photo; // not present: the background is black

    const char *title = "";
    int titleX = 0, titleY = 0;
    int brightness = 0;  // of the title, and of the whole table in RECORDS

    std::vector<MenuPageRow> rows;
    int selected = 0;
    bool active = true;  // false: the card is busy, the rows take no input and have no mark

    std::string description; // empty when the game shows none
    bool prompt = false; // same as Frontend::prompt

    // As in Frontend. RECORDS has none of these.
    std::vector<FrontendBox> titleLetters;
    std::vector<FrontendMark> marks;
    std::vector<FrontendEcho> echoes;
    FrontendText descriptionText, promptText;

    // RECORDS: hundredths of a second, [course][total, stages 1 to 5]. 0 if there is none.
    std::array<std::array<int, 6>, 3> times{};
};

// A message from the Memory Card. The game writes it where the description goes, without a
// box, so it can also be drawn as a window over the page. The rows below are not in use.
struct MenuNotice {
    bool present = false;
    std::string text; // may have '\n'
    int x = 0, y = 0;
    bool busy = false;  // reading or writing the card, nothing to press
    bool waits = false; // the game adds a down arrow: any of its buttons goes on

    std::string status; // AutoLoad: how it ended. Empty while it loads
    int statusX = 0, statusY = 0;

    bool question = false; // "Yes" and "No" are in view
    int answer = -1;       // highlighted one: 0 Yes, 1 No, -1 once answered

    FrontendText body, statusText; // text and status, as the game places them
    FrontendText yes, no;
    // White frame around the highlighted one, with lines 1 wide: at y and y + height from x to
    // x + width, and at x - 1 and x + width + 1 between them. So its corners are open.
    FrontendBox choice;
};

struct MenuDialog {
    MenuPage page;
    MenuNotice notice;
};

// Same call and same thread as readFrontend (kFrontendDrawReturn), and never true for the
// same frame. Reads guest memory, never writes it. False: show the game's own picture.
bool readMenuDialog(MenuDialog &out);

} // namespace billiards::native
