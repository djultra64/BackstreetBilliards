// Backstreet Billiards PC port by djultra64.
#include "story_sides.hpp"
#include "art_data.hpp"
#include "native/gl.hpp"
#include "wide/bb_wide.h"

#include "gpu.h"
#include "mod_plugins.h"
#include "psx_memory.h"
#define STBI_NO_STDIO
#include "stb_image.h" // implemented by the runtime

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <vector>

namespace billiards::port {
namespace {
using native::GL;
using native::StateGuard;

constexpr const char* plugin = "bb.story-picture";
constexpr const char* option = "story-picture";

std::atomic<StorySides> setting{StorySides::Extended};

enum class Screen : std::uint8_t {
    Other,
    Story,      // a 320x240 story picture, or the black between two of them
    StoryMovie, // a movie inside the story
    Movie       // boot logos and the movies before the title
};
std::atomic<Screen> screen{Screen::Other};

constexpr std::uint64_t modes(std::initializer_list<int> list) {
    std::uint64_t set = 0;
    for (const int mode : list) set |= std::uint64_t(1) << mode;
    return set;
}
constexpr auto storyModes = modes({3, 4, 7, 8, 15, 16, 17, 18, 19, 20, 26, 27, 28, 29,
                                   30, 31, 32, 33, 34, 38, 39, 40, 41, 42, 43});
constexpr auto movieModes = modes({0, 12, 13, 14, 22, 23, 24});

std::uint32_t word(std::uint32_t address) {
    std::uint32_t value = 0;
    psx_peek_word(address, &value);
    return value;
}

int changeOption(const char* name, const char* value) {
    if (!name || !value || std::strcmp(name, option)) return 0;
    setting = std::strcmp(value, "pool-hall") ? StorySides::Extended : StorySides::PoolHall;
    return 1;
}
void reset() { setting = StorySides::Extended; }
void activate() {
    char value[16]{};
    if (psx_mod_current_option_value(option, value, sizeof value)) changeOption(option, value);
}

PSX_MOD_CONSTRUCTOR(bb_register_story_picture) {
    psx_mod_register_session_reset_plugin(plugin, reset);
    psx_mod_register_activation_plugin(plugin, activate);
    psx_mod_register_option_changed_plugin(plugin, changeOption);
}

// The panels, each with its own mip chain so that the grain does not shimmer.
struct Panels {
    GL gl;
    std::array<GLuint, 2> textures{};
    bool ready = false, attempted = false;

    void upload(GLuint texture, std::span<const unsigned char> file) {
        int width = 0, height = 0, channels = 0;
        auto* decoded = stbi_load_from_memory(file.data(), int(file.size()), &width, &height,
                                              &channels, 4);
        if (!decoded) return;
        std::vector<std::uint8_t> pixels(decoded, decoded + std::size_t(width) * height * 4);
        stbi_image_free(decoded);
        gl.BindTexture(GL_TEXTURE_2D, texture);
        for (int level = 0;; ++level) {
            gl.TexImage2D(GL_TEXTURE_2D, level, GL_RGBA8, width, height, 0, GL_RGBA,
                          GL_UNSIGNED_BYTE, pixels.data());
            if (width == 1 && height == 1) break;
            const int w = std::max(1, width / 2), h = std::max(1, height / 2);
            std::vector<std::uint8_t> half(std::size_t(w) * h * 4);
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    for (int c = 0; c < 4; ++c) {
                        const auto at = [&](int u, int v) {
                            return pixels[(std::size_t(std::min(v, height - 1)) * width +
                                           std::min(u, width - 1)) * 4 + c];
                        };
                        half[(std::size_t(y) * w + x) * 4 + c] = std::uint8_t(
                            (at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) +
                             at(2 * x + 1, 2 * y + 1) + 2) / 4);
                    }
            pixels = std::move(half);
            width = w;
            height = h;
        }
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    }

    bool init() {
        if (attempted) return ready;
        attempted = true;
        if (!gl.load()) return false;
        StateGuard restore(gl);
        gl.GenTextures(2, textures.data());
        upload(textures[0], art::panelLeft);
        upload(textures[1], art::panelRight);
        return ready = true;
    }
    void release() {
        if (ready) gl.DeleteTextures(2, textures.data());
        *this = {};
    }
};
Panels panels;

constexpr char vertex[] = R"GLSL(#version 330 core
uniform vec4 rect; // x, y, width, height in clip space
out vec2 at;
void main() {
    at = vec2(gl_VertexID & 1, gl_VertexID >> 1);
    gl_Position = vec4(rect.xy + at*rect.zw, 0, 1);
}
)GLSL";

constexpr char blurShader[] = R"GLSL(#version 330 core
uniform sampler2D picture;
uniform vec2 offset; // one texel along the pass
in vec2 at;
out vec4 pixel;
void main() {
    // Nine texel Gaussian in five bilinear taps.
    vec3 c = texture(picture, at).rgb * 0.2270270;
    c += (texture(picture, at + offset*1.3846154).rgb +
          texture(picture, at - offset*1.3846154).rgb) * 0.3162162;
    c += (texture(picture, at + offset*3.2307692).rgb +
          texture(picture, at - offset*3.2307692).rgb) * 0.0702703;
    pixel = vec4(c, 1);
}
)GLSL";

// `at.x` runs left to right across one side.
constexpr char sideShader[] = R"GLSL(#version 330 core
uniform sampler2D sharp, mid, soft, strong; // the picture, ever more blurred
uniform float span;  // width of the side in movie widths
uniform int left;
in vec2 at;
out vec4 pixel;
void main() {
    float out01 = left != 0 ? 1.0 - at.x : at.x; // 0 at the picture
    float d = out01 * span;
    // Mirrored at the seam, then stretched, so it does not read as a mirror.
    float inward = 0.4*d + 0.6*0.05*(1.0 - exp(-d/0.05));
    vec2 uv = vec2(left != 0 ? inward : 1.0 - inward, at.y);
    // Blur and shade both start from nothing, so the picture has no border.
    vec3 c = mix(texture(sharp, uv).rgb, texture(mid, uv).rgb, smoothstep(0.0, 0.08, out01));
    c = mix(c, texture(soft, uv).rgb, smoothstep(0.04, 0.22, out01));
    c = mix(c, texture(strong, uv).rgb, smoothstep(0.14, 0.55, out01));
    float gain = 1.0 - 0.63*smoothstep(0.0, 1.0, out01);
    float noise = fract(52.9829189*fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    pixel = vec4(c*gain + (noise - 0.5)/255.0, 1);
}
)GLSL";

struct Image {
    GLuint texture = 0, frame = 0;
    int width = 0, height = 0;
    void ensure(const GL& gl, int w, int h) {
        if (w == width && h == height) return;
        if (!texture) {
            gl.GenTextures(1, &texture);
            gl.GenFramebuffers(1, &frame);
        }
        gl.BindTexture(GL_TEXTURE_2D, texture);
        gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        gl.BindFramebuffer(GL_FRAMEBUFFER, frame);
        gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, texture, 0);
        width = w;
        height = h;
    }
    void release(const GL& gl) {
        if (!texture) return;
        gl.DeleteFramebuffers(1, &frame);
        gl.DeleteTextures(1, &texture);
        *this = {};
    }
};

// A live extension of the movie: the picture just drawn is read back from the
// window on the GPU, shrunk, blurred and laid out on both sides.
struct Extension {
    GL gl;
    GLuint blur = 0, sides = 0, vao = 0;
    GLint blurRect = 0, offset = 0, sideRect = 0, span = 0, left = 0;
    std::array<Image, 6> shrunk; // halves of the picture, down to about 100 rows
    Image midAcross, mid, across, soft, small, smallAcross, strong;
    bool ready = false, attempted = false;

    bool init() {
        if (attempted) return ready;
        attempted = true;
        if (!gl.load()) return false;
        blur = gl.program(vertex, {blurShader});
        sides = gl.program(vertex, {sideShader});
        if (!blur || !sides) return false;
        blurRect = gl.GetUniformLocation(blur, "rect");
        offset = gl.GetUniformLocation(blur, "offset");
        sideRect = gl.GetUniformLocation(sides, "rect");
        span = gl.GetUniformLocation(sides, "span");
        left = gl.GetUniformLocation(sides, "left");
        {
            StateGuard restore(gl);
            gl.UseProgram(sides);
            constexpr std::array names{"sharp", "mid", "soft", "strong"};
            for (int i = 0; i < int(names.size()); ++i)
                gl.Uniform1i(gl.GetUniformLocation(sides, names[i]), i);
        }
        gl.GenVertexArrays(1, &vao);
        return ready = true;
    }

    // Shrinks by half: each linear blit is then an exact box filter.
    void copy(GLuint from, int x, int y, int w, int h, const Image& to) {
        gl.BindFramebuffer(GL_READ_FRAMEBUFFER, from);
        gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, to.frame);
        gl.BlitFramebuffer(x, y, x + w, y + h, 0, 0, to.width, to.height,
                           GL_COLOR_BUFFER_BIT, GL_LINEAR);
    }
    void gauss(const Image& from, const Image& temporary, const Image& to) {
        gl.UseProgram(blur);
        gl.Uniform4f(blurRect, -1, -1, 2, 2);
        for (int pass = 0; pass < 2; ++pass) {
            const Image& source = pass ? temporary : from;
            const Image& target = pass ? to : temporary;
            gl.BindFramebuffer(GL_FRAMEBUFFER, target.frame);
            gl.Viewport(0, 0, target.width, target.height);
            gl.BindTexture(GL_TEXTURE_2D, source.texture);
            gl.Uniform2f(offset, pass ? 0.f : 1.f / source.width, pass ? 1.f / source.height : 0.f);
            gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
    }

    // Window pixels, origin at the bottom: the picture and the width of a side.
    void draw(int fullWidth, int fullHeight, int x, int y, int w, int h, int side) {
        if (!init()) return;
        StateGuard restore(gl);
        const GLuint window = restore.destination();
        gl.BindVertexArray(vao);

        int count = 0, width = w, height = h;
        while (count < int(shrunk.size()) && (height > 150 || !count)) {
            width = std::max(1, width / 2);
            height = std::max(1, height / 2);
            shrunk[count].ensure(gl, width, height);
            if (count) {
                const Image& above = shrunk[count - 1];
                copy(above.frame, 0, 0, above.width, above.height, shrunk[count]);
            } else {
                copy(window, x, y, w, h, shrunk[0]);
            }
            ++count;
        }
        const Image& finer = shrunk[std::min(1, count - 1)];
        midAcross.ensure(gl, finer.width, finer.height);
        mid.ensure(gl, finer.width, finer.height);
        gauss(finer, midAcross, mid);
        const Image& base = shrunk[count - 1];
        across.ensure(gl, width, height);
        soft.ensure(gl, width, height);
        gauss(base, across, soft);
        small.ensure(gl, width / 3, height / 3);
        smallAcross.ensure(gl, width / 3, height / 3);
        strong.ensure(gl, width / 3, height / 3);
        copy(soft.frame, 0, 0, soft.width, soft.height, small);
        gauss(small, smallAcross, strong);

        gl.BindFramebuffer(GL_FRAMEBUFFER, window);
        gl.UseProgram(sides);
        const std::array levels{shrunk[0].texture, mid.texture, soft.texture, strong.texture};
        std::array<GLint, levels.size()> bound{}; // units above the guarded one
        for (int i = int(levels.size()) - 1; i >= 0; --i) {
            gl.ActiveTexture(GL_TEXTURE0 + i);
            gl.GetIntegerv(GL_TEXTURE_BINDING_2D, &bound[i]);
            gl.BindSampler(i, 0);
            gl.BindTexture(GL_TEXTURE_2D, levels[i]);
        }
        gl.Uniform1f(span, float(side) / w);
        // A full window viewport, so clip space maps straight to pixels.
        gl.Viewport(0, 0, fullWidth, fullHeight);
        for (int i = 0; i < 2; ++i) {
            const int from = i ? x + w : x - side;
            gl.Uniform4f(sideRect, 2.f * from / fullWidth - 1, 2.f * y / fullHeight - 1,
                         2.f * side / fullWidth, 2.f * h / fullHeight);
            gl.Uniform1i(left, !i);
            gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        }
        for (int i = 1; i < int(levels.size()); ++i) {
            gl.ActiveTexture(GL_TEXTURE0 + i);
            gl.BindTexture(GL_TEXTURE_2D, GLuint(bound[i]));
        }
    }

    void release() {
        if (ready) {
            for (Image& image : shrunk) image.release(gl);
            for (Image* image : {&midAcross, &mid, &across, &soft, &small, &smallAcross, &strong})
                image->release(gl);
            gl.DeleteProgram(blur);
            gl.DeleteProgram(sides);
            gl.DeleteVertexArrays(1, &vao);
        }
        *this = {};
    }
};
Extension extension;

void extendMovie(ImVec2 size, float movieWidth, float movieHeight, float side) {
    const auto dpi = ImGui::GetIO().DisplayFramebufferScale;
    const int fullWidth = int(size.x * dpi.x), fullHeight = int(size.y * dpi.y);
    const int w = int(std::lround(movieWidth * dpi.x)), h = int(std::lround(movieHeight * dpi.y));
    const int x = (fullWidth - w) / 2, y = (fullHeight - h) / 2;
    const int across = std::min(x, int(std::ceil(side * dpi.x)));
    if (w > 0 && h > 0 && across > 0) extension.draw(fullWidth, fullHeight, x, y, w, h, across);
}

} // namespace

StorySides storySides() { return setting.load(); }
void setStorySides(StorySides sides) { setting = sides; }

void drawSidePanels(const ui::Canvas& c, float alpha) {
    constexpr float picture = 960, panel = 400; // both 720 high
    const float side = (c.w - picture) / 2;
    if (side < 0.5f || alpha <= 0 || !panels.init()) return;
    // The moulding stays against the picture; a narrow view loses the outside.
    const float shown = std::min(1.f, side / panel);
    const auto tint = ui::opacity(IM_COL32_WHITE, alpha);
    c.d.AddImage(ImTextureID(panels.textures[0]), c.p(0, 0), c.p(side, 720),
                 {1 - shown, 0}, {1, 1}, tint);
    c.d.AddImage(ImTextureID(panels.textures[1]), c.p(c.w - side, 0), c.p(c.w, 720),
                 {0, 0}, {shown, 1}, tint);
}

void updateStoryScreen() {
    // The boot program shares CAROM2.EXE's addresses: check its code first.
    const bool game = word(0x8001F730) == 0x3C02800B && word(0x800B3138) == 0x800271E0;
    const std::uint32_t mode = game ? word(0x800E1BD8) : 0;
    const auto in = [&](std::uint64_t set) { return mode < 64 && (set >> mode & 1); };
    GpuDisplayInfo display{};
    gpu_get_display_info(&display);
    Screen next = Screen::Other;
    if (game && in(storyModes)) next = display.depth24 ? Screen::StoryMovie : Screen::Story;
    else if (!game || display.depth24 || in(movieModes)) next = Screen::Movie;
    screen = next;
}

void drawStorySides(ImDrawList& list, ImVec2 size) {
    const Screen now = screen.load();
    if (now == Screen::Other || size.x <= 0 || size.y <= 0) return;
    // The runtime fits a 4:3 picture to the window, whatever the view.
    const float height = std::min(size.y, size.x * 0.75f), width = height * 4 / 3;
    const float aspect = bb_wide_aspect(size.x / size.y);
    const float view = std::min(size.x, size.y * aspect);
    const float side = (view - width) / 2;
    if (aspect < 1.34f || side < 1) return;
    const bool panelled = storySides() == StorySides::PoolHall;
    if (now == Screen::Story) {
        // Pictures are placed in the view, like everything else the port draws.
        if (panelled) drawSidePanels(ui::Canvas(list, size, aspect));
    } else if (now == Screen::StoryMovie && panelled) {
        drawSidePanels(ui::Canvas(list, size, view / height));
    } else {
        extendMovie(size, width, height, side);
    }
}

void closeStorySides() {
    panels.release();
    extension.release();
}

} // namespace billiards::port
