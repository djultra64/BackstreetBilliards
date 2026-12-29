// Backstreet Billiards PC port by djultra64.
#pragma once

#include "story_sides.hpp"
#include "input/input.hpp"

#include <memory>
#include <vector>

struct PsxMenuHost;

namespace billiards::native { struct MenuFrame; }

namespace billiards::port {

// MODE SELECT as drawFrontend shows it, with the port's row under the game's ones.
std::shared_ptr<const native::MenuFrame> withPortRows(std::shared_ptr<const native::MenuFrame> frame);

// The port's rows in the game's menus: a way out on MODE SELECT, and the Option
// screen drawn as one list that also holds the PC settings. The game still runs
// its own rows. Call everything under the menu lock.
class GameMenus {
public:
    enum class Request { None, Controls };

    // `credit` is the version line under the list.
    void attach(const PsxMenuHost* services, const char* credit) { host = services; version = credit; }
    // Once per frame on the emulation thread. `covered`: another page of the port is open.
    Request update(bool covered);
    // A page or dialog of the port owns all input.
    bool modal() const { return page != Page::List; }
    // Draws the Option screen, or a dialog over MODE SELECT. Otherwise returns false.
    bool draw(ImDrawList& list, ImVec2 size);
    // Draws the options over a story screen, once that is drawn.
    void drawOverStory(ImDrawList& list, ImVec2 size);
    void back();
    void close() { page = Page::List; }

private:
    enum class Page { List, Story, Display, Unsaved, Quit }; // List: only the game's own screen
    enum class Item { View, StoryPicture, Window, Resolution, Rate, Filter, Smoothing,
                      Apply, Restart, Back };
    struct Display {
        bool ultra = false;
        bool fullscreen = false;
        int scale = 0;
        int filter = 0;
        int smoothing = 2;
        int rate = 0;
        StorySides sides = StorySides::Extended;
        bool operator==(const Display&) const = default;
    };

    std::vector<Item> items() const;
    void change(Item setting, int step);
    Request command(input::ActionMask pressed);
    void modeSelectRow(input::ActionMask pressed);
    Request updateStory(bool covered);
    input::ActionMask presses(bool ignore);
    Request storyRow(input::ActionMask pressed);
    Page home() const;
    void openPage(Page target);
    void drawPage(const ui::Canvas& c);
    void drawStoryList(const ui::Canvas& c);
    Request optionRow(input::ActionMask pressed);
    void move(int step);
    void activate();
    void load();
    bool apply();
    void leaveDisplay(bool relaunch);
    void finishDisplay(bool relaunch);
    void cycleLanguage(int step);
    void drawList(const ui::Canvas& c, const native::MenuFrame& frame);
    void drawDisplay(const ui::Canvas& c);
    void drawDialog(const ui::Canvas& c);

    const PsxMenuHost* host = nullptr;
    const char* version = "";
    Page page = Page::List;
    int shown = -1;    // the game's menu screen the port is on, or -1
    int row = 0;       // of the Option list
    int selected = 0;  // of the open page or dialog
    int storyRowAt = 0;
    bool restart = false;
    bool relaunchAfter = false; // answer to the unsaved changes dialog
    bool error = false;
    Display saved, draft;
    input::ActionMask held = 0, repeating = 0;
    unsigned long long repeatAt = 0;
};

} // namespace billiards::port
