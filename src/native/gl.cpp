// Backstreet Billiards native table renderer by djultra64.
#include "gl.hpp"

#include <algorithm>
#include <cstdio>
#include <iterator>

namespace billiards::native {

bool GL::load() {
#define BB_LOAD(name, ...) \
    name = reinterpret_cast<decltype(name)>(SDL_GL_GetProcAddress("gl" #name)); \
    if (!name) { std::fprintf(stderr, "Table renderer: missing gl" #name "\n"); return false; }
    BB_GL_CORE(BB_LOAD)
    BB_GL_EXT(BB_LOAD)
#undef BB_LOAD
    return true;
}

GLuint GL::program(const char* vertex, std::initializer_list<const char*> fragment) const {
    auto check = [&](GLuint id, bool shader) {
        GLint ok = GL_FALSE;
        if (shader) GetShaderiv(id, GL_COMPILE_STATUS, &ok);
        else GetProgramiv(id, GL_LINK_STATUS, &ok);
        if (!ok) {
            GLchar log[4096]{};
            if (shader) GetShaderInfoLog(id, sizeof log, nullptr, log);
            else GetProgramInfoLog(id, sizeof log, nullptr, log);
            std::fprintf(stderr, "Table renderer: GLSL %s\n", log);
        }
        return ok != GL_FALSE;
    };
    auto compile = [&](GLenum type, std::initializer_list<const char*> source) {
        const GLuint id = CreateShader(type);
        ShaderSource(id, GLsizei(source.size()), source.begin(), nullptr);
        CompileShader(id);
        if (check(id, true)) return id;
        DeleteShader(id);
        return GLuint(0);
    };
    const GLuint vs = compile(GL_VERTEX_SHADER, {vertex});
    if (!vs) return 0;
    const GLuint fs = compile(GL_FRAGMENT_SHADER, fragment);
    if (!fs) { DeleteShader(vs); return 0; }
    const GLuint id = CreateProgram();
    AttachShader(id, vs);
    AttachShader(id, fs);
    LinkProgram(id);
    DeleteShader(vs);
    DeleteShader(fs);
    if (check(id, false)) return id;
    DeleteProgram(id);
    return 0;
}

StateGuard::StateGuard(const GL& api) : gl(api) {
    gl.GetIntegerv(GL_CURRENT_PROGRAM, &program);
    gl.GetIntegerv(GL_VERTEX_ARRAY_BINDING, &vao);
    gl.GetIntegerv(GL_ARRAY_BUFFER_BINDING, &buffer);
    gl.GetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    gl.GetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    gl.GetIntegerv(GL_RENDERBUFFER_BINDING, &rb);
    gl.GetIntegerv(GL_ACTIVE_TEXTURE, &unit);
    gl.ActiveTexture(GL_TEXTURE0);
    gl.GetIntegerv(GL_TEXTURE_BINDING_2D, &texture);
    gl.GetIntegerv(GL_SAMPLER_BINDING, &sampler);
    gl.BindSampler(0, 0);
    gl.GetIntegerv(GL_VIEWPORT, viewport);
    gl.GetIntegerv(GL_SCISSOR_BOX, scissor);
    gl.GetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    gl.GetIntegerv(GL_BLEND_SRC_RGB, blend);
    gl.GetIntegerv(GL_BLEND_DST_RGB, blend + 1);
    gl.GetIntegerv(GL_BLEND_SRC_ALPHA, blend + 2);
    gl.GetIntegerv(GL_BLEND_DST_ALPHA, blend + 3);
    gl.GetIntegerv(GL_BLEND_EQUATION_RGB, blend + 4);
    gl.GetIntegerv(GL_BLEND_EQUATION_ALPHA, blend + 5);
    gl.GetIntegerv(GL_DEPTH_FUNC, &depth);
    gl.GetIntegerv(GL_FRONT_FACE, &front);
    gl.GetIntegerv(GL_CULL_FACE_MODE, &cull);
    gl.GetBooleanv(GL_COLOR_WRITEMASK, writeMask);
    gl.GetBooleanv(GL_DEPTH_WRITEMASK, &writeDepth);
    gl.GetIntegerv(GL_PIXEL_UNPACK_BUFFER_BINDING, unpack);
    gl.GetIntegerv(GL_UNPACK_ALIGNMENT, unpack + 1);
    gl.GetIntegerv(GL_UNPACK_ROW_LENGTH, unpack + 2);
    gl.GetIntegerv(GL_UNPACK_SKIP_ROWS, unpack + 3);
    gl.GetIntegerv(GL_UNPACK_SKIP_PIXELS, unpack + 4);
    gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    gl.PixelStorei(GL_UNPACK_ALIGNMENT, 2);
    gl.PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    gl.PixelStorei(GL_UNPACK_SKIP_ROWS, 0);
    gl.PixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
    for (std::size_t i = 0; i < std::size(caps); ++i) {
        enabled[i] = gl.IsEnabled(caps[i]);
        gl.Disable(caps[i]);
    }
    gl.ColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    gl.DepthMask(GL_TRUE);
    gl.DepthFunc(GL_LEQUAL);
    gl.FrontFace(GL_CW);
    gl.CullFace(GL_BACK);
    gl.ClearColor(0, 0, 0, 1);
}

StateGuard::~StateGuard() {
    gl.UseProgram(program);
    gl.BindVertexArray(vao);
    gl.BindBuffer(GL_ARRAY_BUFFER, buffer);
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, draw);
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, read);
    gl.BindRenderbuffer(GL_RENDERBUFFER, rb);
    gl.BindTexture(GL_TEXTURE_2D, texture);
    gl.BindSampler(0, sampler);
    gl.ActiveTexture(unit);
    gl.Viewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    gl.Scissor(scissor[0], scissor[1], scissor[2], scissor[3]);
    gl.ClearColor(clear[0], clear[1], clear[2], clear[3]);
    gl.BlendFuncSeparate(blend[0], blend[1], blend[2], blend[3]);
    gl.BlendEquationSeparate(blend[4], blend[5]);
    gl.DepthFunc(depth);
    gl.FrontFace(front);
    gl.CullFace(cull);
    gl.ColorMask(writeMask[0], writeMask[1], writeMask[2], writeMask[3]);
    gl.DepthMask(writeDepth);
    gl.BindBuffer(GL_PIXEL_UNPACK_BUFFER, unpack[0]);
    gl.PixelStorei(GL_UNPACK_ALIGNMENT, unpack[1]);
    gl.PixelStorei(GL_UNPACK_ROW_LENGTH, unpack[2]);
    gl.PixelStorei(GL_UNPACK_SKIP_ROWS, unpack[3]);
    gl.PixelStorei(GL_UNPACK_SKIP_PIXELS, unpack[4]);
    for (std::size_t i = 0; i < std::size(caps); ++i) gl.set(caps[i], enabled[i]);
}

void Targets::release(const GL& gl) {
    const GLuint fbos[] = {scene, resolved};
    const GLuint stores[] = {depth, colour, flat};
    gl.DeleteFramebuffers(2, fbos);
    gl.DeleteRenderbuffers(3, stores);
    *this = {};
}

bool Targets::ensure(const GL& gl, int w, int h, int msaa) {
    if (scene && wantedWidth == w && wantedHeight == h && wantedSamples == msaa) return true;
    // A device can run out of storage well below its advertised size limits.
    // Remember a successful fallback until the user changes the request.
    for (int divisor=1; divisor<=8; divisor*=2) {
        const int rw = w/divisor, rh = h/divisor;
        if (divisor>1 && rh<360) break;
        for (int count=msaa; count>=1; count/=2) {
            if (!allocate(gl,rw,rh,count)) continue;
            wantedWidth = w;
            wantedHeight = h;
            wantedSamples = msaa;
            if (divisor>1 || count!=msaa)
                std::fprintf(stderr,"Table renderer: using %d x %d at %d sample(s)\n",rw,rh,count);
            return true;
        }
    }
    return false;
}

bool Targets::allocate(const GL& gl, int w, int h, int msaa) {
    release(gl);
    width = w;
    height = h;
    samples = msaa;
    auto attach = [&](GLuint& id, GLenum attachment, GLenum format, int n) {
        gl.GenRenderbuffers(1, &id);
        gl.BindRenderbuffer(GL_RENDERBUFFER, id);
        if (n > 1) gl.RenderbufferStorageMultisample(GL_RENDERBUFFER, n, format, w, h);
        else gl.RenderbufferStorage(GL_RENDERBUFFER, format, w, h);
        gl.FramebufferRenderbuffer(GL_FRAMEBUFFER, attachment, GL_RENDERBUFFER, id);
    };
    gl.GenFramebuffers(1, &scene);
    gl.BindFramebuffer(GL_FRAMEBUFFER, scene);
    attach(colour, GL_COLOR_ATTACHMENT0, GL_RGBA8, samples);
    attach(depth, GL_DEPTH_ATTACHMENT, GL_DEPTH_COMPONENT24, samples);
    bool ok = gl.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    if (ok && samples > 1) {
        gl.GenFramebuffers(1, &resolved);
        gl.BindFramebuffer(GL_FRAMEBUFFER, resolved);
        attach(flat, GL_COLOR_ATTACHMENT0, GL_RGBA8, 1);
        ok = gl.CheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }
    if (!ok) release(gl);
    return ok;
}

void Targets::present(const GL& gl, GLuint dest, int w, int h, int vw, int vh) const {
    gl.Disable(GL_SCISSOR_TEST);
    gl.BindFramebuffer(GL_READ_FRAMEBUFFER, scene);
    if (resolved) {
        gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, resolved);
        gl.BlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        gl.BindFramebuffer(GL_READ_FRAMEBUFFER, resolved);
    }
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, dest);
    if (w != vw || h != vh) gl.Clear(GL_COLOR_BUFFER_BIT);
    const int x = (w - vw) / 2, y = (h - vh) / 2;
    gl.BlitFramebuffer(0, 0, width, height, x, y, x + vw, y + vh, GL_COLOR_BUFFER_BIT,
                       width == vw && height == vh ? GL_NEAREST : GL_LINEAR);
}

} // namespace billiards::native
