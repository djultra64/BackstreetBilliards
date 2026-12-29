// Backstreet Billiards native table renderer by djultra64.
#include "snapshot.hpp"
#include "gl.hpp"
#include "shaders.hpp"
#include "texture.hpp"
#include "world.hpp"
#include "wide/bb_wide.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <numbers>
#include <unordered_map>

namespace billiards::native {
namespace {

static_assert(int(Surface::Cloth) == 1 && int(Surface::Guide) == 14);

struct Program {
    GLuint id = 0;
    GLint view, lens, world, eye, table, count, balls, layer, material, window, surface, fabric, style;
    GLint light, lightColour, ambient, lit, filter, local, sphere, body, mark, decal, limits;
    void init(const GL& gl, GLuint program) {
        id = program;
        auto location = [&](const char* name) { return gl.GetUniformLocation(id,name); };
        view = location("uView"); lens = location("uLens"); world = location("uWorld");
        fabric = location("uFabric"); style = location("uStyle");
        eye = location("uEye"); table = location("uTable"); count = location("uBallCount");
        balls = location("uBalls[0]"); layer = location("uLayer"); material = location("uMaterial");
        window = location("uWindow"); surface = location("uSurface"); filter = location("uFilter");
        light = location("uLight"); lightColour = location("uLightColour");
        ambient = location("uAmbient"); lit = location("uLit");
        local = location("uLocal"); sphere = location("uSphere"); body = location("uBody");
        mark = location("uMark"); decal = location("uDecal"); limits = location("uLimits");
        gl.UseProgram(id);
        gl.Uniform1i(location("uVRAM"),0);
    }
};

struct Buffer {
    GLuint vao = 0, vbo = 0;
    void init(const GL& gl) {
        gl.GenVertexArrays(1, &vao);
        gl.GenBuffers(1, &vbo);
        gl.BindVertexArray(vao);
        gl.BindBuffer(GL_ARRAY_BUFFER, vbo);
        auto attr = [&](GLuint i, int n, GLenum type, bool normalized, std::size_t offset) {
            gl.VertexAttribPointer(i, n, type, normalized, sizeof(Vertex),
                                   reinterpret_cast<const void*>(offset));
            gl.EnableVertexAttribArray(i);
        };
        attr(0, 3, GL_FLOAT, false, offsetof(Vertex,position));
        attr(1, 3, GL_FLOAT, false, offsetof(Vertex,normal));
        attr(2, 2, GL_FLOAT, false, offsetof(Vertex,uv));
        attr(3, 4, GL_UNSIGNED_BYTE, true, offsetof(Vertex,color));
        attr(4, 4, GL_UNSIGNED_BYTE, false, offsetof(Vertex,uvMin));
    }
    void bind(const GL& gl, const std::vector<Vertex>& v, bool dynamic = false) {
        if (!vao) init(gl);
        gl.BindVertexArray(vao);
        gl.BindBuffer(GL_ARRAY_BUFFER, vbo);
        gl.BufferData(GL_ARRAY_BUFFER, GLsizeiptr(sizeof(Vertex)*v.size()), v.data(),
                      dynamic ? GL_STREAM_DRAW : GL_STATIC_DRAW);
    }
    void release(const GL& gl) {
        gl.DeleteBuffers(1,&vbo);
        gl.DeleteVertexArrays(1,&vao);
        *this = {};
    }
};
struct StoredMesh { Buffer buffer; std::weak_ptr<const Mesh> model; };

void matrix(const GL& gl, GLint loc, const Mat3& a) {
    float m[9];
    for (int r=0; r<3; ++r)
        for (int c=0; c<3; ++c) m[3*c+r] = float(a.m[r][c]);
    gl.UniformMatrix3fv(loc,1,GL_FALSE,m);
}

void matrix(const GL& gl, GLint loc, const Affine& a) {
    float m[16]{};
    for (int r=0; r<3; ++r)
        for (int c=0; c<3; ++c) m[4*c+r] = float(a.r.m[r][c]);
    m[12]=float(a.t.x); m[13]=float(a.t.y); m[14]=float(a.t.z); m[15]=1;
    gl.UniformMatrix4fv(loc,1,GL_FALSE,m);
}

void vector(const GL& gl, GLint loc, Vec3 v) {
    gl.Uniform3f(loc,float(v.x),float(v.y),float(v.z));
}

Mat3 rotation(const TrajectoryRoll& roll) {
    const auto [x,y,z] = roll.axis;
    const double c = std::cos(roll.radians), s = std::sin(roll.radians), q = 1-c;
    return {{{c+x*x*q, x*y*q-z*s, x*z*q+y*s},
             {x*y*q+z*s, c+y*y*q, y*z*q-x*s},
             {x*z*q-y*s, y*z*q+x*s, c+z*z*q}}};
}

std::vector<Vertex> unitSphere() {
    constexpr int slices = 64, stacks = 36;
    auto at = [](int i, int j) {
        const double a = std::numbers::pi * 2 * i / slices;
        const double b = std::numbers::pi * (double(j)/stacks - 0.5);
        Vertex v{};
        v.position[0] = float(std::cos(a)*std::cos(b));
        v.position[1] = float(std::sin(b));
        v.position[2] = float(std::sin(a)*std::cos(b));
        return v;
    };
    std::vector<Vertex> points;
    points.reserve(slices*stacks*6);
    for (int j=0; j<stacks; ++j) for (int i=0; i<slices; ++i) {
        const auto a=at(i,j), b=at(i+1,j), c=at(i,j+1), d=at(i+1,j+1);
        if (j) points.insert(points.end(),{a,c,b});
        if (j+1 < stacks) points.insert(points.end(),{b,c,d});
    }
    return points;
}

// Average the actual pigment of the bed, away from the borders of each
// piece. The palette varies by room. The source texels then supply subtle
// mottling on top of the fine cloth fibres instead of enlarged dithering.
Vec3 clothColour(const Snapshot& frame) {
    if (frame.scene.table.type==0) return {0.049,0.431,0.36};
    Vec3 sum{};
    unsigned n = 0;
    for (const auto& instance : frame.scene.instances) {
        if (instance.part != Part::Table || !instance.mesh) continue;
        const auto& mesh = *instance.mesh;
        for (const auto& batch : mesh.batches) {
            const auto& m = batch.material;
            if (m.surface != Surface::Cloth || !m.textured || m.depth()>1) continue;
            const int pack = 4>>m.depth(), bits = 16/pack;
            for (unsigned i=batch.first; i+2<batch.first+batch.count; i+=3) {
                const auto* v = &mesh.vertices[i];
                const int u = int((v[0].uv[0]+v[1].uv[0]+v[2].uv[0])/3.f) & 255;
                const int t = int((v[0].uv[1]+v[1].uv[1]+v[2].uv[1])/3.f) & 255;
                const auto word = frame.vram[(m.pageY()+t)*1024 + ((m.pageX()+u/pack)&1023)];
                const int index = (word>>((u%pack)*bits)) & ((1<<bits)-1);
                const auto rgb = frame.vram[m.clutY()*1024 + ((m.clutX()+index)&1023)];
                if (!rgb) continue;
                sum = sum + Vec3{double(rgb&31),double((rgb>>5)&31),double((rgb>>10)&31)};
                ++n;
            }
        }
    }
    return n ? sum*(1./(n*31.)) : Vec3{0.12,0.38,0.31};
}

struct View {
    Camera camera;
    std::array<CuePose,2> cues;
    Affine aim; // of the guide, after the first cue
    int fill = 0;
    TableBounds table;
    float widen = 1, offsetY = 0;
    Vec3 felt;
    int count = 0;
    std::array<Ball,16> balls;
    GLfloat centres[16*4]{};
    explicit View(const Snapshot& frame, const Motion* next, float aspect, double t,
                  std::optional<int> power, const Orbit& orbit)
        : camera(frame.scene.camera), cues(frame.cues), table(frame.scene.table), widen(aspect*0.75f) {
        felt = clothColour(frame);
        if (frame.hasCamera)
            camera = turnedCamera(frame.scene.camera,
                                  next ? between(frame.view,next->view,t) : frame.view,orbit);
        if (next)
            for (std::size_t i=0; i<cues.size(); ++i) cues[i] = between(cues[i],next->cues[i],t);
        if (cues[0].valid && frame.aimed.valid) {
            aim.r = video::aroundY(cues[0].yaw-frame.aimed.yaw);
            aim.t = cues[0].centre - aim.r*frame.aimed.centre;
        }
        // In the locked top-down view the console left space above the bed
        // for text and put the near rail under the action prompts. The new
        // HUD has its own safe area on both sides of the playing field.
        if (std::abs(camera.view.r.m[2][1])>0.996 && !frame.hasCamera && table.valid) {
            const auto& p = camera.projection;
            const Vec3 center = camera.view.r * Vec3{0,table.bedY,0} + camera.view.t;
            if (center.z>1) offsetY = -float(p.ofy + p.h*center.y/center.z);
        }
        fill = power && frame.gauge.maximum > 0
            ? *power * 256 / frame.gauge.maximum : frame.gauge.fill;
        for (const auto& ball : frame.balls) {
            if (count >= int(balls.size())) break;
            Ball& b = balls[count];
            b = ball;
            if (t > 0.0 && frame.moving) {
                TrajectoryPosition p;
                TrajectoryRoll roll;
                if (sampleTrajectory(frame.trajectory, b.index, t, p))
                    b.centre = {p.x,p.y,p.z};
                if (sampleTrajectoryRoll(frame.trajectory, b.index, t, roll))
                    b.rotation = rotation(roll)*b.rotation;
            } else if (next && !frame.moving) b.centre = between(b.centre,next->balls[b.index],t);
            centres[4*count] = float(b.centre.x);
            centres[4*count+1] = float(b.centre.y);
            centres[4*count+2] = float(b.centre.z);
            centres[4*count+3] = float(b.radius);
            ++count;
        }
    }

    void numbers(std::vector<NumberTag>& out) const {
        const auto& lens = camera.projection;
        for (int i=0; i<count; ++i) {
            const auto& ball = balls[i];
            if (ball.index<1 || ball.index>15 || ball.deep) continue;
            const Vec3 eye = camera.view.r * ball.centre + camera.view.t;
            if (eye.z<=ball.radius) continue;
            const auto k = lens.h / eye.z;
            out.push_back({ball.index, float((k*eye.x+lens.ofx)*1.875),
                           float((k*eye.y+lens.ofy+offsetY)*3.0),
                           float(k*kNumberDisc*1.875),float(eye.z)});
        }
        std::sort(out.begin(),out.end(),[](const auto& a,const auto& b) { return a.depth>b.depth; });
    }

    void project(const GL& gl, const Program& prog, const Projection& p) const {
        const float x = 1.f/(256*widen), y = -1.f/120;
        gl.Uniform4f(prog.lens,float(p.h)*x,float(p.h)*y,float(p.ofx)*x,float(p.ofy+offsetY)*y);
    }
    void use(const GL& gl, const Program& prog, int filter) const {
        gl.UseProgram(prog.id);
        matrix(gl,prog.view,camera.view);
        project(gl,prog,camera.projection);
        vector(gl,prog.eye,camera.eye);
        vector(gl,prog.fabric,felt);
        gl.Uniform1i(prog.style,int(table.type));
        gl.Uniform4f(prog.table,float(table.playX),float(table.playZ),
                     float(table.bedY),float(table.bedY-table.ballY));
        gl.Uniform1i(prog.count,count);
        if (count) gl.Uniform4fv(prog.balls,count,centres);
        gl.Uniform1i(prog.filter,filter);
    }
};

class Renderer {
    GL gl;
    Program solid, ball;
    Targets targets;
    GLuint vram = 0;
    Buffer dynamic, sphere;
    GLsizei sphereSize = 0;
    std::uint64_t uploaded = 0;
    std::unordered_map<std::uint64_t,StoredMesh> geometry;
    std::vector<Vertex> scratch, shadow;
    bool loaded = false, failed = false;
    GLint maxSamples = 1, maxSize = 0, viewportLimit[2]{};
    int blendMode = -10;

    bool init() {
        GLuint id = gl.program(shaders::geometry,{shaders::version, textureGLSL, shaders::material});
        if (!id) return false;
        solid.init(gl,id);
        id = gl.program(shaders::sphere,{shaders::version,textureGLSL,shaders::enamel});
        if (!id) return false;
        ball.init(gl,id);
        const auto positions = unitSphere();
        sphere.bind(gl,positions);
        sphereSize = GLsizei(positions.size());
        gl.GenTextures(1,&vram);
        gl.BindTexture(GL_TEXTURE_2D,vram);
        gl.TexImage2D(GL_TEXTURE_2D,0,GL_R16UI,1024,512,0,GL_RED_INTEGER,GL_UNSIGNED_SHORT,nullptr);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        gl.TexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        gl.GetIntegerv(GL_MAX_SAMPLES,&maxSamples);
        gl.GetIntegerv(GL_MAX_RENDERBUFFER_SIZE,&maxSize);
        gl.GetIntegerv(GL_MAX_VIEWPORT_DIMS,viewportLimit);
        return true;
    }

    void blend(int mode) {
        if (blendMode == mode) return;
        blendMode = mode;
        gl.set(GL_BLEND,mode != -2);
        if (mode == -2) return;
        GLenum factor = mode == 1 || mode == 2 || mode == 3 ? GL_ONE : GL_ONE_MINUS_SRC_ALPHA;
        gl.BlendEquationSeparate(mode == 2 ? GL_FUNC_REVERSE_SUBTRACT : GL_FUNC_ADD,GL_FUNC_ADD);
        gl.BlendFuncSeparate(GL_SRC_ALPHA,factor,GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
    }

    void surface(const Material& m, bool overlay) {
        const int semi = m.semi;
        blend(m.surface == Surface::CueShadow ? -1 :
              (semi >= 0 || overlay || m.textured) ? semi : -2);
        gl.Uniform4f(solid.material,float(m.texpage),float(m.clut),
                     m.textured ? (m.raw ? 2.f : 1.f) : 0.f,float(semi));
        gl.Uniform1i(solid.surface,int(m.surface));
        gl.Uniform1i(solid.lit,m.lit);
    }

    void bindMesh(const std::shared_ptr<const Mesh>& mesh) {
        auto& entry = geometry[mesh->id];
        if (entry.model.expired()) {
            entry.buffer.bind(gl,mesh->vertices);
            entry.model = mesh;
        } else gl.BindVertexArray(entry.buffer.vao);
    }

    void drawDynamic(const std::vector<Vertex>& vertices, const std::vector<Batch>& batches,
                     const Affine& world) {
        if (batches.empty()) return;
        dynamic.bind(gl,vertices,true);
        matrix(gl,solid.world,world);
        for (const auto& batch : batches) {
            surface(batch.material,false);
            gl.DrawArrays(GL_TRIANGLES,GLint(batch.first),GLsizei(batch.count));
        }
    }

    void models(const View& view, const Scene& scene, int filter, bool transparent) {
        view.use(gl,solid,filter);
        gl.Uniform1i(solid.layer,0);
        gl.Uniform1ui(solid.window,scene.textureWindow);
        gl.Enable(GL_DEPTH_TEST);
        gl.DepthMask(!transparent);
        gl.Enable(GL_CULL_FACE);
        for (const auto& instance : scene.instances) {
            if (!instance.mesh || dot(instance.inward,view.camera.eye) < instance.plane) continue;
            bool bound = false;
            for (const auto& batch : instance.mesh->batches) {
                if ((batch.material.semi >= 0) != transparent) continue;
                if (!bound) {
                    bindMesh(instance.mesh);
                    const bool cue = instance.part == Part::Cue && view.cues[instance.index].valid;
                    matrix(gl,solid.world,cue ? view.cues[instance.index].world() : instance.world);
                    // The room has a lens of its own.
                    const bool shared = instance.part != Part::Room &&
                                        instance.projection.h == scene.camera.projection.h;
                    view.project(gl,solid,shared ? view.camera.projection : instance.projection);
                    matrix(gl,solid.light,instance.light.direction);
                    matrix(gl,solid.lightColour,instance.light.source);
                    vector(gl,solid.ambient,instance.light.ambient);
                    bound = true;
                }
                surface(batch.material,false);
                gl.DrawArrays(GL_TRIANGLES,GLint(batch.first),GLsizei(batch.count));
            }
        }
        gl.Disable(GL_CULL_FACE);
        if (!transparent) return;
        view.project(gl,solid,view.camera.projection);
        shadow.clear();
        for (const auto& item : scene.shadows) {
            Vec3 corners[4];
            std::copy(std::begin(item.corners),std::end(item.corners),corners);
            if (item.follows && view.cues[0].valid) item.place(view.cues[0],corners);
            layCueShadow(scene.table,corners,item.rgb,shadow);
        }
        Material dark;
        dark.semi = 2;
        dark.surface = Surface::CueShadow;
        if (!shadow.empty()) drawDynamic(shadow,{{0,std::uint32_t(shadow.size()),dark}},{});
        drawDynamic(scene.effectVertices,scene.effects,view.aim);
    }

    void billiards(const View& view, const Snapshot& frame, int filter) {
        view.use(gl,ball,filter);
        gl.BindVertexArray(sphere.vao);
        gl.Enable(GL_CULL_FACE);
        gl.FrontFace(GL_CCW);
        gl.Enable(GL_DEPTH_TEST);
        gl.DepthMask(GL_TRUE);
        blend(-2);
        auto draw = [&](Vec3 p, double radius, std::uint16_t word, float ghost) {
            gl.Uniform4f(ball.sphere,float(p.x),float(p.y),float(p.z),float(radius));
            gl.Uniform4f(ball.body,(word & 31)/31.f, (word>>5 & 31)/31.f,(word>>10 & 31)/31.f,ghost);
            gl.DrawArrays(GL_TRIANGLES,0,sphereSize);
        };
        for (int i=0; i<view.count; ++i) {
            const Ball& b = view.balls[i];
            if (b.deep) continue;
            const auto& mark = b.mark;
            const auto& rect = mark.texture;
            matrix(gl,ball.local,video::transpose(b.rotation));
            gl.Uniform4f(ball.mark,float(mark.pattern),float(mark.limit),float(rect.tpage),float(rect.clut));
            gl.Uniform4f(ball.decal,float(mark.centreU),float(mark.centreV),
                         float(mark.scaleU),float(mark.scaleV));
            gl.Uniform4f(ball.limits,float(rect.u),float(rect.v),
                         float(rect.u+rect.width-1),float(rect.v+rect.height-1));
            draw(b.centre,b.radius,b.body[2],0);
        }
        gl.DepthMask(GL_FALSE);
        blend(-1);
        // Original ghost centres are time samples, some nearly coincident
        // from the shooter's point of view. Draw a thin guide and a single
        // translucent contact sphere rather than accumulating white discs.
        if (!frame.ghosts.empty()) {
            const auto* lead = &frame.ghosts.front();
            for (const auto& b : frame.ghosts)
                if (b.strength>lead->strength) lead = &b;
            for (const auto& b : frame.ghosts) {
                if (b.strength<=0) continue;
                const float alpha = float(std::clamp(b.strength*2.8,0.2,0.78));
                draw(view.aim.r*b.centre+view.aim.t,b.radius*(&b==lead ? 1.0 : 0.114),
                     b.body[2],&b==lead ? alpha : 1.0f+alpha);
            }
        }
        gl.FrontFace(GL_CW);
        gl.Disable(GL_CULL_FACE);
    }


    void clip(const View& view, const LayerRect& r, int iris, bool wide) {
        const float w = float(targets.width), h = float(targets.height);
        const float sx = w/(512.f*view.widen), sy = h/240.f;
        float left = w*0.5f + (r.left-256)*sx, right = w*0.5f + (r.right-255)*sx;
        if (wide && r.left <= 0 && r.right >= 511) { left = 0; right = w; }
        // Reveal the entire widescreen window at the game's iris speed.
        const int x = std::max(int(std::round(left)),int(std::round(w*(60-iris)/120)));
        const int y = std::max(int(std::round(r.top*sy)),int(std::round(h*(60-iris)/120)));
        const int x1 = std::min(int(std::round(right)),int(std::round(w*(60+iris)/120)));
        const int y1 = std::min(int(std::round((r.bottom+1)*sy)),int(std::round(h*(60+iris)/120)));
        gl.Enable(GL_SCISSOR_TEST);
        gl.Scissor(x,targets.height-y1,std::max(0,x1-x),std::max(0,y1-y));
    }

    // Cochabamba's two windows look out through the wall at local x = -7000.
    // The game scrolls four 128px sprites (and repeats one at the screen edge).
    // Reproject their original atlas at a fixed distance beyond the glass. Both
    // windows then share the same horizon, including during free look and zoom.
    void city(const View& view, const Instance& wall, int filter) {
        if (dot(wall.inward,view.camera.eye) < wall.plane) return;
        constexpr float distance = 25000, width = 3500, height = 5000;
        static constexpr std::uint16_t palettes[] = {0x7f7b,0x7fbf,0x7f79,0x7f7a};
        static const Mesh panorama = [] {
            Mesh mesh;
            // Two wraps on each side for oblique views. Extend the dark sky
            // and river at the edges by clamping to the outer texel rows.
            for (int i=0; i<4; ++i) {
                Material m;
                m.textured = m.raw = true;
                m.texpage = i==0 || i==3 ? 0x1d : 0x0d;
                m.clut = palettes[i];
                mesh.batches.push_back({std::uint32_t(mesh.vertices.size()),30,m});
                for (int repeat : {-8,-4,0,4,8}) {
                    for (int corner : {0,1,2,2,1,3}) {
                        const float u = float(corner&1), v = (corner&2) ? 4.f : -4.f;
                        Vertex p{};
                        p.position[0] = -distance;
                        p.position[1] = v*height;
                        p.position[2] = (repeat+i-2+u)*width;
                        p.uv[0] = u*128-0.5f;
                        p.uv[1] = v*128-0.5f;
                        p.uvMax[0] = p.uvMax[1] = 127;
                        mesh.vertices.push_back(p);
                    }
                }
            }
            return mesh;
        }();
        view.use(gl,solid,filter);
        view.project(gl,solid,wall.projection);
        gl.Uniform1i(solid.layer,0);
        gl.Uniform1ui(solid.window,0);
        drawDynamic(panorama.vertices,panorama.batches,wall.world);
    }

    void layers(const View& view, const Snapshot& frame, const std::vector<LayerPrimitive>& items, int filter) {
        if (items.empty()) return;
        scratch.clear();
        scratch.reserve(items.size()*3);
        for (const auto& item : items) {
            const auto& m = item.material;
            const auto& roi = m.uvLimits;
            // Preserve the panel art, tab and lettering. The fill belongs to
            // the current shot, even if a display buffer has not flipped.
            const bool bar = frame.gauge.visible && !m.textured && m.gouraud &&
                std::all_of(item.vertices.begin(), item.vertices.end(), [](const auto& v) {
                    return (v.y == 192 || v.y == 198) && v.x >= 128 && v.x <= 384;
                });
            for (const auto& p : item.vertices) {
                Vertex v{};
                v.position[0] = item.fullWidth
                    ? 256.f + (std::clamp(p.x,0.f,512.f)-256.f)*view.widen : p.x;
                v.position[1] = p.y;
                v.uv[0] = p.u; v.uv[1] = p.v;
                std::copy(p.rgb.begin(),p.rgb.end(),v.color);
                if (bar) {
                    const bool end = p.x > 128;
                    v.position[0] = end ? 128.f + view.fill : 128.f;
                    v.color[0] = v.color[1] = v.color[2] = 0;
                    v.color[frame.gauge.hard ? 0 : 2] = end ? 255 : 64;
                }
                v.color[3] = 255;
                v.uvMin[0]=std::uint8_t(roi.left); v.uvMin[1]=std::uint8_t(roi.top);
                v.uvMax[0]=std::uint8_t(roi.right); v.uvMax[1]=std::uint8_t(roi.bottom);
                scratch.push_back(v);
            }
        }
        gl.UseProgram(solid.id);
        gl.Uniform1i(solid.filter,filter);
        gl.Uniform1i(solid.layer,1);
        gl.Uniform4f(solid.lens,1.f/(256.f*view.widen),-1.f/120.f,0.f,0.f);
        matrix(gl,solid.world,Affine{});
        gl.Disable(GL_DEPTH_TEST);
        gl.Disable(GL_CULL_FACE);
        gl.DepthMask(GL_FALSE);
        dynamic.bind(gl,scratch,true);
        const Instance* window = nullptr;
        if (view.table.type==2 && &items==&frame.layers.background) {
            for (const auto& room : frame.scene.instances)
                if (room.part==Part::Room && room.index==3) window = &room;
        }
        bool skyline = false;
        GLint first = 0;
        for (const auto& item : items) {
            const auto& m = item.material;
            if (window && item.role==LayerRole::Background && m.textured &&
                ((m.tpage==0x1d && (m.clut==0x7f7a || m.clut==0x7f7b)) ||
                 (m.tpage==0x0d && (m.clut==0x7f79 || m.clut==0x7fbf)))) {
                skyline = true;
                first += 3;
                continue;
            }
            Material host;
            host.texpage = m.tpage;
            host.clut = m.clut;
            host.textured = m.textured;
            host.raw = m.rawTexture;
            host.semi = std::int8_t(m.blend);
            surface(host,true);
            gl.Uniform1ui(solid.window,m.textureWindow);
            clip(view,m.scissor,frame.iris,item.fullWidth);
            if (item.topology == LayerTopology::Line) gl.DrawArrays(GL_LINES,first,2);
            else gl.DrawArrays(GL_TRIANGLES,first,3);
            first += 3;
        }
        if (skyline) {
            clip(view,frame.layers.worldClip,frame.iris,true);
            city(view,*window,filter);
        }
    }

public:
    bool draw(const Snapshot& frame, const Motion* next, int w, int h, double fraction, Settings settings,
              std::optional<int> power, std::vector<NumberTag>& numbers) {
        if (failed) return false;
        if (!loaded) {
            loaded = gl.load();
            if (!loaded) { failed = true; return false; }
        }
        StateGuard restore(gl);
        if (!vram && !init()) { failed = true; return false; }

        const float aspect = std::max(16.f/9,bb_wide_aspect(float(w)/h));
        const int vw = std::clamp(int(std::lround(h*aspect)),1,w);
        const int vh = std::clamp(int(std::lround(w/aspect)),1,h);
        // Automatic follows the game viewport within a 4K pixel budget.
        // Fixed scales also allow downsampling the 3D cost on a handheld
        // or asking for 10x and 12x on a desktop. UI remains at output size.
        const int automatic = std::min(std::max(960,vh),int(std::lround(std::sqrt(8294400.0/aspect))));
        const int requested = settings.scale == 0 ? automatic : settings.scale*240;
        const int maxH = std::min({maxSize,viewportLimit[1],int(std::min(maxSize,viewportLimit[0])/aspect)});
        const int rh = std::clamp(requested,1,std::max(1,maxH));
        const int rw = std::max(1,int(std::lround(rh*aspect)));
        const int samples = std::max(1,std::min(maxSamples,1 << std::clamp(settings.smoothing,0,2)));
        if (!targets.ensure(gl,rw,rh,samples)) {
            std::fprintf(stderr,"Table renderer: colour/depth buffers unavailable at %d x %d\n",rw,rh);
            failed = true;
            return false;
        }
        stats.width=targets.width; stats.height=targets.height; stats.msaa=targets.samples;
        gl.BindFramebuffer(GL_FRAMEBUFFER,targets.scene);
        gl.Viewport(0,0,targets.width,targets.height);
        gl.set(GL_MULTISAMPLE,targets.samples > 1);
        gl.Clear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);
        gl.BindTexture(GL_TEXTURE_2D,vram);
        if (uploaded != frame.serial) {
            gl.TexSubImage2D(GL_TEXTURE_2D,0,0,0,1024,512,GL_RED_INTEGER,GL_UNSIGNED_SHORT,
                             frame.vram.data());
            uploaded = frame.serial;
            for (auto it = geometry.begin(); it != geometry.end();) {
                if (!it->second.model.expired()) { ++it; continue; }
                it->second.buffer.release(gl);
                it = geometry.erase(it);
            }
        }
        blendMode = -10;
        const View view(frame,next,aspect,fraction,power,settings.orbit);
        numbers.clear();
        if (frame.ui.ready && frame.ui.shot.numbers) view.numbers(numbers);
        if (frame.iris > 0) {
            layers(view,frame,frame.layers.background,settings.filter);
            clip(view,frame.layers.worldClip,frame.iris,true);
            models(view,frame.scene,settings.filter,false);
            billiards(view,frame,settings.filter);
            models(view,frame.scene,settings.filter,true);
            layers(view,frame,frame.layers.foreground,settings.filter);
        }
        targets.present(gl,restore.destination(),w,h,vw,vh);
        return true;
    }

    void shutdown() {
        if (loaded) {
            for (auto& pair : geometry) pair.second.buffer.release(gl);
            targets.release(gl);
            sphere.release(gl);
            dynamic.release(gl);
            if (solid.id) gl.DeleteProgram(solid.id);
            if (ball.id) gl.DeleteProgram(ball.id);
            if (vram) gl.DeleteTextures(1,&vram);
        }
        *this = Renderer{};
    }
};

Renderer renderer;

} // namespace

bool render(const Snapshot& frame, const Motion* next, int w, int h, double fraction, Settings settings,
            std::optional<int> power, std::vector<NumberTag>& numbers) {
    return renderer.draw(frame,next,w,h,fraction,settings,power,numbers);
}

void closeRenderer() { renderer.shutdown(); }

} // namespace billiards::native
