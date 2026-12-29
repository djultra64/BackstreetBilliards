// Backstreet Billiards PC port by djultra64.
#include "language.hpp"
#include "music_widgets.hpp"
#include "frontend_hud.hpp"

#include <algorithm>
#include <cmath>

namespace billiards::port {
using i18n::tr;
using namespace ui;
using A = input::Action;

Pointer::Pointer(const Canvas& c,bool enabled) {
    const auto& io = ImGui::GetIO();
    x = (io.MousePos.x-c.x0)/c.scale;
    y = (io.MousePos.y-c.y0)/c.scale;
    pressed = ImGui::IsMouseClicked(0);
    moved = std::abs(io.MouseDelta.x)+std::abs(io.MouseDelta.y)>0.1f;
    active = enabled;
}

void scratch(const Canvas& c,float x,float y,float w) {
    c.shade(x,y-4,w,5,opacity(musicRed,0),opacity(musicRed,0.75f));
    c.shade(x,y+1,w,4,opacity(musicRed,0.75f),opacity(musicRed,0));
    c.line(x+1,y+1,x+w-3,y,musicRed,2.4f);
    // A second dry-brush edge, like the selection stroke in MODE SELECT.
    for (int i=0; i<21; ++i) {
        const float left = x+w*i/21;
        const float h = 1.f+float(i*31%5);
        c.line(left,y+h-3,left+w/21,y+h-3,IM_COL32(245,20,19,70+(17*i)%100),1.4f);
    }
}

void icon(const Canvas& c,float x,float y,bool folder,bool playing,ImU32 tint) {
    if (playing) {
        c.d.AddTriangleFilled(c.p(x-7,y-10),c.p(x+10,y),c.p(x-7,y+10),musicAmber);
    } else if (folder) {
        c.rect(x-12,y-8,10,6,tint,1.4f);
        c.outline(x-12,y-5,25,15,tint,1.2f,2.4f);
        c.line(x-10,y-1,x+10,y-1,tint,1.6f);
    } else {
        c.line(x-4,y+6,x-4,y-8,tint,2.1f);
        c.line(x+10,y+3,x+10,y-11,tint,2.1f);
        c.line(x-4,y-7,x+10,y-10,tint,4.5f);
        c.dot(x-7,y+6,4.2f,tint);
        c.dot(x+7,y+3,4.2f,tint);
    }
}

void gradient(const Canvas& c,float x,float y,float w,float height,ImU32 a,ImU32 b) {
    c.d.AddRectFilledMultiColor(c.p(x,y),c.p(x+w,y+height),a,b,b,a);
}

// Short names are never scaled down and both ends remain still long enough
// to read without a tooltip.
void scrolling(const Canvas& c,float x,float y,float width,const std::string& str,
               float cap,ImU32 colour,double seconds,bool center,Face face) {
    if (str.empty() || width<=1) return;
    if (seconds<0) {
        auto elided = hud::elide(str,cap*c.scale,width*c.scale,face);
        c.text(x,y,elided.c_str(),cap,colour,0,face,0,true);
        return;
    }
    const float excess = c.width(str.c_str(),cap,face)-width;
    float offset = center && excess<0 ? excess/2 : 0;
    if (seconds>1.1 && excess>0) {
        const double span = 1.1+excess/54.f;
        offset = std::clamp(float(span-std::abs(std::fmod(seconds,2*span)-span)-1.1)*54.f,0.f,excess);
    }
    c.d.PushClipRect(c.p(x,y-cap),c.p(x+width,y+cap),true);
    c.text(x-offset,y,str.c_str(),cap,colour,0,face,0,true);
    c.d.PopClipRect();
}

float hintsWidth(const Canvas& c,const Binding& keys,float cap,float gap,
                 std::initializer_list<Hint> items) {
    float width = 0;
    for (const auto& item : items) {
        if (!item.label) continue;
        if (width) width += gap;
        width += c.keyWidth(button(keys,item.action),cap*1.95f)+10+c.width(item.label,cap);
    }
    return width;
}

// Keep the entire key and its label clickable, including the shoulder prompts.
// Measure the active physical binding before centring the group.
A hints(const Canvas& c,const Binding& keys,const Pointer& mouse,float cx,float y,
        float maxWidth,float cap,float gap,std::initializer_list<Hint> items) {
    const float width = hintsWidth(c,keys,cap,gap,items);
    const float factor = std::min(1.f,maxWidth/std::max(1.f,width));
    float x = cx-width*factor/2;
    for (const auto& item : items) {
        if (!item.label) continue;
        const auto& key = button(keys,item.action);
        const float h = cap*1.95f*factor;
        const float w = c.keyWidth(key,h)+10*factor+c.width(item.label,cap*factor);
        const bool hover = mouse.hit(x-6,y-h*.68f,w+12,h*1.36f) && item.enabled;
        const auto start = c.d.VtxBuffer.Size;
        const float right = x+c.key(x,y,key,keys.style,h);
        c.text(right+10*factor,y,item.label,cap*factor,hover ? musicAmber : musicWhite,0,
               Face::Text,0,true);
        if (!item.enabled) {
            for (int i=start; i<c.d.VtxBuffer.Size; ++i)
                c.d.VtxBuffer[i].col = opacity(c.d.VtxBuffer[i].col,0.43f);
        }
        if (hover && mouse.pressed) return item.action;
        x += w+gap*factor;
    }
    return A::Count;
}

A menuHints(const Canvas& c,const Binding& keys,const Pointer& mouse) {
    constexpr float cap = 15, gap = 26;
    const std::initializer_list<Hint> items{{A::Confirm,tr("Select")},{A::Cancel,tr("Back")}};
    const float width = hintsWidth(c,keys,cap,gap,items);
    return hints(c,keys,mouse,c.w-32-width/2,667,width,cap,gap,items);
}

// Volume uses the remapped horizontal actions, not hard-wired pad keys.
std::optional<int> volumeBar(const MusicLayout& view,int volume,bool muted) {
    const auto& [c,keys,mouse,now,margin,deck,begin,end,mid,span] = view;
    std::optional<int> wanted;
    const auto& quieter = button(keys,A::Left);
    const auto& louder = button(keys,A::Right);
    const float vh = 32*std::min(1.f,230.f/(c.keyWidth(quieter,32)+c.keyWidth(louder,32)));
    const float l = c.keyWidth(quieter,vh), r = c.keyWidth(louder,vh);
    const float bar = 296-l-r;
    const float start = deck-231;
    c.key(start,464,quieter,keys.style,vh);
    c.key(deck+231-r,464,louder,keys.style,vh);
    c.text(start+l+11,464,muted ? tr("Muted") : tr("Volume"),14,musicWhite,0,Face::Text,81,true);
    const float bx = start+l+90;
    const ImU32 lit = muted ? musicGrey : musicAmber;
    for (int i=0; i<20; ++i)
        c.rect(bx+i*bar/20,457,bar/20-1.7f,14,i*5<volume ? lit : IM_COL32(80,75,71,255),1);
    const auto percent = std::to_string(volume)+"%";
    c.text(deck+222-r,464,percent.c_str(),15,musicWhite,1,Face::Menu,56,true);
    if (mouse.hit(bx-1,445,bar+2,39) && ImGui::IsMouseDown(0))
        wanted = int(std::round((mouse.x-bx)*20/bar))*5;
    if (mouse.click(start-6,445,l+12,39)) wanted = volume-5;
    if (mouse.click(deck+225-r,445,r+12,39)) wanted = volume+5;
    return wanted;
}

} // namespace billiards::port
