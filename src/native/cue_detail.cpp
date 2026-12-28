// Native cue detail for Backstreet Billiards, by djultra64.
//
// The cue lies along z: the centre of the tip is the origin and the butt ends at -1895. The
// game builds it from six eight-sided sections. Each one has its own palette and 16 rows of
// texture, which go four times around the cue.
#include "cue_detail.hpp"
#include "room_shapes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <vector>

namespace billiards::native {
namespace {

using namespace shapes;

constexpr int kSides = 8;     // of the original
constexpr int kSegments = 48; // of the new one; a multiple of kSides
constexpr double kTipEnd = 0, kButtEnd = -1895;

struct Section {
    double z0, z1; // towards the tip, towards the butt
    double r0, r1;
    int u0, u1; // texture columns at both ends; the last one is never drawn
    int row;    // first of its 16 rows
};
constexpr Section kSections[] = {
    {-3, -337, 10, 13, 0, 43, 216},     {-337, -670, 13, 17, 44, 83, 216},
    {-670, -1003, 17, 20, 0, 43, 232},  {-1003, -1337, 20, 23, 0, 47, 184},
    {-1337, -1698, 23, 26, 0, 47, 200}, {-1698, -1889, 26, 28, 44, 67, 232},
};
constexpr int kCount = int(std::size(kSections));

// What the texture paints along the cue. Every band samples its own columns only, so that its
// edges are sharp however close the camera gets.
struct Band {
    int section;
    int first, last; // columns
    double raise;    // over the original taper
    double seam;     // depth of the joint before it
    Surface surface;
};
constexpr Band kBands[] = {
    {0, 0, 1, 0, 0, kCueTipSurface}, // see kTip
    {0, 2, 4, 0, 0.3, kCueFerruleSurface},
    {0, 5, 42, 0, 0.25, Surface::Cue},
    {1, 44, 82, 0, 0, Surface::Cue},
    {2, 0, 33, 0, 0, Surface::Cue},
    // Joint: light rings between dark ones.
    {2, 34, 34, -0.4, 0, Surface::Cue},
    {2, 35, 35, 0.2, 0, kCueJointSurface},
    {2, 36, 36, -0.4, 0, Surface::Cue},
    {2, 37, 39, 0.3, 0, kCueJointSurface},
    {2, 40, 40, -0.4, 0, Surface::Cue},
    {2, 41, 41, 0.2, 0, kCueJointSurface},
    {2, 42, 42, -0.4, 0, Surface::Cue},
    // Points and wrap.
    {3, 0, 46, 0, 0, Surface::Cue},
    {4, 0, 46, 0, 0.3, kCueWrapSurface},
    // Butt: two wooden rings and a white one.
    {5, 44, 45, 0, 0.3, Surface::Cue},
    {5, 46, 49, 0, 0, Surface::Cue},
    {5, 50, 50, 0, 0, Surface::Cue},
    {5, 51, 51, 0, 0, Surface::Cue},
    {5, 52, 52, 0, 0, Surface::Cue},
    {5, 53, 56, 0, 0, Surface::Cue},
    {5, 57, 58, 0, 0, Surface::Cue},
    {5, 59, 65, 0, 0, Surface::Cue},
    {5, 66, 66, 0, 0.5, kCueBumperSurface}, // see kBumper
};

struct Stop {
    double z, radius;
    double shade;
};
// Rounded ends, inside the length of the original. They join on to the bands next to them.
constexpr Stop kTip[] = {{0, 0, 1},         {-0.26, 2.5, 1},    {-0.98, 4.8, 1},
                         {-2.07, 6.8, 1},   {-3.26, 8.3, 1},    {-4.19, 9.2, 1},
                         {-5.6, 9.8, 1},    {-7.6, 10.05, 1},   {-14.05, 10.1, 1}};
constexpr Stop kBumper[] = {{-1877.3, 27.9, 1}, {-1885.5, 27.9, 1}, {-1888.6, 27.2, 1},
                            {-1891, 25.2, 1},   {-1892.9, 21, 1},   {-1894.1, 14.5, 1},
                            {-1894.8, 7, 1},    {-1895, 0, 1}};

double along(const Section &s, double z) { return (z - s.z0) / (s.z1 - s.z0); }
double radiusAt(const Section &s, double z) { return s.r0 + (s.r1 - s.r0) * along(s, z); }

// ---------------------------------------------------------------------------
// Recognising the cue

struct Cue {
    Material material[kCount];
    Color light[kCount + 1][kSides]; // painted at both ends of every section, from the top
    unsigned corners[kCount + 1] = {}; // found so far, a bit each
};

// The corner's place around the cue, or -1 when it is not on the ring.
int cornerOf(Vec3 p, double radius) {
    const double x = std::fabs(p.x), y = std::fabs(p.y), half = radius * std::sqrt(0.5);
    const bool straight = (x == radius && y == 0.0) || (x == 0.0 && y == radius);
    const bool diagonal = x == y && std::fabs(x - half) < 1.0;
    if (!straight && !diagonal)
        return -1;
    return int(std::lround(std::atan2(p.x, -p.y) / (kPi / 4))) & (kSides - 1);
}

bool readSide(const Material &material, const Vertex *v, int index, Cue &cue) {
    const Section &s = kSections[index];
    for (int i = 0; i < 3; ++i) {
        const Vec3 p = load(v[i].position);
        const bool end = p.z == s.z1;
        const int corner = cornerOf(p, end ? s.r1 : s.r0);
        if (corner < 0 || v[i].uv[0] != float(end ? s.u1 : s.u0) || v[i].uv[1] < float(s.row) ||
            v[i].uv[1] > float(s.row + 15))
            return false;
        cue.light[index + int(end)][corner] = {double(v[i].color[0]), double(v[i].color[1]),
                                               double(v[i].color[2])};
        cue.corners[index + int(end)] |= 1u << corner;
    }
    cue.material[index] = material;
    return true;
}

// Every triangle has to be one of the 96 of the sides or the 16 of the ends.
bool recognise(const Mesh &mesh, Cue &cue) {
    int sides[kCount] = {}, tip = 0, butt = 0;
    for (const Batch &batch : mesh.batches) {
        const Material &m = batch.material;
        if (!m.textured || m.raw || m.lit || m.semi >= 0 || batch.count % 3 != 0 ||
            std::size_t(batch.first) + batch.count > mesh.vertices.size())
            return false;
        for (std::uint32_t i = 0; i < batch.count; i += 3) {
            const Vertex *v = &mesh.vertices[batch.first + i];
            const auto [low, high] =
                std::minmax({v[0].position[2], v[1].position[2], v[2].position[2]});
            if (high == float(kTipEnd) && low == float(kSections[0].z0)) {
                ++tip;
                continue;
            }
            if (low == float(kButtEnd) && high == float(kSections[kCount - 1].z1)) {
                ++butt;
                continue;
            }
            int index = 0;
            while (index < kCount &&
                   (high != float(kSections[index].z0) || low != float(kSections[index].z1)))
                ++index;
            if (index == kCount || (sides[index] && !(cue.material[index] == m)) ||
                !readSide(m, v, index, cue))
                return false;
            ++sides[index];
        }
    }
    return tip == kSides && butt == kSides &&
           std::all_of(std::begin(sides), std::end(sides),
                       [](int n) { return n == 2 * kSides; }) &&
           std::all_of(std::begin(cue.corners), std::end(cue.corners),
                       [](unsigned bits) { return bits == (1u << kSides) - 1; });
}

// ---------------------------------------------------------------------------
// The round cue

// The painted light, smooth around the cue. It fades to its mean at the centre of the ends.
Color lightAt(const Cue &cue, double z, double radius, int step) {
    int index = 0;
    while (index + 1 < kCount && z < kSections[index].z1)
        ++index;
    const Section &s = kSections[index];
    const double t = std::clamp(along(s, z), 0.0, 1.0);
    std::array<Color, kSides> ring;
    Color low{255, 255, 255}, high{0, 0, 0}, mean{0, 0, 0};
    for (int i = 0; i < kSides; ++i) {
        ring[std::size_t(i)] = mix(cue.light[index][i], cue.light[index + 1][i], t);
        for (std::size_t k = 0; k < 3; ++k) {
            const double value = ring[std::size_t(i)][k];
            low[k] = std::min(low[k], value);
            high[k] = std::max(high[k], value);
            mean[k] += value / kSides;
        }
    }
    constexpr int kPerSide = kSegments / kSides;
    const int corner = step / kPerSide;
    const double f = double(step % kPerSide) / kPerSide;
    const auto at = [&](int i) -> const Color & {
        return ring[std::size_t((corner + i) & (kSides - 1))];
    };
    Color out;
    for (std::size_t k = 0; k < 3; ++k) { // Catmull-Rom
        const double a = at(-1)[k], b = at(0)[k], c = at(1)[k], d = at(2)[k];
        const double value =
            b + 0.5 * f * (c - a + f * (2 * a - 5 * b + 4 * c - d + f * (3 * (b - c) + d - a)));
        out[k] = std::clamp(value, low[k], high[k]);
    }
    return mix(out, mean, std::clamp(1.0 - radius / (0.9 * radiusAt(s, z)), 0.0, 1.0));
}

void addBand(Editor &out, const Cue &cue, const Band &band, const std::vector<Stop> &stops) {
    const Section &s = kSections[band.section];
    Material material = cue.material[band.section];
    material.surface = band.surface;
    material.shaded = true;
    std::vector<Ring> rings; // shapes' profiles run downwards; this one, away from the tip
    for (const Stop &stop : stops)
        rings.push_back({-stop.z, stop.radius});
    for (std::size_t i = 0; i + 1 < rings.size(); ++i) {
        const Slope flat{rings[i + 1].y - rings[i].y, rings[i].radius - rings[i + 1].radius};
        // `v` is given by the segment, because the rows start again within the cue.
        const auto corner = [&](std::size_t ring, int step, double v) {
            Slope n = slopeAt(rings, ring);
            const double size = std::hypot(n.x, n.y) * std::hypot(flat.x, flat.y);
            if (size == 0.0 || (n.x * flat.x + n.y * flat.y) / size < 0.8)
                n = flat;
            const Stop &stop = stops[ring];
            if (stop.radius == 0.0)
                n = {0.0, ring == 0 ? -1.0 : 1.0};
            const double angle = 2.0 * kPi * step / kSegments; // from the top towards +x
            const double x = std::sin(angle), y = -std::cos(angle);
            const Color light = lightAt(cue, stop.z, stop.radius, step % kSegments);
            Vertex vertex{};
            store(vertex.position, {x * stop.radius, y * stop.radius, stop.z});
            store(vertex.normal, unit({x * n.x, y * n.x, -n.y}));
            vertex.uv[0] = float(s.u0 + (s.u1 - s.u0) * std::clamp(along(s, stop.z), 0.0, 1.0));
            vertex.uv[1] = float(v);
            for (std::size_t k = 0; k < 3; ++k)
                vertex.color[k] = toByte(light[k] * stop.shade);
            vertex.color[3] = 255;
            vertex.uvMin[0] = std::uint8_t(band.first);
            vertex.uvMax[0] = std::uint8_t(band.last);
            vertex.uvMin[1] = std::uint8_t(s.row);
            vertex.uvMax[1] = std::uint8_t(s.row + 15);
            return vertex;
        };
        // As in the model, the rows run backwards and start again at every other corner.
        constexpr int kTurn = kSegments / 4;
        for (int k = 0; k < kSegments; ++k) {
            const int place = (k + kTurn / 2) % kTurn;
            const double v0 = s.row + 15.5 - 16.0 * place / kTurn, v1 = v0 - 16.0 / kTurn;
            out.fan(material, {corner(i, k, v0), corner(i, k + 1, v1), corner(i + 1, k + 1, v1),
                               corner(i + 1, k, v0)});
        }
    }
}

// Follows the taper, with a small bevel where it stands out from what is next to it.
std::vector<Stop> bandStops(int index) {
    constexpr double kBevel = 0.6, kDim = 0.6;
    const Band &band = kBands[index], &before = kBands[index - 1], &after = kBands[index + 1];
    const Section &s = kSections[band.section];
    const auto edge = [&](double column) { // texel centres are whole numbers
        return s.z0 + (s.z1 - s.z0) * (column - s.u0) / (s.u1 - s.u0);
    };
    const double z0 = before.section == band.section ? edge(band.first - 0.5) : s.z0;
    const double z1 = after.section == band.section ? edge(band.last + 0.5) : s.z1;
    const double low0 = std::min(before.raise, band.raise) - band.seam;
    const double low1 = std::min(after.raise, band.raise) - after.seam;
    std::vector<Stop> stops;
    if (low0 < band.raise)
        stops.push_back({z0, radiusAt(s, z0) + low0, kDim});
    const double from = low0 < band.raise ? z0 - kBevel : z0;
    const double to = low1 < band.raise ? z1 + kBevel : z1;
    stops.push_back({from, radiusAt(s, from) + band.raise, 1});
    stops.push_back({to, radiusAt(s, to) + band.raise, 1});
    if (low1 < band.raise)
        stops.push_back({z1, radiusAt(s, z1) + low1, kDim});
    return stops;
}

} // namespace

void refineCueMesh(Mesh &mesh) {
    Cue cue;
    if (!recognise(mesh, cue))
        return;
    Editor editor(mesh);
    editor.groups.clear();
    constexpr int kLast = int(std::size(kBands)) - 1;
    std::vector<Stop> tip(std::begin(kTip), std::end(kTip));
    tip.push_back(bandStops(1).front());
    std::vector<Stop> bumper(std::begin(kBumper), std::end(kBumper));
    bumper.insert(bumper.begin(), bandStops(kLast - 1).back());
    addBand(editor, cue, kBands[0], tip);
    for (int i = 1; i < kLast; ++i)
        addBand(editor, cue, kBands[i], bandStops(i));
    addBand(editor, cue, kBands[kLast], bumper);
    editor.write(mesh);
}

} // namespace billiards::native
