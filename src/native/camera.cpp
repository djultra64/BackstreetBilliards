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
constexpr std::uint32_t kPhase = 0x800E12B8;
constexpr std::uint32_t kPlayLength = 0x800E1B10;
constexpr std::uint32_t kRootTable = 0x800C7ED4;

// Farther than this in one tick is a cut to another place, not a movement.
constexpr double kCut = 128, kCutTurn = 64;
// The game's own movements also drop or swing the pivot in their first tick.
constexpr double kJump = 512, kJumpTurn = 128;
// Largest change of speed of an even movement: a 180th of its length per tick.
constexpr double kKink = 24, kKinkTurn = 16;
// How fast a jump is made up, as a critically damped spring per tick.
constexpr double kReturn = 0.25;

// The opening flight (0x800725F8) covers `step / 6000` of the rest in each of its
// 270 steps, and then jumps to the end.
constexpr int kFlightSteps = 270;

std::int32_t word(std::uint32_t a) { return std::int32_t(psx_mod_read_word(a)); }
std::int16_t half(std::uint32_t a) { return std::int16_t(psx_mod_read_half(a)); }

bool readControls(CameraPose &out) {
    out = {};
    const std::int32_t mode = word(kGameMode);
    // Trick Shot can use the sealed eye for independent inspection. Its
    // logic follows the wait, so beforeSync never supplies a turn there.
    const bool trick = mode == 10 && word(0x800E1C04) != 0;
    if ((!trick && mode != 5 && mode != 6 && mode != 11) || half(kViewMode) != 1 ||
        word(kView + 0x18) != 0 || std::uint32_t(word(kView + 0x1C)) != kParent ||
        word(kParent + 0x48) != 0 || half(kRoll) != 0)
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
    out.move = word(kCameraMove);
    out.phase = word(kPhase);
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

// 0x80073224 backs the eye away from the aiming seat and shortens the lens near the
// table. Its root and cosine tables move in steps of up to 16 units.
Vec3 seatOf(Vec3 eye, double &lens) {
    const double reach = std::sqrt(double(0x3E6890)) - std::hypot(eye.y, eye.z);
    lens = std::min(900.0, 900.0 - reach / 8);
    const double y = -300 - eye.y, z = -2000 - eye.z, away = std::hypot(y, z);
    if (away < 1e-9)
        return eye;
    const double along = reach * z / away, across = std::abs(reach * y / away);
    const double side = eye.z < -1999 || eye.y < -299 ? 1 : -1;
    return {eye.x, eye.y - side * across, eye.z + side * along};
}

// Share of the opening flight that is left at each step. The game stops about 0.5 %
// short of the end; spread that over the whole flight.
double flightLeft(int move) {
    static const auto left = [] {
        std::array<double, kFlightSteps + 1> out;
        out[0] = 1;
        for (int i = 1; i <= kFlightSteps; ++i)
            out[std::size_t(i)] = out[std::size_t(i - 1)] * (1 - i / 6000.0);
        return out;
    }();
    const double end = left[kFlightSteps];
    return move > 0 ? (left[std::size_t(std::min(move - 1, kFlightSteps))] - end) / (1 - end) : 0;
}

} // namespace

CameraView between(const CameraView &a, const CameraView &b, double t) {
    return {video::between(a.eye, b.eye, t), video::between(a.look, b.look, t),
            video::between(a.pivot, b.pivot, t), a.pitch + (b.pitch - a.pitch) * t,
            a.yaw + video::turnBetween(a.yaw, b.yaw) * t};
}

bool captureCamera(const Camera &sealed, CameraPose &out) {
    return readControls(out) && isSealed(out, sealed.view);
}

bool captureNextCamera(CameraPose &out) { return readControls(out) && word(kKeepInView) == 0; }

CameraPath::Axes CameraPath::axes(const CameraPose &p) {
    return {double(p.eye[0]),   double(p.eye[1]),   double(p.eye[2]),   double(p.look[0]),
            double(p.look[1]),  double(p.look[2]),  double(p.pivot[0]), double(p.pivot[1]),
            double(p.pivot[2]), double(p.pitch),    double(p.yaw)};
}

CameraView CameraPath::view(const Axes &a) {
    return {{a[0], a[1], a[2]}, {a[3], a[4], a[5]}, {a[6], a[7], a[8]}, a[9], a[10]};
}

double CameraPath::apart(std::size_t axis, double from, double to) {
    return axis == 10 ? video::turnBetween(from, to) : to - from;
}

CameraView CameraPath::flight(int move) const {
    const int length = word(kPlayLength);
    const Axes end{0, -1000, -3270, 0, 0, 1000, double(length * 3 / 4 - length / 2 - 400),
                   0, 0,     0,     3072};
    const double left = flightLeft(move) / flightLeft(first_);
    Axes out;
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] = end[i] + (start_[i] - end[i]) * left; // one whole turn: never the short way
    return view(out);
}

CameraView CameraPath::seal(const CameraPose &pose) {
    const Axes now = axes(pose), before = axes(pose_);
    bool cut = !valid_ || !ahead_;
    for (std::size_t i = 0; i < now.size(); ++i)
        cut |= std::abs(apart(i, before[i], now[i])) > (i < 9 ? kJump : kJumpTurn);
    if (cut) {
        step_ = offset_ = speed_ = {};
        jumped_ = {};
    }
    ahead_ = false;
    if (pose.phase != 0 || pose.move <= 0 || pose.move > kFlightSteps)
        first_ = 0;
    else if (first_ == 0 || pose.move < pose_.move) {
        first_ = pose.move;
        start_ = now;
    }
    pose_ = pose;
    valid_ = true;
    if (first_ != 0)
        return drawn_ = flight(pose.move);
    Axes out = now;
    for (std::size_t i = 0; i < out.size(); ++i)
        out[i] += offset_[i];
    return drawn_ = view(out);
}

Step CameraPath::advance(const CameraPose &next, CameraView &out) {
    if (!valid_)
        return Step::Cut;
    if (first_ != 0) {
        // A skipped flight is a cut.
        if (next.phase != 0 || (next.move <= pose_.move && pose_.move != kFlightSteps))
            return Step::Cut;
        ahead_ = true;
        out = flight(next.move);
        return Step::Moves;
    }
    const Axes from = axes(pose_), to = axes(next);
    const bool moving = pose_.move != 0 || next.move != 0;
    const bool ended = pose_.move != 0 && next.move == 0;
    Axes jump;
    for (std::size_t i = 0; i < to.size(); ++i) {
        jump[i] = apart(i, from[i], to[i]);
        const double limit = i < 9 ? (moving ? kJump : kCut) : (moving ? kJumpTurn : kCutTurn);
        if (std::abs(jump[i]) > limit)
            return Step::Cut;
    }
    ahead_ = true;
    bool moves = false;
    Axes drawn = to;
    for (std::size_t i = 0; i < to.size(); ++i) {
        const double before = offset_[i];
        if (ended) { // arrives with a jump: carry on from the last speed instead
            const double most = kReturn * jump[i]; // what still stops without swinging back
            offset_[i] -= jump[i];
            speed_[i] += std::clamp(step_[i], std::min(0.0, most), std::max(0.0, most));
        }
        // Alone it is a jump. Twice in a row it is the new speed.
        jumped_[i] = moving && !ended && !jumped_[i] &&
                     std::abs(jump[i] - step_[i]) > (i < 9 ? kKink : kKinkTurn);
        if (jumped_[i])
            offset_[i] += step_[i] - jump[i];
        else
            step_[i] = ended ? 0 : jump[i];
        const double pull = speed_[i] + kReturn * offset_[i];
        const double fade = std::exp(-kReturn);
        offset_[i] = (offset_[i] + pull) * fade;
        speed_[i] = (speed_[i] - kReturn * pull) * fade;
        if (std::abs(offset_[i]) < 0.01 && std::abs(speed_[i]) < 0.01)
            offset_[i] = speed_[i] = 0;
        drawn[i] += offset_[i];
        moves |= jump[i] + offset_[i] - before != 0;
    }
    out = view(drawn);
    return moves ? Step::Moves : Step::Rest;
}

void Orbit::advance(const CameraView &view, double seconds, float x, float y) {
    // Full stick turns through half a circle in 1.2 seconds. Limit the
    // elevation at both ends so the eye stays above the cushion and the
    // camera cannot flip over the ball, even after changing the zoom.
    constexpr double units = 4096.0 / 360;
    const double dt = std::clamp(seconds, 0.0, 1.0 / 30);
    double lens = 0;
    const Vec3 seat = seatOf(view.eye, lens);
    const double elevation =
        std::atan2(-seat.y, -seat.z) * (2048.0 / std::numbers::pi) - view.pitch;
    const double up = std::min(0.0, elevation - 83 * units);
    const double down = std::max(0.0, elevation - 6 * units);
    const double next = std::clamp(pitch + y * (75 * units) * dt, up, down);
    moving = x != 0 || pitch != next;
    pitch = next;
    yaw = std::remainder(yaw + x * (150 * units) * dt, 4096.0);
}

Camera turnedCamera(const Camera &sealed, const CameraView &view, const Orbit &orbit) {
    Camera out = sealed;
    const Vec3 seat = seatOf(view.eye, out.projection.h), d = view.look - seat;
    const double flat = std::hypot(d.x, d.z), all = video::length(d);
    const double sx = d.x / flat, cx = d.z / flat, sy = d.y / all, cy = flat / all;
    const Mat3 facing{{{cx, 0, -sx}, {-sx * sy, cy, -cx * sy}, {sx * cy, sy, cx * cy}}};
    const Mat3 parent =
        video::aroundY(view.yaw + orbit.yaw) * video::aroundX(view.pitch + orbit.pitch);
    out.eye = parent * seat + view.pivot;
    out.view.r = Mat3{{{1, 0, 0}, {0, 0.625, 0}, {0, 0, 1}}} * facing * video::transpose(parent);
    out.view.t = out.view.r * out.eye * -1.0;
    return out;
}

} // namespace billiards::native
