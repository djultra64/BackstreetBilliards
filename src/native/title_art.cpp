// Backstreet Billiards PC port by djultra64.
#include "title_art.hpp"

#include "mod_plugins.h"

#include <algorithm>
#include <cstddef>

// All addresses belong to CAROM2.EXE from SLUS-00659.
namespace billiards::native {
namespace {

// The title loop's call to GsDrawOt identifies CAROM2.EXE.
constexpr std::uint32_t kDrawCall = 0x800282E4u, kDrawCallWord = 0x0C020D45u;
constexpr std::uint32_t kGameMode = 0x800E1BD8u; // 1: title
constexpr std::uint32_t kFade = 0x800E1704u;     // s16, 0 to 128, whole picture

// The title comes up in steps. Each one takes a light from 0 to 255.
constexpr std::uint32_t kStep = 0x800E1714u;   // from 6 on, Press Start Button is there
constexpr std::uint32_t kLights = 0x800E3588u; // s16[7], the last one is the pulse

constexpr std::uint32_t kSpriteSets = 0x800E1710u, kTitleSets = 0x800B3904u;
constexpr std::uint32_t kSprites = 0x800B38ACu; // {parts, count}, a part has 16 bytes
constexpr std::uint32_t kTextures = 0x800E1DB8u;

constexpr int kVramWidth = 1024, kVramHeight = 512;

std::uint32_t read32(std::uint32_t address) { return psx_mod_read_word(address); }
int read16(std::uint32_t address) { return static_cast<std::int16_t>(psx_mod_read_half(address)); }

bool inRam(std::uint32_t address, std::uint32_t size) {
    return address >= 0x80010000u && address < 0x80200000u && (address & 3u) == 0 &&
           size <= 0x80200000u - address;
}

bool inVram(int x, int y, int width, int height) {
    return x >= 0 && y >= 0 && width > 0 && height > 0 && x + width <= kVramWidth &&
           y + height <= kVramHeight;
}

struct Expected {
    TitleLayerId id;
    int sprite, x, y, width, height, tileWidth, bits;
};
constexpr Expected kExpected[]{
    {TitleLayerId::Background, 0, 0, 0, 320, 240, 320, 16},
    {TitleLayerId::TopBand, 1, 0, 0, 320, 32, 16, 4},
    {TitleLayerId::BottomBand, 2, 0, 152, 320, 88, 16, 4},
    {TitleLayerId::Shadow, 5, 16, 4, 288, 160, 288, 8},
    {TitleLayerId::Logo, 6, 16, 4, 288, 160, 288, 8},
};

// The game cuts each picture in parts for the PS1's 256 texel pages. Joins them again.
bool readImage(TitleLayer &out, const Expected &expected) {
    const std::uint32_t entry = kSprites + std::uint32_t(expected.sprite) * 8;
    const std::uint32_t parts = read32(entry), count = read32(entry + 4);
    if (count < 1 || count > 20 || !inRam(parts, count * 16))
        return false;
    const int texture = read16(parts);
    int width = 0;
    for (std::uint32_t i = 0; i < count; ++i) {
        const std::uint32_t part = parts + i * 16;
        const int w = read16(part + 6);
        if (read16(part) != texture || read16(part + 2) != expected.x + width ||
            read16(part + 4) != expected.y || w <= 0 || read16(part + 8) != expected.height ||
            read16(part + 10) != width % expected.tileWidth || read16(part + 12) != 0)
            return false;
        width += w;
    }
    const std::uint32_t at = read32(kTextures) + std::uint32_t(texture) * 32;
    if (width != expected.width || texture < 0 || !inRam(at, 32))
        return false;

    const int depth = read16(at + 28) & 3, clut = psx_mod_read_half(at + 26);
    if (depth > 2 || 4 << depth != expected.bits)
        return false;
    out.id = expected.id;
    out.x = expected.x;
    out.y = expected.y;
    out.width = expected.width;
    out.height = expected.height;
    out.tileWidth = expected.tileWidth;
    out.bits = expected.bits;
    out.vramX = read16(at + 16);
    out.vramY = read16(at + 18);
    if (out.bits != 16) {
        out.clutX = (clut & 63) * 16;
        out.clutY = clut >> 6 & 511;
    }
    return inVram(out.vramX, out.vramY, out.tileWidth * out.bits / 16, out.height) &&
           (out.bits == 16 || inVram(out.clutX, out.clutY, 1 << out.bits, 1));
}

} // namespace

bool readTitleArt(TitleArt &out) {
    out = {};
    if (read32(kDrawCall) != kDrawCallWord || read32(kGameMode) != 1 ||
        read32(kSpriteSets) != kTitleSets || read32(kTitleSets) != kSprites)
        return false;
    TitleArt art;
    for (std::size_t i = 0; i < art.layers.size(); ++i)
        if (!readImage(art.layers[i], kExpected[i]))
            return false;

    const int fade = std::clamp(read16(kFade), 0, 128);
    const auto light = [](int i) {
        return std::clamp(read16(kLights + std::uint32_t(i) * 2), 0, 255);
    };
    // Dark layers grow with their light and then follow the fade.
    const auto dark = [&](int i) { return light(i) == 255 ? std::max(fade * 2 - 1, 0) : light(i); };
    // Bright ones are added at half light until they are complete.
    const auto bright = [&](int i) { return light(i) == 255 ? fade : light(i) / 2; };

    auto &[background, top, bottom, shadow, logo] = art.layers;
    background.brightness = fade;
    top.brightness = dark(1);
    bottom.brightness = dark(2);
    shadow.brightness = dark(5);
    logo.brightness = bright(5);
    top.blend = bottom.blend = shadow.blend = TitleBlend::Subtract;
    logo.blend = light(5) == 255 ? TitleBlend::Opaque : TitleBlend::Add;

    art.credits = {bright(4), bright(3)};
    if (static_cast<std::int32_t>(read32(kStep)) >= 6) {
        art.start = fade;
        art.startGlow = std::min(255 - light(6), std::max(fade * 2 - 1, 0)) / 2;
    }
    out = art;
    return true;
}

bool decodeTitleLayer(const TitleLayer &layer, std::span<const std::uint16_t> vram,
                      std::vector<std::uint8_t> &rgba) {
    rgba.clear();
    const int bits = layer.bits;
    if (vram.size() < std::size_t(kVramWidth) * kVramHeight ||
        (bits != 4 && bits != 8 && bits != 16) || layer.tileWidth <= 0 ||
        layer.tileWidth > kVramWidth ||
        !inVram(layer.vramX, layer.vramY, layer.tileWidth * bits / 16, layer.height) ||
        (bits != 16 && !inVram(layer.clutX, layer.clutY, 1 << bits, 1)))
        return false;
    const auto word = [&](int x, int y) { return vram[std::size_t(y) * kVramWidth + x]; };
    const int perWord = 16 / bits;
    rgba.reserve(std::size_t(layer.tileWidth) * layer.height * 4);
    for (int y = 0; y < layer.height; ++y) {
        for (int x = 0; x < layer.tileWidth; ++x) {
            unsigned c = word(layer.vramX + x / perWord, layer.vramY + y);
            if (bits != 16) {
                const unsigned index = c >> (x % perWord * bits) & ((1u << bits) - 1);
                c = word(layer.clutX + int(index), layer.clutY);
            }
            // Every texel of this art has bit 15 set, so blending is the same for all of a
            // layer. Without it the PS1 would draw the texel opaque: this is other art.
            if (c != 0 && c < 0x8000u) {
                rgba.clear();
                return false;
            }
            for (int shift = 0; shift < 15; shift += 5) {
                const unsigned v = c >> shift & 31u;
                rgba.push_back(static_cast<std::uint8_t>(v << 3 | v >> 2));
            }
            rgba.push_back(c ? 255 : 0);
        }
    }
    return true;
}

} // namespace billiards::native
