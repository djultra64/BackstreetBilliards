// Backstreet Billiards PC port by djultra64.
// The Music Assistant tab of Music Select.
#include "language.hpp"
#include "music_screen.hpp"
#include "music_deck.hpp"
#include "music_widgets.hpp"
#include "native/gl.hpp"

#include <algorithm>
#include <cstdio>
#include <string>

namespace billiards::port {
using i18n::tr;
namespace {
using namespace ui;
using A = input::Action;
using State = backstreet::audio::SendspinPlayer::State;

// The album picture, kept on the GPU while it stays the same.
struct Cover {
    native::GL gl;
    GLuint texture = 0;
    std::shared_ptr<const backstreet::audio::SendspinPlayer::Artwork> resident;
    bool loaded = false;

    bool upload(const std::shared_ptr<const backstreet::audio::SendspinPlayer::Artwork>& art) {
        if (!loaded) loaded = gl.load();
        if (!loaded) return false;
        if (resident==art) return true;
        const native::StateGuard restore(gl);
        if (!texture) gl.GenTextures(1,&texture);
        gl.BindTexture(GL_TEXTURE_2D,texture);
        gl.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,art->width,art->height,0,GL_RGBA,
                      GL_UNSIGNED_BYTE,art->rgba.data());
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
        resident = art;
        return true;
    }
} cover;

const char* deckState(State state) {
    switch (state) {
    case State::Off: return tr("OFF");
    case State::Searching: return tr("SEARCHING");
    case State::Choosing: return tr("SELECT");
    case State::Connecting: return tr("CONNECTING");
    case State::Lost: return tr("NO LINK");
    case State::Setup:
    case State::PairingRequest:
    case State::PairingCode: return tr("PAIRING");
    case State::Ready: return tr("READY");
    case State::Playing: return tr("PLAYING");
    case State::Paused: return tr("PAUSED");
    case State::Error: return tr("ERROR");
    }
    return "";
}

std::string clock(double seconds) {
    const int total = std::max(0,int(seconds));
    char text[16];
    std::snprintf(text,sizeof text,"%d:%02d",total/60,total%60);
    return text;
}

void explain(const MusicLayout& view,const char* title,
             std::initializer_list<std::string> lines) {
    const auto& c = view.c;
    c.text(view.mid,240,title,30,musicWhite,0.5f,Face::Title,view.span-20,true);
    float y = 296;
    for (const auto& line : lines) {
        c.text(view.mid,y,line.c_str(),19,musicGrey,0.5f,Face::Text,view.span-20,true);
        y += 34;
    }
}
} // namespace

void closeMusicCover() {
    if (cover.texture) cover.gl.DeleteTextures(1,&cover.texture);
    cover = {};
}

void MusicScreen::drawSpeaker(Music& m,const MusicLayout& view) {
    const auto& [c,keys,mouse,now,margin,deck,begin,end,mid,span] = view;
    const auto state = remote.state;
    const bool track = state==State::Playing || state==State::Paused;
    const bool listening = track || state==State::Ready;
    const bool connected = listening || state==State::Setup || state==State::PairingRequest
                        || state==State::PairingCode;
    const std::string server = remote.server.empty() ? tr("the server") : remote.server;
    servers.keepVisible(int(remote.servers.size()));

    c.text(begin,169,connected ? server.c_str() : "Music Assistant",18,musicAmber,0,Face::Menu,
           span-150,true);
    if (listening)
        c.text(end-3,169,state==State::Playing ? tr("Now playing") : state==State::Paused ? tr("Paused")
               : tr("Connected"),15,musicGrey,1,Face::Menu,135,true);
    c.line(begin,190,end,190,IM_COL32(207,179,143,95));

    switch (state) {
    case State::Off:
        explain(view,tr("Play from your phone"),
                {tr("Turn this on and Backstreet Billiards shows up"),
                 tr("as a speaker in your Music Assistant server."),
                 tr("The game's music fades out while you play yours.")});
        break;
    case State::Searching:
        explain(view,tr("Searching..."),
                {tr("Looking for Music Assistant on your local network."),
                 tr("The game and the server need the same network.")});
        break;
    case State::Connecting: explain(view,tr("Connecting..."),{server}); break;
    case State::Lost:
        explain(view,tr("Connection lost"),{std::string(tr("Trying to reach"))+" "+server+" "+tr("again.")});
        break;
    case State::Error:
        explain(view,tr("Something went wrong"),{tr(remote.notice.c_str())});
        break;
    case State::Setup:
        explain(view,tr("One step left"),
                {tr("In Music Assistant, open Settings > Players,"),
                 tr("choose Backstreet Billiards and start its setup."),
                 tr("Then follow the instructions here.")});
        break;
    case State::PairingRequest:
        explain(view,tr("Pairing request"),
                {server+" "+tr("wants to pair with this game."),
                 tr("Show the code if you started this.")});
        break;
    case State::PairingCode: {
        std::string digits = remote.code;
        if (digits.size()==6) digits.insert(3,"  ");
        c.text(mid,232,tr("Pairing code"),26,musicWhite,0.5f,Face::Title,span,true);
        c.text(mid,326,digits.c_str(),76,musicAmber,0.5f,Face::Display,span-40,true);
        c.text(mid,420,tr("Type this code in Music Assistant."),19,musicGrey,0.5f,Face::Text,span,true);
        break;
    }
    case State::Ready:
        explain(view,tr("Ready"),
                {tr("In Music Assistant, pick Backstreet Billiards"),
                 tr("as the player and send it something.")});
        break;
    case State::Choosing: {
        c.text(begin,218,tr("Choose a server"),22,musicWhite,0,Face::Title,span,true);
        const float top = 242, step = 40.5f;
        const int n = int(remote.servers.size());
        for (int i=servers.first; i<std::min(n,servers.first+5); ++i) {
            const float y = top+step*(i-servers.first+0.5f);
            if (mouse.hit(begin-16,y-step/2,span+32,step) && (mouse.moved || mouse.pressed)) {
                servers.index = i;
                if (mouse.pressed) command(m,openOrPlay);
            }
            const bool selected = i==servers.index;
            if (selected) {
                gradient(c,begin-13,y-18,span+17,36,IM_COL32(109,12,7,114),IM_COL32(66,6,3,0));
                scratch(c,begin-5,y+16.f,std::min(span,c.width(remote.servers[i].c_str(),21)+58));
            }
            scrolling(c,begin+43,y-1,span-60,remote.servers[i],21,selected ? musicWhite : musicGrey,
                      selected ? now-focusTime : -1);
        }
        break;
    }
    case State::Playing:
    case State::Paused: {
        constexpr float side = 232;
        const float top = 206;
        c.rect(begin,top,side,side,IM_COL32(10,8,7,235),3);
        if (remote.artwork && cover.upload(remote.artwork)) {
            const float scale = side/std::max(remote.artwork->width,remote.artwork->height);
            const float w = remote.artwork->width*scale, h = remote.artwork->height*scale;
            const float x = begin+(side-w)/2, y = top+(side-h)/2;
            c.d.AddImage((ImTextureID)(intptr_t)cover.texture,c.p(x,y),c.p(x+w,y+h));
        } else {
            icon(c,begin+side/2,top+side/2,false,false,musicGrey);
        }
        c.outline(begin,top,side,side,IM_COL32(207,179,143,140),3,1.4f);
        const float x = begin+side+24, width = end-x;
        const auto title = remote.title.empty() ? std::string(tr("Unknown track")) : remote.title;
        scrolling(c,x,248,width,title,30,musicWhite,now-focusTime,false,Face::Title);
        scrolling(c,x,300,width,remote.artist,21,musicWhite,now-focusTime);
        scrolling(c,x,342,width,remote.album,17,musicGrey,now-focusTime);
        const float y = 416;
        const bool timed = remote.duration>0;
        c.text(x,y-22,clock(remote.position).c_str(),15,musicWhite,0,Face::Menu);
        c.text(end,y-22,timed ? clock(remote.duration).c_str() : tr("Live"),15,musicGrey,1,Face::Menu);
        c.rect(x,y,width,6,IM_COL32(80,75,71,255),3);
        if (timed)
            c.rect(x,y,width*float(std::clamp(remote.position/remote.duration,0.0,1.0)),6,
                   musicAmber,3);
        break;
    }
    }

    updateLevels(remote.leftLevel,remote.rightLevel);
    drawDeck(c,deck,160,{deckState(state),state==State::Playing,std::nullopt,
             track ? int(remote.position) : 0},leftLevel,rightLevel);
    scrolling(c,deck-234,410,468,connected ? std::string(tr("From"))+" "+server : "Music Assistant",21,
              connected ? musicWhite : musicGrey,now,true,Face::Title);
    if (const auto volume = volumeBar(view,remote.volume,remote.muted))
        if (*volume!=remote.volume) speaker->setVolume(*volume);

    if (state!=State::Error)
        scrolling(c,begin,560,span+6,tr(remote.notice.c_str()),16,musicAmber,now-focusTime);
    const A transport = hints(c,keys,mouse,deck,560,514,16,26,
        {{prevTrack,listening ? tr("Previous") : nullptr,remote.canPrevious},
         {playPause,!listening ? nullptr : state==State::Playing ? tr("Pause") : tr("Play")},
         {nextTrack,listening ? tr("Next") : nullptr,remote.canNext}});
    c.line(begin,599,deck+235,599,IM_COL32(206,193,181,76));
    const bool choosable = state!=State::Choosing || !remote.servers.empty();
    const A footer = hints(c,keys,mouse,c.w/2,650,c.w-2*margin,19,52,
        {{openOrPlay,speakerConfirmLabel(),choosable},
         {more,state==State::Off ? nullptr : tr("Options")},
         {goBack,tr("Back to pause")}});
    if (transport!=A::Count) command(m,transport);
    if (footer!=A::Count) command(m,footer);
}
} // namespace billiards::port
