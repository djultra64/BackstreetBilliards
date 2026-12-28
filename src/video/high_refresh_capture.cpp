// High-refresh presentation for Backstreet Billiards, by djultra64.
// Reads a finished scene back into object-space geometry.
//
// The table, room and ball models carry their GPU packets inside the model
// data, next to the vertices they came from. A packet's address in the ordering
// table therefore names its source polygon exactly, with nothing inferred from
// the picture. Every match is still checked by projecting the vertices again.
#include "high_refresh_scene.hpp"

#include "gpu.h"
#include "gpu_gl_renderer.h"
#include "gpu_render.h"
#include "mod_plugins.h"
#include "pgxp.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

namespace billiards::video {
namespace {

// CAROM2.EXE (USA). libgs state and the game's own tables.
constexpr std::uint32_t kGsDrawOt = 0x80083514u;
constexpr std::uint32_t kGsDrawOtWord = 0x27BDFFE8u;
constexpr std::uint32_t kCamera = 0x801726A0u;        // GsWSMATRIX
constexpr std::uint32_t kScreenMatrix = 0x80178DD0u;  // aspect-scaled identity
constexpr std::uint32_t kActiveBuffer = 0x80184468u;  // PSDIDX
constexpr std::uint32_t kBufferX = 0x800EF870u;
constexpr std::uint32_t kBufferY = 0x800EF874u;
constexpr std::uint32_t kDrawEnvironment = 0x801185F0u;
constexpr std::uint32_t kBallCount = 0x800E1C4Cu;
constexpr std::uint32_t kBallCoordinates = 0x8017A870u;
constexpr std::uint32_t kBallStride = 208u;
constexpr std::uint32_t kBallModels = 0x80172410u;
constexpr std::uint32_t kShadowModels = 0x80178E60u;
constexpr std::uint32_t kShadowCoordinates = 0x80109448u;
constexpr std::uint32_t kShadowStride = 136u;
constexpr std::uint32_t kHighlights = 0x8017C260u;
constexpr std::uint32_t kHighlightBuffer = 640u;
constexpr std::uint32_t kHighlightSize = 40u;
constexpr std::uint32_t kHighlightShapes[2] = {0x800C7264u, 0x800C7284u};
constexpr std::uint32_t kPacketPointer = 0x8010910Cu; // GsOUT_PACKET_P

// Light gun cursors, one per framebuffer. The game links one in front of the table
// and under the panels in every scene, so its packet marks where the panels
// start, even after bb_wide_hide_idle_cursor() has blanked it.
constexpr std::uint32_t kGunCursors[2] = {0x800E7D50u, 0x800E7D5Cu};
constexpr std::size_t kNoHud = ~std::size_t(0);

constexpr int kMaxNodes = 65536;
constexpr int kMaxBalls = 16;
constexpr double kMatchPixels = 1.5; // the hardware drops the fraction of a pixel

// Polygon records inside a model: vertices first, then two packets, one per
// framebuffer.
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
constexpr RecordLayout kBallLayout = {0x3c00, 168, 64, 52, 4};
constexpr RecordLayout kShadowLayout = {0x2c00, 112, 32, 40, 4};

const RecordLayout *findLayout(std::uint32_t mode) {
    const std::uint32_t key = mode & 0xFDFFu; // bit 9 is semi-transparency
    for (const RecordLayout &layout : kRecordLayouts)
        if (layout.mode == key)
            return &layout;
    return nullptr;
}

std::uint32_t read32(std::uint32_t address) { return psx_mod_read_word(address); }
int read16(std::uint32_t address) { return static_cast<std::int16_t>(psx_mod_read_half(address)); }
bool inRam(std::uint32_t address) {
    return (address >> 24) == 0x80u && (address & 0xFFFFFFu) < 0x200000u && (address & 3u) == 0;
}

Vec3 readVector(std::uint32_t address) {
    return {double(read16(address)), double(read16(address + 2)), double(read16(address + 4))};
}

Affine readMatrix(std::uint32_t address) {
    Affine out;
    for (int i = 0; i < 9; ++i)
        out.r.m[i / 3][i % 3] = read16(address + std::uint32_t(i) * 2u) / 4096.0;
    out.t = {double(std::int32_t(read32(address + 0x14))),
             double(std::int32_t(read32(address + 0x18))),
             double(std::int32_t(read32(address + 0x1C)))};
    return out;
}

Affine loadedMatrix(const CPUState &cpu) {
    Affine out;
    for (int i = 0; i < 9; ++i) {
        const std::uint32_t word = cpu.gte_ctrl[i / 2];
        out.r.m[i / 3][i % 3] = std::int16_t((i & 1) ? word >> 16 : word) / 4096.0;
    }
    out.t = {double(std::int32_t(cpu.gte_ctrl[5])), double(std::int32_t(cpu.gte_ctrl[6])),
             double(std::int32_t(cpu.gte_ctrl[7]))};
    return out;
}

Projection loadedProjection(const CPUState &cpu) {
    return {double(cpu.gte_ctrl[26] & 0xFFFFu), std::int32_t(cpu.gte_ctrl[24]) / 65536.0,
            std::int32_t(cpu.gte_ctrl[25]) / 65536.0};
}

// Walks the primitives of a TMD object as GsLinkObject4 leaves them: runs of one
// type, with the run length in the first record. The vertices are shared.
class TmdCursor {
public:
    explicit TmdCursor(std::uint32_t table)
        : vertices_(read32(table)), record_(read32(table + 0x10u)), left_(read32(table + 0x14u)) {
        if (inRam(vertices_) && left_ <= 8192u)
            openRun();
        else
            left_ = 0;
    }
    bool valid() const { return left_ != 0; }
    int vertexCount() const { return count_; }
    bool textured() const { return textured_; }
    Vec3 vertex(int i) const {
        const std::uint32_t index =
            psx_mod_read_half(record_ + indices_ + std::uint32_t(i) * step_);
        return readVector(vertices_ + index * 8u);
    }
    void next() {
        record_ += stride_;
        --left_;
        if (--run_ == 0 && left_)
            openRun();
    }

private:
    void openRun() {
        if (!inRam(record_)) {
            left_ = 0;
            return;
        }
        const std::uint32_t head = read32(record_), mode = head >> 24 & 0xFDu;
        run_ = head & 0xFFFFu;
        if ((mode & 0xE2u) != 0x20u || run_ == 0 || run_ > left_) {
            left_ = 0;
            return;
        }
        const bool lit = !(mode & 1u), gouraud = mode & 0x10u, gradient = head >> 16 & 4u;
        textured_ = mode & 4u;
        count_ = mode & 8u ? 4 : 3;
        const std::uint32_t n = std::uint32_t(count_);
        const std::uint32_t colors = lit ? (textured_ ? 0 : gradient ? n : 1) : gouraud ? n : 1;
        const std::uint32_t base = 4u + (textured_ ? 4u * n : 0u) + 4u * colors;
        indices_ = lit ? base + 2u : base; // a normal comes first
        step_ = lit && gouraud ? 4u : 2u;
        stride_ = (indices_ + step_ * (n - 1u) + 2u + 3u) & ~3u;
    }

    std::uint32_t vertices_, record_, left_;
    std::uint32_t run_ = 0, stride_ = 0, indices_ = 0, step_ = 0;
    int count_ = 0;
    bool textured_ = false;
};

std::uint64_t makeKey(std::uint32_t kind, std::uint32_t a, std::uint32_t b, std::uint32_t c) {
    std::uint64_t h = 1469598103934665603ull;
    for (const std::uint32_t v : {kind, a, b, c}) {
        h = (h ^ v) * 1099511628211ull;
        h ^= h >> 29;
    }
    return h;
}

// The sampling bounds and mirrored-sprite correction of runtime/src/gpu_uv.h,
// which is private to the renderers.
void axisLimits(int lo, int hi, long direction, int &outLo, int &outHi) {
    if (direction > 0 && hi > lo) --hi;
    if (direction < 0 && hi > lo) ++lo;
    if ((lo >> 8) == (hi >> 8)) {
        outLo = lo & 255;
        outHi = hi & 255;
    } else {
        outLo = 0;
        outHi = 255;
    }
}

} // namespace

struct DecodedVertex {
    int x = 0, y = 0, u = 0, v = 0;
    std::uint32_t color = 0, word = 0, address = 0;
    float px = 0, py = 0, q = 0; // sub-pixel position when the runtime has one
    Vec3 local;
    std::uint8_t slot = 0;
};

class SceneDecoder {
public:
    SceneDecoder(SceneCapture &capture, Frame &frame) : capture_(capture), frame_(frame) {}
    SceneCapture::Refusal run(std::uint32_t orderingTable);

private:
    using Refusal = SceneCapture::Refusal;
    struct Range {
        std::uint32_t begin, end;
        RecordLayout layout;
        std::uint16_t object;
    };
    struct Style {
        bool textured = false, raw = false, shaded = false;
        int semi = -1;
        std::uint32_t texpage = 0, clut = 0;
        std::uint16_t object = kNoObject;
        std::uint8_t backdrop = 0;
        PsxPresentationWidePrimitive wide{};
    };

    bool environment();
    void addModels();
    void addBalls();
    void addLibraryObjects();
    std::uint16_t addObject(ObjectPose pose);
    void addRange(std::uint32_t base, std::uint32_t count, const RecordLayout &layout,
                  std::uint16_t object);
    Refusal node(std::uint32_t address, const std::uint32_t *words, int count);
    Refusal polygon(std::uint32_t tag, std::uint32_t address, const std::uint32_t *words, bool first);
    Refusal line(std::uint32_t address, const std::uint32_t *words);
    Refusal rectangle(std::uint32_t address, const std::uint32_t *words);
    Refusal fill(const std::uint32_t *words);
    std::uint16_t track(std::uint32_t tag, DecodedVertex *v, int count);
    std::uint16_t trackHighlight(std::uint32_t tag, DecodedVertex *v);
    std::uint16_t trackPoints(DecodedVertex *v, int count);
    bool matches(const ObjectPose &object, const DecodedVertex &v, Vec3 local) const;
    bool samplesFramebuffer(const DecodedVertex *v, int count, std::uint32_t texpage) const;
    void refine(DecodedVertex &v) const;
    void triangle(const DecodedVertex &a, const DecodedVertex &b, const DecodedVertex &c,
                  const Style &style);
    void classify(std::uint32_t address, const std::uint32_t *words, int count, Style &style);
    std::uint32_t material(const Style &style, const int limits[4], int filterBits, bool world,
                           bool dither);
    Corner corner(const DecodedVertex &v, const Style &style) const;
    int semiMode(bool enabled, std::uint32_t mode) const { return enabled ? int(mode >> 5) & 3 : -1; }

    SceneCapture &capture_;
    Frame &frame_;
    std::vector<Range> ranges_;
    struct Ball {
        std::uint16_t object;
        bool highlighted;
    };
    std::vector<Ball> balls_;
    struct LibraryPacket {
        std::uint32_t tag;
        std::uint16_t object;
        std::uint8_t vertices;
        Vec3 local[4];
    };
    std::vector<LibraryPacket> libraryPackets_; // by address
    std::vector<int> pointOrdinals_, pointTotals_;

    int bufferX_[2] = {}, bufferY_[2] = {};
    int clip_[4] = {}; // relative to the scene's framebuffer, inclusive
    int offsetX_ = 0, offsetY_ = 0;
    std::uint32_t mode_ = 0, window_ = 0;
    bool maskSet_ = false, maskCheck_ = false;
    bool perspective_ = false;
    int phase_ = 0, filter_ = 0;
};

bool SceneDecoder::environment() {
    const std::uint32_t e = kDrawEnvironment;
    frame_.originX = read16(e);
    frame_.originY = read16(e + 2);
    frame_.width = read16(e + 4);
    frame_.height = read16(e + 6);
    for (std::uint32_t i = 0; i < 2; ++i) {
        bufferX_[i] = read16(kBufferX + i * 2u);
        bufferY_[i] = read16(kBufferY + i * 2u);
    }
    if (frame_.width <= 0 || frame_.height <= 0 || frame_.originX < 0 || frame_.originY < 0 ||
        frame_.originX + frame_.width > 1024 || frame_.originY + frame_.height > 512)
        return false;
    // The clip can be narrowed from the start of the scene, so the framebuffer
    // origin comes from the buffer table and the clip stays relative to it.
    const int half = read16(kActiveBuffer) & 1;
    const int clipX = frame_.originX, clipY = frame_.originY;
    frame_.originX = bufferX_[half];
    frame_.originY = bufferY_[half];
    clip_[0] = clipX - frame_.originX;
    clip_[1] = clipY - frame_.originY;
    clip_[2] = clip_[0] + frame_.width - 1;
    clip_[3] = clip_[1] + frame_.height - 1;
    frame_.width = 512; // the only mode the 3D table runs in
    frame_.height = 240;
    if (clip_[0] < 0 || clip_[1] < 0 || clip_[2] >= frame_.width || clip_[3] >= frame_.height)
        return false;
    offsetX_ = read16(e + 8) - frame_.originX;
    offsetY_ = read16(e + 10) - frame_.originY;

    const std::uint32_t wx = psx_mod_read_half(e + 12), wy = psx_mod_read_half(e + 14);
    const std::uint32_t ww = psx_mod_read_half(e + 16), wh = psx_mod_read_half(e + 18);
    window_ = (((0u - ww) & 255u) >> 3) | (((0u - wh) & 255u) >> 3) << 5 |
              ((wx & 255u) >> 3) << 10 | ((wy & 255u) >> 3) << 15;
    mode_ = (psx_mod_read_half(e + 20) & 0x1FFu) | (psx_mod_read_byte(e + 22) ? 0x200u : 0u);
    return true;
}

std::uint16_t SceneDecoder::addObject(ObjectPose pose) {
    if (frame_.objects.size() >= kNoObject)
        return kNoObject;
    Mat3 inverse;
    if (!invert(frame_.camera.r, inverse))
        return kNoObject;
    pose.world = {inverse * pose.view.r, inverse * (pose.view.t - frame_.camera.t)};
    frame_.objects.push_back(pose);
    return std::uint16_t(frame_.objects.size() - 1);
}

void SceneDecoder::addRange(std::uint32_t base, std::uint32_t count, const RecordLayout &layout,
                            std::uint16_t object) {
    if (count && object != kNoObject && inRam(base) && count <= 8192u)
        ranges_.push_back({base, base + count * layout.stride, layout, object});
}

void SceneDecoder::addModels() {
    const auto &calls = capture_.objects_;
    for (std::size_t i = 0; i < calls.size(); ++i) {
        const auto &call = calls[i];
        std::uint32_t occurrence = 0;
        for (std::size_t j = 0; j < i; ++j)
            occurrence += calls[j].model == call.model && calls[j].coordinate == call.coordinate;
        ObjectPose pose;
        pose.key = makeKey(1, call.coordinate, call.model, occurrence);
        pose.view = call.view;
        pose.projection = call.projection;
        const std::uint16_t object = addObject(pose);
        std::uint32_t at = call.model;
        if (object == kNoObject || !inRam(at))
            continue;
        const std::uint32_t groups = std::min(read32(at), 256u);
        at += 4;
        for (std::uint32_t g = 0; g < groups && inRam(at); ++g) {
            const RecordLayout *layout = findLayout(read32(at));
            const std::uint32_t count = read32(at + 4);
            if (!layout || count > 8192u)
                break;
            at += 8;
            addRange(at, count, *layout, object);
            at += count * layout->stride;
        }
    }
}

void SceneDecoder::addBalls() {
    const auto add = [&](std::uint32_t coordinate) {
        for (const auto &entry : capture_.coordinates_)
            if (entry.coordinate == coordinate) {
                ObjectPose pose;
                pose.key = makeKey(2, coordinate, 0, 0);
                pose.view = entry.view;
                pose.projection = entry.projection;
                return addObject(pose);
            }
        return kNoObject;
    };
    for (std::uint32_t i = 0; i < std::uint32_t(capture_.ballCount_); ++i) {
        const std::uint16_t ball = add(kBallCoordinates + i * kBallStride);
        if (ball != kNoObject) {
            const std::uint32_t model = read32(kBallModels + i * 16u + 8u);
            if (inRam(model))
                addRange(model + 12u, read32(model + 8u), kBallLayout, ball);
            balls_.push_back({ball, false});
        }
        const std::uint16_t shadow = add(kShadowCoordinates + i * kShadowStride);
        const std::uint32_t model = read32(kShadowModels + i * kBallStride + 8u);
        if (shadow != kNoObject && inRam(model))
            addRange(model + 12u, 1, kShadowLayout, shadow);
    }
}

// The libgs sorter copies packets out in primitive order and skips the hidden
// ones. The projection tells which primitive each packet came from.
void SceneDecoder::addLibraryObjects() {
    const auto &calls = capture_.library_;
    for (std::size_t i = 0; i < calls.size(); ++i) {
        const auto &call = calls[i];
        const std::uint32_t end =
            i + 1 < calls.size() ? calls[i + 1].packets : read32(kPacketPointer);
        if (!inRam(call.table) || !inRam(call.packets) || end <= call.packets ||
            end - call.packets > 0x20000u)
            continue;
        std::uint32_t occurrence = 0;
        for (std::size_t j = 0; j < i; ++j)
            occurrence += calls[j].object == call.object;
        ObjectPose pose;
        pose.key = makeKey(5, call.object, call.coordinate, occurrence);
        pose.view = call.view;
        pose.projection = call.projection;
        const std::uint16_t object = addObject(pose);
        if (object == kNoObject)
            continue;

        TmdCursor primitive(call.table);
        std::uint32_t size = 0;
        for (std::uint32_t tag = call.packets; tag < end && primitive.valid(); tag += size) {
            const std::uint32_t length = read32(tag) >> 24, op = read32(tag + 4u) >> 24;
            if (length == 0)
                break;
            size = (length + 1u) * 4u;
            if (op < 0x20u || op >= 0x40u)
                continue;
            const bool textured = op & 4u;
            const int count = op & 8u ? 4 : 3;
            const std::uint32_t step = 4u * (1u + (op & 4u ? 1u : 0u) + (op & 0x10u ? 1u : 0u));
            DecodedVertex v[4];
            for (int k = 0; k < count; ++k) {
                const std::uint32_t xy = read32(tag + 8u + std::uint32_t(k) * step);
                v[k].x = std::int32_t(xy << 21) >> 21;
                v[k].y = std::int32_t(xy << 5) >> 21;
            }
            for (TmdCursor at = primitive; at.valid(); at.next()) {
                if (at.vertexCount() != count || at.textured() != textured)
                    continue;
                LibraryPacket packet{tag, object, std::uint8_t(count), {}};
                bool ok = true;
                for (int k = 0; k < count && ok; ++k) {
                    packet.local[k] = at.vertex(k);
                    ok = matches(pose, v[k], packet.local[k]);
                }
                if (!ok)
                    continue;
                libraryPackets_.push_back(packet);
                at.next();
                primitive = at;
                break;
            }
        }
    }
    std::sort(libraryPackets_.begin(), libraryPackets_.end(),
              [](const LibraryPacket &a, const LibraryPacket &b) { return a.tag < b.tag; });
}

bool SceneDecoder::matches(const ObjectPose &object, const DecodedVertex &v, Vec3 local) const {
    const Projected p = projectRounded(object.view, local, object.projection);
    return std::fabs(p.x - v.x) <= kMatchPixels && std::fabs(p.y - v.y) <= kMatchPixels;
}

std::uint16_t SceneDecoder::track(std::uint32_t tag, DecodedVertex *v, int count) {
    auto range = std::upper_bound(ranges_.begin(), ranges_.end(), tag,
                                  [](std::uint32_t a, const Range &r) { return a < r.begin; });
    // A model submitted twice has equal ranges; the projection tells them apart.
    bool inModel = false;
    while (range != ranges_.begin() && tag < (--range)->end) {
        inModel = true;
        const RecordLayout &layout = range->layout;
        const std::uint32_t offset = (tag - range->begin) % layout.stride;
        if (layout.vertices != count ||
            (offset != layout.packet && offset != std::uint32_t(layout.packet + layout.size)))
            return kNoObject;
        const ObjectPose &object = frame_.objects[range->object];
        bool ok = true;
        for (int i = 0; i < count && ok; ++i) {
            v[i].local = readVector(tag - offset + std::uint32_t(i) * 8u);
            ok = matches(object, v[i], v[i].local);
        }
        if (ok)
            return range->object;
    }
    if (inModel)
        return kNoObject;
    const auto packet = std::lower_bound(
        libraryPackets_.begin(), libraryPackets_.end(), tag,
        [](const LibraryPacket &p, std::uint32_t t) { return p.tag < t; });
    if (packet != libraryPackets_.end() && packet->tag == tag && packet->vertices == count) {
        for (int i = 0; i < count; ++i)
            v[i].local = packet->local[i];
        return packet->object;
    }
    if (count == 4 && tag >= kHighlights && tag < kHighlights + 2u * kHighlightBuffer) {
        const std::uint16_t object = trackHighlight(tag, v);
        if (object != kNoObject)
            return object;
    }
    return count == 4 ? trackPoints(v, count) : kNoObject;
}

// Highlights are numbered by drawn ball, not by ball, so the ball is found by
// projecting the shape at each remaining centre.
std::uint16_t SceneDecoder::trackHighlight(std::uint32_t tag, DecodedVertex *v) {
    if ((tag - kHighlights) % kHighlightBuffer % kHighlightSize)
        return kNoObject;
    const Mat3 facing = readMatrix(kScreenMatrix).r;
    for (const std::uint32_t shape : kHighlightShapes) {
        Vec3 points[4] = {readVector(shape), readVector(shape + 8), readVector(shape + 16), {}};
        points[3] = {points[1].x, points[2].y, points[1].z};
        for (Ball &ball : balls_) {
            if (ball.highlighted)
                continue;
            ObjectPose pose = frame_.objects[ball.object];
            pose.key = makeKey(3, std::uint32_t(pose.key), std::uint32_t(pose.key >> 32), 0);
            pose.kind = PoseKind::Billboard;
            pose.view.r = facing;
            pose.ownPoints = true;
            bool ok = true;
            for (int i = 0; i < 4 && ok; ++i) {
                pose.points[i] = points[i];
                ok = matches(pose, v[i], points[i]);
            }
            if (!ok)
                continue;
            const std::uint16_t object = addObject(pose);
            if (object == kNoObject)
                return kNoObject;
            for (int i = 0; i < 4; ++i)
                v[i].slot = std::uint8_t(i);
            ball.highlighted = true;
            return object;
        }
    }
    return kNoObject;
}

// Cue, cue shadow and guide line: rebuilt every scene from points the game sent
// through RotTransPers or RotAverage4. The call site and its running number
// identify the same point in the previous scene.
std::uint16_t SceneDecoder::trackPoints(DecodedVertex *v, int count) {
    const auto &calls = capture_.points_;
    const int parts = count == 4 ? 1 : 2; // a line joins two single points
    for (std::size_t i = 0; i + parts <= calls.size(); ++i) {
        const auto &call = calls[i];
        if (call.count != (count == 4 ? 4 : 1) || (parts == 2 && calls[i + 1].count != 1))
            continue;
        int used = 0, slots[4] = {};
        bool ok = true;
        for (int j = 0; j < count && ok; ++j) {
            ok = false;
            for (int k = 0; k < count && !ok; ++k) {
                const Projected &p = parts == 2 ? calls[i + k].screen[0] : call.screen[k];
                if ((used >> k & 1) || std::fabs(p.x - v[j].x) > kMatchPixels ||
                    std::fabs(p.y - v[j].y) > kMatchPixels)
                    continue;
                used |= 1 << k;
                slots[j] = k;
                ok = true;
            }
        }
        if (!ok)
            continue;
        ObjectPose pose;
        pose.key = makeKey(4, call.site, std::uint32_t(pointOrdinals_[i]),
                           std::uint32_t(pointTotals_[i]) * 8u + std::uint32_t(count));
        pose.view = call.view;
        pose.projection = call.projection;
        pose.ownPoints = true;
        for (int k = 0; k < count; ++k)
            pose.points[k] = parts == 2 ? calls[i + k].points[0] : call.points[k];
        const std::uint16_t object = addObject(pose);
        for (int j = 0; j < count; ++j)
            v[j].slot = std::uint8_t(slots[j]);
        return object;
    }
    return kNoObject;
}

void SceneDecoder::refine(DecodedVertex &v) const {
    v.px = float(v.x);
    v.py = float(v.y);
    v.q = 0;
    if (!frame_.subpixel && !perspective_)
        return;
    std::int32_t x = 0, y = 0;
    std::uint16_t z = 0;
    if (!pgxp_load_precise_word(v.address & 0x1FFFFCu, v.word, &x, &y, &z))
        return;
    const float px = x / 65536.0f, py = y / 65536.0f;
    if (std::fabs(px - v.px) > 1.5f || std::fabs(py - v.py) > 1.5f)
        return;
    if (frame_.subpixel) {
        v.px = px;
        v.py = py;
    }
    if (perspective_ && z)
        v.q = 1.0f / float(z);
}

bool SceneDecoder::samplesFramebuffer(const DecodedVertex *v, int count,
                                      std::uint32_t texpage) const {
    int u0 = 255, u1 = 0, v0 = 255, v1 = 0;
    for (int i = 0; i < count; ++i) {
        u0 = std::min(u0, v[i].u & 255);
        u1 = std::max(u1, v[i].u > 255 ? 255 : v[i].u);
        v0 = std::min(v0, v[i].v & 255);
        v1 = std::max(v1, v[i].v > 255 ? 255 : v[i].v);
    }
    if (window_ & 0x3FFu) {
        u0 = v0 = 0;
        u1 = v1 = 255;
    }
    const int depth = int(texpage >> 7) & 3, shift = depth == 0 ? 2 : depth == 1 ? 1 : 0;
    const int x = int(texpage & 15u) * 64, y = int(texpage >> 4 & 1u) * 256;
    for (int i = 0; i < 2; ++i)
        if (x + (u0 >> shift) < bufferX_[i] + frame_.width && x + (u1 >> shift) >= bufferX_[i] &&
            y + v0 < bufferY_[i] + frame_.height && y + v1 >= bufferY_[i])
            return true;
    return false;
}

void SceneDecoder::classify(std::uint32_t address, const std::uint32_t *words, int count,
                            Style &style) {
    if (!frame_.wide.active)
        return;
    const unsigned op = words[0] >> 24;
    gpu_ws_presentation_primitive(address, words, std::uint32_t(count), &style.wide);
    style.backdrop =
        std::uint8_t(psx_presentation_wide_backdrop(&frame_.wide, &style.wide, phase_, op));
}

std::uint32_t SceneDecoder::material(const Style &style, const int limits[4], int filterBits,
                                     bool world, bool dither) {
    PsxPresentationMaterial m;
    std::memset(&m, 0, sizeof m); // compared bytewise below
    if (style.textured) {
        m.flags |= PSX_PRESENTATION_TEXTURED;
        if (style.raw)
            m.flags |= PSX_PRESENTATION_RAW_TEXTURE;
        std::uint32_t page = style.texpage & 0x1FFu;
        if ((page >> 7 & 3u) == 3u)
            page = (page & 0x7Fu) | 0x100u; // reserved depth reads as 15-bit
        m.texpage = std::uint16_t(page);
        m.clut_x = std::uint16_t((style.clut & 0x3Fu) * 16u);
        m.clut_y = std::uint16_t(style.clut >> 6 & 0x1FFu);
        m.texture_window = window_ & 0xFFFFFu;
        for (int i = 0; i < 4; ++i)
            m.uv_limits[i] = std::uint16_t(limits[i]);
        // Mode 2 keeps unproven sprites sharp, as the native renderer does.
        m.filter = std::uint8_t(filter_ == 2 && !world ? 0 : filter_);
#ifdef PSX_PRESENTATION_FILTER_LOD
        if (world && gl_renderer_texture_lod())
            m.filter = std::uint8_t(m.filter | PSX_PRESENTATION_FILTER_LOD);
        m.filter = std::uint8_t(m.filter | filterBits * PSX_PRESENTATION_FILTER_OPEN_U);
#else
        (void)filterBits;
#endif
    }
    if (maskSet_)
        m.flags |= PSX_PRESENTATION_MASK_SET;
    if (maskCheck_)
        m.flags |= PSX_PRESENTATION_MASK_CHECK;
    if (dither && (mode_ & 0x200u))
        m.flags |= PSX_PRESENTATION_DITHER;
    m.semi = std::int16_t(style.semi);
    for (int i = 0; i < 4; ++i)
        m.clip[i] = std::int16_t(clip_[i]);
    if (frame_.materials.empty() || std::memcmp(&frame_.materials.back(), &m, sizeof m) != 0)
        frame_.materials.push_back(m);
    return std::uint32_t(frame_.materials.size() - 1);
}

Corner SceneDecoder::corner(const DecodedVertex &v, const Style &style) const {
    Corner c;
    c.x = v.px + float(offsetX_);
    c.y = v.py + float(offsetY_);
    c.q = v.q;
    c.u = float(v.u);
    c.v = float(v.v);
    for (int i = 0; i < 3; ++i) {
        const std::uint32_t channel = v.color >> (i * 8) & 255u;
        // Flat, untextured primitives are written at five bits per channel.
        c.color[i] = float(style.textured || style.shaded ? channel : channel & 0xF8u) / 255.0f;
    }
    c.local = v.local;
    c.slot = v.slot;
    return c;
}

void SceneDecoder::triangle(const DecodedVertex &a, const DecodedVertex &b, const DecodedVertex &c,
                            const Style &style) {
    DecodedVertex v[3] = {a, b, c};
    const bool tracked = style.object != kNoObject;
    const auto xs = std::minmax({a.x, b.x, c.x});
    const auto ys = std::minmax({a.y, b.y, c.y});
    // The GPU drops oversized triangles. A wide view recovers the clamped ones.
    if (!(tracked && frame_.wide.active) &&
        (xs.second - xs.first >= 1024 || ys.second - ys.first >= 512))
        return;

    if (tracked) {
        const ObjectPose &object = frame_.objects[style.object];
        for (DecodedVertex &vertex : v) {
            const Projected p = project(object.view, vertex.local, object.projection,
                                        !frame_.wide.active);
            vertex.px = float(frame_.subpixel ? p.x : std::floor(p.x));
            vertex.py = float(frame_.subpixel ? p.y : std::floor(p.y));
            vertex.q = perspective_ && p.z >= 1.0 ? float(1.0 / p.z) : 0.0f;
        }
    }
    const bool projective = v[0].q > 0 && v[1].q > 0 && v[2].q > 0;
    if (!projective)
        v[0].q = v[1].q = v[2].q = 0;

    int limits[4] = {0, 0, 255, 255}, openEnds = 0;
    if (style.textured) {
        long du = 0, dv = 0;
        const long area = long(v[1].x - v[0].x) * (v[2].y - v[0].y) -
                          long(v[2].x - v[0].x) * (v[1].y - v[0].y);
        if (!projective && area != 0) {
            const auto step = [&](int DecodedVertex::*t) {
                const long dx = -long(v[1].y - v[0].y) * (v[2].*t) -
                                long(v[2].y - v[1].y) * (v[0].*t) -
                                long(v[0].y - v[2].y) * (v[1].*t);
                const long dy = long(v[1].x - v[0].x) * (v[2].*t) +
                                long(v[2].x - v[1].x) * (v[0].*t) +
                                long(v[0].x - v[2].x) * (v[1].*t);
                const long d = dx == 0 ? dy : dy == 0 ? dx : 0;
                return area < 0 ? -d : d;
            };
            du = step(&DecodedVertex::u);
            dv = step(&DecodedVertex::v);
        }
        const auto us = std::minmax({v[0].u, v[1].u, v[2].u});
        const auto vs = std::minmax({v[0].v, v[1].v, v[2].v});
        const int highU = us.second, highV = vs.second;
        axisLimits(us.first, highU, du, limits[0], limits[2]);
        axisLimits(vs.first, highV, dv, limits[1], limits[3]);
        openEnds = (du == 0 && limits[2] == highU && limits[2] > limits[0] ? 1 : 0) |
                   (dv == 0 && limits[3] == highV && limits[3] > limits[1] ? 2 : 0);
        for (DecodedVertex &vertex : v) {
            vertex.u += du < 0;
            vertex.v += dv < 0;
        }
    }

    Primitive out;
    out.material = material(style, limits, openEnds, tracked || projective,
                            style.textured ? !style.raw : style.shaded);
    out.object = style.object;
    out.backdrop = style.backdrop;
    out.wide = style.wide;
    out.offsetX = float(offsetX_);
    out.offsetY = float(offsetY_);
    for (int i = 0; i < 3; ++i)
        out.corner[i] = corner(v[i], style);
    out.facing = (v[1].px - v[0].px) * (v[2].py - v[0].py) -
                 (v[2].px - v[0].px) * (v[1].py - v[0].py);
    frame_.primitives.push_back(out);
}

SceneCapture::Refusal SceneDecoder::polygon(std::uint32_t tag, std::uint32_t address,
                                            const std::uint32_t *words, bool first) {
    const std::uint32_t op = words[0] >> 24;
    const int count = op & 8u ? 4 : 3;
    Style style;
    style.shaded = op & 0x10u;
    style.textured = op & 4u;
    style.raw = style.textured && (op & 1u);
    DecodedVertex v[4];
    int at = 0;
    for (int i = 0; i < count; ++i) {
        v[i].color = i == 0 || style.shaded ? words[at++] : words[0];
        v[i].word = words[at];
        v[i].address = address + std::uint32_t(at) * 4u;
        v[i].x = std::int32_t(words[at] << 21) >> 21;
        v[i].y = std::int32_t(words[at] << 5) >> 21;
        ++at;
        if (style.textured) {
            v[i].u = int(words[at] & 255u);
            v[i].v = int(words[at] >> 8 & 255u);
            if (i == 0) style.clut = words[at] >> 16;
            if (i == 1) style.texpage = words[at] >> 16;
            ++at;
        }
    }
    if (style.textured) {
        mode_ = (mode_ & ~0x1FFu) | (style.texpage & 0x1FFu);
        if (samplesFramebuffer(v, count, style.texpage))
            return Refusal::Feedback;
    }
    style.semi = semiMode(op & 2u, mode_);
    classify(address, words, at, style);
    if (first)
        style.object = track(tag, v, count);
    if (style.object == kNoObject)
        for (int i = 0; i < count; ++i)
            refine(v[i]);
    triangle(v[0], v[1], v[2], style);
    if (count == 4)
        triangle(v[2], v[1], v[3], style);
    return Refusal::None;
}

SceneCapture::Refusal SceneDecoder::line(std::uint32_t address, const std::uint32_t *words) {
    const std::uint32_t op = words[0] >> 24;
    Style style;
    style.shaded = op & 0x10u;
    style.semi = semiMode(op & 2u, mode_);
    DecodedVertex v[2];
    const std::uint32_t xy[2] = {words[1], words[style.shaded ? 3 : 2]};
    for (int i = 0; i < 2; ++i) {
        v[i].color = words[style.shaded ? i * 2 : 0];
        v[i].x = std::int32_t(xy[i] << 21) >> 21;
        v[i].y = std::int32_t(xy[i] << 5) >> 21;
        v[i].px = float(v[i].x);
        v[i].py = float(v[i].y);
    }
    if (std::abs(v[0].x - v[1].x) >= 1024 || std::abs(v[0].y - v[1].y) >= 512)
        return Refusal::None;
    classify(address, words, style.shaded ? 4 : 3, style);
    style.object = trackPoints(v, 2);
    const int limits[4] = {};
    Primitive out;
    out.flags = kLine;
    out.material = material(style, limits, 0, false, style.shaded);
    out.object = style.object;
    out.backdrop = style.backdrop;
    out.wide = style.wide;
    out.offsetX = float(offsetX_);
    out.offsetY = float(offsetY_);
    for (int i = 0; i < 2; ++i)
        out.corner[i] = corner(v[i], style);
    frame_.primitives.push_back(out);
    return Refusal::None;
}

SceneCapture::Refusal SceneDecoder::rectangle(std::uint32_t address, const std::uint32_t *words) {
    if (frame_.hud == kNoHud)
        frame_.hud = frame_.primitives.size();
    const std::uint32_t op = words[0] >> 24;
    Style style;
    style.textured = op & 4u;
    style.raw = style.textured && (op & 1u);
    style.texpage = mode_ & 0x1FFu;
    style.semi = semiMode(op & 2u, mode_);
    if (style.textured && (mode_ & 0x3000u))
        return Refusal::Command; // mirrored sprites are not used by this game
    int at = 2, u = 0, v = 0;
    if (style.textured) {
        u = int(words[at] & 255u);
        v = int(words[at] >> 8 & 255u);
        style.clut = words[at++] >> 16;
    }
    static constexpr int kSizes[4] = {0, 1, 8, 16};
    int width = kSizes[op >> 3 & 3u], height = width;
    if (width == 0) {
        width = int(words[at] & 0x3FFu);
        height = int(words[at] >> 16 & 0x1FFu);
        ++at;
    }
    if (width == 0 || height == 0)
        return Refusal::None;
    const int x = std::int32_t(words[1] << 21) >> 21, y = std::int32_t(words[1] << 5) >> 21;
    DecodedVertex c[4];
    for (int i = 0; i < 4; ++i) {
        c[i].x = x + (i & 1 ? width : 0);
        c[i].y = y + (i & 2 ? height : 0);
        c[i].u = u + (i & 1 ? width : 0);
        c[i].v = v + (i & 2 ? height : 0);
        c[i].px = float(c[i].x);
        c[i].py = float(c[i].y);
        c[i].color = words[0];
    }
    if (style.textured) {
        DecodedVertex sampled[2] = {c[0], c[3]};
        --sampled[1].u;
        --sampled[1].v;
        if (samplesFramebuffer(sampled, 2, style.texpage))
            return Refusal::Feedback;
    }
    classify(address, words, at, style);
    int limits[4] = {0, 0, 255, 255};
    axisLimits(u, u + width, 1, limits[0], limits[2]);
    axisLimits(v, v + height, 1, limits[1], limits[3]);
    const std::uint32_t index = material(style, limits, 0, false, false);
    const bool covers = !style.textured &&
        psx_presentation_wide_flat_cover(x + offsetX_, width, 0, frame_.width);
    static constexpr int kOrder[2][3] = {{0, 1, 2}, {1, 2, 3}};
    for (const auto &order : kOrder) {
        Primitive out;
        out.material = index;
        out.flags = covers ? kFullWidth : 0;
        out.backdrop = style.backdrop;
        out.wide = style.wide;
        for (int i = 0; i < 3; ++i)
            out.corner[i] = corner(c[order[i]], style);
        frame_.primitives.push_back(out);
    }
    return Refusal::None;
}

// GP0(02h): ignores the clip, the offset and the mask.
SceneCapture::Refusal SceneDecoder::fill(const std::uint32_t *words) {
    const int x = int(words[1] & 0x3F0u) - frame_.originX;
    const int y = int(words[1] >> 16 & 0x1FFu) - frame_.originY;
    const int width = int(((words[2] & 0x3FFu) + 15u) & ~15u), height = int(words[2] >> 16 & 0x1FFu);
    if (width == 0 || height == 0)
        return Refusal::None;
    if (x < 0 || y < 0 || x + width > frame_.width || y + height > frame_.height)
        return Refusal::DrawArea;
    int saved[4];
    std::copy(clip_, clip_ + 4, saved);
    const bool set = maskSet_, check = maskCheck_;
    clip_[0] = x;
    clip_[1] = y;
    clip_[2] = x + width - 1;
    clip_[3] = y + height - 1;
    maskSet_ = maskCheck_ = false;
    Style style;
    const int limits[4] = {};
    const std::uint32_t index = material(style, limits, 0, false, false);
    std::copy(saved, saved + 4, clip_);
    maskSet_ = set;
    maskCheck_ = check;
    for (int half = 0; half < 2; ++half) {
        Primitive out;
        out.material = index;
        out.flags = x == 0 && width == frame_.width ? kFullWidth : 0;
        for (int i = 0; i < 3; ++i) {
            const int at = half + i;
            Corner &c = out.corner[i];
            c.x = float(x + (at & 1 ? width : 0));
            c.y = float(y + (at & 2 ? height : 0));
            for (int k = 0; k < 3; ++k)
                c.color[k] = float(words[0] >> (k * 8) & 0xF8u) / 255.0f;
        }
        frame_.primitives.push_back(out);
    }
    return Refusal::None;
}

SceneCapture::Refusal SceneDecoder::node(std::uint32_t address, const std::uint32_t *words,
                                         int count) {
    for (int at = 0; at < count;) {
        const std::uint32_t op = words[at] >> 24;
        const std::uint32_t source = address + 4u + std::uint32_t(at) * 4u;
        const std::uint32_t *command = words + at;
        int size = 1;
        if (op == 0x02u)
            size = 3;
        else if (op >= 0x20u && op < 0x40u)
            size = (op & 8u ? 4 : 3) * (op & 4u ? 2 : 1) + (op & 0x10u ? (op & 8u ? 4 : 3) : 1);
        else if (op >= 0x40u && op < 0x60u)
            size = op & 8u ? 0 : op & 0x10u ? 4 : 3;
        else if (op >= 0x60u && op < 0x80u)
            size = 2 + (op & 4u ? 1 : 0) + (op & 0x18u ? 0 : 1);
        else if (op >= 0x80u && op < 0xA0u)
            size = 4;
        else if (op > 0x01u && (op < 0xE1u || op > 0xE6u))
            size = 0; // uploads, reads, polylines: no private equivalent
        if (size == 0 || at + size > count)
            return Refusal::Command;
        // The library ends every table by copying two pixels onto themselves.
        if (size == 4 && op >= 0x80u && op < 0xA0u && command[1] != command[2])
            return Refusal::Command;

        Refusal result = Refusal::None;
        const bool draws = op >= 0x20u && op < 0x80u;
        if (draws && frame_.wide.active)
            psx_presentation_wide_phase_note(&phase_, op);
        if (op == 0x02u)
            result = fill(command);
        else if (op >= 0x20u && op < 0x40u)
            result = polygon(address, source, command, at == 0);
        else if (op >= 0x40u && op < 0x60u)
            result = line(source, command);
        else if (op >= 0x60u && op < 0x80u)
            result = rectangle(source, command);
        else if (op == 0xE1u)
            mode_ = command[0] & 0x3FFFu;
        else if (op == 0xE2u)
            window_ = command[0] & 0xFFFFFu;
        else if (op == 0xE3u || op == 0xE4u) {
            const int base = op == 0xE3u ? 0 : 2;
            clip_[base] = int(command[0] & 0x3FFu) - frame_.originX;
            clip_[base + 1] = int(command[0] >> 10 & 0x1FFu) - frame_.originY;
        } else if (op == 0xE5u) {
            offsetX_ = (std::int32_t(command[0] << 21) >> 21) - frame_.originX;
            offsetY_ = (std::int32_t(command[0] << 10) >> 21) - frame_.originY;
        } else if (op == 0xE6u) {
            maskSet_ = command[0] & 1u;
            maskCheck_ = command[0] & 2u;
        }
        if (draws && (clip_[0] < 0 || clip_[1] < 0 || clip_[2] >= frame_.width ||
                      clip_[3] >= frame_.height))
            return Refusal::DrawArea;
        if (result != Refusal::None)
            return result;
        at += size;
    }
    return Refusal::None;
}

SceneCapture::Refusal SceneDecoder::run(std::uint32_t orderingTable) {
    if (read32(kGsDrawOt) != kGsDrawOtWord)
        return Refusal::NotResident;
    if (!capture_.haveCamera_)
        return Refusal::NoCamera;
    if (!environment())
        return Refusal::Environment;
    frame_.camera = capture_.camera_;
    frame_.subpixel = gte_geometry_correction_enabled() != 0;
    perspective_ = gpu_texture_correction_enabled() != 0;
    filter_ = std::clamp(gr_texture_filter(), 0, 3);
    gpu_ws_presentation_layout(frame_.originX, frame_.width, &frame_.wide);

    addModels();
    addBalls();
    addLibraryObjects();
    std::stable_sort(ranges_.begin(), ranges_.end(),
                     [](const Range &a, const Range &b) { return a.begin < b.begin; });
    const auto &points = capture_.points_;
    pointOrdinals_.assign(points.size(), 0);
    pointTotals_.assign(points.size(), 0);
    for (std::size_t i = 0; i < points.size(); ++i)
        for (std::size_t j = 0; j < points.size(); ++j)
            if (points[j].site == points[i].site) {
                ++pointTotals_[i];
                pointOrdinals_[i] += j < i;
            }

    // Without the cursor, the panels start at the first sprite of the frontmost
    // table entry. An empty node starts the next entry.
    frame_.hud = kNoHud;
    std::uint32_t words[256];
    std::uint32_t at = read32(orderingTable + 0x10u) & 0xFFFFFFu;
    for (int visited = 0; visited < kMaxNodes; ++visited) {
        const std::uint32_t address = 0x80000000u | at;
        if (!inRam(address))
            return Refusal::OrderingTable;
        const std::uint32_t head = read32(address);
        const int count = int(head >> 24);
        if (count == 0)
            frame_.hud = kNoHud;
        else if (address == kGunCursors[0] || address == kGunCursors[1])
            frame_.hud = frame_.primitives.size();
        for (int i = 0; i < count; ++i)
            words[i] = read32(address + 4u + std::uint32_t(i) * 4u);
        const Refusal result = node(address, words, count);
        if (result != Refusal::None)
            return result;
        at = head & 0xFFFFFFu;
        if (at & 0x800000u) {
            frame_.hud = std::min(frame_.hud, frame_.primitives.size());
            for (std::size_t i = 0; i < frame_.objects.size(); ++i)
                frame_.keys.emplace_back(frame_.objects[i].key, std::uint16_t(i));
            std::sort(frame_.keys.begin(), frame_.keys.end());
            return Refusal::None;
        }
    }
    return Refusal::OrderingTable;
}

void SceneCapture::reset() {
    objects_.clear();
    coordinates_.clear();
    library_.clear();
    points_.clear();
    lastCoordinate_ = lastOutput_ = 0;
    ballCount_ = 0;
    haveCamera_ = false;
}

// The camera of a scene is the one in place at its first world draw. The game
// may move it again before the scene is submitted.
void SceneCapture::noteCamera() {
    if (haveCamera_)
        return;
    camera_ = readMatrix(kCamera);
    haveCamera_ = true;
}

void SceneCapture::onLocalMatrix(std::uint32_t coordinate, std::uint32_t output) {
    lastCoordinate_ = coordinate;
    lastOutput_ = output;
}

void SceneCapture::onSetMatrix(const CPUState &cpu) {
    const std::uint32_t source = cpu.gpr[4];
    if (source != lastOutput_ || coordinates_.size() >= 512)
        return;
    // First use wins: later ones belong to the game's update, not to a draw.
    for (const CoordinatePose &entry : coordinates_)
        if (entry.coordinate == lastCoordinate_)
            return;
    coordinates_.push_back({lastCoordinate_, readMatrix(source), loadedProjection(cpu)});
}

void SceneCapture::onObject(const CPUState &cpu) {
    noteCamera();
    if (objects_.size() < 1024)
        objects_.push_back({read32(cpu.gpr[4] + 8u), read32(cpu.gpr[4] + 4u), loadedMatrix(cpu),
                            loadedProjection(cpu)});
}

void SceneCapture::onBalls(const CPUState &) {
    noteCamera();
    ballCount_ = std::clamp(std::int32_t(read32(kBallCount)), 0, kMaxBalls);
}

void SceneCapture::onPoints(const CPUState &cpu, int count) {
    if (points_.size() >= 512)
        return;
    PointCall call;
    call.site = cpu.gpr[31];
    call.count = count;
    call.view = loadedMatrix(cpu);
    call.projection = loadedProjection(cpu);
    for (int i = 0; i < count; ++i) {
        call.points[i] = readVector(cpu.gpr[4 + i]);
        call.screen[i] = projectRounded(call.view, call.points[i], call.projection);
    }
    points_.push_back(call);
}

void SceneCapture::onLibraryObject(const CPUState &cpu) {
    const std::uint32_t object = cpu.gpr[4];
    if (library_.size() < 256)
        library_.push_back({object, read32(object + 4u), read32(object + 8u),
                            read32(kPacketPointer), loadedMatrix(cpu), loadedProjection(cpu)});
}

SceneCapture::Refusal SceneCapture::seal(std::uint32_t orderingTable, Frame &frame) {
    frame.clear();
    return SceneDecoder(*this, frame).run(orderingTable);
}

} // namespace billiards::video
