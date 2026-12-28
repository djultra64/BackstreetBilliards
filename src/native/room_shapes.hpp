// Shared pieces of the room detail for Backstreet Billiards, by djultra64.
// Editing a room's mesh, turning simple shapes and raising what is painted on a wall.
// Used by room_detail.cpp and diner_detail.cpp only.
#pragma once

#include "room_detail.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace billiards::native::shapes {

using video::cross;
using video::dot;
using video::length;

inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kPatchDepth = 6.0;

using Color = std::array<double, 3>; // 0..255

inline Color rgb(std::uint32_t packed) { // as in a GPU packet: red in the low byte
    return {double(packed & 255u), double(packed >> 8 & 255u), double(packed >> 16 & 255u)};
}
inline Color mix(const Color &a, const Color &b, double t) {
    return {a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t};
}
inline std::uint8_t toByte(double v) { return std::uint8_t(std::clamp(v + 0.5, 0.0, 255.0)); }

inline Vec3 unit(Vec3 v) {
    const double l = length(v);
    return l > 1e-9 ? v * (1.0 / l) : Vec3{};
}
inline Vec3 load(const float in[3]) { return {in[0], in[1], in[2]}; }
inline void store(float out[3], Vec3 v) {
    out[0] = float(v.x);
    out[1] = float(v.y);
    out[2] = float(v.z);
}

// ---------------------------------------------------------------------------
// Triangles by material

struct Group {
    Material material;
    std::vector<Vertex> vertices;
};

struct Editor {
    std::vector<Group> groups;

    explicit Editor(const Mesh &mesh) {
        for (const Batch &batch : mesh.batches) {
            const auto first = mesh.vertices.begin() + std::ptrdiff_t(batch.first);
            Group group;
            group.material = batch.material;
            group.vertices.assign(first, first + std::ptrdiff_t(batch.count));
            groups.push_back(std::move(group));
        }
    }

    std::vector<Vertex> &of(const Material &material) {
        for (Group &group : groups)
            if (group.material == material)
                return group.vertices;
        groups.emplace_back();
        groups.back().material = material;
        return groups.back().vertices;
    }

    // Takes the untextured triangles whose three corners pass the test, if there are
    // exactly as many as the object has.
    template <class Test>
    bool take(std::size_t expected, Test test) {
        const auto matches = [&](const Vertex *v) {
            return test(load(v[0].position)) && test(load(v[1].position)) &&
                   test(load(v[2].position));
        };
        std::size_t found = 0;
        for (const Group &group : groups)
            if (!group.material.textured)
                for (std::size_t i = 0; i + 3 <= group.vertices.size(); i += 3)
                    found += matches(&group.vertices[i]);
        if (found != expected)
            return false;
        for (Group &group : groups) {
            if (group.material.textured)
                continue;
            std::vector<Vertex> kept;
            for (std::size_t i = 0; i + 3 <= group.vertices.size(); i += 3)
                if (!matches(&group.vertices[i]))
                    kept.insert(kept.end(), {group.vertices[i], group.vertices[i + 1],
                                             group.vertices[i + 2]});
            group.vertices = std::move(kept);
        }
        return true;
    }

    // Front faces run clockwise on screen, so the normal is the negated product.
    void triangle(const Material &material, Vertex a, Vertex b, Vertex c) {
        const Vec3 pa = load(a.position);
        const Vec3 n = cross(load(b.position) - pa, load(c.position) - pa) * -1.0;
        if (dot(n, n) < 1e-3)
            return;
        if (dot(n, load(a.normal) + load(b.normal) + load(c.normal)) < 0.0)
            std::swap(b, c);
        std::vector<Vertex> &out = of(material);
        out.insert(out.end(), {a, b, c});
    }

    void fan(const Material &material, const std::vector<Vertex> &v) {
        for (std::size_t i = 2; i < v.size(); ++i)
            triangle(material, v[0], v[i - 1], v[i]);
    }

    void write(Mesh &mesh) {
        std::stable_partition(groups.begin(), groups.end(),
                              [](const Group &g) { return g.material.semi < 0; });
        mesh.vertices.clear();
        mesh.batches.clear();
        for (const Group &group : groups) {
            if (group.vertices.empty())
                continue;
            Batch batch;
            batch.first = std::uint32_t(mesh.vertices.size());
            batch.count = std::uint32_t(group.vertices.size());
            batch.material = group.material;
            mesh.vertices.insert(mesh.vertices.end(), group.vertices.begin(),
                                 group.vertices.end());
            mesh.batches.push_back(batch);
        }
        for (const Vertex &v : mesh.vertices) {
            const Vec3 p = load(v.position);
            mesh.low = {std::min(mesh.low.x, p.x), std::min(mesh.low.y, p.y),
                        std::min(mesh.low.z, p.z)};
            mesh.high = {std::max(mesh.high.x, p.x), std::max(mesh.high.y, p.y),
                         std::max(mesh.high.z, p.z)};
        }
    }
};

// ---------------------------------------------------------------------------
// Untextured shapes

struct Point {
    Vec3 position, normal;
    Color color;
};

inline void addPlain(Editor &out, Surface surface, const std::vector<Point> &points) {
    Material material;
    material.shaded = true;
    material.surface = surface;
    std::vector<Vertex> v;
    for (const Point &point : points) {
        Vertex vertex{};
        store(vertex.position, point.position);
        store(vertex.normal, unit(point.normal));
        for (int i = 0; i < 3; ++i)
            vertex.color[i] = toByte(point.color[std::size_t(i)]);
        vertex.color[3] = 255;
        v.push_back(vertex);
    }
    out.fan(material, v);
}

struct Ring {
    double y, radius;
};

// Outward direction of a profile that runs downwards: x is radial, y vertical.
struct Slope {
    double x, y;
};
inline Slope slopeAt(const std::vector<Ring> &rings, std::size_t i) {
    const Ring &a = rings[i ? i - 1 : 0], &b = rings[std::min(i + 1, rings.size() - 1)];
    return {b.y - a.y, a.radius - b.radius};
}

// Turned about a vertical axis. `color(y, c, ring)` gets the cosine of the angle from +X,
// the side the players see. Edges sharper than 37 degrees stay sharp.
template <class Shade>
void addTurned(Editor &out, Surface surface, double x, double z, const std::vector<Ring> &rings,
               int segments, Shade color) {
    for (std::size_t i = 0; i + 1 < rings.size(); ++i) {
        const Slope flat{rings[i + 1].y - rings[i].y, rings[i].radius - rings[i + 1].radius};
        const auto corner = [&](std::size_t ring, int step) {
            Slope n = slopeAt(rings, ring);
            const double ln = std::hypot(n.x, n.y), lf = std::hypot(flat.x, flat.y);
            if (ln == 0.0 || lf == 0.0 || (n.x * flat.x + n.y * flat.y) / (ln * lf) < 0.8)
                n = flat;
            const double angle = 2.0 * kPi * step / segments;
            const double c = std::cos(angle), s = std::sin(angle);
            const Ring &r = rings[ring];
            return Point{{x + r.radius * c, r.y, z + r.radius * s},
                         {n.x * c, n.y, n.x * s},
                         color(r.y, c, int(ring))};
        };
        for (int k = 0; k < segments; ++k)
            addPlain(out, surface,
                     {corner(i, k), corner(i, k + 1), corner(i + 1, k + 1), corner(i + 1, k)});
    }
}

inline void addTube(Editor &out, Surface surface, const std::vector<Vec3> &path, double radius,
                    int segments, const Color &color) {
    std::vector<std::pair<Vec3, Vec3>> frames;
    for (std::size_t i = 0; i < path.size(); ++i) {
        const Vec3 along =
            unit(path[std::min(i + 1, path.size() - 1)] - path[i ? i - 1 : 0]);
        const Vec3 reference = std::fabs(along.y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
        const Vec3 side = i ? unit(frames.back().first - along * dot(frames.back().first, along))
                            : unit(cross(along, reference));
        frames.push_back({side, cross(along, side)});
    }
    const auto corner = [&](std::size_t i, int step) {
        const double angle = 2.0 * kPi * step / segments;
        const Vec3 n = frames[i].first * std::cos(angle) + frames[i].second * std::sin(angle);
        return Point{path[i] + n * radius, n, color};
    };
    for (std::size_t i = 0; i + 1 < path.size(); ++i)
        for (int k = 0; k < segments; ++k)
            addPlain(out, surface,
                     {corner(i, k), corner(i, k + 1), corner(i + 1, k + 1), corner(i + 1, k)});
}

// ---------------------------------------------------------------------------
// The painted walls

struct Linear { // a + h * dh + y * dy
    double a = 0, dh = 0, dy = 0;
    double at(double h, double y) const { return a + dh * h + dy * y; }
};

struct Rect {
    double h0, h1, y0, y1;
};

struct Tile {
    Rect area;
    Material material;
    Linear u, v, color[3];
    std::uint8_t low[2], high[2];
};

// A corner of a new face: where it stands, and which point of the wall it shows.
struct ArtPoint {
    Vec3 position, normal;
    double h, y;
    double shade;
};

inline ArtPoint between(const ArtPoint &a, const ArtPoint &b, double t) {
    return {a.position + (b.position - a.position) * t, a.normal + (b.normal - a.normal) * t,
            a.h + (b.h - a.h) * t, a.y + (b.y - a.y) * t, a.shade + (b.shade - a.shade) * t};
}

using ArtFace = std::vector<ArtPoint>;

// Keeps the side where sign * coordinate >= sign * limit.
inline ArtFace clip(const ArtFace &in, double ArtPoint::*axis, double limit, double sign) {
    ArtFace out;
    for (std::size_t i = 0; i < in.size(); ++i) {
        const ArtPoint &a = in[i], &b = in[(i + 1) % in.size()];
        const double da = sign * (a.*axis - limit), db = sign * (b.*axis - limit);
        if (da >= 0.0)
            out.push_back(a);
        if ((da > 0.0 && db < 0.0) || (da < 0.0 && db > 0.0))
            out.push_back(between(a, b, da / (da - db)));
    }
    return out;
}

// An upright wall: its horizontal coordinate is `h`, and depth is measured into the room.
class Canvas {
public:
    enum class Facing { X, Z }; // which coordinate is constant

    Canvas(const Editor &source, Facing facing, double plane, double inward)
        : facing_(facing), plane_(plane), inward_(inward) {
        for (const Group &group : source.groups) {
            const Material &m = group.material;
            if (!m.textured || m.semi >= 0 || m.lit)
                continue;
            for (std::size_t i = 0; i + 3 <= group.vertices.size(); i += 3)
                addTile(m, &group.vertices[i]);
        }
    }

    Vec3 at(double h, double y, double depth) const {
        const double d = plane_ + inward_ * depth;
        return facing_ == Facing::X ? Vec3{d, y, h} : Vec3{h, y, d};
    }
    Vec3 direction(double h, double y, double depth) const {
        return facing_ == Facing::X ? Vec3{inward_ * depth, y, h} : Vec3{h, y, inward_ * depth};
    }

    bool shows(double h, double y, std::uint16_t clut, std::uint16_t page) const {
        for (const Tile &t : tiles_)
            if (t.area.h0 <= h && h < t.area.h1 && t.area.y0 <= y && y < t.area.y1)
                return t.material.clut == clut && t.material.texpage == page;
        return false;
    }

    // Cuts the face where the wall changes texture. `limit` is the part of the wall that the
    // face may show, for filters.
    void add(Editor &out, Surface surface, const ArtFace &face, const Rect *limit) const {
        for (const Tile &tile : tiles_) {
            ArtFace piece = clip(face, &ArtPoint::h, tile.area.h0, 1.0);
            piece = clip(piece, &ArtPoint::h, tile.area.h1, -1.0);
            piece = clip(piece, &ArtPoint::y, tile.area.y0, 1.0);
            piece = clip(piece, &ArtPoint::y, tile.area.y1, -1.0);
            if (piece.size() < 3)
                continue;
            Material material = tile.material;
            material.surface = surface;
            material.shaded = true;
            Vertex base{};
            base.color[3] = 255;
            for (int k = 0; k < 2; ++k) {
                base.uvMin[k] = tile.low[k];
                base.uvMax[k] = tile.high[k];
            }
            if (limit) {
                narrow(base, 0, tile.u.at(limit->h0, limit->y0), tile.u.at(limit->h1, limit->y0));
                narrow(base, 1, tile.v.at(limit->h0, limit->y0), tile.v.at(limit->h0, limit->y1));
            }
            std::vector<Vertex> v;
            for (const ArtPoint &p : piece) {
                Vertex vertex = base;
                store(vertex.position, p.position);
                store(vertex.normal, unit(p.normal));
                vertex.uv[0] = float(tile.u.at(p.h, p.y));
                vertex.uv[1] = float(tile.v.at(p.h, p.y));
                for (int k = 0; k < 3; ++k)
                    vertex.color[k] = toByte(tile.color[k].at(p.h, p.y) * p.shade);
                v.push_back(vertex);
            }
            out.fan(material, v);
        }
    }

private:
    // The whole texels between two wall positions, or the nearest one.
    static void narrow(Vertex &v, int k, double a, double b) {
        const int low = v.uvMin[k], high = v.uvMax[k];
        int first = std::max(low, int(std::ceil(std::min(a, b) - 1e-3)));
        int last = std::min(high, int(std::floor(std::max(a, b) + 1e-3)));
        if (first > last)
            first = last = std::clamp(int(std::lround((a + b) * 0.5)), low, high);
        v.uvMin[k] = std::uint8_t(first);
        v.uvMax[k] = std::uint8_t(last);
    }

    // Each half of a wall quad is enough to know all of it.
    void addTile(const Material &material, const Vertex *v) {
        double h[3], y[3];
        for (int i = 0; i < 3; ++i) {
            const Vec3 p = load(v[i].position);
            if ((facing_ == Facing::X ? p.x : p.z) != plane_)
                return;
            h[i] = facing_ == Facing::X ? p.z : p.x;
            y[i] = p.y;
        }
        const Rect r{std::min({h[0], h[1], h[2]}), std::max({h[0], h[1], h[2]}),
                     std::min({y[0], y[1], y[2]}), std::max({y[0], y[1], y[2]})};
        for (int i = 0; i < 3; ++i)
            if ((h[i] != r.h0 && h[i] != r.h1) || (y[i] != r.y0 && y[i] != r.y1))
                return;
        for (const Tile &t : tiles_)
            if (t.area.h0 == r.h0 && t.area.h1 == r.h1 && t.area.y0 == r.y0 && t.area.y1 == r.y1)
                return;
        const double det = (h[1] - h[0]) * (y[2] - y[0]) - (h[2] - h[0]) * (y[1] - y[0]);
        if (det == 0.0)
            return;
        const auto fit = [&](double a, double b, double c) {
            Linear out;
            out.dh = ((b - a) * (y[2] - y[0]) - (c - a) * (y[1] - y[0])) / det;
            out.dy = ((h[1] - h[0]) * (c - a) - (h[2] - h[0]) * (b - a)) / det;
            out.a = a - out.dh * h[0] - out.dy * y[0];
            return out;
        };
        Tile tile;
        tile.area = r;
        tile.material = material;
        tile.u = fit(v[0].uv[0], v[1].uv[0], v[2].uv[0]);
        tile.v = fit(v[0].uv[1], v[1].uv[1], v[2].uv[1]);
        for (int k = 0; k < 3; ++k)
            tile.color[k] = fit(v[0].color[k], v[1].color[k], v[2].color[k]);
        for (int k = 0; k < 2; ++k) {
            tile.low[k] = v[0].uvMin[k];
            tile.high[k] = v[0].uvMax[k];
        }
        tiles_.push_back(tile);
    }

    Facing facing_;
    double plane_, inward_;
    std::vector<Tile> tiles_;
};

// Brightness of the faces that look up, down, towards -h and towards +h.
struct Shades {
    double side[4];
};

struct Step {
    Rect edge;
    double depth;
};

// The slopes between consecutive rectangles. Upright ones show the wall two units into the
// raised part, since they have no width of their own on it.
inline void addSteps(Editor &out, const Canvas &wall, Surface surface,
                     const std::vector<Step> &steps, const Shades &shades, const Rect *limit) {
    const int normalH[4] = {0, 1, 0, -1}, normalY[4] = {-1, 0, 1, 0}; // top, +h, bottom, -h
    const int rising[4] = {0, 3, 1, 2}, falling[4] = {1, 2, 0, 3};
    for (std::size_t i = 0; i + 1 < steps.size(); ++i) {
        const Rect &a = steps[i].edge, &b = steps[i + 1].edge;
        const double rise = steps[i + 1].depth - steps[i].depth;
        const double runs[4] = {b.y0 - a.y0, a.h1 - b.h1, a.y1 - b.y1, b.h0 - a.h0};
        const double ah[4] = {a.h0, a.h1, a.h1, a.h0}, ay[4] = {a.y0, a.y0, a.y1, a.y1};
        const double bh[4] = {b.h0, b.h1, b.h1, b.h0}, by[4] = {b.y0, b.y0, b.y1, b.y1};
        for (int k = 0; k < 4; ++k) {
            const int l = (k + 1) & 3;
            const double run = std::fabs(runs[k]), size = std::hypot(rise, run);
            if (size == 0.0)
                continue;
            const double target = shades.side[rise > 0.0 ? rising[k] : falling[k]];
            const double shade = 1.0 + (target - 1.0) * std::fabs(rise) / size;
            const double inset = run != 0.0 ? 0.0 : rise > 0.0 ? 2.0 : -2.0;
            const Vec3 n = wall.direction(normalH[k] * rise, normalY[k] * rise, run);
            const auto corner = [&](double h, double y, double depth) {
                return ArtPoint{wall.at(h, y, depth), n, h - normalH[k] * inset,
                                y - normalY[k] * inset, shade};
            };
            wall.add(out, surface,
                     {corner(ah[k], ay[k], steps[i].depth), corner(ah[l], ay[l], steps[i].depth),
                      corner(bh[l], by[l], steps[i + 1].depth),
                      corner(bh[k], by[k], steps[i + 1].depth)},
                     limit);
        }
    }
}

inline void addFace(Editor &out, const Canvas &wall, Surface surface, const Rect &r, double depth,
                    double shade, const Rect *limit) {
    const Vec3 n = wall.direction(0, 0, 1);
    const auto corner = [&](double h, double y) {
        return ArtPoint{wall.at(h, y, depth), n, h, y, shade};
    };
    wall.add(out, surface,
             {corner(r.h0, r.y0), corner(r.h1, r.y0), corner(r.h1, r.y1), corner(r.h0, r.y1)},
             limit);
}

// A box or panel that stands out from the wall. `bevel` also is its extra depth.
inline void addBlock(Editor &out, const Canvas &wall, Surface surface, const Rect &r, double depth,
                     double bevel, double bevelDepth, const Shades &shades, double face) {
    const Rect front{r.h0 + bevel, r.h1 - bevel, r.y0 + bevel, r.y1 - bevel};
    addSteps(out, wall, surface, {{r, 0.0}, {r, depth}, {front, depth + bevelDepth}}, shades, &r);
    addFace(out, wall, surface, front, depth + bevelDepth, face, &r);
}

struct Profile {
    double across, depth; // 0 at the outer edge, 1 at the inner one
};

template <std::size_t N>
void addFrame(Editor &out, const Canvas &wall, const Rect &outer, const Rect &inner,
              const Profile (&profile)[N], const Shades &shades) {
    std::vector<Step> steps;
    for (const Profile &p : profile)
        steps.push_back({{outer.h0 + (inner.h0 - outer.h0) * p.across,
                          outer.h1 + (inner.h1 - outer.h1) * p.across,
                          outer.y0 + (inner.y0 - outer.y0) * p.across,
                          outer.y1 + (inner.y1 - outer.y1) * p.across},
                         p.depth});
    addSteps(out, wall, kWoodSurface, steps, shades, nullptr);
}

// Tells a model by its extent.
inline bool spans(const Mesh &mesh, Vec3 low, Vec3 high) {
    const Vec3 a = mesh.low - low, b = mesh.high - high;
    return std::max({std::fabs(a.x), std::fabs(a.y), std::fabs(a.z), std::fabs(b.x),
                     std::fabs(b.y), std::fabs(b.z)}) < 1.0;
}

} // namespace billiards::native::shapes
