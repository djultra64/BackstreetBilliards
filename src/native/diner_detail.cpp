// Native detail for the Little Cherry diner, by djultra64.
//
// Columns and rows count the texels painted on a wall, from its left end and from the ceiling.
// Texel k covers k to k + 1. The renderer puts texel centres on whole coordinates, hence the
// half texel in every conversion to units.
#include "diner_detail.hpp"
#include "room_detail.hpp"
#include "room_shapes.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <utility>
#include <vector>

namespace billiards::native {
namespace {

using namespace shapes;

constexpr double kTexel = 4000.0 / 3 / 55; // units; the tiled part of the walls has larger ones
constexpr double kCeiling = -2694, kFloor = 1306;

double rowY(double row) { return kCeiling + (row - 0.5) * kTexel; }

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

// A section of a moulding, from top to bottom: distance from the wall, height, and the height
// of the wall that it shows.
struct Section {
    double depth, y, show;
};

// Runs the section along the wall. `top` is the brightness of what faces up.
void addMoulding(Editor &out, const Canvas &wall, Surface surface, double h0, double h1,
                 const std::vector<Section> &section, double top, bool ends) {
    for (std::size_t i = 0; i + 1 < section.size(); ++i) {
        const Section &a = section[i], &b = section[i + 1];
        const double size = std::hypot(b.depth - a.depth, b.y - a.y);
        if (size == 0.0)
            continue;
        const double down = (a.depth - b.depth) / size;
        const Vec3 n = wall.direction(0, down, (b.y - a.y) / size);
        const double shade = down < 0.0 ? 1.0 - (top - 1.0) * down : 1.0 - 0.5 * down;
        wall.add(out, surface,
                 {{wall.at(h0, a.y, a.depth), n, h0, a.show, shade},
                  {wall.at(h1, a.y, a.depth), n, h1, a.show, shade},
                  {wall.at(h1, b.y, b.depth), n, h1, b.show, shade},
                  {wall.at(h0, b.y, b.depth), n, h0, b.show, shade}},
                 nullptr);
        if (!ends)
            continue;
        for (const double away : {-1.0, 1.0}) {
            const double h = away < 0.0 ? h0 : h1, shown = h - away * 2;
            const Vec3 side = wall.direction(away, 0, 0);
            wall.add(out, surface,
                     {{wall.at(h, a.y, 0), side, shown, a.show, 0.75},
                      {wall.at(h, a.y, a.depth), side, shown, a.show, 0.75},
                      {wall.at(h, b.y, b.depth), side, shown, b.show, 0.75},
                      {wall.at(h, b.y, 0), side, shown, b.show, 0.75}},
                     nullptr);
        }
    }
}

// ---------------------------------------------------------------------------
// Stools and counter

// The game's own colours at even angles, from the players' side to the back.
template <std::size_t N>
Color around(const std::uint32_t (&ramp)[N], double c) {
    const double a = std::acos(std::clamp(c, -1.0, 1.0)) / kPi * double(N - 1);
    const std::size_t i = std::min(N - 2, std::size_t(a));
    return mix(rgb(ramp[i]), rgb(ramp[i + 1]), a - double(i));
}
constexpr std::uint32_t kSeatTop[5] = {0x00009D, 0x000091, 0x000075, 0x00005A, 0x00004E};
constexpr std::uint32_t kSeatLow[5] = {0x000068, 0x000057, 0x000030, 0x000030, 0x000030};
constexpr std::uint32_t kCollar[5] = {0xD0C7C7, 0x100A0A, 0x605B5B, 0x090606, 0x605B5B};
constexpr std::uint32_t kPole[4] = {0xD0C7C7, 0x0E0909, 0x605B5B, 0x090606};

// The eight-sided seat and collar and the six-sided pole become round.
void addStool(Editor &out, double z) {
    constexpr double x = -6000;
    const bool found = out.take(52, [&](Vec3 p) {
        return std::fabs(p.x - x) <= 279 && std::fabs(p.z - z) <= 279 && p.y >= 249;
    });
    if (!found)
        return;
    addTurned(out, kLeatherSurface, x, z,
              {{250, 0}, {251, 110}, {254, 190}, {260, 240}, {269, 266}, {281, 278}, {294, 280},
               {306, 276}, {317, 264}},
              40, [](double, double c, int ring) {
                  if (ring < 5)
                      return mix(rgb(0x000091), around(kSeatTop, c), std::min(1.0, ring / 3.0));
                  return mix(around(kSeatTop, c), around(kSeatLow, c), (ring - 4) / 4.0);
              });
    // Two grooves run around the collar.
    const std::vector<Ring> collar = {{317, 262}, {320, 276}, {324, 280}, {362, 280}, {368, 273},
                                      {374, 280}, {412, 280}, {418, 273}, {424, 280}, {462, 280},
                                      {468, 277}, {472, 270}, {474, 255}, {476, 104}};
    constexpr double kCollarShade[14] = {0.7, 1.15, 1, 1, 0.6, 1.1, 1, 1, 0.6, 1.1, 1, 0.95, 0.6,
                                         0.35};
    addTurned(out, kMetalSurface, x, z, collar, 40, [&](double, double c, int ring) {
        return mix({0, 0, 0}, around(kCollar, c), kCollarShade[ring]);
    });
    // The flange also covers the six-sided hole that the floor has under the pole.
    addTurned(out, kMetalSurface, x, z,
              {{474, 106}, {1268, 106}, {1276, 112}, {1288, 140}, {1298, 160}, {1306, 164}}, 32,
              [](double y, double c, int ring) {
                  const double front = std::max(0.0, c);
                  if (ring >= 2)
                      return mix({0, 0, 0}, rgb(0x423A3A), 0.45 + 0.55 * front);
                  return mix(around(kPole, c), mix(rgb(0x0F0C0C), rgb(0x201A1A), front),
                             std::min(1.0, (y - 474) / 832));
              });
}

// Rounded chrome with a groove, laid over the flat edge of the counter.
void addCounterEdge(Editor &out) {
    constexpr struct {
        double x, z;
        std::uint32_t color; // the reflections painted on the original
    } path[] = {{-7556, -4056, 0x090606}, {-6667, -4056, 0x8A8484}, {-6611, -4000, 0x120C0C},
                {-6611, -2667, 0xD0C7C7}, {-6611, -1333, 0x130D0D}, {-6611, 0, 0xD0C7C7},
                {-6611, 1333, 0x130D0D},  {-6611, 2667, 0xD0C7C7},  {-6611, 4000, 0x120C0C},
                {-6667, 4056, 0x8A8484},  {-7556, 4056, 0x090606}};
    constexpr struct {
        double depth, y, shade; // above 1 it turns to white
    } section[] = {{0, -139, 1.1},   {12, -138, 1.2},    {24, -133, 1.2}, {31, -124, 1.05},
                   {34, -112, 0.95}, {34, -98, 0.9},     {31, -88, 0.5},  {26, -83.5, 0.35},
                   {31, -79, 1},     {34, -69, 0.9},     {34, -52, 0.7},  {30, -41, 0.4},
                   {20, -32, 0.3},   {0, -28, 0.2}};
    constexpr int kPoints = int(std::size(path)), kSections = int(std::size(section));
    Vec3 outward[kPoints];
    for (int i = 0; i < kPoints; ++i) {
        Vec3 sum;
        int count = 0;
        for (const int a : {i - 1, i})
            if (a >= 0 && a + 1 < kPoints) {
                sum = sum + unit({path[a + 1].z - path[a].z, 0, path[a].x - path[a + 1].x});
                ++count;
            }
        const Vec3 mean = sum * (1.0 / count);
        outward[i] = mean * (1.0 / dot(mean, mean)); // mitred
    }
    const auto corner = [&](int i, int j) {
        const auto &a = section[std::max(j - 1, 0)], &b = section[std::min(j + 1, kSections - 1)];
        const Vec3 n = unit(outward[i]) * (b.y - a.y);
        const double shade = section[j].shade;
        const Color base = rgb(path[i].color);
        return Point{{path[i].x + outward[i].x * section[j].depth, section[j].y,
                      path[i].z + outward[i].z * section[j].depth},
                     {n.x, a.depth - b.depth, n.z},
                     shade > 1.0 ? mix(base, {255, 255, 255}, shade - 1.0)
                                 : mix({0, 0, 0}, base, shade)};
    };
    for (int i = 0; i + 1 < kPoints; ++i)
        for (int j = 0; j + 1 < kSections; ++j)
            addPlain(out, kMetalSurface,
                     {corner(i, j), corner(i + 1, j), corner(i + 1, j + 1), corner(i, j + 1)});
    const Vec3 down{0, 1, 0};
    addPlain(out, kMetalSurface,
             {{{-6611, -28, -4000}, down, {9, 6, 6}},
              {{-6611, -28, 4000}, down, {9, 6, 6}},
              {{-6667, -28, 4000}, down, {4, 3, 3}},
              {{-6667, -28, -4000}, down, {4, 3, 3}}});
}

// ---------------------------------------------------------------------------
// The kitchen behind the counter

constexpr double kKitchenHalf = 16000.0 / 3; // its two halves are mirrored

double kitchenZ(double column, int side) {
    return side * (kKitchenHalf - (column - 0.5) * kTexel);
}

struct Turn {
    double row, width; // width: share of the vessel's half width
};
struct Vessel {
    double center, half;
    std::vector<Turn> shape;
    double depth;       // of its axis
    double left, right; // the columns that wrap around it, without the painted shadow
    double side, front; // brightness of what faces along the wall and into the room
};

void addVessel(Editor &out, const Canvas &wall, int side, Surface surface, const Vessel &v,
               int segments) {
    std::vector<Ring> rings;
    for (const Turn &t : v.shape)
        rings.push_back({rowY(t.row), t.width * v.half * kTexel});
    const double top = rings.front().y, base = rings.back().y;
    const double z = kitchenZ(v.center, side);
    const double za = kitchenZ(v.left, side), zb = kitchenZ(v.right, side);
    const Rect limit{std::min(za, zb), std::max(za, zb), top, base};
    for (std::size_t i = 0; i + 1 < rings.size(); ++i) {
        const Slope flat{rings[i + 1].y - rings[i].y, rings[i].radius - rings[i + 1].radius};
        const auto corner = [&](std::size_t ring, int step) {
            Slope n = slopeAt(rings, ring);
            const double size = std::hypot(n.x, n.y) * std::hypot(flat.x, flat.y);
            if (size == 0.0 || (n.x * flat.x + n.y * flat.y) / size < 0.8)
                n = flat;
            const double angle = 2.0 * kPi * step / segments;
            const double c = std::cos(angle), s = std::sin(angle), r = rings[ring].radius;
            const double t = 0.5 - side * 0.485 * s * r / (v.half * kTexel);
            const double up = std::max(0.0, -n.y / std::max(std::hypot(n.x, n.y), 1e-9));
            return ArtPoint{wall.at(z + r * s, rings[ring].y, v.depth + r * c),
                            wall.direction(n.x * s, n.y, n.x * c), za + (zb - za) * t,
                            std::clamp(rings[ring].y, top + 4, base - 4),
                            v.side + (v.front - v.side) * std::max(0.0, c) + 0.08 * up};
        };
        for (int k = 0; k < segments; ++k)
            wall.add(out, surface,
                     {corner(i, k), corner(i, k + 1), corner(i + 1, k + 1), corner(i + 1, k)},
                     &limit);
    }
}

void addPanShape(std::vector<Turn> &shape, double top, double bottom, bool lid) {
    if (lid) {
        shape.insert(shape.end(), {{top, 0}, {top + 0.05, 0.5}, {top + 0.35, 0.86}});
        top += 0.4;
    }
    shape.insert(shape.end(), {{top, 0.9},
                               {top + 0.15, 1.03},
                               {top + 0.8, 1.03},
                               {top + 1, 0.96},
                               {bottom - 0.9, 0.96},
                               {bottom - 0.35, 0.9},
                               {bottom, 0.8}});
}

struct Patch {
    double c0, c1, r0, r1;           // where it goes
    double from0, from1, row0, row1; // which part of the wall it shows
    double shade0, shade1;           // at its top and bottom
};

// Bare wall where the crockery and its shadows are painted.
void addPatches(Editor &out, const Canvas &wall, int side) {
    constexpr Patch kPatches[] = {
        {84, 86, 69, 80, 78, 80, 69, 80, 1, 1},
        // The clean row of tiles above, three times. They get darker towards the shelf.
        {86, 162, 55.5, 64.6, 86, 162, 46.4, 55.5, 1, 0.96},
        {86, 162, 64.6, 73.7, 86, 162, 46.4, 55.5, 0.96, 0.84},
        {86, 162, 73.7, 80, 86, 162, 46.4, 52.7, 0.84, 0.62},
        // The stone under the hood, there and back.
        {77.3, 130, 94, 106, 218.7, 166, 94, 106, 0.86, 1},
        {77.3, 130, 106, 117, 218.7, 166, 106, 117, 1, 0.8},
        {130, 162, 94, 106, 166, 198, 94, 106, 0.86, 1},
        {130, 162, 106, 117, 166, 198, 106, 117, 1, 0.8},
    };
    const Vec3 n = wall.direction(0, 0, 1);
    for (const Patch &p : kPatches) {
        const auto corner = [&](double column, double row, double from, double show,
                                double shade) {
            return ArtPoint{wall.at(kitchenZ(column, side), rowY(row), kPatchDepth), n,
                            kitchenZ(from, side), rowY(show), shade};
        };
        wall.add(out, Surface::Wall,
                 {corner(p.c0, p.r0, p.from0, p.row0, p.shade0),
                  corner(p.c1, p.r0, p.from1, p.row0, p.shade0),
                  corner(p.c1, p.r1, p.from1, p.row1, p.shade1),
                  corner(p.c0, p.r1, p.from0, p.row1, p.shade1)},
                 nullptr);
    }
}

void addCrockery(Editor &out, const Canvas &wall, int side) {
    // Stacks of pans on the shelf: the rows between them, from the top one down.
    const struct {
        double center, half, left, right;
        std::vector<double> rows;
    } stacks[] = {{91.3, 6.6, 85.5, 97, {70, 79.8}},
                  {110.4, 6.4, 104.5, 116, {63.6, 67, 71, 79.8}},
                  {129.2, 7, 122.8, 135.5, {59, 67, 71, 79.8}},
                  {149.2, 7, 142.8, 155.5, {59, 67, 71, 79.8}}};
    for (const auto &stack : stacks)
        for (std::size_t i = 0; i + 1 < stack.rows.size(); ++i) {
            Vessel v{stack.center, stack.half, {}, 195, stack.left, stack.right, 1, 1.14};
            addPanShape(v.shape, stack.rows[i], stack.rows[i + 1], i == 0);
            addVessel(out, wall, side, kMetalSurface, v, 28);
        }
    // Two pots with a band, on the worktop.
    for (const double center : {90.5, 137.0}) {
        Vessel v{center, 8.6, {}, 300, center - 9, center + 1.5, 0.58, 1};
        addPanShape(v.shape, 101, 106.4, true);
        v.shape.insert(v.shape.end(), {{106.6, 0.8}, {107, 0.93}, {115.8, 0.93}, {116.5, 0.88},
                                       {117.3, 0.8}});
        addVessel(out, wall, side, kMetalSurface, v, 32);
    }
    const struct {
        double center, depth;
    } bottles[] = {{107.3, 265}, {116, 340}, {153.2, 290}};
    for (const auto &bottle : bottles) {
        Vessel v{bottle.center, 2.9, {}, bottle.depth, bottle.center - 2.6, bottle.center + 1.4,
                 1, 1.14};
        v.shape = {{96, 0.18}, {96.2, 0.42}, {97.4, 0.42}, {97.5, 0.35}, {101.3, 0.36}};
        for (int i = 1; i <= 5; ++i)
            v.shape.push_back({101.3 + 0.8 * i,
                               0.36 + 0.64 * std::pow(std::sin(i * kPi / 10), 1.6)});
        v.shape.insert(v.shape.end(), {{116.2, 1}, {117, 0.96}, {117.3, 0.86}});
        addVessel(out, wall, side, kBottleSurface, v, 20);
    }
}

void addHood(Editor &out, const Canvas &wall) {
    constexpr double kDepth = 520, kBack = kDepth - 90;
    constexpr Shades kShades{{1.1, 0.3, 0.72, 0.72}};
    const double half = -kitchenZ(163.4, -1), opening = -kitchenZ(171, -1);
    const Rect box{-half, half, rowY(33), rowY(76.9)};
    const Rect front{box.h0 + 6, box.h1 - 6, box.y0 + 6, box.y1 - 6};
    const Rect hole{-opening, opening, rowY(47.8), rowY(75.9)};
    addSteps(out, wall, kShelfSurface, {{box, 0}, {box, kDepth - 6}, {front, kDepth}}, kShades,
             nullptr);
    for (const Rect &r : {Rect{front.h0, front.h1, front.y0, hole.y0},
                          Rect{front.h0, hole.h0, hole.y0, hole.y1},
                          Rect{hole.h1, front.h1, hole.y0, hole.y1},
                          Rect{front.h0, front.h1, hole.y1, front.y1}})
        addFace(out, wall, kShelfSurface, r, kDepth, 1.0, nullptr);
    addSteps(out, wall, kShelfSurface, {{hole, kDepth}, {hole, kBack}}, {{1, 0.4, 0.6, 0.6}},
             nullptr);
    // Black behind the slats, from one of the gaps between them.
    const Vec3 n = wall.direction(0, 0, 1);
    const auto back = [&](double h, double y) {
        return ArtPoint{wall.at(h, y, kBack), n, h, rowY(58.9), 0.6};
    };
    wall.add(out, kShelfSurface,
             {back(hole.h0, hole.y0), back(hole.h1, hole.y0), back(hole.h1, hole.y1),
              back(hole.h0, hole.y1)},
             nullptr);
    constexpr double kSlats[][2] = {{48.4, 51}, {52.4, 55}, {55.9, 58},  {59.8, 62},
                                    {63.6, 66}, {67.6, 70}, {71.6, 75.4}};
    for (const auto &[top, bottom] : kSlats) {
        const auto at = [](double depth, double row, double show) {
            return Section{depth, rowY(row), rowY(show)};
        };
        addMoulding(out, wall, kMetalSurface, hole.h0, hole.h1,
                    {at(kDepth - 80, top, top), at(kDepth - 28, bottom - 0.7, bottom - 0.7),
                     at(kDepth - 24, bottom - 0.35, bottom - 0.35), at(kDepth - 28, bottom, bottom),
                     at(kDepth - 80, top + 0.7, bottom + 0.4)},
                    1.05, false);
    }
}

void addKitchen(Editor &out) {
    const Canvas wall(out, Canvas::Facing::X, -9333, 1);
    for (const double side : {-1.0, 1.0}) {
        const Painted kWall[] = {
            {side * 600, -2000, 0x7DBA, 0x0E},  {side * 600, -700, 0x7DBB, 0x0E},
            {side * 600, 600, 0x7DBD, 0x0E},    {side * 2000, -2000, 0x7DFD, 0x1E},
            {side * 2000, -700, 0x7DFE, 0x1E},  {side * 2000, 600, 0x7DFF, 0x1E},
            {side * 3300, -2000, 0x7E3F, 0x0E}, {side * 3300, -700, 0x7DFA, 0x0E},
            {side * 3300, 600, 0x7DFB, 0x1E},   {side * 4600, -2000, 0x7E3B, 0x1E}};
        if (!showsAll(wall, kWall))
            return;
    }
    constexpr double kBevel = 5, kShelf = 400;
    for (const int side : {-1, 1}) {
        addPatches(out, wall, side);
        addCrockery(out, wall, side);
        const double za = kitchenZ(77, side), zb = kitchenZ(163.2, side);
        const double top = rowY(79.8), bottom = rowY(82.2);
        addMoulding(out, wall, kShelfSurface, std::min(za, zb), std::max(za, zb),
                    {{0, top, rowY(80.5)},
                     {kShelf - kBevel, top, rowY(80.5)},
                     {kShelf, top + kBevel, rowY(80.5)},
                     {kShelf, bottom - kBevel, rowY(81.6)},
                     {kShelf - kBevel, bottom, rowY(85)},
                     {0, bottom, rowY(85)}},
                    0.84, true);
        const double inner = kitchenZ(75.6, side), outer = side * 5333.0;
        addBlock(out, wall, kShelfSurface,
                 {std::min(inner, outer), std::max(inner, outer), kCeiling, rowY(67.6)}, 420, 6, 6,
                 {{1, 0.35, 0.8, 0.8}}, 1.0);
    }
    constexpr double kWorktop = 560, kEdge = 8;
    const double end = -kitchenZ(76.5, -1), top = rowY(116.7), bottom = rowY(120.6);
    addMoulding(out, wall, kShelfSurface, -end, end,
                {{0, top, rowY(118.5)},
                 {kWorktop - kEdge, top, rowY(118.5)},
                 {kWorktop, top + kEdge, rowY(118.5)},
                 {kWorktop, rowY(119), rowY(118.9)},
                 {kWorktop, bottom - kEdge, rowY(119.7)},
                 {kWorktop - kEdge, bottom, rowY(120.5)},
                 {0, bottom, rowY(120.5)}},
                0.84, true);
    addHood(out, wall);
}

// ---------------------------------------------------------------------------
// The sign

void addSign(Editor &out, const Canvas &wall) {
    constexpr double kPlane = -6667, kLeft = -20000.0 / 3;
    constexpr Painted kSign[] = {{-4600, -2000, 0x7D7A, 0x1E}, {-3300, -2000, 0x7D7B, 0x1E},
                                 {-2000, -2000, 0x7D7D, 0x1E}, {-600, -2000, 0x7D7E, 0x0F},
                                 {600, -2000, 0x7D7F, 0x0F},   {2000, -2000, 0x7D3A, 0x0F},
                                 {3300, -2000, 0x7D7B, 0x1E},  {4600, -2000, 0x7D7A, 0x1E}};
    if (!showsAll(wall, kSign))
        return;

    // The pink outline becomes a neon tube with a lighter core.
    constexpr double kRound = 62;
    const double z0 = kLeft + 186.9 * kTexel, z1 = kLeft + 364 * kTexel;
    const double y0 = rowY(6), y1 = rowY(50);
    const struct {
        double z, y;
    } centers[] = {{z0 + kRound, y0 + kRound}, {z1 - kRound, y0 + kRound},
                   {z1 - kRound, y1 - kRound}, {z0 + kRound, y1 - kRound}};
    std::vector<Vec3> glow, core;
    const auto addPoint = [&](double z, double y) {
        glow.push_back({kPlane + 22, y, z});
        core.push_back({kPlane + 44, y, z});
    };
    addPoint(z0, (y0 + y1) / 2); // it closes halfway along a side, where both ends agree
    for (int corner = 0; corner < 4; ++corner)
        for (int step = 0; step <= 6; ++step) {
            const double a = kPi * (1.0 + corner * 0.5 + step / 12.0);
            addPoint(centers[corner].z + kRound * std::cos(a),
                     centers[corner].y + kRound * std::sin(a));
        }
    addPoint(z0, (y0 + y1) / 2);
    addTube(out, kLampSurface, glow, 34, 10, {0xC8, 0x3C, 0xA4});
    addTube(out, kLampSurface, core, 19, 8, {0xFF, 0x9C, 0xE4});

    constexpr double kBoards[][2] = {{80, 103.6}, {111, 133.6}, {143, 165.2}};
    for (const int side : {-1, 1})
        for (const auto &[first, last] : kBoards) {
            const double a = -side * (kLeft + (first - 0.5) * kTexel);
            const double b = -side * (kLeft + (last - 0.5) * kTexel);
            addBlock(out, wall, kShelfSurface,
                     {std::min(a, b), std::max(a, b), rowY(17), rowY(40)}, 46, 5, 5,
                     {{1.9, 0.6, 1.3, 1.3}}, 1.0);
        }
}

// ---------------------------------------------------------------------------
// The walls

// One piece of the tiled texture: 36 columns by 36 rows, tiles of five and joints of one.
struct Tiling {
    double h0, h1;
    double u0, u1; // columns at both ends
};
constexpr double kTiledTop = -28;
double tiledY(double row) { return kTiledTop + row * (kFloor - kTiledTop) / 35; }

void addTiles(Editor &out, const Canvas &wall, const Tiling &t) {
    constexpr double kBevel = 7, kRaise = 9;
    const auto position = [&](double u) {
        return t.h0 + (u - t.u0) * (t.h1 - t.h0) / (t.u1 - t.u0);
    };
    const double joint = tiledY(6);
    for (int i = 0; i < 6; ++i) {
        const double a = position(std::max(6 * i + 0.5, 0.0));
        const double b = position(std::min(6 * i + 5.5, 35.0));
        const double low = std::min(a, b), high = std::max(a, b);
        if (low < t.h0 - 1 || high > t.h1 + 1)
            continue;
        for (int j = 0; j < 4; ++j) {
            const Rect r{low, high, tiledY(6.5 + 6 * j), tiledY(11.5 + 6 * j)};
            const Rect f{r.h0 + kBevel, r.h1 - kBevel, r.y0 + kBevel, r.y1 - kBevel};
            const struct {
                double ha, ya, hb, yb, hc, yc, hd, yd;
                double nh, ny, shade;
            } sides[] = {{r.h0, r.y0, r.h1, r.y0, f.h1, f.y0, f.h0, f.y0, 0, -1, 0.95},
                         {r.h1, r.y0, r.h1, r.y1, f.h1, f.y1, f.h1, f.y0, 1, 0, 0.6},
                         {r.h1, r.y1, r.h0, r.y1, f.h0, f.y1, f.h1, f.y1, 0, 1, 0.35},
                         {r.h0, r.y1, r.h0, r.y0, f.h0, f.y0, f.h0, f.y1, -1, 0, 0.6}};
            for (const auto &s : sides) { // glazed edges catch the colour of the joints
                const Vec3 n = wall.direction(s.nh, s.ny, 0.8);
                wall.add(out, kLacquerSurface,
                         {{wall.at(s.ha, s.ya, 0), n, s.ha, joint, s.shade},
                          {wall.at(s.hb, s.yb, 0), n, s.hb, joint, s.shade},
                          {wall.at(s.hc, s.yc, kRaise), n, s.hc, joint, s.shade * 0.8},
                          {wall.at(s.hd, s.yd, kRaise), n, s.hd, joint, s.shade * 0.8}},
                         nullptr);
            }
            addFace(out, wall, kLacquerSurface, f, kRaise, 1.25, nullptr);
        }
    }
}

// Chair rail, tiles and skirting. `trim` shortens the mouldings at the room's corners, so that
// those of two walls do not overlap.
void addDado(Editor &out, const Canvas &wall, const std::vector<Tiling> &tilings, double trim) {
    constexpr double kRail[][2] = {{0, 0},      {46, 0},     {52, 0.25},  {52, 1.2},
                                   {44, 1.5},   {28, 1.7},   {28, 2.3},   {38, 2.7},
                                   {40, 3},     {40, 4.8},   {30, 5.3},   {0, 5.5}};
    constexpr double kSkirting[][2] = {{0, 30.5}, {14, 30.5}, {24, 30.8}, {30, 31.4},
                                       {30, 35},  {0, 35}};
    const auto sectionOf = [](const auto &rows) {
        std::vector<Section> section;
        const double first = tiledY(rows[0][1]);
        for (const auto &[depth, row] : rows) {
            const double y = tiledY(row);
            // The very top shows the middle of its first row.
            section.push_back({depth, y, y > first ? y : tiledY(row + 0.5)});
        }
        return section;
    };
    const std::vector<Section> rail = sectionOf(kRail), skirting = sectionOf(kSkirting);
    std::vector<std::pair<double, double>> runs;
    for (const Tiling &t : tilings) {
        if (!wall.shows((t.h0 + t.h1) / 2, 600, 0x7F3E, 0x1F))
            continue;
        addTiles(out, wall, t);
        if (!runs.empty() && runs.back().second == t.h0)
            runs.back().second = t.h1;
        else
            runs.push_back({t.h0, t.h1});
    }
    for (const auto &[from, to] : runs) {
        const double h0 = from == -6667 ? from + trim : from, h1 = to == 6667 ? to - trim : to;
        addMoulding(out, wall, kMetalSurface, h0, h1, rail, 1.2, true);
        addMoulding(out, wall, kMetalSurface, h0, h1, skirting, 1.2, true);
    }
}

struct Picture {
    double c0, c1, r0, r1; // outside of the frame, which is four texels wide
    Painted art[2];
};

// `half` is the half texel, whose sign depends on which way the art runs.
void addPictures(Editor &out, const Canvas &wall, double half,
                 const std::vector<Picture> &pictures) {
    constexpr Profile kMoulding[] = {{0, 0},    {0, 34}, {0.12, 44}, {0.45, 44},
                                     {0.7, 26}, {1, 18}, {1, 0}};
    constexpr double kWidth = 4;
    const auto column = [&](double c) { return -20000.0 / 3 + (c + half) * kTexel; };
    for (const Picture &p : pictures) {
        if (!showsAll(wall, p.art))
            continue;
        addFrame(out, wall, {column(p.c0), column(p.c1), rowY(p.r0), rowY(p.r1)},
                 {column(p.c0 + kWidth), column(p.c1 - kWidth), rowY(p.r0 + kWidth),
                  rowY(p.r1 - kWidth)},
                 kMoulding, {{1.6, 0.6, 0.95, 0.95}});
    }
}

constexpr double kTrim = 52; // depth of the chair rail

} // namespace

void refineDinerMesh(Mesh &mesh) {
    const bool bar = spans(mesh, {-9333, kCeiling, -6667}, {-5722, kFloor, 6667});
    const bool right = spans(mesh, {-6667, kCeiling, 6667}, {6667, kFloor, 6667});
    const bool door = spans(mesh, {6667, kCeiling, -6667}, {6667, kFloor, 6667});
    const bool left = spans(mesh, {-6667, kCeiling, -6667}, {6667, kFloor, -4111});
    if (!bar && !right && !door && !left)
        return;
    Editor editor(mesh);
    if (bar) {
        const Canvas front(editor, Canvas::Facing::X, -6667, 1);
        if (!front.shows(600, 600, 0x7E3A, 0x0D) || !front.shows(-600, 600, 0x7E3A, 0x0D))
            return;
        for (const double z : {-3333.0, -2000.0, -667.0, 667.0, 2000.0, 3333.0})
            addStool(editor, z);
        addCounterEdge(editor);
        addKitchen(editor);
        addSign(editor, front);
        addDado(editor, front, {{-6667, -5333, 0, 35}, {5333, 6667, 0, 35}}, kTrim);
    } else if (right) {
        const Canvas wall(editor, Canvas::Facing::Z, 6667, -1);
        addDado(editor, wall,
                {{-6667, -5333, 0, 35}, {-5333, -4000, 0, 35}, {-4000, -2667, 0, 35},
                 {-2667, -1333, 0, 35}, {-1333, 0, 0, 35},     {0, 1333, 0, 35},
                 {1333, 2667, 0, 35},   {2667, 4000, 0, 35},   {4000, 5333, 0, 35},
                 {5333, 6667, 0, 35}},
                0);
        addPictures(editor, wall, -0.5,
                    {{71, 153, 22, 85,
                      {{-4700, -2000, 0x7EBB, 0x0E}, {-3300, -2000, 0x7EBD, 0x0E}}},
                     {278, 320, 11, 95,
                      {{200, -2000, 0x7EBF, 0x1E}, {1000, -2000, 0x7EBF, 0x1E}}},
                     {344, 430, 22, 81,
                      {{2000, -2000, 0x7E79, 0x1E}, {3300, -2000, 0x7E7B, 0x0E}}}});
    } else if (door) {
        const Canvas wall(editor, Canvas::Facing::X, 6667, -1);
        addDado(editor, wall,
                {{-6667, -5333, 35, 0}, {-5333, -4000, 35, 0}, {-4000, -2667, 35, 0},
                 {-2667, -1333, 35, 0}, {2667, 4000, 35, 0},   {4000, 5333, 35, 0},
                 {5333, 6667, 35, 0}},
                kTrim);
        addPictures(editor, wall, 0.5,
                    {{67, 150, 17, 88,
                      {{-4700, -2000, 0x7E34, 0x1E}, {-3300, -2000, 0x7E7E, 0x0E}}}});
    } else {
        const Canvas wall(editor, Canvas::Facing::Z, -6667, 1);
        addDado(editor, wall,
                {{-6667, -5333, 35, 0}, {-5333, -4000, 35, 0}, {-4000, -2667, 35, 0},
                 {-2667, -1333, 35, 0}, {-1333, 0, 35, 0},     {0, 1333, 35, 0},
                 {1333, 2000, 35, 17},  {3333, 4000, 35, 17},  {4000, 4139, 35, 32},
                 {5194, 5333, 3, 0},    {5333, 6667, 35, 0}},
                0);
        addPictures(editor, wall, 0.5,
                    {{68, 151, 22, 84,
                      {{-4700, -2000, 0x7EF9, 0x1D}, {-3300, -2000, 0x7F3F, 0x0D}}},
                     {224, 290, 27, 75,
                      {{-600, -2000, 0x7EB9, 0x1D}, {200, -2000, 0x7EFF, 0x0D}}},
                     {300, 341, 20, 88,
                      {{1000, -2000, 0x7EFF, 0x0D}, {1500, -2000, 0x7EFD, 0x0D}}}});
    }
    editor.write(mesh);
}

} // namespace billiards::native
