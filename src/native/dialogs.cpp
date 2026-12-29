// Backstreet Billiards PC port by djultra64.
#include "dialogs.hpp"

#include "mod_plugins.h"

#include <algorithm>
#include <cstddef>
#include <iterator>

namespace billiards::native {
namespace {

// CAROM2.EXE, SLUS-00659.
constexpr std::uint32_t kMode = 0x800E1BD8u;            // 5 match, 10 trick shot
constexpr std::uint32_t kGameType = 0x800E12B4u;
constexpr std::uint32_t kWindows = 0x800E3168u, kWindowBytes = 0x6Cu;
constexpr std::uint32_t kPausePage = 0x800E1D60u;       // 0 none, 1 menu, 2 quit, 3 CD player
constexpr std::uint32_t kPauseRow = 0x800E1C90u, kQuitRow = 0x800E1D3Cu;
constexpr std::uint32_t kPauseGlow = 0x800E72C8u;       // brightness of each row, pages 1 and 2
constexpr std::uint32_t kReplayReady = 0x800E1B70u;
constexpr std::uint32_t kEndRow = 0x800E184Cu;
constexpr std::uint32_t kPlaceFade = 0x800E1870u;       // [cue, target], 0..128
constexpr std::uint32_t kPlaceStage = 0x800E1878u;      // [cue, target], 1 in, 2 shown, -1 out
constexpr std::uint32_t kPlaceRow = 0x800E1880u;        // [cue, target]
constexpr std::uint32_t kPlaceCount = 0x800E152Cu;      // [cue, target]
constexpr std::uint32_t kSprites = 0x800C4128u;         // the table's sprite list
constexpr std::uint32_t kTextures = 0x800E1DB8u;
constexpr int kMenuFont = 3;                            // texture with the menu lettering
constexpr int kCenterX = 256, kCenterY = 120;           // GP0 drawing offset within the frame
constexpr int kDim = 64, kBright = 128;

int read32(std::uint32_t address) { return static_cast<std::int32_t>(psx_mod_read_word(address)); }
int read16(std::uint32_t address) { return static_cast<std::int16_t>(psx_mod_read_half(address)); }
bool inRam(std::uint32_t address) { return address >= 0x80010000u && address < 0x801FFF00u; }

bool same(const LayerRect& a, const LayerRect& b) {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

LayerRect join(const LayerRect& a, const LayerRect& b) {
    if (a.right < a.left)
        return b;
    return {std::min(a.left, b.left), std::min(a.top, b.top),
            std::max(a.right, b.right), std::max(a.bottom, b.bottom)};
}

float glowOf(int brightness) {
    return std::clamp(float(brightness - kDim) / float(kBright - kDim), 0.0f, 1.0f);
}

// ---------------------------------------------------------------- Texts

constexpr const char* kOnOff[]{"Off", "On"};
constexpr const char* kGuides[]{"Ball", "Line", "Off"};
constexpr const char* kLetters[]{"A", "B", "C", "D", "E",
                                "F", "G", "H", "I", "J"};
constexpr const char* kNumbers[]{"0", "1", "2", "3", "4",
                                "5", "6", "7", "8"};

struct RowSpec {
    DialogItem item;
    int sprite;
    const char* label;
    // Rows with a setting: its byte, and the sprite of value n is base + n*step.
    const char* const* values = nullptr;
    int maximum = 0;
    std::uint32_t setting = 0;
    int base = 0, step = 1, shiftY = 0;
};

constexpr RowSpec kPauseRows[]{
    {DialogItem::Replay, 73, "Replay"},
    {DialogItem::Background, 74, "BG", kOnOff, 1, 0x800BDB2Eu, 78, -1},
    {DialogItem::Vibration, 156, "Vibration", kOnOff, 1, 0x800BDB2Cu, 158, -1},
    {DialogItem::Camera, 93, "Camera", kLetters, 9, 0x800BDB2Du, 83},
    {DialogItem::Guide, 230, "Guide", kGuides, 2, 0x800BDB30u, 227},
    {DialogItem::Music, 237, "Music"},
    {DialogItem::BgmVolume, 238, "BGM Volume", kNumbers, 8, 0x800BDB31u, 240},
    // Same digits as the row above, drawn one line lower.
    {DialogItem::SeVolume, 239, "SE Volume", kNumbers, 8, 0x800BDB32u, 240, 1, 16},
    {DialogItem::QuitGame, 75, "Leave Match"},
    {DialogItem::ExitMenu, 76, "Exit Menu"},
};
constexpr RowSpec kQuitRows[]{
    {DialogItem::Yes, 225, "Yes"},
    {DialogItem::No, 226, "No"},
};
constexpr RowSpec kEndRows[]{
    {DialogItem::Continue, 231, "Continue"},
    {DialogItem::Setting, 232, "Settings"},
    {DialogItem::End, 233, "End"},
};
constexpr RowSpec kExampleRows[]{                       // game type 14
    {DialogItem::Continue, 234, "Continue"},
    {DialogItem::Example, 235, "Example"},
    {DialogItem::Exit, 236, "Exit"},
};
constexpr RowSpec kCueRows[]{
    {DialogItem::HeadLine, 218, "Move to head line"},
    {DialogItem::KeepPosition, 217, "Keep current position"},
};
constexpr RowSpec kTargetRows[]{
    {DialogItem::CenterSpot, 220, "Move to center spot"},
    {DialogItem::FootSpot, 221, "Move to foot spot"},
    {DialogItem::KeepPosition, 222, "Keep current position"},
};

// ---------------------------------------------------------------- Primitives

// A rectangle of the foreground, which Layers stores as two triangles.
struct Quad {
    std::size_t index = 0;
    LayerRect area;
    const LayerMaterial* material = nullptr;
    int brightness = 0;
};

struct Texture {
    int tpage = 0, clut = 0, u = 0, v = 0, step = 1;
};

Texture textureOf(int id) {
    const auto at = psx_mod_read_word(kTextures) + std::uint32_t(id) * 32u;
    if (!inRam(at))
        return {-1};
    const int depth = psx_mod_read_half(at + 28) & 3;
    return {(psx_mod_read_half(at + 24) & 0x1F) | depth << 7,
            psx_mod_read_half(at + 4) >> 4 | psx_mod_read_half(at + 6) << 6,
            (psx_mod_read_half(at + 16) & 63) << 2 >> std::min(depth, 2),
            psx_mod_read_half(at + 18) & 255, depth == 2 ? 4 : 1 << depth};
}

int pageOf(const LayerMaterial& material) { return material.tpage & 0x19F; } // without the blend

enum class Drawn : std::uint8_t { No, Yes, Partly };

struct Lettering {
    Drawn drawn = Drawn::No;
    LayerRect area;                                     // known even when it isn't drawn
    int brightness = 0;
};

// Finds the primitives of one window and collects what it would replace.
class Matcher {
public:
    explicit Matcher(const Layers& layers) : primitives_(layers.foreground) {
        for (std::size_t i = 0; i + 1 < primitives_.size(); ++i) {
            const auto &a = primitives_[i], &b = primitives_[i + 1];
            if (a.source != b.source || a.topology != LayerTopology::Triangle ||
                b.topology != LayerTopology::Triangle || a.role != LayerRole::Hud)
                continue;
            const auto &from = a.vertices[0], &to = b.vertices[2];
            quads_.push_back({i, {int(from.x), int(from.y), int(to.x) - 1, int(to.y) - 1},
                              &a.material, from.rgb[0]});
            ++i;
        }
    }

    // Sprite "id" of the table's list, as 0x80024A48 splits it into rectangles.
    Lettering sprite(int id, int shiftY = 0) {
        Lettering out;
        const auto list = psx_mod_read_word(kSprites);
        if (!inRam(list))
            return out;
        const auto parts = psx_mod_read_word(list + std::uint32_t(id) * 8u);
        const int count = read32(list + std::uint32_t(id) * 8u + 4u);
        if (!inRam(parts) || count < 1 || count > 16)
            return out;
        int found = 0, pieces = 0;
        const auto start = used_.size();
        for (int i = 0; i < count; ++i) {
            const auto at = parts + std::uint32_t(i) * 16u;
            const auto texture = textureOf(read16(at));
            int x = read16(at + 2) - 160 + kCenterX, y = read16(at + 4) - 120 + kCenterY + shiftY;
            int width = read16(at + 6), page = texture.tpage;
            const int height = read16(at + 8), v = texture.v + read16(at + 12);
            int u = texture.u + read16(at + 10);
            if (width < 1 || height < 1)
                return {};
            out.area = join(out.area, {x, y, x + width - 1, y + height - 1});
            if (u >= 256) {
                u -= 256;
                page += texture.step;
            }
            while (width > 0) {                         // cut at the end of a texture page
                const int w = std::min(width, 256 - u);
                if (w < 1)
                    return {};
                const auto* quad = lettering({x, y, x + w - 1, y + height - 1},
                                             {u, v, u + w - 1, v + height - 1}, page, texture.clut);
                ++pieces;
                if (quad) {
                    ++found;
                    out.brightness = quad->brightness;
                    use(quad->index, 2);
                }
                x += w;
                width -= w;
                u = 0;
                page += texture.step;
            }
        }
        if (found == pieces) {
            out.drawn = Drawn::Yes;
        } else {
            used_.resize(start);
            out.drawn = found ? Drawn::Partly : Drawn::No;
        }
        return out;
    }

    // Window fill and outline, 0x80025108.
    bool window(const LayerRect& box) {
        const auto start = used_.size();
        const bool empty = box.right < box.left || box.bottom < box.top;
        bool filled = empty;                            // GP0 skips an empty rectangle
        for (const auto& quad : quads_) {
            if (!filled && !quad.material->textured && !taken(quad.index) && same(quad.area, box)) {
                use(quad.index, 2);
                filled = true;
            }
        }
        const std::array<std::array<int, 2>, 5> corners{{{box.left, box.top}, {box.right, box.top},
            {box.right, box.bottom}, {box.left, box.bottom}, {box.left, box.top}}};
        int sides = 0;
        for (int side = 0; side < 4; ++side) {
            for (std::size_t i = 0; i < primitives_.size(); ++i) {
                if (isLine(primitives_[i], corners[side], corners[side + 1]) && !taken(i)) {
                    use(i, 1);
                    ++sides;
                    break;
                }
            }
        }
        if (filled && sides == 4)
            return true;
        used_.resize(start);
        return false;
    }

    // Menu lettering in the box that nobody has accounted for.
    bool strangers(const LayerRect& box) const {
        const auto font = textureOf(kMenuFont);
        return std::any_of(quads_.begin(), quads_.end(), [&](const Quad& quad) {
            return quad.material->textured && pageOf(*quad.material) == font.tpage &&
                   quad.material->clut == font.clut && !taken(quad.index) &&
                   quad.area.left >= box.left && quad.area.right <= box.right &&
                   quad.area.top >= box.top && quad.area.bottom <= box.bottom;
        });
    }

    std::size_t mark() const { return used_.size(); }
    void rewind(std::size_t mark) { used_.resize(mark); }
    void hide(std::vector<bool>& hidden) const {
        for (const auto index : used_)
            hidden[index] = true;
    }

private:
    bool taken(std::size_t index) const {
        return std::find(used_.begin(), used_.end(), index) != used_.end();
    }
    void use(std::size_t index, std::size_t count) {
        for (std::size_t i = 0; i < count; ++i)
            used_.push_back(index + i);
    }

    const Quad* lettering(const LayerRect& area, const LayerRect& uv, int page, int clut) const {
        for (const auto& quad : quads_) {
            const auto& material = *quad.material;
            if (material.textured && same(quad.area, area) && same(material.uvLimits, uv) &&
                pageOf(material) == page && material.clut == clut && !taken(quad.index))
                return &quad;
        }
        return nullptr;
    }

    static bool isLine(const LayerPrimitive& line, const std::array<int, 2>& a,
                       const std::array<int, 2>& b) {
        if (line.topology != LayerTopology::Line)
            return false;
        const auto at = [&](int i, const std::array<int, 2>& p) {
            return int(line.vertices[i].x) == p[0] && int(line.vertices[i].y) == p[1];
        };
        return (at(0, a) && at(1, b)) || (at(0, b) && at(1, a));
    }

    const std::vector<LayerPrimitive>& primitives_;
    std::vector<Quad> quads_;
    std::vector<std::size_t> used_;
};

// ---------------------------------------------------------------- Contents

struct Contents {
    DialogKind kind{};
    const char* title;
    int titleSprite = -1;
    const RowSpec* rows = nullptr;
    int rowCount = 0;
    int selected = 0;
};

struct Light {                                          // brightness that was drawn, 0..128
    int title = 0;
    std::array<int, 10> rows{};
};

// Fills in the texts and looks for them on screen. "Partly" means that what
// the game drew isn't what this dialog should contain.
Drawn fillText(const Contents& contents, Matcher& matcher, Dialog& out, Light& light) {
    int drawn = 0, expected = 0;
    bool partly = false;
    const auto note = [&](const Lettering& text) {
        ++expected;
        drawn += text.drawn == Drawn::Yes;
        partly |= text.drawn == Drawn::Partly;
        return text;
    };

    out.kind = contents.kind;
    out.title = contents.title;
    if (contents.titleSprite >= 0) {
        const auto title = note(matcher.sprite(contents.titleSprite));
        out.titleBox = title.area;
        light.title = title.brightness;
    }
    out.rowCount = contents.rowCount;
    for (int i = 0; i < contents.rowCount; ++i) {
        const auto& spec = contents.rows[i];
        auto& row = out.rows[i];
        const auto label = note(matcher.sprite(spec.sprite));
        light.rows[i] = label.brightness;
        row.item = spec.item;
        row.label = spec.label;
        row.labelBox = label.area;
        row.selected = i == contents.selected;
        row.glow = label.drawn == Drawn::Yes ? glowOf(label.brightness) : float(row.selected);
        if (!spec.values)
            continue;

        // The value on screen wins, in case the setting has just changed.
        row.adjustable = true;
        row.maximum = spec.maximum;
        row.number = std::clamp(int(psx_mod_read_byte(spec.setting)), 0, spec.maximum);
        const auto find = [&](int n) { return matcher.sprite(spec.base + n * spec.step, spec.shiftY); };
        auto value = find(row.number);
        for (int n = 0; n <= spec.maximum && value.drawn != Drawn::Yes; ++n) {
            const auto other = find(n);
            if (other.drawn == Drawn::Yes) {
                value = other;
                row.number = n;
            }
        }
        note(value);
        row.value = spec.values[row.number];
        row.valueBox = value.area;
    }
    if (drawn == expected)
        return Drawn::Yes;
    return drawn || partly ? Drawn::Partly : Drawn::No;
}

// Pause menu and "Are You Sure ?", drawn by 0x8006E328.
Drawn fillPause(bool quit, Matcher& matcher, Dialog& out) {
    Light light;
    const Contents contents = quit
        ? Contents{DialogKind::QuitConfirm, "Are You Sure?", 224, kQuitRows, 2, read32(kQuitRow) != 0}
        : Contents{DialogKind::Pause, "Pause", 250, kPauseRows, 10, read32(kPauseRow)};
    const auto drawn = fillText(contents, matcher, out, light);
    if (!quit) out.rows[0].enabled = read32(kReplayReady) != 0;
    if (drawn == Drawn::Yes) {
        out.titleGlow = glowOf(light.title);
    } else if (read32(kPausePage) == (quit ? 2 : 1)) {
        // Not on screen yet: start from the brightness it will appear with.
        const auto glow = [](int i) { return glowOf(read32(kPauseGlow + std::uint32_t(i) * 4u)); };
        if (quit)
            out.titleGlow = glow(0);
        for (int i = 0; i < out.rowCount; ++i)
            out.rows[i].glow = glow(i + int(quit));
    }
    return drawn;
}

// The game draws the end-of-match choices without a heading.
Drawn fillMatchEnd(Matcher& matcher, Dialog& out) {
    Light light;
    const auto* rows = read32(kGameType) == 14 ? kExampleRows : kEndRows;
    const auto drawn = fillText({DialogKind::MatchEnd, "", -1, rows, 3, read32(kEndRow)}, matcher, out, light);
    if (drawn == Drawn::Yes) {
        for (auto& row : out.rows)                      // the cursor may have moved since
            row.selected = row.glow > 0.5f;
    }
    return drawn;
}

// Cue ball and target ball placement, 0x8005742C. Both can be on screen, one
// fading out over the other. The brighter one is returned, and its opacity
// passes through zero at the moment they swap.
Drawn fillPlacement(Matcher& matcher, Dialog& out) {
    std::array<Dialog, 2> pages{out, out};
    std::array<Drawn, 2> drawn{};
    std::array<Light, 2> light;
    for (std::uint32_t i = 0; i < 2; ++i) {
        const int row = read32(kPlaceRow + i * 4u);
        const int count = std::clamp(read32(kPlaceCount + i * 4u), 1, i ? 3 : 2);
        const Contents contents = i
            ? Contents{DialogKind::TargetBall, "Target ball", 219, kTargetRows, count, row}
            : Contents{DialogKind::CueBall, "Cue ball", 216, kCueRows, count, row};
        drawn[i] = fillText(contents, matcher, pages[i], light[i]);
        if (drawn[i] == Drawn::Partly)
            return Drawn::Partly;
        for (int r = 0; r < count; ++r) {               // options are at half the title's light
            auto& entry = pages[i].rows[r];
            const bool bright = drawn[i] == Drawn::Yes ? light[i].rows[r] * 4 > light[i].title * 3
                                                       : entry.selected;
            entry.selected = bright;
            entry.glow = float(bright);
        }
    }
    const bool none = drawn[0] == Drawn::No && drawn[1] == Drawn::No;
    // Before the first text, the page about to fade in. Closing, the last one.
    const int page = none ? (read32(kPlaceStage) == 0 && read32(kPlaceStage + 4) != 0) : light[1].title > light[0].title;
    out = pages[page];
    out.textOpacity = none ? 0.0f : std::clamp(float(light[page].title - light[1 - page].title) / kBright, 0.0f, 1.0f);
    return none ? Drawn::No : Drawn::Yes;
}

struct WindowRect {
    int x, y, width, height;
    bool operator==(const WindowRect& o) const {
        return x == o.x && y == o.y && width == o.width && height == o.height;
    }
};
// The arguments that the game opens each window with, on its 320x240 screen.
constexpr WindowRect kPauseWindow{74, 36, 166, 170}, kQuitWindow{74, 76, 174, 70};
constexpr WindowRect kEndWindow{90, 84, 142, 72}, kPlaceWindow{74, 88, 174, 72};

bool readWindow(std::uint32_t at, Matcher& matcher, Dialog& out) {
    const WindowRect full{read32(at + 12), read32(at + 16), read32(at + 20), read32(at + 24)};
    const bool quit = full == kQuitWindow, end = full == kEndWindow, place = full == kPlaceWindow;
    if (!(full == kPauseWindow || quit || end || place) || (quit && read32(kPausePage) == 3))
        return false;                                   // page 3, the CD player, shares quit's frame

    const int state = read32(at + 8);                   // 0 opening, 1 open, 2 closing
    const int left = full.x - 160 + kCenterX, top = full.y - 120 + kCenterY;
    out.fullBox = {left, top, left + full.width - 1, top + full.height - 1};
    const int x = read16(at + 0x20) + kCenterX, y = read16(at + 0x22) + kCenterY;
    const int width = read16(at + 0x24), height = read16(at + 0x26);
    out.box = {x, y, x + width - 1, y + height - 1};
    out.open = std::clamp(float(width) / float(full.width), 0.0f, 1.0f);
    out.closing = state == 2;
    if (!matcher.window(out.box))
        return false;

    const auto drawn = end ? fillMatchEnd(matcher, out)
        : place ? fillPlacement(matcher, out) : fillPause(quit, matcher, out);
    out.textVisible = drawn == Drawn::Yes;
    return drawn == Drawn::Yes || (drawn == Drawn::No && !(state == 1 && matcher.strangers(out.box)));
}

} // namespace

void readDialogs(const Layers& layers, Dialogs& out, std::vector<bool>& hidden) {
    out.count = 0;
    // The trick shot game has no pause menu, but ends each try with a dialog.
    if (const int mode = read32(kMode); mode != 5 && mode != 10)
        return;
    std::array<std::uint32_t, 8> open{};
    std::size_t count = 0;
    for (std::uint32_t i = 0; i < 8; ++i) {
        if (read32(kWindows + i * kWindowBytes) != 0)
            open[count++] = kWindows + i * kWindowBytes;
    }
    if (!count)
        return;

    Matcher matcher(layers);
    for (std::size_t i = 0; i < count; ++i) {
        const auto start = matcher.mark();
        Dialog dialog;
        if (readWindow(open[i], matcher, dialog))
            out.items[std::size_t(out.count++)] = dialog;
        else
            matcher.rewind(start);
    }
    if (hidden.size() < layers.foreground.size())
        hidden.resize(layers.foreground.size());
    matcher.hide(hidden);
}

} // namespace billiards::native
