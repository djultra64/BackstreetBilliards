// Backstreet Billiards PC port by djultra64.
#include "interface.hpp"

#include <algorithm>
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
} // namespace

void readTableUI(Layers& layers, const Gauge& gauge, TableUI& ui) {
    ui.labels.items.clear();
    ui.dialogs = {};
    ui.power = gauge.visible && layers.powerGlyph.present;
    auto& items = layers.foreground;
    std::vector<bool> hidden(items.size(),false);
    readHudLabels(layers,ui.labels,hidden);
    readDialogs(layers,ui.dialogs,hidden);
    readShotInfo(layers,ui.shot,hidden);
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
