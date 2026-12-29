// Backstreet Billiards PC port by djultra64.
// The balls as the game draws them in one ordering table, in its own 3D space.
#pragma once

#include "math.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace billiards::native {

// Sixteen RGB555 words copied from VRAM. 0x0000 is transparent.
using Palette = std::array<std::uint16_t, 16>;

// A rectangle inside a 4-bit texture page. tpage and clut are the PSX words.
struct TextureRect {
    std::uint16_t tpage = 0, clut = 0;
    int u = 0, v = 0, width = 0, height = 0;
};

enum class BallPattern : std::uint8_t {
    None,   // nothing printed on the body
    Cap,    // a round number at both ends of the local Z axis (balls 0..8)
    Stripe, // a coloured band around the local Y axis (balls 9..15)
};

// Where the printed texture lies on the ball. For a surface point p in local space,
// p = transpose(rotation) * worldNormal * radius:
//
//   side = p.z < 0 ? 1 : -1
//   u = centreU + side * scaleU * p.x
//   v = centreV + scaleV * p.y
//
// It covers p when hypot(p.x, p.y) <= limit (Cap) or abs(p.y) <= limit (Stripe).
// Elsewhere, and where the texel is transparent, the body shows. Texel centres are
// whole numbers, as in sampleDisc().
struct BallMark {
    BallPattern pattern = BallPattern::None;
    TextureRect texture;
    Palette colours{};
    double centreU = 0, centreV = 0, scaleU = 0, scaleV = 0, limit = 0;
};

// A flat square on the cloth, parallel to X and Z:
//   u = texture.u + (width - 1) * (0.5 + (x - centre.x) / (2 * half))
//   v = texture.v + (height - 1) * (0.5 - (z - centre.z) / (2 * half))
struct BallShadow {
    bool visible = false;
    video::Vec3 centre;
    double half = 0;
    TextureRect texture;
    Palette colours{};
};

struct Ball {
    int index = 0;        // 0 is the cue ball
    video::Vec3 centre;   // world space; Y points down
    video::Mat3 rotation; // local to world, orthonormal
    double radius = 0;
    BallMark mark;

    // The body is a shaded sprite in the original: entry 1 is its small highlight,
    // 2 the brightest body colour (upper side) and 15 the darkest (lower side).
    std::uint16_t bodyClut = 0;
    Palette body{};

    bool falling = false; // below its resting height, inside a pocket
    bool deep = false;    // over a ball's width down; the game sorts it behind the table
    BallShadow shadow;
};

// One of the faint cue balls that run along the aiming path. Added to the picture.
struct GhostBall {
    video::Vec3 centre;
    double radius = 0;
    double strength = 0; // multiplies the body colours; 5/128 to 40/128
    std::uint16_t bodyClut = 0;
    Palette body{};
};

// Emulation thread only. Where the last logic tick left a ball, before or after the
// scene that draws it.
video::Vec3 ballCentre(int index);

// Reads guest memory and VRAM, never writes them. Emulation thread only.
class BallCapture {
public:
    // Forgets the scene. Needed when the table scene ends; a new ordering table
    // replaces a sealed one by itself.
    void reset();

    void onLocalMatrix(std::uint32_t coordinate, std::uint32_t output); // 0x80084074: a0, a1
    void onSetMatrix(std::uint32_t matrix);                             // 0x80082A10: a0
    void onBalls();                                                     // 0x8007B98C
    void seal();                                                        // 0x800627EC

    const std::vector<Ball> &balls() const { return balls_; }
    const std::vector<GhostBall> &ghosts() const { return ghosts_; }

    // After seal(): whether the packet at this ordering table address draws the body,
    // highlight, number, stripe or shadow of a captured ball, or a ghost ball.
    bool ownsPacket(std::uint32_t tag) const;

private:
    void begin();
    void captureShadow(int index);
    void captureBall(int index);
    void captureGhost();
    void own(std::uint32_t tag);

    std::uint32_t coordinate_ = 0, output_ = 0;
    int count_ = 0; // balls the sorter visits; 0 until it runs
    double radius_ = 0;
    bool sealed_ = false;
    std::uint32_t seen_ = 0; // one bit per ball
    std::array<BallShadow, 16> shadows_{};
    std::vector<Ball> balls_;
    std::vector<GhostBall> ghosts_;
    std::vector<std::uint32_t> packets_;
};

} // namespace billiards::native
