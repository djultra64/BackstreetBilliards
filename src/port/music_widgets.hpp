// Backstreet Billiards PC port by djultra64.
#pragma once

#include "canvas.hpp"

#include <initializer_list>
#include <optional>
#include <string>

// Pieces shared by the tabs of Music Select.
namespace billiards::port {

constexpr ImU32 musicWhite = IM_COL32_WHITE;
constexpr ImU32 musicGrey = IM_COL32(183,180,176,255);
constexpr ImU32 musicAmber = IM_COL32(255,200,119,255);
constexpr ImU32 musicRed = IM_COL32(224,23,20,255);
constexpr ImU32 musicBlack = IM_COL32(0,0,0,255);

struct Pointer {
    float x, y;
    bool moved, pressed, active;
    Pointer(const ui::Canvas& c,bool enabled);
    bool hit(float u,float v,float w,float h) const {
        return active && x>=u && y>=v && x<u+w && y<v+h;
    }
    bool click(float u,float v,float w,float h) const { return pressed && hit(u,v,w,h); }
};

// One frame of the screen: the canvas, the active glyphs and the columns.
struct MusicLayout {
    ui::Canvas c;
    ui::Binding keys;
    Pointer mouse;
    double now;
    // The list column runs from begin to end; the meters are centred on deck.
    float margin, deck, begin, end, mid, span;
};

struct Hint {
    input::Action action;
    const char* label;
    bool enabled = true;
};

void scratch(const ui::Canvas& c,float x,float y,float w);
void icon(const ui::Canvas& c,float x,float y,bool folder,bool playing,ImU32 tint);
void gradient(const ui::Canvas& c,float x,float y,float w,float height,ImU32 a,ImU32 b);
// A focused name scrolls at reading speed; a negative time only elides it.
void scrolling(const ui::Canvas& c,float x,float y,float width,const std::string& str,
               float cap,ImU32 colour,double seconds,bool center=false,
               ui::Face face=ui::Face::Text);
// A row of button prompts centred on cx. Returns the one that was clicked, or Count.
input::Action hints(const ui::Canvas& c,const ui::Binding& keys,const Pointer& mouse,
                    float cx,float y,float maxWidth,float cap,float gap,
                    std::initializer_list<Hint> items);
// Select and Back, small, in the bottom right corner of every selection menu.
input::Action menuHints(const ui::Canvas& c,const ui::Binding& keys,const Pointer& mouse);
// The volume row under the meters. Returns the value the pointer asked for.
std::optional<int> volumeBar(const MusicLayout& view,int volume,bool muted);

} // namespace billiards::port
