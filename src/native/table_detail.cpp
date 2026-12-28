// Native table detail for Backstreet Billiards, by djultra64.
#include "table_detail.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace billiards::native {
namespace {

using video::cross;
using video::dot;
using video::length;

constexpr double kPi = 3.14159265358979323846;
constexpr double kEdgeRadius = 6.0; // outer steel edge: how far the rounding reaches
constexpr double kNoseRadius = 6.0; // cushion nose
constexpr int kArc = 4;             // steps across a rounded edge
constexpr int kOutline = 5;         // steps along one side of a rounded table corner
constexpr int kRing = 4;            // steps along one side of a pocket
constexpr double kLipDepth = 5.0;   // height of the lip's inner rounding
constexpr double kPaint = 26.0;     // half length of the wood renewed under a sight
constexpr double kSightAlong = 17.0, kSightAcross = 20.0;
constexpr double kSnap = 256.0; // positions are rounded to this fraction so that parts meet
constexpr double kNeutral = 128.0;

// Rails are numbered as the game orders them: 0 +z, 1 +x, 2 -z, 3 -x.
bool isLong(int rail) { return rail % 2 == 0; }
double side(int rail) { return rail < 2 ? 1.0 : -1.0; }
double along(Vec3 p, int rail) { return isLong(rail) ? p.x : p.z; }
double across(Vec3 p, int rail) { return isLong(rail) ? p.z : p.x; }
Vec3 onRail(int rail, double a, double y, double c) {
    return isLong(rail) ? Vec3{a, y, c} : Vec3{c, y, a};
}

// Where each table has its sights painted. Offsets from the diamond positions along the rail,
// and distance from the edge of the cushion cloth.
struct RailSights {
    std::int8_t offset[7];
    std::uint8_t lateral;
};
struct TableStyle {
    bool pockets, rims;
    double playX, playZ;
    double edgeSlope; // fall of the surface that ends in the outer edge
    std::uint8_t sight[3];
    RailSights rails[4];
};
constexpr TableStyle kStyles[] = {
    {true, true, 1667, 833, 0.2165, {255, 255, 255},
     {{{-12, 1, -11, 23, 1, 36}, 62}, {{-24, 0, 14}, 71},
      {{-34, 0, -21, 11, 1, 12}, 62}, {{-12, 0, 26}, 62}}},
    {true, true, 1667, 833, 0.2165, {255, 255, 255},
     {{{-12, 1, 1, 23, 1, 36}, 62}, {{-24, 0, 14}, 62},
      {{-24, 1, -21, 11, 1, 12}, 62}, {{-12, 0, 36}, 62}}},
    {true, false, 1667, 833, 0.2165, {255, 255, 255},
     {{{-24, 0, -11, 23, 1, 37}, 71}, {{-36, 0, 26}, 71},
      {{-36, 0, -21, 11, 1, 13}, 71}, {{-24, 0, 38}, 71}}},
    {true, false, 1667, 833, 0.2165, {255, 246, 205},
     {{{-24, 0, -11, 23, 1, 37}, 71}, {{-36, 0, 26}, 71},
      {{-36, 0, -21, 11, 1, 25}, 71}, {{-24, 0, 38}, 71}}},
    {true, true, 1667, 833, 0.2165, {255, 255, 255},
     {{{-12, 1, 1, 23, 1, 36}, 71}, {{-35, 0, 14}, 62},
      {{-24, 1, -21, 11, 1, 12}, 62}, {{-12, 0, 26}, 71}}},
    {true, false, 1667, 833, 0.2165, {49, 32, 32},
     {{{-24, 0, -11, 23, 1, 37}, 71}, {{-36, 0, 26}, 71},
      {{-36, 0, -21, 11, 1, 25}, 71}, {{-24, 0, 38}, 71}}},
    {false, false, 1667, 833, 1.0, {255, 255, 255},
     {{{-5, -5, -5, 0, 5, 5, 5}, 67}, {{-6, 0, 6}, 76},
      {{-5, -5, -5, 0, 5, 5, 5}, 67}, {{-6, 0, 6}, 76}}},
    {false, false, 1867, 933, 1.0, {255, 255, 255},
     {{{-5, -5, -6, 0, 5, 5, 5}, 67}, {{-6, 0, 6}, 67},
      {{-5, -5, -6, 0, 5, 5, 5}, 76}, {{-6, 0, 6}, 67}}},
    {true, true, 1667, 833, 0.2165, {255, 255, 255},
     {{{-12, 1, -11, 23, 1, 24}, 62}, {{-35, 0, 14}, 62},
      {{-24, 1, -21, 11, 1, 12}, 62}, {{-12, 0, 36}, 62}}},
};

const TableStyle *styleOf(std::uint32_t type) {
    // Both practice modes, 8 and 9, use the last table.
    return type > 9 ? nullptr : &kStyles[std::min<std::uint32_t>(type, 8)];
}

std::vector<double> sightsOf(const TableStyle &style, int rail) {
    std::vector<double> out;
    const RailSights &r = style.rails[rail];
    if (!isLong(rail)) {
        for (int i = 0; i < 3; ++i)
            out.push_back((i - 1) * style.playZ / 2.0 + r.offset[i]);
    } else {
        int next = 0;
        for (int k = -3; k <= 3; ++k)
            if (k != 0 || !style.pockets)
                out.push_back(k * style.playX / 4.0 + r.offset[next++]);
    }
    return out;
}

Vec3 mixed(Vec3 a, Vec3 b, double t) { return a + (b - a) * t; }
Vec3 unit(Vec3 v) {
    const double l = length(v);
    return l > 1e-9 ? v * (1.0 / l) : Vec3{0.0, -1.0, 0.0};
}
double flatDistance(Vec3 a, Vec3 b) { return std::hypot(a.x - b.x, a.z - b.z); }

struct Corner {
    Vec3 p;
    double uv[2] = {0.0, 0.0};
    Vec3 color;
    Vec3 n;
    bool fixed = false; // has its final normal
};
using Line = std::vector<Corner>;

Corner between(const Corner &a, const Corner &b, double t) {
    Corner c;
    c.p = mixed(a.p, b.p, t);
    c.uv[0] = a.uv[0] + (b.uv[0] - a.uv[0]) * t;
    c.uv[1] = a.uv[1] + (b.uv[1] - a.uv[1]) * t;
    c.color = mixed(a.color, b.color, t);
    return c;
}
Corner withNormal(Corner c, Vec3 n) {
    c.n = n;
    c.fixed = true;
    return c;
}
Line reversed(Line line) {
    std::reverse(line.begin(), line.end());
    return line;
}

// What a polygon looks like apart from its corners.
struct Skin {
    Material material;
    std::uint8_t uvMin[2] = {0, 0}, uvMax[2] = {0, 0};
};

struct Polygon {
    Line ring;
    Skin skin;
    Vec3 n;
    bool outerSide = false;
};

// Points seen from above. Every model vertex has whole coordinates.
using Spot = std::pair<int, int>;
using Span = std::pair<Spot, Spot>;
Spot spot(Vec3 p) { return {int(std::lround(p.x)), int(std::lround(p.z))}; }
Span span(Spot a, Spot b) { return a < b ? Span{a, b} : Span{b, a}; }

bool sameVertex(const Vertex &a, const Vertex &b) {
    return std::equal(a.position, a.position + 3, b.position) &&
           std::equal(a.uv, a.uv + 2, b.uv) && std::equal(a.color, a.color + 4, b.color) &&
           std::equal(a.uvMin, a.uvMin + 2, b.uvMin) && std::equal(a.uvMax, a.uvMax + 2, b.uvMax);
}

Corner cornerOf(const Vertex &v) {
    Corner c;
    c.p = {v.position[0], v.position[1], v.position[2]};
    c.uv[0] = v.uv[0];
    c.uv[1] = v.uv[1];
    c.color = {double(v.color[0]), double(v.color[1]), double(v.color[2])};
    return c;
}

Vec3 ringNormal(const Line &r) {
    Vec3 n;
    for (std::size_t i = 1; i + 1 < r.size(); ++i)
        n = n - cross(r[i].p - r[0].p, r[i + 1].p - r[0].p);
    return unit(n);
}

// Puts the quads back together from the pairs of triangles the importer makes of them.
bool readPolygons(const Mesh &mesh, std::vector<Polygon> &out) {
    for (const Batch &batch : mesh.batches) {
        if (batch.material.lit || batch.count % 3 != 0 ||
            std::size_t(batch.first) + batch.count > mesh.vertices.size())
            return false;
        const Vertex *v = mesh.vertices.data() + batch.first;
        for (std::uint32_t i = 0; i < batch.count; i += 3) {
            Polygon polygon;
            polygon.skin.material = batch.material;
            std::copy(v[i].uvMin, v[i].uvMin + 2, polygon.skin.uvMin);
            std::copy(v[i].uvMax, v[i].uvMax + 2, polygon.skin.uvMax);
            polygon.ring = {cornerOf(v[i]), cornerOf(v[i + 1])};
            if (i + 6 <= batch.count && sameVertex(v[i + 3], v[i + 2]) &&
                sameVertex(v[i + 4], v[i + 1])) {
                polygon.ring.push_back(cornerOf(v[i + 5]));
                polygon.ring.push_back(cornerOf(v[i + 2]));
                i += 3;
            } else {
                polygon.ring.push_back(cornerOf(v[i + 2]));
            }
            polygon.n = ringNormal(polygon.ring);
            out.push_back(std::move(polygon));
        }
    }
    return !out.empty();
}

// Collects the new triangles.
class Builder {
public:
    bool ok = true;

    // `facing` is any direction on the visible side.
    void triangle(const Corner &a, const Corner &b, const Corner &c, const Skin &skin,
                  Vec3 facing) {
        Triangle t{{a, b, c}, skin};
        for (Corner &corner : t.v)
            corner.p = {std::round(corner.p.x * kSnap) / kSnap,
                        std::round(corner.p.y * kSnap) / kSnap,
                        std::round(corner.p.z * kSnap) / kSnap};
        const Vec3 n = cross(t.v[1].p - t.v[0].p, t.v[2].p - t.v[0].p);
        if (dot(n, n) < 1e-6)
            return;
        if (dot(n, facing) > 0.0)
            std::swap(t.v[1], t.v[2]);
        triangles_.push_back(t);
    }

    // Fills between two lines that run the same way.
    void strip(const Line &a, const Line &b, const Skin &skin, Vec3 facing) {
        if (a.empty() || b.empty()) {
            ok = false;
            return;
        }
        const std::size_t na = a.size() - 1, nb = b.size() - 1;
        std::size_t i = 0, j = 0;
        while (i < na || j < nb) {
            const bool first = j == nb || (i < na && (i + 1) * std::max<std::size_t>(nb, 1) <=
                                                         (j + 1) * std::max<std::size_t>(na, 1));
            if (first) {
                triangle(a[i], a[i + 1], b[j], skin, facing);
                ++i;
            } else {
                triangle(a[i], b[j + 1], b[j], skin, facing);
                ++j;
            }
        }
    }

    // Fills a triangle or quad. edges[i], when present, replaces the side from ring[i] to the
    // next corner; only one side of a triangle or two opposite ones of a quad may be divided.
    void polygon(const Line &ring, const std::array<Line, 4> &edges, const Skin &skin,
                 Vec3 facing) {
        const std::size_t count = ring.size();
        const auto edge = [&](std::size_t i) {
            return edges[i].empty() ? Line{ring[i], ring[(i + 1) % count]} : edges[i];
        };
        if (count == 3) {
            std::size_t longest = 0, divided = 0;
            for (std::size_t i = 0; i < 3; ++i) {
                divided += edge(i).size() > 2;
                if (edge(i).size() > edge(longest).size())
                    longest = i;
            }
            ok = ok && divided <= 1;
            strip(edge(longest), {ring[(longest + 2) % 3]}, skin, facing);
        } else if (count == 4) {
            const bool even = edge(0).size() + edge(2).size() >= edge(1).size() + edge(3).size();
            ok = ok && (even ? edge(1).size() + edge(3).size()
                             : edge(0).size() + edge(2).size()) == 4;
            if (even)
                strip(edge(0), reversed(edge(2)), skin, facing);
            else
                strip(reversed(edge(3)), edge(1), skin, facing);
        } else {
            ok = false;
        }
    }
    void polygon(const Polygon &p) { polygon(p.ring, {}, p.skin, p.n); }

    bool finish(Mesh &mesh) {
        if (!ok || triangles_.empty())
            return false;
        smooth();
        std::vector<Material> materials;
        const auto keyOf = [](Material m) {
            m.shaded = false;
            return m;
        };
        for (const Triangle &t : triangles_)
            if (std::find(materials.begin(), materials.end(), keyOf(t.skin.material)) ==
                materials.end())
                materials.push_back(keyOf(t.skin.material));
        std::stable_partition(materials.begin(), materials.end(),
                              [](const Material &m) { return m.semi < 0; });
        mesh.vertices.clear();
        mesh.batches.clear();
        mesh.vertices.reserve(triangles_.size() * 3);
        for (const Material &material : materials) {
            Batch batch;
            batch.first = std::uint32_t(mesh.vertices.size());
            batch.material = material;
            for (const Triangle &t : triangles_) {
                if (!(keyOf(t.skin.material) == material))
                    continue;
                for (const Corner &c : t.v)
                    mesh.vertices.push_back(vertexOf(c, t.skin));
                const Vertex *v = &mesh.vertices[mesh.vertices.size() - 3];
                for (int i = 1; i < 3; ++i)
                    if (!std::equal(v[0].color, v[0].color + 4, v[i].color))
                        batch.material.shaded = true;
            }
            batch.count = std::uint32_t(mesh.vertices.size()) - batch.first;
            mesh.batches.push_back(batch);
        }
        return true;
    }

private:
    struct Triangle {
        Corner v[3];
        Skin skin;
    };
    struct Facet {
        Vec3 weighted, n;
    };
    using Weld = std::array<int, 4>;

    static Weld weldOf(const Corner &c, const Skin &skin) {
        return {int(std::lround(c.p.x * kSnap)), int(std::lround(c.p.y * kSnap)),
                int(std::lround(c.p.z * kSnap)), int(skin.material.surface == Surface::Cushion)};
    }
    static Vec3 facetNormal(const Triangle &t) {
        return cross(t.v[1].p - t.v[0].p, t.v[2].p - t.v[0].p) * -1.0;
    }

    // Shares normals across gentle bends, within 28 degrees, but not from cloth to wood.
    void smooth() {
        std::map<Weld, std::vector<Facet>> facets;
        for (const Triangle &t : triangles_) {
            const Vec3 n = facetNormal(t);
            for (const Corner &c : t.v)
                facets[weldOf(c, t.skin)].push_back({n, unit(n)});
        }
        for (Triangle &t : triangles_) {
            const Vec3 own = unit(facetNormal(t));
            for (Corner &c : t.v) {
                if (c.fixed)
                    continue;
                Vec3 sum;
                for (const Facet &facet : facets[weldOf(c, t.skin)])
                    if (dot(facet.n, own) > 0.883)
                        sum = sum + facet.weighted;
                c.n = unit(sum);
            }
        }
    }

    static std::uint8_t byteOf(double v) {
        return std::uint8_t(std::lround(std::clamp(v, 0.0, 255.0)));
    }
    static Vertex vertexOf(const Corner &c, const Skin &skin) {
        Vertex v{};
        v.position[0] = float(c.p.x);
        v.position[1] = float(c.p.y);
        v.position[2] = float(c.p.z);
        v.normal[0] = float(c.n.x);
        v.normal[1] = float(c.n.y);
        v.normal[2] = float(c.n.z);
        v.uv[0] = float(c.uv[0]);
        v.uv[1] = float(c.uv[1]);
        v.color[0] = byteOf(c.color.x);
        v.color[1] = byteOf(c.color.y);
        v.color[2] = byteOf(c.color.z);
        v.color[3] = 255;
        std::copy(skin.uvMin, skin.uvMin + 2, v.uvMin);
        std::copy(skin.uvMax, skin.uvMax + 2, v.uvMax);
        return v;
    }

    std::vector<Triangle> triangles_;
};

// Texture coordinates of a point on the polygon's plane.
void planeTexel(const Line &r, Vec3 p, double out[2]) {
    const Vec3 e = r[1].p - r[0].p, f = r[2].p - r[0].p, d = p - r[0].p;
    const double ee = dot(e, e), ef = dot(e, f), ff = dot(f, f), de = dot(d, e), df = dot(d, f);
    const double det = ee * ff - ef * ef;
    const double v = det > 1e-6 ? (ff * de - ef * df) / det : 0.0;
    const double w = det > 1e-6 ? (ee * df - ef * de) / det : 0.0;
    for (int i = 0; i < 2; ++i)
        out[i] = r[0].uv[i] + v * (r[1].uv[i] - r[0].uv[i]) + w * (r[2].uv[i] - r[0].uv[i]);
}

// The corner moved within its polygon, taking the texture that lies there.
Corner moved(const Line &ring, const Corner &c, Vec3 to) {
    Corner out = c;
    double from[2], target[2];
    planeTexel(ring, c.p, from);
    planeTexel(ring, to, target);
    for (int i = 0; i < 2; ++i) {
        double low = ring[0].uv[i], high = low;
        for (const Corner &r : ring) {
            low = std::min(low, r.uv[i]);
            high = std::max(high, r.uv[i]);
        }
        out.uv[i] = std::clamp(c.uv[i] + target[i] - from[i], low, high);
    }
    out.p = to;
    return out;
}

// Rounded edge from a to b around the original edge e.
Vec3 bend(Vec3 a, Vec3 e, Vec3 b, double t) {
    return a * ((1.0 - t) * (1.0 - t)) + e * (2.0 * t * (1.0 - t)) + b * (t * t);
}

// Extra points along a rail: the ends of the renewed wood and the centre of each sight. The
// whole rail is divided there, so that no edge meets a corner half way.
std::vector<double> cutsOf(const TableStyle &style, int rail, double a, double b) {
    std::vector<double> out;
    if (rail < 0)
        return out;
    for (const double s : sightsOf(style, rail))
        for (const double x : {s - kPaint, s, s + kPaint})
            if (x > std::min(a, b) + 0.5 && x < std::max(a, b) - 0.5)
                out.push_back(x);
    std::sort(out.begin(), out.end());
    return out;
}

// Straight line with those points. Computed from its low end, whichever way it runs.
Line divided(const TableStyle &style, int rail, const Corner &a, const Corner &b) {
    const double from = along(a.p, rail), to = along(b.p, rail);
    if (std::fabs(to - from) < 1.0)
        return {a, b};
    const bool forward = from < to;
    const Corner &low = forward ? a : b, &high = forward ? b : a;
    Line out{low};
    for (const double x : cutsOf(style, rail, from, to))
        out.push_back(between(low, high, (x - along(low.p, rail)) /
                                             (along(high.p, rail) - along(low.p, rail))));
    out.push_back(high);
    return forward ? out : reversed(out);
}

// ---------------------------------------------------------------- outer edge

// The edge between the top and the outer side of rails and corner castings.
class OuterEdge {
public:
    struct Point {
        double t; // along the original side
        Vec3 p, n;
    };
    struct Wall {
        const Polygon *polygon;
        Corner top[2], bottom[2];
    };
    std::vector<Wall> walls;

    OuterEdge(const TableStyle &style, int rail, std::vector<Polygon> &polygons)
        : style_(style), rail_(rail),
          reach_(kEdgeRadius / std::sqrt(1.0 + style.edgeSlope * style.edgeSlope)) {
        double bottom = -1e9;
        for (const Polygon &p : polygons)
            for (const Corner &c : p.ring)
                bottom = std::max(bottom, c.p.y);
        std::map<Spot, std::vector<Vec3>> normals;
        for (Polygon &p : polygons) {
            if (p.ring.size() != 4 || std::fabs(p.n.y) > 0.05)
                continue;
            std::map<Spot, Line> posts;
            double low = -1e9;
            for (const Corner &c : p.ring) {
                posts[spot(c.p)].push_back(c);
                low = std::max(low, c.p.y);
            }
            if (low < bottom - 1.0 || posts.size() != 2 || posts.begin()->second.size() != 2)
                continue;
            p.outerSide = true;
            Wall wall;
            wall.polygon = &p;
            int i = 0;
            for (const auto &[at, post] : posts) {
                const bool firstIsTop = post[0].p.y < post[1].p.y;
                wall.top[i] = post[firstIsTop ? 0 : 1];
                wall.bottom[i] = post[firstIsTop ? 1 : 0];
                tops_[at] = wall.top[i].p;
                normals[at].push_back(p.n);
                ++i;
            }
            sides_.insert(span(spot(wall.top[0].p), spot(wall.top[1].p)));
            walls.push_back(wall);
        }
        for (const auto &[at, list] : normals) {
            // Straight sides stay straight up to their end. At a mitre the other rail
            // continues as a mirror image.
            const Vec3 *axis = nullptr;
            for (const Vec3 &n : list)
                if (!axis && std::min(std::fabs(n.x), std::fabs(n.z)) < 0.01)
                    axis = &n;
            if (axis)
                normals_[at] = std::fabs(axis->x) > 0.5
                                   ? Vec3{std::copysign(1.0, axis->x), 0.0, 0.0}
                                   : Vec3{0.0, 0.0, std::copysign(1.0, axis->z)};
            else if (list.size() == 1)
                normals_[at] = {std::copysign(std::sqrt(0.5), list[0].x), 0.0,
                                std::copysign(std::sqrt(0.5), list[0].z)};
            else
                normals_[at] = unit(list[0] + list[1]);
        }
    }

    bool contains(Vec3 p) const {
        const auto it = tops_.find(spot(p));
        return it != tops_.end() && std::fabs(it->second.y - p.y) < 0.5;
    }
    bool isSide(Vec3 a, Vec3 b) const { return sides_.count(span(spot(a), spot(b))) != 0; }
    Vec3 normal(Vec3 p) const { return normals_.at(spot(p)); }
    Vec3 topNormal(Vec3 n) const {
        return unit({n.x * style_.edgeSlope, -1.0, n.z * style_.edgeSlope});
    }
    // Where the rounding of the edge at p leaves the top.
    Vec3 inner(Vec3 p, Vec3 n) const {
        return {p.x - n.x * reach_, p.y - reach_ * style_.edgeSlope, p.z - n.z * reach_};
    }

    // The outline from a to b, the same for everyone who asks and in either direction.
    std::vector<Point> outline(Vec3 a, Vec3 b) const {
        const bool backwards = spot(b) < spot(a);
        if (backwards)
            std::swap(a, b);
        const Vec3 na = normal(a), nb = normal(b);
        const double size = flatDistance(a, b);
        std::vector<Point> out;
        if (dot(na, nb) > 0.99999) {
            out.push_back({0.0, a, na});
            if (rail_ >= 0) {
                const double from = along(a, rail_), to = along(b, rail_);
                for (const double x : cutsOf(style_, rail_, from, to)) {
                    const double t = (x - from) / (to - from);
                    out.push_back({t, mixed(a, b, t), na});
                }
            }
            out.push_back({1.0, b, nb});
        } else {
            Vec3 ta{na.z, 0.0, -na.x}, tb{nb.z, 0.0, -nb.x};
            const Vec3 chord{b.x - a.x, 0.0, b.z - a.z};
            if (dot(ta, chord) < 0.0) {
                ta = ta * -1.0;
                tb = tb * -1.0;
            }
            for (int j = 0; j <= kOutline; ++j) {
                const double t = double(j) / kOutline, t2 = t * t, t3 = t2 * t;
                const double h = 2.0 * t3 - 3.0 * t2 + 1.0;
                Vec3 p = a * h + b * (1.0 - h) +
                         (ta * (t3 - 2.0 * t2 + t) + tb * (t3 - t2)) * size;
                p.y = a.y + (b.y - a.y) * t;
                const Vec3 g = chord * (6.0 * t * (1.0 - t)) +
                               (ta * (3.0 * t2 - 4.0 * t + 1.0) + tb * (3.0 * t2 - 2.0 * t)) * size;
                Vec3 n = unit({g.z, 0.0, -g.x});
                if (dot(n, na) < 0.0)
                    n = n * -1.0;
                out.push_back({t, p, n});
            }
        }
        if (backwards) {
            std::reverse(out.begin(), out.end());
            for (Point &point : out)
                point.t = 1.0 - point.t;
        }
        return out;
    }

private:
    const TableStyle &style_;
    int rail_;
    double reach_;
    std::map<Spot, Vec3> tops_, normals_;
    std::set<Span> sides_;
};

// The rounding itself and the side below it.
void addOuterSides(Builder &out, const OuterEdge &edge) {
    for (const OuterEdge::Wall &wall : edge.walls) {
        std::vector<Line> rows(kArc + 2);
        for (const OuterEdge::Point &at : edge.outline(wall.top[0].p, wall.top[1].p)) {
            const Corner top = between(wall.top[0], wall.top[1], at.t);
            const Corner bottom = between(wall.bottom[0], wall.bottom[1], at.t);
            Vec3 lower = at.p;
            lower.y += kEdgeRadius;
            const Vec3 upper = edge.inner(at.p, at.n), start = edge.topNormal(at.n);
            const Corner under = between(top, bottom, kEdgeRadius / (bottom.p.y - top.p.y));
            for (int j = 0; j <= kArc; ++j) {
                const double t = double(j) / kArc;
                Corner c = between(top, under, t);
                c.p = bend(upper, at.p, lower, t);
                c.color = mixed({kNeutral, kNeutral, kNeutral}, top.color, t);
                rows[std::size_t(j)].push_back(withNormal(c, unit(mixed(start, at.n, t))));
            }
            Corner foot = bottom;
            foot.p = {at.p.x, bottom.p.y, at.p.z};
            rows.back().push_back(withNormal(foot, at.n));
        }
        for (std::size_t j = 0; j + 1 < rows.size(); ++j)
            out.strip(rows[j], rows[j + 1], wall.polygon->skin, rows[j][0].n + rows[j + 1][0].n);
    }
}

// ------------------------------------------------------------- cushion nose

// The rail's cushion top, the cushion face and the pocket jaws meet at the nose. Each of them
// is cut back by the same amount; the face and the jaws carry the rounding.
class Nose {
public:
    explicit Nose(const TableStyle &style) : style_(style) {}

    bool on(Vec3 p, int rail) const {
        const double line = isLong(rail) ? style_.playZ : style_.playX;
        return p.y > -52.0 && p.y < -45.0 && std::fabs(across(p, rail) - side(rail) * line) < 1.0;
    }
    int railOf(Vec3 p) const {
        for (int rail = 0; rail < 4; ++rail)
            if (on(p, rail))
                return rail;
        return -1;
    }
    int railOf(Vec3 a, Vec3 b) const {
        for (int rail = 0; rail < 4; ++rail)
            if (on(a, rail) && on(b, rail))
                return rail;
        return -1;
    }

    // From the nose p towards q, going kNoseRadius away from the nose line.
    Vec3 back(Vec3 p, Vec3 q, int rail) const {
        const Vec3 d = q - p;
        const double lengthwise = isMitre(p) ? 0.5 * (d.x * d.x + d.z * d.z)
                                             : along(d, rail) * along(d, rail);
        const double wide = std::sqrt(std::max(dot(d, d) - lengthwise, 1.0));
        return p + d * (kNoseRadius / wide);
    }
    // The same up the cushion top, for those who only know the foot of the cushion.
    Vec3 up(Vec3 p, Vec3 foot, int rail) const {
        double shift = 2.0 * (along(foot, rail) - along(p, rail));
        if (std::fabs(shift) < 1.0)
            shift = 0.0;
        else if (isLong(rail) && std::fabs(p.x) < 200.0)
            shift = std::copysign(27.0, shift); // side pocket
        else if (isLong(rail) && isMitre(p))
            shift = std::copysign(55.0, shift);
        const double depth = isLong(rail) ? 56.0 : 55.0;
        return back(p,
                    onRail(rail, along(p, rail) + shift, p.y - 11.0,
                           across(p, rail) + side(rail) * depth),
                    rail);
    }

private:
    bool isMitre(Vec3 p) const {
        return std::fabs(std::fabs(p.x) - style_.playX) < 1.0 &&
               std::fabs(std::fabs(p.z) - style_.playZ) < 1.0;
    }
    const TableStyle &style_;
};

bool refineCushions(Builder &out, const TableStyle &style, const std::vector<Polygon> &polygons) {
    const Nose nose(style);
    int found = 0;
    for (const Polygon &p : polygons) {
        int rail = -1;
        std::size_t first = 0;
        for (std::size_t i = 0; p.ring.size() == 4 && rail < 0 && i < 4; ++i) {
            rail = nose.railOf(p.ring[i].p, p.ring[(i + 1) % 4].p);
            first = i;
        }
        if (rail < 0) {
            out.polygon(p);
            continue;
        }
        ++found;
        const Corner &a = p.ring[first], &b = p.ring[(first + 1) % 4];
        const Corner &footB = p.ring[(first + 2) % 4], &footA = p.ring[(first + 3) % 4];
        const Vec3 top = unit(onRail(rail, 0.0, -55.0, -11.0 * side(rail)));
        const Vec3 upA = nose.up(a.p, footA.p, rail), upB = nose.up(b.p, footB.p, rail);
        const Vec3 downA = nose.back(a.p, footA.p, rail), downB = nose.back(b.p, footB.p, rail);
        Line last;
        for (int j = 0; j <= kArc; ++j) {
            const double t = double(j) / kArc;
            // The top is lit in full and the face carries painted shade.
            Corner from = a, to = b;
            from.p = bend(upA, a.p, downA, t);
            to.p = bend(upB, b.p, downB, t);
            from.color = mixed({kNeutral, kNeutral, kNeutral}, a.color, t);
            to.color = mixed({kNeutral, kNeutral, kNeutral}, b.color, t);
            Line row = divided(style, rail, from, to);
            const Vec3 n = unit(mixed(top, p.n, t));
            for (Corner &c : row)
                c = withNormal(c, n);
            if (j > 0)
                out.strip(last, row, p.skin, last[0].n + n);
            last = std::move(row);
        }
        out.strip(last, {footA, footB}, p.skin, p.n);
    }
    return found > 0;
}

bool refineJaws(Builder &out, const TableStyle &style, const std::vector<Polygon> &polygons) {
    const Nose nose(style);
    int found = 0;
    for (const Polygon &p : polygons) {
        int rail = -1;
        std::size_t at = 0;
        for (std::size_t i = 0; p.ring.size() == 4 && rail < 0 && i < 4; ++i) {
            rail = nose.railOf(p.ring[i].p);
            at = i;
        }
        if (rail < 0) {
            out.polygon(p);
            continue;
        }
        ++found;
        const Corner &tip = p.ring[at], &far = p.ring[(at + 2) % 4];
        const Corner *top = &p.ring[(at + 3) % 4], *foot = &p.ring[(at + 1) % 4];
        if (top->p.y > foot->p.y)
            std::swap(top, foot);
        const Vec3 up = nose.up(tip.p, foot->p, rail), down = nose.back(tip.p, foot->p, rail);
        Line edge{*top};
        for (int j = 0; j <= kArc; ++j)
            edge.push_back(moved(p.ring, tip, bend(up, tip.p, down, double(j) / kArc)));
        edge.push_back(*foot);
        out.strip(edge, {far}, p.skin, p.n);
    }
    return found > 0;
}

// ------------------------------------------------------------ rails, corners

// The wood under a painted sight takes the texture next to it, mirrored. `line` is the whole
// polygon's edge, c a point on it and `middle` the centre of the piece being drawn.
Corner withoutSight(const TableStyle &style, int rail, const Line &line, Corner c, double middle) {
    const double from = along(line.front().p, rail), to = along(line.back().p, rail);
    for (const double s : sightsOf(style, rail)) {
        const double low = s - kPaint, high = s + kPaint;
        if (middle <= low || middle >= high)
            continue;
        const bool roomLeft = low - kPaint >= std::min(from, to);
        const bool roomRight = high + kPaint <= std::max(from, to);
        const double x = along(c.p, rail);
        const double source = roomLeft && (!roomRight || middle < s) ? 2.0 * low - x
                                                                     : 2.0 * high - x;
        const double t = std::clamp((source - from) / (to - from), 0.0, 1.0);
        for (int i = 0; i < 2; ++i)
            c.uv[i] = line.front().uv[i] + (line.back().uv[i] - line.front().uv[i]) * t;
        break;
    }
    return c;
}

bool isWood(const Polygon &p) {
    return p.skin.material.surface != Surface::Cushion && !p.outerSide;
}

bool surfaceHeight(const std::vector<Polygon> &polygons, Vec3 at, double &y) {
    for (const Polygon &p : polygons) {
        if (!isWood(p))
            continue;
        for (std::size_t i = 1; i + 1 < p.ring.size(); ++i) {
            const Vec3 a = p.ring[0].p, e = p.ring[i].p - a, f = p.ring[i + 1].p - a, d = at - a;
            const double det = e.x * f.z - f.x * e.z;
            if (std::fabs(det) < 1e-6)
                continue;
            const double v = (d.x * f.z - f.x * d.z) / det, w = (e.x * d.z - d.x * e.z) / det;
            if (v < -1e-6 || w < -1e-6 || v + w > 1.0 + 1e-6)
                continue;
            y = a.y + v * e.y + w * f.y;
            return true;
        }
    }
    return false;
}

// Low, rounded inlays that follow the curve of the rail. Their foot is under the wood.
void addSights(Builder &out, const TableStyle &style, int rail,
               const std::vector<Polygon> &polygons) {
    constexpr int kPoints = 24;
    struct Ring {
        double size, height, tilt;
    };
    constexpr Ring kRings[] = {
        {1.0, -1.5, 1.0}, {1.0, 0.4, 1.0}, {0.88, 1.3, 0.45}, {0.6, 1.6, 0.1}};
    Skin skin;
    skin.material.surface = kInlaySurface;
    const Vec3 color{double(style.sight[0]), double(style.sight[1]), double(style.sight[2])};
    const double edge = (isLong(rail) ? style.playZ : style.playX) + 56.0;
    const double lateral = edge + style.rails[rail].lateral;
    const auto place = [&](double a, double c, double height, Vec3 n) {
        Corner corner;
        corner.p = onRail(rail, a, 0.0, side(rail) * c);
        double y = 0.0;
        out.ok = surfaceHeight(polygons, corner.p, y) && out.ok;
        corner.p.y = y - height;
        corner.color = color;
        return withNormal(corner, unit(n));
    };
    const auto power = [](double v, double e) {
        return std::copysign(std::pow(std::fabs(v), e), v);
    };
    for (const double s : sightsOf(style, rail)) {
        std::vector<Line> rows;
        for (const Ring &ring : kRings) {
            Line row;
            for (int j = 0; j <= kPoints; ++j) {
                const double angle = 2.0 * kPi * (j % kPoints) / kPoints;
                const double u = power(std::cos(angle), 2.0 / 1.15);
                const double v = power(std::sin(angle), 2.0 / 1.15);
                const Vec3 g = unit({power(u, 0.15) / kSightAlong, 0.0,
                                     power(v, 0.15) / kSightAcross});
                row.push_back(place(s + kSightAlong * ring.size * u,
                                    lateral + kSightAcross * ring.size * v, ring.height,
                                    onRail(rail, g.x * ring.tilt, -1.0,
                                           g.z * ring.tilt * side(rail))));
            }
            rows.push_back(std::move(row));
        }
        const Corner centre = place(s, lateral, 1.7, {0.0, -1.0, 0.0});
        for (std::size_t j = 0; j < std::size_t(kPoints); ++j) {
            for (std::size_t i = 0; i + 1 < rows.size(); ++i)
                out.strip({rows[i][j], rows[i][j + 1]}, {rows[i + 1][j], rows[i + 1][j + 1]}, skin,
                          rows[i][j].n);
            out.triangle(rows.back()[j], rows.back()[j + 1], centre, skin, centre.n);
        }
    }
}

// A rail, or with rail < 0 one of the corner castings.
bool refineRail(Builder &out, const TableStyle &style, int rail, std::vector<Polygon> &polygons) {
    const OuterEdge edge(style, rail, polygons);
    const Nose nose(style);
    if (edge.walls.empty())
        return false;

    // Every nose vertex moves up the most slanted edge that leaves it, which at the ends is
    // the one shared with the jaw or with the next rail.
    std::map<Spot, Vec3> targets;
    if (rail >= 0) {
        for (const Polygon &p : polygons)
            for (std::size_t i = 0; i < p.ring.size(); ++i) {
                const Vec3 ends[2] = {p.ring[i].p, p.ring[(i + 1) % p.ring.size()].p};
                for (int k = 0; k < 2; ++k) {
                    const Vec3 a = ends[k], b = ends[1 - k];
                    if (!nose.on(a, rail) || b.y > a.y - 3.0)
                        continue;
                    const auto found = targets.emplace(spot(a), b);
                    if (std::fabs(along(b - a, rail)) >
                        std::fabs(along(found.first->second - a, rail)))
                        found.first->second = b;
                }
            }
        if (targets.empty())
            return false;
    }

    for (const Polygon &p : polygons) {
        if (p.outerSide)
            continue;
        Skin skin = p.skin;
        const bool cloth = skin.material.surface == Surface::Cushion;
        if (skin.material.surface == Surface::Rail && p.n.y > -0.85)
            skin.material.surface = Surface::RailTrim; // bevelled strip of the carom tables
        const std::size_t count = p.ring.size();
        Line ring;
        std::array<bool, 4> onEdge{};
        for (std::size_t i = 0; i < count; ++i) {
            const Corner &c = p.ring[i];
            if (edge.contains(c.p)) {
                const Vec3 n = edge.normal(c.p);
                ring.push_back(withNormal(moved(p.ring, c, edge.inner(c.p, n)), edge.topNormal(n)));
                onEdge[i] = true;
                continue;
            }
            const auto target = targets.find(spot(c.p));
            if (cloth && target != targets.end() && nose.on(c.p, rail))
                ring.push_back(moved(p.ring, c, nose.back(c.p, target->second, rail)));
            else
                ring.push_back(c);
        }

        std::array<Line, 4> edges;
        std::size_t divisions = 0, firstDivided = 4;
        for (std::size_t i = 0; i < count; ++i) {
            const std::size_t next = (i + 1) % count;
            if (onEdge[i] && onEdge[next] && edge.isSide(p.ring[i].p, p.ring[next].p)) {
                for (const OuterEdge::Point &at : edge.outline(p.ring[i].p, p.ring[next].p)) {
                    const Corner c = between(p.ring[i], p.ring[next], at.t);
                    edges[i].push_back(withNormal(moved(p.ring, c, edge.inner(at.p, at.n)),
                                                  edge.topNormal(at.n)));
                }
                edges[i].front() = ring[i];
                edges[i].back() = ring[next];
            } else if (rail >= 0) {
                const Vec3 d = ring[next].p - ring[i].p;
                if (std::fabs(along(d, rail)) > std::fabs(across(d, rail)))
                    edges[i] = divided(style, rail, ring[i], ring[next]);
            }
            if (edges[i].size() > 2) {
                ++divisions;
                firstDivided = std::min(firstDivided, i);
            }
        }

        const bool painted = rail >= 0 && skin.material.surface == Surface::Rail &&
                             skin.material.textured && count == 4 && divisions == 2 &&
                             firstDivided < 2 &&
                             edges[firstDivided].size() == edges[firstDivided + 2].size();
        if (!painted) {
            out.polygon(ring, edges, skin, p.n);
            continue;
        }
        const Line &a = edges[firstDivided];
        const Line b = reversed(edges[firstDivided + 2]);
        for (std::size_t i = 0; i + 1 < a.size(); ++i) {
            const double middle = 0.5 * (along(a[i].p, rail) + along(a[i + 1].p, rail));
            out.strip({withoutSight(style, rail, a, a[i], middle),
                       withoutSight(style, rail, a, a[i + 1], middle)},
                      {withoutSight(style, rail, b, b[i], middle),
                       withoutSight(style, rail, b, b[i + 1], middle)},
                      skin, p.n);
        }
    }
    addOuterSides(out, edge);
    if (rail >= 0)
        addSights(out, style, rail, polygons);
    return true;
}

// ----------------------------------------------------------------- pockets

// Joins loose sides into open lines.
bool chainsOf(const std::set<Span> &spans, std::vector<std::vector<Spot>> &out) {
    std::map<Spot, std::vector<Spot>> next;
    for (const Span &s : spans) {
        next[s.first].push_back(s.second);
        next[s.second].push_back(s.first);
    }
    std::set<Spot> seen;
    for (const auto &[start, neighbours] : next) {
        if (neighbours.size() != 1 || seen.count(start))
            continue;
        std::vector<Spot> chain{start};
        seen.insert(start);
        for (bool more = true; more;) {
            more = false;
            for (const Spot &s : next[chain.back()])
                if (!seen.count(s)) {
                    chain.push_back(s);
                    seen.insert(s);
                    more = true;
                    break;
                }
        }
        if (chain.size() < 3)
            return false;
        out.push_back(std::move(chain));
    }
    return !out.empty() && seen.size() == next.size();
}

// The points of a ring, continued in a straight line past both ends.
Vec3 ringPoint(const std::vector<Vec3> &ring, int i) {
    const int last = int(ring.size()) - 1;
    if (i < 0)
        return ring[0] * 2.0 - ring[1];
    if (i > last)
        return ring[std::size_t(last)] * 2.0 - ring[std::size_t(last) - 1];
    return ring[std::size_t(i)];
}

// Curve inside the polygon that touches the middle of each side. Whatever ended at the old
// polygon stays behind it, so there is nothing to patch. t runs from point i to i + 1.
Vec3 innerCurve(const std::vector<Vec3> &ring, int i, double t, Vec3 &direction) {
    const int centre = t < 0.5 ? i : i + 1;
    const double u = t < 0.5 ? t + 0.5 : t - 0.5;
    const Vec3 a = ringPoint(ring, centre - 1), b = ringPoint(ring, centre),
               c = ringPoint(ring, centre + 1);
    direction = (b - a) * (1.0 - u) + (c - b) * u;
    return a * (0.5 * (1.0 - u) * (1.0 - u)) + b * (0.5 + u * (1.0 - u)) + c * (0.5 * u * u);
}

// Curve through the points.
Vec3 outerCurve(const std::vector<Vec3> &ring, int i, double t) {
    const Vec3 a = ringPoint(ring, i - 1), b = ringPoint(ring, i), c = ringPoint(ring, i + 1),
               d = ringPoint(ring, i + 2);
    const double t2 = t * t, t3 = t2 * t, h = 2.0 * t3 - 3.0 * t2 + 1.0;
    return b * h + c * (1.0 - h) + (c - a) * (0.5 * (t3 - 2.0 * t2 + t)) +
           (d - b) * (0.5 * (t3 - t2));
}

// Cross-section of a pocket lip, from its foot outside, under the rail, over the crown and
// into the pocket.
struct Lip {
    Vec3 foot, inner; // y is where the section starts and ends
    double crownY, crownWidth;
    Vec3 footColor, crownColor, innerColor;
    double uv[2];
};
Line sectionOf(const Lip &lip) {
    Line out;
    const Vec3 inwards = unit({lip.inner.x - lip.foot.x, 0.0, lip.inner.z - lip.foot.z});
    const double rise = flatDistance(lip.foot, lip.inner) - lip.crownWidth;
    const auto add = [&](double x, double y, double nx, double ny, Vec3 color) {
        Corner c;
        c.p = {lip.foot.x + inwards.x * x, y, lip.foot.z + inwards.z * x};
        c.uv[0] = lip.uv[0];
        c.uv[1] = lip.uv[1];
        c.color = color;
        out.push_back(withNormal(c, unit({inwards.x * nx, ny, inwards.z * nx})));
    };
    const auto inverse = [](double v) { return 1.0 / std::max(v, 1e-3); };
    for (int j = 0; j <= 4; ++j) {
        const double s = std::sin(kPi / 8.0 * j), c = std::cos(kPi / 8.0 * j);
        add(rise * (1.0 - c), lip.foot.y + (lip.crownY - lip.foot.y) * s, -c * inverse(rise),
            -s * inverse(lip.foot.y - lip.crownY),
            mixed(lip.footColor, lip.crownColor, std::min(1.0, j / 3.0)));
    }
    for (int j = 1; j <= 3; ++j) {
        const double s = std::sin(kPi / 6.0 * j), c = std::cos(kPi / 6.0 * j);
        add(rise + lip.crownWidth * s, lip.crownY + (lip.inner.y - lip.crownY) * (1.0 - c),
            s * inverse(lip.crownWidth), -c * inverse(lip.inner.y - lip.crownY),
            mixed(lip.crownColor, lip.innerColor, j / 3.0));
    }
    return out;
}

void addLip(Builder &out, const std::vector<Line> &sections, const Skin &skin) {
    for (std::size_t i = 0; i + 1 < sections.size(); ++i)
        for (std::size_t j = 0; j + 1 < sections[i].size(); ++j)
            out.strip({sections[i][j], sections[i + 1][j]},
                      {sections[i][j + 1], sections[i + 1][j + 1]}, skin,
                      sections[i][j].n + sections[i][j + 1].n);
}

// Closes the end of a lip where it meets the cushion.
void addLipEnd(Builder &out, const Line &section, const Line &neighbour, const Skin &skin) {
    Vec3 facing = section.back().p - neighbour.back().p;
    facing.y = 0.0;
    facing = unit(facing);
    Line edge = section;
    for (Corner &c : edge) {
        c.color = c.color * 0.6;
        c = withNormal(c, facing);
    }
    Corner base = edge.back();
    base.p.y = edge.front().p.y;
    base.color = {};
    out.strip(edge, {base}, skin, facing);
}

double spotDistance(Spot a, Spot b) {
    return std::hypot(double(a.first - b.first), double(a.second - b.second));
}

// The metal rims, which are sloping rings of polygons with their crown at the pocket.
bool refineRims(Builder &out, const std::vector<Polygon> &polygons) {
    double crown = 1e9;
    for (const Polygon &p : polygons)
        for (const Corner &c : p.ring)
            crown = std::min(crown, c.p.y);
    std::set<Span> inner, outer;
    std::map<Spot, Corner> corners;
    for (const Polygon &p : polygons)
        for (std::size_t i = 0; i < p.ring.size(); ++i) {
            const Corner &a = p.ring[i], &b = p.ring[(i + 1) % p.ring.size()];
            corners[spot(a.p)] = a;
            const bool highA = a.p.y < crown + 1.0, highB = b.p.y < crown + 1.0;
            if (highA && highB)
                inner.insert(span(spot(a.p), spot(b.p)));
            else if (!highA && !highB)
                outer.insert(span(spot(a.p), spot(b.p)));
        }
    std::vector<std::vector<Spot>> insides, outsides;
    if (!chainsOf(inner, insides) || !chainsOf(outer, outsides) ||
        insides.size() != outsides.size())
        return false;
    const Skin &skin = polygons.front().skin;
    for (const std::vector<Spot> &inside : insides) {
        std::vector<Spot> outside;
        double nearest = 1e9;
        for (std::vector<Spot> candidate : outsides)
            for (int turn = 0; turn < 2; ++turn) {
                const double d = spotDistance(candidate.front(), inside.front()) +
                                 spotDistance(candidate.back(), inside.back());
                if (d < nearest) {
                    nearest = d;
                    outside = candidate;
                }
                std::reverse(candidate.begin(), candidate.end());
            }
        if (outside.size() != inside.size() || nearest > 60.0)
            return false;
        std::vector<Vec3> innerRing, outerRing;
        for (std::size_t i = 0; i < inside.size(); ++i) {
            innerRing.push_back(corners[inside[i]].p);
            outerRing.push_back(corners[outside[i]].p);
        }
        std::vector<Line> sections;
        for (std::size_t i = 0; i + 1 < inside.size(); ++i)
            for (int j = i == 0 ? 0 : 1; j <= kRing; ++j) {
                const double t = double(j) / kRing;
                Vec3 direction;
                Lip lip{};
                lip.inner = innerCurve(innerRing, int(i), t, direction);
                lip.foot = outerCurve(outerRing, int(i), t);
                lip.crownWidth = std::min(0.35 * flatDistance(lip.inner, lip.foot), kLipDepth);
                lip.foot.y += 3.0;
                lip.crownY = crown;
                lip.inner.y = crown + kLipDepth;
                lip.crownColor = mixed(corners[inside[i]].color, corners[inside[i + 1]].color, t);
                lip.footColor = lip.crownColor * 0.25;
                lip.innerColor = lip.crownColor * 0.5;
                sections.push_back(sectionOf(lip));
            }
        addLip(out, sections, skin);
        addLipEnd(out, sections.front(), sections[1], skin);
        addLipEnd(out, sections.back(), sections[sections.size() - 2], skin);
    }
    return true;
}

// The pocket walls. On the tables without metal rims the lining also gets a low bead where it
// folds over the wood.
bool refineLiners(Builder &out, const TableStyle &style, const std::vector<Polygon> &polygons) {
    double bottom = -1e9;
    for (const Polygon &p : polygons)
        for (const Corner &c : p.ring)
            bottom = std::max(bottom, c.p.y);
    std::set<Spot> ringSpots;
    for (const Polygon &p : polygons)
        for (const Corner &c : p.ring)
            if (c.p.y > bottom - 1.0)
                ringSpots.insert(spot(c.p));

    struct Post {
        bool set = false;
        Corner top, bottom;
    };
    struct Wall {
        Skin skin;
        std::map<Spot, Post> posts;
    };
    std::map<Span, Wall> walls;
    std::set<Span> spans;
    for (const Polygon &p : polygons) {
        std::set<Spot> spots;
        double lowest = -1e9;
        for (const Corner &c : p.ring) {
            spots.insert(spot(c.p));
            lowest = std::max(lowest, c.p.y);
        }
        const bool wall = spots.size() == 2 && ringSpots.count(*spots.begin()) &&
                          ringSpots.count(*spots.rbegin());
        if (!wall) {
            // The rim now closes its own ends.
            if (!style.rims || lowest > -57.0)
                out.polygon(p);
            continue;
        }
        const Span at{*spots.begin(), *spots.rbegin()};
        spans.insert(at);
        Wall &w = walls[at];
        w.skin = p.skin;
        for (const Corner &c : p.ring) {
            Post &post = w.posts[spot(c.p)];
            if (!post.set || c.p.y < post.top.p.y)
                post.top = c;
            if (!post.set || c.p.y > post.bottom.p.y)
                post.bottom = c;
            post.set = true;
        }
    }
    std::vector<std::vector<Spot>> chains;
    if (!chainsOf(spans, chains))
        return false;
    for (const std::vector<Spot> &chain : chains) {
        std::vector<Vec3> ring;
        Vec3 centre;
        double total = 0.0;
        for (std::size_t i = 0; i < chain.size(); ++i) {
            const Span at = i + 1 < chain.size() ? span(chain[i], chain[i + 1])
                                                 : span(chain[i - 1], chain[i]);
            ring.push_back(walls[at].posts[chain[i]].top.p);
            centre = centre + ring.back() * (1.0 / double(chain.size()));
            if (i > 0)
                total += flatDistance(ring[i - 1], ring[i]);
        }
        double before = 0.0;
        for (std::size_t i = 0; i + 1 < chain.size(); ++i) {
            Wall &w = walls[span(chain[i], chain[i + 1])];
            const Post &a = w.posts[chain[i]], &b = w.posts[chain[i + 1]];
            const double size = flatDistance(ring[i], ring[i + 1]);
            Line upper, lower;
            std::vector<Line> sections;
            for (int j = 0; j <= kRing; ++j) {
                const double t = double(j) / kRing;
                Vec3 direction;
                const Vec3 p = innerCurve(ring, int(i), t, direction);
                Vec3 outwards = unit({direction.z, 0.0, -direction.x});
                if (dot(outwards, Vec3{p.x - centre.x, 0.0, p.z - centre.z}) < 0.0)
                    outwards = outwards * -1.0;
                const Corner top = between(a.top, b.top, t), foot = between(a.bottom, b.bottom, t);
                // The bead grows out of the ends, where it would meet the cushions.
                const double reached = before + size * t;
                const double end = std::clamp(std::min(reached, total - reached) / 30.0, 0.0, 1.0);
                const double k = end * end * (3.0 - 2.0 * end);
                const double start = style.rims ? p.y + kLipDepth : p.y + 3.0 * k;
                Corner high = between(top, foot, (start - p.y) / (bottom - p.y)), low = foot;
                high.color = top.color;
                high.p = {p.x, start, p.z};
                low.p = {p.x, bottom, p.z};
                upper.push_back(withNormal(high, outwards * -1.0));
                lower.push_back(withNormal(low, outwards * -1.0));
                if (style.rims)
                    continue;
                Lip lip{};
                lip.foot = p + outwards * (10.0 * k + 1e-3);
                lip.foot.y = p.y + 4.0 * k;
                lip.inner = {p.x, start, p.z};
                lip.crownY = p.y - 3.5 * k;
                lip.crownWidth = 4.0 * k;
                lip.footColor = top.color * 0.6;
                lip.crownColor = lip.innerColor = top.color;
                lip.uv[0] = top.uv[0];
                lip.uv[1] = top.uv[1];
                sections.push_back(sectionOf(lip));
            }
            out.strip(upper, lower, w.skin, upper[0].n + upper.back().n);
            if (!sections.empty()) {
                Skin bead = w.skin;
                bead.material.surface = Surface::PocketTrim;
                addLip(out, sections, bead);
            }
            before += size;
        }
    }
    return true;
}

} // namespace

bool refineTableMesh(Mesh &mesh, std::uint32_t type, int part) {
    const TableStyle *style = styleOf(type);
    if (!style || part < 0)
        return false;
    std::vector<Polygon> polygons;
    if (!readPolygons(mesh, polygons))
        return false;
    Builder out;
    bool done = false;
    const int firstRail = style->pockets ? 7 : 1;
    if (part == 0)
        done = refineCushions(out, *style, polygons);
    else if (part >= firstRail && part < firstRail + 4)
        done = refineRail(out, *style, part - firstRail, polygons);
    else if (!style->pockets)
        return false;
    else if (part <= 6)
        done = refineJaws(out, *style, polygons);
    else if (part == 11)
        done = refineLiners(out, *style, polygons);
    else if (part == 12 && style->rims)
        done = refineRims(out, polygons);
    else if (part >= (style->rims ? 15 : 14) && part < (style->rims ? 19 : 18))
        done = refineRail(out, *style, -1, polygons);
    return done && out.finish(mesh);
}

} // namespace billiards::native
