// Backstreet Billiards PC port by djultra64.
#include "game_menus.hpp"
#include "frontend_hud.hpp"
#include "story_hud.hpp"
#include "language.hpp"
#include "music_widgets.hpp"
#include "input/input_detail.hpp"
#include "native/display_options.hpp"
#include "native/menu_frame.hpp"
#include "native/story.hpp"
#include "video/cadence.h"
#include "wide/bb_wide.h"

#include "mod_plugins.h"
#include "psx_menu_host.h"
#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <string>

namespace billiards::port {
namespace {
using namespace ui;
using input::actionBit;
using input::ActionMask;
using A = input::Action;
using Sound = native::MenuSound;
using i18n::tr;

// All addresses belong to CAROM2.EXE from SLUS-00659.
constexpr std::uint32_t kGameMode = 0x800E1BD8u, kMenuMode = 2;
constexpr std::uint32_t kScreen = 0x800E1C60u;
constexpr int kModeScreen = 0, kOptionScreen = 8;
// The rows the game thinks are selected.
constexpr std::uint32_t kModeCursor = 0x800E1AECu, kOptionCursor = 0x800E1448u;
constexpr int kModeRows = 8;

// Set while the port's row of MODE SELECT is the selected one.
constexpr int kStoryScreen = 100; // not one of the game's menu screens
bool quitRow = false;

enum class Kind { Game, Display, Controls, Language, Quit };

// `cursor` is the game's row. Its own handler covers rows 0 to 5 only, so the
// rows added here park its cursor on the first one and keep the buttons.
struct Entry {
    const char* name;
    const char* description;
    Kind kind;
    int cursor;
};
constexpr std::array entries{
    Entry{"SOUND", "Set up Sound.", Kind::Game, 0},
    Entry{"BGM", "BGM Test", Kind::Game, 1},
    Entry{"SE", "SE Test", Kind::Game, 2},
    Entry{"DISPLAY", "Change the view, window and picture quality.", Kind::Display, 0},
    Entry{"CONTROLS", "Change keyboard and controller buttons.", Kind::Controls, 0},
    Entry{"LANGUAGE", "Choose the language.", Kind::Language, 0},
    Entry{"RECORDS", "Check the speed record.", Kind::Game, 3},
    Entry{"SAVE DATA", "Saving/Loading", Kind::Game, 4},
    Entry{"QUIT GAME", "Close Backstreet Billiards.", Kind::Quit, 0},
    Entry{"BACK", "Back to main menu.", Kind::Game, 5},
};
constexpr std::array storyEntries{
    Entry{"DISPLAY", "Change the view, window and picture quality.", Kind::Display, 0},
    Entry{"CONTROLS", "Change keyboard and controller buttons.", Kind::Controls, 0},
    Entry{"LANGUAGE", "Choose the language.", Kind::Language, 0},
    Entry{"QUIT GAME", "Close Backstreet Billiards.", Kind::Quit, 0},
    Entry{"BACK", "Back to the story.", Kind::Game, 0},
};

constexpr std::array screens{
    native::Option{"16:9", "Wide  (16:9)"},
    native::Option{"21:9", "Ultrawide  (21:9)"}
};
constexpr std::array storyPictures{
    native::Option{"extended", "Extended"}, native::Option{"pool-hall", "Pool hall frame"}
};
constexpr std::array windows{
    native::Option{"0", "Windowed"}, native::Option{"1", "Borderless fullscreen"}
};
constexpr std::array rates{
    native::Option{"original", "Game clock"}, native::Option{"auto", "Match display"},
    native::Option{"120", "120 Hz"}, native::Option{"uncapped", "Unlimited"}
};

// Heights are for a screen 720 units high.
constexpr float firstRow = 161, rowStep = 41.f, rowCap = 28;
constexpr ImU32 white = IM_COL32_WHITE;
constexpr ImU32 dim = IM_COL32(128,128,128,255); // the game halves the rows not in use

// The columns of the original lists, as drawFrontend places them.
float column(const Canvas& c, float x) {
    constexpr float pitch = 3.28f;
    return (c.w-320*pitch)*0.215f + pitch*x;
}
float rowY(int index) { return firstRow + rowStep*index; }

void lettering(const Canvas& c, float x, float cy, const char* str, ImU32 colour,
               float cap = rowCap, Face face = Face::Menu, float stretch = 0.73f) {
    hud::draw(c.d,c.p(x,cy-cap/2),str,cap*c.scale,colour,false,face,stretch);
}

void backdrop(const Canvas& c, float right) {
    const auto shade = opacity(musicBlack,0.74f);
    c.rect(0,136,right,436,shade);
    gradient(c,right,136,90,436,shade,opacity(musicBlack,0));
}

void rowText(const Canvas& c, float x, int index, const char* name, bool current,
             ImU32 colour, float room = 750.f) {
    const float width = c.width(name,rowCap,Face::Menu);
    const float stretch = std::min(0.73f,room/std::max(1.f,width));
    lettering(c,x,rowY(index),name,colour,rowCap,Face::Menu,stretch);
    if (current) scratch(c,x-4,rowY(index)+18,width*stretch+10);
}

// A value between the arrows that change it. Returns their outer edges.
std::pair<float,float> valueText(const Canvas& c, float x, int index, const char* str,
                                 bool current) {
    const auto colour = current ? white : dim;
    const float y = rowY(index);
    const float width = std::min(360.f,c.width(str,22,Face::Text));
    c.text(x+28,y,str,22,colour,0,Face::Text,360);
    if (current) {
        c.d.AddTriangleFilled(c.p(x,y),c.p(x+12,y-8),c.p(x+12,y+8),musicAmber);
        c.d.AddTriangleFilled(c.p(x+width+56,y),c.p(x+width+44,y-8),c.p(x+width+44,y+8),musicAmber);
    }
    return {x-8,x+width+64};
}

void description(const Canvas& c, const char* str, ImU32 colour = white) {
    const float x = 0.11f*(c.w-960)+36;
    c.text(x,597,str,24,colour,0,Face::Menu,c.w-2*x,true);
}
} // namespace

std::shared_ptr<const native::MenuFrame> withPortRows(std::shared_ptr<const native::MenuFrame> frame) {
    if (!frame || frame->title || frame->menu.screen != kModeScreen ||
        frame->menu.rows.size() != kModeRows)
        return frame;
    auto next = std::make_shared<native::MenuFrame>(*frame);
    auto& menu = next->menu;
    auto& option = menu.rows[kModeRows-1];
    const int step = option.y - menu.rows[kModeRows-2].y;
    auto quit = option;
    quit.text = "QUIT GAME";
    quit.letters.clear();
    quit.id = kModeRows;
    quit.y += step;
    quit.selected = quitRow;
    // The game draws the rows not in use at half light.
    if (quitRow) {
        option.selected = false;
        option.brightness /= 2;
        for (auto& mark : menu.marks) mark.y += step;
    } else if (option.selected) quit.brightness /= 2;
    menu.rows.push_back(std::move(quit));
    // Centre all nine entries on the black brush stroke. Original English
    // glyphs and transition trails carry their own absolute coordinates.
    constexpr int lift = 8;
    auto raise = [](auto& line) {
        line.y -= lift;
        for (auto& glyph : line.letters) glyph.y -= lift;
    };
    for (auto& line : menu.rows) raise(line);
    for (auto& mark : menu.marks) mark.y -= lift;
    for (auto& echo : menu.echoes) {
        raise(echo);
        echo.mark.y -= lift;
    }
    return next;
}

std::vector<GameMenus::Item> GameMenus::items() const {
    std::vector<Item> list{Item::View, Item::StoryPicture, Item::Window, Item::Resolution,
                           Item::Rate, Item::Filter, Item::Smoothing, Item::Apply};
    if (restart) list.push_back(Item::Restart);
    list.push_back(Item::Back);
    return list;
}

void GameMenus::load() {
    saved.ultra = bb_wide_is_ultrawide() != 0;
    saved.rate = static_cast<int>(bb_cadence_get());
    char full[8]{};
    saved.fullscreen = host->setting_get("video.fullscreen",full,sizeof full) &&
                       (full[0]=='1' || full[0]=='2') && !full[1];
    const auto quality = native::tableOptions();
    saved.scale = quality.resolution;
    saved.filter = quality.filter;
    saved.smoothing = quality.smoothing;
    saved.sides = storySides();
    draft = saved;
}

bool GameMenus::apply() {
    error = false;
    if (draft.fullscreen != saved.fullscreen) {
        const int result = host->setting_set("video.fullscreen",draft.fullscreen ? "1" : "0");
        if (result == PSX_MENU_SETTING_REFUSED) error = true;
        else {
            saved.fullscreen = draft.fullscreen;
            restart |= result == PSX_MENU_SETTING_AT_RESTART;
        }
    }
    auto update = [&](const char* name,int& current,int next,const auto& values) {
        if (current == next) return;
        restart |= !host->mod_set("bb.high-refresh","high-refresh",name,values[next].value);
        current = next;
    };
    update("resolution",saved.scale,draft.scale,native::resolutionOptions);
    update("filter",saved.filter,draft.filter,native::filterOptions);
    update("smoothing",saved.smoothing,draft.smoothing,native::smoothingOptions);
    update("cadence",saved.rate,draft.rate,rates);
    if (draft.ultra != saved.ultra) {
        // Committed by the host's pause service on the main thread.
        restart |= !host->mod_set("bb.native-widescreen","widescreen","view",
                                  screens[draft.ultra].value);
        saved.ultra = draft.ultra;
    }
    if (draft.sides != saved.sides) {
        restart |= !host->mod_set("bb.native-widescreen","widescreen","story-picture",
                                  storyPictures[static_cast<size_t>(draft.sides)].value);
        setStorySides(draft.sides);
        saved.sides = draft.sides;
    }
    return !error;
}

void GameMenus::change(Item setting, int step) {
    const auto turn = [step](int current, size_t count) {
        return static_cast<int>((current+step+static_cast<int>(count)) % static_cast<int>(count));
    };
    switch (setting) {
    case Item::View: draft.ultra = !draft.ultra; break;
    case Item::StoryPicture:
        draft.sides = static_cast<StorySides>(turn(static_cast<int>(draft.sides),storyPictures.size()));
        break;
    case Item::Window: draft.fullscreen = !draft.fullscreen; break;
    case Item::Resolution: draft.scale = turn(draft.scale,native::resolutionOptions.size()); break;
    case Item::Rate: draft.rate = turn(draft.rate,rates.size()); break;
    case Item::Filter: draft.filter = turn(draft.filter,native::filterOptions.size()); break;
    case Item::Smoothing: draft.smoothing = turn(draft.smoothing,native::smoothingOptions.size()); break;
    default: break;
    }
    error = false;
}

void GameMenus::cycleLanguage(int step) {
    const int count = i18n::languageCount();
    error = !i18n::setLanguage((i18n::language()+step+count) % count);
}

GameMenus::Page GameMenus::home() const {
    return shown == kStoryScreen ? Page::Story : Page::List;
}

void GameMenus::finishDisplay(bool relaunch) {
    page = home();
    error = false;
    if (relaunch) host->request_exit(PSX_MENU_EXIT_RELAUNCH);
}

void GameMenus::leaveDisplay(bool relaunch) {
    if (draft == saved) return finishDisplay(relaunch);
    relaunchAfter = relaunch;
    page = Page::Unsaved;
    selected = 0;
}

void GameMenus::activate() {
    if (page == Page::Quit) {
        if (selected == 1) host->request_exit(PSX_MENU_EXIT_QUIT);
        page = home();
    } else if (page == Page::Unsaved) {
        if (selected == 2) {
            page = Page::Display;
            selected = 0;
            return;
        }
        if (selected == 1) draft = saved;
        else if (!apply()) {
            page = Page::Display;
            selected = 0;
            return;
        }
        finishDisplay(relaunchAfter);
    } else if (page == Page::Display) {
        const auto item = items()[selected];
        if (item == Item::Apply) {
            if (!(draft == saved)) apply();
        } else if (item == Item::Restart) leaveDisplay(true);
        else if (item == Item::Back) leaveDisplay(false);
        else change(item,1);
    }
}

void GameMenus::back() {
    if (page == Page::Display) leaveDisplay(false);
    else if (page == Page::Unsaved) {
        page = Page::Display;
        selected = 0;
    } else page = page == Page::Quit ? home() : Page::List;
}

void GameMenus::move(int step) {
    int& at = page == Page::List ? row : page == Page::Story ? storyRowAt : selected;
    const int count = page == Page::List ? static_cast<int>(entries.size())
                    : page == Page::Story ? static_cast<int>(storyEntries.size())
                    : page == Page::Display ? static_cast<int>(items().size())
                    : page == Page::Unsaved ? 3 : 2;
    const int next = std::clamp(at+step,0,count-1);
    if (next == at) return;
    error = false;
    at = next;
    // On the list the game sounds its own cursor.
    if (page != Page::List) native::playMenuSound(Sound::Move);
}

void GameMenus::modeSelectRow(ActionMask pressed) {
    const auto has = [pressed](A action) { return (pressed & actionBit(action)) != 0; };
    if (!quitRow) {
        // Below the game's last row.
        quitRow = has(A::Down) && psx_mod_read_word(kModeCursor) == kModeRows-1;
    } else if (has(A::Up)) quitRow = false;
    else if (has(A::Confirm) || has(A::Start)) {
        native::playMenuSound(Sound::Confirm);
        page = Page::Quit;
        selected = 0;
    }
}

void GameMenus::openPage(Page target) {
    if (target == Page::Display) load();
    page = target;
    selected = 0;
    error = false;
}

GameMenus::Request GameMenus::optionRow(ActionMask pressed) {
    const auto has = [pressed](A action) { return (pressed & actionBit(action)) != 0; };
    const bool accept = has(A::Confirm) || has(A::Start);
    const int turn = int(has(A::Right)) - int(has(A::Left));
    if (has(A::Up) || has(A::Down)) {
        move(has(A::Down) ? 1 : -1);
        return Request::None;
    }
    // The game handles its own rows, and Cancel.
    if (accept && entries[row].kind != Kind::Game) native::playMenuSound(Sound::Confirm);
    switch (entries[row].kind) {
    case Kind::Display:
        if (!accept) break;
        openPage(Page::Display);
        break;
    case Kind::Controls:
        if (accept) return Request::Controls;
        break;
    case Kind::Language:
        if (turn) native::playMenuSound(Sound::Move);
        if (accept || turn) cycleLanguage(turn ? turn : 1);
        break;
    case Kind::Quit:
        if (accept) openPage(Page::Quit);
        break;
    case Kind::Game: break;
    }
    return Request::None;
}

GameMenus::Request GameMenus::storyRow(ActionMask pressed) {
    const auto has = [pressed](A action) { return (pressed & actionBit(action)) != 0; };
    const int turn = int(has(A::Right)) - int(has(A::Left));
    const auto kind = storyEntries[storyRowAt].kind;
    if (has(A::Up) || has(A::Down)) {
        move(has(A::Down) ? 1 : -1);
    } else if (has(A::Cancel) || has(A::Start) || (has(A::Confirm) && kind == Kind::Game)) {
        native::playMenuSound(Sound::Back);
        page = Page::List;
    } else if (turn && kind == Kind::Language) {
        native::playMenuSound(Sound::Move);
        cycleLanguage(turn);
    } else if (has(A::Confirm)) {
        native::playMenuSound(Sound::Confirm);
        if (kind == Kind::Controls) return Request::Controls;
        if (kind == Kind::Language) cycleLanguage(1);
        else openPage(kind == Kind::Display ? Page::Display : Page::Quit);
    }
    return Request::None;
}

GameMenus::Request GameMenus::command(ActionMask pressed) {
    if (page == Page::Story) return storyRow(pressed);
    if (page == Page::List) {
        if (shown == kOptionScreen) return optionRow(pressed);
        modeSelectRow(pressed);
        return Request::None;
    }
    const auto has = [pressed](A action) { return (pressed & actionBit(action)) != 0; };
    const int turn = int(has(A::Right)) - int(has(A::Left));
    if (has(A::Up) || has(A::Down)) move(has(A::Down) ? 1 : -1);
    else if (has(A::Cancel)) {
        native::playMenuSound(Sound::Back);
        back();
    } else if (has(A::Confirm) || has(A::Start)) {
        native::playMenuSound(Sound::Confirm);
        activate();
    } else if (turn && page != Page::Display) move(turn);
    else if (turn && items()[selected] < Item::Apply) {
        native::playMenuSound(Sound::Move);
        change(items()[selected],turn);
    }
    return Request::None;
}

// New presses, with the arrows repeated while held.
ActionMask GameMenus::presses(bool ignore) {
    const ActionMask down = input::menuActionsDown();
    if (ignore) {
        held = down;
        repeating = 0;
    }
    ActionMask pressed = down & ~held;
    held = down;
    constexpr ActionMask directions = actionBit(A::Up) | actionBit(A::Down) |
                                      actionBit(A::Left) | actionBit(A::Right);
    const auto now = SDL_GetTicks();
    if (pressed & directions) {
        repeating = pressed & directions;
        repeatAt = now+320;
    } else if ((down & repeating) != repeating) repeating = 0;
    else if (repeating && now >= repeatAt) {
        pressed |= repeating;
        repeatAt = now+105;
    }
    return pressed;
}

GameMenus::Request GameMenus::updateStory(bool covered) {
    constexpr auto every = static_cast<ActionMask>(~0u);
    const bool arrived = shown != kStoryScreen;
    if (arrived) {
        shown = kStoryScreen;
        page = Page::List;
        quitRow = false;
    }
    const bool offered = storyTakesStart();
    input::setGuestActions(offered ? every & ~actionBit(A::Start) : every);
    const ActionMask pressed = presses(arrived || covered);
    if (page != Page::List) return pressed ? command(pressed) : Request::None;
    if (offered && (pressed & actionBit(A::Start))) {
        native::playMenuSound(Sound::Confirm);
        page = Page::Story;
        storyRowAt = 0;
        error = false;
    }
    return Request::None;
}

GameMenus::Request GameMenus::update(bool covered) {
    constexpr auto every = static_cast<ActionMask>(~0u);
    const auto frame = native::currentMenu();
    int screen = -1;
    if (frame && !frame->title && psx_mod_read_word(kGameMode) == kMenuMode &&
        static_cast<int>(psx_mod_read_word(kScreen)) == frame->menu.screen &&
        (frame->menu.screen == kModeScreen || frame->menu.screen == kOptionScreen))
        screen = frame->menu.screen;
    if (screen < 0 && native::currentStory()) return updateStory(covered);
    const bool arrived = screen != shown;
    if (arrived) {
        shown = screen;
        page = Page::List;
        quitRow = false;
    }
    if (screen < 0) {
        input::setGuestActions(every);
        return Request::None;
    }
    if (arrived && screen == kOptionScreen) {
        const int cursor = static_cast<int>(psx_mod_read_word(kOptionCursor));
        if (entries[row].cursor != cursor) {
            const auto found = std::find_if(entries.begin(),entries.end(),[cursor](const Entry& e) {
                return e.kind == Kind::Game && e.cursor == cursor;
            });
            row = found == entries.end() ? 0 : static_cast<int>(found-entries.begin());
        }
    }
    const bool idle = frame->menu.phase == native::FrontendPhase::Idle;
    // A button held on arrival, or behind another page, is not a new press.
    const ActionMask pressed = presses(arrived || covered || !idle);
    const auto request = pressed ? command(pressed) : Request::None;

    // On the port's rows the game still gets the arrows that only move its own
    // cursor in place, for their sound, and Cancel.
    constexpr ActionMask ownRow = actionBit(A::Confirm) | actionBit(A::Start) |
                                  actionBit(A::Left) | actionBit(A::Right);
    ActionMask allowed = every;
    if (screen == kModeScreen && quitRow) allowed = every & ~(ownRow | actionBit(A::Up));
    if (screen == kOptionScreen && entries[row].kind != Kind::Game) allowed = every & ~ownRow;
    input::setGuestActions(allowed);
    const auto cursor = static_cast<std::uint32_t>(entries[row].cursor);
    if (screen == kOptionScreen && idle && !covered && page == Page::List &&
        psx_mod_read_word(kOptionCursor) != cursor)
        psx_mod_write_word(kOptionCursor,cursor);
    return request;
}

void GameMenus::drawList(const Canvas& c, const native::MenuFrame& frame) {
    const auto& menu = frame.menu;
    const int count = static_cast<int>(menu.rows.size());
    backdrop(c,column(c,44)+610);
    lettering(c,column(c,34),78,tr(menu.title),white,57,Face::Display,0.66f);
    for (int i=0; i<static_cast<int>(entries.size()) && count; ++i) {
        const auto& entry = entries[i];
        // Follow the slide of the original rows.
        const auto& original = menu.rows[std::min(i,count-1)];
        const float x = column(c,float(original.x));
        const bool current = i == row;
        const auto colour = current ? white : dim;
        rowText(c,x,i,tr(entry.name),current,colour);
        if (entry.kind == Kind::Language)
            valueText(c,x+250,i,i18n::languageName(i18n::language()),current);
        else if (entry.kind == Kind::Game && entry.cursor < count &&
                 (entry.cursor == 1 || entry.cursor == 2) && !menu.rows[entry.cursor].values.empty())
            lettering(c,x+278,rowY(i),menu.rows[entry.cursor].values[0].text.c_str(),colour);
    }
    if (error) description(c,tr("Some settings could not be saved."),musicAmber);
    else if (menu.phase == native::FrontendPhase::Idle) description(c,tr(entries[row].description));
    c.text(c.w-32,702,version,13,musicGrey,1,Face::Text,0,true);
}

void GameMenus::drawDisplay(const Canvas& c) {
    const float x = column(c,44);
    backdrop(c,x+800);
    lettering(c,column(c,34),78,tr("DISPLAY"),white,57,Face::Display,0.66f);
    const auto list = items();
    const Pointer mouse(c,page == Page::Display);
    for (int i=0; i<static_cast<int>(list.size()); ++i) {
        const auto item = list[i];
        const char* name = "";
        const char* shownValue = nullptr;
        switch (item) {
        case Item::View: name = "VIEW"; shownValue = screens[draft.ultra].label; break;
        case Item::StoryPicture: name = "STORY PICTURE";
            shownValue = storyPictures[static_cast<size_t>(draft.sides)].label; break;
        case Item::Window: name = "WINDOW"; shownValue = windows[draft.fullscreen].label; break;
        case Item::Resolution: name = "INTERNAL RESOLUTION";
            shownValue = native::resolutionOptions[draft.scale].label; break;
        case Item::Rate: name = "FRAME RATE"; shownValue = rates[draft.rate].label; break;
        case Item::Filter: name = "TEXTURE FILTER";
            shownValue = native::filterOptions[draft.filter].label; break;
        case Item::Smoothing: name = "EDGE SMOOTHING";
            shownValue = native::smoothingOptions[draft.smoothing].label; break;
        case Item::Apply: name = "APPLY"; break;
        case Item::Restart: name = "RESTART TO APPLY"; break;
        case Item::Back: name = "BACK"; break;
        }
        const bool current = i == selected;
        const bool idleApply = item == Item::Apply && draft == saved;
        const auto colour = idleApply ? opacity(dim,0.55f) : current ? white : dim;
        rowText(c,x,i,tr(name),current,colour,shownValue ? 370.f : 750.f);
        bool clicked = mouse.click(x-12,rowY(i)-rowStep/2,360,rowStep);
        int step = 1;
        if (shownValue) {
            const auto [left,right] = valueText(c,x+390,i,tr(shownValue),current);
            const bool back = mouse.click(left,rowY(i)-rowStep/2,30,rowStep);
            if (back) step = -1;
            clicked |= back || mouse.click(left+30,rowY(i)-rowStep/2,right-left-30,rowStep);
        }
        if (mouse.moved && mouse.hit(x-12,rowY(i)-rowStep/2,760,rowStep)) selected = i;
        if (clicked) {
            selected = i;
            if (shownValue) change(item,step);
            else activate();
            return;
        }
    }
    if (error) description(c,tr("Some settings could not be saved."),musicAmber);
    else if (restart) description(c,tr("Restart the game to apply all changes."),musicAmber);
    else description(c,tr("Native 3D table   /   Original shot timing"),musicGrey);
}

void GameMenus::drawDialog(const Canvas& c) {
    const bool quit = page == Page::Quit;
    const std::array<const char*,3> labels{quit ? "Keep playing" : "Apply",
                                           quit ? "Quit Game" : "Discard", "Keep editing"};
    const int count = quit ? 2 : 3;
    const float cx = c.w/2, height = 40+count*48.f, top = 390-height/2;
    c.rect(0,0,c.w,720,IM_COL32(0,0,0,215));
    c.text(cx,top-79,tr(quit ? "Quit Game?" : "Unsaved changes"),35,white,0.5f,Face::Title,605,true);
    if (!quit)
        c.text(cx,top-36,tr("Apply your changes before leaving?"),18,white,0.5f,Face::Text,605);
    c.rect(cx-240,top,480,height,IM_COL32(0,0,0,225));
    c.outline(cx-240,top,480,height,white,0,2);
    const Pointer mouse(c,true);
    for (int i=0; i<count; ++i) {
        const float y = top+44+48*i;
        const bool hover = mouse.hit(cx-235,y-24,470,48);
        if (hover && mouse.moved) selected = i;
        c.text(cx,y,tr(labels[i]),26,i==selected ? white : dim,0.5f,Face::Title,440,true);
        if (hover && mouse.pressed) {
            selected = i;
            activate();
            return;
        }
    }
}

// The page or dialog in use and its hints.
void GameMenus::drawPage(const Canvas& c) {
    if (page == Page::Display || page == Page::Unsaved) drawDisplay(c);
    if (page == Page::Unsaved || page == Page::Quit) drawDialog(c);
    else {
        const auto keys = input::detail::menuSnapshot();
        const Pointer mouse(c,modal() && page != Page::Story);
        const auto clicked = menuHints(c,keys,mouse);
        if (modal() && clicked == A::Confirm) activate();
        else if (modal() && clicked == A::Cancel) back();
    }
}

void GameMenus::drawStoryList(const Canvas& c) {
    lettering(c,column(c,34),78,tr("OPTIONS"),white,57,Face::Display,0.66f);
    const float x = column(c,44);
    for (int i=0; i<static_cast<int>(storyEntries.size()); ++i) {
        const bool current = i == storyRowAt;
        rowText(c,x,i,tr(storyEntries[i].name),current,current ? white : dim);
        if (storyEntries[i].kind == Kind::Language)
            valueText(c,x+250,i,i18n::languageName(i18n::language()),current);
    }
    if (error) description(c,tr("Some settings could not be saved."),musicAmber);
    else description(c,tr(storyEntries[storyRowAt].description));
}

void GameMenus::drawOverStory(ImDrawList& list, ImVec2 size) {
    if (shown != kStoryScreen || page == Page::List) return;
    const Canvas c(list,size,bb_wide_aspect(size.x/size.y));
    c.d.AddRectFilled({0,0},size,IM_COL32(0,0,0,196));
    if (page == Page::Story || page == Page::Quit) drawStoryList(c);
    drawPage(c);
}

bool GameMenus::draw(ImDrawList& list, ImVec2 size) {
    const auto frame = native::currentMenu();
    if (!frame || frame->menu.screen != shown) return false;
    const Canvas c(list,size,bb_wide_aspect(size.x/size.y));
    if (shown == kModeScreen) {
        if (page != Page::Quit || !drawFrontend(list,size)) return false;
        drawDialog(c);
        return true;
    }
    if (shown != kOptionScreen) return false;
    const bool street = drawStreet(list,size);
    c.d.PushClipRect(c.p(0,0),c.p(c.w,720),true);
    if (!street) c.rect(0,0,c.w,720,musicBlack);
    if (page == Page::List || page == Page::Quit) drawList(c,*frame);
    drawPage(c);
    c.d.PopClipRect();
    return true;
}

} // namespace billiards::port
