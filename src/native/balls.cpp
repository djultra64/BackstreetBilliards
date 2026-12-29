// Backstreet Billiards PC port by djultra64.
#include "balls.hpp"

#include "gpu.h"
#include "mod_plugins.h"

#include <algorithm>
#include <cmath>

// All addresses belong to CAROM2.EXE from SLUS-00659.
namespace billiards::native {
namespace {

using video::Mat3;
using video::Vec3;

// The ball sorter's first instruction identifies CAROM2.EXE.
constexpr std::uint32_t kSorter = 0x8007B98Cu, kSorterWord = 0x27BDFF38u;

constexpr std::uint32_t kCount = 0x800E1C4Cu;
constexpr std::uint32_t kRadius = 0x800E1AB8u;
constexpr std::uint32_t kCaromSet = 0x800E1D48u; // the cue ball then uses palette 1

// GsCOORDINATE2: flag, matrix at +4 (s16[9], s32 translation at +24).
constexpr std::uint32_t kBallCoordinates = 0x8017A870u, kBallStride = 208;
constexpr std::uint32_t kShadowCoordinates = 0x80109448u, kShadowStride = 136;
constexpr std::uint32_t kGhostCoordinate = 0x80178DF0u;

constexpr std::uint32_t kBallObjects = 0x80172410u;   // 16 bytes each, model at +8
constexpr std::uint32_t kShadowObjects = 0x80178E60u; // 208 bytes each, model at +8
constexpr std::uint32_t kBodyCluts = 0x80184470u;     // u16 by ball
constexpr std::uint32_t kBodyPackets = 0x8017C260u;   // [2][16] of 40 bytes
constexpr std::uint32_t kGhostColour = 0x8018443Cu;
constexpr std::uint32_t kPacketCursor = 0x8010910Cu;  // GsOUT_PACKET_P

constexpr int kMaxBalls = 16;
constexpr std::uint32_t kMaxQuads = 64; // the game's models have 16 or 48

std::uint32_t read32(std::uint32_t address) { return psx_mod_read_word(address); }
int readInt(std::uint32_t address) { return static_cast<std::int32_t>(read32(address)); }
int read16(std::uint32_t address) { return static_cast<std::int16_t>(psx_mod_read_half(address)); }

bool inRam(std::uint32_t address, std::uint32_t size) {
    return address >= 0x80000000u && address < 0x80200000u && (address & 3u) == 0 &&
           size <= 0x80200000u - address;
}

Vec3 readTranslation(std::uint32_t coordinate) {
    return {double(readInt(coordinate + 24)), double(readInt(coordinate + 28)),
            double(readInt(coordinate + 32))};
}

Mat3 readRotation(std::uint32_t coordinate) {
    Mat3 matrix, rotation;
    for (int i = 0; i < 9; ++i)
        matrix.m[i / 3][i % 3] = read16(coordinate + 4 + std::uint32_t(i) * 2) / 4096.0;
    return video::rotationPart(matrix, rotation) ? rotation : Mat3{};
}

Palette readPalette(std::uint16_t clut) {
    Palette out{};
    const std::uint16_t *vram = gpu_get_vram();
    if (!vram)
        return out;
    const int x = (clut & 63) * 16, y = (clut >> 6) & 511;
    std::copy_n(vram + y * 1024 + x, out.size(), out.begin());
    return out;
}

// The inclusive texel bounds of a model's packets.
struct TexelBounds {
    int minU = 255, minV = 255, maxU = 0, maxV = 0;

    void add(std::uint32_t uv) {
        const int u = psx_mod_read_byte(uv), v = psx_mod_read_byte(uv + 1);
        minU = std::min(minU, u);
        maxU = std::max(maxU, u);
        minV = std::min(minV, v);
        maxV = std::max(maxV, v);
    }
    void store(TextureRect &out) const {
        out.u = minU;
        out.v = minV;
        out.width = maxU - minU + 1;
        out.height = maxV - minV + 1;
    }
};

// Ball model: three header words, the last being the quad count, then for each quad
// four vertices, four normals and a gouraud textured packet for each frame buffer.
constexpr std::uint32_t kModelHeader = 12;
constexpr std::uint32_t kQuadStride = 168, kQuadPackets = 64, kQuadPacketStride = 52;

std::uint32_t ballModel(int index, std::uint32_t &quads) {
    const std::uint32_t model = read32(kBallObjects + std::uint32_t(index) * 16 + 8);
    quads = 0;
    if (!inRam(model, kModelHeader))
        return 0;
    const std::uint32_t count = read32(model + 8);
    if (count > kMaxQuads || !inRam(model, kModelHeader + count * kQuadStride))
        return 0;
    quads = count;
    return model;
}

BallMark readMark(std::uint32_t model, std::uint32_t quads, double radius) {
    BallMark out;
    if (!quads)
        return out;

    TexelBounds bounds;
    bool pole = false;
    double reach = 0, height = 0;
    for (std::uint32_t q = 0; q < quads; ++q) {
        const std::uint32_t quad = model + kModelHeader + q * kQuadStride;
        for (std::uint32_t c = 0; c < 4; ++c) {
            const double x = read16(quad + c * 8), y = read16(quad + c * 8 + 2);
            pole = pole || (x == 0 && y == 0);
            reach = std::max(reach, std::hypot(x, y));
            height = std::max(height, std::fabs(y));
            bounds.add(quad + kQuadPackets + 12 + c * 12);
        }
    }
    // Only the number caps have a vertex on the Z axis. The widths come from the
    // model: a cap spans its own diameter, a stripe the whole ball.
    const double limit = pole ? reach : height;
    if (limit <= 0 || radius <= 0)
        return out;

    const std::uint32_t packet = model + kModelHeader + kQuadPackets;
    out.pattern = pole ? BallPattern::Cap : BallPattern::Stripe;
    out.texture.clut = psx_mod_read_half(packet + 14);
    out.texture.tpage = psx_mod_read_half(packet + 26);
    bounds.store(out.texture);
    out.colours = readPalette(out.texture.clut);
    out.centreU = (bounds.minU + bounds.maxU) * 0.5;
    out.centreV = (bounds.minV + bounds.maxV) * 0.5;
    out.scaleU = (bounds.maxU - bounds.minU) / (2.0 * (pole ? limit : radius));
    out.scaleV = (bounds.maxV - bounds.minV) / (2.0 * limit);
    out.limit = limit;
    return out;
}

// Shadow model: the same header, four vertices and a flat packet for each buffer.
constexpr std::uint32_t kShadowPackets = kModelHeader + 32, kFlatPacketStride = 40;

std::uint32_t shadowModel(int index) {
    const std::uint32_t model = read32(kShadowObjects + std::uint32_t(index) * kBallStride + 8);
    return inRam(model, kShadowPackets + 2 * kFlatPacketStride) ? model : 0;
}

} // namespace

void BallCapture::begin() {
    count_ = 0;
    radius_ = 0;
    seen_ = 0;
    sealed_ = false;
    shadows_.fill({});
    balls_.clear();
    ghosts_.clear();
    packets_.clear();
}

void BallCapture::reset() {
    begin();
    coordinate_ = output_ = 0;
}

void BallCapture::own(std::uint32_t tag) { packets_.push_back(tag & 0x1FFFFFu); }

void BallCapture::onLocalMatrix(std::uint32_t coordinate, std::uint32_t output) {
    coordinate_ = coordinate;
    output_ = output;
}

// The game loads a matrix straight after computing it, so this is a draw. Game logic
// also loads ball matrices, but outside the span between onBalls() and seal().
void BallCapture::onSetMatrix(std::uint32_t matrix) {
    const std::uint32_t coordinate = coordinate_;
    const bool paired = coordinate != 0 && matrix == output_;
    coordinate_ = output_ = 0;
    if (!paired)
        return;

    if (coordinate == kGhostCoordinate) {
        captureGhost();
        return;
    }
    if (sealed_ || !count_)
        return;
    const auto indexIn = [&](std::uint32_t base, std::uint32_t stride) {
        const std::uint32_t offset = coordinate - base;
        return coordinate >= base && offset % stride == 0 && offset / stride < std::uint32_t(count_)
                   ? int(offset / stride)
                   : -1;
    };
    if (const int ball = indexIn(kBallCoordinates, kBallStride); ball >= 0)
        captureBall(ball);
    else if (const int shadow = indexIn(kShadowCoordinates, kShadowStride); shadow >= 0)
        captureShadow(shadow);
}

void BallCapture::onBalls() {
    if (read32(kSorter) != kSorterWord)
        return;
    // The ghosts of this ordering table were sorted before the balls.
    if (sealed_ || count_)
        begin();
    count_ = std::clamp(readInt(kCount), 0, kMaxBalls);
    radius_ = std::max(readInt(kRadius), 0);
}

// The game sorts each shadow just before its ball.
void BallCapture::captureShadow(int index) {
    const std::uint32_t model = shadowModel(index);
    if (!model)
        return;
    double minX = 32767, maxX = -32768, minZ = 32767, maxZ = -32768, y = 0;
    for (std::uint32_t c = 0; c < 4; ++c) {
        const std::uint32_t vertex = model + kModelHeader + c * 8;
        const double x = read16(vertex), z = read16(vertex + 4);
        minX = std::min(minX, x);
        maxX = std::max(maxX, x);
        minZ = std::min(minZ, z);
        maxZ = std::max(maxZ, z);
        y += read16(vertex + 2) * 0.25;
    }

    BallShadow &out = shadows_[std::size_t(index)];
    const Vec3 origin =
        readTranslation(kShadowCoordinates + std::uint32_t(index) * kShadowStride);
    out.centre = origin + Vec3{(minX + maxX) * 0.5, y, (minZ + maxZ) * 0.5};
    out.half = (maxX - minX) * 0.5;

    const std::uint32_t packet = model + kShadowPackets;
    TexelBounds bounds;
    for (std::uint32_t c = 0; c < 4; ++c)
        bounds.add(packet + 12 + c * 8);
    bounds.store(out.texture);
    out.texture.clut = psx_mod_read_half(packet + 14);
    out.texture.tpage = psx_mod_read_half(packet + 22);
    out.colours = readPalette(out.texture.clut);
    out.visible = out.half > 0;
    if (out.visible)
        for (std::uint32_t buffer = 0; buffer < 2; ++buffer)
            own(packet + buffer * kFlatPacketStride);
}

video::Vec3 ballCentre(int index) {
    return readTranslation(kBallCoordinates + std::uint32_t(index) * kBallStride);
}

void BallCapture::captureBall(int index) {
    if (radius_ <= 0 || (seen_ & (1u << index)))
        return;
    seen_ |= 1u << index;

    const std::uint32_t slot = std::uint32_t(index);
    const std::uint32_t coordinate = kBallCoordinates + slot * kBallStride;
    Ball out;
    out.index = index;
    out.centre = ballCentre(index);
    out.rotation = readRotation(coordinate);
    out.radius = radius_;
    out.falling = out.centre.y > radius_;
    out.deep = out.centre.y > radius_ * 3;
    out.bodyClut = psx_mod_read_half(kBodyCluts + slot * 2);
    out.body = readPalette(out.bodyClut);
    out.shadow = shadows_[slot];

    std::uint32_t quads = 0;
    const std::uint32_t model = ballModel(index, quads);
    out.mark = readMark(model, quads, radius_);
    balls_.push_back(out);

    // Both frame buffers: an ordering table only links the packets of its own.
    for (std::uint32_t buffer = 0; buffer < 2; ++buffer) {
        own(kBodyPackets + buffer * 640 + slot * 40);
        for (std::uint32_t q = 0; q < quads; ++q)
            own(model + kModelHeader + q * kQuadStride + kQuadPackets +
                buffer * kQuadPacketStride);
    }
}

// The routine sets the brightness, loads the matrix and copies one sprite to libgs'
// packet area, so the cursor already holds that sprite's address.
void BallCapture::captureGhost() {
    if (read32(kSorter) != kSorterWord)
        return;
    if (sealed_)
        begin();
    const int radius = readInt(kRadius);
    const std::uint32_t packet = read32(kPacketCursor);
    if (radius <= 0 || !inRam(packet, 40))
        return;
    GhostBall out;
    out.centre = readTranslation(kGhostCoordinate);
    out.radius = radius;
    out.strength = psx_mod_read_byte(kGhostColour) / 128.0;
    out.bodyClut = psx_mod_read_half(kBodyCluts + (read32(kCaromSet) ? 2u : 0u));
    out.body = readPalette(out.bodyClut);
    ghosts_.push_back(out);
    own(packet);
}

void BallCapture::seal() {
    std::sort(packets_.begin(), packets_.end());
    sealed_ = true;
}

bool BallCapture::ownsPacket(std::uint32_t tag) const {
    return sealed_ && std::binary_search(packets_.begin(), packets_.end(), tag & 0x1FFFFFu);
}

} // namespace billiards::native
