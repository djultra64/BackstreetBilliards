// Backstreet Billiards PC port by djultra64.
#pragma once

#include <array>
#include <cstdint>
#include <vector>

namespace billiards::native {

class BallCapture;
class World;

struct LayerRect {
    int left = 0, top = 0, right = -1, bottom = -1; // inclusive, native framebuffer pixels
};

struct LayerVertex {
    float x = 0, y = 0;                         // top-left origin, native framebuffer pixels
    float u = 0, v = 0;                         // (0,0) is the center of the first texel
    std::array<std::uint8_t, 3> rgb{};
};

enum class LayerBlend : std::int8_t { Opaque = -1, Average, Add, Subtract, AddQuarter };
enum class LayerTopology : std::uint8_t { Triangle, Line };
enum class LayerRole : std::uint8_t { Clear, Background, Hud, Fade };

struct LayerMaterial {
    LayerRect scissor;
    LayerRect uvLimits{0, 0, 255, 255};          // inclusive, before texture-window remapping
    std::uint16_t tpage = 0, clut = 0;           // packed PS1 words, not VRAM coordinates
    std::uint32_t textureWindow = 0;            // GP0 E2 parameter
    LayerBlend blend = LayerBlend::Opaque;      // on textures, blend only STP texels
    bool textured = false;
    bool rawTexture = false;
    bool gouraud = false;
    bool dither = false;
    bool setMask = false;
    bool checkMask = false;
};

struct LayerPrimitive {
    std::array<LayerVertex, 3> vertices;         // a line uses the first two vertices
    LayerMaterial material;
    LayerTopology topology = LayerTopology::Triangle;
    LayerRole role = LayerRole::Hud;
    std::uint32_t source = 0;                   // cached RAM address of first GP0 word
    std::uint16_t bucket = 0;                   // draw order (0 back, 1023 front)
    // For the caller's widened viewport. A full-screen clear/fade can extend
    // over the scene margins when the iris is open. Ordinary HUD never extends.
    bool fullWidth = false;
};

struct PowerGlyphRegion {
    bool present = false;
    LayerRect destination;
    LayerRect uv;
    std::uint32_t source = 0;                   // containing sprite, which is still emitted
    std::uint16_t tpage = 0, clut = 0;
};

enum class LayerCaptureStage : std::uint8_t {
    Built,                                     // after the OT has been built, before the next iris update
    Draw                                       // at GsDrawOt, with the real DRAWENV scissor
};
enum class LayerCaptureError : std::uint8_t { None, Scene, OrderingTable, Command, Feedback };

struct Layers {
    int originX = 0, originY = 0;                // VRAM origin of this particular OT page
    int width = 512, height = 240;
    LayerRect worldClip;
    std::vector<LayerPrimitive> background;     // clear and any 2D behind the world
    std::vector<LayerPrimitive> foreground;     // ordered HUD, windows and fades
    PowerGlyphRegion powerGlyph;
    bool cameraBadge = false;
    LayerCaptureError error = LayerCaptureError::None;
    std::uint32_t failedSource = 0;
};

// Emulation thread, SLUS-00659 table OT (0x801090B8 + buffer*20).
// Built is for 0x800627EC. It synthesizes the stock black clear if the next
// GsDrawOt has yet to link it, and leaves the upcoming iris to the caller.
// Draw is for 0x80083514 from 0x80062638. It follows the actual draw cut.
// Pass World and BallCapture after seal() to exclude their visible 3D packets.
// Both read guest RAM only and copy the output. Resolve textures against
// the VRAM for the same scene. On false discard the layers and use the PS1
// presentation. The result reports the reason and offending source.
bool captureLayers(std::uint32_t orderingTable, Layers& out,
                   LayerCaptureStage stage = LayerCaptureStage::Built,
                   const World* world = nullptr, const BallCapture* balls = nullptr);

} // namespace billiards::native
