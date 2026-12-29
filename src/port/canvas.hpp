// Backstreet Billiards PC port by djultra64.
#pragma once

#include "input/hud_font.hpp"
#include "input/input_detail.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>

namespace billiards::port::ui {
using hud::Face;
using input::Glyph;
using input::GlyphShape;
using input::detail::PadStyle;

constexpr auto ivory = IM_COL32(255,246,222,255);
constexpr auto gold = IM_COL32(245,201,118,255);
constexpr auto muted = IM_COL32(173,192,190,255);
constexpr auto ink = IM_COL32(8,22,28,255);
constexpr auto night = IM_COL32(7,21,27,233);
constexpr auto edge = IM_COL32(229,196,129,134);
constexpr auto sea = IM_COL32(108,226,203,255);

inline ImU32 opacity(ImU32 colour, float a) {
    const auto alpha = (colour >> IM_COL32_A_SHIFT) & 255u;
    return (colour & ~IM_COL32_A_MASK) | (ImU32(alpha*std::clamp(a,0.f,1.f)) << IM_COL32_A_SHIFT);
}

inline bool directionKey(const Glyph& glyph) {
    return glyph.shape==GlyphShape::Button && glyph.label.starts_with("D-pad ");
}

inline bool faceLetter(const Glyph& glyph) {
    return glyph.shape==GlyphShape::Button && glyph.label.size()==1 &&
           std::string_view("ABXY").find(glyph.label[0])!=std::string_view::npos;
}

// Scale in the actual game viewport. Coordinates use a height of 720 and the
// corresponding physical width, including the edges of an ultrawide table.
struct Canvas {
    ImDrawList& d;
    float scale, x0, y0, w;
    Canvas(ImDrawList& draw, ImVec2 size, float aspect)
        : d(draw), scale(std::min(size.y,size.x/aspect)/720.f),
          x0((size.x-720*scale*aspect)*0.5f), y0((size.y-720*scale)*0.5f), w(720*aspect) {}
    ImVec2 p(float x,float y) const { return {x0+x*scale,y0+y*scale}; }
    void rect(float x,float y,float width,float height,ImU32 color,float r=0) const {
        if (width>0 && height>0) d.AddRectFilled(p(x,y),p(x+width,y+height),color,r*scale);
    }
    void outline(float x,float y,float width,float height,ImU32 c,float r=0,float line=1) const {
        d.AddRect(p(x,y),p(x+width,y+height),c,r*scale,0,std::max(1.f,line*scale));
    }
    void line(float x,float y,float u,float v,ImU32 c,float width=1) const {
        d.AddLine(p(x,y),p(u,v),c,std::max(1.f,width*scale));
    }
    void dot(float x,float y,float rad,ImU32 c) const {
        d.AddCircleFilled(p(x,y),rad*scale,c);
    }
    void diamond(float x,float y,float r,ImU32 color) const {
        d.AddQuadFilled(p(x,y-r),p(x+r,y),p(x,y+r),p(x-r,y),color);
    }
    void shade(float x,float y,float width,float height,ImU32 top,ImU32 bottom) const {
        d.AddRectFilledMultiColor(p(x,y),p(x+width,y+height),top,top,bottom,bottom);
    }
    float width(const char* str,float cap,Face face=Face::Text) const {
        return hud::measure(str,cap*scale,face)/scale;
    }
    // Anchor at the centre of a capital, with horizontal alignment 0..1.
    void text(float x,float y,const char* str,float cap,ImU32 c,float anchor=0,
              Face face=Face::Text,float maxWidth=0,bool shadow=false) const {
        if (!str || !*str) return;
        const float len = width(str,cap,face);
        const float k = maxWidth>0 && len>maxWidth ? maxWidth/len : 1;
        hud::draw(d,p(x-len*anchor*k,y-cap*k*0.5f),str,cap*scale*k,c,shadow,face);
    }
    float keyWidth(const Glyph& key,float h) const {
        if (directionKey(key) || faceLetter(key) || key.shape==GlyphShape::Square || key.shape==GlyphShape::Circle ||
            key.shape==GlyphShape::Triangle || key.shape==GlyphShape::Cross) return h;
        return std::max(h,width(input::bindingLabel(key),0.44f*h)+0.55f*h);
    }
    float key(float x,float y,const Glyph& glyph,PadStyle style,float h=25) const;
    void sphere(float x,float y,int number,float radius) const;
};

using Binding = input::detail::GameplayFrame;
const Glyph& button(const Binding& frame,input::Action action);
float prompt(const Canvas& c,const Binding& device,float x,float y,const Glyph& key,
             const char* text,bool right=false,float cap=14);
} // namespace billiards::port::ui
