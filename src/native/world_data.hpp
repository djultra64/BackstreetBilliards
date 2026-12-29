// Native scene for Backstreet Billiards, by djultra64.
// The table, the room and the cues as plain geometry, ready for a 3D renderer.
#pragma once

#include "math.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace billiards::native {

using video::Affine;
using video::Mat3;
using video::Projection;
using video::Vec3;

// Which object of the game a piece of geometry belongs to.
enum class Part : std::uint8_t { Table, Room, Cue, Rack, Other, CueShadow, Guide };

// What it is made of, as far as the model's place in the scene tells.
enum class Surface : std::uint8_t {
    Unknown,
    Cloth,      // playing bed
    Cushion,    // cushion noses and pocket jaws, covered in cloth
    Rail,       // rail tops; the sights are painted on their texture
    RailTrim,   // strip and outer side below the rail top
    Pocket,     // pocket liners
    PocketTrim, // rims around the pockets
    Corner,     // corner castings
    Body,       // apron, legs and underside
    Wall,       // walls and everything standing against them
    Floor,
    Cue,
    Rack,
    CueShadow,
    Guide,
};

// Units are the game's: x along the table, y down, z across. 1 unit = 0.762 mm.
struct Vertex {
    float position[3];
    float normal[3];       // outward, unit length
    float uv[2];           // texels inside the texture page, as stored in the model
    std::uint8_t color[4]; // r, g, b, 255
    std::uint8_t uvMin[2], uvMax[2]; // texels the polygon may sample, inclusive
};

struct Material {
    std::uint16_t texpage = 0; // GP0 attribute, bits 0-8
    std::uint16_t clut = 0;    // GP0 attribute
    std::int8_t semi = -1;     // -1 opaque, else 0 (B+F)/2, 1 B+F, 2 B-F, 3 B+F/4
    bool textured = false;
    bool raw = false;    // texels are not multiplied by the colour
    bool shaded = false; // colour differs between vertices
    bool lit = false;    // colour is a base colour, see Light
    Surface surface = Surface::Unknown;

    int pageX() const { return (texpage & 15) * 64; }
    int pageY() const { return (texpage >> 4 & 1) * 256; }
    int depth() const { return texpage >> 7 & 3; } // 0: 4 bits, 1: 8 bits, 2: 15 bits
    int clutX() const { return (clut & 63) * 16; }
    int clutY() const { return clut >> 6 & 511; }

    bool operator==(const Material &o) const {
        return texpage == o.texpage && clut == o.clut && semi == o.semi &&
               textured == o.textured && raw == o.raw && shaded == o.shaded && lit == o.lit &&
               surface == o.surface;
    }
};

struct Batch {
    std::uint32_t first = 0, count = 0; // vertices, three per triangle
    Material material;
};

// One complete model. Never changes once published: a model the game replaces
// or rewrites comes back as a new Mesh with a new id.
struct Mesh {
    std::uint64_t id = 0; // never reused, so it can key a vertex buffer
    std::uint32_t model = 0;
    std::vector<Vertex> vertices;
    std::vector<Batch> batches; // opaque ones first
    Vec3 low, high;
};

// GTE light sources. For a lit material, per channel:
//   result = color * clamp(ambient + source * max(direction * normal, 0), 0, 8)
struct Light {
    Mat3 direction; // object space
    Mat3 source;
    Vec3 ambient;
};

struct Instance {
    Part part = Part::Other;
    std::uint8_t index = 0; // table part, wall or player
    // A room wall is hidden if the current viewing point is outside it.
    // A zero plane keeps every other object visible from either side.
    Vec3 inward{};
    double plane = 0;
    std::shared_ptr<const Mesh> mesh;
    Affine world;
    Projection projection;
    Light light;
};

struct Camera {
    // Rigid motion followed by the game's 0.625 vertical scale, which makes the
    // 512x240 picture 4:3. Applies to world coordinates.
    Affine view;
    Vec3 eye;
    Projection projection;
};

// Where the table stands, in world coordinates. It is centred on x = z = 0.
struct TableBounds {
    bool valid = false;
    std::uint32_t type = 0;               // the game's table number
    double playX = 0, playZ = 0;          // half size between cushion noses
    double outerX = 0, outerZ = 0;        // half size to the outside of the rails
    double bedY = 0, railY = 0, floorY = 0; // heights; smaller is higher
    double ballY = 0;                     // centre of a ball lying on the bed
};

// From one tick to the next: to another place, not at all, or along a path.
enum class Step : std::uint8_t { Cut, Rest, Moves };

// The cue from its own controls (0x80068960), without the game's rounding.
// Angles use 4096 units per turn. A negative pitch lifts the butt.
struct CuePose {
    bool valid = false;
    bool struck = false; // the shot is away: at the ball, and no longer drawn
    int ball = 0; // number of the ball it points at
    Vec3 centre;  // of that ball
    double yaw = 0, pitch = 0;
    double side = 0, height = 0, reach = 0; // of the tip, from the centre

    Affine world() const {
        const Mat3 r = video::aroundY(yaw) * video::aroundX(pitch);
        return {r, centre + r * Vec3{side, height, -reach}};
    }
};

inline CuePose between(const CuePose &a, const CuePose &b, double t) {
    CuePose out = a;
    out.centre = video::between(a.centre, b.centre, t);
    out.yaw += video::turnBetween(a.yaw, b.yaw) * t;
    out.pitch += (b.pitch - a.pitch) * t;
    out.side += (b.side - a.side) * t;
    out.height += (b.height - a.height) * t;
    out.reach += (b.reach - a.reach) * t;
    return out;
}

// Shadow of the first cue: its outline on the ground, in order.
struct CueShadow {
    Vec3 corners[4];
    Vec3 local[4];        // the same corners on the cue
    bool follows = false; // `local` gives the captured corners
    std::uint32_t rgb = 0;

    void place(const CuePose &cue, Vec3 out[4]) const {
        const Vec3 at = cue.world().t;
        const Mat3 lean = video::aroundX(cue.pitch), turn = video::aroundY(cue.yaw);
        for (int i = 0; i < 4; ++i) {
            Vec3 p = lean * local[i];
            p.y = 0;
            out[i] = turn * p + Vec3{at.x, 0, at.z};
        }
    }
};

struct Scene {
    Camera camera;
    TableBounds table;
    std::uint32_t textureWindow = 0; // GP0(E2h) argument in force for the scene
    std::vector<Instance> instances;
    // The rest has no model. Draw it after the opaque meshes, with depth test and
    // no depth write. The guide is in world coordinates.
    std::vector<CueShadow> shadows;
    std::vector<Vertex> effectVertices;
    std::vector<Batch> effects;

    void clear() {
        table = {};
        textureWindow = 0;
        instances.clear();
        shadows.clear();
        effectVertices.clear();
        effects.clear();
    }
};

inline constexpr int kNativeWidth = 512, kNativeHeight = 240;

// OpenGL clip matrix, row major, for column vectors in view space (after
// Camera::view). `widen` is the picture's aspect ratio divided by 4/3.
// Front faces are clockwise: glFrontFace(GL_CW).
inline void clipMatrix(const Projection &p, double widen, double zNear, double zFar,
                       double out[4][4]) {
    const double sx = 2.0 / (kNativeWidth * widen), sy = 2.0 / kNativeHeight;
    const double rows[4][4] = {
        {p.h * sx, 0, p.ofx * sx, 0},
        {0, -p.h * sy, -p.ofy * sy, 0},
        {0, 0, (zFar + zNear) / (zFar - zNear), -2.0 * zFar * zNear / (zFar - zNear)},
        {0, 0, 1, 0}};
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j)
            out[i][j] = rows[i][j];
}

} // namespace billiards::native
