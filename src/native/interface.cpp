// Backstreet Billiards PC port by djultra64.
#include "interface.hpp"

#include "mod_plugins.h"

#include <algorithm>
#include <cstdint>
#include <vector>

namespace billiards::native {
namespace {
bool powerPiece(const LayerPrimitive& item) {
    if (item.role != LayerRole::Hud) return false;
    const auto& m = item.material;
    if (m.textured) {
        if (m.clut != 0x7fc0 || m.tpage != 0x8b) return false;
        return std::all_of(item.vertices.begin(), item.vertices.end(), [](const auto& v) {
            return v.x >= 112 && v.x <= 400 && v.y >= 180 && v.y <= 216 &&
                   v.u >= -0.5f && v.u < 256 && v.v >= 95.5f && v.v < 155;
        });
    }
    return m.gouraud && std::all_of(item.vertices.begin(), item.vertices.end(),
        [](const auto& v) { return (v.y == 192 || v.y == 198) && v.x >= 128 && v.x <= 384; });
}

// CAROM2.EXE, SLUS-00659.
constexpr std::uint32_t kMode = 0x800E1BD8u;
constexpr std::uint32_t kLessonWindow = 0x800E1D7Cu;
constexpr std::uint32_t kWindows = 0x800E3168u, kWindowBytes = 0x6Cu;
constexpr std::uint32_t kText = 0x80109168u;       // first text of the frame: the demo has one
constexpr std::uint32_t kFont = 0x800E16A8u;       // page, CLUT x and y, U / 4, V
constexpr std::uint32_t kGlyphWidths = 0x800B34A0u;
constexpr std::array<std::uint32_t,18> kLessons{   // in the order they are told
    0x8001C968u, 0x8001C928u, 0x8001C8D4u, 0x8001C888u, 0x8001C860u, 0x8001C7FCu,
    0x8001C7A4u, 0x8001C74Cu, 0x8001C704u, 0x8001C6C0u, 0x8001C678u, 0x8001C630u,
    0x8001C5CCu, 0x8001C578u, 0x8001C554u, 0x8001C4F8u, 0x8001C494u, 0x8001C43Cu};

int read32(std::uint32_t address) { return static_cast<std::int32_t>(psx_mod_read_word(address)); }
int read16(std::uint32_t address) { return static_cast<std::int16_t>(psx_mod_read_half(address)); }

bool same(const LayerRect& a, const LayerRect& b) {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

// Whether the two triangles at "i" are the GP0 rectangle "area".
bool rectangle(const std::vector<LayerPrimitive>& items, std::size_t i, const LayerRect& area) {
    if (i + 1 >= items.size()) return false;
    const auto &a = items[i], &b = items[i + 1];
    return a.role == LayerRole::Hud && a.source == b.source &&
           a.topology == LayerTopology::Triangle && b.topology == LayerTopology::Triangle &&
           same(area, {int(a.vertices[0].x), int(a.vertices[0].y),
                       int(b.vertices[2].x) - 1, int(b.vertices[2].y) - 1});
}

// Fill and four sides of a window.
bool frame(const std::vector<LayerPrimitive>& items, const LayerRect& box,
           std::vector<std::size_t>& used) {
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (!items[i].material.textured && rectangle(items, i, box)) {
            used = {i, i + 1};
            break;
        }
    }
    if (used.empty()) return false;
    const std::array<std::array<int,2>,4> corners{{{box.left, box.top}, {box.right, box.top},
        {box.right, box.bottom}, {box.left, box.bottom}}};
    for (std::size_t side = 0; side < corners.size(); ++side) {
        const auto &from = corners[side], &to = corners[(side + 1) % corners.size()];
        const auto at = [](const LayerVertex& v, const std::array<int,2>& p) {
            return int(v.x) == p[0] && int(v.y) == p[1];
        };
        const auto line = std::find_if(items.begin(), items.end(), [&](const auto& item) {
            const auto &a = item.vertices[0], &b = item.vertices[1];
            return item.topology == LayerTopology::Line &&
                   ((at(a, from) && at(b, to)) || (at(a, to) && at(b, from)));
        });
        if (line == items.end()) return false;
        used.push_back(std::size_t(line - items.begin()));
    }
    return true;
}

// The window and its lettering, placed glyph by glyph as 0x8002552C does.
// Anything unexpected inside the window leaves the original on screen.
void readTutorial(const Layers& layers, Tutorial& out, std::vector<bool>& hidden) {
    const auto handle = psx_mod_read_word(kLessonWindow);
    if (handle >= 8) return;
    const auto window = kWindows + handle * kWindowBytes;
    // The demo's window, from the centre of the screen.
    if (!read32(window) || read32(window + 12) != -36 || read32(window + 16) != -88 ||
        read32(window + 20) != 264 || read32(window + 24) != 88)
        return;
    const int x = read16(window + 32) + 256, y = read16(window + 34) + 120;
    const LayerRect box{x, y, x + read16(window + 36) - 1, y + read16(window + 38) - 1};

    const auto& items = layers.foreground;
    std::vector<std::size_t> used;
    if (!frame(items, box, used)) return;

    const int page = read32(kFont) & 0x19F;
    const int clut = read32(kFont + 8) << 6 | read32(kFont + 4) >> 4;
    const auto lettering = [&](const LayerPrimitive& item) {
        return item.material.textured && (item.material.tpage & 0x19F) == page &&
               item.material.clut == clut;
    };
    const auto text = psx_mod_read_word(kText + 20);
    const auto lesson = std::find(kLessons.begin(), kLessons.end(), text);
    const bool open = read32(window + 8) == 1;
    int expected = 0, found = 0;
    if (open && lesson != kLessons.end()) {
        const int left = read32(kText) + 256;
        int penX = left, penY = read32(kText + 4) + 120;
        for (auto at = text; const int c = psx_mod_read_byte(at); ++at) {
            if (c == ' ') {
                penX += (read32(kText + 8) + 3) / 4;
            } else if (c == '\n') {
                penX = left;
                penY += read32(kText + 12);
            } else {
                const int code = (c >= 177 ? c - 158 : c) & 0x7F;
                const int width = psx_mod_read_byte(kGlyphWidths + code);
                const int u = read32(kFont + 12) * 4 + (code & 15) * 16;
                const int v = read32(kFont + 16) + (code & 0xF0);
                const LayerRect area{penX, penY, penX + width - 1, penY + 12};
                ++expected;
                for (std::size_t i = 0; i < items.size(); ++i) {
                    if (lettering(items[i]) && rectangle(items, i, area) &&
                        same(items[i].material.uvLimits, {u, v, u + width - 1, v + 12})) {
                        used.insert(used.end(), {i, i + 1});
                        ++found;
                        break;
                    }
                }
                penX += width;
            }
        }
    }
    if (found && found != expected) return;
    for (std::size_t i = 0; i < items.size(); ++i) {
        const auto& v = items[i].vertices[0];
        if (lettering(items[i]) && v.x >= box.left && v.x <= box.right && v.y >= box.top &&
            v.y <= box.bottom && std::find(used.begin(), used.end(), i) == used.end())
            return;
    }
    for (const auto index : used) hidden[index] = true;
    out.window = true;
    out.lesson = found ? int(lesson - kLessons.begin()) : -1;
    out.box = box;
    out.fullBox = {220, 32, 483, 119};
}

// Mode 9 mixes atlas captions with ordinary font runs. Match the atlas
// coordinates as well as the destination since other screens reuse this page.
void readEditor(const Layers& layers, TableUI& ui, std::vector<bool>& hidden) {
    struct Caption { int x, y, u, v, width; const char* key; };
    static constexpr Caption captions[] = {
        {208,24,0,144,96,"Select ball"}, {232,120,0,192,48,"Shoot"},
        {228,136,152,0,56,"Reset table"}, {200,152,0,80,112,"Store layout"},
        {208,168,0,160,48,"Load layout"}, {256,168,0,176,48,""},
        {196,184,0,208,120,"Saved games"}, {236,208,0,16,40,"Exit"},
        {232,104,0,176,48,"Load"}, {232,124,0,128,48,"Save"}
    };
    const auto& items = layers.foreground;
    const auto text = psx_mod_read_word(kText + 20);
    const bool slots = text == 0x8001C1E8 || text == 0x8001C1F8;
    bool title = false;
    std::array<bool,8> rows{};
    std::vector<std::size_t> message;
    for (std::size_t i=0; i+1<items.size(); ++i) {
        const auto& item = items[i];
        const auto& m = item.material;
        if (!m.textured || hidden[i] || item.source != items[i+1].source) continue;
        const auto& v = item.vertices[0];
        const int x = int(v.x), y = int(v.y);
        const auto& uv = m.uvLimits;
        if (m.clut == 0x7ff3 && (m.tpage & 0x19f) == 0x19) {
            for (const auto& label : captions) {
                if (x != label.x || y != label.y ||
                    !same(uv,{label.u,label.v,label.u+label.width-1,label.v+15}) ||
                    !rectangle(items,i,{x,y,x+label.width-1,y+15})) continue;
                if (*label.key) ui.editor.push_back({label.key,y,v.rgb[0]>64});
                hidden[i] = hidden[i+1] = true;
                break;
            }
        } else if (m.clut == 0x7d72 && (m.tpage & 0x19f) == 0x1b && uv.bottom-uv.top == 12) {
            if (slots && y == 32 && x >= 204 && x < 300) {
                if (!title) ui.editor.push_back({text == 0x8001C1E8 ? "Store layout" : "Load layout",32,true});
                title = true;
            } else if (slots && y >= 64 && y <= 176 && y%16 == 0 && x >= 176 && x < 232) {
                // Replace only the prefix. Keep the actual contents and cursor.
                const int slot = (y-64)/16;
                if (!rows[slot]) ui.editor.push_back({"Slot",y,false,slot});
                rows[slot] = true;
            } else {
                if (text >= 0x8001BA00 && text < 0x8001C1BC && y >= 164 && x >= 116)
                    message.push_back(i);
                continue;
            }
            hidden[i] = hidden[i+1] = true;
        }
    }
    // The save dialog reuses the menu's disc messages. A text record can
    // survive past its last visible frame, so require the complete glyph run.
    if (message.empty()) return;
    std::string key;
    std::size_t glyphs = 0;
    for (unsigned n=0; n<192; ++n) {
        const auto ch = psx_mod_read_byte(text+n);
        if (!ch) {
            if (glyphs != message.size()) return;
            for (auto index : message) hidden[index] = hidden[index+1] = true;
            ui.editor.push_back({key,164,true});
            return;
        }
        if (ch != '\n' && (ch < 32 || ch > 126)) return;
        if (ch > 32) ++glyphs;
        key += char(ch);
    }
}

void readDemoScore(const Layers& layers, TableUI& ui, std::vector<bool>& hidden) {
    // The guided game uses a one-digit score and goal. Leave other layouts intact.
    const auto& items = layers.foreground;
    std::vector<std::size_t> pieces;
    int points = -1, goal = -1;
    for (std::size_t i=0; i+1<items.size(); ++i) {
        const auto& item = items[i];
        const auto& m = item.material;
        if (hidden[i] || !m.textured || m.clut != 0x7df3 || (m.tpage & 0x19f) != 0x1a) continue;
        const int x = int(item.vertices[0].x);
        const auto& uv = m.uvLimits;
        if ((x==112 || x==170) && uv.top==240 && uv.left>=160 && uv.left<=232 &&
            uv.left%8==0 && rectangle(items,i,{x,24,x+7,31})) {
            (x==112 ? points : goal) = (uv.left-160)/8;
        } else {
            const bool unit = (x==122 || x==180) && same(uv,{0,176,21,187}) &&
                              rectangle(items,i,{x,24,x+21,35});
            const bool slash = x==146 && same(uv,{24,176,31,183}) && rectangle(items,i,{146,24,153,31});
            if (!unit && !slash) continue;
        }
        pieces.push_back(i);
    }
    if (pieces.size()!=5 || points<0 || goal<0) return;
    for (auto i : pieces) hidden[i] = hidden[i+1] = true;
    ui.demoPoints = points;
    ui.demoGoal = goal;
}
} // namespace

void readTableUI(Layers& layers, const Gauge& gauge, TableUI& ui) {
    ui.labels.items.clear();
    ui.dialogs = {};
    ui.tutorial = {};
    ui.editor.clear();
    ui.demoPoints = ui.demoGoal = -1;
    ui.power = gauge.visible && layers.powerGlyph.present;
    auto& items = layers.foreground;
    std::vector<bool> hidden(items.size(),false);
    readHudLabels(layers,ui.labels,hidden);
    readDialogs(layers,ui.dialogs,hidden);
    readShotInfo(layers,ui.shot,hidden);
    const int mode = read32(kMode);
    if (mode == 9) readEditor(layers,ui,hidden);
    if (mode == 11) {
        readTutorial(layers,ui.tutorial,hidden);
        readDemoScore(layers,ui,hidden);
    }
    std::size_t to = 0;
    for (std::size_t i=0; i<items.size(); ++i) {
        const auto& item = items[i];
        if (hidden[i] || (ui.power && powerPiece(item))) continue;
        // The native dialog draws its own full-width shade. Keep other
        // fades, including the scene transition that follows a choice.
        if (ui.dialogs.count && item.role == LayerRole::Fade && !item.material.textured &&
            item.material.blend == LayerBlend::Subtract && !item.material.gouraud &&
            item.vertices.front().rgb == std::array<std::uint8_t,3>{64,64,64}) continue;
        if (to != i) items[to] = item;
        ++to;
    }
    items.resize(to);
    ui.ready = true;
}
} // namespace billiards::native
