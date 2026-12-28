// Backstreet Billiards native table renderer by djultra64.
#pragma once

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>
#include <SDL3/SDL_opengl_glext.h>
#include <initializer_list>

namespace billiards::native {

// The runtime owns the SDL GL context. Resolve its exact entry points,
// including on Windows, where opengl32 only exports the 1.1 API.
#define BB_GL_CORE(F) \
    F(GetIntegerv) F(GetBooleanv) F(GetFloatv) F(IsEnabled) F(Enable) F(Disable) \
    F(Viewport) F(Scissor) F(Clear) F(ClearColor) F(FrontFace) F(CullFace) \
    F(DepthMask) F(DepthFunc) F(ColorMask) F(GenTextures) F(DeleteTextures) \
    F(TexParameteri) F(TexImage2D) F(TexSubImage2D) F(BindTexture) \
    F(PixelStorei) F(DrawArrays) F(BlendFunc)
#define BB_GL_EXT(F) \
    F(UseProgram, USEPROGRAM) F(CreateShader, CREATESHADER) F(ShaderSource, SHADERSOURCE) \
    F(CompileShader, COMPILESHADER) F(GetShaderiv, GETSHADERIV) F(GetShaderInfoLog, GETSHADERINFOLOG) \
    F(DeleteShader, DELETESHADER) F(CreateProgram, CREATEPROGRAM) F(AttachShader, ATTACHSHADER) \
    F(LinkProgram, LINKPROGRAM) F(GetProgramiv, GETPROGRAMIV) F(GetProgramInfoLog, GETPROGRAMINFOLOG) \
    F(DeleteProgram, DELETEPROGRAM) F(GetUniformLocation, GETUNIFORMLOCATION) \
    F(Uniform1i, UNIFORM1I) F(Uniform1ui, UNIFORM1UI) F(Uniform1f, UNIFORM1F) \
    F(Uniform2f, UNIFORM2F) F(Uniform3f, UNIFORM3F) F(Uniform4f, UNIFORM4F) \
    F(Uniform4fv, UNIFORM4FV) F(UniformMatrix4fv, UNIFORMMATRIX4FV) F(UniformMatrix3fv, UNIFORMMATRIX3FV) \
    F(GenVertexArrays, GENVERTEXARRAYS) F(BindVertexArray, BINDVERTEXARRAY) \
    F(DeleteVertexArrays, DELETEVERTEXARRAYS) F(VertexAttribPointer, VERTEXATTRIBPOINTER) \
    F(EnableVertexAttribArray, ENABLEVERTEXATTRIBARRAY) F(GenBuffers, GENBUFFERS) \
    F(BindBuffer, BINDBUFFER) F(BufferData, BUFFERDATA) F(DeleteBuffers, DELETEBUFFERS) \
    F(ActiveTexture, ACTIVETEXTURE) F(BindSampler, BINDSAMPLER) \
    F(BlendEquationSeparate, BLENDEQUATIONSEPARATE) F(BlendFuncSeparate, BLENDFUNCSEPARATE) \
    F(GenFramebuffers, GENFRAMEBUFFERS) F(BindFramebuffer, BINDFRAMEBUFFER) \
    F(CheckFramebufferStatus, CHECKFRAMEBUFFERSTATUS) F(DeleteFramebuffers, DELETEFRAMEBUFFERS) \
    F(BlitFramebuffer, BLITFRAMEBUFFER) F(GenRenderbuffers, GENRENDERBUFFERS) \
    F(BindRenderbuffer, BINDRENDERBUFFER) F(DeleteRenderbuffers, DELETERENDERBUFFERS) \
    F(FramebufferRenderbuffer, FRAMEBUFFERRENDERBUFFER) F(RenderbufferStorage, RENDERBUFFERSTORAGE) \
    F(RenderbufferStorageMultisample, RENDERBUFFERSTORAGEMULTISAMPLE) \
    F(FramebufferTexture2D, FRAMEBUFFERTEXTURE2D)

struct GL {
#define BB_BASIC(name) decltype(&gl##name) name = nullptr;
    BB_GL_CORE(BB_BASIC)
#undef BB_BASIC
#define BB_EXTENSION(name, type) PFNGL##type##PROC name = nullptr;
    BB_GL_EXT(BB_EXTENSION)
#undef BB_EXTENSION
    bool load();
    GLuint program(const char* vertex, std::initializer_list<const char*> fragment) const;
    void set(GLenum cap, bool on) const { on ? Enable(cap) : Disable(cap); }
};

// Native, guest and ImGui draws share a context. No cached guest state
// may be changed even if framebuffer allocation or shader compilation fails.
class StateGuard {
    const GL& gl;
    static constexpr GLenum caps[] = {GL_SCISSOR_TEST, GL_DEPTH_TEST, GL_BLEND, GL_CULL_FACE,
        GL_STENCIL_TEST, GL_MULTISAMPLE, GL_SAMPLE_ALPHA_TO_COVERAGE, GL_DITHER, GL_FRAMEBUFFER_SRGB,
        GL_POLYGON_OFFSET_FILL, GL_SAMPLE_COVERAGE};
    GLboolean enabled[sizeof(caps) / sizeof(caps[0])]{};
    GLboolean writeMask[4]{}, writeDepth{};
    GLfloat clear[4]{};
    GLint program{}, vao{}, buffer{}, texture{}, unit{}, sampler{}, draw{}, read{}, rb{};
    GLint viewport[4]{}, scissor[4]{}, blend[6]{}, depth{}, front{}, cull{};
    GLint unpack[5]{};
public:
    explicit StateGuard(const GL& api);
    ~StateGuard();
    GLuint destination() const { return GLuint(draw); }
};

struct Targets {
    GLuint scene = 0, depth = 0, colour = 0;
    GLuint resolved = 0, flat = 0;
    int width = 0, height = 0, samples = 0;
    int wantedWidth = 0, wantedHeight = 0, wantedSamples = 0;
    bool ensure(const GL& gl, int w, int h, int msaa);
    void present(const GL& gl, GLuint dest, int width, int height, int viewWidth, int viewHeight) const;
    void release(const GL& gl);
private:
    bool allocate(const GL& gl, int w, int h, int msaa);
};

} // namespace billiards::native
