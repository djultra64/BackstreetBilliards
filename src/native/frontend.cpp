// Backstreet Billiards PC port by djultra64.
#include "frontend.hpp"

#include "mod_plugins.h"

#include <algorithm>
#include <array>
#include <iterator>
#include <utility>

// All addresses belong to CAROM2.EXE from SLUS-00659.
namespace billiards::native {
namespace {

// The menu loop's call to GsDrawOt identifies CAROM2.EXE.
constexpr std::uint32_t kDrawCall = 0x80033EC8u, kDrawCallWord = 0x0C020D45u;
constexpr std::uint32_t kGameMode = 0x800E1BD8u; // 2: menus

constexpr std::uint32_t kScreen = 0x800E1C60u, kNextScreen = 0x800E180Cu;
constexpr std::uint32_t kDepth = 0x800E1810u, kHistory = 0x800E3ED8u; // screens to go back to
constexpr std::uint32_t kSlide = 0x800E1814u;   // 0 none, 1 in, 2 out
constexpr std::uint32_t kClosing = 0x800E17F4u; // the menus are over
constexpr std::uint32_t kFade = 0x800E1704u;    // s16, whole picture
constexpr std::uint32_t kLight = 0x800E3F18u;   // s32[16], title first
constexpr std::uint32_t kOffset = 0x800E3F58u;  // s32[16], horizontal

// Memory Card messages take the place of the description, or of the whole menu.
constexpr std::uint32_t kAutoLoad = 0x800E14E0u, kCardTask = 0x800E1D70u;
constexpr std::uint32_t kCardChoice = 0x800E1834u;

constexpr std::uint32_t kSprites = 0x800BC1B4u; // {parts, count}, a part has 16 bytes
constexpr std::uint32_t kSpriteTable = 0x800BC86Cu, kTextures = 0x800E1DB8u;
constexpr std::uint32_t kPhotos = 0x800BC9E4u; // s16 by screen

constexpr std::uint32_t kTextCount = 0x800E1AF8u, kTexts = 0x80109168u, kTextBytes = 44;
constexpr std::uint32_t kGlyphWidths = 0x800B34A0u; // u8 by character

constexpr std::uint32_t kEchoes = 0x800E36D8u; // {sprite or -1, x, y, twice the light}
constexpr int kEchoCount = 128;
constexpr std::uint32_t kBlink = 0x800E1BACu; // counts frames
constexpr std::uint32_t kFadeStep = 0x800E1706u;

constexpr int kArrowUp = 65, kArrowDown = 66, kScratch = 71;
constexpr int kPlayersScratch = 34, kEditScratch = 103; // NUMBER OF PLAYERS has its own
constexpr int kMarkOffset = 12;

constexpr std::uint32_t kPocketRule = 0x800E1458u, kCaromRule = 0x800E145Cu;
constexpr std::uint32_t kPlayers = 0x800E1520u; // 5 is EDIT
constexpr std::uint32_t kPlayMode = 0x800E1AECu;

constexpr int kPlayersScreen = 9, kOptionScreen = 8, kTrickScreen = 16, kCpuScreen = 17,
              kSoundScreen = 27;

std::uint32_t read32(std::uint32_t address) { return psx_mod_read_word(address); }
int readInt(std::uint32_t address) { return static_cast<std::int32_t>(read32(address)); }
int read16(std::uint32_t address) { return static_cast<std::int16_t>(psx_mod_read_half(address)); }
int light(int row) { return std::clamp(readInt(kLight + std::uint32_t(row) * 4), 0, 128); }
int offset(int row) { return readInt(kOffset + std::uint32_t(row) * 4); }

bool inRam(std::uint32_t address, std::uint32_t size) {
    return address >= 0x80010000u && address < 0x80200000u && (address & 3u) == 0 &&
           size <= 0x80200000u - address;
}

// What each sprite of SELECT.TMB says. Not here: digits, marks and unused ones.
constexpr std::pair<int, const char *> kLabels[] = {
    {1, "MODE SELECT"}, {2, "STORY"}, {3, "POCKET GAME"}, {4, "CAROM GAME"}, {5, "PRACTICE"},
    {6, "TRICK SHOT"}, {7, "SPEED"}, {8, "TECHNICAL"}, {9, "OPTION"},
    {10, "POCKET GAME"}, {11, "NINE BALL"}, {12, "EIGHT BALL"}, {13, "ROTATION"}, {14, "BASIC"},
    {15, "ONE POCKET"}, {16, "14.1 CONTINUOUS"}, {17, "BOWLLIARDS"}, {18, "CUT THROAT"},
    {19, "5-9"},
    {20, "CAROM GAME"}, {21, "4 BALLS"}, {22, "3 BALLS"}, {23, "FREE"}, {24, "1 CUSHION"},
    {25, "3 CUSHION"},
    {26, "OPTION"}, {143, "SOUND"}, {144, "BGM"}, {145, "SE"}, {146, "RECORDS"},
    {147, "MEMORY CARD"}, {208, "EXIT"},
    {205, "SOUND"}, {206, "BGM VOLUME"}, {207, "SE VOLUME"}, {209, "EXIT"},
    {32, "NUMBER OF PLAYERS"}, {210, "1P"}, {211, "2P"}, {212, "3P"}, {213, "4P"}, {82, "EDIT"},
    {38, "CONTROLLER OR CPU"}, {43, "1"}, {44, "1-A"}, {45, "1-B"}, {46, "1-C"}, {47, "1-D"},
    {48, "2"}, {49, "2-A"}, {50, "2-B"}, {51, "2-C"}, {52, "2-D"}, {53, "CPU"},
    {54, "RACK SELECT"}, {55, "NINE BALL"}, {56, "14.1"}, {57, "ROTATION"}, {58, "THREE"},
    {59, "SIX"}, {60, "TEN"}, {61, "EIGHT BALL"}, {62, "ONE POCKET"}, {63, "4 BALLS"},
    {64, "3 BALLS"}, {104, "RACK SELECT"}, {92, "TRICK No."},
    {67, "TABLE SELECT"}, {68, "POCKET TABLE"}, {69, "CAROM TABLE MIDDLE"},
    {70, "CAROM TABLE LARGE"},
    {72, "DATA SELECT"}, {73, "NEW GAME"}, {74, "CONTINUE"}, {75, "MEMORY CARD"},
    {76, "DATA 1"}, {77, "DATA 2"}, {78, "DATA 3"}, {150, "SAVE"}, {151, "LOAD"},
    {83, "GAME COUNT"}, {84, "1"}, {85, "3"}, {86, "5"}, {87, "10"}, {88, "16"}, {89, "24"},
    {90, "32"}, {91, "40"},
    {165, "CPU SELECT"}, {128, "RENALDO"}, {129, "GINA"}, {130, "BRYAN"}, {131, "TERESA"},
    {132, "CAROL"}, {133, "MAY"}, {134, "WON"}, {135, "OSCAR"}, {136, "DEAN"},
    {177, "PLAYER 1"}, {178, "PLAYER 2"}, {179, "PLAYER 3"}, {180, "PLAYER 4"},
    {166, "LOCATION SELECT"}, {137, "SPARKY'S"}, {138, "LITTLE CHERRY"}, {139, "COCHABAMBA"},
    {140, "GOLD DRAGON RESTAURANT"}, {141, "BASEMENT"}, {142, "BOSS"},
    {167, "STAGE SELECT"}, {118, "COURSE A"}, {119, "COURSE B"}, {120, "COURSE C"},
    {164, "MATCH GAME"}, {152, "1 SET"}, {153, "3 SET"}, {154, "5 SET"}, {155, "60 PTS."},
    {156, "120 PTS."}, {157, "240 PTS."}, {158, "15 PTS."}, {159, "30 PTS."}, {160, "45 PTS."},
    {161, "3 FRAME"}, {162, "5 FRAME"}, {163, "10 FRAME"}, {168, "1 INNING"}, {169, "3 INNING"},
    {170, "5 INNING"},
    {171, "HANDICAP"}, {172, "5 PTS."}, {173, "15 PTS."}, {174, "30 PTS."}, {175, "50 PTS."},
    {176, "80 PTS."},
    {185, "MODIFY RULES"}, {121, "REGULATION"}, {122, "SLOP"}, {123, "HOUSE"}, {124, "LOCAL"},
    {125, "CALL SHOT"}, {126, "NOVICE"}, {127, "TEXAS"}, {181, "REGULATION"}, {182, "HOUSE"},
    {183, "CALL SHOT"}, {184, "CALL SHOT"},
};

const char *label(int sprite) {
    for (const auto &[index, text] : kLabels)
        if (index == sprite)
            return text;
    return nullptr;
}

constexpr std::uint8_t kLetters[]{
#include "frontend.inc"
};

// Where each sprite starts in kLetters, plus one. 0 if it is not there.
constexpr auto kLetterIndex = [] {
    std::array<std::uint16_t, 256> index{};
    for (std::size_t at = 0; at < std::size(kLetters); at += 2 + kLetters[at + 1] * 4)
        index[kLetters[at]] = static_cast<std::uint16_t>(at + 1);
    return index;
}();

struct Part {
    int texture, x, y, width, height, u, v;
};

// The first part of a sprite in our tables, which gives its place.
Part firstPart(int sprite) {
    const std::uint32_t at = read32(kSprites + std::uint32_t(sprite) * 8);
    if (!inRam(at, 16))
        return {-1, 0, 0, 0, 0, 0, 0};
    return {read16(at), read16(at + 2), read16(at + 4), read16(at + 6), read16(at + 8),
            read16(at + 10), read16(at + 12)};
}

bool addRow(Frontend &out, int sprite, FrontendRowKind kind, int id, int dx, int dy,
            int brightness, bool selected) {
    const char *text = label(sprite);
    const Part part = firstPart(sprite);
    if (!text || part.texture < 0)
        return false;
    FrontendRow row;
    row.kind = kind;
    row.text = text;
    row.id = id;
    row.x = part.x + dx;
    row.y = part.y + dy;
    row.brightness = brightness;
    row.selected = selected;
    row.letters = menuLetters(sprite, dx, dy);
    out.rows.push_back(std::move(row));
    return true;
}

bool setTitle(Frontend &out, int sprite) {
    const char *text = label(sprite);
    if (!text)
        return false;
    out.title = text;
    out.titleX = 34; // every title starts here, whatever the size of its sprite
    out.titleY = 16;
    out.titleBrightness = light(0);
    out.titleLetters = menuLetters(sprite, 0, 0);
    return true;
}

// The game draws numbers with one sprite of 8x16 per digit.
std::vector<FrontendBox> digits(const std::string &number, int sprite, int x, int y) {
    std::vector<FrontendBox> out;
    for (const char c : number) {
        const auto digit = menuLetters(sprite + c - '0', x, y);
        out.insert(out.end(), digit.begin(), digit.end());
        x += 8;
    }
    return out;
}

FrontendMark arrow(int sprite, int slot, bool more) {
    const Part part = firstPart(sprite);
    if (part.texture < 0 || !more || (read32(kBlink) & 0x20) == 0)
        return {};
    return {part.x + offset(std::min(slot, 15)), part.y, part.width, part.height,
            std::clamp(read16(kFade), 0, 128)};
}

FrontendImage image(int sprite, int width, int brightness) {
    FrontendImage out;
    const Part part = firstPart(sprite);
    const std::uint32_t texture = read32(kTextures) + std::uint32_t(part.texture) * 32;
    if (part.texture < 0 || !inRam(texture, 32) || (read16(texture + 28) & 3) != 1)
        return out;
    const int clut = psx_mod_read_half(texture + 26);
    out.present = true;
    out.vramX = read16(texture + 16) + part.u / 2;
    out.vramY = read16(texture + 18) + part.v;
    out.width = width ? width : part.width;
    out.height = part.height;
    out.clutX = (clut & 63) * 16;
    out.clutY = clut >> 6 & 511;
    out.x = part.x;
    out.y = part.y;
    out.brightness = std::clamp(brightness, 0, 128);
    return out;
}

bool readText(std::uint32_t address, std::string &out) {
    for (int i = 0; i < 160; ++i) {
        const int c = psx_mod_read_byte(address + std::uint32_t(i));
        if (c == 0)
            return true;
        if (c != '\n' && (c < 32 || c > 126))
            return false;
        out.push_back(char(c));
    }
    return false;
}

// Header: entries, entry count, item count, -, -, rows in view, scroll, line height.
// Entry: id, sprite, description. The first one is the title.
struct Menu {
    std::uint32_t header = 0, cursor = 0;
};

Menu menuOf(int screen) {
    switch (screen) {
    case 0: return {0x800BD464u, kPlayMode};
    case 1:
    case 13: return {0x800BD524u, 0x800E14C0u}; // story
    case 2: return {0x800BD484u, kPocketRule};
    case 3: return {0x800BD4A4u, kCaromRule};
    case 4: return {0x800BD4C4u, 0x800E14B4u}; // practice table
    case kOptionScreen: return {0x800BD354u, 0x800E1448u};
    case 11: return {0x800BD4E4u, 0x800E14B8u}; // practice rack, pocket
    case 12: return {0x800BD504u, 0x800E14BCu}; // practice rack, carom
    case 15: return {0x800BD584u, 0x800E14C8u}; // games of trick shot
    case kTrickScreen: return {0x800BD5A4u, 0x800E1450u};
    case kCpuScreen: return {0x800BCE04u, 0x800E17E4u};
    case 18: return {0x800BCD6Cu, 0x800E1C7Cu}; // location
    case 19: return {0x800BCE54u, 0x800E1460u}; // sets
    case 20: return {0x800BCEA4u, 0x800E1464u}; // innings
    case 21: return {0x800BCEF4u, 0x800E1468u}; // score, 4 balls
    case 22: return {0x800BCF44u, 0x800E146Cu}; // score
    case 23: return {0x800BCF94u, 0x800E1470u}; // frames
    case 24: return {0x800BCFFCu, 0x800E181Cu}; // handicap
    case 25:
    case 26: { // rules, by game
        const bool carom = screen == 26;
        const std::uint32_t rule = read32(carom ? kCaromRule : kPocketRule);
        if (rule >= (carom ? 5u : 9u))
            return {};
        return {read32((carom ? 0x800BD2ECu : 0x800BD2C8u) + rule * 4),
                (carom ? 0x800BC914u : 0x800BC8F0u) + rule * 4};
    }
    case kSoundScreen: return {0x800BD3B0u, 0x800E14CCu};
    case 30: return {0x800BD444u, 0x800E155Cu}; // course
    default: return {};
    }
}

// Scroll and selection, shared by the plain lists and the tricks.
bool readList(Frontend &out, const Menu &menu) {
    if (!inRam(menu.header, 32))
        return false;
    out.total = readInt(menu.header + 8);
    out.visible = readInt(menu.header + 20);
    out.first = readInt(menu.header + 24);
    out.selected = readInt(menu.cursor);
    out.above = out.first > 0;
    out.below = out.first + out.visible < out.total;
    return out.total > 0 && out.total <= 64 && out.visible > 0 && out.visible < 16 &&
           out.first >= 0 && out.first < out.total && out.selected >= 0 &&
           out.selected < out.total;
}

std::string twoDigits(int n) { return {char('0' + n / 10 % 10), char('0' + n % 10)}; }

// The numbers and words that OPTION draws beside its rows.
void addValues(Frontend &out) {
    for (FrontendRow &row : out.rows) {
        if (out.screen == kOptionScreen && (row.id == 1 || row.id == 2)) {
            const int number = row.id == 1 ? readInt(0x800E1440u) : readInt(0x800E1444u) + 1;
            const int x = offset(2) + 80;
            row.values.push_back({twoDigits(number), x, row.brightness, true,
                                  digits(twoDigits(number), 187, x, row.y)});
        } else if (out.screen == kSoundScreen && row.id == 0) {
            const bool mono = psx_mod_read_byte(0x800BDB2Fu) != 0;
            const int full = row.brightness, half = full / 2;
            row.values.push_back({"STEREO", offset(1) + 136, mono ? half : full, !mono,
                                  menuLetters(148, offset(1), 0)});
            row.values.push_back({"MONAURAL", offset(1) + 200, mono ? full : half, mono,
                                  menuLetters(149, offset(1), 0)});
        } else if (out.screen == kSoundScreen && (row.id == 1 || row.id == 2)) {
            row.level = psx_mod_read_byte(0x800BDB30u + std::uint32_t(row.id));
            row.levelMax = 8;
            const std::string number = std::to_string(row.level);
            const int x = offset(2) + 136;
            row.values.push_back({number, x, row.brightness, true, digits(number, 187, x, row.y)});
        }
    }
}

bool readMenu(Frontend &out, const Menu &menu) {
    if (!readList(out, menu) || out.total > 15)
        return false;
    const std::uint32_t entries = read32(menu.header);
    if (!inRam(entries, std::uint32_t(out.total + 1) * 12) || !setTitle(out, readInt(entries + 4)))
        return false;
    const int scroll = out.first * readInt(menu.header + 28);
    for (int i = out.first; i < std::min(out.first + out.visible, out.total); ++i) {
        const int row = i + 1;
        const std::uint32_t entry = entries + std::uint32_t(row) * 12;
        if (readInt(entry) != i || !addRow(out, readInt(entry + 4), FrontendRowKind::Item, i,
                                           offset(row), -scroll, light(row), i == out.selected))
            return false;
        if (i == out.selected)
            addMenuMarks(out.marks, readInt(entry + 4), offset(row), -scroll, light(row));
    }
    out.arrowUp = arrow(kArrowUp, out.total, out.above);
    out.arrowDown = arrow(kArrowDown, out.total + 1, out.below);
    addValues(out);
    if (out.screen == kCpuScreen && light(0) == 128) {
        const int player = readInt(0x800E17E8u);
        if (player < 0 || player > 3)
            return false;
        out.portrait = image(107 + out.selected, 0, 128);
        out.portrait.additive = true;
        return out.portrait.present &&
               addRow(out, 177 + player, FrontendRowKind::Heading, player, 0, 0, 128, false);
    }
    return true;
}

// Six numbered lines. Here the light of a line is one place after its offset.
bool readTricks(Frontend &out, const Menu &menu) {
    if (!readList(out, menu) || !setTitle(out, 104))
        return false;
    // One player: tricks cleared. More: tricks picked, which cannot be taken twice.
    const bool alone = readInt(kPlayers) == 1;
    const std::uint32_t marks = alone ? read32(0x800E1C8Cu) : 0x800E1800u;
    if (marks < 0x80010000u || marks >= 0x801FFF00u)
        return false;
    out.visible = 6;
    for (int i = 0; i < out.visible; ++i) {
        const int id = out.first + i;
        if (!addRow(out, 92, FrontendRowKind::Item, id, offset(i), i * 16, light(i + 1),
                    id == out.selected))
            return false;
        FrontendRow &row = out.rows.back();
        row.checked = (psx_mod_read_byte(marks + std::uint32_t(id / 8)) >> (id % 8) & 1) != 0;
        row.enabled = alone || !row.checked;
        const std::string number = std::to_string(id + 1);
        const int x = offset(i) + (number.size() > 1 ? 96 : 104);
        row.values.push_back({number, x, row.brightness, true, digits(number, 93, x, row.y)});
        if (row.selected)
            addMenuMarks(out.marks, 92, offset(i), i * 16, row.brightness);
    }
    out.arrowUp = arrow(kArrowUp, out.visible - 1, out.above);
    out.arrowDown = arrow(kArrowDown, out.visible, out.below);
    return true;
}

bool readPlayers(Frontend &out) {
    const int players = readInt(kPlayers), column = readInt(0x800E14ACu);
    const int mode = readInt(kPlayMode), rule = readInt(kPocketRule);
    out.section = readInt(0x800E14A8u);
    if (players < 1 || players > 5 || column < 0 || column > 3 || out.section < 0 ||
        out.section > 1 || rule < 0 || rule > 8 || !setTitle(out, 32))
        return false;

    // The game halves the light of the section that is not in use.
    const auto shine = [&](int slot, int section) {
        return section == out.section ? light(slot) : light(slot) / 2;
    };
    out.titleBrightness = shine(0, 0);
    out.selected = players;
    bool known = true;
    int least = 1;
    if (mode == 4) { // trick shot
        known = addRow(out, 210, FrontendRowKind::Players, 1, offset(1), 0, shine(1, 0),
                       players == 1) &&
                addRow(out, 82, FrontendRowKind::Players, 5, offset(1), 0, shine(1, 0),
                       players == 5);
    } else {
        const std::uint32_t range = 0x800BC99Cu + std::uint32_t(rule) * 8;
        const int most = mode == 2 ? 2 : readInt(range + 4);
        least = mode == 2 ? 1 : readInt(range);
        if (least < 1 || most > 4 || least > most)
            return false;
        for (int n = least; n <= most; ++n)
            known = known && addRow(out, 209 + n, FrontendRowKind::Players, n,
                                    offset(1) - (least - 1) * 24, 0, shine(1, 0), n == players);
    }
    out.total = out.visible = int(out.rows.size());

    known = known && addRow(out, 38, FrontendRowKind::Heading, 0, 0, 0, shine(3, 1), false);
    if (known)
        out.rows.back().x += 2; // like the title, its letters start inside the sprite
    for (int i = 0; i < (players == 5 ? 1 : players); ++i) {
        const std::uint32_t controller = read32(0x800BC874u + std::uint32_t(i) * 4);
        known = known && controller <= 10 &&
                addRow(out, 43 + int(controller), FrontendRowKind::Controller, i,
                       offset(4) + i * 32, 0, shine(4, 1), i == column);
    }

    // These scratches are 16 wide for any text, and slide on their own.
    const auto mark = [&](int sprite, int dx, int dy, int brightness) {
        const Part part = firstPart(sprite);
        if (part.texture >= 0)
            out.marks.push_back({part.x + dx, part.y + dy, part.width, part.height, brightness});
    };
    if (read16(kFadeStep) == 0)
        mark(players == 5 ? kEditScratch : kPlayersScratch - 1 + players,
             offset(2) - (players == 5 ? 0 : (least - 1) * 24), 0, shine(2, 0));
    mark(kPlayersScratch + column, offset(5) + column * 8, 80, shine(5, 1));
    return known;
}

bool decode(Frontend &out) {
    if (read32(kDrawCall) != kDrawCallWord || read32(kGameMode) != 2 ||
        read32(kSpriteTable) != kSprites || read32(kAutoLoad) != 0 || read32(kCardTask) != 0 ||
        read32(kCardChoice) != 0)
        return false;
    const int slide = readInt(kSlide);
    out.screen = readInt(kScreen);
    if (out.screen < 0 || out.screen > 30 || slide < 0 || slide > 2 || !readMenuPhoto(out.screen, out.photo) || !out.photo.present)
        return false;
    out.phase = slide == 2 || read32(kClosing) != 0 ? FrontendPhase::Leaving
                : slide == 1                        ? FrontendPhase::Entering
                                                    : FrontendPhase::Idle;

    if (out.screen >= 5 && out.screen <= 7) { // no menu, only the way out to a match
        out.phase = FrontendPhase::Leaving;
        out.echoes = readMenuEchoes();
        return true;
    }
    const Menu menu = menuOf(out.screen);
    if (!(out.screen == kPlayersScreen ? readPlayers(out)
          : out.screen == kTrickScreen ? readTricks(out, menu)
                                       : readMenu(out, menu)))
        return false;
    out.echoes = readMenuEchoes();

    const int texts = readInt(kTextCount);
    if (slide != 0 || read16(kFade) < 128 || texts < 1)
        return true;
    out.prompt = texts > 1;
    readMenuText(kTexts, out.descriptionText); // empty if it fails
    if (out.prompt)
        readMenuText(kTexts + kTextBytes, out.promptText);
    return readText(read32(kTexts + 20), out.description);
}

} // namespace

// Photos cross over with the title when two screens have different ones.
bool readMenuPhoto(int screen, FrontendImage &out) {
    const auto photo = [](int screen) { return read16(kPhotos + std::uint32_t(screen * 2)); };
    const int depth = readInt(kDepth), next = readInt(kNextScreen);
    if (depth < 0 || depth > 15 || next < -1 || next > 30)
        return false;
    const int here = photo(screen);
    if (here == -1) { out = {}; return true; }
    if (here != 0 && (here < 29 || here > 31))
        return false;
    bool same = photo(next) == here; // the game also looks up -1, which gives 0
    if (depth > 0) {
        const int last = readInt(kHistory + std::uint32_t(depth - 1) * 4);
        if (last < 0 || last > 30)
            return false;
        same = same && photo(last) == here;
    } else {
        same = same && here == 0;
    }
    // Two parts, but they follow each other in VRAM with the same colours.
    out = image(here, kFrontendWidth, same ? read16(kFade) : light(0));
    return out.present;
}

std::vector<FrontendBox> menuLetters(int sprite, int dx, int dy) {
    std::vector<FrontendBox> out;
    const Part part = firstPart(sprite);
    const int at = sprite >= 0 && sprite < int(kLetterIndex.size()) ? kLetterIndex[sprite] : 0;
    if (at == 0 || part.texture < 0)
        return out;
    const std::uint8_t *box = kLetters + at + 1;
    out.reserve(kLetters[at]);
    for (int i = 0; i < kLetters[at]; ++i, box += 4)
        out.push_back({part.x + dx + box[0], part.y + dy + box[1], box[2], box[3]});
    return out;
}

// The game repeats the scratch below each part of the sprite, whatever its letters.
void addMenuMarks(std::vector<FrontendMark> &out, int sprite, int dx, int dy, int brightness) {
    const std::uint32_t parts = read32(kSprites + std::uint32_t(sprite) * 8);
    const int count = readInt(kSprites + std::uint32_t(sprite) * 8 + 4);
    if (count < 1 || count > 4 || !inRam(parts, std::uint32_t(count) * 16))
        return;
    for (int i = 0; i < count; ++i) {
        const std::uint32_t part = parts + std::uint32_t(i) * 16;
        out.push_back({read16(part + 2) + dx, read16(part + 4) + dy + kMarkOffset,
                       read16(part + 6), 4, brightness});
    }
}

std::vector<FrontendEcho> readMenuEchoes() {
    std::vector<FrontendEcho> out;
    for (int i = 0; i < kEchoCount; ++i) {
        const std::uint32_t at = kEchoes + std::uint32_t(i) * 16;
        const int sprite = readInt(at);
        if (sprite < 0 || sprite > 255)
            continue;
        // The game has already dimmed it for the next frame, to 15/16.
        const int light = (readInt(at + 12) * 16 + 14) / 15 / 2;
        const Part part = firstPart(sprite);
        if (light < 1 || light > 128 || part.texture < 0)
            continue;
        const int dx = readInt(at + 4), dy = readInt(at + 8);
        FrontendEcho echo;
        echo.x = part.x + dx;
        echo.y = part.y + dy;
        echo.brightness = light;
        if (const char *text = label(sprite)) {
            echo.text = text;
            echo.letters = menuLetters(sprite, dx, dy);
        } else if ((sprite >= kPlayersScratch && sprite < kPlayersScratch + 4) ||
                   sprite == kEditScratch) {
            echo.mark = {echo.x, echo.y, part.width, part.height, light};
        } else {
            continue;
        }
        out.push_back(std::move(echo));
    }
    return out;
}

// Widget: x, y, size of a space, line height, -, text.
bool readMenuText(std::uint32_t widget, FrontendText &out) {
    out = {};
    out.x = readInt(widget);
    out.y = readInt(widget + 4);
    out.lineHeight = readInt(widget + 12);
    const int space = (readInt(widget + 8) + 3) / 4;
    const std::uint32_t text = read32(widget + 20);
    int x = out.x;
    for (std::uint32_t i = 0; i < 160 && text >= 0x80010000u && text + i < 0x80200000u; ++i) {
        const int c = psx_mod_read_byte(text + i);
        if (c == 0)
            return true;
        const bool symbol = c == 0xB3 || c == 0xB4 || c == 0xB9;
        if (c != '\n' && !symbol && (c < 32 || c > 126))
            break;
        out.text.push_back(char(c));
        out.pen.push_back(x);
        if (c == '\n')
            x = out.x;
        else if (c == ' ')
            x += space;
        else // symbols come before the letters in the font
            x += psx_mod_read_byte(kGlyphWidths + std::uint32_t(symbol ? c - 158 : c)) - 1;
    }
    out = {};
    return false;
}

bool readMenuScratch(FrontendImage &out) {
    out = {};
    const Part part = firstPart(kScratch);
    const std::uint32_t texture = read32(kTextures) + std::uint32_t(part.texture) * 32;
    if (part.texture < 0 || part.width != 128 || part.height != 4 || !inRam(texture, 32) ||
        (read16(texture + 28) & 3) != 0)
        return false;
    const int clut = psx_mod_read_half(texture + 26);
    out.present = true;
    out.vramX = read16(texture + 16) + part.u / 4;
    out.vramY = read16(texture + 18) + part.v;
    out.width = part.width;
    out.height = part.height;
    out.clutX = (clut & 63) * 16;
    out.clutY = clut >> 6 & 511;
    out.brightness = kFrontendFull;
    out.additive = true;
    return true;
}

bool readFrontend(Frontend &out) {
    out = {};
    if (decode(out))
        return true;
    out = {};
    return false;
}

} // namespace billiards::native
