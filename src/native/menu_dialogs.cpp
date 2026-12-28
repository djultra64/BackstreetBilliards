// Backstreet Billiards PC port by djultra64.
#include "menu_dialogs.hpp"

#include "mod_plugins.h"

#include <algorithm>
#include <iterator>
#include <utility>

// All addresses belong to CAROM2.EXE from SLUS-00659. See frontend.cpp for the shared ones.
namespace billiards::native {
namespace {

constexpr std::uint32_t kDrawCall = 0x80033EC8u, kDrawCallWord = 0x0C020D45u;
constexpr std::uint32_t kGameMode = 0x800E1BD8u; // 2: menus
constexpr std::uint32_t kScreen = 0x800E1C60u;
constexpr std::uint32_t kSlide = 0x800E1814u, kClosing = 0x800E17F4u, kFade = 0x800E1704u;
constexpr std::uint32_t kLight = 0x800E3F18u, kOffset = 0x800E3F58u;
constexpr std::uint32_t kSprites = 0x800BC1B4u, kSpriteTable = 0x800BC86Cu;

constexpr std::uint32_t kAutoLoad = 0x800E14E0u;
constexpr std::uint32_t kCardTask = 0x800E1D70u;   // 0 when the card is not in use
constexpr std::uint32_t kCardChoice = 0x800E1834u; // the frame around Yes or No is drawn
constexpr std::uint32_t kCardAnswer = 0x800E1838u;
constexpr std::uint32_t kSlotUsed = 0x800E1C34u, kSlotPlace = 0x800E1A4Cu; // byte pointers
constexpr std::uint32_t kRecords = 0x800EF6C0u;    // s32 *[3]

// Text widgets: x, -, -, -, -, text, text still to write, ..., state (0: not drawn).
constexpr std::uint32_t kTextCount = 0x800E1AF8u, kTexts = 0x80109168u, kTextBytes = 44;
constexpr std::uint32_t kMessages = 0x800BF6D4u, kAutoMessages = 0x800BF724u; // char *[]
constexpr std::uint32_t kYesText = 0x800BF798u, kNoText = 0x800BF7B0u;        // char *
constexpr std::uint32_t kPromptText = 0x800BCA50u;
constexpr std::uint32_t kChoices = 0x800BF764u; // s16 x, y, width, height of Yes and No
constexpr int kDownArrow = 0xB9;

constexpr int kStoryScreen = 1, kDataMenuScreen = 13, kSlotScreen = 14, kRecordsScreen = 28,
              kCardScreen = 29;

std::uint32_t read32(std::uint32_t address) { return psx_mod_read_word(address); }
int readInt(std::uint32_t address) { return static_cast<std::int32_t>(read32(address)); }
int read16(std::uint32_t address) { return static_cast<std::int16_t>(psx_mod_read_half(address)); }
int light(int row) { return std::clamp(readInt(kLight + std::uint32_t(row) * 4), 0, 128); }
int offset(int row) { return readInt(kOffset + std::uint32_t(row) * 4); }

bool inRam(std::uint32_t address, std::uint32_t size, std::uint32_t align = 4) {
    return address >= 0x80010000u && address < 0x80200000u && address % align == 0 &&
           size <= 0x80200000u - address;
}

// Both tables, by index. 6 to 9: formatting, saving, loading and checking.
constexpr int kMessageCount = 20, kFirstBusy = 6, kLastBusy = 9;
constexpr int kAutoCount = 4; // loading, and the three ways it ends

// The rows of the three lists, by sprite.
constexpr std::pair<int, const char *> kLabels[]{
    {72, "DATA SELECT"}, {73, "NEW GAME"}, {74, "CONTINUE"}, {75, "MEMORY CARD"},
    {76, "DATA 1"}, {77, "DATA 2"}, {78, "DATA 3"},
    {26, "OPTION"}, {150, "SAVE"}, {151, "LOAD"},
};
constexpr const char *kPlaces[]{ // sprites 198 to 204
    "SPARKY'S", "LITTLE CHERRY", "COCHABAMBA", "GOLD DRAGON RESTAURANT", "BASEMENT", "BASEMENT",
    "FIELD SIDE",
};
constexpr int kPlaceSprite = 198, kEmptySprite = 79; // NO DATA has one for each row
constexpr int kValueX = 120; // of every sprite in a DATA value

const char *label(int sprite) {
    for (const auto &[index, text] : kLabels)
        if (index == sprite)
            return text;
    return nullptr;
}

struct Menu {
    std::uint32_t header, cursor;
    int rows;
};

// Header and entries as described in frontend.cpp. None of these lists scrolls.
bool readList(MenuPage &page, const Menu &menu) {
    const std::uint32_t entries = read32(menu.header);
    page.selected = readInt(menu.cursor);
    if (readInt(menu.header + 8) != menu.rows || readInt(menu.header + 20) < menu.rows ||
        readInt(menu.header + 24) != 0 || page.selected < 0 || page.selected >= menu.rows ||
        !inRam(entries, std::uint32_t(menu.rows + 1) * 12))
        return false;
    const char *title = label(readInt(entries + 4));
    if (!title)
        return false;
    page.title = title;
    page.titleX = 34;
    page.titleY = 16;
    page.brightness = light(0);
    page.titleLetters = menuLetters(readInt(entries + 4), 0, 0);

    const bool slots = page.screen == kSlotScreen && page.active;
    const std::uint32_t used = read32(kSlotUsed), place = read32(kSlotPlace);
    if (slots && (!inRam(used, 3, 1) || !inRam(place, 3, 1)))
        return false;
    for (int i = 0; i < menu.rows; ++i) {
        const std::uint32_t entry = entries + std::uint32_t(i + 1) * 12;
        const int sprite = readInt(entry + 4);
        const char *text = label(sprite);
        if (readInt(entry) != i || !text)
            return false;
        const std::uint32_t part = read32(kSprites + std::uint32_t(sprite) * 8);
        if (!inRam(part, 16))
            return false;
        MenuPageRow row;
        row.label = text;
        row.id = i;
        row.x = read16(part + 2) + offset(i + 1);
        row.y = read16(part + 4);
        row.valueX = kValueX + offset(i + 1);
        row.brightness = light(i + 1);
        row.selected = i == page.selected;
        row.letters = menuLetters(sprite, offset(i + 1), 0);
        if (row.selected && page.active)
            addMenuMarks(page.marks, sprite, offset(i + 1), 0, row.brightness);
        if (slots) {
            row.enabled = psx_mod_read_byte(used + std::uint32_t(i)) != 0;
            const int id = psx_mod_read_byte(place + std::uint32_t(i));
            if (row.enabled && id >= int(std::size(kPlaces)))
                return false;
            row.value = row.enabled ? kPlaces[id] : "NO DATA";
            row.valueLetters = row.enabled ? menuLetters(kPlaceSprite + id, offset(i + 1), i * 24)
                                           : menuLetters(kEmptySprite + i, offset(i + 1), 0);
        }
        page.rows.push_back(std::move(row));
    }
    return true;
}

bool readRecords(MenuPage &page) {
    page.title = "RECORDS";
    page.titleX = 132;
    page.titleY = 32;
    page.brightness = light(0);
    for (std::uint32_t course = 0; course < 3; ++course) {
        const std::uint32_t at = read32(kRecords + course * 4);
        if (!inRam(at, 24))
            return false;
        for (std::uint32_t row = 0; row < 6; ++row) {
            const int time = readInt(at + row * 4);
            if (time < 0 || time >= 100 * 60 * 100) // two digits of minutes
                return false;
            page.times[course][row] = time;
        }
    }
    return true;
}

// Takes out the arrow that asks for a button, which comes last.
bool readText(std::uint32_t address, std::string &out, bool &arrow) {
    for (std::uint32_t i = 0; i < 160 && inRam(address + i, 1, 1); ++i) {
        const int c = psx_mod_read_byte(address + i);
        if (c == 0) {
            while (!out.empty() && out.back() == ' ')
                out.pop_back();
            return !out.empty();
        }
        if (c == kDownArrow)
            arrow = true;
        else if (c == '\n' || (c >= 32 && c <= 126))
            out.push_back(char(c));
        else
            return false;
    }
    return false;
}

int indexOf(std::uint32_t text, std::uint32_t table, int count) {
    for (int i = 0; i < count; ++i)
        if (read32(table + std::uint32_t(i) * 4) == text)
            return i;
    return -1;
}

// The game writes each widget in view. All of them have to be known.
bool readTexts(MenuDialog &out, std::uint32_t header) {
    MenuPage &page = out.page;
    MenuNotice &notice = out.notice;
    const int count = readInt(kTextCount);
    if (count < 0 || count > 16)
        return false;
    bool yes = false, no = false;
    for (int i = 0; i < count; ++i) {
        const std::uint32_t widget = kTexts + std::uint32_t(i) * kTextBytes;
        const std::uint32_t text = read32(widget + 20);
        if (read32(widget + 40) == 0)
            continue;
        if (read32(widget + 24) != text)
            return false;
        bool arrow = false;
        if (page.kind == MenuPageKind::AutoLoad) {
            const int step = indexOf(text, kAutoMessages, kAutoCount);
            std::string &line = step == 0 ? notice.text : notice.status;
            if (step < 0 || !line.empty() || !readText(text, line, arrow))
                return false;
            (step == 0 ? notice.x : notice.statusX) = readInt(widget);
            (step == 0 ? notice.y : notice.statusY) = readInt(widget + 4);
            readMenuText(widget, step == 0 ? notice.body : notice.statusText);
        } else if (const int message = indexOf(text, kMessages, kMessageCount); message >= 0) {
            if (!notice.text.empty() || !readText(text, notice.text, notice.waits))
                return false;
            notice.busy = message >= kFirstBusy && message <= kLastBusy;
            notice.x = readInt(widget);
            notice.y = readInt(widget + 4);
            readMenuText(widget, notice.body);
        } else if (text == read32(kYesText)) {
            yes = true;
            readMenuText(widget, notice.yes);
        } else if (text == read32(kNoText)) {
            no = true;
            readMenuText(widget, notice.no);
        } else if (text == read32(kPromptText)) {
            page.prompt = true;
            readMenuText(widget, page.promptText);
        } else {
            if (header == 0 || !page.description.empty())
                return false;
            const std::uint32_t entry = read32(header) + std::uint32_t(page.selected + 1) * 12;
            if (read32(entry + 8) != text || !readText(text, page.description, arrow))
                return false;
            readMenuText(widget, page.descriptionText);
        }
    }
    notice.present = !notice.text.empty();
    if (page.kind == MenuPageKind::AutoLoad) {
        notice.busy = notice.status.empty();
        return notice.present;
    }
    const bool framed = read32(kCardChoice) != 0;
    const int answer = readInt(kCardAnswer);
    if (yes != no || (yes && !notice.present) || (framed && (!yes || answer < 0 || answer > 1)))
        return false;
    notice.question = yes;
    notice.answer = framed ? answer : -1;
    if (framed) {
        const std::uint32_t at = kChoices + std::uint32_t(answer) * 8;
        notice.choice = {read16(at), read16(at + 2), read16(at + 4), read16(at + 6)};
    }
    return true;
}

bool decode(MenuDialog &out) {
    MenuPage &page = out.page;
    if (read32(kDrawCall) != kDrawCallWord || read32(kGameMode) != 2 ||
        read32(kSpriteTable) != kSprites)
        return false;
    page.screen = readInt(kScreen);
    page.active = read32(kCardTask) == 0;

    // The menus wait below, still dark. No photo, and the text does not depend on the fade.
    if (read32(kAutoLoad) != 0) {
        page.kind = MenuPageKind::AutoLoad;
        return readTexts(out, 0);
    }

    const int slide = readInt(kSlide);
    if (slide < 0 || slide > 2)
        return false;
    page.phase = slide == 2 || read32(kClosing) != 0 ? FrontendPhase::Leaving
                 : slide == 1                        ? FrontendPhase::Entering
                                                     : FrontendPhase::Idle;
    Menu menu{};
    switch (page.screen) {
    case kStoryScreen:
    case kDataMenuScreen: // readFrontend has it until MEMORY CARD starts to load
        if (page.active)
            return false;
        menu = {0x800BD524u, 0x800E14C0u, 3};
        break;
    case kSlotScreen: menu = {0x800BD544u, 0x800E14C4u, 3}; break;
    case kCardScreen: menu = {0x800BD3F4u, 0x800E144Cu, 2}; break;
    case kRecordsScreen: page.kind = MenuPageKind::Records; break;
    default: return false;
    }
    if (!readMenuPhoto(page.screen, page.photo) || !(menu.header ? readList(page, menu) : readRecords(page)))
        return false;
    if (menu.header != 0)
        page.echoes = readMenuEchoes();
    return slide != 0 || read16(kFade) < 128 || readTexts(out, menu.header);
}

} // namespace

bool readMenuDialog(MenuDialog &out) {
    out = {};
    if (decode(out))
        return true;
    out = {};
    return false;
}

} // namespace billiards::native
