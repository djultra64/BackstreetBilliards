// Native selection screens and title for Backstreet Billiards, by djultra64.
#include "frontend_hud.hpp"
#include "canvas.hpp"
#include "game_menus.hpp"
#include "language.hpp"
#include "native/display_options.hpp"
#include "native/gl.hpp"
#include "native/menu_frame.hpp"
#include "wide/bb_wide.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>

namespace billiards::port {
namespace {
using namespace native;
using namespace ui;
using i18n::tr;
using A = input::Action;
using Row = FrontendRowKind;

// Keep the type at the original height, with slightly more tracking on a
// wide screen. Only the empty space between columns expands with the window.
constexpr float pitch = 3.28f;
float left(const Canvas& c) { return (c.w-320*pitch)*0.215f; }
float column(const Canvas& c, float x) { return left(c)+pitch*x; }
float portraitX(const Canvas& c,float x) { return c.w*0.75f+(x-240)*3.f; }
float helpX(const Canvas& c,float x) { return 0.11f*(c.w-960)+x*3.f; }

float roomFor(const FrontendRow& row) {
    return row.values.empty() ? 570.f : std::max(30.f,(row.values.front().x-row.x-5)*pitch);
}

constexpr char vertex[] = R"GLSL(#version 330 core
uniform vec4 rect, crop;
out vec2 uv;
void main() {
    vec2 p = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    uv = crop.xy + p*crop.zw;
    gl_Position = vec4((rect.xy + p*rect.zw)*vec2(2,-2)+vec2(-1,1),0,1);
}
)GLSL";

constexpr char fragment[] = R"GLSL(#version 330 core
uniform sampler2D artwork;
uniform float light;
uniform int street;
uniform int look; // filterOptions: nearest, bilinear, enhanced, detail
in vec2 uv;
out vec4 pixel;

// Catmull-Rom using bilinear pairs in the middle of each axis. All taps
// refer to one layer of one picture, with a transparent premultiplied edge.
vec4 filterArt(vec2 at) {
    vec2 size = vec2(textureSize(artwork,0));
    vec2 p = at*size;
    vec2 center = floor(p-0.5)+0.5;
    vec2 t = p-center, q = t*t;
    vec2 lo = t*(-0.5+t*(1.0-0.5*t)), hi = 0.5*q*(t-1.0);
    vec2 mid = 1.0-lo-hi;
    vec2 w = t*(0.5+t*(2.0-1.5*t));
    vec2 a=(center-1.0)/size, b=(center+w/mid)/size, c=(center+2.0)/size;
    return lo.y*(lo.x*texture(artwork,a) + mid.x*texture(artwork,vec2(b.x,a.y))
                 + hi.x*texture(artwork,vec2(c.x,a.y)))
         + mid.y*(lo.x*texture(artwork,vec2(a.x,b.y)) + mid.x*texture(artwork,b)
                 + hi.x*texture(artwork,vec2(c.x,b.y)))
         + hi.y*(lo.x*texture(artwork,vec2(a.x,c.y)) + mid.x*texture(artwork,vec2(b.x,c.y))
                 + hi.x*texture(artwork,c));
}
void main() {
    vec4 c = look==0 ? texelFetch(artwork,ivec2(fract(uv)*vec2(textureSize(artwork,0))),0)
           : look==1 ? texture(artwork,uv) : clamp(filterArt(uv),0.0,1.0);
    if (street<0) {
        // The game's selection mark is added on black, with no alpha.
        pixel = vec4(c.rgb*light,0);
        return;
    }
    if (street!=0 && look>=2) {
        // Soften the checkerboard in the street photo without blurring
        // the portrait, the logo or the type drawn at the screen resolution.
        vec2 d = 0.57/vec2(textureSize(artwork,0));
        vec3 soft = (texture(artwork,uv+d).rgb + texture(artwork,uv-d).rgb
                  + texture(artwork,uv+vec2(-d.x,d.y)).rgb
                  + texture(artwork,uv+vec2(d.x,-d.y)).rgb)*0.25;
        c.rgb = mix(c.rgb,soft,look==2 ? 0.68 : 0.34);
    }
    pixel = vec4(min(c.rgb,c.aaa)*light,c.a);
}
)GLSL";

struct Artwork {
    GL gl;
    GLuint program = 0, vao = 0;
    GLuint textures[5]{};
    std::weak_ptr<const MenuImage> resident[5];
    GLint rect = 0, crop = 0, light = 0, street = 0, look = 0;
    bool ready = false, attempted = false;
    bool init() {
        if (attempted) return ready;
        attempted = true;
        if (!gl.load()) return false;
        program = gl.program(vertex,{fragment});
        if (!program) return false;
        rect = gl.GetUniformLocation(program,"rect");
        crop = gl.GetUniformLocation(program,"crop");
        light = gl.GetUniformLocation(program,"light");
        street = gl.GetUniformLocation(program,"street");
        look = gl.GetUniformLocation(program,"look");
        gl.GenVertexArrays(1,&vao);
        gl.GenTextures(5,textures);
        return ready = true;
    }

    void image(unsigned slot,const std::shared_ptr<const MenuImage>& source, float w,
               float x,float y,float width,float height,float level,
               TitleBlend blend=TitleBlend::Opaque,float u=0,float v=0,float du=1,float dv=1) {
        if (!source || level<=0) return;
        gl.BindTexture(GL_TEXTURE_2D,textures[slot]);
        if (resident[slot].lock()!=source) {
            gl.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,source->width,source->height,0,
                          GL_RGBA,GL_UNSIGNED_BYTE,source->pixels.data());
            gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
            gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
            gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,du>1 ? GL_REPEAT : GL_CLAMP_TO_EDGE);
            gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
            resident[slot] = source;
        }
        gl.BlendEquationSeparate(blend==TitleBlend::Subtract ? GL_FUNC_REVERSE_SUBTRACT : GL_FUNC_ADD,
                                 GL_FUNC_ADD);
        gl.BlendFuncSeparate(GL_ONE,blend==TitleBlend::Opaque ? GL_ONE_MINUS_SRC_ALPHA : GL_ONE,
                             GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
        gl.Uniform4f(rect,x/w,y/720.f,width/w,height/720.f);
        gl.Uniform4f(crop,u,v,du,dv);
        gl.Uniform1f(light,level);
        gl.DrawArrays(GL_TRIANGLE_STRIP,0,4);
    }

    bool draw(const MenuFrame& frame,const Canvas& c) {
        if (!init()) return false;
        StateGuard restore(gl);
        const auto dpi = ImGui::GetIO().DisplayFramebufferScale;
        gl.Clear(GL_COLOR_BUFFER_BIT);
        gl.Viewport(GLint(std::round(c.x0*dpi.x)),GLint(std::round(c.y0*dpi.y)),
                    GLsizei(std::round(c.w*c.scale*dpi.x)),GLsizei(std::round(720*c.scale*dpi.y)));
        gl.UseProgram(program);
        gl.BindVertexArray(vao);
        gl.Enable(GL_BLEND);
        gl.Uniform1i(street,0);
        gl.Uniform1i(look,native::tableOptions().filter);
        if (frame.title) {
            for (unsigned i=0; i<frame.layers.size(); ++i) {
                const auto& layer = frame.cover.layers[i];
                const auto& src = frame.layers[i];
                const float level = float(layer.brightness)/128;
                if (layer.id==TitleLayerId::Background) {
                    const float portion = 960.f/c.w;
                    image(i,src,c.w,0,0,c.w,720,level,layer.blend,0,0.41f*(1-portion),1,portion);
                } else if (layer.tileWidth!=layer.width) {
                    image(i,src,c.w,0,layer.y*3,c.w,layer.height*3,level,layer.blend,0,0,
                          c.w/float(layer.tileWidth*3),1);
                } else {
                    image(i,src,c.w,c.w/2+(layer.x-160)*3,layer.y*3,layer.width*3,
                          layer.height*3,level,layer.blend);
                }
            }
        } else if (frame.photo) {
            // The black bands and the street are one painting. Stretch only
            // that layer, never the portraits, letter outlines or pad symbols.
            gl.Uniform1i(street,1);
            image(0,frame.photo,c.w,0,0,c.w,720,frame.menu.photo.brightness/128.f);
            if (frame.portrait) {
                gl.Uniform1i(street,0);
                const auto& src = frame.menu.portrait;
                image(1,frame.portrait,c.w,portraitX(c,src.x),3*src.y,
                      3*src.width,3*src.height,src.brightness/128.f);
            }
            gl.Uniform1i(street,-1);
            const auto scratch = [&](const FrontendMark& m) {
                if (m.width<=0 || m.height<=0 || !m.brightness) return;
                image(2,frame.underline,c.w,column(c,m.x),m.y*3,m.width*pitch,m.height*3,
                      m.brightness/128.f,TitleBlend::Add,0,0,m.width/128.f);
            };
            for (const auto& echo : frame.menu.echoes) scratch(echo.mark);
            // The disc may underline a word with several adjacent sprites.
            // Replace the whole group once, using the localized advance.
            const auto& rows = frame.menu.rows;
            const auto row = std::find_if(rows.begin(),rows.end(),[](const auto& r) {
                return r.selected && r.kind==Row::Item;
            });
            if (row!=rows.end() && !frame.menu.marks.empty() &&
                (row->letters.empty() || std::strcmp(tr(row->text),row->text)!=0)) {
                auto mark = frame.menu.marks.front();
                const float span = c.width(tr(row->text),28,Face::Menu)*(row->letters.empty() && !i18n::language() ? .73f : .79f);
                mark.width = int(std::ceil((std::min(roomFor(*row),span)+6)/pitch));
                scratch(mark);
            } else {
                for (const auto& m : frame.menu.marks) scratch(m);
            }
        }
        return true;
    }

    void close() {
        if (ready) {
            gl.DeleteTextures(5,textures);
            gl.DeleteVertexArrays(1,&vao);
            gl.DeleteProgram(program);
        }
        *this = {};
    }
};
Artwork art;

constexpr ImU32 paper = IM_COL32_WHITE;

ImU32 brightness(int light) {
    const int v = std::clamp((light*255+64)/128,0,255);
    return IM_COL32(v,v,v,255);
}

// Match widths optically without changing the cap height or baseline.
void centred(const Canvas& c,float cx,float cy,const char* str,Face face,
             float cap,float width,ImU32 colour) {
    const float natural = c.width(str,cap,face);
    if (natural>0 && width>0)
        hud::draw(c.d,c.p(cx-width/2,cy-cap/2),str,cap*c.scale,colour,false,face,width/natural);
}

void cover(const Canvas& c,const TitleArt& title,const Binding& keys) {
    const float x = c.w/2;
    if (title.start>0) {
        // The original cycles between dark plum and a pink halo. Use a
        // slightly higher floor so that Start stays legible on small screens.
        const float fade = title.start/128.f, glow = title.startGlow/128.f;
        constexpr float y = 528, cap = 27, keyHeight = 33;
        const auto& start = button(keys,A::Start);
        const float gap = c.keyWidth(start,keyHeight)+30;
        const std::string label = tr("Press {start} to start");
        constexpr std::string_view token = " {start} ";
        const auto split = label.find(token);
        const std::string before = label.substr(0,split), after = label.substr(split+token.size());
        const float left = c.width(before.c_str(),cap,Face::Dialog);
        const float right = c.width(after.c_str(),cap,Face::Dialog);
        const float stretch = std::min(1.25f,548.f/std::max(1.f,left+right));
        const float keyX = x+(left-right)*stretch/2;
        const auto tint = IM_COL32(167+int(87*glow),52+int(74*glow),132+int(94*glow),255);
        auto phrase = [&](const char* text,float cx,float width) {
            for (float i : {11.f,6.f,3.f})
                for (float sign : {-1.f,1.f})
                    centred(c,cx,y+sign*i,text,Face::Dialog,cap,width+2*i,
                            opacity(IM_COL32(205,14,163,38),glow*fade));
            centred(c,cx,y,text,Face::Dialog,cap,width,opacity(tint,fade));
        };
        phrase(before.c_str(),keyX-(gap+left*stretch)/2,left*stretch);
        phrase(after.c_str(),keyX+(gap+right*stretch)/2,right*stretch);
        c.key(keyX-gap/2+15,y,start,keys.style,keyHeight);
    }
    centred(c,x,588,"©1998 ASCII Entertainment Software,Inc.",Face::Credits,24,654,
            brightness(title.credits[0]));
    centred(c,x,626,"©1998 argent",Face::Credits,24,209,brightness(title.credits[1]));
}

void scrollArrow(const Canvas& c,float x,float y,float dir,ImU32 colour) {
    c.line(x,y-16*dir,x,y+15*dir,colour,4.3f);
    c.line(x-8,y+1*dir,x,y+15*dir,colour,4.3f);
    c.line(x+8,y+1*dir,x,y+15*dir,colour,4.3f);
}

// The original words were painted individually. Re-typeset each measured
// letter, including the differing heights within STORY, TECHNICAL, etc.
// Small optical margins prevent neighbouring ink boxes touching in HD.
void lettering(const Canvas& c,const char* str,const std::vector<FrontendBox>& boxes,
               int x,int y,int light,bool heading=false,bool player=false,float available=0) {
    if (!*str || light<=0) return;
    const auto face = heading ? Face::Display : Face::Menu;
    const auto colour = brightness(light);
    const auto at = [&](float u) { return player ? portraitX(c,u) : column(c,u); };
    // The original boxes are per English glyph. Localized rows share their
    // baseline and their starting position, but get a single UTF-8 run.
    const auto* translated = tr(str);
    if (std::strcmp(translated,str)!=0) {
        const float cap = heading ? 54.f : 28.f;
        const float width = available>0 ? available : heading ? c.w-2*column(c,34) : 570.f;
        const float natural = c.width(translated,cap,face);
        const float stretch = std::min(heading ? .72f : .79f,width/std::max(natural,1.f));
        hud::draw(c.d,c.p(at(x),3*y+(heading ? 6 : 9)),translated,cap*c.scale,
                  colour,false,face,stretch);
        return;
    }
    const auto n = std::count_if(str,str+std::strlen(str),[](char ch){return ch!=' ';});
    if (size_t(n)!=boxes.size()) {
        const float height = heading ? 57.f : 28.f;
        hud::draw(c.d,c.p(at(x),3*y+(heading ? 3 : 9)),str,height*c.scale,
                  colour,false,face,heading ? 0.66f : 0.73f);
        return;
    }
    size_t i = 0;
    for (std::string_view rest(str); !rest.empty();) {
        if (rest.front()==' ') { rest.remove_prefix(1); continue; }
        const auto word = rest.substr(0,rest.find(' '));
        rest.remove_prefix(word.size());
        // Pixel quantisation matters on a six-pixel letter. Share a fraction
        // of each word's width according to the font's natural advances. This
        // separates e.g. N and I in TECHNICAL without making all rows uniform.
        const float first = boxes[i].x;
        const auto& end = boxes[i+word.size()-1];
        const float span = end.x+end.width-first;
        const auto advance = [&](char ch) {
            const char one[]{ch,0};
            return hud::measure(one,10,face);
        };
        float total = 0;
        for (const char ch : word) total += advance(ch);
        float pen = first;
        for (const unsigned char ch : word) {
            const auto& b = boxes[i++];
            const float next = pen+span*advance(ch)/std::max(1.f,total);
            const float blend = heading ? 0.12f : 0.42f;
            const float gap = std::min(b.width*0.09f,heading ? 0.19f : 0.39f);
            const float l = at(std::lerp(float(b.x),pen,blend)+gap);
            const float r = at(std::lerp(float(b.x+b.width),next,blend)-gap);
            pen = next;
            if (r<0 || l>=c.w) continue;
            float top = b.y*3.f, height = b.height*3.f;
            if (!heading && b.height>=7) {
                top += (y+3-b.y)*0.79f+0.6f;
                height += (10-b.height)*0.79f-1.2f;
            }
            hud::letter(c.d,face,ch,c.p(l,top),c.p(r,top+height),colour);
        }
    }
}

void listMenu(const Canvas& c,const MenuFrame& frame) {
    const auto& menu = frame.menu;
    for (const auto& echo : menu.echoes)
        lettering(c,echo.text,echo.letters,echo.x,echo.y,echo.brightness);
    lettering(c,menu.title,menu.titleLetters,menu.titleX,menu.titleY,menu.titleBrightness,true);
    for (const auto& row : menu.rows) {
        const bool subtitle = row.kind==Row::Heading;
        const bool player = subtitle && menu.portrait.present;
        const float room = subtitle ? 0 : roomFor(row);
        lettering(c,row.text,row.letters,row.x,row.y,row.brightness,subtitle&&!player,player,room);
        for (const auto& value : row.values)
            lettering(c,value.text.c_str(),value.letters,value.x,row.y,value.brightness);
        if (row.checked) {
            const float x = column(c,row.x-7), y = (row.y+8)*3;
            const auto red = opacity(IM_COL32(255,28,26,255),row.brightness/128.f);
            c.line(x-9,y-1,x-2,y+7,red,4);
            c.line(x-2,y+7,x+10,y-12,red,4);
        }
    }
    for (auto* arrow : {&menu.arrowUp,&menu.arrowDown}) {
        if (arrow->brightness)
            scrollArrow(c,column(c,arrow->x+arrow->width*0.5f),3*(arrow->y+arrow->height*0.5f),
                        arrow==&menu.arrowUp ? -1.f : 1.f,brightness(arrow->brightness));
    }
}

// The original uses a proportional sans below the photo. Fit each text run
// to its measured advances. Substitute the current device at the two button
// codes and let wider key names move the rest of the line along.
void widget(const Canvas& c,const FrontendText& item,const Binding& keys,bool centredLine=false) {
    constexpr float cap = 26.5f, h = 35.f;
    const auto& text = item.text;
    if (text.empty() || item.pen.size()!=text.size()) return;
    float cy = (item.y+6.1f)*3;
    if (i18n::language()) {
        if (text.find('\xb4')!=std::string::npos && text.find('\xb3')!=std::string::npos) {
            const auto& accept = button(keys,A::Confirm);
            const auto& cancel = button(keys,A::Cancel);
            constexpr float labelCap = 21;
            const float width = c.keyWidth(accept,h)+c.keyWidth(cancel,h)+62+
                c.width(tr("Select"),labelCap)+c.width(tr("Cancel"),labelCap);
            float left = (c.w-width)*.5f;
            left += prompt(c,keys,left,cy,accept,tr("Select"),false,labelCap)+44;
            prompt(c,keys,left,cy,cancel,tr("Cancel"),false,labelCap);
            return;
        }
        const auto last = text.find_last_not_of(" \xb9");
        if (last==std::string::npos) return;
        const auto key = text.substr(0,last+1);
        const std::string message = tr(key.c_str());
        const bool arrow = text.find('\xb9')!=std::string::npos;
        const bool answer = key=="Yes" || key=="No" || key=="YES" || key=="NO";
        const float left = centredLine ? (c.w-960)*0.5f+item.x*3.f : helpX(c,item.x);
        const float maxWidth = answer ? (key.size()==2 ? 54.f : 75.f) : c.w-left-62;
        for (size_t i=0; i<message.size();) {
            const auto end = std::min(message.size(),message.find('\n',i));
            const auto run = message.substr(i,end-i);
            const float natural = c.width(run.c_str(),cap,Face::Menu);
            const float scale = std::min(1.f,maxWidth/std::max(1.f,natural));
            hud::draw(c.d,c.p(left,cy-cap/2),run.c_str(),cap*c.scale,paper,false,Face::Menu,scale);
            if (arrow && end==message.size()) scrollArrow(c,left+natural*scale+19,cy,1,paper);
            cy += std::max(12,item.lineHeight)*3.f;
            i = end+1;
        }
        return;
    }
    size_t first = 0;
    while (first<text.size()) {
        const auto last = std::min(text.size(),text.find('\n',first));
        // Two small passes keep changing controller names centred.
        const auto line = [&](float x,bool paint) {
            for (auto i=first; i<last;) {
                const auto code = static_cast<unsigned char>(text[i]);
                if (code==0xB3 || code==0xB4) {
                    const auto& key = button(keys,code==0xB4 ? A::Confirm : A::Cancel);
                    if (paint) c.key(x+1,cy,key,keys.style,h);
                    x += c.keyWidth(key,h)+2;
                    ++i;
                } else if (code==0xB9) {
                    if (paint) scrollArrow(c,x+13,cy,1,paper);
                    x += 26;
                    ++i;
                } else {
                    const auto start = i++;
                    while (i<last && static_cast<unsigned char>(text[i])<128) ++i;
                    const std::string run = text.substr(start,i-start);
                    const float len = c.width(run.c_str(),cap,Face::Menu);
                    const float tail = i==last ? c.width(run.c_str()+run.size()-1,cap,Face::Menu) : 0;
                    const float width = (item.pen[i-(i==last)]-item.pen[start])*3.f+tail;
                    const float factor = len>0 ? std::clamp(width/len,0.86f,1.1f) : 1;
                    if (paint) hud::draw(c.d,c.p(x,cy-cap/2),run.c_str(),cap*c.scale,
                                         paper,false,Face::Menu,factor);
                    x += len*factor;
                }
            }
            return x;
        };
        const float x = centredLine ? (c.w-960)*0.5f+item.x*3.f : helpX(c,item.x);
        const bool buttons = text.find_first_of("\xb4\xb3",first)<last;
        line(buttons ? (c.w-line(0,false))/2 : x,true);
        cy += std::max(12,item.lineHeight)*3.f;
        first = last+1;
    }
}

void notice(const Canvas& c,const MenuNotice& note,const Binding& keys,bool autoload) {
    widget(c,note.body,keys,autoload);
    widget(c,note.statusText,keys,autoload);
    if (!note.question) return;
    widget(c,note.yes,keys,true);
    widget(c,note.no,keys,true);
    if (note.answer>=0) {
        const auto& b = note.choice;
        const float x = (c.w-960)/2+b.x*3, y = b.y*3;
        c.outline(x-1.5f,y,b.width*3+3,b.height*3,paper,1.5f,2.25f);
    }
}

void records(const Canvas& c,const MenuFrame& frame) {
    const float cx = c.w/2;
    const auto tone = brightness(frame.menu.titleBrightness);
    const auto centre = [&](float x) { return cx+(x-160)*3.48f; };
    centred(c,cx,120,tr(frame.menu.title),Face::Menu,29,197,tone);
    for (int i=0; i<3; ++i)
        centred(c,centre(kRecordColumnX[i]+27),3*(kRecordHeaderY+8),tr(kRecordColumns[i]),
                Face::Menu,28,213,tone);
    for (int i=0; i<6; ++i) {
        const float y = 3*(kRecordRowY[i]+8);
        centred(c,centre(37),y,tr(kRecordRows[i]),Face::Dialog,22,i ? 74 : 104,tone);
        for (int j=0; j<3; ++j) {
            const int time = frame.times[j][i];
            char value[32]{};
            std::snprintf(value,sizeof(value),"%02d' %02d\" %02d",time/6000,time/100%60,time%100);
            const float columnX = centre(kRecordColumnX[j]+32);
            centred(c,columnX,y,value,Face::Menu,27,205,tone);
            if (j<2) c.text(columnX+142,y,"/",22,tone,0.5f,Face::Dialog);
        }
    }
    centred(c,cx,3*(kRecordExitY+8),tr(kRecordExit),Face::Dialog,23,363,tone);
}

void selection(const Canvas& c,const MenuFrame& frame,const Binding& keys) {
    if (frame.kind==MenuPageKind::Records) {
        records(c,frame);
        return;
    }
    const bool autoload = frame.kind==MenuPageKind::AutoLoad;
    if (!autoload) listMenu(c,frame);
    if (frame.notice.present) {
        notice(c,frame.notice,keys,autoload);
    } else if (!autoload) {
        const auto& menu = frame.menu;
        if (!menu.rows.empty() && menu.rows.back().selected &&
            std::string_view(menu.rows.back().text)=="QUIT GAME") {
            c.text(helpX(c,12),548,tr("Close Backstreet Billiards."),26.5f,paper,0,Face::Menu,c.w-140);
        } else widget(c,menu.descriptionText,keys);
        widget(c,menu.promptText,keys,true);
    }
}

} // namespace

bool drawFrontend(ImDrawList& list, ImVec2 size) {
    const auto frame = withPortRows(native::currentMenu());
    if (!frame) return false;
    const Canvas c(list,size,bb_wide_aspect(size.x/size.y));
    if (!art.draw(*frame,c)) return false;
    const auto keys = input::detail::menuSnapshot();
    list.PushClipRect(c.p(0,0),c.p(c.w,720),true);
    if (frame->title) cover(c,frame->cover,keys);
    else selection(c,*frame,keys);
    list.PopClipRect();
    return true;
}

bool drawStreet(ImDrawList& list, ImVec2 size) {
    MenuFrame background;
    background.photo = native::streetImage();
    if (!background.photo) return false;
    background.menu.photo.brightness = 128;
    return art.draw(background,Canvas(list,size,bb_wide_aspect(size.x/size.y)));
}

void closeFrontend() { art.close(); }

} // namespace billiards::port
