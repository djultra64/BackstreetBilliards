// Backstreet Billiards PC port by djultra64.
// The title screen as separate layers, decoded from the disc art that the game has in VRAM.
#pragma once

#include <array>
#include <cstdint>
#include <span>
#include <vector>

namespace billiards::native {

// $ra at the entry of GsDrawOt (0x80083514) when the title loop calls it. Nothing else
// returns there, and memory then matches the ordering table about to be drawn.
inline constexpr std::uint32_t kTitleDrawReturn = 0x800282ECu;

enum class TitleLayerId : std::uint8_t {
    Background, // sky, moon and blurred buildings: one 320x240 picture
    TopBand,    // darkens the top. One 16 wide tile, the same all along
    BottomBand, // darkens the bottom. Same
    Shadow,     // soft shape of the logo, darkens what is behind. Moves with it
    Logo,       // skyline, Backstreet, ball and BILLIARDS: one 288x160 picture
};

// c is the texel times brightness / 128, clamped to white. Texels at 0 change nothing.
enum class TitleBlend : std::uint8_t {
    Opaque,   // c
    Add,      // behind + c
    Subtract, // behind - c
};

struct TitleLayer {
    TitleLayerId id{};
    TitleBlend blend{};
    int x = 0, y = 0, width = 0, height = 0; // in the 320x240 picture
    int tileWidth = 0;  // same as width, or 16 on the bands, which repeat across the screen
    int brightness = 0; // 0 to 255; 128 leaves the texel as it is

    // The whole image in VRAM, not a PS1 page: it may be wider than 256 texels.
    int vramX = 0, vramY = 0; // in 16-bit words
    int bits = 0;             // per texel: 4, 8 or 16
    int clutX = 0, clutY = 0; // not used with 16 bits
};

struct TitleArt {
    std::array<TitleLayer, 5> layers; // in drawing order, over black

    // For the lettering that is not in the layers. 0 to 128, with the game's own timing.
    std::array<int, 2> credits{}; // ASCII at y 188, argent at y 204, both centred on x 160
    int start = 0;                // Press Start Button, centred on (160, 176)
    int startGlow = 0;            // light behind it, which comes and goes
};

// Reads guest memory, never writes it. Emulation thread, at the call described above.
// False: this is not the known title screen, show the game's own.
bool readTitleArt(TitleArt &out);

// Straight RGBA, tileWidth x height, top row first. Texels at 0 give four zeros. Brightness
// is not applied, so the result stays good while the title is on screen: decode it once.
// vram: 1024x512 words, copied at the same call. Pure, any thread.
bool decodeTitleLayer(const TitleLayer &layer, std::span<const std::uint16_t> vram,
                      std::vector<std::uint8_t> &rgba);

} // namespace billiards::native
