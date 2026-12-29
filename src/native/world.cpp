// Native scene for Backstreet Billiards, by djultra64.
// Imports the table, the room and the cues from the game's memory.
//
// The models use a format of their own: groups of records of one type, each
// record holding its vertices and two ready GPU packets, one per framebuffer.
// The game writes screen positions (and lit colours) into those packets while
// it draws; the texture attributes and the fixed colours never change, so a
// polygon can be read whether or not the game has ever drawn it.
#include "world.hpp"
#include "balls.hpp"
#include "room_detail.hpp"
#include "diner_detail.hpp"
#include "cue_detail.hpp"
#include "table_detail.hpp"
#include "trick_room.hpp"

#include "mod_plugins.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <utility>

namespace billiards::native {
namespace {

using video::compose;
using video::cross;
using video::dot;
using video::length;

// CAROM2.EXE (USA).
constexpr std::uint32_t kGsDrawOt = 0x80083514u;
constexpr std::uint32_t kGsDrawOtWord = 0x27BDFFE8u;
constexpr std::uint32_t kCamera = 0x801726A0u; // GsWSMATRIX
constexpr std::uint32_t kDrawEnvironment = 0x801185F0u;
constexpr std::uint32_t kPacketPointer = 0x8010910Cu; // GsOUT_PACKET_P
constexpr std::uint32_t kTableType = 0x800E1C7Cu;

constexpr std::uint32_t kObjectStride = 0xD0u;
constexpr std::uint32_t kTable = 0x80117640u, kTableParts = 19;
constexpr std::uint32_t kRoom = 0x80119388u, kRoomParts = 6;
constexpr std::uint32_t kRoomDrawn = 0x800BDB2Eu;  // byte
constexpr std::uint32_t kRoomQuads = 0x800C6AE4u;  // [type][wall][4] SVECTOR
constexpr std::uint32_t kCues = 0x8015EB40u;
constexpr std::uint32_t kRack = 0x8017CD30u;
constexpr std::uint32_t kPhase = 0x800E12B8u, kPlayer = 0x800E1544u, kCpu = 0x800C57E8u;
constexpr std::uint32_t kCueBall = 0x800E1ACCu;
constexpr std::uint32_t kCueSide = 0x800E1CA8u, kCueHeight = 0x800E1CACu;
constexpr std::uint32_t kCuePull = 0x800E1CB0u;    // per cue
constexpr std::uint32_t kPower = 0x800E1CD0u, kStep = 0x800E1DD0u;
constexpr std::uint32_t kCueOutline = 0x800C6AC4u; // SVECTOR[4], on the cue

// More than this in one tick is another shot, not a movement of the cue.
constexpr double kCueJump = 64.0;
// Speed at which the butt comes down: a share of the rest, and at least this much.
// The angle button moves it 11 per tick.
constexpr double kLowerShare = 0.3, kLowerLeast = 12.0;
constexpr double kRoomH = 900.0;

// Return addresses of the calls that place the guide and the cue shadow.
constexpr std::uint32_t kLineStartSite = 0x800798A4u, kLineSite = 0x800799E0u;
constexpr std::uint32_t kShadowSite = 0x80077C0Cu, kShadowOuterSite = 0x80077CA4u;
constexpr std::uint32_t kTableCoordinate = 0x80170064u;
constexpr double kLineHalfWidth = 1.5;
constexpr std::uint32_t kPlayLength = 0x800E1B10u, kPlayWidth = 0x800E1AFCu;
constexpr std::uint32_t kBallHeight = 0x800E1AB8u;
constexpr double kFloor = 1306.0; // the height the game drops shadows to
constexpr double kRailTopDepth = 24.0; // how far the rail top falls outwards
constexpr double kDecalLift = 1.0;

constexpr std::uint32_t kMaxGroups = 256, kMaxRecords = 8192;
constexpr std::size_t kMaxCalls = 1024, kMaxMeshes = 64;

struct RecordLayout {
    std::uint16_t mode;
    std::uint8_t stride, packet, size, vertices;
};
constexpr RecordLayout kRecordLayouts[] = {
    {0x2000, 76, 36, 20, 3},  {0x3004, 116, 60, 28, 3}, {0x2004, 100, 44, 28, 3},
    {0x2400, 96, 32, 32, 3},  {0x3400, 128, 48, 40, 3}, {0x3000, 108, 52, 28, 3},
    {0x2101, 64, 24, 20, 3},  {0x3101, 80, 24, 28, 3},  {0x2501, 88, 24, 32, 3},
    {0x3501, 104, 24, 40, 3}, {0x2901, 80, 32, 24, 4},  {0x3901, 104, 32, 36, 4},
    {0x2d01, 112, 32, 40, 4}, {0x3d01, 136, 32, 52, 4}, {0x2800, 92, 44, 24, 4},
    {0x3800, 140, 68, 36, 4}, {0x2804, 128, 56, 36, 4}, {0x3804, 152, 80, 36, 4},
    {0x2c00, 120, 40, 40, 4}, {0x3c00, 168, 64, 52, 4},
};

// Lit records keep normals and base colours between the vertices and the packet.
bool isLit(const RecordLayout &l) { return !(l.mode & 1u); }
std::uint32_t normalCount(const RecordLayout &l) {
    return !isLit(l) ? 0u : l.mode & 0x1000u ? l.vertices : 1u;
}
std::uint32_t baseColorCount(const RecordLayout &l) {
    return !isLit(l) || (l.mode & 0x400u) ? 0u : l.mode & 4u ? l.vertices : 1u;
}

const RecordLayout *findLayout(std::uint32_t mode) {
    const std::uint32_t key = mode & 0xFFFFFDFFu; // bit 9 is semi-transparency
    for (const RecordLayout &layout : kRecordLayouts)
        if (layout.mode == key)
            return &layout;
    return nullptr;
}

std::uint32_t read32(std::uint32_t address) { return psx_mod_read_word(address); }
int read16(std::uint32_t address) { return static_cast<std::int16_t>(psx_mod_read_half(address)); }
double readLong(std::uint32_t address) { return double(std::int32_t(read32(address))); }
bool inRam(std::uint32_t address, std::uint32_t size = 4) {
    return (address >> 24) == 0x80u && (address & 3u) == 0 && (address & 0xFFFFFFu) < 0x200000u &&
           size <= 0x200000u - (address & 0xFFFFFFu);
}

Vec3 readVector(std::uint32_t address) {
    return {double(read16(address)), double(read16(address + 2)), double(read16(address + 4))};
}

Affine readMatrix(std::uint32_t address) {
    Affine out;
    for (int i = 0; i < 9; ++i)
        out.r.m[i / 3][i % 3] = read16(address + std::uint32_t(i) * 2u) / 4096.0;
    out.t = {readLong(address + 0x14), readLong(address + 0x18), readLong(address + 0x1C)};
    return out;
}

Mat3 controlMatrix(const CPUState &cpu, int base) {
    Mat3 out;
    for (int i = 0; i < 9; ++i) {
        const std::uint32_t word = cpu.gte_ctrl[base + i / 2];
        out.m[i / 3][i % 3] = std::int16_t((i & 1) ? word >> 16 : word & 0xFFFFu) / 4096.0;
    }
    return out;
}

Vec3 controlVector(const CPUState &cpu, int base) {
    return {double(std::int32_t(cpu.gte_ctrl[base])), double(std::int32_t(cpu.gte_ctrl[base + 1])),
            double(std::int32_t(cpu.gte_ctrl[base + 2]))};
}

// World placement of a GsCOORDINATE2, without the rounding of the GTE.
bool coordinateWorld(std::uint32_t coordinate, Affine &out) {
    if (!inRam(coordinate, 0x50))
        return false;
    out = readMatrix(coordinate + 4u);
    for (int depth = 0; depth < 8; ++depth) {
        coordinate = read32(coordinate + 0x48u);
        if (coordinate == 0)
            return true;
        if (!inRam(coordinate, 0x50))
            return false;
        out = compose(readMatrix(coordinate + 4u), out);
    }
    return false;
}

bool closeTo(const Affine &a, const Affine &b) {
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            if (std::fabs(a.r.m[i][j] - b.r.m[i][j]) > 0.01)
                return false;
    const Vec3 d = a.t - b.t;
    return std::max({std::fabs(d.x), std::fabs(d.y), std::fabs(d.z)}) <= 8.0;
}

int arrayIndex(std::uint32_t object, std::uint32_t base, std::uint32_t count) {
    const std::uint32_t offset = object - base;
    return offset % kObjectStride == 0 && offset / kObjectStride < count
               ? int(offset / kObjectStride) : -1;
}

Part partOf(std::uint32_t object, int &index) {
    if ((index = arrayIndex(object, kTable, kTableParts)) >= 0)
        return Part::Table;
    if ((index = arrayIndex(object, kRoom, kRoomParts)) >= 0)
        return Part::Room;
    if ((index = arrayIndex(object, kCues, 2)) >= 0)
        return Part::Cue;
    index = 0;
    return object == kRack ? Part::Rack : Part::Other;
}

// The parts of a table are drawn in a fixed order that depends on its type.
Surface tableSurface(std::uint32_t type, int part) {
    if (type == 6 || type == 7) // without pockets
        return part == 0   ? Surface::Cushion
               : part <= 4 ? Surface::Rail
               : part == 5 ? Surface::Cloth
               : part == 6 ? Surface::Body
                           : Surface::Unknown;
    if (part <= 6)
        return Surface::Cushion;
    if (part <= 10)
        return Surface::Rail;
    if (part == 11)
        return Surface::Pocket;
    if (type == 2 || type == 3 || type == 5)
        return part == 12 ? Surface::Cloth : part == 13 ? Surface::Body : Surface::Corner;
    return part == 12   ? Surface::PocketTrim
           : part == 13 ? Surface::Cloth
           : part == 14 ? Surface::Body
                        : Surface::Corner;
}

void store(float out[3], Vec3 v) {
    out[0] = float(v.x);
    out[1] = float(v.y);
    out[2] = float(v.z);
}
Vec3 load(const float in[3]) { return {in[0], in[1], in[2]}; }

void setColor(Vertex &v, std::uint32_t rgb) {
    v.color[0] = std::uint8_t(rgb);
    v.color[1] = std::uint8_t(rgb >> 8);
    v.color[2] = std::uint8_t(rgb >> 16);
    v.color[3] = 255;
}

// The polygon reaches its highest texel coordinate only at its very edge, so
// the original never samples it.
void setTexels(Vertex *v, int count, const std::uint32_t *words) {
    int low[2] = {255, 255}, high[2] = {0, 0};
    for (int i = 0; i < count; ++i)
        for (int k = 0; k < 2; ++k) {
            const int t = int(words[i] >> (k * 8) & 255u);
            v[i].uv[k] = float(t);
            low[k] = std::min(low[k], t);
            high[k] = std::max(high[k], t);
        }
    for (int i = 0; i < count; ++i)
        for (int k = 0; k < 2; ++k) {
            v[i].uvMin[k] = std::uint8_t(low[k]);
            v[i].uvMax[k] = std::uint8_t(high[k] > low[k] ? high[k] - 1 : high[k]);
        }
}

// Outward: a face shows when its corners run clockwise on screen.
Vec3 faceNormal(Vec3 a, Vec3 b, Vec3 c) {
    const Vec3 n = cross(b - a, c - a);
    const double l = length(n);
    return l > 0.0 ? n * (-1.0 / l) : Vec3{};
}

struct Face {
    Material material;
    Vertex vertex[3];
};

void addFace(std::vector<Face> &out, const Material &material, const Vertex &a, const Vertex &b,
             const Vertex &c, bool ownNormals) {
    Face face{material, {a, b, c}};
    const Vec3 normal = faceNormal(load(a.position), load(b.position), load(c.position));
    if (dot(normal, normal) == 0.0)
        return;
    if (!ownNormals)
        for (Vertex &v : face.vertex)
            store(v.normal, normal);
    out.push_back(face);
}

std::uint64_t mix(std::uint64_t h, std::uint32_t v) {
    h = (h ^ v) * 1099511628211ull;
    return h ^ (h >> 29);
}

// Where the attributes sit in a polygon packet, tag word included.
struct PacketShape {
    bool textured, shaded;
    int count;
    int color(int i) const { return shaded ? 1 + i * step() : 1; }
    int xy(int i) const { return 2 + i * step(); }
    int uv(int i) const { return 3 + i * step(); }
    int step() const { return 1 + int(textured) + int(shaded); }
    int words() const { return 2 + count * step() - int(shaded); }
};
PacketShape packetShape(std::uint32_t op) {
    return {(op & 4u) != 0, (op & 0x10u) != 0, op & 8u ? 4 : 3};
}

// Calls `record(layout, mode, address)` for every polygon.
template <class Record>
bool walkModel(std::uint32_t model, Record record) {
    if (!inRam(model))
        return false;
    const std::uint32_t groups = read32(model);
    if (groups > kMaxGroups)
        return false;
    std::uint32_t at = model + 4u;
    for (std::uint32_t g = 0; g < groups; ++g) {
        if (!inRam(at, 8))
            return false;
        const std::uint32_t mode = read32(at), count = read32(at + 4u);
        const RecordLayout *layout = findLayout(mode);
        at += 8u;
        if (!layout || count > kMaxRecords || !inRam(at, count * layout->stride + 4u))
            return false;
        for (std::uint32_t i = 0; i < count; ++i, at += layout->stride)
            if (!record(*layout, mode, at))
                return false;
    }
    return true;
}

// Covers what the import reads and nothing the game writes while drawing.
bool fingerprintModel(std::uint32_t model, std::uint64_t &out) {
    std::uint64_t h = 1469598103934665603ull;
    const bool ok = walkModel(model, [&](const RecordLayout &l, std::uint32_t mode,
                                         std::uint32_t at) {
        h = mix(h, mode);
        for (std::uint32_t i = 0; i < l.packet; i += 4)
            h = mix(h, read32(at + i));
        const std::uint32_t head = read32(at + l.packet + 4u);
        const PacketShape shape = packetShape(head >> 24);
        if (head >> 29 != 1u || shape.count != l.vertices || shape.words() * 4 != l.size)
            return false;
        h = mix(h, isLit(l) ? head >> 24 : head);
        for (int i = 0; i < shape.count; ++i) {
            if (shape.shaded && i && !isLit(l))
                h = mix(h, read32(at + l.packet + std::uint32_t(shape.color(i)) * 4u));
            if (shape.textured)
                h = mix(h, read32(at + l.packet + std::uint32_t(shape.uv(i)) * 4u));
        }
        return true;
    });
    out = h;
    return ok;
}

void importRecord(const RecordLayout &l, std::uint32_t at, Surface surface,
                  std::vector<Face> &faces) {
    const std::uint32_t packet = at + l.packet;
    const std::uint32_t head = read32(packet + 4u), op = head >> 24;
    const PacketShape shape = packetShape(op);
    const std::uint32_t normals = normalCount(l), colors = baseColorCount(l);
    Vertex v[4] = {};
    Material m;
    m.surface = surface;
    m.textured = shape.textured;
    m.raw = shape.textured && (op & 1u);
    m.shaded = shape.shaded;
    m.lit = isLit(l);
    for (std::uint32_t i = 0; i < l.vertices; ++i) {
        store(v[i].position, readVector(at + i * 8u));
        if (normals)
            store(v[i].normal,
                  readVector(at + (l.vertices + (normals > 1 ? i : 0u)) * 8u) * (1.0 / 4096.0));
        std::uint32_t rgb = 0x808080u;
        if (colors)
            rgb = read32(at + (l.vertices + normals) * 8u + (colors > 1 ? i * 4u : 0u));
        else if (!m.lit)
            rgb = read32(packet + std::uint32_t(shape.color(int(i))) * 4u);
        setColor(v[i], rgb);
    }
    std::uint32_t page = 0;
    if (shape.textured) {
        std::uint32_t uv[4] = {};
        for (int i = 0; i < shape.count; ++i)
            uv[i] = read32(packet + std::uint32_t(shape.uv(i)) * 4u);
        setTexels(v, shape.count, uv);
        page = uv[1] >> 16;
        m.clut = std::uint16_t(uv[0] >> 16);
        m.texpage = std::uint16_t(page & 0x1FFu);
    }
    if (op & 2u)
        m.semi = std::int8_t(page >> 5 & 3u);
    addFace(faces, m, v[0], v[1], v[2], normals != 0);
    if (shape.count == 4)
        addFace(faces, m, v[2], v[1], v[3], normals != 0);
}

void groupFaces(const std::vector<Face> &faces, Mesh &mesh) {
    std::vector<Material> materials;
    for (const Face &face : faces)
        if (std::find(materials.begin(), materials.end(), face.material) == materials.end())
            materials.push_back(face.material);
    std::stable_partition(materials.begin(), materials.end(),
                          [](const Material &m) { return m.semi < 0; });
    mesh.vertices.reserve(faces.size() * 3);
    for (const Material &material : materials) {
        Batch batch;
        batch.first = std::uint32_t(mesh.vertices.size());
        batch.material = material;
        for (const Face &face : faces)
            if (face.material == material)
                mesh.vertices.insert(mesh.vertices.end(), face.vertex, face.vertex + 3);
        batch.count = std::uint32_t(mesh.vertices.size()) - batch.first;
        mesh.batches.push_back(batch);
    }
}

void addEffect(Scene &scene, const Material &material, const Vertex &a, const Vertex &b,
               const Vertex &c) {
    if (scene.effects.empty() || !(scene.effects.back().material == material)) {
        Batch batch;
        batch.first = std::uint32_t(scene.effectVertices.size());
        batch.material = material;
        scene.effects.push_back(batch);
    }
    scene.effectVertices.insert(scene.effectVertices.end(), {a, b, c});
    scene.effects.back().count += 3;
}

// Horizontal outlines, for draping the cue shadow.
struct Ground {
    double x, z, across, along;
};
using Outline = std::vector<Ground>;

// Keeps the side where sign * coordinate <= sign * limit.
Outline cut(const Outline &in, double Ground::*axis, double limit, double sign) {
    Outline out;
    for (std::size_t i = 0; i < in.size(); ++i) {
        const Ground a = in[i], b = in[(i + 1) % in.size()];
        const double da = sign * (limit - a.*axis), db = sign * (limit - b.*axis);
        if (da >= 0.0)
            out.push_back(a);
        if ((da >= 0.0) != (db >= 0.0)) {
            const double t = da / (da - db);
            out.push_back({a.x + (b.x - a.x) * t, a.z + (b.z - a.z) * t,
                           a.across + (b.across - a.across) * t, a.along + (b.along - a.along) * t});
        }
    }
    if (out.size() < 3)
        out.clear();
    return out;
}

struct Rectangle {
    double x0, x1, z0, z1;
};

// Splits an outline into the part inside the rectangle and the pieces around it.
Outline split(Outline in, const Rectangle &r, std::vector<Outline> &around) {
    const struct {
        double Ground::*axis;
        double limit, sign;
    } sides[4] = {{&Ground::x, r.x0, -1}, {&Ground::x, r.x1, 1},
                  {&Ground::z, r.z0, -1}, {&Ground::z, r.z1, 1}};
    for (const auto &side : sides) {
        Outline piece = cut(in, side.axis, side.limit, -side.sign);
        if (!piece.empty())
            around.push_back(std::move(piece));
        in = cut(in, side.axis, side.limit, side.sign);
    }
    return in;
}

void addGround(std::vector<Vertex> &out, const Outline &outline, double y, std::uint32_t rgb) {
    for (std::size_t i = 2; i < outline.size(); ++i) {
        const Ground corner[3] = {outline[0], outline[i - 1], outline[i]};
        Vertex v[3] = {};
        for (int k = 0; k < 3; ++k) {
            store(v[k].position, {corner[k].x, y, corner[k].z});
            v[k].uv[0] = float(corner[k].across);
            v[k].uv[1] = float(corner[k].along);
            v[k].normal[1] = -1.0f; // up
            setColor(v[k], rgb);
        }
        const Vec3 n = faceNormal(load(v[0].position), load(v[1].position), load(v[2].position));
        if (n.y < 0.0)
            out.insert(out.end(), {v[0], v[1], v[2]});
        else if (n.y > 0.0)
            out.insert(out.end(), {v[0], v[2], v[1]});
    }
}

// The packet the game linked right after the call: `kind` is its GP0 command
// without the texture-blend and semi-transparency bits.
bool isPacket(std::uint32_t tag, std::uint32_t length, std::uint32_t kind) {
    return inRam(tag, (length + 1u) * 4u) && read32(tag) >> 24 == length &&
           (read32(tag + 4u) >> 24 & 0xFCu) == kind;
}

} // namespace

void World::reset() {
    beginScene();
    meshes_.clear();
    ranges_.clear();
    tags_.clear();
}

void World::beginScene() {
    objects_.clear();
    lines_.clear();
    quads_.clear();
    haveCamera_ = false;
}

// The camera of a scene is the one in place at its first world draw.
bool World::noteCamera() {
    if (haveCamera_)
        return true;
    if (read32(kGsDrawOt) != kGsDrawOtWord)
        return false;
    camera_ = readMatrix(kCamera);
    if (!video::invert(camera_.r, cameraInverse_.r))
        return false;
    cameraInverse_.t = cameraInverse_.r * camera_.t * -1.0;
    return haveCamera_ = true;
}

void World::onObject(const CPUState &cpu) {
    const std::uint32_t object = cpu.gpr[4];
    if (objects_.size() >= kMaxCalls || !inRam(object, 0x10) || !noteCamera())
        return;
    // Every table part uses the first one's coordinate, and so do the walls.
    int index = 0;
    const Part part = partOf(object, index);
    const std::uint32_t holder = part == Part::Table ? kTable : part == Part::Room ? kRoom : object;
    ObjectCall call;
    call.object = object;
    call.model = read32(object + 8u);
    const Affine view{controlMatrix(cpu, 0), controlVector(cpu, 5)};
    if (!coordinateWorld(read32(holder + 4u), call.world) ||
        !closeTo(compose(camera_, call.world), view))
        call.world = compose(cameraInverse_, view);
    call.projection = {double(cpu.gte_ctrl[26] & 0xFFFFu),
                       std::int32_t(cpu.gte_ctrl[24]) / 65536.0,
                       std::int32_t(cpu.gte_ctrl[25]) / 65536.0};
    call.light = {controlMatrix(cpu, 8), controlMatrix(cpu, 16),
                  controlVector(cpu, 13) * (1.0 / 4096.0)};
    objects_.push_back(call);
}

void World::onPoint(const CPUState &cpu) {
    const bool start = cpu.gpr[31] == kLineStartSite;
    Affine world;
    if ((start || cpu.gpr[31] == kLineSite) && lines_.size() < kMaxCalls && noteCamera() &&
        coordinateWorld(kTableCoordinate, world))
        lines_.push_back({start ? 0u : read32(kPacketPointer),
                          world.r * readVector(cpu.gpr[4]) + world.t});
}

void World::onQuad(const CPUState &cpu) {
    const bool outer = cpu.gpr[31] == kShadowOuterSite;
    if ((!outer && cpu.gpr[31] != kShadowSite) || quads_.size() >= kMaxCalls || !noteCamera())
        return;
    QuadCall call;
    call.packet = read32(kPacketPointer);
    call.outer = outer;
    for (int i = 0; i < 4; ++i) // already in world coordinates
        call.points[i] = readVector(cpu.gpr[4 + i]);
    quads_.push_back(call);
}

std::shared_ptr<const Mesh> World::mesh(std::uint32_t model, Part part, Surface surface,
                                        const Material &cushion, int index) {
    std::uint64_t fingerprint = 0;
    if (!fingerprintModel(model, fingerprint))
        return nullptr;
    std::uint64_t role = std::uint32_t(part) << 8 | std::uint32_t(surface);
    if (surface == Surface::Rail)
        role = std::uint32_t(mix(mix(role, cushion.clut), cushion.texpage)) << 16 | role;
    const auto tableStyle = part == Part::Table ? read32(kTableType) : 0u;
    if (part == Part::Table)
        role |= std::uint64_t(tableStyle) << 40 | std::uint64_t(std::uint8_t(index)) << 32;
    CachedMesh *entry = nullptr;
    for (CachedMesh &cached : meshes_)
        if (cached.model == model && cached.role == role)
            entry = &cached;
    if (entry && entry->fingerprint == fingerprint) {
        entry->used = true;
        return entry->mesh;
    }

    std::vector<Face> faces;
    walkModel(model, [&](const RecordLayout &l, std::uint32_t, std::uint32_t at) {
        importRecord(l, at, surface, faces);
        return true;
    });
    auto out = std::make_shared<Mesh>();
    out->id = nextId_++;
    out->model = model;
    if (!faces.empty())
        out->low = out->high = load(faces[0].vertex[0].position);
    for (const Face &face : faces)
        for (const Vertex &v : face.vertex) {
            const Vec3 p = load(v.position);
            out->low = {std::min(out->low.x, p.x), std::min(out->low.y, p.y),
                        std::min(out->low.z, p.z)};
            out->high = {std::max(out->high.x, p.x), std::max(out->high.y, p.y),
                         std::max(out->high.z, p.z)};
        }
    for (Face &face : faces) {
        Material &m = face.material;
        if (surface == Surface::Rail && m.textured && cushion.textured && m.clut == cushion.clut &&
            m.texpage == cushion.texpage)
            m.surface = Surface::Cushion; // the cloth that wraps over the rail
        else if (surface == Surface::Rail &&
                 std::min({face.vertex[0].position[1], face.vertex[1].position[1],
                           face.vertex[2].position[1]}) > out->low.y + kRailTopDepth)
            m.surface = Surface::RailTrim;
        if (part == Part::Room) {
            const Vec3 n = faceNormal(load(face.vertex[0].position), load(face.vertex[1].position),
                                      load(face.vertex[2].position));
            if (n.y < -0.9 && face.vertex[0].position[1] > out->high.y - 2.0)
                m.surface = Surface::Floor;
        }
    }
    groupFaces(faces, *out);
    if (part == Part::Room) {
        refineRoomMesh(*out);
        refineDinerMesh(*out);
    }
    if (part == Part::Cue) refineCueMesh(*out);
    if (part == Part::Table) refineTableMesh(*out,tableStyle,index);

    if (!entry) {
        meshes_.emplace_back();
        entry = &meshes_.back();
    }
    *entry = {model, role, fingerprint, true, std::move(out)};
    return entry->mesh;
}

bool World::addInstance(Scene &scene, Part part, int index, Surface surface,
                        const ObjectCall &call) {
    Instance instance;
    instance.mesh = mesh(call.model, part, surface, cushion_, index);
    if (!instance.mesh)
        return false;
    walkModel(call.model, [&](const RecordLayout &l, std::uint32_t, std::uint32_t at) {
        if (!ranges_.empty() && ranges_.back().end == at && ranges_.back().stride == l.stride &&
            ranges_.back().packet == l.packet && ranges_.back().size == l.size)
            ranges_.back().end += l.stride;
        else
            ranges_.push_back({at, at + l.stride, l.stride, l.packet, l.size});
        return true;
    });
    if (instance.mesh->vertices.empty())
        return true;
    instance.part = part;
    instance.index = std::uint8_t(index);
    if (part == Part::Room && index < 5 && read32(kTableType) < 9) {
        // The eye can orbit independently after the game built this room.
        const auto quad = kRoomQuads + read32(kTableType) * 0xC0u + unsigned(index) * 0x20u;
        const Vec3 a = readVector(quad);
        instance.inward = faceNormal(a,readVector(quad+8u),readVector(quad+16u));
        instance.plane = dot(instance.inward,a + call.world.t);
    }
    instance.world = call.world;
    instance.projection = call.projection;
    instance.light = call.light;
    scene.instances.push_back(std::move(instance));
    return true;
}

bool World::addObjects(Scene &scene) {
    const std::uint32_t type = read32(kTableType);
    // The first table part tells what the cushions are covered with.
    const ObjectCall *first = nullptr;
    for (const ObjectCall &call : objects_)
        if (call.object == kTable)
            first = &call;
    if (!first)
        return false;
    scene.camera.projection = first->projection;
    cushion_ = Material{};
    const auto cushions = mesh(first->model, Part::Table, tableSurface(type, 0), cushion_, 0);
    if (!cushions)
        return false;
    for (const Batch &batch : cushions->batches)
        if (batch.material.textured) {
            cushion_ = batch.material;
            break;
        }

    for (const ObjectCall &call : objects_) {
        int index = 0;
        const Part part = partOf(call.object, index);
        if (part == Part::Room)
            continue;
        const Surface surface = part == Part::Table  ? tableSurface(type, index)
                                : part == Part::Cue  ? Surface::Cue
                                : part == Part::Rack ? Surface::Rack
                                                     : Surface::Unknown;
        if (!addInstance(scene, part, index, surface, call))
            return false;
    }
    return true;
}

void World::addBounds(Scene &scene) {
    TableBounds &b = scene.table;
    b.type = read32(kTableType);
    b.playX = readLong(kPlayLength) * 0.5;
    b.playZ = readLong(kPlayWidth) * 0.5;
    b.ballY = readLong(kBallHeight);
    b.floorY = kFloor;
    bool haveBed = false, haveRail = false;
    for (const Instance &instance : scene.instances) {
        if (instance.part != Part::Table)
            continue;
        const Vec3 low = instance.mesh->low + instance.world.t;
        const Vec3 high = instance.mesh->high + instance.world.t;
        if (instance.index == 0) {
            b.bedY = instance.world.t.y; // the bed is the model's own zero
            haveBed = true;
        } else if (tableSurface(b.type, instance.index) == Surface::Rail) {
            b.railY = haveRail ? std::min(b.railY, low.y) : low.y;
            b.outerX = std::max({b.outerX, high.x, -low.x});
            b.outerZ = std::max({b.outerZ, high.z, -low.z});
            haveRail = true;
        }
    }
    b.valid = haveBed && haveRail && b.playX > 0.0 && b.playZ > 0.0 && b.outerX > b.playX &&
              b.outerZ > b.playZ;
}

// The game draws only the walls that reach into the 4:3 view. All of them are
// needed for a wider one, except those seen from behind.
bool World::addRoom(Scene &scene) {
    const std::uint32_t type = read32(kTableType);
    const ObjectCall *drawn[kRoomParts] = {}, *any = nullptr;
    for (const ObjectCall &call : objects_) {
        const int index = arrayIndex(call.object, kRoom, kRoomParts);
        if (index >= 0)
            any = drawn[index] = &call;
    }
    if (!any && psx_mod_read_byte(kRoomDrawn) == 0)
        return true;
    ObjectCall shared;
    if (any) {
        shared = *any;
    } else {
        shared.projection = scene.camera.projection;
        shared.projection.h = kRoomH;
        if (!coordinateWorld(read32(kRoom + 4u), shared.world))
            return true;
    }
    const std::uint32_t count = type == 9 ? 1u : type == 3 || type == 4 ? 6u : 5u;
    for (std::uint32_t i = 0; i < kRoomParts; ++i) {
        if (drawn[i]) {
            if (!addInstance(scene, Part::Room, int(i), Surface::Wall, *drawn[i]))
                return false;
            continue;
        }
        ObjectCall call = shared;
        call.object = kRoom + i * kObjectStride;
        call.model = read32(call.object + 8u);
        if (i >= count || type > 9 || !inRam(call.model))
            continue;
        addInstance(scene, Part::Room, int(i), Surface::Wall, call);
    }
    if (type == 9)
        addTrickRoom(scene); // the game's own model is empty
    return true;
}

void World::addCueShadow(Scene &scene) {
    if (!scene.table.valid)
        return;
    const CuePose cue = captureCue(0);
    for (std::size_t i = 0; i + 1 < quads_.size(); ++i) {
        const QuadCall &inner = quads_[i], &outer = quads_[i + 1];
        if (inner.outer || !outer.outer || !isPacket(inner.packet, 5, 0x28u) ||
            !isPacket(outer.packet, 5, 0x28u))
            continue;
        CueShadow shadow{{inner.points[0], inner.points[1], outer.points[3], outer.points[2]}};
        shadow.rgb = read32(inner.packet + 4u);
        for (std::uint32_t k = 0; k < 4; ++k)
            shadow.local[k] = readVector(kCueOutline + (k ^ k >> 1) * 8u);
        if (cue.valid) {
            Vec3 corners[4];
            shadow.place(cue, corners);
            shadow.follows = true;
            for (int k = 0; k < 4; ++k)
                shadow.follows &= std::hypot(corners[k].x - shadow.corners[k].x,
                                             corners[k].z - shadow.corners[k].z) < 4.0;
        }
        scene.shadows.push_back(shadow);
        tags_.push_back(inner.packet);
        tags_.push_back(outer.packet);
    }
}

void World::addGuide(Scene &scene) {
    // Plain line: a thin ribbon turned towards the camera.
    for (std::size_t i = 1; i < lines_.size(); ++i) {
        const LineCall &from = lines_[i - 1], &to = lines_[i];
        if (to.packet == 0 || !isPacket(to.packet, 3, 0x40u))
            continue;
        const Vec3 across = cross(to.point - from.point, scene.camera.eye - from.point);
        const double l = length(across);
        tags_.push_back(to.packet);
        if (l < 1e-6)
            continue;
        const Vec3 half = across * (kLineHalfWidth / l);
        const Vec3 corners[4] = {from.point - half, from.point + half, to.point - half,
                                 to.point + half};
        Vertex v[4] = {};
        for (int k = 0; k < 4; ++k) {
            store(v[k].position, corners[k]);
            setColor(v[k], read32(to.packet + 4u));
        }
        Vec3 n = faceNormal(corners[0], corners[1], corners[2]);
        if (dot(n, scene.camera.eye - from.point) < 0.0) {
            std::swap(v[0], v[1]);
            std::swap(v[2], v[3]);
            n = n * -1.0;
        }
        for (Vertex &vertex : v)
            store(vertex.normal, n);
        Material material;
        material.surface = Surface::Guide;
        addEffect(scene, material, v[0], v[1], v[2]);
        addEffect(scene, material, v[2], v[1], v[3]);
    }
}

bool World::build(Scene &scene) {
    if (!haveCamera_ || read32(kGsDrawOt) != kGsDrawOtWord)
        return false;
    scene.camera.view = camera_;
    scene.camera.eye = cameraInverse_.t;
    const std::uint32_t e = kDrawEnvironment;
    const std::uint32_t wx = psx_mod_read_half(e + 12u), wy = psx_mod_read_half(e + 14u);
    const std::uint32_t ww = psx_mod_read_half(e + 16u), wh = psx_mod_read_half(e + 18u);
    scene.textureWindow = ((0u - ww) & 255u) >> 3 | (((0u - wh) & 255u) >> 3) << 5 |
                          ((wx & 255u) >> 3) << 10 | ((wy & 255u) >> 3) << 15;
    if (!addObjects(scene) || !addRoom(scene))
        return false;
    addBounds(scene);
    addCueShadow(scene);
    addGuide(scene);
    return true;
}

bool World::seal(Scene &scene) {
    scene.clear();
    ranges_.clear();
    tags_.clear();
    for (CachedMesh &cached : meshes_)
        cached.used = false;
    if (!build(scene)) {
        scene.clear();
        ranges_.clear();
        tags_.clear();
        return false;
    }
    if (meshes_.size() > kMaxMeshes)
        meshes_.erase(std::remove_if(meshes_.begin(), meshes_.end(),
                                     [](const CachedMesh &cached) { return !cached.used; }),
                      meshes_.end());
    // Both cues can share a model.
    std::sort(ranges_.begin(), ranges_.end(),
              [](const Range &a, const Range &b) { return a.begin < b.begin; });
    std::sort(tags_.begin(), tags_.end());
    return true;
}

// The game stretches one flat quad from the cloth to the rail and another to
// the floor. Here the same outline is laid on each of the three heights.
void layCueShadow(const TableBounds &b, const Vec3 corners[4], std::uint32_t rgb,
                  std::vector<Vertex> &out) {
    const Rectangle bed{-b.playX, b.playX, -b.playZ, b.playZ};
    const Rectangle table{-b.outerX, b.outerX, -b.outerZ, b.outerZ};
    Outline outline;
    // Expand the original strip around its centre to leave room for a
    // penumbra. Carry both coordinates through clipping at the cushions.
    for (int j = 0; j < 4; ++j) {
        const Vec3 p = corners[j] + (corners[j] - corners[j ^ 1]) * 0.4;
        outline.push_back({p.x, p.z, (j == 0 || j == 3) ? -1.0 : 1.0, double(j / 2)});
    }
    std::vector<Outline> onFloor, onRail;
    const Outline onTable = split(outline, table, onFloor);
    const Outline onBed = split(onTable, bed, onRail);
    addGround(out, onBed, b.bedY - kDecalLift, rgb);
    for (const Outline &piece : onRail)
        addGround(out, piece, b.railY - kDecalLift, rgb);
    for (const Outline &piece : onFloor)
        addGround(out, piece, b.floorY - kDecalLift, rgb);
}

CuePose captureCue(int index) {
    CuePose out;
    const std::uint32_t object = kCues + std::uint32_t(index) * kObjectStride;
    const std::uint32_t phase = read32(kPhase);
    // Each player has a ball in the lag for break.
    const std::uint32_t ball = phase ? read32(kCueBall) : std::uint32_t(index);
    if (ball > 15u || read32(object + 0x58u) != 0) // a coordinate of its own
        return out;
    const double radius = readLong(kBallHeight);
    out.ball = int(ball);
    out.centre = ballCentre(int(ball));
    out.pitch = read16(object + 0x60u);
    out.yaw = read16(object + 0x62u);
    out.side = readLong(kCueSide);
    out.height = readLong(kCueHeight);
    out.reach = radius + readLong(kCuePull + std::uint32_t(index) * 4u);
    out.struck = phase == 8;
    const Vec3 off = out.world().t - Vec3{readLong(object + 0x28u), readLong(object + 0x2Cu),
                                          readLong(object + 0x30u)};
    out.valid = out.struck ||
                std::max({std::fabs(off.x), std::fabs(off.y), std::fabs(off.z)}) < 2.0;
    // For one tick a computer player's cue starts the stroke from a person's place,
    // half a radius farther back than before and after.
    const std::uint32_t player = read32(kPlayer);
    if (phase == 5 && read32(kStep) == 0 && player < 4 && read32(kCpu + player * 4u) != 0)
        out.reach = radius + readLong(kPower);
    return out;
}

CuePose CuePath::seal(const CuePose &pose) {
    drawn_ = pose;
    drawn_.pitch -= lowering_;
    lowering_ = 0;
    return drawn_;
}

Step CuePath::advance(const CuePose &next, CuePose &out) {
    lowering_ = 0;
    if (!drawn_.valid || !next.valid || drawn_.struck || next.ball != drawn_.ball)
        return Step::Cut;
    // Once struck, the ball has already left.
    const Vec3 centre = next.struck ? drawn_.centre : next.centre, way = centre - drawn_.centre;
    const double turn = video::turnBetween(drawn_.yaw, next.yaw);
    if (std::max({std::fabs(way.x), std::fabs(way.y), std::fabs(way.z), std::fabs(turn),
                  std::fabs(next.side - drawn_.side), std::fabs(next.height - drawn_.height),
                  std::fabs(next.reach - drawn_.reach)}) > kCueJump)
        return Step::Cut;
    out = next;
    out.centre = centre;
    const double rest = next.pitch - drawn_.pitch;
    lowering_ = std::max(0.0, rest - std::max(kLowerLeast, rest * kLowerShare));
    out.pitch -= lowering_;
    const bool moves = length(way) != 0 || turn != 0 || out.pitch != drawn_.pitch ||
                       out.side != drawn_.side || out.height != drawn_.height ||
                       out.reach != drawn_.reach;
    return moves ? Step::Moves : Step::Rest;
}

bool World::owns(std::uint32_t tag) const {
    if (std::binary_search(tags_.begin(), tags_.end(), tag))
        return true;
    auto range = std::upper_bound(ranges_.begin(), ranges_.end(), tag,
                                  [](std::uint32_t a, const Range &r) { return a < r.begin; });
    if (range == ranges_.begin() || tag >= (--range)->end)
        return false;
    const std::uint32_t offset = (tag - range->begin) % range->stride;
    return offset == range->packet || offset == std::uint32_t(range->packet) + range->size;
}

} // namespace billiards::native
