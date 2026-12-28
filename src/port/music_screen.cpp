// Backstreet Billiards PC port by djultra64.
#include "music_screen.hpp"
#include "music_deck.hpp"
#include "frontend_hud.hpp"
#include "wide/bb_wide.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <utility>

namespace billiards::port {
namespace {
using namespace ui;
using input::actionBit;
using A = input::Action;
using backstreet::audio::detail::pathText;
using backstreet::audio::detail::displayPath;
using Phase = backstreet::audio::detail::Playback::Phase;
constexpr ImU32 white = IM_COL32_WHITE;
constexpr ImU32 grey = IM_COL32(183,180,176,255);
constexpr ImU32 amber = IM_COL32(255,200,119,255);
constexpr ImU32 red = IM_COL32(224,23,20,255);
constexpr ImU32 black = IM_COL32(0,0,0,255);

struct Pointer {
    float x, y;
    bool moved, pressed, active;
    explicit Pointer(const Canvas& c,bool enabled) {
        const auto& io = ImGui::GetIO();
        x = (io.MousePos.x-c.x0)/c.scale;
        y = (io.MousePos.y-c.y0)/c.scale;
        pressed = ImGui::IsMouseClicked(0);
        moved = std::abs(io.MouseDelta.x)+std::abs(io.MouseDelta.y)>0.1f;
        active = enabled;
    }
    bool hit(float u,float v,float w,float h) const {
        return active && x>=u && y>=v && x<u+w && y<v+h;
    }
    bool click(float u,float v,float w,float h) const { return pressed && hit(u,v,w,h); }
};

void scratch(const Canvas& c,float x,float y,float w) {
    c.shade(x,y-4,w,5,opacity(red,0),opacity(red,0.75f));
    c.shade(x,y+1,w,4,opacity(red,0.75f),opacity(red,0));
    c.line(x+1,y+1,x+w-3,y,red,2.4f);
    // A second dry-brush edge, like the selection stroke in MODE SELECT.
    for (int i=0; i<21; ++i) {
        const float left = x+w*i/21;
        const float h = 1.f+float(i*31%5);
        c.line(left,y+h-3,left+w/21,y+h-3,IM_COL32(245,20,19,70+(17*i)%100),1.4f);
    }
}

void icon(const Canvas& c,float x,float y,bool folder,bool playing,ImU32 tint) {
    if (playing) {
        c.d.AddTriangleFilled(c.p(x-7,y-10),c.p(x+10,y),c.p(x-7,y+10),amber);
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

// A focused filename scrolls at reading speed. Short ones are never scaled
// down and both ends remain still long enough to read without a tooltip.
void scrolling(const Canvas& c,float x,float y,float width,const std::string& str,
               float cap,ImU32 colour,double seconds,bool center=false,Face face=Face::Text) {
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

std::string itemName(const std::filesystem::path& path) {
    return pathText(path.has_stem() ? path.stem() : path.filename());
}

std::string typeName(const std::filesystem::path& path) {
    std::string name = pathText(path.extension());
    if (!name.empty()) name.erase(0,1);
    for (auto& ch : name) if (ch>='a' && ch<='z') ch -= 'a'-'A';
    return name;
}

std::string locationName(const std::filesystem::path& path) {
    if (path.empty()) return "Locations";
    if (path==path.root_path()) return pathText(path);
    if (displayPath(path)=="Home") return "Home";
    const auto parent = path.parent_path().filename();
    if (parent.empty() || path.filename()=="Music" || displayPath(path.parent_path())=="Home")
        return pathText(path.filename());
    return pathText(parent)+"  /  "+pathText(path.filename());
}

struct Hint {
    A action;
    const char* label;
    bool enabled = true;
};

// Keep the entire key and its label clickable, including the shoulder prompts.
// Measure the active physical binding before centring the group.
A hints(const Canvas& c,const Binding& keys,const Pointer& mouse,float cx,float y,
        float maxWidth,float cap,float gap,std::initializer_list<Hint> items) {
    float width = 0;
    for (const auto& item : items) {
        if (!item.label) continue;
        if (width) width += gap;
        width += c.keyWidth(button(keys,item.action),cap*1.95f)+10+c.width(item.label,cap);
    }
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
        c.text(right+10*factor,y,item.label,cap*factor,hover ? amber : white,0,Face::Text,0,true);
        if (!item.enabled) {
            for (int i=start; i<c.d.VtxBuffer.Size; ++i)
                c.d.VtxBuffer[i].col = opacity(c.d.VtxBuffer[i].col,0.43f);
        }
        if (hover && mouse.pressed) return item.action;
        x += w+gap*factor;
    }
    return A::Count;
}

void viewTitle(const Canvas& c,const char* title,float left) {
    hud::draw(c.d,c.p(left,50),title,56*c.scale,white,false,Face::Display,0.645f);
}

void gradient(const Canvas& c,float x,float y,float w,float height,ImU32 a,ImU32 b) {
    c.d.AddRectFilledMultiColor(c.p(x,y),c.p(x+w,y+height),a,b,b,a);
}
} // namespace

bool MusicScreen::draw(Music& m,ImDrawList& list,ImVec2 size,bool escape) {
    update(m);
    const double now = ImGui::GetTime();
    const auto& io = ImGui::GetIO();
    const auto keys = input::detail::menuSnapshot();
    const Canvas c(list,size,bb_wide_aspect(size.x/size.y));
    const auto priorPopup = popup;
    observe(input::menuActionsDown());
    const Mask edge = std::exchange(pressed,0);
    const Mask active = held & ~blocked;
    // One action per frame also guards a popup from the press that opened it.
    if (escape || ImGui::IsMouseClicked(1)) cancel(m);
    else if (edge) {
        repeatKey = 0;
        for (auto a : {goBack,exitMusic,openOrPlay,more,addOrStop,prevView,nextView,
                       prevTrack,nextTrack,playPause,A::Up,A::Down,A::Left,A::Right}) {
            if (!(edge & actionBit(a))) continue;
            if (a==A::Up || a==A::Down || a==A::Left || a==A::Right) {
                repeatKey = actionBit(a);
                repeatStart = now;
                repeatAt = now+0.32;
            }
            command(m,a);
            break;
        }
    } else if (io.MouseWheel && priorPopup==Popup::None) {
        move(m,io.MouseWheel>0 ? -1 : 1,false);
    } else if (repeatKey && (active & repeatKey) && now>=repeatAt) {
        const bool scroll = repeatKey & (actionBit(A::Up)|actionBit(A::Down));
        for (auto a : {A::Up,A::Down,A::Left,A::Right})
            if (repeatKey==actionBit(a)) command(m,a,true);
        repeatAt = now+(scroll && now-repeatStart>1.2 ? 0.052 : 0.105);
    }
    repeatKey &= active;
    if (closing) return true;
    const bool pointerEnabled = !escape && !edge && !ImGui::IsMouseClicked(1) && priorPopup==popup;
    const Pointer mouse(c,pointerEnabled && popup==Popup::None);

    // Reuse the street captured from this disc's selection screen. A state
    // loaded directly into a match can skip the street upload entirely.
    const bool street = drawStreet(list,size);
    c.d.PushClipRect(c.p(0,0),c.p(c.w,720),true);
    if (!street) {
        c.rect(0,0,c.w,720,opacity(black,0.52f));
        c.rect(0,0,c.w,122,opacity(black,0.96f));
        c.rect(0,513,c.w,207,opacity(black,0.96f));
    }
    const float margin = 73+(c.w-1280)*0.18f;
    const float deck = c.w-margin-238;
    const float begin = margin+12;
    const float end = deck-305;
    const float mid = (begin+end)/2;
    const float span = end-begin;
    const auto backdrop = opacity(black,street ? 0.72f : 0.78f);
    c.rect(0,144,end+20,338,backdrop);
    gradient(c,end+20,144,86,338,backdrop,opacity(black,0));
    c.shade(0,340,c.w,61,opacity(black,0),opacity(black,.67f));
    c.shade(0,401,c.w,111,opacity(black,.67f),opacity(black,.94f));

    viewTitle(c,"MUSIC SELECT",margin);
    const auto& prev = button(keys,prevView);
    const auto& next = button(keys,nextView);
    const float keyHeight = 33*std::min(1.f,132.f/std::max(c.keyWidth(prev,33),c.keyWidth(next,33)));
    const float leftKey = c.keyWidth(prev,keyHeight);
    const float rightKey = c.keyWidth(next,keyHeight);
    const float tabMid = std::min(deck,c.w-212-rightKey);
    c.key(tabMid-190-leftKey,76,prev,keys.style,keyHeight);
    c.key(tabMid+190,76,next,keys.style,keyHeight);
    const std::string total = std::to_string(m.playlist().size());
    c.text(tabMid-112,76,"FILES",21,queue ? grey : white,0.5f,Face::Menu);
    c.text(tabMid+30,76,"PLAYLIST",21,queue ? white : grey,0.5f,Face::Menu);
    c.line(tabMid+117,66,tabMid+117,87,IM_COL32(167,152,129,150),1.3f);
    c.text(tabMid+148,76,total.c_str(),15,queue ? white : grey,0.5f,Face::Menu,44);
    scratch(c,tabMid+(queue ? -51 : -162),94,queue ? 162 : 100);
    if (mouse.click(tabMid-190-leftKey,49,leftKey+17,54) || mouse.click(tabMid+175,49,rightKey+17,54))
        changeTab(m,!queue);
    else if (mouse.click(tabMid-173,49,119,54)) changeTab(m,false);
    else if (mouse.click(tabMid-54,49,229,54)) changeTab(m,true);

    const auto status = m.status();
    const bool listed = status.track && *status.track<m.playlist().size();
    const bool playing = status.phase==Phase::Playing;
    const int n = count(m);
    auto& selection = cursor();
    const bool loading = !queue && m.busy();
    const bool hasItem = n && !loading;
    const float rowTop = 197, step = 40.5f;
    const auto path = queue ? "Playlist" : locationName(m.directory());
    scrolling(c,begin,169,span-148,path,18,amber,now-focusTime,false,Face::Menu);
    if (n) {
        const auto index = std::to_string(selection.index+1)+"  /  "+std::to_string(n);
        c.text(end-3,169,index.c_str(),15,grey,1,Face::Menu,135,true);
    }
    c.line(begin,190,end,190,IM_COL32(207,179,143,95));
    bool clicked = false;
    if (!hasItem) {
        const char* empty = loading ? (m.scanning() ? "Adding music..." : "Reading folder...")
                          : queue ? "Your playlist is empty." : "No music in this folder.";
        c.text(mid,304,empty,24,white,0.5f,Face::Title,span-30);
        if (!loading) c.text(mid,351,queue ? "Choose a file to start." : "Open Options to browse other locations.",
                             16,grey,0.5f,Face::Text,span-30);
    } else {
        for (int i=selection.first; i<std::min(n,selection.first+visibleRows); ++i) {
            const float cy = rowTop+step*(i-selection.first+0.5f);
            if (mouse.hit(begin-16,cy-step/2,span+32,step) && (mouse.moved || mouse.pressed)) {
                if (selection.index!=i) {
                    selection.index = i;
                    focusTime = now;
                    if (!queue) focusedFile = m.entries()[i].path;
                }
                clicked = mouse.pressed;
            }
            const bool selected = i==selection.index;
            const bool folder = !queue && m.entries()[i].folder;
            const auto& source = queue ? m.playlist()[i] : m.entries()[i].path;
            const auto name = folder ? m.entries()[i].label : itemName(source);
            const bool current = listed && m.playlist()[*status.track]==source;
            const bool added = !folder && !queue && m.queued(source);
            const auto tint = selected ? white : grey;
            const float tx = begin+43;
            const float available = end-tx-102;
            if (selected) {
                gradient(c,begin-13,cy-18,span+17,36,IM_COL32(109,12,7,114),IM_COL32(66,6,3,0));
                const float length = std::min(available,c.width(name.c_str(),21));
                scratch(c,begin-5,cy+16.f,length+58);
            }
            icon(c,begin+13,cy,folder,current && playing,selected ? white : folder ? amber : grey);
            scrolling(c,tx,cy-1,available,name,21,tint,selected ? now-focusTime : -1);
            if (added) {
                c.line(end-88,cy,end-83,cy+5,amber,2.6f);
                c.line(end-83,cy+5,end-74,cy-6,amber,2.6f);
            }
            c.text(end-4,cy,folder ? ">" : typeName(source).c_str(),folder ? 20 : 14,
                   current && playing ? amber : tint,1,Face::Menu,62,true);
        }
        if (n>visibleRows) {
            const float track = step*visibleRows-9;
            const float thumb = std::max(16.f,visibleRows*track/n);
            c.rect(end+12,rowTop+4,3,track,IM_COL32(113,108,105,155));
            c.rect(end+11,rowTop+4+(track-thumb)*selection.first/(n-visibleRows),5,thumb,white,2);
        }
    }

    const auto needle = [&](float old,float rms) {
        const float target = std::clamp(rms*2.81838f,0.f,1.f);
        const float speed = target>old ? 19.f : 7.f;
        return std::lerp(old,target,1.f-std::exp(-io.DeltaTime*speed));
    };
    leftLevel = needle(leftLevel,status.leftLevel);
    rightLevel = needle(rightLevel,status.rightLevel);
    drawDeck(c,deck,160,status,leftLevel,rightLevel);
    const auto nowPlaying = listed ? itemName(m.playlist()[*status.track]) : "No track selected";
    scrolling(c,deck-234,410,468,nowPlaying,21,listed ? white : grey,now,true,Face::Title);
    // Volume uses the remapped horizontal actions, not hard-wired pad keys.
    const auto& quieter = button(keys,A::Left);
    const auto& louder = button(keys,A::Right);
    const float vh = 32*std::min(1.f,230.f/(c.keyWidth(quieter,32)+c.keyWidth(louder,32)));
    const float l = c.keyWidth(quieter,vh), r = c.keyWidth(louder,vh);
    const float bar = 296-l-r;
    const float start = deck-231;
    c.key(start,464,quieter,keys.style,vh);
    c.key(deck+231-r,464,louder,keys.style,vh);
    c.text(start+l+11,464,"Volume",14,white,0,Face::Text,81,true);
    const float bx = start+l+90;
    for (int i=0; i<20; ++i)
        c.rect(bx+i*bar/20,457,bar/20-1.7f,14,i*5<m.volume() ? amber : IM_COL32(80,75,71,255),1);
    const auto volume = std::to_string(m.volume())+"%";
    c.text(deck+222-r,464,volume.c_str(),15,white,1,Face::Menu,56,true);
    if (mouse.hit(bx-1,445,bar+2,39) && ImGui::IsMouseDown(0))
        m.setVolume(int(std::round((mouse.x-bx)*20/bar))*5);
    if (mouse.click(start-6,445,l+12,39)) command(m,A::Left);
    if (mouse.click(deck+225-r,445,r+12,39)) command(m,A::Right);

    // The lower strip belongs to the actual device, including a remapped
    // keyboard or the swapped face buttons on a Nintendo controller.
    const bool any = !m.playlist().empty();
    const bool folder = hasItem && !queue && m.entries()[selection.index].folder;
    const bool added = hasItem && !queue && !folder && m.queued(m.entries()[selection.index].path);
    const auto feedback = !status.error.empty() ? status.error :
                          !message.empty() ? message :
                          m.scanning() ? std::string("Scanning subfolders...") :
                          queue && hasItem ? displayPath(m.playlist()[selection.index].parent_path()) :
                          m.directory().empty() ? std::string("Choose a location.") :
                          displayPath(m.directory());
    scrolling(c,begin,560,span+6,feedback,16,status.error.empty() ? grey : amber,now-focusTime);
    const char* toggle = playing ? "Pause" : status.phase==Phase::Paused ? "Resume" : "Play";
    const A transport = hints(c,keys,mouse,deck,560,514,16,26,
        {{prevTrack,"Previous",listed && *status.track>0},
         {playPause,toggle,any && status.phase!=Phase::Opening},
         {nextTrack,"Next",listed && *status.track+1<m.playlist().size()}});
    c.line(begin,599,deck+235,599,IM_COL32(206,193,181,76));
    const bool nested = !queue && !history.empty();
    const char* add = queue ? (any ? "Stop" : nullptr) :
                      !hasItem ? nullptr : folder ? "Add folder" : added ? "Show in playlist" : "Add to playlist";
    const char* back = m.busy() ? "Cancel scan" : nested ? "Back" : "Back to pause";
    const A footer = hints(c,keys,mouse,c.w/2,650,c.w-2*margin,19,52,
        {{openOrPlay,queue && !any ? "Browse" : folder ? "Open" : "Play now",hasItem || queue},
         {addOrStop,add},{more,"Options",!m.busy()},{goBack,back},
         {exitMusic,nested || m.busy() ? "Back to pause" : nullptr}});
    if (clicked) command(m,openOrPlay);
    if (transport!=A::Count) command(m,transport);
    if (footer!=A::Count) command(m,footer);

    if (popup!=Popup::None) {
        const Pointer dialogMouse(c,pointerEnabled && priorPopup==popup);
        c.rect(0,0,c.w,720,IM_COL32(0,0,0,182));
        const bool actions = popup==Popup::Options;
        const bool addFolder = popup==Popup::AddFolder;
        const int rows = actions ? int(options.size()) : 2;
        const float height = 40.f+rows*48.f;
        const float top = 360-height/2+(actions ? 0.f : 28.f);
        const float cx = c.w/2;
        const char* title = actions ? "Music Options" : addFolder ? "Add Folder?" : "Clear Playlist?";
        c.text(cx,top-(actions ? 42.f : 79.f),title,35,white,0.5f,Face::Dialog,605,true);
        if (!actions) {
            if (addFolder) {
                scrolling(c,cx-307,top-35,614,displayPath(folderToAdd),17,white,now-focusTime,true);
            } else {
                c.text(cx,top-36,"Your files will stay on this device.",18,white,0.5f);
            }
        }
        c.rect(cx-240,top,480,height,IM_COL32(0,0,0,211));
        c.outline(cx-240,top,480,height,white,0,2);
        bool select = false;
        for (int i=0; i<rows; ++i) {
            const float y = top+44+48*i;
            if (dialogMouse.hit(cx-235,y-24,470,48) && (dialogMouse.moved || dialogMouse.pressed)) {
                choice = i;
                select = dialogMouse.pressed;
            }
            const char* label = actions ? optionName(options[i]) :
                                i ? "Cancel" : addFolder ? "Include Subfolders" : "Clear Playlist";
            c.text(cx,y,label,26,i==choice ? white : grey,0.5f,Face::Dialog,440,true);
        }
        const auto response = hints(c,keys,dialogMouse,cx,top+height+46,620,17,55,
                                    {{openOrPlay,"Select"},{goBack,"Back"}});
        if (select || response==openOrPlay) choose(m);
        else if (response==goBack) cancel(m);
    }
    c.d.PopClipRect();
    return closing;
}
} // namespace billiards::port
