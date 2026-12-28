// Backstreet Billiards PC port by djultra64.
#include "camera.hpp"

#include "mod_plugins.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <numbers>

namespace billiards::native {
namespace {

using Int3 = std::array<std::int32_t, 3>;
using Int9 = std::array<std::int32_t, 9>;

constexpr std::uint32_t kView = 0x800EF880;       // GsRVIEW2: eye, look, roll, parent
constexpr std::uint32_t kParent = 0x8010C9E8;     // coordinate system the eye turns in
constexpr std::uint32_t kPitch = 0x8010CA38;
constexpr std::uint32_t kYaw = 0x8010CA3A;
constexpr std::uint32_t kRoll = 0x8010CA3C;
constexpr std::uint32_t kEyeShift = 0x800E1BE8;   // added to the eye by 0x80073224
constexpr std::uint32_t kAspect = 0x80178DD0;     // identity with a 0.625 height
constexpr std::uint32_t kViewMode = 0x800E1CC0;   // 1: behind the cue ball
constexpr std::uint32_t kCameraMove = 0x800E1CF8; // not 0 while the game moves the camera
constexpr std::uint32_t kKeepInView = 0x800E1AA0; // 0x800764A8 will still move the eye
constexpr std::uint32_t kGameMode = 0x800E1BD8;
constexpr std::uint32_t kCueTurn = 0x8015EBA2;    // object 0x8015EB40
constexpr std::uint32_t kRootTable = 0x800C7ED4;

// Fastest turn of the game: half of the 60 a held button ramps up to
// (0x800E12C6), and the limit of the computer's aim (0x80066918).
constexpr int kMaxStep = 30;

std::int32_t word(std::uint32_t a) { return std::int32_t(psx_mod_read_word(a)); }
std::int16_t half(std::uint32_t a) { return std::int16_t(psx_mod_read_half(a)); }

int step(int from, int to) { return ((to - from + 2048) & 4095) - 2048; }

bool readControls(CameraPose &out) {
    out = {};
    const std::int32_t mode = word(kGameMode);
    // Trick Shot can use the sealed eye for independent inspection. Its
    // logic follows the wait, so beforeSync never supplies a turn there.
    const bool trick = mode == 10 && word(0x800E1C04) != 0;
    if ((!trick && mode != 5 && mode != 6 && mode != 11) || half(kViewMode) != 1 ||
        word(kView + 0x18) != 0 || std::uint32_t(word(kView + 0x1C)) != kParent ||
        word(kParent + 0x48) != 0 || half(kRoll) != 0 || word(kCameraMove) != 0)
        return false;
    for (std::uint32_t i = 0; i < 3; ++i) {
        out.eye[i] = word(kView + i * 4);
        out.look[i] = word(kView + 12 + i * 4);
        out.pivot[i] = word(kParent + 0x18 + i * 4);
        out.seat[i] = out.eye[i] + half(kEyeShift + i * 2);
        if (std::max({std::abs(out.eye[i]), std::abs(out.look[i]), std::abs(out.pivot[i])}) >
            16000)
            return false;
    }
    out.pitch = half(kPitch);
    out.yaw = half(kYaw);
    out.cue = half(kCueTurn);
    return true;
}

// ---- The game's integer matrix, only to recognise the sealed camera ----

// 0x80088CC4
int root(std::uint32_t a, std::uint32_t b, std::uint32_t c = 0) {
    const std::uint32_t n = a * a + b * b + c * c;
    if (n == 0)
        return 0;
    const int zeros = std::countl_zero(n) & ~1;
    const std::uint32_t top = zeros >= 24 ? n << (zeros - 24) : n >> (24 - zeros);
    return (half(kRootTable + (top - 64) * 2) << ((31 - zeros) >> 1)) >> 12;
}

Int9 multiply(const Int9 &a, const Int9 &b) {
    Int9 out;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            out[i * 3 + j] =
                (a[i * 3] * b[j] + a[i * 3 + 1] * b[j + 3] + a[i * 3 + 2] * b[j + 6]) >> 12;
    return out;
}

// ApplyMatrixLV, for vectors of 15 bits
Int3 transform(const Int9 &m, const Int3 &v) {
    Int3 out;
    for (int i = 0; i < 3; ++i)
        out[i] = (m[i * 3] * v[0] + m[i * 3 + 1] * v[1] + m[i * 3 + 2] * v[2]) >> 12;
    return out;
}

Int3 minus(const Int3 &v) { return {-v[0], -v[1], -v[2]}; }

// GsSetRefView2 (0x80083754)
bool isSealed(const CameraPose &pose, const Affine &sealed) {
    const Int3 d{pose.look[0] - pose.seat[0], pose.look[1] - pose.seat[1],
                 pose.look[2] - pose.seat[2]};
    const int all = root(unsigned(d[0]), unsigned(d[1]), unsigned(d[2])),
              flat = root(unsigned(d[0]), unsigned(d[2]));
    if (all == 0 || flat == 0)
        return false;
    const int sy = d[1] * 4096 / all, cy = flat * 4096 / all;
    const int sx = d[0] * 4096 / flat, cx = d[2] * 4096 / flat;
    Int9 view, back;
    for (std::uint32_t i = 0; i < 9; ++i) {
        view[i] = half(kAspect + i * 2);
        back[i % 3 * 3 + i / 3] = half(kParent + 4 + i * 2);
    }
    view = multiply(view, {4096, 0, 0, 0, cy, -sy, 0, sy, cy});
    view = multiply(view, {cx, 0, -sx, 0, 4096, 0, sx, 0, cx});
    const Int3 offset = transform(view, minus(pose.seat));
    const Int3 origin = transform(view, minus(transform(back, pose.pivot)));
    const Int9 rotation = multiply(view, back);
    const double t[] = {sealed.t.x, sealed.t.y, sealed.t.z};
    for (int i = 0; i < 3; ++i) {
        if (origin[i] + offset[i] != t[i])
            return false;
        for (int j = 0; j < 3; ++j)
            if (rotation[i * 3 + j] != sealed.r.m[i][j] * 4096.0)
                return false;
    }
    return true;
}

// ---- The same camera without rounding ----

Vec3 vec(const Int3 &v) { return {double(v[0]), double(v[1]), double(v[2])}; }

Mat3 aroundY(double units) {
    const double a = units * std::numbers::pi / 2048.0, s = std::sin(a), c = std::cos(a);
    return {{{c, 0, s}, {0, 1, 0}, {-s, 0, c}}};
}

Mat3 aroundX(double units) {
    const double a = units * std::numbers::pi / 2048.0, s = std::sin(a), c = std::cos(a);
    return {{{1, 0, 0}, {0, c, -s}, {0, s, c}}};
}

} // namespace

bool captureCamera(const Camera &sealed, CameraPose &out) {
    return readControls(out) && isSealed(out, sealed.view);
}

bool captureTurn(const CameraPose &now, CameraTurn &out) {
    CameraPose next;
    out = {};
    if (!readControls(next) || word(kKeepInView) != 0 ||
        next.eye != now.eye || next.look != now.look || next.pivot != now.pivot)
        return false;
    const int pitch = next.pitch - now.pitch, yaw = step(now.yaw, next.yaw);
    if ((pitch == 0 && yaw == 0) || std::abs(pitch) > kMaxStep || std::abs(yaw) > kMaxStep)
        return false;
    out = {pitch, yaw, yaw != 0 && step(now.cue, next.cue) == yaw};
    return true;
}

void Orbit::advance(const CameraPose &pose, double seconds, float x, float y) {
    // Full stick turns through half a circle in 1.2 seconds. Limit the
    // elevation at both ends so the eye stays above the cushion and the
    // camera cannot flip over the ball, even after changing the zoom.
    constexpr double units = 4096.0 / 360;
    const double dt = std::clamp(seconds, 0.0, 1.0 / 30);
    const double elevation = std::atan2(-double(pose.seat[1]), -double(pose.seat[2])) *
                             (2048.0 / std::numbers::pi) - pose.pitch;
    const double up = std::min(0.0, elevation - 83 * units);
    const double down = std::max(0.0, elevation - 6 * units);
    const double next = std::clamp(pitch + y * (75 * units) * dt, up, down);
    moving = x != 0 || pitch != next;
    pitch = next;
    yaw = std::remainder(yaw + x * (150 * units) * dt, 4096.0);
}

Camera turnedCamera(const Camera &sealed, const CameraPose &pose, const CameraTurn &turn,
                    double fraction, Affine &aim, const Orbit &orbit) {
    fraction = std::clamp(fraction, 0.0, 1.0);
    const double yaw = turn.yaw * fraction, pitch = turn.pitch * fraction;
    const Vec3 seat = vec(pose.seat), pivot = vec(pose.pivot), d = vec(pose.look) - seat;
    const double flat = std::hypot(d.x, d.z), all = video::length(d);
    const double sx = d.x / flat, cx = d.z / flat, sy = d.y / all, cy = flat / all;
    const Mat3 facing{{{cx, 0, -sx}, {-sx * sy, cy, -cx * sy}, {sx * cy, sy, cx * cy}}};
    const Mat3 parent = aroundY(pose.yaw + yaw + orbit.yaw) *
                        aroundX(pose.pitch + pitch + orbit.pitch);

    Camera out = sealed;
    out.eye = parent * seat + pivot;
    out.view.r = Mat3{{{1, 0, 0}, {0, 0.625, 0}, {0, 0, 1}}} * facing * video::transpose(parent);
    out.view.t = out.view.r * out.eye * -1.0;

    aim = {};
    if (turn.cue) {
        aim.r = aroundY(yaw);
        aim.t = pivot - aim.r * pivot;
    }
    return out;
}

} // namespace billiards::native
