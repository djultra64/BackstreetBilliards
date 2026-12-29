// Native scene for Backstreet Billiards, by djultra64.
// Imports the table, the room and the cues from the game's memory.
//
// Everything here runs on the emulation thread and only reads the game.
#pragma once

#include "world_data.hpp"

#include "cpu_state.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace billiards::native {

class World {
public:
    // After a savestate, a disc change or leaving the match: forget every model.
    void reset();
    // Start of a scene: forget the calls seen so far. Models stay cached.
    void beginScene();

    // Function entries, before the original runs.
    void onObject(const CPUState &cpu);      // 0x8007DB30
    void onPoint(const CPUState &cpu);       // 0x80089994 RotTransPers
    void onQuad(const CPUState &cpu);        // 0x800899F4 RotAverage4

    // The ordering table is complete (0x800627EC). False when this scene has no
    // table, or something in it cannot be read: draw the original then.
    bool seal(Scene &scene);

    // After a successful seal: does `scene` replace this ordering table entry?
    bool owns(std::uint32_t tag) const;

private:
    struct ObjectCall {
        std::uint32_t object, model;
        Affine world;
        Projection projection;
        Light light;
    };
    struct LineCall {
        std::uint32_t packet; // 0 for the first point
        Vec3 point;
    };
    struct QuadCall {
        std::uint32_t packet;
        bool outer; // the half beyond the rail
        Vec3 points[4];
    };
    struct CachedMesh {
        std::uint32_t model = 0;
        std::uint64_t role = 0;
        std::uint64_t fingerprint = 0;
        bool used = false;
        std::shared_ptr<const Mesh> mesh;
    };
    struct Range {
        std::uint32_t begin, end;
        std::uint16_t stride, packet, size;
    };

    bool noteCamera();
    std::shared_ptr<const Mesh> mesh(std::uint32_t model, Part part, Surface surface,
                                     const Material &cushion, int index);
    bool addInstance(Scene &scene, Part part, int index, Surface surface, const ObjectCall &call);
    bool addObjects(Scene &scene);
    void addBounds(Scene &scene);
    bool addRoom(Scene &scene);
    void addCueShadow(Scene &scene);
    void addGuide(Scene &scene);
    bool build(Scene &scene);

    std::vector<ObjectCall> objects_;
    std::vector<LineCall> lines_;
    std::vector<QuadCall> quads_;
    bool haveCamera_ = false;
    Affine camera_, cameraInverse_;

    std::vector<CachedMesh> meshes_;
    std::uint64_t nextId_ = 1;
    std::vector<Range> ranges_;        // by address, after seal
    std::vector<std::uint32_t> tags_;  // sorted, after seal
    Material cushion_;                 // of the table being sealed
};

// Guest thread, read only. The cue as the last logic tick left it, at 0x800627EC or
// at 0x8006EB0C. Not valid unless the controls give the place the game computed.
CuePose captureCue(int index);

// Guest thread. Follows one cue from tick to tick. The game lifts the butt over balls
// and cushions in single jumps and drops it as fast; here it comes down smoothly and
// is never lower than the game has it.
class CuePath {
public:
    // The pose of a new scene.
    CuePose seal(const CuePose &pose);
    // The pose after it. A cut leaves `out` alone.
    Step advance(const CuePose &next, CuePose &out);
    const CuePose &drawn() const { return drawn_; }

private:
    CuePose drawn_;
    double lowering_ = 0; // pitch still to come down after the next tick
};

// Any thread. Lays the outline of the shadow on the bed, the rails and the floor.
void layCueShadow(const TableBounds &table, const Vec3 corners[4], std::uint32_t rgb,
                  std::vector<Vertex> &out);

} // namespace billiards::native
