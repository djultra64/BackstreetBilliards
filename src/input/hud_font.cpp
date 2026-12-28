// Backstreet Billiards PC port by djultra64.
#include "hud_font.hpp"
#include "font_data.hpp"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>

namespace billiards::hud {
namespace {
struct Type {
    ImFont* font = nullptr;
    float cap = 1;
    float top = 0;
    void set(ImFont* f) {
        font = f;
        const ImFontGlyph* glyph = f->FindGlyph('H');
        top = glyph->Y0;
        cap = std::max(1.f,glyph->Y1-glyph->Y0);
    }
    float pixels(float height) const { return font->FontSize * height / cap; }
};
std::array<Type,static_cast<int>(Face::Count)> types;
Type& type(Face face) { return types[static_cast<int>(face)]; }
} // namespace

void build(ImFontAtlas& atlas, float pixels) {
    // Keep the largest cut to the heading alphabet. Lowercase, numbers,
    // punctuation and the copyright symbol are in the smaller cuts.
    static constexpr ImWchar headings[] = {' ', 'Z', 0};
    static constexpr ImWchar english[] = {' ', '~', 0xA9, 0xA9, 0};
    auto add = [&](data::Font source, float factor, const ImWchar* range = nullptr) {
        ImFontConfig config;
        config.FontDataOwnedByAtlas = false;
        if (pixels*factor >= 60) config.OversampleH = 1;
        return atlas.AddFontFromMemoryTTF(const_cast<unsigned char*>(source.data()),
                                          int(source.size()),pixels*factor,&config,range);
    };
    // Track and server names: Latin-1, Latin Extended-A and typographic punctuation.
    static constexpr ImWchar latin[] = {0x20, 0x17F, 0x2013, 0x2026, 0x20AC, 0x20AC, 0};
    auto* body = add(data::lato,1.f);
    const std::array<ImFont*,types.size()> loaded{
        add(data::latoBold,1.85f,latin),
        add(data::bree,2.7f,latin),
        add(data::stix,7.25f,headings),
        add(data::liberation,3.15f,english),
        add(data::risque,3.8f,english),
        add(data::stix,3.25f,english),
        add(data::amarante,2.9f,headings)
    };
    atlas.Build();
    for (size_t i=0; i<types.size(); ++i) types[i].set(loaded[i] ? loaded[i] : body);
}

void letter(ImDrawList& list, Face face, ImWchar ch, ImVec2 min, ImVec2 max, ImU32 color) {
    auto* font = type(face).font;
    if (!font || !(color & IM_COL32_A_MASK) || max.x<=min.x || max.y<=min.y) return;
    const auto* glyph = font->FindGlyph(ch);
    if (!glyph || !glyph->Visible) return;
    list.AddImage(font->ContainerAtlas->TexID,min,max,
                  {glyph->U0,glyph->V0},{glyph->U1,glyph->V1},color);
}

float measure(const char* utf8, float height, Face face) {
    const Type& t = type(face);
    if (!t.font || !utf8 || height <= 0) return 0;
    return t.font->CalcTextSizeA(t.pixels(height),FLT_MAX,0,utf8).x;
}

std::string elide(const std::string& text, float height, float maxWidth, Face face) {
    const Type& t = type(face);
    if (!t.font || height<=0 || maxWidth<=0) return {};
    if (measure(text.c_str(),height,face)<=maxWidth) return text;
    const float available = maxWidth-measure("...",height,face);
    if (available<=0) return {};
    // ImFont stops on the first UTF-8 code point that does not fit.
    const char* end = nullptr;
    t.font->CalcTextSizeA(t.pixels(height),available,0,text.c_str(),nullptr,&end);
    return std::string(text.c_str(),end)+"...";
}

void draw(ImDrawList& list, ImVec2 origin, const char* utf8, float height, ImU32 color,
          bool shadow, Face face, float stretch) {
    const Type& t = type(face);
    if (!t.font || !utf8 || !*utf8 || height <= 0) return;
    const float px = t.pixels(height);
    const ImVec2 at{std::round(origin.x),std::round(origin.y-t.top*height/t.cap)};
    const auto start = list.VtxBuffer.Size;
    if (shadow) {
        const float dy = std::max(1.f,std::round(height*0.09f));
        const int alpha = int((color >> IM_COL32_A_SHIFT) & 255) * 3/4;
        list.AddText(t.font,px,{at.x,at.y+dy},IM_COL32(5,9,12,alpha),utf8);
    }
    list.AddText(t.font,px,at,color,utf8);
    if (stretch!=1.f) {
        for (int i=start; i<list.VtxBuffer.Size; ++i) {
            auto& x = list.VtxBuffer[i].pos.x;
            x = at.x + (x-at.x)*stretch;
        }
    }
}
} // namespace billiards::hud
