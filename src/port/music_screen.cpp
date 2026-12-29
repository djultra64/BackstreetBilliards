// Backstreet Billiards PC port by djultra64.
#include "language.hpp"
#include "music_screen.hpp"
#include "music_deck.hpp"
#include "music_widgets.hpp"
#include "frontend_hud.hpp"
#include "wide/bb_wide.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <utility>

namespace billiards::port {
using i18n::tr;
namespace {
using namespace ui;
using input::actionBit;
using A = input::Action;
using backstreet::audio::detail::pathText;
using backstreet::audio::detail::displayPath;
using Phase = backstreet::audio::detail::Playback::Phase;
constexpr auto white = musicWhite;
constexpr auto grey = musicGrey;
constexpr auto amber = musicAmber;
constexpr auto black = musicBlack;

std::string itemName(const std::filesystem::path& path) {
    return pathText(path.has_stem() ? path.stem() : path.filename());
}

std::string typeName(const std::filesystem::path& path) {
    std::string name = pathText(path.extension());
    if (!name.empty()) name.erase(0,1);
    for (auto& ch : name) if (ch>='a' && ch<='z') ch -= 'a'-'A';
    return name;
}

std::string folderPath(const std::filesystem::path& path) {
    auto text = displayPath(path);
    if (text=="Home" || text.starts_with("Home  /  ")) text.replace(0,4,tr("Home"));
    return text;
}

// The player also reports OS codes, file names and decoder details.
// Translate only the part owned by the game.
std::string feedbackText(const std::string& text) {
    if (text.starts_with("Added ")) return std::string(tr("Added")) + text.substr(5);
    const auto digits = text.find_first_not_of("0123456789");
    if (digits && digits < text.size() && text[digits]==' ') {
        for (std::string_view suffix : {" track added.", " tracks added."}) {
            if (text.compare(digits,suffix.size(),suffix)==0)
                return text.substr(0,digits+1) + tr(suffix.data()+1) +
                       feedbackText(text.substr(digits+suffix.size()));
        }
    }
    if (text.starts_with(' ')) return " "+feedbackText(text.substr(1));
    if (const auto pos = text.find(" (OS error "); pos!=std::string::npos)
        return std::string(tr(text.substr(0,pos).c_str()))+" ("+tr("OS error")+text.substr(pos+10);
    if (const auto end = text.find(". "); end!=std::string::npos)
        return std::string(tr(text.substr(0,end+1).c_str()))+text.substr(end+1);
    return tr(text.c_str());
}

std::string locationName(const std::filesystem::path& path) {
    if (path.empty()) return tr("Locations");
    if (path==path.root_path()) return pathText(path);
    if (displayPath(path)=="Home") return tr("Home");
    const auto parent = path.parent_path().filename();
    if (parent.empty() || path.filename()=="Music" || displayPath(path.parent_path())=="Home")
        return pathText(path.filename());
    return pathText(parent)+"  /  "+pathText(path.filename());
}

void viewTitle(const Canvas& c,const char* title,float left) {
    hud::draw(c.d,c.p(left,50),title,56*c.scale,white,false,Face::Display,0.645f);
}
} // namespace

void MusicScreen::updateLevels(float left,float right) {
    const auto needle = [](float old,float rms) {
        const float target = std::clamp(rms*2.81838f,0.f,1.f);
        const float speed = target>old ? 19.f : 7.f;
        return std::lerp(old,target,1.f-std::exp(-ImGui::GetIO().DeltaTime*speed));
    };
    leftLevel = needle(leftLevel,left);
    rightLevel = needle(rightLevel,right);
}

bool MusicScreen::draw(Music& m,Speaker& s,ImDrawList& list,ImVec2 size,bool escape) {
    speaker = &s;
    remote = s.snapshot();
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
    const MusicLayout view{c,keys,mouse,now,margin,deck,begin,end,(begin+end)/2,end-begin};
    const auto backdrop = opacity(black,street ? 0.72f : 0.78f);
    c.rect(0,144,end+20,338,backdrop);
    gradient(c,end+20,144,86,338,backdrop,opacity(black,0));
    c.shade(0,340,c.w,61,opacity(black,0),opacity(black,.67f));
    c.shade(0,401,c.w,111,opacity(black,.67f),opacity(black,.94f));

    viewTitle(c,tr("MUSIC SELECT"),margin);
    // The tabs sit at the right, between the shoulder keys, and shrink to stay clear of the title.
    const auto& prev = button(keys,prevView);
    const auto& next = button(keys,nextView);
    const float keyHeight = 33*std::min(1.f,132.f/std::max(c.keyWidth(prev,33),c.keyWidth(next,33)));
    const float leftKey = c.keyWidth(prev,keyHeight);
    const float rightKey = c.keyWidth(next,keyHeight);
    const std::string total = std::to_string(m.playlist().size());
    constexpr float spacing = 34, separator = 20;
    const char* names[]{tr("FILES"),tr("PLAYLIST"),"MUSIC ASSISTANT"};
    float widths[3];
    for (int i=0; i<3; ++i) widths[i] = c.width(names[i],21,Face::Menu);
    widths[1] += separator+c.width(total.c_str(),15,Face::Menu);
    const float words = widths[0]+widths[1]+widths[2]+2*spacing;
    const float titleEnd = margin+c.width(tr("MUSIC SELECT"),56,Face::Display)*0.645f;
    const float right = c.w-margin+14;
    const float room = right-titleEnd-28-leftKey-rightKey-44;
    const float fit = std::min(1.f,room/words);
    const float tabsRight = right-rightKey-22;
    float x = tabsRight-words*fit;
    c.key(x-22-leftKey,76,prev,keys.style,keyHeight);
    c.key(tabsRight+22,76,next,keys.style,keyHeight);
    if (mouse.click(x-30-leftKey,49,leftKey+16,54)) changeTab(m,Tab((int(tab)+2)%3));
    if (mouse.click(tabsRight+14,49,rightKey+16,54)) changeTab(m,Tab((int(tab)+1)%3));
    for (int i=0; i<3; ++i) {
        const bool current = int(tab)==i;
        const float width = widths[i]*fit;
        const float word = c.width(names[i],21,Face::Menu)*fit;
        c.text(x,76,names[i],21*fit,current ? white : grey,0,Face::Menu);
        if (i==1) {
            c.line(x+word+separator*fit*0.5f,66,x+word+separator*fit*0.5f,87,
                   IM_COL32(167,152,129,150),1.3f);
            c.text(x+word+separator*fit,76,total.c_str(),15*fit,current ? white : grey,0,Face::Menu);
        }
        if (current) scratch(c,x-6,94,width+12);
        if (mouse.click(x-spacing*fit/2,49,width+spacing*fit,54)) changeTab(m,Tab(i));
        x += width+spacing*fit;
    }

    if (tab==Tab::Speaker) drawSpeaker(m,view);
    else drawLibrary(m,view);
    if (popup!=Popup::None) drawPopup(m,view,pointerEnabled && priorPopup==popup);
    c.d.PopClipRect();
    return closing;
}

void MusicScreen::drawLibrary(Music& m,const MusicLayout& view) {
    const auto& [c,keys,mouse,now,margin,deck,begin,end,mid,span] = view;
    const bool queue = this->queue();
    const auto status = m.status();
    const bool listed = status.track && *status.track<m.playlist().size();
    const bool playing = status.phase==Phase::Playing;
    const int n = count(m);
    auto& selection = cursor();
    const bool loading = !queue && m.busy();
    const bool hasItem = n && !loading;
    const float rowTop = 197, step = 40.5f;
    const auto path = queue ? tr("Playlist") : locationName(m.directory());
    scrolling(c,begin,169,span-148,path,18,amber,now-focusTime,false,Face::Menu);
    if (n) {
        const auto index = std::to_string(selection.index+1)+"  /  "+std::to_string(n);
        c.text(end-3,169,index.c_str(),15,grey,1,Face::Menu,135,true);
    }
    c.line(begin,190,end,190,IM_COL32(207,179,143,95));
    bool clicked = false;
    if (!hasItem) {
        const char* empty = loading ? (m.scanning() ? tr("Adding music...") : tr("Reading folder..."))
                          : queue ? tr("Your playlist is empty.") : tr("No music in this folder.");
        c.text(mid,304,empty,24,white,0.5f,Face::Title,span-30);
        if (!loading) c.text(mid,351,queue ? tr("Choose a file to start.") : tr("Open Options to browse other locations."),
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
            const auto name = !folder ? itemName(source) : m.directory().empty()
                ? std::string(tr(m.entries()[i].label.c_str())) : m.entries()[i].label;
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

    updateLevels(status.leftLevel,status.rightLevel);
    const char* state = tr("STOPPED");
    switch (status.phase) {
    case Phase::Opening: state=tr("OPENING"); break;
    case Phase::Playing: state=tr("PLAYING"); break;
    case Phase::Paused: state=tr("PAUSED"); break;
    case Phase::Error: state=tr("ERROR"); break;
    case Phase::Stopped: break;
    }
    drawDeck(c,deck,160,{state,playing,status.track,int(status.elapsed)},leftLevel,rightLevel);
    const auto nowPlaying = listed ? itemName(m.playlist()[*status.track]) : tr("No track selected");
    scrolling(c,deck-234,410,468,nowPlaying,21,listed ? white : grey,now,true,Face::Title);
    if (const auto volume = volumeBar(view,m.volume(),false)) m.setVolume(*volume);

    // The lower strip belongs to the actual device, including a remapped
    // keyboard or the swapped face buttons on a Nintendo controller.
    const bool any = !m.playlist().empty();
    const bool folder = hasItem && !queue && m.entries()[selection.index].folder;
    const bool added = hasItem && !queue && !folder && m.queued(m.entries()[selection.index].path);
    const auto feedback = !status.error.empty() ? feedbackText(status.error) :
                          !message.empty() ? feedbackText(message) :
                          m.scanning() ? std::string(tr("Scanning subfolders...")) :
                          queue && hasItem ? folderPath(m.playlist()[selection.index].parent_path()) :
                          m.directory().empty() ? std::string(tr("Choose a location.")) :
                          folderPath(m.directory());
    scrolling(c,begin,560,span+6,feedback,16,status.error.empty() ? grey : amber,now-focusTime);
    const char* toggle = playing ? tr("Pause") : status.phase==Phase::Paused ? tr("Resume") : tr("Play");
    const A transport = hints(c,keys,mouse,deck,560,514,16,26,
        {{prevTrack,tr("Previous"),listed && *status.track>0},
         {playPause,toggle,any && status.phase!=Phase::Opening},
         {nextTrack,tr("Next"),listed && *status.track+1<m.playlist().size()}});
    c.line(begin,599,deck+235,599,IM_COL32(206,193,181,76));
    const bool nested = !queue && !history.empty();
    const char* add = queue ? (any ? tr("Stop") : nullptr) :
                      !hasItem ? nullptr : folder ? tr("Add folder") : added ? tr("Show in playlist") : tr("Add to playlist");
    const char* back = m.busy() ? tr("Cancel scan") : nested ? tr("Back") : tr("Back to pause");
    const A footer = hints(c,keys,mouse,c.w/2,650,c.w-2*margin,19,52,
        {{openOrPlay,queue && !any ? tr("Browse") : folder ? tr("Open") : tr("Play now"),hasItem || queue},
         {addOrStop,add},{more,tr("Options"),!m.busy()},{goBack,back},
         {exitMusic,nested || m.busy() ? tr("Back to pause") : nullptr}});
    if (clicked) command(m,openOrPlay);
    if (transport!=A::Count) command(m,transport);
    if (footer!=A::Count) command(m,footer);

}

void MusicScreen::drawPopup(Music& m,const MusicLayout& view,bool pointer) {
    const auto& [c,keys,mouse,now,margin,deck,begin,end,mid,span] = view;
    const Pointer dialogMouse(c,pointer);
    c.rect(0,0,c.w,720,IM_COL32(0,0,0,182));
    const bool actions = popup==Popup::Options;
    const bool addFolder = popup==Popup::AddFolder;
    const bool forget = popup==Popup::Forget;
    const int rows = actions ? int(options.size()) : 2;
    const float height = 40.f+rows*48.f;
    const float top = 360-height/2+(actions ? 0.f : 28.f);
    const float cx = c.w/2;
    const char* title = actions ? tr("Music Options") : addFolder ? tr("Add Folder?")
                        : forget ? tr("Forget Pairing?") : tr("Clear Playlist?");
    c.text(cx,top-(actions ? 42.f : 79.f),title,35,white,0.5f,Face::Dialog,605,true);
    if (!actions) {
        if (addFolder) {
            scrolling(c,cx-307,top-35,614,folderPath(folderToAdd),17,white,now-focusTime,true);
        } else {
            c.text(cx,top-36,forget ? tr("The server will ask you to pair again.")
                                    : tr("Your files will stay on this device."),18,white,0.5f);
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
                            i ? tr("Cancel") : addFolder ? tr("Include Subfolders")
                            : forget ? tr("Forget Pairing") : tr("Clear Playlist");
        c.text(cx,y,label,26,i==choice ? white : grey,0.5f,Face::Dialog,440,true);
    }
    const auto response = hints(c,keys,dialogMouse,cx,top+height+46,620,17,55,
                                {{openOrPlay,tr("Select")},{goBack,tr("Back")}});
    if (select || response==openOrPlay) choose(m);
    else if (response==goBack) cancel(m);
}
} // namespace billiards::port
