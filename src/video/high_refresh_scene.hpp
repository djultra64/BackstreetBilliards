// High-refresh presentation for Backstreet Billiards, by djultra64.
// One completed game scene, held as host-side geometry.
#pragma once

#include "high_refresh_math.hpp"

#include "cpu_state.h"
#include "presentation_gpu.h"
#include "presentation_wide.h"

#include <atomic>
#include <cstdint>
#include <utility>
#include <vector>

namespace billiards::video {

inline constexpr std::uint16_t kNoObject = 0xFFFF;

enum PrimitiveFlag : std::uint8_t {
    kLine = 1,      // corners 0 and 1 only
    kFullWidth = 2, // covers the whole native width, so it also covers a wide view
};

struct Corner {
    // Position relative to the scene's framebuffer. Used when no object moves it.
    float x = 0, y = 0;
    float q = 0; // 1/z, or 0 for affine texturing
    float u = 0, v = 0;
    float color[3] = {1, 1, 1};
    Vec3 local; // object space
    std::uint8_t slot = 0;
};

struct Primitive {
    Corner corner[3];
    std::uint32_t material = 0;
    std::uint16_t object = kNoObject;
    std::uint8_t flags = 0;
    std::uint8_t backdrop = 0;
    float offsetX = 0, offsetY = 0; // GPU draw offset, relative to the framebuffer
    float facing = 0;               // signed area as the game drew it
    PsxPresentationWidePrimitive wide{};
};

enum class PoseKind : std::uint8_t {
    Rigid,
    Billboard, // screen-aligned: only its centre follows the world
};

struct ObjectPose {
    std::uint64_t key = 0;
    PoseKind kind = PoseKind::Rigid;
    Affine view;  // the matrix the game loaded
    Affine world; // the same pose with the camera removed
    Projection projection;
    // Geometry the game rebuilds every scene (cue, guide line) has no fixed
    // model, so its points travel with the pose.
    bool ownPoints = false;
    Vec3 points[4];
};

enum class FrameState : int { Free, Building, Queued, Live };

class Presenter;

struct Frame {
    std::atomic<FrameState> state{FrameState::Free};
    Presenter *owner = nullptr;
    std::uint64_t sequence = 0; // the game's scene count; a gap breaks a pair
    std::uint64_t texture = 0;

    int originX = 0, originY = 0, width = 0, height = 0;
    Affine camera;
    PsxPresentationWideLayout wide{};
    bool subpixel = false;

    std::vector<ObjectPose> objects;
    std::vector<Primitive> primitives;
    std::size_t hud = 0; // first primitive of the panel layer, drawn last
    std::vector<PsxPresentationMaterial> materials; // clip is framebuffer-relative
    std::vector<std::pair<std::uint64_t, std::uint16_t>> keys;

    void clear() {
        texture = 0;
        objects.clear();
        primitives.clear();
        hud = 0;
        materials.clear();
        keys.clear();
    }
};

// Emulation thread. Observes the game's own draw calls and never writes to them.
class SceneCapture {
public:
    enum class Refusal : int {
        None, NotResident, NoCamera, Environment, OrderingTable, Command, DrawArea,
        Feedback, Count
    };

    void reset();
    void onLocalMatrix(std::uint32_t coordinate, std::uint32_t output);
    void onSetMatrix(const CPUState &cpu);
    void onObject(const CPUState &cpu);
    void onBalls(const CPUState &cpu);
    void onPoints(const CPUState &cpu, int count);
    void onLibraryObject(const CPUState &cpu);
    Refusal seal(std::uint32_t orderingTable, Frame &frame);

private:
    struct ObjectCall {
        std::uint32_t model, coordinate;
        Affine view;
        Projection projection;
    };
    struct CoordinatePose {
        std::uint32_t coordinate;
        Affine view;
        Projection projection;
    };
    struct LibraryCall {
        std::uint32_t object, coordinate, table;
        std::uint32_t packets; // where its first packet goes
        Affine view;
        Projection projection;
    };
    struct PointCall {
        std::uint32_t site;
        int count;
        Affine view;
        Projection projection;
        Vec3 points[4];
        Projected screen[4];
    };
    friend class SceneDecoder;

    void noteCamera();

    std::vector<ObjectCall> objects_;
    std::vector<CoordinatePose> coordinates_;
    std::vector<LibraryCall> library_;
    std::vector<PointCall> points_;
    std::uint32_t lastCoordinate_ = 0, lastOutput_ = 0;
    int ballCount_ = 0;
    bool haveCamera_ = false;
    Affine camera_;
};

struct PresenterStatus {
    std::atomic<std::uint64_t> pairs{0}, cuts{0}, samples{0}, dropped{0};
    // Every present ends in exactly one of pairs, cuts, late, gaps and mismatched.
    std::atomic<std::uint64_t> presents{0}, late{0}, gaps{0}, mismatched{0};
    std::atomic<std::uint64_t> uncopied{0}; // scenes whose textures were not copied
    std::atomic<std::uint32_t> triangles{0}, moving{0}, buildMicros{0};
};

// Holds completed scenes and draws the moments between two of them.
//
// The game submits scene N+1 while scene N is on screen, so both ends of a pair
// are known when N is presented and nothing has to be delayed. Everything except
// acquire, submit and discard runs on the thread that owns the OpenGL context.
class Presenter {
public:
    // Emulation thread.
    Frame *acquire();
    void submit(Frame *frame);
    void discard(Frame *frame);

    void clear(); // caller holds the renderer (psx_presentation_gpu_acquire)
    void provide(int x, int y, int width, int height);
    std::uint64_t prepare(double alpha);

    PresenterStatus status;

private:
    struct Evaluated {
        Affine view;
        Projection projection;
        Vec3 points[4];
    };

    static void onSnapshot(void *user, std::uint64_t version);
    void publish(Frame *frame);
    void retireOldest();
    bool showsPair(int x, int y, int width, int height);
    bool matchPair();
    void evaluate(double phase);
    std::uint32_t addMaterials(const Frame &frame);
    void draw(const Frame &frame, const Primitive &primitive, bool tracked,
              std::uint32_t firstMaterial);
    bool render(double phase);

    // Four queued copies, three live, one being built.
    static constexpr int kFrames = 8, kLive = 3;
    Frame frames_[kFrames];

    Frame *live_[kLive] = {}; // oldest first
    int liveCount_ = 0;
    bool fresh_ = false;                    // the newest scene has not been paired yet
    Frame *from_ = nullptr, *to_ = nullptr; // the pair on screen, or null
    bool wide_ = false;
    int displayX_ = 0, displayY_ = 0;

    std::vector<int> matches_; // per object of to_: index in from_, or -1
    std::vector<Evaluated> evaluated_;
    std::vector<PsxPresentationMaterial> materials_;
    std::vector<PsxPresentationTriangle> triangles_;
};

} // namespace billiards::video
