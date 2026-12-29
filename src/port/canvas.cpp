// Backstreet Billiards PC port by djultra64.
#include "canvas.hpp"

namespace billiards::port::ui {
float Canvas::key(float x,float y,const Glyph& glyph,PadStyle style,float h) const {
    const float width = keyWidth(glyph,h);
    const float cx = x+width/2, r = h*0.215f, s = h*0.083f;
    const auto shape = glyph.shape;
    if (directionKey(glyph)) {
        const auto cross = [&](float inset,ImU32 tint) {
            const float a = h*0.20f-inset, b = h*0.5f-inset;
            rect(cx-b,y-a,2*b,2*a,tint,h*.07f);
            rect(cx-a,y-b,2*a,2*b,tint,h*.07f);
        };
        cross(0,opacity(ivory,.8f));
        cross(.043f*h,ink);
        const int dx = int(glyph.label=="D-pad Right") - int(glyph.label=="D-pad Left");
        const int dy = int(glyph.label=="D-pad Down") - int(glyph.label=="D-pad Up");
        const auto tip = [&](float u,float v) { return p(cx+h*(dx*u-dy*v),y+h*(dy*u+dx*v)); };
        d.AddTriangleFilled(tip(.42f,0),tip(.14f,.14f),tip(.14f,-.14f),ivory);
        return width;
    }
    const bool letter = faceLetter(glyph);
    const bool keyboard = shape==GlyphShape::Key;
    const bool xbox = style==PadStyle::Xbox || style==PadStyle::Xbox360;
    const bool printed = shape==GlyphShape::Unbound || keyboard || shape==GlyphShape::Button;
    const bool round = !printed || letter;
    const float corner = h*(round ? 0.5f : 0.20f);
    const bool light = keyboard || (letter && !xbox);
    rect(x,y-h*0.5f+1.5f,width,h,IM_COL32(0,0,0,100),corner);
    rect(x,y-h*0.5f,width,h,light ? ivory : ink,corner);
    outline(x,y-h*0.5f,width,h,light ? edge : opacity(ivory,0.7f),corner,1.15f);
    const bool classic = style==PadStyle::PS3 || style==PadStyle::PS4;
    switch (shape) {
    case GlyphShape::Cross: {
        const auto tint = classic ? IM_COL32(126,180,255,255) : ivory;
        line(cx-r,y-r,cx+r,y+r,tint,s); line(cx+r,y-r,cx-r,y+r,tint,s); break;
    }
    case GlyphShape::Circle:
        d.AddCircle(p(cx,y),r*1.18f*scale,classic ? IM_COL32(255,122,118,255) : ivory,0,s*scale);
        break;
    case GlyphShape::Square:
        outline(cx-r,y-r,r*2,r*2,classic ? IM_COL32(255,158,212,255) : ivory,0,s); break;
    case GlyphShape::Triangle:
        d.AddTriangle(p(cx,y-r*1.28f),p(cx+r*1.22f,y+r),p(cx-r*1.22f,y+r),classic ? sea : ivory,s*scale);
        break;
    default: {
        ImU32 colour = light ? ink : ivory;
        if (letter && xbox) {
            if (glyph.label=="A") colour = IM_COL32(153,230,91,255);
            if (glyph.label=="B") colour = IM_COL32(255,116,110,255);
            if (glyph.label=="X") colour = IM_COL32(97,188,255,255);
            if (glyph.label=="Y") colour = IM_COL32(255,216,96,255);
        }
        text(cx,y,input::bindingLabel(glyph),h*(letter ? 0.52f : 0.44f),colour,0.5f,Face::Text,width-5);
        break;
    }
    }
    return width;
}

void Canvas::sphere(float x,float y,int number,float radius) const {
    constexpr ImU32 colours[] = {ivory,IM_COL32(249,185,44,255),IM_COL32(46,100,213,255),
        IM_COL32(228,58,47,255),IM_COL32(128,60,170,255),IM_COL32(247,126,43,255),
        IM_COL32(9,137,87,255),IM_COL32(150,52,43,255),IM_COL32(34,35,42,255)};
    const int n = std::clamp(number,0,15);
    const auto paint = colours[n>8 ? n-8 : n];
    dot(x,y+1.4f,radius+1,IM_COL32(0,0,0,150));
    dot(x,y,radius,n>8 ? ivory : paint);
    if (n>8) {
        d.PushClipRect(p(x-radius,y-radius*0.56f),p(x+radius,y+radius*0.56f),true);
        dot(x,y,radius,paint);
        d.PopClipRect();
    }
    for (int i=0; i<5; ++i)
        d.AddCircle(p(x,y-radius*0.035f),radius*scale*(0.94f-i*0.066f),IM_COL32(35,20,5,22-i*4),0,radius*scale*0.085f);
    if (n) {
        dot(x,y,radius*0.61f,ivory);
        text(x,y,std::to_string(n).c_str(),radius*0.72f,ink,0.5f,Face::Text,radius);
    }
    dot(x-radius*0.38f,y-radius*0.56f,radius*0.15f,IM_COL32(255,255,255,190));
}
const Glyph& button(const Binding& frame,input::Action action) {
    return frame.bound[static_cast<std::size_t>(action)];
}

float prompt(const Canvas& c,const Binding& device,float x,float y,const Glyph& key,
             const char* text,bool right,float cap) {
    const float w = c.keyWidth(key,cap*1.85f)+9+c.width(text,cap);
    if (right) x -= w;
    x += c.key(x,y,key,device.style,cap*1.85f)+9;
    c.text(x,y,text,cap,ivory,0,Face::Text,0,true);
    return w;
}

} // namespace billiards::port::ui
