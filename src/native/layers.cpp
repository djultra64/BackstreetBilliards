// Backstreet Billiards PC port by djultra64.
#include "layers.hpp"
#include "balls.hpp"
#include "hud_labels.hpp"
#include "world.hpp"

#include "gpu.h"
#include "mod_plugins.h"

#include <algorithm>
#include <array>
#include <cstdlib>

namespace billiards::native {
namespace {

// CAROM2.EXE, SLUS-00659. GsOT stores the highest bucket's address in +0x10.
constexpr std::uint32_t kDrawOt = 0x80083514u;
constexpr std::uint32_t kDrawEnvironment = 0x801185F0u;
constexpr std::uint32_t kDisplayWidth = 0x8016FB00u, kDisplayHeight = 0x80170008u;
constexpr std::uint32_t kOrderingTable = 0x801090B8u;
constexpr std::uint32_t kTags = 0x801070B0u;
constexpr std::uint32_t kBufferX = 0x800EF870u, kBufferY = 0x800EF874u;
constexpr std::uint32_t kPacketArena = 0x800EF968u, kArenaBytes = 48000;
constexpr std::uint32_t kCached = 0x80000000u, kRamBytes = 0x200000u;
constexpr int kFront = 1023;
constexpr LayerRect kFrame{0, 0, 511, 239};

std::uint32_t read32(std::uint32_t address) { return psx_mod_read_word(address); }

int read16(std::uint32_t address) {
    return static_cast<std::int16_t>(psx_mod_read_half(address));
}

int signed11(std::uint32_t value) { return int((value & 0x7FFu) ^ 0x400u) - 0x400; }

LayerRect intersect(LayerRect a, LayerRect b) {
    return {std::max(a.left, b.left), std::max(a.top, b.top),
            std::min(a.right, b.right), std::min(a.bottom, b.bottom)};
}

bool empty(LayerRect rect) { return rect.right < rect.left || rect.bottom < rect.top; }

bool fullscreen(LayerRect rect) {
    // The wide draw hook can already have extended an untextured curtain.
    return rect.left <= kFrame.left && rect.top <= kFrame.top &&
           rect.right >= kFrame.right && rect.bottom >= kFrame.bottom;
}

std::array<std::uint8_t, 3> rgb(std::uint32_t word) {
    return {std::uint8_t(word), std::uint8_t(word >> 8), std::uint8_t(word >> 16)};
}

class Decoder {
public:
    Decoder(Layers& out, const World* world, const BallCapture* balls)
        : out_(out), world_(world), balls_(balls) {}
    bool run(std::uint32_t orderingTable, LayerCaptureStage stage);

private:
    bool fail(LayerCaptureError error);
    bool environment(int page, LayerCaptureStage stage);
    bool packet(const std::uint32_t* words, int count);
    bool command(const std::uint32_t* words, unsigned op);
    void drawEnvironment(std::uint32_t word, unsigned op);
    bool fill(const std::uint32_t* words);
    bool rectangle(const std::uint32_t* words, unsigned op);
    bool polygon(const std::uint32_t* words, unsigned op);
    int line(const std::uint32_t* words, int count, unsigned op, bool polyline);
    void describeSprite(const std::uint32_t* words, int x, int y, int u, int v,
                        const LayerMaterial& material);
    bool miniature(const LayerRect& bounds, const LayerMaterial& material) const;
    bool sampleFramebuffer(const LayerMaterial& material) const;
    LayerMaterial material(unsigned op, bool textured, bool shaded, bool dither) const;
    LayerVertex vertex(std::uint32_t xy, std::uint32_t color, std::uint32_t uv = 0) const;
    void emit(const std::array<LayerVertex, 3>& vertices, const LayerMaterial& material,
              LayerRole role, bool fullWidth = false, LayerTopology type = LayerTopology::Triangle);
    void quad(const std::array<LayerVertex, 4>& vertices, const LayerMaterial& material,
              LayerRole role, bool fullWidth = false);
    void box(int x, int y, int w, int h, std::uint32_t color, LayerMaterial material,
             LayerRole role, bool fullWidth, int u = 0, int v = 0, int dx = 1, int dy = 1);

    Layers& out_;
    const World* world_;
    const BallCapture* balls_;
    LayerRect clip_;
    std::array<int, 2> bufferX_{}, bufferY_{};
    std::uint32_t arena_ = 0, mode_ = 0, window_ = 0, mask_ = 0, tag_ = 0, source_ = 0;
    int offsetX_ = 0, offsetY_ = 0, rank_ = -1;
    bool hostOwns_ = false, inArena_ = false, powerPanel_ = false;
};

bool Decoder::fail(LayerCaptureError error) {
    out_.error = error;
    out_.failedSource = source_;
    return false;
}

bool Decoder::environment(int page, LayerCaptureStage stage) {
    for (std::uint32_t i = 0; i < 2; ++i) {
        bufferX_[i] = read16(kBufferX + 2u * i);
        bufferY_[i] = read16(kBufferY + 2u * i);
        if (bufferX_[i] < 0 || bufferX_[i] + out_.width > 1024 ||
            bufferY_[i] < 0 || bufferY_[i] + out_.height > 512)
            return fail(LayerCaptureError::Scene);
    }
    out_.originX = bufferX_[page];
    out_.originY = bufferY_[page];
    arena_ = kPacketArena + std::uint32_t(page) * kArenaBytes;
    const auto e = kDrawEnvironment;
    if (stage == LayerCaptureStage::Draw) {
        const int left = read16(e) - out_.originX, top = read16(e + 2) - out_.originY;
        clip_ = intersect(kFrame, {left, top, left + read16(e + 4) - 1, top + read16(e + 6) - 1});
        offsetX_ = read16(e + 8) - out_.originX;
        offsetY_ = read16(e + 10) - out_.originY;
    } else {
        // The next draw's iris is applied after this hook. Its offset is still
        // the center of the same 512x240 framebuffer, even through the iris.
        clip_ = kFrame;
        offsetX_ = out_.width / 2;
        offsetY_ = out_.height / 2;
    }
    out_.worldClip = clip_;

    const std::uint32_t wx = psx_mod_read_half(e + 12), wy = psx_mod_read_half(e + 14);
    const std::uint32_t ww = psx_mod_read_half(e + 16), wh = psx_mod_read_half(e + 18);
    window_ = (((0u - ww) & 255u) >> 3) | ((((0u - wh) & 255u) >> 3) << 5) |
              (((wx & 255u) >> 3) << 10) | (((wy & 255u) >> 3) << 15);
    mode_ = (psx_mod_read_half(e + 20) & 0x1FFu) | (psx_mod_read_byte(e + 22) ? 0x200u : 0u);
    GpuDrawingEnvironment gpu{};
    gpu_get_drawing_environment(&gpu);
    mask_ = (gpu.mode >> 11) & 3u;
    return true;
}

bool Decoder::run(std::uint32_t orderingTable, LayerCaptureStage stage) {
    source_ = orderingTable;
    if ((orderingTable != kOrderingTable && orderingTable != kOrderingTable + 20u) ||
        read32(kDrawOt) != 0x27BDFFE8u || read32(kDisplayWidth) != std::uint32_t(out_.width) ||
        psx_mod_read_half(kDisplayHeight) != out_.height)
        return fail(LayerCaptureError::Scene);
    const int page = orderingTable == kOrderingTable ? 0 : 1;
    const std::uint32_t tags = kTags + std::uint32_t(page) * 4096u;
    if (read32(orderingTable) != 10u || read32(orderingTable + 4) != tags ||
        read32(orderingTable + 16) != tags + 4092u)
        return fail(LayerCaptureError::OrderingTable);
    if (!environment(page, stage))
        return false;

    if (stage == LayerCaptureStage::Built) {
        // GsDrawOt links the active page's black clear immediately before DMA.
        source_ = 0;
        LayerMaterial clear;
        clear.scissor = kFrame;
        box(0, 0, out_.width, out_.height, 0, clear, LayerRole::Clear, true);
    }

    std::uint32_t at = (tags + 4092u) & 0xFFFFFFu;
    std::array<std::uint32_t, 255> words{};
    for (int nodes = 0; nodes < 65536; ++nodes) {
        if (at & 0x800000u) {
            if (rank_ != kFront)
                return fail(LayerCaptureError::OrderingTable);
            out_.powerGlyph.present = out_.powerGlyph.source != 0 && powerPanel_;
            return true;
        }
        tag_ = kCached | at;
        source_ = tag_;
        if ((at & 3u) || at >= kRamBytes)
            return fail(LayerCaptureError::OrderingTable);
        const auto header = read32(tag_);
        const auto count = header >> 24;
        if (count > (kRamBytes - at - 4) / 4)
            return fail(LayerCaptureError::OrderingTable);
        if (!count) {
            // The first nonempty bucket follows the highest-address tag.
            // Zero-length DMA nodes from auxiliary OTs don't advance this OT.
            if (tag_ >= tags && tag_ < tags + 4096u) {
                const int nextRank = kFront - int((tag_ - tags) / 4);
                if (nextRank <= rank_)
                    return fail(LayerCaptureError::OrderingTable);
                rank_ = nextRank;
            }
        } else {
            inArena_ = tag_ >= arena_ && tag_ < arena_ + kArenaBytes;
            hostOwns_ = (world_ && world_->owns(tag_)) || (balls_ && balls_->ownsPacket(tag_));
            for (std::uint32_t i = 0; i < count; ++i)
                words[i] = read32(tag_ + 4 + 4 * i);
            if (!packet(words.data(), int(count)))
                return false;
        }
        at = header & 0xFFFFFFu;
    }
    return fail(LayerCaptureError::OrderingTable);
}

bool Decoder::packet(const std::uint32_t* words, int count) {
    int at = 0;
    while (at < count) {
        source_ = tag_ + 4u + 4u * std::uint32_t(at);
        const unsigned op = words[at] >> 24;
        int size = gpu_gp0_command_word_count(std::uint8_t(op));
        if (size < 0) {
            size = line(words + at, count - at, op, true);
        } else if (size > 0 && size <= count - at) {
            if (!command(words + at, op))
                return false;
        } else {
            return fail(LayerCaptureError::Command);
        }
        if (!size)
            return fail(LayerCaptureError::Command);
        at += size;
    }
    return true;
}

bool Decoder::command(const std::uint32_t* words, unsigned op) {
    if (op >= 0xE1 && op <= 0xE6)
        drawEnvironment(words[0], op);
    else if (op == 0x02)
        return fill(words);
    else if (op >= 0x20 && op < 0x40)
        return polygon(words, op);
    else if (op >= 0x40 && op < 0x60)
        line(words, (op & 0x10) ? 4 : 3, op, false);
    else if (op >= 0x60 && op < 0x80)
        return rectangle(words, op);
    else if (op >= 0x80 && op < 0xE0) {
        // The stock draw terminates with a tiny copy onto itself. Other
        // transfers may make a texture depend on this draw's framebuffer.
        if (op >= 0xA0 || ((words[1] ^ words[2]) & 0x01FF03FFu) != 0)
            return fail(LayerCaptureError::Feedback);
    }
    return true;
}

void Decoder::drawEnvironment(std::uint32_t word, unsigned op) {
    switch (op) {
    case 0xE1: mode_ = word & 0x00FFFFFFu; break;
    case 0xE2: window_ = word & 0x000FFFFFu; break;
    case 0xE3:
        clip_.left = int(word & 0x3FFu) - out_.originX;
        clip_.top = int((word >> 10) & 0x1FFu) - out_.originY;
        break;
    case 0xE4:
        clip_.right = int(word & 0x3FFu) - out_.originX;
        clip_.bottom = int((word >> 10) & 0x1FFu) - out_.originY;
        break;
    case 0xE5:
        offsetX_ = signed11(word) - out_.originX;
        offsetY_ = signed11(word >> 11) - out_.originY;
        break;
    case 0xE6: mask_ = word & 3u; break;
    }
}

LayerMaterial Decoder::material(unsigned op, bool textured, bool shaded, bool dither) const {
    LayerMaterial result;
    result.scissor = intersect(clip_, kFrame);
    result.tpage = std::uint16_t(mode_ & 0x1FFu);
    result.textureWindow = window_;
    if (op & 2u)
        result.blend = static_cast<LayerBlend>((mode_ >> 5) & 3u);
    result.textured = textured;
    result.rawTexture = textured && (op & 1u);
    result.gouraud = shaded;
    result.dither = dither && (mode_ & 0x200u);
    result.setMask = mask_ & 1u;
    result.checkMask = mask_ & 2u;
    return result;
}

LayerVertex Decoder::vertex(std::uint32_t xy, std::uint32_t color, std::uint32_t uv) const {
    return {float(signed11(xy) + offsetX_), float(signed11(xy >> 16) + offsetY_),
            float(uv & 255u), float((uv >> 8) & 255u), rgb(color)};
}

void Decoder::emit(const std::array<LayerVertex, 3>& vertices, const LayerMaterial& material,
                   LayerRole role, bool fullWidth, LayerTopology type) {
    if (empty(material.scissor))
        return;
    auto& layer = role == LayerRole::Clear || role == LayerRole::Background
        ? out_.background : out_.foreground;
    layer.push_back({vertices, material, type, role, source_, std::uint16_t(std::max(0, rank_)), fullWidth});
}

void Decoder::quad(const std::array<LayerVertex, 4>& vertices, const LayerMaterial& material,
                   LayerRole role, bool fullWidth) {
    emit({vertices[0], vertices[1], vertices[2]}, material, role, fullWidth);
    emit({vertices[2], vertices[1], vertices[3]}, material, role, fullWidth);
}

void Decoder::box(int x, int y, int w, int h, std::uint32_t color, LayerMaterial material,
                  LayerRole role, bool fullWidth, int u, int v, int dx, int dy) {
    // Texture coordinates are texel centers. Raster sample at a pixel's
    // center (+0.5) maps the first pixel to integer U,V in both directions.
    const float u0 = float(u) - 0.5f * float(dx), v0 = float(v) - 0.5f * float(dy);
    const float u1 = u0 + float(w * dx), v1 = v0 + float(h * dy);
    const auto shade = rgb(color);
    quad({LayerVertex{float(x), float(y), u0, v0, shade},
          LayerVertex{float(x + w), float(y), u1, v0, shade},
          LayerVertex{float(x), float(y + h), u0, v1, shade},
          LayerVertex{float(x + w), float(y + h), u1, v1, shade}},
         material, role, fullWidth);
}

bool Decoder::fill(const std::uint32_t* words) {
    const int x = int(words[1] & 0x3F0u) - out_.originX;
    const int y = int((words[1] >> 16) & 0x1FFu) - out_.originY;
    const int w = int(((words[2] & 0x3FFu) + 15u) & ~15u);
    const int h = int((words[2] >> 16) & 0x1FFu);
    if (w == 0 || h == 0)
        return true;

    LayerMaterial fill;
    fill.scissor = kFrame; // VRAM fill ignores the draw environment and offset.
    for (int shiftY : {-512, 0, 512}) {
        for (int shiftX : {-1024, 0, 1024}) {
            const int px = x + shiftX, py = y + shiftY;
            const LayerRect bounds{px, py, px + w - 1, py + h - 1};
            if (!empty(intersect(bounds, kFrame))) {
                const auto role = rank_ <= 0 ? LayerRole::Clear : LayerRole::Fade;
                box(px, py, w, h, words[0], fill, role, fullscreen(bounds));
            }
        }
    }
    return true;
}

bool Decoder::sampleFramebuffer(const LayerMaterial& material) const {
    const int depth = (material.tpage >> 7) & 3;
    auto limits = material.uvLimits;
    if ((material.textureWindow & 0x1Fu) || limits.left < 0 || limits.right > 255) {
        limits.left = 0;
        limits.right = 255;
    }
    if ((material.textureWindow & 0x3E0u) || limits.top < 0 || limits.bottom > 255) {
        limits.top = 0;
        limits.bottom = 255;
    }
    const int pageX = (material.tpage & 15) * 64;
    const int pageY = (material.tpage & 16) ? 256 : 0;
    const int divisor = depth == 0 ? 4 : (depth == 1 ? 2 : 1);
    const LayerRect pixels{pageX + limits.left / divisor, pageY + limits.top,
                           pageX + limits.right / divisor, pageY + limits.bottom};
    const int clutX = (material.clut & 63) * 16;
    const int clutY = (material.clut >> 6) & 511;
    const LayerRect clut{clutX, clutY, clutX + (depth == 0 ? 15 : 255), clutY};
    for (int page = 0; page < 2; ++page) {
        const LayerRect frame{bufferX_[page], bufferY_[page], bufferX_[page] + out_.width - 1,
                              bufferY_[page] + out_.height - 1};
        for (int shift : {-1024, 0}) {
            const LayerRect source{pixels.left + shift, pixels.top, pixels.right + shift, pixels.bottom};
            const LayerRect palette{clut.left + shift, clut.top, clut.right + shift, clut.bottom};
            if (!empty(intersect(source, frame)) || (depth < 2 && !empty(intersect(palette, frame))))
                return true;
        }
    }
    return false;
}

void Decoder::describeSprite(const std::uint32_t* words, int x, int y, int u, int v,
                             const LayerMaterial& material) {
    if (!inArena_ || rank_ != kFront || words[0] != 0x64808080u)
        return;
    if (material.tpage == 0x8Bu && words[1] == 0x003CFFF0u &&
        words[2] == 0x7FC06C80u && words[3] == 0x00240020u) {
        out_.powerGlyph.destination = {x + 2, y + 20, x + 20, y + 30};
        out_.powerGlyph.uv = {u + 2, v + 20, u + 20, v + 30};
        out_.powerGlyph.source = source_;
        out_.powerGlyph.tpage = material.tpage;
        out_.powerGlyph.clut = material.clut;
    }
    if (material.tpage == 0x8Bu && words[1] == 0x00400010u &&
        words[2] == 0x7FC070A0u && words[3] == 0x00200060u)
        powerPanel_ = true;
    if (material.tpage == 0x0Au && words[1] == 0x0050FF18u &&
        words[2] == 0x7FB0E050u && words[3] == 0x00100050u)
        out_.cameraBadge = true;
}

bool Decoder::rectangle(const std::uint32_t* words, unsigned op) {
    const bool parkedCursor = (tag_ == 0x800E7D50u || tag_ == 0x800E7D5Cu) &&
                              words[0] == 0x70000080u && words[1] == 0xFF84FEFCu;
    if (hostOwns_ || parkedCursor || (rank_ != kFront && (rank_ > 0 || !inArena_)))
        return true;

    constexpr std::array<int, 4> sizes{0, 1, 8, 16};
    const bool textured = op & 4u;
    const int size = sizes[(op >> 3) & 3u];
    int w = size, h = size;
    if (!size) {
        const auto wh = words[textured ? 3 : 2];
        w = textured ? int(wh & 0x3FFu) : std::min(int(wh & 0xFFFFu), 1023);
        h = textured ? int((wh >> 16) & 0x1FFu) : std::min(int(wh >> 16), 511);
    }
    if (!w || !h)
        return true;

    const int x = signed11(words[1]) + offsetX_, y = signed11(words[1] >> 16) + offsetY_;
    auto mat = material(op, textured, false, false);
    int u = 0, v = 0, du = 1, dv = 1;
    if (textured) {
        const auto uv = words[2];
        u = int(uv & 255u);
        v = int((uv >> 8) & 255u);
        du = (mode_ & 0x1000u) ? -1 : 1;
        dv = (mode_ & 0x2000u) ? -1 : 1;
        mat.clut = std::uint16_t(uv >> 16);
        const int lastU = u + (w - 1) * du, lastV = v + (h - 1) * dv;
        mat.uvLimits = {std::min(u, lastU), std::min(v, lastV),
                        std::max(u, lastU), std::max(v, lastV)};
        if (sampleFramebuffer(mat))
            return fail(LayerCaptureError::Feedback);
        if (size == 0)
            describeSprite(words, x, y, u, v, mat);
    }
    const bool full = !textured && fullscreen({x, y, x + w - 1, y + h - 1});
    const auto role = rank_ <= 0 ? LayerRole::Background : (full ? LayerRole::Fade : LayerRole::Hud);
    box(x, y, w, h, words[0], mat, role, full, u, v, du, dv);
    return true;
}

bool Decoder::miniature(const LayerRect& bounds, const LayerMaterial& material) const {
    if (!material.textured || rank_ != kFront) return false;
    const bool target = bounds.left >= 432 && bounds.right <= 480 && bounds.top >= 5 && bounds.bottom <= 52;
    // The editor uses the same model packets for its row of sixteen choices.
    const bool palette = bounds.left >= 32 && bounds.right <= 476 &&
                         bounds.top >= 48 && bounds.bottom <= 72 && read32(0x800E1BD8u) == 9;
    if (!target && !palette) return false;
    return hudMiniatureBall(source_, material) >= 0;
}

bool Decoder::polygon(const std::uint32_t* words, unsigned op) {
    const bool textured = op & 4u, shaded = op & 0x10u;
    const int count = (op & 8u) ? 4 : 3;
    const int stride = 1 + int(textured) + int(shaded);
    if (textured) {
        const auto tpage = words[2 + stride] >> 16;
        // Game texture state is updated even for packets replaced by 3D.
        mode_ = (mode_ & ~0x1FFu) | (tpage & 0x1FFu);
    }
    auto mat = material(op, textured, shaded, shaded || (textured && !(op & 1u)));
    if (textured)
        mat.clut = std::uint16_t(words[2] >> 16);

    std::array<LayerVertex, 4> vertices{};
    for (int i = 0; i < count; ++i) {
        const int xy = 1 + i * stride;
        vertices[i] = vertex(words[xy], words[shaded ? xy - 1 : 0], textured ? words[xy + 1] : 0);
    }
    LayerRect bounds{int(vertices[0].x), int(vertices[0].y), int(vertices[0].x), int(vertices[0].y)};
    auto limits = mat.uvLimits;
    if (textured)
        limits = {int(vertices[0].u), int(vertices[0].v), int(vertices[0].u), int(vertices[0].v)};
    for (int i = 1; i < count; ++i) {
        const auto& v = vertices[i];
        bounds.left = std::min(bounds.left, int(v.x));
        bounds.top = std::min(bounds.top, int(v.y));
        bounds.right = std::max(bounds.right, int(v.x));
        bounds.bottom = std::max(bounds.bottom, int(v.y));
        if (textured) {
            limits.left = std::min(limits.left, int(v.u));
            limits.top = std::min(limits.top, int(v.v));
            limits.right = std::max(limits.right, int(v.u));
            limits.bottom = std::max(limits.bottom, int(v.v));
        }
    }
    mat.uvLimits = limits;
    const bool icon = miniature(bounds, mat);
    if (!icon && (hostOwns_ || !inArena_ || rank_ != kFront))
        return true;
    // The cue guide can also allocate textured quads from the UI arena.
    if (!icon && textured && mat.tpage == 0x29u && mat.clut == 0x7808u)
        return true;
    if (textured && sampleFramebuffer(mat))
        return fail(LayerCaptureError::Feedback);

    const bool full = !textured && count == 4 &&
        fullscreen({bounds.left, bounds.top, bounds.right - 1, bounds.bottom - 1}) &&
        vertices[0].y == vertices[1].y && vertices[2].y == vertices[3].y &&
        vertices[0].x == vertices[2].x && vertices[1].x == vertices[3].x;
    const auto role = full ? LayerRole::Fade : LayerRole::Hud;
    const auto triangle = [&](const LayerVertex& a, const LayerVertex& b, const LayerVertex& c) {
        if (std::max({a.x, b.x, c.x}) - std::min({a.x, b.x, c.x}) < 1024 &&
            std::max({a.y, b.y, c.y}) - std::min({a.y, b.y, c.y}) < 512)
            emit({a, b, c}, mat, role, full);
    };
    triangle(vertices[0], vertices[1], vertices[2]);
    if (count == 4)
        triangle(vertices[2], vertices[1], vertices[3]);
    return true;
}

int Decoder::line(const std::uint32_t* words, int count, unsigned op, bool polyline) {
    if (count < 3)
        return 0;
    const bool shaded = op & 0x10u;
    const auto mat = material(op, false, shaded, shaded);
    const bool visible = !hostOwns_ && inArena_ && rank_ == kFront;
    auto previous = vertex(words[1], words[0]);
    const int stride = shaded ? 2 : 1;
    for (int i = 2; i < count; i += stride) {
        if (polyline && i > 2 && (words[i] & 0xF000F000u) == 0x50005000u)
            return i + 1;
        if (i + stride > count)
            return 0;
        const auto next = vertex(words[i + stride - 1], words[shaded ? i : 0]);
        if (visible && std::abs(next.x - previous.x) < 1024 && std::abs(next.y - previous.y) < 512)
            emit({previous, next, {}}, mat, LayerRole::Hud, false, LayerTopology::Line);
        previous = next;
    }
    return polyline ? 0 : count;
}

} // namespace

bool captureLayers(std::uint32_t orderingTable, Layers& out, LayerCaptureStage stage,
                   const World* world, const BallCapture* balls) {
    out.originX = out.originY = 0;
    out.width = 512;
    out.height = 240;
    out.worldClip = {};
    out.background.clear();
    out.foreground.clear();
    out.powerGlyph = {};
    out.cameraBadge = false;
    out.error = LayerCaptureError::None;
    out.failedSource = 0;
    if (Decoder(out, world, balls).run(orderingTable, stage))
        return true;
    out.background.clear();
    out.foreground.clear();
    out.powerGlyph = {};
    out.cameraBadge = false;
    return false;
}

} // namespace billiards::native
