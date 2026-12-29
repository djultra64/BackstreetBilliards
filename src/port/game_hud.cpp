// Native match interface for Backstreet Billiards, by djultra64.
#include "game_hud.hpp"
#include "canvas.hpp"
#include "language.hpp"
#include "native/interface.hpp"
#include "tutorial.hpp"
#include "wide/bb_wide.h"

#include <array>
#include <cstdio>
#include <cstring>

namespace billiards::port {

namespace {
using namespace ui;
using i18n::tr;
using namespace native;
using A = input::Action;
using S = input::GameplayScene;
using Binding = input::detail::GameplayFrame;
using K = HudLabelKind;

void showPrompts(const Canvas& c,const Binding& keys,const HudView& view) {
    const auto& state = keys.prompts;
    if (state.scene == S::Hidden || view.ui->power) return;
    const bool menu = view.ui->dialogs.count > 0 || state.scene == S::Menu;
    if (menu) return;
    const float y = 720-39;
    float x = 37;
    auto show = [&](A a, const char* message) {
        x += prompt(c,keys,x,y,button(keys,a),message)+26;
    };
    if (state.scene == S::Aim) {
        show(A::Confirm,tr("Set aim"));
        if (state.cueBallInHand) show(A::Cancel,tr("Hold to place"));
        if (!view.ui->shot.adjusting) { // the panel names them while they are held
            show(A::CueContact,tr("Contact"));
            show(A::CueAngle,tr("Cue angle"));
        }
    } else if (state.scene == S::BallPlacement) {
        show(A::Cancel,tr("Release to aim"));
    } else if (state.scene == S::FreeCamera) {
        show(A::FreeCamera,tr("Exit camera"));
    } else if (state.scene == S::ShotPower) {
        show(A::Confirm,tr("Confirm power"));
    }
    if (!view.canOrbit) return;
    if (view.orbiting && keys.center.shape != GlyphShape::Unbound) {
        prompt(c,keys,c.w-37,y,keys.center,tr("Center view"),true);
    } else {
        const char* label = tr("Orbit camera");
        const float reach = c.width(label,14);
        const float cx = c.w-37-reach-27;
        c.text(c.w-37,y,label,14,ivory,1,Face::Text,0,true);
        c.dot(cx,y,13,ink);
        c.d.AddCircle(c.p(cx,y),13*c.scale,ivory,0,1.2f*c.scale);
        c.text(cx,y,keys.style==PadStyle::Switch ? "R" : "RS",10,ivory,0.5f);
        for (int d : {-1,1})
            c.d.AddTriangleFilled(c.p(cx+20*d,y),c.p(cx+15*d,y-3.5f),c.p(cx+15*d,y+3.5f),ivory);
    }
}

void power(const Canvas& c,const Gauge& power,const Binding& keys) {
    const float center = c.w/2;
    const float x = center-300, y = 602;
    const auto colour = power.hard ? IM_COL32(255,119,87,255) : sea;
    const float unit = power.hard ? 200 : 100;
    const float length = 600*power.fraction;
    c.rect(x-24,y-28,648,138,IM_COL32(2,8,10,60),12);
    c.rect(x-24,y-32,648,138,night,12);
    c.outline(x-24,y-32,648,138,edge,12);
    c.line(x-10,y+3,x+610,y+3,opacity(gold,0.23f));
    c.text(x,y-14,tr("Shot power"),15,ivory,0,Face::Title);
    if (power.hard) c.text(center,y-14,tr("HARD"),12,colour,0.5f);
    char percent[20];
    std::snprintf(percent,sizeof(percent),"%.1f%%",power.fraction*unit);
    c.text(x+600,y-14,percent,17,colour,1);
    c.rect(x,y+20,600,16,IM_COL32(1,11,14,255),2);
    c.outline(x-1,y+19,602,18,IM_COL32(131,169,164,114),3);
    if (length>0) {
        c.rect(x,y+20,length,16,colour,1);
        c.shade(x,y+20,length,16,IM_COL32(255,255,255,40),IM_COL32(3,26,31,52));
    }
    for (int i=0; i<=20; ++i) {
        const float u = x+30*i;
        c.line(u,y+(i%5 ? 13.f : 8.f),u,y+16,i%5 ? muted : ivory,1.3f);
        if (i%5==0)
            c.text(u,y+50,std::to_string(i*int(unit)/20).c_str(),10.5f,
                   i==10 ? gold : muted,0.5f);
    }
    c.line(center,y+20,center,y+36,opacity(ivory,0.86f),1.5f);
    c.line(x+length,y+16,x+length,y+40,ivory,2.5f);
    c.d.AddTriangleFilled(c.p(x+length-5,y+10),c.p(x+length+5,y+10),c.p(x+length,y+17),ivory);
    if (power.banking) {
        float left = x;
        for (int i=0; i<2; ++i) {
            if (power.locked[i]<0 || power.maximum<=0) continue;
            const float accepted = float(power.locked[i])/float(power.maximum);
            const float at = x+600*accepted;
            const auto tint = i ? sea : gold;
            c.line(at,y+18,at,y+38,ink,5);
            c.diamond(at,y+28,7,ink);
            c.diamond(at,y+28,5,tint);
            std::snprintf(percent,sizeof(percent),"P%d  %.1f%%",i+1,100*accepted);
            c.diamond(left+6,y+81,4,tint);
            c.text(left+20,y+81,percent,14,tint);
            left += 156;
        }
    }
    if (keys.prompts.scene == S::ShotPower && power.active && power.seats) {
        if (!power.banking) prompt(c,keys,x,y+81,button(keys,A::CueContact),tr("Change power"));
        prompt(c,keys,x+600,y+81,button(keys,A::Confirm),tr("Confirm power"),true);
    } else if (power.locked[0]<0 && power.locked[1]<0) {
        c.diamond(center,y+81,4,colour);
        c.line(center-60,y+81,center-12,y+81,edge);
        c.line(center+12,y+81,center+60,y+81,edge);
    }
}

std::string displayName(const HudLabel& value) {
    if (value.kind==K::StageNumber) return std::string(tr("STAGE"))+" "+std::to_string(value.number);
    if (value.text.starts_with("-Ball Pocket "))
        return std::string(tr("-Ball Pocket"))+" "+std::to_string(value.number)+"-";
    std::string result = tr(value.text.c_str());
    if (!result.empty() && result.front()>='a' && result.front()<='z') result[0]-='a'-'A';
    return result;
}

void notice(const Canvas& c,const HudLabel& item,const std::string& message) {
    const bool foul = item.kind==K::Foul;
    const auto tint = opacity(foul ? IM_COL32(255,155,119,255) : gold,item.opacity);
    const auto split = message.find('\n');
    const std::string title = message.substr(0,split);
    std::string body = split == std::string::npos ? "" : message.substr(split+1);
    if (body.size()>4 && body.starts_with("- ") && body.ends_with(" -"))
        body = body.substr(2,body.size()-4);
    const float cap = item.kind==K::Notice ? 18 : 24;
    const float h = body.empty() ? 62 : 91;
    const float width = std::clamp(std::max(c.width(title.c_str(),cap,Face::Title),
                                              c.width(body.c_str(),15))+90,180.f,c.w*0.63f);
    const auto& b = item.bounds;
    const float cy = std::clamp(1.5f*(b.top+b.bottom+1),108.f,592.f);
    const float cx = c.w/2;
    c.rect(cx-width/2,cy-h/2,width,h,opacity(night,item.opacity),6);
    for (int side : {-1,1}) {
        c.line(cx-0.5f*width+10,cy+side*(h/2-5),cx+0.5f*width-10,cy+side*(h/2-5),opacity(edge,item.opacity));
        c.diamond(cx+side*(0.5f*width-20),cy,3.5f,tint);
    }
    c.text(cx,cy-(body.empty()? 1.f : 15.f),title.c_str(),cap,tint,0.5f,Face::Title,width-58);
    if (!body.empty()) c.text(cx,cy+16,body.c_str(),15,opacity(ivory,item.opacity),0.5f,Face::Text,width-40);
}

void drawLabels(const Canvas& c,const HudView& view) {
    const auto& labels = view.ui->labels;
    bool top = false;
    int players = 0;
    for (const auto& label : labels.items) {
        if (label.kind==K::PlayerName) ++players;
        if (label.bounds.top<46) top = true;
    }
    if (top) c.shade(0,0,c.w,114,IM_COL32(2,10,15,220),IM_COL32(2,10,15,0));
    for (const auto& label : labels.items) {
        const auto name = displayName(label);
        const auto* text = name.c_str();
        const auto& r = label.bounds;
        const float y = 45;
        const float x = c.w/2;
        switch (label.kind) {
        case K::Mode: {
            const float span = std::min(165.f,c.width(text,17,Face::Title)/2);
            for (int d : {-1,1}) {
                c.diamond(x+d*(span+14),y,3.5f,gold);
                c.line(x+d*(span+22),y,x+d*(span+61),y,edge);
            }
            c.text(x,y-1,text,17,ivory,0.5f,Face::Title,330,true);
            break;
        }
        case K::TotalTime:
        case K::StageTime: {
            const bool total = label.kind == K::TotalTime;
            const float cy = total ? 33 : 66;
            const auto tint = total ? gold : sea;
            c.rect(36,cy-11,3,22,tint,1);
            c.text(51,cy,text,11.5f,tint,0,Face::Text,64,true);
            c.text(126,cy,label.value.c_str(),16,ivory,0,Face::Text,180,true);
            break;
        }
        case K::PlayerName: {
            const bool right = players>1 && r.left+r.right>512;
            const float cy = players<=2 ? y : std::max(y,1.5f*(r.top+r.bottom));
            const float anchor = right ? c.w-38 : 38.f;
            c.rect(anchor-2,cy-15,4,30,label.number==2 ? sea : gold,1);
            c.text(anchor+(right ? -15 : 15),cy-1,text,20,ivory,right?1:0,Face::Title,275,true);
            break;
        }
        case K::TargetBall:
        case K::Free: {
            const float cy = players>1 ? 95 : y;
            c.text(c.w-88,cy-1,text,16,ivory,1,Face::Text,210,true);
            c.sphere(c.w-55,cy,label.number,19);
            break;
        }
        case K::BallInHand: {
            if (view.ui->power || view.ui->dialogs.count) break;
            const float left = c.w-c.width(text,15,Face::Title)-65;
            c.rect(left-26,607,c.w-left-4,37,night,19);
            c.sphere(left-7,625,0,8);
            c.text(left+9,624,text,15,gold,0,Face::Title);
            break;
        }
        case K::Indicator: {
            const auto tint = label.variant==HudLabelVariant::Red ? IM_COL32(255,118,101,255) :
                              label.variant==HudLabelVariant::Blue ? IM_COL32(90,177,255,255) : gold;
            if (label.iconKind==HudLabelIcon::DownOutlineArrow) {
                const float cx = c.w/2 + (r.left+r.right-511)*0.9375f;
                const float cy = 1.5f*(r.top+r.bottom+1);
                c.line(cx,cy-11,cx,cy+8,tint,4);
                c.line(cx-9,cy,cx,cy+9,tint,4);
                c.line(cx+9,cy,cx,cy+9,tint,4);
            } else {
                // The cue adjustment panel occupies the bottom left.
                const float dy = view.ui->shot.adjusting ? -110.f : 0.f;
                c.rect(34,605+dy,55+c.width(text,13),37,night,6);
                if (label.iconKind==HudLabelIcon::Camera) {
                    c.outline(46,616+dy,18,15,tint,3,2);
                    c.d.AddCircle(c.p(55,623.5f+dy),4.2f*c.scale,tint,0,1.5f*c.scale);
                } else c.d.AddTriangleFilled(c.p(49,615+dy),c.p(62,623+dy),c.p(49,631+dy),tint);
                c.text(76,623+dy,text,13,ivory);
            }
            break;
        }
        default: notice(c,label,name); break;
        }
    }
}

void drawEditor(const Canvas& c, const TableUI& ui) {
    const float x = c.w/2;
    if (std::any_of(ui.editor.begin(),ui.editor.end(),[](const auto& label){ return label.y==104; })) {
        c.rect(x-146,288,292,152,ink,9);
        c.outline(x-146,288,292,152,edge,9);
        c.line(x-116,364,x+116,364,edge);
    }
    for (const auto& label : ui.editor) {
        const auto* text = tr(label.key.c_str());
        const auto color = label.selected ? gold : muted;
        if (label.slot >= 0) {
            const auto name = std::string(text) + " 0" + std::to_string(label.slot);
            c.text(x-52,3*label.y+19,name.c_str(),16,ivory,1,Face::Text,98,true);
        } else if (label.y == 164) {
            std::string_view lines(text);
            int row = 0;
            while (!lines.empty()) {
                const auto end = lines.find('\n');
                const std::string line(lines.substr(0,end));
                c.text(x,512+row*34,line.c_str(),17,ivory,0.5f,Face::Text,510,true);
                if (end==std::string_view::npos) break;
                lines.remove_prefix(end+1);
                ++row;
            }
        } else {
            const bool files = label.y==104 || label.y==124;
            c.text(x,label.y*3+22,text,22,color,0.5f,Face::Title,files ? 250 : 540,true);
        }
    }
}

void cueAdjustment(const Canvas& c,const ShotInfo& shot,const Binding& keys) {
    constexpr float x = 112, y = 579, radius = 44;
    c.rect(33,512,309,133,night,10);
    c.outline(33,512,309,133,edge,10);
    c.sphere(x,y,0,radius);
    c.line(x-radius,y,x+radius,y,opacity(ink,0.4f));
    c.line(x,y-radius,x,y+radius,opacity(ink,0.4f));
    const float dx = x+shot.spinX*radius, dy = y-shot.spinY*radius;
    c.dot(dx,dy,6,ivory);
    c.dot(dx,dy,4.5f,IM_COL32(188,55,40,255));
    c.dot(dx,dy,1.5f,ivory);
    const float angle = shot.angle * 0.017453293f;
    const float co = std::cos(angle), si = std::sin(angle);
    const auto tint = shot.movingAngle ? gold : muted;
    c.d.PathArcTo(c.p(x,y),54*c.scale,4.712389f,6.283185f,32);
    c.d.PathStroke(tint,0,2*c.scale);
    c.d.AddTriangleFilled(c.p(x+49*co,y-49*si),c.p(x+60*co-5*si,y-60*si-5*co),
                          c.p(x+60*co+5*si,y-60*si+5*co),gold);
    c.key(184,544,button(keys,A::CueContact),keys.style,22);
    c.text(220,544,tr("Contact"),13,shot.movingPoint ? gold : ivory,0,Face::Text,110);
    c.key(184,576,button(keys,A::CueAngle),keys.style,22);
    c.text(220,576,tr("Cue angle"),13,shot.movingAngle ? gold : ivory,0,Face::Text,110);
    char value[24];
    std::snprintf(value,sizeof(value),"%d.%d°",shot.angleTenths/10,shot.angleTenths%10);
    c.text(220,610,value,20,tint);
}

void window(const Canvas& c,const Dialog& dialog,const Binding& keys) {
    // In a match the source is 512x240, with its own rectangles for labels,
    // choices and values. Use the moving edges of the original opening frame.
    constexpr float sx = 2.58f;
    const auto pos = [&](float x) { return c.w/2+(x-256)*sx; };
    const auto& frame = dialog.box;
    if (frame.left>frame.right || frame.top>frame.bottom) return;
    const float x = pos(frame.left), y = frame.top*3.f;
    const float w = (frame.right-frame.left+1)*sx, h = (frame.bottom-frame.top+1)*3.f;
    c.rect(x,y,w,h,IM_COL32(0,0,0,166));
    c.outline(x-1,y-1,w+2,h+2,IM_COL32(0,0,0,115),0,4);
    c.outline(x,y,w,h,IM_COL32(250,250,250,255),0,2.1f);
    if (!dialog.textVisible || dialog.textOpacity<=0) return;

    const bool pause = dialog.kind==DialogKind::Pause;
    const auto word = [&](const LayerRect& box,const char* str,float glow,
                          bool title=false,bool enabled=true) {
        if (box.right<box.left || !*str) return;
        const float centre = pos((box.left+box.right+1)*0.5f);
        const float mid = (box.top+box.bottom+1)*1.5f;
        const float cap = std::min(title ? 36.f : 32.5f,(box.bottom-box.top+1)*2.24f);
        str = tr(str);
        const float len = c.width(str,cap,Face::Dialog);
        if (len<=0) return;
        const float width = std::min((box.right-box.left+1)*sx-5,len*1.1f);
        const int light = enabled ? 150+int(105*glow) : 100;
        const auto color = opacity(IM_COL32(light,light,light,255),dialog.textOpacity);
        hud::draw(c.d,c.p(centre-width/2,mid-cap/2-1.f),str,cap*c.scale,
                  color,true,Face::Dialog,width/len);
    };
    word(dialog.titleBox,dialog.title,dialog.titleGlow,true);
    for (int i=0; i<dialog.rowCount; ++i) {
        const auto& row = dialog.rows[i];
        word(row.labelBox,row.label,row.glow,false,row.enabled);
        word(row.valueBox,row.value,row.glow,false,row.enabled);
    }

    // Controller guidance goes below the frame, clear of the selectable rows.
    const float baseline = std::min(678.f,(dialog.fullBox.bottom+1)*3.f+37);
    const bool back = pause || dialog.kind==DialogKind::QuitConfirm;
    prompt(c,keys,back ? c.w/2-220 : c.w/2-65,baseline,button(keys,A::Confirm),tr("Select"),false,15);
    if (back) prompt(c,keys,c.w/2+220,baseline,button(keys,A::Cancel),tr("Back"),true,15);
}
} // namespace

bool drawGameHud(ImDrawList& list,ImVec2 size) {
    const auto view = native::tableHud();
    if (!view.ui) return false;
    const Canvas c(list,size,bb_wide_aspect(size.x/size.y));
    const auto keys = input::detail::gameplaySnapshot();
    const float inset = (1.f-view.aperture)*0.5f;
    list.PushClipRect(c.p(c.w*inset,720*inset),c.p(c.w*(1-inset),720*(1-inset)),true);
    if (keys.prompts.scene!=S::Hidden && !view.ui->power)
        c.shade(0,600,c.w,120,IM_COL32(0,9,14,0),IM_COL32(0,9,14,203));
    for (const auto& mark : view.numbers) {
        const float x = c.w/2+mark.x, y = 360+mark.y;
        const float r = std::clamp(mark.radius,10.f,58.f);
        c.dot(x,y,r+1,ink);
        c.dot(x,y,r,ivory);
        c.text(x,y,std::to_string(mark.number).c_str(),r*1.16f,ink,0.5f,Face::Text,1.58f*r);
    }
    drawLabels(c,view);
    drawEditor(c,*view.ui);
    if (view.ui->demoPoints >= 0) {
        const auto score = std::to_string(view.ui->demoPoints) + " / " +
                           std::to_string(view.ui->demoGoal) + " " + tr("pts");
        c.text(c.w/2,80,score.c_str(),16,gold,0.5f,Face::Text,200,true);
    }
    drawTutorial(c,view.ui->tutorial);
    if (view.ui->shot.adjusting) cueAdjustment(c,view.ui->shot,keys);
    if (view.ui->power) power(c,view.gauge,keys);
    showPrompts(c,keys,view);
    const auto& dialogs = view.ui->dialogs;
    if (dialogs.count) {
        float open = 0;
        for (int i=0;i<dialogs.count;++i) open = std::max(open,dialogs.items[i].open);
        c.rect(0,0,c.w,720,opacity(IM_COL32(0,0,0,52),open));
        for (int i=0;i<dialogs.count;++i) {
            const auto& dialog = dialogs.items[i];
            // Any pad can answer at the end of a match. Pause belongs to one seat.
            if (dialog.kind==DialogKind::MatchEnd) window(c,dialog,input::detail::menuSnapshot());
            else window(c,dialog,keys);
        }
    }
    list.PopClipRect();
    return true;
}
} // namespace billiards::port
