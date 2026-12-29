// Backstreet Billiards PC port by djultra64.
#pragma once

#include "canvas.hpp"
#include "language.hpp"
#include "native/interface.hpp"

#include <cstdio>
#include <string_view>
#include <utility>
#include <vector>

namespace billiards::port {

// Lays out one translated lesson, with the player's own buttons where it says
// {confirm}, {zoomin} and so on. The lines are centred on "middle".
inline void drawLesson(const ui::Canvas& c,std::string_view text,float x,float middle,float width) {
    using A = input::Action;
    constexpr std::pair<std::string_view,A> tokens[]{
        {"{up}",A::Up}, {"{down}",A::Down}, {"{left}",A::Left}, {"{right}",A::Right},
        {"{confirm}",A::Confirm}, {"{cancel}",A::Cancel}, {"{angle}",A::CueAngle},
        {"{contact}",A::CueContact}, {"{zoomin}",A::ZoomIn}, {"{zoomout}",A::ZoomOut}};
    constexpr float cap = 20, key = 34, leading = 42, gap = 3;
    const auto keys = input::detail::menuSnapshot();
    struct Piece {
        std::string text;
        const ui::Glyph* glyph;
        float x;
        int line;
    };
    std::vector<Piece> pieces;
    const float space = c.width(" ",cap);
    float pen = 0;
    int line = 0;
    while (!text.empty()) {
        auto word = text.substr(0,text.find(' '));
        text.remove_prefix(std::min(text.size(),word.size()+1));
        const auto first = pieces.size();
        float length = 0;
        while (!word.empty()) {
            const ui::Glyph* glyph = nullptr;
            auto size = std::min(word.size(),word.find('{',1));
            for (const auto& [token,action] : tokens) {
                if (!word.starts_with(token)) continue;
                glyph = &ui::button(keys,action);
                size = token.size();
            }
            Piece piece{std::string(word.substr(0,size)),glyph,length,0};
            word.remove_prefix(size);
            length += glyph ? c.keyWidth(*glyph,key) : c.width(piece.text.c_str(),cap);
            if (!word.empty()) length += gap;
            pieces.push_back(std::move(piece));
        }
        if (pen>0 && pen+space+length>width) {
            ++line;
            pen = 0;
        } else if (pen>0) pen += space;
        for (auto i=first; i<pieces.size(); ++i) {
            pieces[i].x += pen;
            pieces[i].line = line;
        }
        pen += length;
    }
    const float top = middle-line*leading/2;
    for (const auto& piece : pieces) {
        const float px = x+piece.x, py = top+piece.line*leading;
        if (piece.glyph) c.key(px,py,*piece.glyph,keys.style,key);
        else c.text(px,py,piece.text.c_str(),cap,ui::ivory);
    }
}

// The guided demo's window, at the top right like the original.
inline void drawTutorial(const ui::Canvas& c,const native::Tutorial& tutorial) {
    if (!tutorial.window) return;
    const auto& box = tutorial.box;
    const auto& full = tutorial.fullBox;
    if (box.right<box.left || box.bottom<box.top) return;
    constexpr float width = 620, height = 236, top = 108;
    const float left = c.w-36-width;
    // Follow the original frame while it opens and closes.
    const float sx = width/(full.right-full.left+1), sy = height/(full.bottom-full.top+1);
    const float x = left+(box.left-full.left)*sx, y = top+(box.top-full.top)*sy;
    const float w = (box.right-box.left+1)*sx, h = (box.bottom-box.top+1)*sy;
    c.rect(x,y,w,h,ui::night,10);
    c.outline(x,y,w,h,ui::edge,10,1.5f);
    if (tutorial.lesson<0) return;
    char key[16];
    std::snprintf(key,sizeof(key),"tutorial.%02d",tutorial.lesson+1);
    drawLesson(c,i18n::tr(key),left+30,top+height/2,width-60);
}
} // namespace billiards::port
