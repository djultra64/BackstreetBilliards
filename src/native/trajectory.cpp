// Native ball trajectory sampling for Backstreet Billiards, by djultra64.
#include "trajectory.hpp"

#include "cpu_state.h"
#include "mod_plugins.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstdio>

namespace billiards::native {
namespace {

using PhysicsVector = std::array<std::int32_t, 3>;
using Ball = TrajectoryFrame::Ball;
constexpr auto kMaxBalls = TrajectoryFrame::maxBalls;
constexpr std::int32_t kUnit = 4096;
constexpr unsigned kMaxRows = 781; // 80046DA8 stops shot generation at this count
using BallMask = std::uint32_t;

constexpr std::uint32_t kStartStep = 0x8006F39C;
constexpr std::uint32_t kBeforeRails = 0x80046BD0;
constexpr std::uint32_t kBeforePairs = 0x80046C4C;
constexpr std::uint32_t kCommitPair = 0x80044E64;
constexpr std::uint32_t kFinishStep = 0x8006F3A4;
constexpr std::uint32_t kFinishShot = 0x8006F3C0;

constexpr std::uint32_t kBallCount = 0x800E1C4C;
constexpr std::uint32_t kRowsWritten = 0x800E1B04;
constexpr std::uint32_t kShownRow = 0x800E1DC0;
constexpr std::uint32_t kPlaybackRow = 0x800E1A70;
constexpr std::uint32_t kRowData = 0x80119E88;
constexpr std::uint32_t kRowBallSize = 22;
constexpr std::uint32_t kRowSize = kMaxBalls * kRowBallSize;

constexpr std::uint32_t kPhysics = 0x8017D328, kPhysicsStride = 0x1C8;
constexpr std::uint32_t kDrawPosition = 0x8017A888, kDrawStride = 0xD0;
constexpr std::uint32_t kPositionOffset = 0x88, kCandidateOffset = 0x94;
constexpr unsigned kOnTable = 1, kMoving = 2;

struct PhysicsBall {
    PhysicsVector position{}, delta{}, candidate{};
    std::uint32_t flags = 0;
    std::uint32_t rail = 0, railTime = kUnit;
    bool landing = false;
};

struct PairContact {
    std::uint32_t time = kUnit;
    bool seen = false, repeated = false;
    PhysicsVector position{}, delta{}, point{};
};

enum class Stage { Idle, Start, Rails, Pairs };

struct StepCapture {
    std::array<PhysicsBall, kMaxBalls> initial{}, free{}, beforePairs{};
    std::array<PairContact, kMaxBalls> contacts{};
    std::array<BallMask, kMaxBalls> peers{};
    unsigned row = 0, count = 0;
    Stage stage = Stage::Idle;
    bool unknownContact = false;
};

struct ShotStep {
    std::array<Ball, kMaxBalls> balls{};
    std::array<BallMask, kMaxBalls> peers{};
};

// Only the emulation thread accesses the cache. No pointers into it are sent
// to the renderer. Entry n describes the step that produced guest row n.
std::array<ShotStep, kMaxRows> shot{};
StepCapture pending{};
unsigned rowsCaptured = 0, shotRows = 0, shotBalls = 0;
bool hooksRegistered = false;

using Counter = std::atomic<unsigned>;

struct Diagnostics {
    Counter begin{}, rails{}, pairs{}, contact{}, end{}, done{}, registerFailures{};
    Counter interrupted{}, shotReady{}, shotRejected{}, stepOrder{};
    Counter ballSteps{}, ballRejected{}, banks{}, bankRejected{}, pairRejected{};
    Counter drawReady{}, drawNoShot{}, drawCursor{}, drawEmpty{}, drawCenter{};
    Counter drawnBalls{}, heldBalls{}, samples{}, rolls{};
};

Diagnostics diagnostics;

void count(Counter &counter) { counter.fetch_add(1, std::memory_order_relaxed); }

bool reject(Counter &counter) {
    count(counter);
    return false;
}

void resetShotCache() {
    pending.stage = Stage::Idle;
    rowsCaptured = shotRows = shotBalls = 0;
}

std::uint32_t word(std::uint32_t address) { return psx_mod_read_word(address); }
std::int32_t signedWord(std::uint32_t address) { return static_cast<std::int32_t>(word(address)); }

PhysicsVector vectorAt(std::uint32_t address) {
    return {signedWord(address), signedWord(address + 4), signedWord(address + 8)};
}

PhysicsBall readPhysics(unsigned ball) {
    const auto base = kPhysics + ball * kPhysicsStride;
    return {vectorAt(base + kPositionOffset),
            {signedWord(base + 0x78), signedWord(base + 0x7C), signedWord(base + 0x6C)},
            vectorAt(base + kCandidateOffset), word(base), word(base + 0xD0), word(base + 0xD4),
            word(base + 0xD8) != 0};
}

bool supportedMatch() {
    const auto mode = word(0x800E1BD8);
    // The demonstration and gameplay loops feed the same shot generator.
    // In the trick editor, phase 8 can also mean an idle table.
    const bool playing = mode == 5 || mode == 6 || mode == 11 ||
                         ((mode == 9 || mode == 10) && word(0x800E1C04) != 0);
    return playing && word(0x800E1A64) == 0;
}

bool grounded(const PhysicsBall &ball) {
    return (ball.flags & ~(kOnTable | kMoving)) == 0 && ball.position[2] == 0;
}

// Sign and magnitude multiplication at 80044BC4..80044E44. The product
// truncates toward zero before being added to the Q12 position.
std::int64_t coordinateAt(const Ball &ball, unsigned axis, unsigned time) {
    return ball.start[axis] + std::int64_t(ball.step[axis]) * time / kUnit;
}

bool matchesPosition(const Ball &ball, const PhysicsVector &reference, unsigned time) {
    for (unsigned axis = 0; axis < reference.size(); ++axis)
        if (coordinateAt(ball, axis, time) != reference[axis])
            return false;
    return true;
}

void beginStep(CPUState *, std::uint32_t) {
    count(diagnostics.begin);
    pending.stage = Stage::Idle;
    const auto row = word(kRowsWritten);
    if (row == 0)
        resetShotCache();
    if (!supportedMatch() || row != rowsCaptured || row >= shot.size())
        return;

    const auto balls = word(kBallCount);
    if (balls == 0 || balls > kMaxBalls || (row != 0 && balls != shotBalls))
        return;
    shotBalls = balls;
    pending = {};
    pending.row = row;
    pending.count = balls;
    for (unsigned ball = 0; ball < balls; ++ball)
        pending.initial[ball] = readPhysics(ball);
    pending.stage = Stage::Start;
}

void beforeRails(CPUState *, std::uint32_t) {
    count(diagnostics.rails);
    if (pending.stage != Stage::Start)
        return;
    for (unsigned ball = 0; ball < pending.count; ++ball)
        pending.free[ball] = readPhysics(ball);
    pending.stage = Stage::Rails;
}

void beforePairs(CPUState *, std::uint32_t) {
    count(diagnostics.pairs);
    if (pending.stage != Stage::Rails)
        return;
    for (unsigned ball = 0; ball < pending.count; ++ball)
        pending.beforePairs[ball] = readPhysics(ball);
    pending.stage = Stage::Pairs;
}

void commitPair(CPUState *cpu, std::uint32_t) {
    count(diagnostics.contact);
    if (pending.stage != Stage::Pairs)
        return;
    const unsigned ball = cpu->gpr[17]; // s1 at the stores of logical X/Y/elevation
    if (ball >= pending.count || cpu->gpr[18] != kPhysics + ball * kPhysicsStride) {
        pending.unknownContact = true;
        return;
    }
    const auto base = kPhysics + ball * kPhysicsStride;
    const auto other = word(base + 0x124);
    if (other >= pending.count || other == ball) {
        pending.unknownContact = true;
        return;
    }
    pending.peers[ball] |= BallMask{1} << other;
    pending.peers[other] |= BallMask{1} << ball;

    auto &contact = pending.contacts[ball];
    contact.repeated = contact.seen;
    contact.seen = true;
    contact.time = word(base + 0x12C);
    contact.position = vectorAt(base + kPositionOffset);
    // The resolver moved these deltas aside before zeroing the live fields.
    contact.delta = vectorAt(base + 0x14);
    contact.point = vectorAt(base + kCandidateOffset);
}

// The axis-aligned cushion branches (e.g. 8003CB58..8003CD94) put the
// recorded center on the plane and step the tangent using truncated Q12 time.
// The separately recorded railTime is distance/speed, used to order contacts.
bool straightRailTime(Ball &ball, const PhysicsVector &point) {
    const auto profile = word(0x800E1D48);
    constexpr std::array<std::uint32_t, 3> tables{0x800C1F48, 0x800C21B0, 0x800C2290};
    if (profile >= tables.size())
        return false;
    const unsigned segments = profile == 0 ? 22 : 4;
    bool matched = false;
    for (unsigned i = 0; i < segments; ++i) {
        const auto entry = tables[profile] + i * 28;
        const std::array<std::int32_t, 2> from{signedWord(entry + 4), signedWord(entry + 8)};
        const std::array<std::int32_t, 2> to{signedWord(entry + 12), signedWord(entry + 16)};
        const unsigned normal = from[0] == to[0] ? 0 : 1;
        const unsigned tangent = 1 - normal;
        if (from[normal] != to[normal] || point[normal] != from[normal])
            continue;
        const auto low = std::min(from[tangent], to[tangent]);
        const auto high = std::max(from[tangent], to[tangent]);
        if (point[tangent] <= low || point[tangent] >= high)
            continue; // endpoints can also belong to a jaw

        const auto delta = ball.step[normal];
        const auto direction = word(entry + 24);
        if (delta == 0 || direction != normal * 1024u + (delta < 0 ? 2048u : 0u))
            continue;
        const auto normalDistance = std::int64_t(point[normal]) - ball.start[normal];
        const double time = static_cast<double>(normalDistance) / delta;
        if (time < 0.0 || time >= 1.0)
            continue;
        const auto q12 = static_cast<unsigned>(normalDistance * kUnit / delta);
        const double crossing = ball.start[tangent] + ball.step[tangent] * time;
        if (crossing <= low || crossing >= high || coordinateAt(ball, tangent, q12) != point[tangent])
            continue;
        if (matched)
            return false;
        matched = true;
        ball.stop = time;
    }
    return matched;
}

bool verifyBall(unsigned index, Ball &out) {
    const auto &initial = pending.initial[index];
    const auto &free = pending.free[index];
    const auto &afterRails = pending.beforePairs[index];
    const auto &contact = pending.contacts[index];
    const auto end = readPhysics(index);
    const auto base = kPhysics + index * kPhysicsStride;

    if (!grounded(initial) || !grounded(free) || !grounded(afterRails) || !grounded(end) ||
        ((initial.flags ^ end.flags) & kOnTable) || word(base + 0x28) != 0 ||
        initial.position != free.position || free.position != afterRails.position ||
        free.flags != afterRails.flags || free.rail != 0 || free.landing || afterRails.landing ||
        end.landing || contact.repeated)
        return false;

    out.start = free.position;
    out.finish = end.position;
    if (free.flags & kMoving) {
        out.step = free.delta;
        if (out.step[2] != 0 || free.delta != afterRails.delta ||
            !matchesPosition(out, free.candidate, kUnit))
            return false;
    }

    if (afterRails.rail != 0) {
        if (afterRails.rail != 1 || pending.peers[index] != 0 || afterRails.railTime >= kUnit ||
            afterRails.candidate != end.position)
            return reject(diagnostics.bankRejected);
        if (!straightRailTime(out, end.position)) {
            if (!matchesPosition(out, end.position, afterRails.railTime))
                return reject(diagnostics.bankRejected);
            out.stop = afterRails.railTime / double(kUnit);
        }
        count(diagnostics.banks);
    } else if (end.rail != 0 || free.candidate != afterRails.candidate) {
        return reject(diagnostics.bankRejected);
    } else if (contact.seen) {
        if (contact.time >= kUnit || contact.position != out.start || contact.delta != out.step ||
            !matchesPosition(out, contact.point, contact.time) ||
            contact.point != end.position)
            return reject(diagnostics.pairRejected);
        out.stop = contact.time / double(kUnit);
    } else if (!matchesPosition(out, end.position, kUnit)) {
        return false;
    }

    out.canRoll = afterRails.rail == 0 && pending.peers[index] == 0 && (free.flags & kMoving) != 0;
    return true;
}

void finishStep(CPUState *, std::uint32_t) {
    count(diagnostics.end);
    const auto row = word(kRowsWritten);
    if (pending.stage != Stage::Pairs || row != pending.row) {
        count(diagnostics.stepOrder);
        pending.stage = Stage::Idle;
        return;
    }
    auto &step = shot[row];
    step = {};
    step.peers = pending.peers;
    if (pending.unknownContact)
        count(diagnostics.pairRejected);
    for (unsigned ball = 0; ball < pending.count; ++ball) {
        auto &motion = step.balls[ball];
        motion.valid = !pending.unknownContact && verifyBall(ball, motion);
        if (!motion.valid)
            count(diagnostics.ballRejected);
    }
    diagnostics.ballSteps.fetch_add(pending.count, std::memory_order_relaxed);
    pending.stage = Stage::Idle;
    ++rowsCaptured;
}

void finishShot(CPUState *, std::uint32_t) {
    count(diagnostics.done);
    const auto rows = word(kRowsWritten);
    if (rows != rowsCaptured) {
        count(diagnostics.shotRejected);
        shotRows = 0;
        return;
    }
    shotRows = rows;
    count(diagnostics.shotReady);
}

TrajectoryPosition nativePosition(const TrajectoryFrame &frame, const PhysicsVector &point) {
    const auto x = std::int64_t(point[0]) / kUnit;
    const auto z = std::int64_t(point[1]) / kUnit;
    return {
        double(x * frame.worldWidth / frame.tableWidth - frame.worldWidth / 2),
        double(frame.centerHeight),
        double(frame.worldDepth - z * frame.worldDepth / frame.tableDepth - frame.worldDepth / 2),
    };
}

TrajectoryPosition continuousPosition(const TrajectoryFrame &frame, double xQ12, double zQ12) {
    return {
        (xQ12 / kUnit) * frame.worldWidth / frame.tableWidth - frame.worldWidth / 2,
        double(frame.centerHeight),
        frame.worldDepth - (zQ12 / kUnit) * frame.worldDepth / frame.tableDepth - frame.worldDepth / 2,
    };
}

bool matchesDisplayed(const TrajectoryFrame &frame, unsigned index,
                      const PhysicsVector &draw, std::uint32_t stored) {
    const auto center = nativePosition(frame, frame.balls[index].start);
    const std::array<double, 3> model{center.x, center.y, center.z};
    for (unsigned axis = 0; axis < draw.size(); ++axis) {
        const auto recorded = static_cast<std::int16_t>(psx_mod_read_half(stored + axis * 2));
        if (model[axis] != draw[axis] || recorded != draw[axis])
            return false;
    }
    return true;
}

bool approachesHeldBall(const TrajectoryFrame &frame, const Ball &ball, const PhysicsVector &draw,
                        const PhysicsVector &held) {
    if (ball.start == ball.finish)
        return false;
    // Check the physical segment, including a contact's exact endpoint. An
    // existing overlap from draw quantization may remain steady or separate.
    const auto start = continuousPosition(frame, ball.start[0], ball.start[1]);
    const auto end = continuousPosition(frame, ball.finish[0], ball.finish[1]);
    const double vx = end.x - start.x, vz = end.z - start.z;
    const double dx = held[0] - start.x, dz = held[2] - start.z;
    const double towards = dx * vx + dz * vz;
    if (towards <= 0.0)
        return false;
    const double t = std::min(towards / (vx * vx + vz * vz), 1.0);
    const double x = dx - vx * t, z = dz - vz * t;
    const double y = double(held[1]) - draw[1];
    const double diameter = 2.0 * frame.centerHeight;
    return x * x + y * y + z * z < diameter * diameter;
}

BallMask holdUnverified(TrajectoryFrame &frame, const ShotStep &step, BallMask visible,
                        const std::array<PhysicsVector, kMaxBalls> &draw) {
    BallMask held = 0;
    for (unsigned i = 0; i < frame.count; ++i)
        if (!frame.balls[i].valid)
            held |= BallMask{1} << i;
    BallMask previous;
    do {
        previous = held;
        for (unsigned i = 0; i < frame.count; ++i) {
            auto &ball = frame.balls[i];
            if (!ball.valid)
                continue;
            bool hold = (step.peers[i] & held) != 0;
            if (visible & (BallMask{1} << i)) {
                for (BallMask nearby = held & visible; nearby != 0 && !hold; nearby &= nearby - 1)
                    hold = approachesHeldBall(frame, ball, draw[i], draw[std::countr_zero(nearby)]);
            }
            if (hold) {
                ball.valid = false;
                held |= BallMask{1} << i;
            }
        }
    } while (previous != held);
    return held;
}

} // namespace

void registerTrajectoryHooks(const char *plugin) {
    const struct {
        std::uint32_t site, instruction;
        void (*callback)(CPUState *, std::uint32_t);
    } hooks[] = {
        {kStartStep,   0x0C011C9A, beginStep},
        {kBeforeRails, 0x3C028018, beforeRails},
        {kBeforePairs, 0x0C01127D, beforePairs},
        {kCommitPair,  0xAE470088, commitPair},
        {kFinishStep,  0x0C01BC17, finishStep},
        {kFinishShot,  0x3C03800E, finishShot},
    };

    hooksRegistered = true;
    for (const auto &hook : hooks) {
        if (!psx_mod_register_instruction_plugin(plugin, hook.site, hook.instruction, hook.callback)) {
            count(diagnostics.registerFailures);
            std::fprintf(stderr, "ball trajectory: could not register hook at %08x\n",
                         static_cast<unsigned>(hook.site));
            hooksRegistered = false;
        }
    }
}

void resetTrajectory() {
    if (shotRows == 0 && (rowsCaptured != 0 || pending.stage != Stage::Idle))
        count(diagnostics.interrupted);
    resetShotCache();
}

bool captureTrajectory(TrajectoryFrame &out) {
    out = {};
    if (!hooksRegistered || word(0x800E12B8) != 8 || !supportedMatch() ||
        word(0x800E1D60) != 0 || word(0x800E1C40) != 0 || word(0x800E1CFC) != 0)
        return false;
    if (shotRows < 2 || word(kRowsWritten) != shotRows || word(kBallCount) != shotBalls)
        return reject(diagnostics.drawNoShot);
    const auto row = word(kShownRow);
    if (row >= shotRows - 1 || word(kPlaybackRow) != row + 1)
        return reject(diagnostics.drawCursor);

    TrajectoryFrame frame;
    frame.count = shotBalls;
    frame.worldWidth = signedWord(0x800E1B10);
    frame.worldDepth = signedWord(0x800E1AFC);
    frame.centerHeight = static_cast<std::int16_t>(psx_mod_read_half(0x800E1AB8));
    frame.tableWidth = signedWord(0x800E1B0C) / kUnit;
    frame.tableDepth = signedWord(0x800E1AF4) / kUnit;
    if (frame.worldWidth <= 0 || frame.worldWidth > 32767 ||
        frame.worldDepth <= 0 || frame.worldDepth > 32767 ||
        frame.tableWidth <= 0 || frame.tableDepth <= 0 || frame.centerHeight <= 0)
        return false;

    const auto &step = shot[row + 1];
    frame.balls = step.balls;
    std::array<PhysicsVector, kMaxBalls> draw{};
    BallMask visible = 0;
    for (unsigned ball = 0; ball < frame.count; ++ball) {
        const auto stored = kRowData + row * kRowSize + ball * kRowBallSize;
        // The ball sorter checks flags at the advanced playback cursor. Its
        // transforms still use the centers just applied from the shown row.
        if (psx_mod_read_half(stored + kRowSize + 10) != 0)
            visible |= BallMask{1} << ball;
        draw[ball] = vectorAt(kDrawPosition + ball * kDrawStride);
        auto &motion = frame.balls[ball];
        if (motion.valid && !matchesDisplayed(frame, ball, draw[ball], stored)) {
            count(diagnostics.drawCenter);
            motion.valid = false;
        }
        if (motion.canRoll) {
            motion.rollDirection = psx_mod_read_half(stored + kRowSize + 6);
            motion.rollAmount = psx_mod_read_half(stored + kRowSize + 8);
            motion.canRoll = motion.rollDirection < kUnit && motion.rollAmount < kUnit;
        }
    }
    const auto held = holdUnverified(frame, step, visible, draw);
    diagnostics.drawnBalls.fetch_add(std::popcount(visible), std::memory_order_relaxed);
    diagnostics.heldBalls.fetch_add(std::popcount(held & visible), std::memory_order_relaxed);
    if ((visible & ~held) == 0)
        return reject(diagnostics.drawEmpty);
    out = frame;
    count(diagnostics.drawReady);
    return true;
}

int trajectoryStatus(char *out, int max) {
    if (!out || max <= 0)
        return 0;

    const auto get = [](const Counter &counter) { return counter.load(std::memory_order_relaxed); };
    return std::snprintf(out, static_cast<std::size_t>(max),
        "hooks(begin/rails/pairs/contact/end/done)=%u/%u/%u/%u/%u/%u register_fail=%u "
        "shots(ok/incomplete/reset)=%u/%u/%u step_order=%u "
        "ball_steps(rejected/total)=%u/%u bank(ok/rejected)=%u/%u pair_rejected=%u "
        "capture(ok/no_shot/cursor/empty)=%u/%u/%u/%u centers_rejected=%u "
        "visible_balls(held/total)=%u/%u samples(pos/roll)=%u/%u",
        get(diagnostics.begin), get(diagnostics.rails), get(diagnostics.pairs),
        get(diagnostics.contact), get(diagnostics.end), get(diagnostics.done),
        get(diagnostics.registerFailures), get(diagnostics.shotReady), get(diagnostics.shotRejected),
        get(diagnostics.interrupted), get(diagnostics.stepOrder), get(diagnostics.ballRejected),
        get(diagnostics.ballSteps), get(diagnostics.banks), get(diagnostics.bankRejected),
        get(diagnostics.pairRejected), get(diagnostics.drawReady), get(diagnostics.drawNoShot),
        get(diagnostics.drawCursor), get(diagnostics.drawEmpty), get(diagnostics.drawCenter),
        get(diagnostics.heldBalls), get(diagnostics.drawnBalls), get(diagnostics.samples),
        get(diagnostics.rolls));
}

bool sampleTrajectory(const TrajectoryFrame &frame, unsigned index, double fraction,
                      TrajectoryPosition &out) {
    if (index >= frame.count || index >= kMaxBalls || !(fraction >= 0.0 && fraction <= 1.0))
        return false;

    const auto &ball = frame.balls[index];
    if (!ball.valid)
        return false;
    if (fraction == 1.0) {
        out = nativePosition(frame, ball.finish);
    } else if (fraction == 0.0 || ball.start == ball.finish) {
        out = nativePosition(frame, ball.start);
    } else if (fraction >= ball.stop) {
        out = continuousPosition(frame, ball.finish[0], ball.finish[1]);
    } else {
        out = continuousPosition(frame, ball.start[0] + ball.step[0] * fraction,
                                 ball.start[1] + ball.step[1] * fraction);
    }
    count(diagnostics.samples);
    return true;
}

bool sampleTrajectoryRoll(const TrajectoryFrame &frame, unsigned index, double fraction,
                          TrajectoryRoll &out) {
    if (index >= frame.count || index >= kMaxBalls || !(fraction > 0.0 && fraction < 1.0))
        return false;
    const auto &ball = frame.balls[index];
    if (!ball.valid || !ball.canRoll)
        return false;

    constexpr double kRadiansPerUnit = 6.2831853071795864769 / kUnit;
    const double direction = ball.rollDirection * kRadiansPerUnit;
    // At 8006F634 the player subtracts the recorded roll amount, then
    // 80063384 applies Ry(direction) * Rx(roll) * Ry(-direction).
    out = {{std::cos(direction), 0.0, -std::sin(direction)},
           -ball.rollAmount * kRadiansPerUnit * fraction};
    count(diagnostics.rolls);
    return true;
}

} // namespace billiards::native
