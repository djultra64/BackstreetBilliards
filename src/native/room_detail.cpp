// Native room detail for Backstreet Billiards, by djultra64.
//
// Measurements in "texels" are columns and rows counted on the painted wall, where texel k
// covers k to k + 1. The renderer puts texel centres on whole coordinates, hence the half
// texel in every conversion to units.
#include "room_detail.hpp"
#include "room_shapes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <utility>
#include <vector>

namespace billiards::native {
namespace {

using namespace shapes;

constexpr double kTexel = 1334.0 / 63.0; // units, for nearly all of the room

// ---------------------------------------------------------------------------
// The bar: shelves and bottles

struct Bottle {
    double center, body, neck;           // column and half widths
    double top, neckEnd, shoulderEnd;    // rows
};
struct ShelfRow {
    int base; // the row the bottles stand on; the board takes three
    std::vector<Bottle> bottles;
};

const std::vector<ShelfRow> &shelfRows() {
    static const std::vector<ShelfRow> rows = {
        {33,
         {{10.5, 3.5, 1.5, 10, 17, 19.5},
          {21.5, 3.5, 1.5, 10, 15, 21},
          {32, 4, 1.6, 13, 18, 21.5},
          {43, 4, 1.4, 7, 16, 23},
          {53, 3.3, 1.4, 10, 17, 19.5}}},
        {68,
         {{6, 4, 1.4, 46, 52, 55.5},
          {16.8, 3.7, 1.5, 47, 52, 55.5},
          {27.5, 3.5, 1.4, 41, 47, 56},
          {38, 3.2, 1.5, 44, 49, 54},
          {47.3, 3.5, 1.5, 44, 50, 53},
          {58, 4, 1.3, 47, 52, 55.5}}},
        {102,
         {{6.4, 3.4, 1.4, 78, 84, 89},
          {17.5, 3.5, 1.5, 81, 87, 90},
          {26.2, 3.3, 1.3, 78, 84, 89},
          {36.2, 3.2, 1.3, 78, 84, 89},
          {46.8, 3.2, 1.3, 76, 84, 91},
          {57.4, 3.0, 1.4, 76, 84, 91}}},
    };
    return rows;
}

constexpr double kNicheBack = -8444, kNicheFront = -8000;
constexpr double kNicheInner = 333, kNicheOuter = 1667; // distances from the middle
constexpr double kShelfDepth = 420;

// Rows run through the three textures of the niche. The first has taller texels.
double shelfY(double row) {
    row -= 0.5;
    if (row < 31)
        return -2111 + row * 750 / 31;
    return row < 94 ? -1361 + (row - 31) * 1333 / 63 : -28 + (row - 94) * kTexel;
}
// Both niches show the same art, mirrored.
double shelfZ(double column, int side) {
    return side * (kNicheOuter - (column - 0.5) * kTexel);
}

void addBottle(Editor &out, const Canvas &wall, int side, const Bottle &b, int base, int place) {
    // Cover the painted bottle with the columns beside it.
    const double low = std::floor(b.center - b.body + 0.25);
    const double high = std::ceil(b.center + b.body + 0.25);
    const double middle = (low + high) * 0.5;
    const double halves[2][3] = {{low - 0.5, middle, low - 0.5}, {middle, high + 0.5, high + 1.5}};
    for (const auto &half : halves) {
        const auto corner = [&](double column, double row) {
            return ArtPoint{wall.at(shelfZ(column, side), shelfY(row), kPatchDepth),
                            {1, 0, 0},
                            shelfZ(half[2], side),
                            shelfY(row),
                            1.0};
        };
        wall.add(out, Surface::Wall,
                 {corner(half[0], b.top - 1), corner(half[1], b.top - 1), corner(half[1], base),
                  corner(half[0], base)},
                 nullptr);
    }

    // Half widths by row: lip, neck, shoulder, body and foot.
    std::vector<std::pair<double, double>> shape = {{b.top, b.neck * 0.55},
                                                    {b.top + 0.25, b.neck * 1.05},
                                                    {b.top + 1.6, b.neck * 1.05},
                                                    {b.top + 1.7, b.neck * 0.9}};
    const double neck = b.neck * 0.95;
    if (b.neckEnd > b.top + 2)
        shape.push_back({b.neckEnd, neck});
    for (int i = 1; i <= 5; ++i) {
        const double t = i / 5.0;
        shape.push_back({b.neckEnd + (b.shoulderEnd - b.neckEnd) * t,
                         neck + (b.body - neck) * std::pow(std::sin(t * kPi / 2), 1.6)});
    }
    shape.push_back({base - 1.0, b.body});
    shape.push_back({base - 0.25, b.body * 0.96});
    shape.push_back({double(base), b.body * 0.86});
    std::vector<Ring> rings;
    for (const auto &[row, width] : shape)
        rings.push_back({shelfY(row), width * kTexel});

    // Not quite in line, like on a real shelf.
    const double depth = 185 + (place * 2 % 5 - 2) * 11, z = shelfZ(b.center, side);
    constexpr int kSegments = 20;
    for (std::size_t i = 0; i + 1 < rings.size(); ++i) {
        if (rings[i + 1].y - rings[i].y < 0.01)
            continue;
        const double width = std::max(shape[i].second, shape[i + 1].second);
        const double za = shelfZ(double(std::lround(b.center - width)), side);
        const double zb = shelfZ(double(std::lround(b.center + width)), side);
        const Rect limit{std::min(za, zb), std::max(za, zb), shelfY(b.top), shelfY(base)};
        const auto corner = [&](std::size_t ring, int step) {
            const Slope n = slopeAt(rings, ring);
            const double angle = 2.0 * kPi * step / kSegments;
            const double c = std::cos(angle), s = std::sin(angle), r = rings[ring].radius;
            return ArtPoint{wall.at(z + r * s, rings[ring].y, depth + r * c),
                            wall.direction(n.x * s, n.y, n.x * c),
                            z + r * s * 0.98,
                            rings[ring].y,
                            1.02 + 0.16 * c};
        };
        for (int k = 0; k < kSegments; ++k)
            wall.add(out, kBottleSurface,
                     {corner(i, k), corner(i, k + 1), corner(i + 1, k + 1), corner(i + 1, k)},
                     &limit);
    }
}

void addShelf(Editor &out, const Canvas &wall, int side, int row) {
    const double z0 = std::min(side * kNicheInner, side * kNicheOuter);
    const double z1 = std::max(side * kNicheInner, side * kNicheOuter);
    const double top = shelfY(row), bottom = shelfY(row + 3), edge = 5;
    const double middle = shelfY(row + 1.5), lower = shelfY(row + 2.5);
    const Rect limit{z0, z1, top, bottom};
    const struct {
        double depthA, yA, depthB, yB;
        double showA, showB; // heights on the wall
        double normalY, normalDepth, shade;
    } strips[] = {
        {0, top, kShelfDepth - edge, top, middle, middle, -1, 0, 0.66},
        {kShelfDepth - edge, top, kShelfDepth, top + edge, middle, middle, -1, 1, 1.15},
        {kShelfDepth, top + edge, kShelfDepth, bottom - edge, middle, lower, 0, 1, 1.1},
        {kShelfDepth, bottom - edge, kShelfDepth - edge, bottom, lower, lower, 1, 1, 0.7},
        {kShelfDepth - edge, bottom, 0, bottom, lower, lower, 1, 0, 0.42},
    };
    for (const auto &s : strips) {
        const Vec3 n = wall.direction(0, s.normalY, s.normalDepth);
        wall.add(out, kShelfSurface,
                 {{wall.at(z0, s.yA, s.depthA), n, z0, s.showA, s.shade},
                  {wall.at(z1, s.yA, s.depthA), n, z1, s.showA, s.shade},
                  {wall.at(z1, s.yB, s.depthB), n, z1, s.showB, s.shade},
                  {wall.at(z0, s.yB, s.depthB), n, z0, s.showB, s.shade}},
                 &limit);
    }
}

// Slim metal posts where the niche meets the wall. `away` points out of the niche.
void addNicheTrim(Editor &out, double z, double away) {
    const double x0 = kNicheFront, x1 = kNicheFront + 16, z1 = z + away * 26;
    const Color foot = rgb(0x141212);
    const struct {
        double xa, za, xb, zb;
        Vec3 normal;
        std::uint32_t color;
    } faces[] = {{x0, z, x1, z, {0, 0, -away}, 0x2C2828},
                 {x1, z, x1, z1, {1, 0, 0}, 0x5A5452},
                 {x1, z1, x0, z1, {0, 0, away}, 0x3A3634}};
    for (const auto &f : faces)
        addPlain(out, kMetalSurface,
                 {{{f.xa, -2111, f.za}, f.normal, rgb(f.color)},
                  {{f.xb, -2111, f.zb}, f.normal, rgb(f.color)},
                  {{f.xb, 1306, f.zb}, f.normal, foot},
                  {{f.xa, 1306, f.za}, f.normal, foot}});
}

void addShelves(Editor &out) {
    const Canvas wall(out, Canvas::Facing::X, kNicheBack, 1);
    for (int side : {-1, 1})
        if (!wall.shows(side * 1000, -1700, 0x7C7D, 0x0E) ||
            !wall.shows(side * 1000, -700, 0x7C7E, 0x1E) ||
            !wall.shows(side * 1000, 600, 0x7C7F, 0x0E))
            return;
    for (int side : {-1, 1}) {
        for (const ShelfRow &row : shelfRows()) {
            int place = 0;
            for (const Bottle &bottle : row.bottles)
                addBottle(out, wall, side, bottle, row.base, place++);
            addShelf(out, wall, side, row.base);
        }
        addNicheTrim(out, side * kNicheInner, -side);
        addNicheTrim(out, side * kNicheOuter, side);
    }
}

// ---------------------------------------------------------------------------
// The bar: counter

void addCounter(Editor &out) {
    const Canvas front(out, Canvas::Facing::X, -6667, 1);
    for (double z : {-1800.0, -600.0, 600.0, 1800.0})
        if (!front.shows(z, 600, 0x7D3B, 0x1E))
            return;

    constexpr int kPanels = 6;
    constexpr double kWidth = 4666.0 / kPanels, kGap = 62;
    for (int i = 0; i < kPanels; ++i) {
        const double z = -2333 + kWidth * i;
        const Rect r{z + kGap, z + kWidth - kGap, 78, 880};
        const Rect inner{r.h0 + 34, r.h1 - 34, r.y0 + 34, r.y1 - 34};
        addSteps(out, front, kLacquerSurface, {{r, 0}, {r, 10}, {inner, 30}},
                 {{1.55, 0.55, 0.8, 0.8}}, nullptr);
        addFace(out, front, kLacquerSurface, inner, 30, 1.12, nullptr);
    }

    // A half round along the edge of the top, which is 83 units thick.
    constexpr struct {
        double x, z;
        std::uint32_t color;
    } path[] = {{-8000, -2667, 0},        {-6833, -2667, 0x1C1818}, {-6611, -2607, 0x1C1818},
                {-6448, -2444, 0x1C1818}, {-6389, -2222, 0x1C1818}, {-6389, -1333, 0x312929},
                {-6389, 0, 0x312929},     {-6389, 1333, 0x312929},  {-6389, 2222, 0x1C1818},
                {-6448, 2444, 0x1C1818},  {-6611, 2607, 0x1C1818},  {-6833, 2667, 0x1C1818},
                {-8000, 2667, 0}};
    constexpr int kPoints = int(std::size(path)), kArc = 8;
    Vec3 outward[kPoints];
    for (int i = 0; i < kPoints; ++i) {
        Vec3 sum;
        int count = 0;
        for (int a : {i - 1, i})
            if (a >= 0 && a + 1 < kPoints) {
                sum = sum + unit({path[a + 1].z - path[a].z, 0, path[a].x - path[a + 1].x});
                ++count;
            }
        const Vec3 mean = sum * (1.0 / count);
        outward[i] = mean * (1.0 / dot(mean, mean)); // mitred
    }
    const auto edge = [&](int i, int step) {
        const double angle = kPi * step / kArc, s = std::sin(angle), c = std::cos(angle);
        const Vec3 n = unit(outward[i]);
        const Color color = mix({0, 0, 0}, rgb(path[i].color), 1.0 - 0.75 * step / kArc);
        return Point{{path[i].x + outward[i].x * 36 * s, -69.5 - 41.5 * c,
                      path[i].z + outward[i].z * 36 * s},
                     {n.x * s, -c, n.z * s},
                     color};
    };
    for (int i = 0; i + 1 < kPoints; ++i)
        for (int k = 0; k < kArc; ++k)
            addPlain(out, kLacquerSurface,
                     {edge(i, k), edge(i + 1, k), edge(i + 1, k + 1), edge(i, k + 1)});
    const Vec3 down{0, 1, 0};
    addPlain(out, kLacquerSurface,
             {{{-6389, -28, -2222}, down, {6, 5, 5}},
              {{-6389, -28, 2222}, down, {6, 5, 5}},
              {{-6667, -28, 2222}, down, {2, 2, 2}},
              {{-6667, -28, -2222}, down, {2, 2, 2}}});

    addTube(out, kMetalSurface, {{-6525, 1010, -2260}, {-6525, 1010, 2260}}, 20, 12,
            {0x46, 0x42, 0x40});
    for (double z : {-2200.0, -1200.0, 0.0, 1200.0, 2200.0})
        addTube(out, kMetalSurface, {{-6667, 1010, z}, {-6525, 1010, z}}, 11, 8,
                {0x34, 0x32, 0x32});
}

// ---------------------------------------------------------------------------
// The bar: stools and television sets

// The game's own colours at 0, 45, 90, 135 and 180 degrees from the players' side.
constexpr std::uint32_t kSeatTop[5] = {0x4F4646, 0x292020, 0x211B1B, 0x1A1515, 0x171212};
constexpr std::uint32_t kSeatLow[5] = {0x363030, 0x191414, 0x0F0C0C, 0x0F0C0C, 0x0F0C0C};

Color around(const std::uint32_t (&ramp)[5], double c) {
    const double a = std::acos(std::clamp(c, -1.0, 1.0)) / (kPi / 4);
    const int i = std::min(3, int(a));
    return mix(rgb(ramp[i]), rgb(ramp[i + 1]), a - i);
}

// Eight-sided pots become round, with the same outline: seat 264, floor 1306.
void addStool(Editor &out, double x, double z) {
    const bool found = out.take(48, [&](Vec3 p) {
        return std::fabs(p.x - x) <= 293 && std::fabs(p.z - z) <= 293 && p.y >= 264;
    });
    if (!found)
        return;
    addTurned(out, kLeatherSurface, x, z,
              {{264, 0}, {265, 120}, {269, 205}, {276, 250}, {288, 277}, {306, 290}, {326, 290},
               {344, 280}, {356, 264}},
              40, [](double, double c, int ring) {
                  if (ring < 4)
                      return mix(rgb(0x4A4141), around(kSeatTop, c), ring / 3.0);
                  return mix(around(kSeatTop, c), around(kSeatLow, c),
                             std::min(1.0, (ring - 3) / 5.0));
              });
    const auto chrome = [](double, double c, int) {
        return mix({0x34, 0x34, 0x3A}, {0x8A, 0x88, 0x8C}, std::max(0.0, c));
    };
    addTurned(out, kMetalSurface, x, z,
              {{354, 262}, {355, 276}, {359, 283}, {367, 283}, {371, 276}, {372, 268}}, 40,
              chrome);
    addTurned(out, kLacquerSurface, x, z,
              {{371, 270}, {500, 250}, {700, 216}, {900, 183}, {1080, 156}, {1104, 147},
               {1111, 130}, {1112, 50}},
              32, [](double y, double c, int) {
                  const Color lit = mix({0x28, 0x28, 0x2B}, {0x14, 0x14, 0x17}, (y - 372) / 739);
                  return mix({8, 7, 8}, lit, std::pow(std::max(0.0, c), 3.0));
              });
    addTurned(out, kMetalSurface, x, z,
              {{1111, 50}, {1250, 50}, {1264, 62}, {1276, 104}, {1288, 152}, {1297, 176},
               {1306, 180}},
              32, chrome);

    constexpr double kFootY = 950, kFootRadius = 238;
    std::vector<Vec3> ring;
    for (int i = 0; i <= 36; ++i) {
        const double a = 2.0 * kPi * i / 36;
        ring.push_back({x + kFootRadius * std::cos(a), kFootY, z + kFootRadius * std::sin(a)});
    }
    addTube(out, kMetalSurface, ring, 13, 8, {0x62, 0x60, 0x64});
    for (int i = 0; i < 4; ++i) {
        const double a = kPi * (i * 0.5 + 0.25), c = std::cos(a), s = std::sin(a);
        addTube(out, kMetalSurface,
                {{x + 165 * c, kFootY, z + 165 * s},
                 {x + kFootRadius * c, kFootY, z + kFootRadius * s}},
                8, 6, {0x4A, 0x48, 0x4C});
    }
}

void addTelevision(Editor &out, int side) {
    constexpr double kFront = -6694, y0 = -1472, y1 = -806;
    const double z0 = std::min(side * 1944, side * 2833), z1 = std::max(side * 1944, side * 2833);
    const bool found = out.take(2, [&](Vec3 p) {
        return p.x == kFront && (p.y == y0 || p.y == y1) && (p.z == z0 || p.z == z1);
    });
    if (!found)
        return;

    // The tube sits 30 units back, behind a bevel, and bulges towards the room.
    constexpr double kBevel = 20;
    const double outerZ[4] = {z0, z1, z1, z0}, outerY[4] = {y0, y0, y1, y1};
    const double za = z0 + kBevel, zb = z1 - kBevel, ya = y0 + kBevel, yb = y1 - kBevel;
    const double innerZ[4] = {za, zb, zb, za}, innerY[4] = {ya, ya, yb, yb};
    const Vec3 normals[4] = {{0.6, 1, 0}, {0.6, 0, -1}, {0.6, -1, 0}, {0.6, 0, 1}};
    const std::uint32_t colors[4] = {0x080606, 0x141111, 0x2C2626, 0x141111};
    for (int k = 0; k < 4; ++k) {
        const int l = (k + 1) & 3;
        const Color color = rgb(colors[k]);
        addPlain(out, kLacquerSurface,
                 {{{kFront, outerY[k], outerZ[k]}, normals[k], color},
                  {{kFront, outerY[l], outerZ[l]}, normals[k], color},
                  {{kFront - 30, innerY[l], innerZ[l]}, normals[k], color},
                  {{kFront - 30, innerY[k], innerZ[k]}, normals[k], color}});
    }
    constexpr int kColumns = 12, kRows = 10;
    constexpr double kBulge = 24;
    const auto glass = [&](int column, int row) {
        const double s = 2.0 * column / kColumns - 1, t = 2.0 * row / kRows - 1;
        const double v = double(row) / kRows;
        return Point{{kFront - 32 + kBulge * (1 - s * s) * (1 - t * t), ya + (yb - ya) * v,
                      za + (zb - za) * column / kColumns},
                     {1, kBulge * 4 * t * (1 - s * s) / (yb - ya),
                      kBulge * 4 * s * (1 - t * t) / (zb - za)},
                     mix(rgb(0x603534), rgb(0x100C0C), v)};
    };
    for (int i = 0; i < kColumns; ++i)
        for (int j = 0; j < kRows; ++j)
            addPlain(out, kScreenSurface,
                     {glass(i, j), glass(i + 1, j), glass(i + 1, j + 1), glass(i, j + 1)});

    // Flange and collar at the ends of the pole.
    const auto metal = [](double, double c, int) {
        return mix({0x0C, 0x0B, 0x0C}, {0x34, 0x32, 0x36}, std::max(0.0, c));
    };
    addTurned(out, kMetalSurface, -7000, side * 2389,
              {{-2111, 92}, {-2100, 92}, {-2094, 84}, {-2092, 40}}, 24, metal);
    addTurned(out, kMetalSurface, -7000, side * 2389,
              {{-1600, 44}, {-1596, 58}, {-1562, 58}, {-1557, 70}, {-1555, 70}}, 24, metal);
}

// ---------------------------------------------------------------------------
// The other walls

struct Painted {
    double h, y;
    std::uint16_t clut, page;
};

template <std::size_t N>
bool showsAll(const Canvas &wall, const Painted (&where)[N]) {
    return std::all_of(std::begin(where), std::end(where), [&](const Painted &p) {
        return wall.shows(p.h, p.y, p.clut, p.page);
    });
}

void addPictures(Editor &out) {
    const Canvas wall(out, Canvas::Facing::Z, -4000, 1);
    // The art is mirrored against x here, so the half texel goes the other way.
    const auto area = [](double left, double c0, double c1, double r0, double r1) {
        return Rect{left + (c0 + 0.5) * kTexel, left + (c1 + 0.5) * kTexel,
                    -2100 + (r0 - 0.5) * kTexel, -2100 + (r1 - 0.5) * kTexel};
    };
    constexpr Profile kMoulding[] = {{0, 0},     {0, 46}, {0.1, 58}, {0.5, 58},
                                     {0.72, 38}, {1, 30}, {1, 0}};
    constexpr Shades kShades{{1.35, 0.5, 0.85, 0.85}};
    constexpr Painted kFirst[] = {{-7400, -2000, 0x7D7C, 0x0E}, {-6000, -2000, 0x7DBE, 0x0E},
                                  {-7400, -700, 0x7D7D, 0x1E},  {-6000, -700, 0x7DBF, 0x0E},
                                  {-7400, 300, 0x7D7E, 0x1E},   {-6000, 300, 0x7D7B, 0x0E}};
    constexpr Painted kSecond[] = {{1500, -2000, 0x7DBB, 0x1D}, {2900, -2000, 0x7DFD, 0x0D},
                                   {1500, -700, 0x7DBC, 0x1D},  {2900, -700, 0x7DFE, 0x0D},
                                   {1500, 300, 0x7DBD, 0x1D},   {2900, 300, 0x7DFF, 0x1D}};
    if (showsAll(wall, kFirst))
        addFrame(out, wall, area(-8000, 4, 121, 12, 103), area(-8000, 11, 114, 17, 98), kMoulding,
                 kShades);
    if (showsAll(wall, kSecond))
        addFrame(out, wall, area(889, 4, 121, 13, 101), area(889, 10, 115, 20, 96), kMoulding,
                 kShades);
}

void addBlackboard(Editor &out, const Canvas &wall) {
    constexpr Painted kBoard[] = {{1500, -2000, 0x7E3C, 0x1D}, {2900, -2000, 0x7E3F, 0x1D},
                                  {1500, -700, 0x7E3D, 0x1D},  {2900, -700, 0x7DFB, 0x0D},
                                  {1500, 300, 0x7E3E, 0x1D},   {2900, 300, 0x7DFC, 0x0D}};
    if (!showsAll(wall, kBoard))
        return;
    const auto column = [](double c) { return 1200 + (c - 0.5) * kTexel; };
    const auto row = [](double r) { return -1950 + (r - 0.5) * kTexel; };
    const auto area = [&](double c0, double c1, double r0, double r1) {
        return Rect{column(c0), column(c1), row(r0), row(r1)};
    };
    constexpr Profile kEdge[] = {{0, 0}, {0, 38}, {0.2, 46}, {0.7, 46}, {1, 24}, {1, 0}};
    addFrame(out, wall, area(11, 86, 22, 94), area(14, 83, 25, 91), kEdge,
             {{1.5, 0.5, 0.85, 0.85}});
    for (const Rect &box : {area(32, 41, 85, 91), area(43, 51, 85, 91)}) // on the ledge
        addBlock(out, wall, kWoodSurface, box, 58, 4, 4, {{1.25, 0.5, 0.7, 0.7}}, 1.0);
    addBlock(out, wall, kWoodSurface, area(13, 84, 92, 94), 84, 4, 4, {{1.6, 0.5, 0.85, 0.85}},
             1.0);

    // Lamp: a half round hood along x, open below, on an arm from the wall.
    constexpr double kReach = 190, kHood = 50;
    constexpr int kArc = 12;
    const double x0 = column(35), x1 = column(57), y = row(25.5), z = 4000 - kReach;
    const auto angleAt = [](int step) { return kPi * (-0.08 + 1.16 * step / kArc); };
    for (const bool inside : {false, true}) {
        const double radius = inside ? kHood - 5 : kHood;
        const Color color = inside ? Color{0xC8, 0xE6, 0xD2} : Color{0x2A, 0x2C, 0x2C};
        const auto corner = [&](int step, double x) {
            const Vec3 n{0, -std::sin(angleAt(step)), std::cos(angleAt(step))};
            return Point{Vec3{x, y, z} + n * radius, n * (inside ? -1.0 : 1.0), color};
        };
        for (int k = 0; k < kArc; ++k)
            addPlain(out, inside ? kLampSurface : kMetalSurface,
                     {corner(k, x0), corner(k, x1), corner(k + 1, x1), corner(k + 1, x0)});
    }
    for (const double facing : {-1.0, 1.0}) {
        const double end = facing < 0 ? x0 : x1;
        std::vector<Point> cap;
        for (int k = 0; k <= kArc; ++k) {
            const double c = kHood * std::cos(angleAt(k)), up = kHood * std::sin(angleAt(k));
            cap.push_back({{end, y - up, z + c}, {facing, 0, 0}, {0x1C, 0x1E, 0x1E}});
        }
        addPlain(out, kMetalSurface, cap);
    }
    addTube(out, kLampSurface, {{x0 + 20, y + 2, z}, {x1 - 20, y + 2, z}}, 16, 10,
            {0xF4, 0xFF, 0xF6});
    const double x = column(37);
    const Color steel{0x30, 0x34, 0x32};
    addTube(out, kMetalSurface,
            {{x, -1722, 4000},
             {x, -1734, 3960},
             {x, -1728, 3910},
             {x, -1700, 3865},
             {x, -1650, 3832},
             {x, -1580, 3815},
             {x, -1465, z}},
            10, 8, steel);
    addTube(out, kMetalSurface, {{x, -1722, 4000}, {x, -1722, 3988}}, 34, 16, steel);
    std::vector<Point> plate;
    for (int k = 0; k < 16; ++k) {
        const double a = 2.0 * kPi * k / 16;
        plate.push_back({{x + 34 * std::cos(a), -1722 + 34 * std::sin(a), 3988},
                         {0, 0, -1},
                         {0x38, 0x3C, 0x3A}});
    }
    addPlain(out, kMetalSurface, plate);
}

void addCueRack(Editor &out, const Canvas &wall) {
    constexpr Painted kRack[] = {{-2600, -1500, 0x7E7B, 0x1D}, {-1800, -1500, 0x7E7E, 0x0D},
                                 {-2600, -700, 0x7E7C, 0x1D},  {-1800, -700, 0x7E7F, 0x0D},
                                 {-2600, 300, 0x7E7D, 0x0D},   {-1800, 300, 0x7E3B, 0x0D}};
    if (!showsAll(wall, kRack))
        return;
    const auto column = [](double c) { return -2800 + (c - 0.5) * kTexel; };
    const auto row = [](double r) { return -1850 + (r - 0.5) * kTexel; };

    // Hide the painted cues behind the bare wall at either side, mirrored.
    constexpr double kMiddle = -2222;
    const Vec3 inward = wall.direction(0, 0, 1);
    const double left = column(14), right = column(41.5);
    const double spans[2][3] = {{left, kMiddle, left}, {kMiddle, right, right}};
    for (const auto &span : spans) {
        const auto corner = [&](double h, double r) {
            return ArtPoint{wall.at(h, row(r), kPatchDepth), inward, 2 * span[2] - h, row(r), 1.0};
        };
        wall.add(out, Surface::Wall,
                 {corner(span[0], 3), corner(span[1], 3), corner(span[1], 104.6),
                  corner(span[0], 104.6)},
                 nullptr);
    }

    const struct {
        double center;
        int first, last; // the lit columns of the shaft
    } cues[] = {{17, 16, 18}, {21.2, 21, 22}, {26, 25, 27}, {29.2, 29, 30}, {34, 33, 35},
                {38.4, 38, 39}};
    const struct {
        double row, width; // half width
    } shape[] = {{4.4, 0.5}, {4.7, 0.95}, {23.8, 1.0}, {54, 1.08}, {76, 1.45}, {103.6, 1.5},
                 {104.5, 1.3}};
    constexpr int kSegments = 14;
    for (const auto &cue : cues)
        for (std::size_t i = 0; i + 1 < std::size(shape); ++i) {
            const bool shaft = shape[i + 1].row <= 76;
            const double first = shaft ? cue.first : std::floor(cue.center - 1.2);
            const double last = shaft ? cue.last : first + 3;
            const Rect limit{column(first), column(last), row(4.4), row(104.5)};
            const auto corner = [&](std::size_t ring, int step) {
                const double a = 2.0 * kPi * step / kSegments, s = std::sin(a), c = std::cos(a);
                const double r = shape[ring].width * kTexel, h = column(cue.center);
                return ArtPoint{wall.at(h + r * s, row(shape[ring].row), 48 + r * c),
                                wall.direction(s, 0, c), h + r * s * 0.98,
                                row(shape[ring].row), 1.0 + 0.2 * c};
            };
            for (int k = 0; k < kSegments; ++k)
                wall.add(out, kWoodSurface,
                         {corner(i, k), corner(i, k + 1), corner(i + 1, k + 1), corner(i + 1, k)},
                         &limit);
        }
    // The cues run through the upper bar and stand on the lower one.
    const Shades shades{{1.7, 0.5, 0.8, 0.8}};
    addBlock(out, wall, kWoodSurface, {column(9), column(46), row(13), row(16)}, 91, 7, 7, shades,
             1.0);
    addBlock(out, wall, kWoodSurface, {column(9), column(46), row(105), row(109)}, 101, 7, 7,
             shades, 1.0);
}

// ---------------------------------------------------------------------------
// What the room lacks. The game lights a few panels and leaves the rest of the walls and of
// the floor out, black on black. The panels are black at their edges, so that an untextured
// Surface::Wall of colour 0 continues them without a seam.

constexpr double kRoomTop = -2694, kRoomFloor = 1306;

// Brightest at the height of the lamps.
Color woodAt(double y, double shade) {
    const double t = (y + 800) / 1200;
    return mix({0, 0, 0}, {34, 22, 15}, shade * (0.5 + 0.6 * std::exp(-t * t)));
}

struct Spot { // on a wall
    double h, y, depth;
};

// A face given by its upper edge, a to b, and its lower one, d to c.
void addWood(Editor &out, const Canvas &wall, Vec3 normal, Spot a, Spot b, Spot c, Spot d,
             double shade) {
    const int rows = std::max(1, int(std::ceil(std::max(d.y - a.y, c.y - b.y) / 400)));
    const auto corner = [&](const Spot &from, const Spot &to, int row) {
        const double t = double(row) / rows, y = from.y + (to.y - from.y) * t;
        return Point{wall.at(from.h + (to.h - from.h) * t, y,
                             from.depth + (to.depth - from.depth) * t),
                     wall.direction(normal.x, normal.y, normal.z), woodAt(y, shade)};
    };
    for (int row = 0; row < rows; ++row)
        addPlain(out, kPanelSurface,
                 {corner(a, d, row), corner(b, c, row), corner(b, c, row + 1),
                  corner(a, d, row + 1)});
}

void addWoodFace(Editor &out, const Canvas &wall, const Rect &r, double depth, double shade) {
    addWood(out, wall, {0, 0, 1}, {r.h0, r.y0, depth}, {r.h1, r.y0, depth}, {r.h1, r.y1, depth},
            {r.h0, r.y1, depth}, shade);
}

// The four slopes between a rectangle and another inside it.
void addWoodSlopes(Editor &out, const Canvas &wall, const Rect &a, double depthA, const Rect &b,
                   double depthB) {
    const double rise = depthB - depthA;
    const auto shade = [&](double run, double facing) {
        const double size = std::hypot(rise, run);
        return size == 0.0 ? 1.0 : 1.0 + (facing - 1.0) * std::fabs(rise) / size;
    };
    const double up = 1.6, down = 0.45, side = 0.8;
    const double top = b.y0 - a.y0, bottom = a.y1 - b.y1, left = b.h0 - a.h0, right = a.h1 - b.h1;
    const Spot a0{a.h0, a.y0, depthA}, a1{a.h1, a.y0, depthA}, a2{a.h1, a.y1, depthA},
        a3{a.h0, a.y1, depthA};
    const Spot b0{b.h0, b.y0, depthB}, b1{b.h1, b.y0, depthB}, b2{b.h1, b.y1, depthB},
        b3{b.h0, b.y1, depthB};
    addWood(out, wall, {0, -rise, top}, a0, a1, b1, b0, shade(top, rise > 0 ? up : down));
    addWood(out, wall, {0, rise, bottom}, b3, b2, a2, a3, shade(bottom, rise > 0 ? down : up));
    addWood(out, wall, {-rise, 0, left}, a0, b0, b3, a3, shade(left, side));
    addWood(out, wall, {rise, 0, right}, b1, a1, a2, b2, shade(right, side));
}

// Panelling from floor to ceiling: a frame around two tall panels and two low ones.
void addBay(Editor &out, const Canvas &wall, double h0, double h1) {
    constexpr double kFrame = 26, kPanel = 16;
    const double middle = (h0 + h1) / 2;
    const double hs[] = {h0, h0 + 120, middle - 45, middle + 45, h1 - 120, h1};
    const double ys[] = {kRoomTop, -2480, 40, 150, 1040, kRoomFloor};
    const auto inset = [](const Rect &r, double by) {
        return Rect{r.h0 + by, r.h1 - by, r.y0 + by, r.y1 - by};
    };
    const Rect all{h0, h1, kRoomTop, kRoomFloor};
    addWoodSlopes(out, wall, all, 0, all, kFrame);
    for (int i = 0; i < 5; ++i)
        for (int j = 0; j < 5; ++j) {
            const Rect r{hs[i], hs[i + 1], ys[j], ys[j + 1]};
            if (i % 2 == 0 || j % 2 == 0) {
                addWoodFace(out, wall, r, kFrame, 1.0);
                continue;
            }
            addWoodSlopes(out, wall, r, kFrame, inset(r, 14), 0);
            addWoodSlopes(out, wall, inset(r, 14), 0, inset(r, 66), 0);
            addWoodSlopes(out, wall, inset(r, 66), 0, inset(r, 96), kPanel);
            addWoodFace(out, wall, inset(r, 96), kPanel, 1.05);
        }
}

struct Turn {
    double depth, y;
};
constexpr Turn kCornice[] = {{64, kRoomTop}, {64, -2668}, {40, -2634}, {30, -2606}, {30, -2600},
                             {0, -2600}};
constexpr Turn kSkirting[] = {{0, 1150}, {30, 1150}, {40, 1164}, {40, kRoomFloor}};

template <std::size_t N>
void addRun(Editor &out, const Canvas &wall, double h0, double h1, const Turn (&profile)[N]) {
    for (std::size_t i = 0; i + 1 < N; ++i) {
        const Turn &a = profile[i], &b = profile[i + 1];
        const double size = std::hypot(b.depth - a.depth, b.y - a.y);
        const double down = (a.depth - b.depth) / size;
        addWood(out, wall, {0, down, (b.y - a.y) / size}, {h0, a.y, a.depth}, {h1, a.y, a.depth},
                {h1, b.y, b.depth}, {h0, b.y, b.depth},
                down < 0 ? 1.0 - 0.6 * down : 1.0 - 0.55 * down);
        for (const double h : {h0, h1})
            addWood(out, wall, {h == h0 ? -1.0 : 1.0, 0, 0}, {h, a.y, 0}, {h, a.y, a.depth},
                    {h, b.y, b.depth}, {h, b.y, 0}, 0.8);
    }
}

// The long walls end 1778 units before the corner, and have two more gaps of that size.
constexpr double kGaps[][2] = {{-5333, -3556}, {-889, 889}, {3556, 5333}, {8000, 9778}};
constexpr double kNear = -8000, kFar = 9778;

void addGamesWall(Editor &out, const Canvas &wall) {
    constexpr Painted kPanels[] = {{-7300, -2000, 0x7EFF, 0x0D}, {-6000, -2000, 0x7EBD, 0x0D},
                                   {-2600, -2000, 0x7E7B, 0x1D}, {1500, -2000, 0x7E3C, 0x1D},
                                   {6300, -2000, 0x7EFF, 0x0D},  {7000, -2000, 0x7EBD, 0x0D}};
    if (!showsAll(wall, kPanels))
        return;
    for (const auto &gap : kGaps)
        addBay(out, wall, gap[0], gap[1]);
    addRun(out, wall, kNear, kFar, kCornice);
    // The machines hide the wall behind them, and the game cuts it out there.
    addRun(out, wall, kNear, 5333, kSkirting);
    addRun(out, wall, 8000, kFar, kSkirting);
    const Vec3 n = wall.direction(0, 0, 1);
    addPlain(out, Surface::Wall,
             {{wall.at(5333, kRoomTop, -12), n, {0, 0, 0}},
              {wall.at(8000, kRoomTop, -12), n, {0, 0, 0}},
              {wall.at(8000, kRoomFloor, -12), n, {0, 0, 0}},
              {wall.at(5333, kRoomFloor, -12), n, {0, 0, 0}}});
}

void addPicturesWall(Editor &out) {
    const Canvas wall(out, Canvas::Facing::Z, -4000, 1);
    constexpr Painted kPanels[] = {{-7400, -2000, 0x7D7C, 0x0E}, {-6000, -2000, 0x7DBE, 0x0E},
                                   {-2900, -2000, 0x7EBD, 0x0D}, {-1500, -2000, 0x7EFF, 0x0D},
                                   {1500, -2000, 0x7DBB, 0x1D},  {2900, -2000, 0x7DFD, 0x0D},
                                   {6000, -2000, 0x7EBD, 0x0D},  {7300, -2000, 0x7EFF, 0x0D}};
    if (!showsAll(wall, kPanels))
        return;
    for (const auto &gap : kGaps)
        addBay(out, wall, gap[0], gap[1]);
    addRun(out, wall, kNear, kFar, kCornice);
    addRun(out, wall, kNear, kFar, kSkirting);
}

void addDoorWall(Editor &out) {
    const Canvas wall(out, Canvas::Facing::X, kFar, -1);
    constexpr Painted kPanels[] = {{-3300, -2000, 0x7F7B, 0x0D}, {-2000, -2000, 0x7F7E, 0x1D},
                                   {-700, -2000, 0x7F7B, 0x0D},  {2000, -2000, 0x7EBD, 0x0D},
                                   {3300, -2000, 0x7EFF, 0x0D}};
    if (!showsAll(wall, kPanels))
        return;
    addBay(out, wall, 0, 1333);
    addRun(out, wall, -4000, 4000, kCornice);
    addRun(out, wall, 0, 4000, kSkirting); // the door takes the other half
}

// At both sides of the bar, as far as the long walls.
void addBarCorners(Editor &out) {
    const Canvas niche(out, Canvas::Facing::X, kNicheBack, 1);
    const Canvas wall(out, Canvas::Facing::X, kNear, 1);
    for (const int side : {-1, 1})
        if (!niche.shows(side * 1000, -1700, 0x7C7D, 0x0E))
            return;
    for (const double h : {-4000.0, 2667.0}) {
        addBay(out, wall, h, h + 1333);
        addRun(out, wall, h, h + 1333, kCornice);
        addRun(out, wall, h, h + 1333, kSkirting);
    }
}

// Increasing positions, no further apart than a carpet cell.
std::vector<double> cellEdges(const std::vector<double> &marks) {
    constexpr double kCell = 330;
    std::vector<double> edges = {marks.front()};
    for (std::size_t i = 0; i + 1 < marks.size(); ++i) {
        const int count = std::max(1, int(std::ceil((marks[i + 1] - marks[i]) / kCell)));
        for (int k = 1; k <= count; ++k)
            edges.push_back(marks[i] + (marks[i + 1] - marks[i]) * k / count);
    }
    return edges;
}

// Carries the floor on to the walls. It starts with the colour that the original floor fades
// to, gets a little of the light of each panel, and has a thin stripe all around.
void addCarpet(Editor &out) {
    constexpr double kLitX = 4000, kLitZ = 2667;
    constexpr double kLeft = -5530, kRight = 9300, kSide = 3420, kStripe = 50;
    const std::vector<double> xs =
        cellEdges({kNear, kLeft, kLeft + kStripe, -kLitX, kLitX, kRight - kStripe, kRight, kFar});
    const std::vector<double> zs = cellEdges(
        {-4000, -kSide, -kSide + kStripe, -kLitZ, kLitZ, kSide - kStripe, kSide, 4000});
    const auto light = [](double x, double z) {
        const auto pool = [](double along, double away) {
            const double a = along / 900, b = away / 420;
            return std::exp(-a * a - b * b);
        };
        double sum = pool(z + 2000, kFar - x) + pool(z - 2667, kFar - x);
        for (const double center : {-6667.0, -2222.0, 2222.0, 6667.0})
            sum += pool(x - center, 4000 - std::fabs(z));
        return sum;
    };
    for (std::size_t i = 0; i + 1 < xs.size(); ++i)
        for (std::size_t j = 0; j + 1 < zs.size(); ++j) {
            const double x = (xs[i] + xs[i + 1]) / 2, z = (zs[j] + zs[j + 1]) / 2;
            if (std::fabs(x) < kLitX && std::fabs(z) < kLitZ)
                continue;
            const bool inside = x > kLeft && x < kRight && std::fabs(z) < kSide;
            const bool stripe = inside && (x < kLeft + kStripe || x > kRight - kStripe ||
                                           std::fabs(z) > kSide - kStripe);
            const auto corner = [&](double px, double pz) {
                const Color dark{5.1, 7.9, 10.2}, glow{14, 11, 7};
                Color color;
                for (std::size_t k = 0; k < 3; ++k)
                    color[k] = (dark[k] + glow[k] * light(px, pz)) * (stripe ? 1.7 : 1.0);
                return Point{{px, kRoomFloor, pz}, {0, -1, 0}, color};
            };
            addPlain(out, kCarpetSurface,
                     {corner(xs[i], zs[j]), corner(xs[i + 1], zs[j]),
                      corner(xs[i + 1], zs[j + 1]), corner(xs[i], zs[j + 1])});
        }
}

// Other rooms have a floor of the same size.
bool isLitFloor(const Mesh &mesh) {
    constexpr std::uint16_t kArt[][2] = {{0x7C3C, 0x0E}, {0x7C3D, 0x0E}, {0x7C3E, 0x0E},
                                         {0x7C3F, 0x1E}, {0x7BFC, 0x1E}, {0x7BFD, 0x1E}};
    return !mesh.batches.empty() &&
           std::all_of(mesh.batches.begin(), mesh.batches.end(), [&](const Batch &batch) {
               return batch.material.textured &&
                      std::any_of(std::begin(kArt), std::end(kArt), [&](const auto &art) {
                          return batch.material.clut == art[0] && batch.material.texpage == art[1];
                      });
           });
}

} // namespace

void refineRoomMesh(Mesh &mesh) {
    const bool bar = spans(mesh, {-8444, -2694, -2917}, {-5764, 1306, 2917});
    const bool games = spans(mesh, {-8000, -2694, 1917}, {8000, 1306, 4000});
    const bool pictures = spans(mesh, {-8000, -2694, -4000}, {8000, 1306, -4000});
    const bool door = spans(mesh, {kFar, kRoomTop, -4000}, {kFar, kRoomFloor, 4000});
    const bool ground = spans(mesh, {-4000, kRoomFloor, -2667}, {4000, kRoomFloor, 2667}) &&
                       isLitFloor(mesh);
    if (!bar && !games && !pictures && !door && !ground)
        return;
    Editor editor(mesh);
    if (bar) {
        addShelves(editor);
        for (double z : {-1778.0, -611.0, 611.0, 1778.0})
            addStool(editor, -6056, z);
        addTelevision(editor, -1);
        addTelevision(editor, 1);
        addCounter(editor);
        addBarCorners(editor);
    } else if (games) {
        const Canvas wall(editor, Canvas::Facing::Z, 4000, -1);
        addBlackboard(editor, wall);
        addCueRack(editor, wall);
        addGamesWall(editor, wall);
    } else if (pictures) {
        addPictures(editor);
        addPicturesWall(editor);
    } else if (door) {
        addDoorWall(editor);
    } else {
        addCarpet(editor);
    }
    editor.write(mesh);
}

} // namespace billiards::native
