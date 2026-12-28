// Backstreet Billiards PC port by djultra64.
#include "hud_font.hpp"
#include "bb_hud_font.h"

#include <SDL3/SDL_stdinc.h>

#include <algorithm>
#include <cfloat>
#include <iterator>

namespace billiards::hud {
namespace {

// Each cell has a one-texel keyline and another transparent texel to keep
// bilinear sampling inside the cell. Pack ink and keylines in the same atlas.
constexpr int kColumns = 12;
constexpr int kRows = (std::size(letters) + kColumns - 1) / kColumns;
constexpr int kPitch = kWidth + 4;
constexpr int kStride = kHeight + 4;
int atlasSlot = -1;

const Letter* findLetter(Uint32 code) {
    if (code == 0x2212) code = '-';
    const auto it = std::lower_bound(std::begin(letters), std::end(letters), code,
        [](const Letter& glyph, Uint32 key) { return glyph.code < key; });
    return it != std::end(letters) && it->code == code ? it : nullptr;
}

float layout(ImDrawList* list, ImVec2 pos, const char* text, float capHeight,
             ImU32 color, bool edge) {
    if (!text || capHeight <= 0) return 0;
    const float sy = capHeight / kCapHeight;
    const float sx = sy * kPixelAspect;
    ImFontAtlas* atlas = list ? ImGui::GetIO().Fonts : nullptr;
    const auto* region = atlas && atlasSlot >= 0 ? atlas->GetCustomRectByIndex(atlasSlot) : nullptr;
    const float y = pos.y - (kCapTop + 1) * sy;
    float pen = 0;
    while (*text) {
        const char* start = text;
        const Uint32 code = SDL_StepUTF8(&text, nullptr);
        if (code == ' ') {
            pen += kSpaceAdvance * sx;
            continue;
        }
        const Letter* glyph = findLetter(code);
        if (!glyph) {
            // SDL can name a remapped key with a symbol outside the disc alphabet.
            ImFont* font = ImGui::GetFont();
            const float size = capHeight * 1.55f;
            const float offset = edge ? sy * 0.65f : 0;
            if (list)
                list->AddText(font, size, {pos.x + pen + offset, pos.y - 0.24f * capHeight + offset},
                              color, start, text);
            pen += font->CalcTextSizeA(size, FLT_MAX, 0, start, text).x;
            continue;
        }
        if (region && region->IsPacked()) {
            const int id = int(glyph - letters);
            const float u = region->X + (id % kColumns) * kPitch + 1.f;
            const float v = region->Y + (id / kColumns + (edge ? kRows : 0)) * kStride + 1.f;
            const float x = pos.x + pen - sx;
            const auto uv = atlas->TexUvScale;
            list->AddImage(atlas->TexID, {x, y}, {x + (kWidth + 2) * sx, y + (kHeight + 2) * sy},
                           {u * uv.x, v * uv.y}, {(u + kWidth + 2) * uv.x, (v + kHeight + 2) * uv.y}, color);
        }
        pen += glyph->advance * sx;
    }
    return pen;
}

} // namespace

void install(ImFontAtlas& atlas) {
    atlasSlot = atlas.AddCustomRectRegular(kColumns * kPitch, 2 * kRows * kStride);
    unsigned char* texels = nullptr;
    int width = 0, height = 0;
    atlas.GetTexDataAsAlpha8(&texels, &width, &height);
    const auto* region = atlas.GetCustomRectByIndex(atlasSlot);
    if (!texels || !region->IsPacked()) return;
    for (int i = 0; i < int(std::size(letters)); ++i) {
        const auto& glyph = letters[i];
        const int left = region->X + i % kColumns * kPitch + 2;
        const int top = region->Y + i / kColumns * kStride + 2;
        for (int y = 0; y < kHeight; ++y) {
            for (int x = 0; x < kWidth; ++x) {
                const auto ink = glyph.ink[y * kWidth + x];
                if (!ink) continue;
                auto* pixel = texels + (top + y) * width + left + x;
                *pixel = ink;
                auto* border = pixel + kRows * kStride * width;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        border[dy * width + dx] = 255;
            }
        }
    }
}

float measure(const char* text, float height) {
    return layout(nullptr, {}, text, height, 0, false);
}

void draw(ImDrawList& list, ImVec2 origin, const char* text, float height, ImU32 color,
          bool outline) {
    // Draw all edges first. A neighbouring letter may share the same black texel.
    if (outline) layout(&list, origin, text, height, color & IM_COL32_A_MASK, true);
    layout(&list, origin, text, height, color, false);
}

} // namespace billiards::hud
