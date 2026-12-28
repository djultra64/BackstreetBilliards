// High-refresh presentation for Backstreet Billiards, by djultra64.
// Pairs completed scenes and redraws the table for the moments between them.
#include "high_refresh_scene.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace billiards::video {
namespace {

// Larger changes within one scene are cuts, not motion. World units are about
// 0.76 mm; the fastest break moves a ball some 220 units per scene.
constexpr double kCutDistance = 600.0;
constexpr double kCutAngle = 0.35; // radians

constexpr int kTargetWidth = 1024, kTargetHeight = 512;

Vec3 apply(const Affine &a, Vec3 v) { return a.r * v + a.t; }

bool cameraEye(const Affine &camera, Vec3 &eye) {
    Mat3 inverse;
    if (!invert(camera.r, inverse))
        return false;
    eye = inverse * camera.t * -1.0;
    return true;
}

// The camera matrix scales its rows to the pixel shape, so it is turned as its
// transpose, where that scale is separable from the rotation.
bool cameraRotation(const Affine &camera, Mat3 &out) {
    return rotationPart(transpose(camera.r), out);
}

Projection lerp(const Projection &a, const Projection &b, double p) {
    return {video::lerp(a.h, b.h, p), video::lerp(a.ofx, b.ofx, p), video::lerp(a.ofy, b.ofy, p)};
}

struct ScreenPoint {
    double x, y, q;
};

void setVertex(PsxPresentationDrawVertex &out, double x, double y, double q, const Corner &corner) {
    out.x = x;
    out.y = y;
    out.reciprocal_z = q;
    out.uv[0] = corner.u;
    out.uv[1] = corner.v;
    for (int i = 0; i < 3; ++i)
        out.color[i] = corner.color[i];
    out.color[3] = 1.0f;
}

} // namespace

Frame *Presenter::acquire() {
    for (Frame &frame : frames_)
        if (frame.state.load(std::memory_order_acquire) == FrameState::Free) {
            frame.owner = this;
            frame.state.store(FrameState::Building, std::memory_order_relaxed);
            return &frame;
        }
    status.dropped.fetch_add(1, std::memory_order_relaxed);
    return nullptr;
}

void Presenter::discard(Frame *frame) {
    frame->state.store(FrameState::Free, std::memory_order_release);
}

// Must run before the game's draw starts: the copy then holds the textures this
// scene uses, and the present of the scene still on screen comes after it.
void Presenter::submit(Frame *frame) {
    frame->state.store(FrameState::Queued, std::memory_order_release);
    if (!psx_presentation_gpu_snapshot_async(onSnapshot, frame)) {
        discard(frame);
        status.dropped.fetch_add(1, std::memory_order_relaxed);
    }
}

void Presenter::onSnapshot(void *user, std::uint64_t version) {
    Frame *frame = static_cast<Frame *>(user);
    frame->texture = version;
    if (version) {
        frame->owner->publish(frame);
        return;
    }
    frame->owner->status.uncopied.fetch_add(1, std::memory_order_relaxed);
    frame->owner->discard(frame);
}

void Presenter::publish(Frame *frame) {
    frame->state.store(FrameState::Live, std::memory_order_relaxed);
    if (liveCount_ == kLive)
        retireOldest();
    live_[liveCount_++] = frame;
    fresh_ = true;
}

void Presenter::retireOldest() {
    Frame *frame = live_[0];
    if (frame == from_)
        from_ = to_ = nullptr;
    psx_presentation_gpu_release(frame->texture);
    std::move(live_ + 1, live_ + liveCount_, live_);
    live_[--liveCount_] = nullptr;
    discard(frame);
}

void Presenter::clear() {
    from_ = to_ = nullptr;
    while (liveCount_)
        retireOldest();
    fresh_ = false;
    for (Frame &frame : frames_)
        discard(&frame);
}

// Runs as a native image is shown. That image is never replaced; this only
// decides which two scenes the next in-betweens lie between.
void Presenter::provide(int x, int y, int width, int height) {
    from_ = to_ = nullptr;
    status.presents.fetch_add(1, std::memory_order_relaxed);
    if (!fresh_ || liveCount_ < 2) { // the game missed a VBlank: hold its picture
        status.late.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    fresh_ = false;
    from_ = live_[liveCount_ - 2];
    to_ = live_[liveCount_ - 1];
    std::atomic<std::uint64_t> *lost = nullptr;
    if (from_->sequence + 1 != to_->sequence)
        lost = &status.gaps;
    else if (!showsPair(x, y, width, height))
        lost = &status.mismatched;
    else if (!matchPair())
        lost = &status.cuts;
    if (lost) {
        from_ = to_ = nullptr;
        lost->fetch_add(1, std::memory_order_relaxed);
        return;
    }
    while (live_[0] != from_)
        retireOldest();
    status.pairs.fetch_add(1, std::memory_order_relaxed);
}

bool Presenter::showsPair(int x, int y, int width, int height) {
    if (x != from_->originX || y != from_->originY || height > to_->height ||
        !psx_presentation_wide_compatible(&from_->wide, &to_->wide))
        return false;
    wide_ = to_->wide.active && width == to_->wide.width;
    // The game's own size with a wide layout means the wide view is suspended.
    if (!wide_ && (to_->wide.active || width != to_->width))
        return false;
    displayX_ = x;
    displayY_ = y;
    return true;
}

bool Presenter::matchPair() {
    Mat3 before, after;
    Vec3 eyeBefore, eyeAfter;
    if (!cameraRotation(from_->camera, before) || !cameraRotation(to_->camera, after) ||
        !cameraEye(from_->camera, eyeBefore) || !cameraEye(to_->camera, eyeAfter) ||
        rotationAngle(before, after) > kCutAngle || length(eyeAfter - eyeBefore) > kCutDistance)
        return false;

    std::uint32_t moving = 0;
    matches_.assign(to_->objects.size(), -1);
    for (std::size_t i = 0; i < to_->objects.size(); ++i) {
        const ObjectPose &b = to_->objects[i];
        const auto key = std::lower_bound(from_->keys.begin(), from_->keys.end(),
                                          std::make_pair(b.key, std::uint16_t(0)));
        if (key == from_->keys.end() || key->first != b.key)
            continue; // new in this scene: it moves with the camera only
        const ObjectPose &a = from_->objects[key->second];
        if (a.kind != b.kind || a.ownPoints != b.ownPoints)
            continue;
        double jump = length(b.world.t - a.world.t);
        if (b.ownPoints && b.kind == PoseKind::Rigid) {
            jump = 0;
            for (int k = 0; k < 4; ++k)
                jump = std::max(jump,
                                length(apply(b.world, b.points[k]) - apply(a.world, a.points[k])));
        }
        if (jump > kCutDistance)
            continue;
        matches_[i] = key->second;
        moving += jump > 1.0;
    }
    status.moving.store(moving, std::memory_order_relaxed);
    return true;
}

void Presenter::evaluate(double p) {
    Affine camera;
    camera.r = transpose(
        interpolate(transpose(from_->camera.r), transpose(to_->camera.r), p));
    Vec3 eyeBefore, eyeAfter;
    cameraEye(from_->camera, eyeBefore);
    cameraEye(to_->camera, eyeAfter);
    camera.t = camera.r * lerp(eyeBefore, eyeAfter, p) * -1.0;

    evaluated_.resize(to_->objects.size());
    for (std::size_t i = 0; i < to_->objects.size(); ++i) {
        const ObjectPose &b = to_->objects[i];
        const ObjectPose &a = matches_[i] < 0 ? b : from_->objects[std::size_t(matches_[i])];
        Evaluated &out = evaluated_[i];
        out.projection = lerp(a.projection, b.projection, p);
        for (int k = 0; k < 4; ++k)
            out.points[k] = lerp(a.points[k], b.points[k], p);
        const Vec3 position = lerp(a.world.t, b.world.t, p);
        if (b.kind == PoseKind::Billboard)
            out.view = {lerp(a.view.r, b.view.r, p), apply(camera, position)};
        else
            out.view = compose(camera, {interpolate(a.world.r, b.world.r, p), position});
    }
}

std::uint32_t Presenter::addMaterials(const Frame &frame) {
    const PsxPresentationWideLayout &layout = frame.wide;
    const std::size_t first = materials_.size();
    for (PsxPresentationMaterial m : frame.materials) {
        m.texture_version = frame.texture;
        int clip[4] = {m.clip[0], m.clip[1], m.clip[2], m.clip[3]};
        const int shift = wide_ ? psx_presentation_wide_translation(layout.offset,
                                                                    layout.view_shift, 0)
                                : displayX_;
        if (wide_ && clip[0] <= 0 && clip[2] >= frame.width - 1) {
            psx_presentation_wide_clip(&layout, clip);
        } else {
            clip[0] += shift;
            clip[2] += shift;
        }
        clip[1] += displayY_;
        clip[3] += displayY_;
        for (int i = 0; i < 4; ++i)
            m.clip[i] = std::int16_t(
                std::clamp(clip[i], 0, (i & 1 ? kTargetHeight : kTargetWidth) - 1));
        materials_.push_back(m);
    }
    return std::uint32_t(first);
}

// The panels come from the scene on screen, not the next one. They change at the
// game's rate, together with the port's button prompts drawn over them.
bool Presenter::render(double phase) {
    evaluate(phase);
    materials_.clear();
    triangles_.clear();
    const std::uint32_t table = addMaterials(*to_), panels = addMaterials(*from_);
    for (std::size_t i = 0; i < to_->hud; ++i)
        draw(*to_, to_->primitives[i], to_->primitives[i].object != kNoObject, table);
    for (std::size_t i = from_->hud; i < from_->primitives.size(); ++i)
        draw(*from_, from_->primitives[i], false, panels);
    status.triangles.store(std::uint32_t(triangles_.size()), std::memory_order_relaxed);
    return psx_presentation_gpu_render(triangles_.data(), std::uint32_t(triangles_.size()),
                                       materials_.data(), std::uint32_t(materials_.size())) != 0;
}

// `tracked` places the corners at the moment being drawn, otherwise they stay
// where the game drew them.
void Presenter::draw(const Frame &frame, const Primitive &primitive, bool tracked,
                     std::uint32_t firstMaterial) {
    const PsxPresentationWideLayout &layout = frame.wide;
    const int corners = primitive.flags & kLine ? 2 : 3;
    const ObjectPose *object = tracked ? &frame.objects[primitive.object] : nullptr;
    ScreenPoint point[3] = {};
    for (int i = 0; i < corners; ++i) {
        const Corner &corner = primitive.corner[i];
        if (!tracked) {
            point[i] = {corner.x, corner.y, corner.q};
            continue;
        }
        const Evaluated &pose = evaluated_[primitive.object];
        Projected screen = project(pose.view,
                                   object->ownPoints ? pose.points[corner.slot] : corner.local,
                                   pose.projection, !wide_);
        if (!frame.subpixel) {
            screen.x = std::floor(screen.x);
            screen.y = std::floor(screen.y);
        }
        point[i] = {screen.x + primitive.offsetX, screen.y + primitive.offsetY,
                    corner.q > 0 && screen.z >= 1.0 ? 1.0 / screen.z : 0.0};
    }

    if (corners == 3 && tracked) {
        const double area = (point[1].x - point[0].x) * (point[2].y - point[0].y) -
                            (point[2].x - point[0].x) * (point[1].y - point[0].y);
        // The game removed back faces with the newer camera; this is the same
        // test for the moment being drawn.
        if (!object->ownPoints && area * primitive.facing < 0)
            return;
        const auto xs = std::minmax({point[0].x, point[1].x, point[2].x});
        const auto ys = std::minmax({point[0].y, point[1].y, point[2].y});
        if (!wide_ && (xs.second - xs.first >= 1024 || ys.second - ys.first >= 512))
            return; // the GPU drops these
    }

    for (int i = 0; i < corners; ++i) {
        if (!wide_)
            point[i].x += displayX_;
        else if (primitive.flags & kFullWidth)
            point[i].x = point[i].x <= 0 ? 0 : layout.width;
        else
            point[i].x = psx_presentation_wide_x(&layout, &primitive.wide, primitive.backdrop,
                                                 point[i].x + layout.native_x);
        point[i].y += displayY_;
    }

    PsxPresentationTriangle triangle{};
    triangle.resource = firstMaterial + primitive.material;
    if (corners == 3) {
        const double nearest = std::max({point[0].q, point[1].q, point[2].q});
        const bool affine = !(point[0].q > 0 && point[1].q > 0 && point[2].q > 0);
        triangle.flags = affine ? PSX_PRESENTATION_AFFINE_UV : 0;
        for (int i = 0; i < 3; ++i)
            setVertex(triangle.vertices[i], point[i].x, point[i].y,
                      affine ? 1.0 : point[i].q / nearest, primitive.corner[i]);
        triangles_.push_back(triangle);
        return;
    }

    // One pixel thick, covering both end pixels, as the native renderer does.
    const double dx = point[1].x - point[0].x, dy = point[1].y - point[0].y;
    const bool flat = std::fabs(dx) >= std::fabs(dy);
    const double major = flat ? dx : dy, along = major < 0 ? -0.5 : 0.5;
    const double ex = flat ? along : along * dx / dy;
    const double ey = !flat ? along : major != 0 ? along * dy / dx : 0;
    const double nx = flat ? 0 : 0.5, ny = flat ? 0.5 : 0;
    const ScreenPoint a{point[0].x + 0.5 - ex, point[0].y + 0.5 - ey, 1};
    const ScreenPoint b{point[1].x + 0.5 + ex, point[1].y + 0.5 + ey, 1};
    const Corner &ca = primitive.corner[0], &cb = primitive.corner[1];
    triangle.flags = PSX_PRESENTATION_AFFINE_UV;
    setVertex(triangle.vertices[0], a.x - nx, a.y - ny, 1, ca);
    setVertex(triangle.vertices[1], b.x - nx, b.y - ny, 1, cb);
    setVertex(triangle.vertices[2], a.x + nx, a.y + ny, 1, ca);
    triangles_.push_back(triangle);
    setVertex(triangle.vertices[0], b.x - nx, b.y - ny, 1, cb);
    setVertex(triangle.vertices[1], a.x + nx, a.y + ny, 1, ca);
    setVertex(triangle.vertices[2], b.x + nx, b.y + ny, 1, cb);
    triangles_.push_back(triangle);
}

// The runtime maps this native image to 0.5 and the next one to 1.
std::uint64_t Presenter::prepare(double alpha) {
    const double phase = (alpha - 0.5) * 2.0;
    if (!from_ || !(phase > 0.0) || phase >= 1.0)
        return 0;
    const auto start = std::chrono::steady_clock::now();
    if (!render(phase))
        return 0;
    const auto elapsed = std::chrono::steady_clock::now() - start;
    status.buildMicros.store(
        std::uint32_t(std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count()),
        std::memory_order_relaxed);
    status.samples.fetch_add(1, std::memory_order_relaxed);
    return psx_presentation_gpu_output_version();
}

} // namespace billiards::video
