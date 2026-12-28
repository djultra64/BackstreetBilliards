// Backstreet Billiards PC port by djultra64.
#include "shot_info.hpp"

#include "mod_plugins.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>

namespace billiards::native {
namespace {

// CAROM2.EXE, SLUS-00659.
constexpr std::uint32_t kNumbers = 0x800E1BDCu;         // s16, tested by the ball renderer 0x8007B98C
constexpr std::uint32_t kContactX = 0x800E1CA8u, kContactY = 0x800E1CACu; // Y points down
constexpr std::uint32_t kAngle = 0x800E1BC0u;           // 4096 per turn, negative is raised
constexpr std::uint32_t kBallRadius = 0x800E1AB8u;
constexpr std::uint32_t kPad = 0x800E1A44u, kHeld = 0x80172138u;
constexpr std::uint32_t kSprites = 0x800C4128u, kTextures = 0x800E1DB8u;
constexpr int kSquare = 0x80, kCircle = 0x20;
constexpr int kPanelSprite = 33, kDotSprite = 50, kDigitSprite = 95; // drawn by 0x80060A68
constexpr int kTensX = 0, kUnitsX = 16, kTenthsX = 40;  // offsets of the digits

int read32(std::uint32_t address) { return static_cast<std::int32_t>(psx_mod_read_word(address)); }
int read16(std::uint32_t address) { return static_cast<std::int16_t>(psx_mod_read_half(address)); }
bool inRam(std::uint32_t address) { return address >= 0x80010000u && address < 0x801FFF00u; }

bool same(const LayerRect& a, const LayerRect& b) {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

// A sprite with a single part, as 0x80024A48 draws it at (-256, -120).
struct Sprite {
    bool valid = false;
    LayerRect area, uv;
    int tpage = 0, clut = 0;
};

Sprite readSprite(int id) {
    const auto list = psx_mod_read_word(kSprites), textures = psx_mod_read_word(kTextures);
    if (!inRam(list) || !inRam(textures))
        return {};
    const auto part = psx_mod_read_word(list + std::uint32_t(id) * 8u);
    if (!inRam(part) || read32(list + std::uint32_t(id) * 8u + 4u) != 1)
        return {};
    const auto texture = textures + psx_mod_read_half(part) * 32u;
    if (!inRam(texture))
        return {};
    const int depth = std::min(psx_mod_read_half(texture + 28) & 3, 2);
    const int x = read16(part + 2), y = read16(part + 4), w = read16(part + 6), h = read16(part + 8);
    const int u = ((psx_mod_read_half(texture + 16) & 63) << 2 >> depth) + read16(part + 10);
    const int v = (psx_mod_read_half(texture + 18) & 255) + read16(part + 12);
    return {w > 0 && h > 0 && u + w <= 256, {x, y, x + w - 1, y + h - 1}, {u, v, u + w - 1, v + h - 1},
            (psx_mod_read_half(texture + 24) & 0x1F) | depth << 7,
            psx_mod_read_half(texture + 4) >> 4 | psx_mod_read_half(texture + 6) << 6};
}

LayerRect moved(LayerRect rect, int x, int y) {
    return {rect.left + x, rect.top + y, rect.right + x, rect.bottom + y};
}

class Panel {
public:
    explicit Panel(const Layers& layers) : items_(layers.foreground) {}

    bool read(ShotInfo& out);
    void hide(std::vector<bool>& hidden) const {
        for (std::size_t i = 0; i < count_; ++i)
            hidden[used_[i]] = true;
    }

private:
    static LayerRect areaOf(const LayerPrimitive& first, const LayerPrimitive& second) {
        const auto &a = first.vertices[0], &b = second.vertices[2];
        return {int(a.x), int(a.y), int(b.x) - 1, int(b.y) - 1};
    }

    // Index of the first of the sprite's two triangles, or items_.size().
    template <typename Accept> std::size_t find(const Sprite& sprite, Accept accept) const {
        for (std::size_t i = 0; sprite.valid && i + 1 < items_.size(); ++i) {
            const auto &a = items_[i], &b = items_[i + 1];
            if (a.material.textured && a.source == b.source && a.role == LayerRole::Hud &&
                a.topology == LayerTopology::Triangle && b.topology == LayerTopology::Triangle &&
                (a.material.tpage & 0x19F) == sprite.tpage && a.material.clut == sprite.clut &&
                same(a.material.uvLimits, sprite.uv) && accept(areaOf(a, b)))
                return i;
        }
        return items_.size();
    }

    bool use(std::size_t index, std::size_t count) {
        if (index >= items_.size())
            return false;
        for (std::size_t i = 0; i < count; ++i)
            used_[count_++] = index + i;
        return true;
    }

    // The digit drawn at this offset, or -1.
    int digit(int x, LayerRect& area) {
        for (int n = 0; n < 10; ++n) {
            const auto sprite = readSprite(kDigitSprite + n);
            const auto place = moved(sprite.area, x, 0);
            if (use(find(sprite, [&](const LayerRect& at) { return same(at, place); }), 2)) {
                area = area.right < area.left ? place
                    : LayerRect{std::min(area.left, place.left), place.top,
                                std::max(area.right, place.right), place.bottom};
                return n;
            }
        }
        return -1;
    }

    bool pointer(ShotInfo& out);

    const std::vector<LayerPrimitive>& items_;
    std::array<std::size_t, 11> used_{};                // panel, dot, three digits, arrowhead
    std::size_t count_ = 0;
};

// 0x8006091C: a flat red triangle, on ellipses of 40x26 (base) and 32x20 (tip).
bool Panel::pointer(ShotInfo& out) {
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const auto& item = items_[i];
        const auto& red = item.vertices[0].rgb;
        if (item.material.textured || item.material.gouraud || item.role != LayerRole::Hud ||
            item.topology != LayerTopology::Triangle || red[0] != 255 || red[1] || red[2] ||
            (i + 1 < items_.size() && items_[i + 1].source == item.source) ||
            (i && items_[i - 1].source == item.source))
            continue;
        const bool near = std::all_of(item.vertices.begin(), item.vertices.end(), [&](const LayerVertex& v) {
            return std::abs(v.x - out.ball.x) <= 41 && std::abs(v.y - out.ball.y) <= 27;
        });
        if (!near)
            continue;
        for (std::size_t v = 0; v < 3; ++v)
            out.pointer[v] = {item.vertices[v].x, item.vertices[v].y};
        return use(i, 1);
    }
    return false;
}

bool Panel::read(ShotInfo& out) {
    const auto art = readSprite(kPanelSprite), dot = readSprite(kDotSprite);
    if (!use(find(art, [&](const LayerRect& at) { return same(at, art.area); }), 2))
        return false;
    out.panel = art.area;
    // The dot moves (832, 512) / 32 pixels per radius, which is the drawn ball.
    out.ball = {64, 192};
    out.ballRadius = {26, 16};

    LayerRect place;
    if (!use(find(dot, [&](const LayerRect& at) {
            place = at;
            return at.left >= art.area.left && at.right <= art.area.right &&
                   at.top >= art.area.top && at.bottom <= art.area.bottom;
        }), 2))
        return false;
    out.contact = {float(place.left + place.right + 1) * 0.5f, float(place.top + place.bottom + 1) * 0.5f};

    const int tens = digit(kTensX, out.number);         // missing below ten degrees
    const int units = digit(kUnitsX, out.number), tenths = digit(kTenthsX, out.number);
    if (units < 0 || tenths < 0 || !pointer(out))
        return false;
    out.angleTenths = std::max(tens, 0) * 100 + units * 10 + tenths;
    return true;
}

} // namespace

void readShotInfo(const Layers& layers, ShotInfo& out, std::vector<bool>& hidden) {
    out = {};
    out.numbers = read16(kNumbers) != 0;

    const int radius = read32(kBallRadius);
    if (radius > 0) {
        out.spinX = float(read32(kContactX)) / float(radius);
        out.spinY = float(-read32(kContactY)) / float(radius);
    }
    const int angle = read32(kAngle);
    out.angle = float(-angle) * (360.0f / 4096.0f);
    out.angleTenths = std::abs(angle) * 3600 / 4096;

    Panel panel(layers);
    ShotInfo shown = out;
    if (!panel.read(shown))
        return;
    out = shown;
    out.adjusting = true;
    const int held = psx_mod_read_half(kHeld + std::uint32_t(read32(kPad) & 1) * 2u);
    out.movingPoint = held & kSquare;
    out.movingAngle = !out.movingPoint && (held & kCircle);
    if (hidden.size() < layers.foreground.size())
        hidden.resize(layers.foreground.size());
    panel.hide(hidden);
}

} // namespace billiards::native
