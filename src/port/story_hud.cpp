// The story mode at output resolution and the full width of the view, by djultra64.
#include "story_hud.hpp"
#include "art_data.hpp"
#include "canvas.hpp"
#include "story_sides.hpp"
#include "native/gl.hpp"
#include "native/story.hpp"
#include "wide/bb_wide.h"

#define STBI_NO_STDIO
#include "stb_image.h" // implemented by the runtime

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <initializer_list>
#include <string>

namespace billiards::port {
namespace {
using namespace native;
using namespace ui;
using A = input::Action;
using Image = std::shared_ptr<const MenuImage>;

constexpr float kUnit = 3; // canvas units in one pixel of the game's picture
constexpr float kCap = 23; // of the words, readable on a handheld

struct Textures {
    struct Entry {
        GLuint id = 0;
        std::weak_ptr<const MenuImage> owner;
    };
    GL gl;
    std::map<const MenuImage*, Entry> entries;
    Image paper; // the grain of the text boxes
    bool ready = false, attempted = false;

    bool init() {
        if (attempted) return ready;
        attempted = true;
        if (!gl.load()) return false;
        int width = 0, height = 0, channels = 0;
        const auto& file = art::storyTextbox;
        if (auto* pixels = stbi_load_from_memory(file.data(), int(file.size()), &width, &height,
                                                 &channels, 4)) {
            auto image = std::make_shared<MenuImage>();
            image->width = width;
            image->height = height;
            image->pixels.assign(pixels, pixels + std::size_t(width) * height * 4);
            stbi_image_free(pixels);
            paper = std::move(image);
        }
        return ready = true;
    }

    // Free the textures of pictures that no frame holds any more.
    void collect() {
        std::erase_if(entries, [&](const auto& item) {
            if (!item.second.owner.expired()) return false;
            gl.DeleteTextures(1, &item.second.id);
            return true;
        });
    }

    ImTextureID get(const Image& image) {
        Entry& entry = entries[image.get()];
        if (!entry.id || entry.owner.lock() != image) {
            StateGuard restore(gl);
            if (!entry.id) gl.GenTextures(1, &entry.id);
            gl.BindTexture(GL_TEXTURE_2D, entry.id);
            gl.PixelStorei(GL_UNPACK_ALIGNMENT, 4);
            gl.PixelStorei(GL_UNPACK_ROW_LENGTH, 0);
            gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image->width, image->height, 0, GL_RGBA,
                          GL_UNSIGNED_BYTE, image->pixels.data());
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            entry.owner = image;
        }
        return ImTextureID(entry.id);
    }

    void close() {
        if (ready)
            for (const auto& [image, entry] : entries) gl.DeleteTextures(1, &entry.id);
        *this = {};
    }
};
Textures textures;

// The pictures are premultiplied, and the game also adds and subtracts them.
template <GLenum equation, GLenum destination>
void blendWith(const ImDrawList*, const ImDrawCmd*) {
    textures.gl.BlendEquationSeparate(equation, GL_FUNC_ADD);
    textures.gl.BlendFuncSeparate(GL_ONE, destination, GL_ZERO, GL_ONE);
}

ImDrawCallback blendOf(StoryBlend blend) {
    switch (blend) {
    case StoryBlend::Add: return blendWith<GL_FUNC_ADD, GL_ONE>;
    case StoryBlend::Subtract: return blendWith<GL_FUNC_REVERSE_SUBTRACT, GL_ONE>;
    default: return blendWith<GL_FUNC_ADD, GL_ONE_MINUS_SRC_ALPHA>;
    }
}

ImU32 grey(float light, int alpha = 255) {
    const int v = std::clamp(int(light * 255 + 0.5f), 0, 255);
    return IM_COL32(v, v, v, alpha);
}

ImU32 shade(int r, int g, int b, float light, int alpha = 255) {
    const auto v = [&](int c) { return std::clamp(int(c * light + 0.5f), 0, 255); };
    return IM_COL32(v(r), v(g), v(b), alpha);
}

struct View {
    const Canvas& c;
    float left, right; // the 4:3 picture
    bool extended;     // the player wants the pictures continued to the sides
    float shift = 0;   // of the panorama and what lies on it, from the game's place

    float x(float px) const { return c.w * 0.5f + (px - 160) * kUnit; }
    float width() const { return extended ? c.w : 960; } // of the panorama and the fog
    float margin() const { return (c.w - width()) * 0.5f; }

    void clip(float from, float to) const { c.d.PushClipRect(c.p(from, 0), c.p(to, 720), true); }

    void image(const Image& source, float x0, float y0, float w, float h,
               StoryBlend blend = StoryBlend::Over, ImU32 tint = IM_COL32_WHITE) const {
        if (!source) return;
        const auto texture = textures.get(source);
        c.d.AddCallback(blendOf(blend), nullptr);
        c.d.AddImage(texture, c.p(x0, y0), c.p(x0 + w, y0 + h), {0, 0}, {1, 1}, tint);
        c.d.AddCallback(ImDrawCallback_ResetRenderState, nullptr);
    }
};

float lightOf(const StoryPicture& picture) {
    return std::max({picture.tint[0], picture.tint[1], picture.tint[2]}) / 128.f;
}

ImU32 tintOf(const StoryPicture& picture) {
    const auto v = [&](int i) { return std::min(255, picture.tint[i] * 255 / 128); };
    return IM_COL32(v(0), v(1), v(2), 255);
}

// A wider piece of the same panorama, without leaving it.
float mapShift(const View& view, const StoryBox& box) {
    const float shown = view.width() / kUnit;
    const float from = std::clamp(-box.x + 160 - shown * 0.5f, 0.f, std::max(0.f, box.w - shown));
    return view.margin() - from * kUnit - view.x(box.x);
}

void frameAround(const Canvas& c, float x, float y, float w, float h, float light) {
    for (int i = 1; i <= 5; ++i)
        c.outline(x - i * 1.6f, y - i * 1.6f + 2, w + i * 3.2f, h + i * 3.2f,
                  IM_COL32(0, 0, 0, 52 - i * 9), 3 + i * 1.6f, 1.8f);
    c.outline(x, y, w, h, shade(255, 246, 222, light), 3, 2.4f);
    c.outline(x + 4.5f, y + 4.5f, w - 9, h - 9, shade(255, 246, 222, light, 34), 2, 1);
}

void item(const View& view, const StoryPicture& picture) {
    const auto& box = picture.box;
    const float x = view.x(box.x), y = box.y * kUnit, w = box.w * kUnit, h = box.h * kUnit;
    view.image(picture.art, x, y, w, h, picture.blend, tintOf(picture));
    frameAround(view.c, x, y, w, h, lightOf(picture));
}

void picture(const View& view, const StoryPicture& p, bool onMap) {
    using R = StoryPictureRole;
    const Canvas& c = view.c;
    const auto& box = p.box;
    const float y = box.y * kUnit, h = box.h * kUnit;
    const float margin = view.margin();
    switch (p.role) {
    case R::Backdrop: {
        if (view.extended && p.wide) {
            const float w = h * p.wide->width / p.wide->height;
            if (std::abs(w - c.w) < 4) {
                view.image(p.wide, 0, y, c.w, h, p.blend, tintOf(p));
                return;
            }
        }
        view.image(p.art, view.x(box.x), y, box.w * kUnit, h, p.blend, tintOf(p));
        return;
    }
    case R::Map:
        view.clip(margin, c.w - margin);
        view.image(p.art, view.x(box.x) + view.shift, y, box.w * kUnit, h, p.blend, tintOf(p));
        c.d.PopClipRect();
        return;
    case R::Fog: {
        const float period = box.w * kUnit;
        float x = view.x(box.x % box.w);
        while (x > margin) x -= period;
        view.clip(margin, c.w - margin);
        for (; x < c.w - margin; x += period)
            view.image(p.art, x, y, period, h, p.blend, tintOf(p));
        c.d.PopClipRect();
        return;
    }
    case R::Item:
        item(view, p);
        return;
    case R::Sprite:
    case R::Cursor:
        // On the map they are part of the panorama.
        view.clip(onMap ? margin : view.left, onMap ? c.w - margin : view.right);
        view.image(p.art, view.x(box.x) + (onMap ? view.shift : 0), y, box.w * kUnit, h, p.blend,
                   tintOf(p));
        c.d.PopClipRect();
        return;
    }
}

void rectangle(const View& view, const StoryShade& s) {
    const auto& b = s.box;
    const bool whole = b.x <= 0 && b.y <= 0 && b.x + b.w >= 320 && b.y + b.h >= 240;
    const float x = whole ? view.margin() : view.x(b.x), w = whole ? view.width() : b.w * kUnit;
    const int alpha = s.blend == StoryBlend::Half ? 128 : 255;
    const float part = alpha / 255.f;
    const auto colour = IM_COL32(int(s.rgb[0] * part), int(s.rgb[1] * part),
                                 int(s.rgb[2] * part), alpha);
    view.c.d.AddCallback(blendOf(s.blend), nullptr);
    view.c.rect(x, b.y * kUnit, w, b.h * kUnit, colour);
    view.c.d.AddCallback(ImDrawCallback_ResetRenderState, nullptr);
}

void window(const View& view, const StoryWindow& w) {
    const Canvas& c = view.c;
    const float x = view.x(w.box.x), y = w.box.y * kUnit;
    const float width = w.box.w * kUnit, height = w.box.h * kUnit;
    // A choice lies over the dialogue box, whose frame must not show through it.
    if (w.box.w < 200) c.rect(x, y, width, height, IM_COL32(17, 11, 9, 236), 3);
    if (textures.paper) {
        // Original art of the port: one canvas unit per texel.
        const auto& paper = *textures.paper;
        c.d.AddImageRounded(textures.get(textures.paper), c.p(x, y), c.p(x + width, y + height),
                            {0, 0}, {width / paper.width, height / paper.height},
                            IM_COL32(255, 232, 214, 214), 3 * c.scale);
    } else {
        c.rect(x, y, width, height, IM_COL32(18, 13, 11, 214), 3);
    }
    c.shade(x + 2, y + 2, width - 4, height - 4, IM_COL32(74, 36, 22, 36), IM_COL32(0, 0, 0, 40));
    frameAround(c, x, y, width, height, w.light);
}

void highlight(const View& view, const StoryHighlight& line) {
    const float x = view.x(line.box.x), y = line.box.y * kUnit;
    const float w = line.box.w * kUnit, h = line.box.h * kUnit;
    view.c.rect(x, y + 0.5f, w, h - 1, IM_COL32(128, 18, 14, 225), 3);
    view.c.rect(x + 3, y + 1.5f, w - 6, 1.2f, IM_COL32(255, 160, 130, 70));
}

// The arrows of the game's font: 0x18 to 0x1B small, 0x1C to 0x1F large.
void arrow(const Canvas& c, float x, float y, int code, ImU32 colour) {
    const int way = (code - 0x18) % 4; // right, left, up, down
    const float dx = way == 0 ? 1.f : way == 1 ? -1.f : 0.f;
    const float dy = way == 2 ? -1.f : way == 3 ? 1.f : 0.f;
    const float r = code < 0x1C ? 9.f : 11.f;
    const auto at = [&](float along, float across) {
        return c.p(x + dx * along - dy * across, y + dy * along + dx * across);
    };
    c.d.AddTriangleFilled(at(r, 0), at(-r * 0.6f, r * 0.85f), at(-r * 0.6f, -r * 0.85f), colour);
}

// Draws one run of words, or only measures it. Returns where it ends.
float words(const View& view, const StoryText& t, const Binding& keys, float cap, bool draw) {
    const Canvas& c = view.c;
    const float y = (t.y + 6.4f) * kUnit, key = cap * 1.5f;
    const auto colour = shade(255, 246, 222, std::min(1.f, t.light));
    float x = view.x(t.x) + 6;
    for (std::size_t i = 0; i < t.text.size();) {
        const auto code = static_cast<unsigned char>(t.text[i]);
        if (code == 0x15 || code == 0x16) {
            const auto& glyph = button(keys, code == 0x16 ? A::Confirm : A::Cancel);
            if (draw) c.key(x + 2, y, glyph, keys.style, key);
            x += c.keyWidth(glyph, key) + 4;
            ++i;
        } else if (code < 0x20) {
            if (draw && code >= 0x18) arrow(c, x + 12, y, code, colour);
            x += 24;
            ++i;
        } else {
            std::size_t end = i;
            while (end < t.text.size() && static_cast<unsigned char>(t.text[end]) >= 0x20) ++end;
            const auto run = t.text.substr(i, end - i);
            if (draw) c.text(x, y, run.c_str(), cap, colour, 0, Face::Menu, 0, true);
            x += c.width(run.c_str(), cap, Face::Menu);
            i = end;
        }
    }
    return x;
}

// The box the words are written in: the last one drawn under them.
const StoryWindow* holderOf(const StoryFrame& frame, const StoryText& t) {
    const StoryWindow* holder = nullptr;
    for (const auto& element : frame.elements)
        if (const auto* w = std::get_if<StoryWindow>(&element);
            w && t.x >= w->box.x && t.x < w->box.x + w->box.w && t.y >= w->box.y &&
            t.y < w->box.y + w->box.h)
            holder = w;
    return holder;
}

using Caps = std::map<const StoryWindow*, float>;

// One size for each box, smaller only where a line would leave it.
Caps fit(const View& view, const StoryFrame& frame, const Binding& keys) {
    Caps caps;
    for (const auto& element : frame.elements) {
        const auto* t = std::get_if<StoryText>(&element);
        const auto* holder = t ? holderOf(frame, *t) : nullptr;
        if (!holder) continue;
        const float start = view.x(t->x);
        const float needed = words(view, *t, keys, kCap, false) - start;
        const float room = view.x(holder->box.x + holder->box.w) - 9 - start;
        float& cap = caps.try_emplace(holder, kCap).first->second;
        cap = std::min(cap, kCap * std::min(1.f, room / needed));
    }
    return caps;
}

// A dark red lozenge in a brass edge, as the game paints its commands.
void plaque(const View& view, const StoryPlaque& p, float lit, float fade) {
    static constexpr std::array names{"LOOK", "TALK", "CUE", "ITEM", "MOVE", "SAVE"};
    const Canvas& c = view.c;
    const float x = view.x(p.box.x), y = p.box.y * kUnit + 0.8f;
    const float w = p.box.w * kUnit, h = p.box.h * kUnit - 1.6f;
    const float light = (0.52f + 0.48f * lit) * fade;
    c.rect(x, y + 1.5f, w, h, IM_COL32(0, 0, 0, 120), 3);
    c.shade(x, y, w, h * 0.5f, shade(170, 142, 104, light), shade(128, 103, 70, light));
    c.shade(x, y + h * 0.5f, w, h * 0.5f, shade(128, 103, 70, light), shade(105, 82, 54, light));
    c.rect(x + 8, y + 0.6f, w - 16, 1.4f, shade(230, 214, 180, light));
    c.outline(x, y, w, h, shade(58, 40, 24, light), 2, 1.2f);
    const float px = x + 4, py = y + 4, pw = w - 8, ph = h - 8;
    c.rect(px, py, pw, ph, shade(40, 12, 9, light), ph * 0.5f);
    c.rect(px + 6, py + 3, pw - 12, ph - 6,
           shade(int(48 + 62 * lit), int(16 + 8 * lit), int(11 + 2 * lit), fade, 215),
           (ph - 6) * 0.5f);
    c.outline(px, py, pw, ph, shade(24, 8, 6, light), ph * 0.5f, 1.6f);
    if (lit > 0)
        c.outline(x + 1, y + 1, w - 2, h - 2, opacity(shade(238, 214, 160, fade), lit), 2, 1.6f);
    const auto ink = shade(255, 248, 232, (0.55f + 0.45f * lit) * fade);
    c.text(x + w * 0.5f, y + h * 0.5f, names[std::size_t(p.command)], 25, ink, 0.5f,
           Face::Plaque, pw - 12, true);
}

void status(const View& view, const StoryStatus& s) {
    static constexpr std::array names{"POWER", "TECHNIQUE", "MENTALITY"};
    const Canvas& c = view.c;
    const float x = view.x(s.box.x), y = s.box.y * kUnit;
    const float w = s.box.w * kUnit, h = s.box.h * kUnit, light = std::min(1.f, s.light);
    c.rect(x - 2, y, w + 4, h + 4, IM_COL32(0, 0, 0, 110), 4);
    c.rect(x - 2, y - 2, w + 4, h + 4, shade(30, 12, 8, light, 232), 4);
    c.outline(x - 2, y - 2, w + 4, h + 4, shade(150, 122, 86, light), 4, 2.4f);
    // Condensed like the painted labels, all three alike.
    const float narrow = std::min(1.f, 150 / c.width("TECHNIQUE", 22, Face::Menu));
    for (int row = 0; row < 3; ++row) {
        const float top = y + row * 16 * kUnit, mid = top + 8 * kUnit;
        const auto ink = shade(255, 248, 232, light);
        hud::draw(c.d, c.p(x + 9, mid - 13), names[std::size_t(row)], 22 * c.scale, ink, true,
                  Face::Menu, narrow);
        c.text(view.x(s.box.x + 73), mid - 2, std::to_string(s.value[std::size_t(row)]).c_str(),
               23, ink, 1, Face::Menu, 0, true);
        c.rect(x + 3, top + 40, view.x(s.box.x + 74) - x - 3, 3.6f, shade(190, 22, 16, light));
        const float barX = view.x(s.box.x + 76), barW = 64 * kUnit;
        c.rect(barX - 2, mid - 14, barW + 4, 28, shade(12, 6, 5, light, 220), 2);
        c.outline(barX - 2, mid - 14, barW + 4, 28, shade(176, 150, 112, light), 2, 1.6f);
    }
    for (const auto& bar : s.bars) {
        const float bx = view.x(bar.box.x), by = bar.box.y * kUnit;
        const float bw = bar.box.w * kUnit, bh = bar.box.h * kUnit;
        const auto top = bar.bonus ? shade(30, 150, 52, light) : shade(218, 30, 22, light);
        const auto bottom = bar.bonus ? shade(8, 92, 28, light) : shade(146, 8, 6, light);
        c.shade(bx, by - 1, bw, bh + 2, top, bottom);
    }
}

void equipped(const View& view, const StoryEquipped& e) {
    const Canvas& c = view.c;
    // The letter sits left of centre in its cell, inside the frame of the picture.
    const float x = view.x(e.box.x + 6), y = (e.box.y + 7.5f) * kUnit;
    const float light = std::min(1.f, e.light);
    constexpr std::array<std::array<float, 2>, 4> rim{{{-2, 0}, {2, 0}, {0, -2}, {0, 3}}};
    for (const auto& [dx, dy] : rim)
        c.text(x + dx, y + dy, "E", 30, shade(48, 8, 4, light), 0.5f, Face::Menu);
    c.text(x, y, "E", 30, shade(236, 26, 18, light), 0.5f, Face::Menu);
}

struct Prompt {
    A action;
    const char* label;
};

// Right aligned, in the manner of the menus. A backing keeps them readable on a picture.
void prompts(const Canvas& c, const Binding& keys, float right, float y,
             std::initializer_list<Prompt> list, float alpha, bool backed) {
    constexpr float cap = 15, height = 28, between = 25, gap = 10;
    float width = -between;
    for (const auto& p : list)
        width += c.keyWidth(button(keys, p.action), height) + gap +
                 c.width(p.label, cap, Face::Menu) + between;
    if (backed)
        c.rect(right - width - 12, y - 21, width + 24, 42,
               opacity(IM_COL32(14, 9, 7, 176), alpha), 21);
    float x = right - width;
    for (const auto& p : list) {
        const auto& key = button(keys, p.action);
        if (alpha > 0.5f) c.key(x, y, key, keys.style, height);
        x += c.keyWidth(key, height) + gap;
        c.text(x, y, p.label, cap, opacity(IM_COL32(232, 224, 212, 255), alpha), 0, Face::Menu, 0,
               true);
        x += c.width(p.label, cap, Face::Menu) + between;
    }
}

struct Screen {
    const StoryWindow* dialogue = nullptr;
    const StoryWindow* choice = nullptr;
    const StoryPlaque* lastPlaque = nullptr;
    int plaques = 0;
    float plaqueLight = 0;
    bool cursor = false;
    bool list = false; // a selected line in the dialogue box itself
    bool said = false; // there are words in the dialogue box
};

Screen survey(const StoryFrame& frame) {
    Screen s;
    for (const auto& element : frame.elements) {
        if (const auto* w = std::get_if<StoryWindow>(&element)) {
            (w->box.w >= 200 ? s.dialogue : s.choice) = w;
        } else if (const auto* p = std::get_if<StoryPlaque>(&element)) {
            ++s.plaques;
            s.plaqueLight = std::max(s.plaqueLight, p->light);
            if (!s.lastPlaque || p->box.y > s.lastPlaque->box.y) s.lastPlaque = p;
        } else if (const auto* picture = std::get_if<StoryPicture>(&element)) {
            s.cursor |= picture->role == StoryPictureRole::Cursor;
        } else if (std::holds_alternative<StoryHighlight>(element)) {
            s.list = true;
        } else if (const auto* t = std::get_if<StoryText>(&element)) {
            s.said |= s.dialogue && t->y >= s.dialogue->box.y;
        }
    }
    return s;
}

struct Motion {
    std::array<float, 6> lit{};
    float next = 0; // opacity of the prompt to go on

    float waiting(bool on) {
        next = on ? std::min(1.f, next + ImGui::GetIO().DeltaTime / 0.16f) : 0.f;
        return next;
    }
    float light(StoryCommand command, bool selected) {
        float& value = lit[std::size_t(command)];
        const float step = ImGui::GetIO().DeltaTime / 0.11f;
        value = std::clamp(value + (selected ? step : -step), 0.f, 1.f);
        return value;
    }
};
Motion motion;

void hints(const View& view, const StoryFrame& frame, const Screen& s, const Binding& keys) {
    const Canvas& c = view.c;
    const float ready = motion.waiting(frame.waiting);
    const Prompt back{A::Cancel, "Back"};
    float right = view.x(308), y = 690;
    float inside = 0, low = 0; // bottom right of the dialogue box
    if (s.dialogue) {
        inside = view.x(s.dialogue->box.x + s.dialogue->box.w) - 18;
        low = (s.dialogue->box.y + s.dialogue->box.h) * kUnit - 25;
    }
    if (s.plaques > 1) {
        prompts(c, keys, view.x(s.lastPlaque->box.x + s.lastPlaque->box.w) - 12,
                (s.lastPlaque->box.y + s.lastPlaque->box.h) * kUnit + 30,
                {{A::Confirm, "Select"}, back}, 1, true);
    } else if ((s.choice || s.list) && s.dialogue) {
        prompts(c, keys, inside, low, {{A::Confirm, "Select"}, back}, 1, false);
    } else if (s.cursor && !s.said) {
        prompts(c, keys, right, y, {{A::Confirm, "Look"}, back}, 1, true);
    } else if (s.dialogue && s.said && ready > 0) {
        prompts(c, keys, inside, low, {{A::Confirm, "Next"}}, ready, false);
    } else if (frame.map) {
        prompts(c, keys, view.extended ? c.w - 32 : right, y, {{A::Confirm, "Enter"}}, 1, true);
    }
}

} // namespace

bool drawStory(ImDrawList& list, ImVec2 size) {
    const auto frame = native::currentStory();
    const float output = size.x / size.y;
    const float aspect = std::max(4.f / 3.f, std::min(output, bb_wide_aspect(output)));
    const bool extended = storySides() == StorySides::Extended;
    native::setStoryView(aspect); // also for the settings page to preview the other choice
    if (!frame || !textures.init()) return false;
    textures.collect();

    const Canvas c(list, size, aspect);
    View view{c, c.w * 0.5f - 480, c.w * 0.5f + 480, extended};
    const auto keys = input::detail::menuSnapshot();
    const Screen screen = survey(*frame);
    for (const auto& element : frame->elements)
        if (const auto* p = std::get_if<StoryPicture>(&element);
            p && p->role == StoryPictureRole::Map)
            view.shift = mapShift(view, p->box);

    const Caps caps = fit(view, *frame, keys);

    // Black behind the picture. Beside it, the pool hall panels are already there.
    if (extended)
        list.AddRectFilled({0, 0}, size, IM_COL32_BLACK);
    else
        list.AddRectFilled(c.p(view.left, 0), c.p(view.right, 720), IM_COL32_BLACK);
    list.PushClipRect(c.p(0, 0), c.p(c.w, 720), true);
    for (const auto& element : frame->elements) {
        if (const auto* p = std::get_if<StoryPicture>(&element)) {
            picture(view, *p, frame->map);
        } else if (const auto* s = std::get_if<StoryShade>(&element)) {
            rectangle(view, *s);
        } else {
            // What the game slides in from outside its picture stays outside ours.
            view.clip(view.left, view.right);
            if (const auto* l = std::get_if<StoryLine>(&element)) {
                c.line(view.x(l->x0 + 0.5f), (l->y0 + 0.5f) * kUnit, view.x(l->x1 + 0.5f),
                       (l->y1 + 0.5f) * kUnit, IM_COL32(l->rgb[0], l->rgb[1], l->rgb[2], 255),
                       kUnit);
            } else if (const auto* w = std::get_if<StoryWindow>(&element)) {
                window(view, *w);
            } else if (const auto* h = std::get_if<StoryHighlight>(&element)) {
                highlight(view, *h);
            } else if (const auto* t = std::get_if<StoryText>(&element)) {
                const auto cap = caps.find(holderOf(*frame, *t));
                words(view, *t, keys, cap == caps.end() ? kCap : cap->second, true);
            } else if (const auto* q = std::get_if<StoryPlaque>(&element)) {
                const bool selected = q->light > screen.plaqueLight * 0.75f;
                const float lit = motion.light(q->command, screen.plaques == 1 || selected);
                plaque(view, *q, lit, std::min(1.f, screen.plaqueLight));
            } else if (const auto* st = std::get_if<StoryStatus>(&element)) {
                status(view, *st);
            } else if (const auto* e = std::get_if<StoryEquipped>(&element)) {
                equipped(view, *e);
            }
            c.d.PopClipRect();
        }
    }
    if (!frame->elements.empty()) hints(view, *frame, screen, keys);
    list.PopClipRect();
    return true;
}

void closeStoryHud() {
    textures.close();
    motion = {};
}

} // namespace billiards::port
