// Backstreet Billiards PC port by djultra64.
#include "music_deck.hpp"

#include <cmath>
#include <cstdio>

namespace billiards::port {
namespace {
using namespace ui;
using Phase = backstreet::audio::detail::Playback::Phase;
constexpr auto dark = IM_COL32(35,19,12,255);
constexpr auto hot = IM_COL32(163,27,11,255);
constexpr auto phosphor = IM_COL32(255,181,84,255);

// Scale and needle use the same angle. 0 VU corresponds to -12 dBFS.
// The display is driven only by decoded samples approaching the speakers.
void meter(const Canvas& c,float x,float y,float level,const char* channel) {
    c.rect(x-103,y-5,206,121,IM_COL32(92,85,79,255),5);
    c.rect(x-103,y-6,206,121,IM_COL32(9,8,7,255),5);
    c.shade(x-98,y,196,108,IM_COL32(179,98,36,255),IM_COL32(238,153,62,255));
    c.shade(x-98,y+4,196,59,IM_COL32(245,166,75,191),IM_COL32(255,225,151,238));
    c.shade(x-98,y+63,196,45,IM_COL32(255,225,151,238),IM_COL32(255,190,69,51));
    c.d.PushClipRect(c.p(x-98,y),c.p(x+98,y+108),true);
    const float base = y+109;
    auto tip = [&](float a,float r) { return c.p(x+r*std::sin(a),base-r*std::cos(a)); };
    auto angle = [](float db) { return -0.96f+1.92f*std::pow(10.f,(db-3.f)/20.f); };
    auto arc = [&](float a,float b,float radius,ImU32 col,float w) {
        for (int i=0; i<=42; ++i) c.d.PathLineTo(tip(std::lerp(a,b,i/42.f),radius));
        c.d.PathStroke(col,0,std::max(1.f,w*c.scale));
    };
    arc(-0.96f,angle(0),78,dark,1.1f);
    arc(angle(0),0.96f,78,hot,3.1f);
    for (int i=0; i<=40; ++i) {
        const float a = -0.96f+1.92f*i/40;
        c.d.AddLine(tip(a,78),tip(a,81),a>=angle(0)?hot:dark,c.scale);
    }
    for (int db : {-20,-10,-7,-5,-3,-2,-1,0,1,2,3}) {
        const float a = angle(float(db));
        const auto colour = db>=0 ? hot : dark;
        c.d.AddLine(tip(a,76),tip(a,85),colour,1.4f*c.scale);
        if (db==-2 || db==-1) continue;
        const float tx = x+95*std::sin(a), ty = base-95*std::cos(a);
        const auto label = (db>0 ? "+" : "") + std::to_string(db);
        c.text(tx,ty,label.c_str(),7.7f,colour,0.5f,Face::Menu,16);
    }
    c.text(x,y+63,"VU",13,dark,0.5f,Face::Credits);
    c.text(x-82,y+91,channel,10,dark,0.5f,Face::Menu);
    for (int i=0; i<3; ++i) arc(-0.87f,0.87f,70-i*1.6f,IM_COL32(95,48,16,45),0.7f);
    const float needle = -0.96f+1.92f*std::clamp(level,0.f,1.f);
    auto point = tip(needle,91);
    c.d.AddLine(c.p(x+2,base),{point.x+2*c.scale,point.y+2*c.scale},IM_COL32(53,23,9,78),3*c.scale);
    c.d.AddTriangleFilled(c.p(x-1.8f,base),point,c.p(x+1.8f,base),IM_COL32(83,9,4,255));
    c.d.AddLine(c.p(x,base),point,IM_COL32(89,12,5,255),1.15f*c.scale);
    c.dot(x,base,17,IM_COL32(56,35,25,255));
    c.dot(x,base+1,15,IM_COL32(19,17,16,255));
    c.dot(x,base,7,IM_COL32(126,104,79,255));
    c.d.AddQuadFilled(c.p(x-78,y),c.p(x-19,y),c.p(x-79,y+108),c.p(x-138,y+108),
                      IM_COL32(255,255,229,28));
    c.d.AddQuadFilled(c.p(x-13,y),c.p(x-3,y),c.p(x-63,y+108),c.p(x-73,y+108),
                      IM_COL32(255,255,234,21));
    c.shade(x-98,y,196,12,IM_COL32(46,18,5,108),IM_COL32(46,18,5,0));
    c.shade(x-98,y+100,196,8,IM_COL32(53,21,3,0),IM_COL32(53,21,3,92));
    c.d.PopClipRect();
}

void digits(const Canvas& c,float x,float y,int seconds) {
    // Seven segments with a dim unlit trace in the smoked glass.
    constexpr int segments[]{63,6,91,79,102,109,125,7,127,111};
    constexpr int ends[][4]{{1,0,10,0},{11,1,11,10},{11,12,11,21},
                           {1,22,10,22},{0,12,0,21},{0,1,0,10},{1,11,10,11}};
    char text[16];
    std::snprintf(text,sizeof(text),"%02d:%02d",seconds/60,seconds%60);
    x -= (int(std::char_traits<char>::length(text))-5)*17.f;
    for (const char* p=text; *p; ++p) {
        if (*p==':') {
            c.dot(x+1,y+6,1.65f,phosphor);
            c.dot(x+1,y+16,1.65f,phosphor);
            x += 9;
            continue;
        }
        for (int i=0; i<7; ++i) {
            const auto& a = ends[i];
            const auto colour = (segments[*p-'0'] & (1<<i)) ? phosphor : opacity(phosphor,0.09f);
            c.line(x+a[0],y+a[1],x+a[2],y+a[3],colour,2.3f);
        }
        x += 17;
    }
}
} // namespace

void drawDeck(const ui::Canvas& c,float center,float y,
              const backstreet::audio::detail::Playback::Status& status,
              float left,float right) {
    const float x = center-238;
    c.rect(x-4,y+6,484,220,IM_COL32(0,0,0,120),10);
    c.rect(x,y,476,216,IM_COL32(10,8,7,255),6);
    c.shade(x+2,y+2,472,212,IM_COL32(87,49,25,255),IM_COL32(50,24,15,255));
    for (int side : {0,1}) {
        const float edge = x+side*460;
        for (int i=2; i<15; ++i) {
            const int tone = (i*17+3)%22;
            c.line(edge+i,y+4,edge+i,y+211,IM_COL32(168,86,44,32+tone*3),1.4f);
        }
        c.line(edge+2,y+4,edge+2,y+212,IM_COL32(224,173,101,144));
    }
    c.shade(x+15,y+2,446,212,IM_COL32(93,89,83,255),IM_COL32(22,21,20,255));
    c.shade(x+17,y+6,442,203,IM_COL32(59,57,54,255),IM_COL32(30,29,28,255));
    for (int i=7; i<209; i+=3)
        c.line(x+17,y+i,x+459,y+i,IM_COL32(255,239,198,5+(i*11)%9));
    c.line(x+16,y+3,x+460,y+3,IM_COL32(219,203,177,172),1.4f);
    c.line(x+16,y+210,x+460,y+210,IM_COL32(154,144,127,125));
    for (float dx : {24.f,452.f}) for (float dy : {13.f,202.f}) {
        c.dot(x+dx,y+dy+1,3.5f,IM_COL32(132,120,96,142));
        c.dot(x+dx,y+dy,3.5f,IM_COL32(20,16,13,255));
        c.line(x+dx-2,y+dy+1,x+dx+2,y+dy-1,IM_COL32(93,87,76,255),1.4f);
    }
    meter(c,center-105,y+21,left,"L");
    meter(c,center+105,y+21,right,"R");
    c.rect(center-207,y+149,414,46,IM_COL32(109,100,79,175),2);
    c.rect(center-207,y+148,414,46,IM_COL32(7,8,6,255),2);
    c.shade(center-205,y+150,410,14,IM_COL32(56,54,47,161),IM_COL32(40,31,14,0));
    const char* state = "STOPPED";
    const auto led = status.phase==Phase::Playing ? IM_COL32(152,243,126,255) : phosphor;
    switch (status.phase) {
    case Phase::Opening: state="OPENING"; break;
    case Phase::Playing: state="PLAYING"; break;
    case Phase::Paused: state="PAUSED"; break;
    case Phase::Error: state="ERROR"; break;
    case Phase::Stopped: break;
    }
    c.dot(center-183,y+171,10,opacity(led,0.1f));
    c.dot(center-183,y+171,5,led);
    c.text(center-166,y+171,state,14,phosphor,0,Face::Menu);
    if (status.track) {
        const auto number = "TRACK  "+std::to_string(*status.track+1);
        c.text(center+7,y+171,number.c_str(),13,phosphor,0.5f,Face::Menu,117);
    }
    digits(c,center+112,y+160,int(status.elapsed));
}
} // namespace billiards::port
