// Native room for the Trick Shot table, by djultra64.
//
// The camera orbits up to some 5900 units from the middle and 7000 above the bed. The walls
// stand beyond that, the ceiling is left out when the eye is over it, and nothing hangs over
// the table or stands between it and the seats, which stay lower than the eye.
#include "trick_room.hpp"
#include "room_detail.hpp"
#include "room_shapes.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <utility>
#include <vector>

namespace billiards::native {
namespace {

using namespace shapes;

constexpr double kLength = 7600, kWidth = 6200; // half sizes, along x and z
constexpr double kTop = -3300, kGround = 1306;
constexpr double kBeams = -3190; // underside

struct Finish {
    Surface surface;
    Color color; // under a light of 1
};
constexpr Finish kWood{kPanelSurface, {42, 26, 17}};
constexpr Finish kDeepWood{kPanelSurface, {25, 16, 11}};
constexpr Finish kBoard{kLacquerSurface, {30, 19, 12}};
constexpr Finish kPolished{kLacquerSurface, {38, 23, 15}}; // turned wood and furniture
constexpr Finish kCloth{kCarpetSurface, {17, 28, 25}};     // on the walls
constexpr Finish kLeather{kLeatherSurface, {27, 38, 33}};
constexpr Finish kBrass{Surface::PocketTrim, {84, 62, 32}};
constexpr Finish kShade{kLampSurface, {255, 186, 102}};
constexpr Finish kPane{kLampSurface, {66, 41, 19}};
constexpr Finish kSlate{kLacquerSurface, {25, 31, 32}};
constexpr Finish kIvory{kLacquerSurface, {118, 108, 88}};
constexpr Finish kBlack{kLacquerSurface, {9, 9, 10}};
constexpr Finish kMaple{Surface::Rack, {132, 88, 44}};
constexpr Finish kButt{Surface::Rack, {46, 20, 14}};
constexpr Finish kChalk{Surface::Rack, {34, 74, 96}};
constexpr Color kBalls[] = {{122, 90, 20}, {18, 36, 88}, {106, 24, 18}, {50, 26, 70}, {14, 66, 40}};

// ---------------------------------------------------------------------------
// Light, painted into the colours

struct Lamp {
    Vec3 at;
    double power, width, height; // reach of its glow
};

const std::vector<Lamp> &lamps() {
    static const std::vector<Lamp> list = [] {
        std::vector<Lamp> out;
        for (const double side : {-1.0, 1.0}) {
            for (const double x : {-5700.0, -1900.0, 1900.0, 5700.0})
                out.push_back({{x, -1350, side * (kWidth - 230)}, 1.0, 900, 1100});
            for (const double z : {-3720.0, -1240.0, 1240.0, 3720.0})
                out.push_back({{side * (kLength - 230), -1350, z}, 1.0, 900, 1100});
            for (const double x : {-2850.0, 2850.0}) // pictures
                out.push_back({{x, -1700, side * (kWidth - 100)}, 0.8, 480, 650});
        }
        out.push_back({{-kLength + 100, -1700, 0}, 1.0, 800, 1000}); // cue rack
        for (const double x : {-2600.0, -1400.0, 1400.0, 2600.0}) // little tables
            out.push_back({{x, 420, -kWidth + 1250}, 0.8, 520, 420});
        return out;
    }();
    return list;
}

Color lightAt(Vec3 p) {
    const double a = std::max(0.0, std::fabs(p.x) - 1900) / 1900;
    const double b = std::max(0.0, std::fabs(p.z) - 1060) / 1700;
    double glow = 0.85 * std::exp(-a * a - b * b); // what the table's own light spills
    for (const Lamp &lamp : lamps()) {
        const Vec3 d = p - lamp.at;
        const double away = (d.x * d.x + d.z * d.z) / (lamp.width * lamp.width) +
                            d.y * d.y / (lamp.height * lamp.height);
        if (away < 9)
            glow += lamp.power * std::exp(-away);
    }
    glow = std::min(glow, 1.5);
    return {0.55 + 1.25 * glow, 0.55 + 0.93 * glow, 0.6 + 0.58 * glow};
}

Color painted(const Finish &finish, Vec3 p, double shade) {
    if (finish.surface == kLampSurface)
        return finish.color;
    const Color light = lightAt(p);
    Color out;
    for (std::size_t k = 0; k < 3; ++k)
        out[k] = finish.color[k] * light[k] * shade;
    return out;
}

// ---------------------------------------------------------------------------
// Pieces. All of them are placed on a wall: `h` along it, `y` down, `depth` into the room.

struct Builder {
    Editor out{Mesh{}};
    Canvas wall;

    Builder(Canvas::Facing facing, double plane, double inward)
        : wall(out, facing, plane, inward) {}
};

struct Spot {
    double h, y, depth;
};

int cells(const Spot &a, const Spot &b) {
    constexpr double kCell = 400; // fine enough for the light
    const double size = std::hypot(b.h - a.h, b.y - a.y, b.depth - a.depth);
    return std::max(1, int(std::ceil(size / kCell - 1e-6)));
}

// `a` to `b` to `c` to `d` goes around it.
void quad(Builder &b, const Finish &finish, Vec3 normal, Spot p0, Spot p1, Spot p2, Spot p3,
          double shade) {
    const int columns = std::max(cells(p0, p1), cells(p3, p2));
    const int rows = std::max(cells(p0, p3), cells(p1, p2));
    const Vec3 n = b.wall.direction(normal.x, normal.y, normal.z);
    const Vec3 v0 = b.wall.at(p0.h, p0.y, p0.depth), v1 = b.wall.at(p1.h, p1.y, p1.depth);
    const Vec3 v2 = b.wall.at(p2.h, p2.y, p2.depth), v3 = b.wall.at(p3.h, p3.y, p3.depth);
    const auto corner = [&](int column, int row) {
        const double s = double(column) / columns, t = double(row) / rows;
        const Vec3 p = (v0 * (1 - s) + v1 * s) * (1 - t) + (v3 * (1 - s) + v2 * s) * t;
        return Point{p, n, painted(finish, p, shade)};
    };
    for (int i = 0; i < columns; ++i)
        for (int j = 0; j < rows; ++j)
            addPlain(b.out, finish.surface,
                     {corner(i, j), corner(i + 1, j), corner(i + 1, j + 1), corner(i, j + 1)});
}

void face(Builder &b, const Finish &finish, const Rect &r, double depth) {
    quad(b, finish, {0, 0, 1}, {r.h0, r.y0, depth}, {r.h1, r.y0, depth}, {r.h1, r.y1, depth},
         {r.h0, r.y1, depth}, 1);
}

// The four slopes between a rectangle and another inside it.
void slopes(Builder &b, const Finish &finish, const Rect &r, double depth, const Rect &s,
            double depthS) {
    const double rise = depthS - depth;
    const double top = s.y0 - r.y0, bottom = r.y1 - s.y1, left = s.h0 - r.h0, right = r.h1 - s.h1;
    const double up = rise > 0 ? 1.5 : 0.5, down = rise > 0 ? 0.5 : 1.5;
    const Spot r0{r.h0, r.y0, depth}, r1{r.h1, r.y0, depth}, r2{r.h1, r.y1, depth},
        r3{r.h0, r.y1, depth};
    const Spot s0{s.h0, s.y0, depthS}, s1{s.h1, s.y0, depthS}, s2{s.h1, s.y1, depthS},
        s3{s.h0, s.y1, depthS};
    quad(b, finish, {0, -rise, top}, r0, r1, s1, s0, up);
    quad(b, finish, {0, rise, bottom}, s3, s2, r2, r3, down);
    quad(b, finish, {-rise, 0, left}, r0, s0, s3, r3, 0.8);
    quad(b, finish, {rise, 0, right}, s1, r1, r2, s2, 0.8);
}

Rect inset(const Rect &r, double by) { return {r.h0 + by, r.h1 - by, r.y0 + by, r.y1 - by}; }

void box(Builder &b, const Finish &finish, const Rect &r, double from, double to, double bevel) {
    slopes(b, finish, r, from, r, to - bevel);
    slopes(b, finish, r, to - bevel, inset(r, bevel), to);
    face(b, finish, inset(r, bevel), to);
}

// A raised strip along the edges of a rectangle.
void moulding(Builder &b, const Finish &finish, const Rect &r, double depth, double width) {
    slopes(b, finish, r, depth, inset(r, width * 0.3), depth + width * 0.4);
    slopes(b, finish, inset(r, width * 0.3), depth + width * 0.4, inset(r, width * 0.7),
           depth + width * 0.4);
    slopes(b, finish, inset(r, width * 0.7), depth + width * 0.4, inset(r, width), depth);
}

void turned(Builder &b, const Finish &finish, double h, double depth,
            const std::vector<Ring> &rings, int segments) {
    const Vec3 axis = b.wall.at(h, 0, depth);
    addTurned(b.out, finish.surface, axis.x, axis.z, rings, segments,
              [&](double y, double, int) { return painted(finish, {axis.x, y, axis.z}, 1); });
}

void tube(Builder &b, const Finish &finish, const std::vector<Spot> &path, double radius,
          int segments) {
    std::vector<Vec3> points;
    for (const Spot &p : path)
        points.push_back(b.wall.at(p.h, p.y, p.depth));
    addTube(b.out, finish.surface, points, radius, segments,
            painted(finish, points[points.size() / 2], 1));
}

void disc(Builder &b, const Finish &finish, double h, double y, double depth, double radius) {
    constexpr int kSegments = 28;
    std::vector<Point> points;
    for (int i = 0; i < kSegments; ++i) {
        const double a = 2.0 * kPi * i / kSegments;
        const Vec3 p = b.wall.at(h + radius * std::cos(a), y + radius * std::sin(a), depth);
        points.push_back({p, b.wall.direction(0, 0, 1), painted(finish, p, 1)});
    }
    addPlain(b.out, finish.surface, points);
}

// ---------------------------------------------------------------------------
// Layout: walls

void addSconce(Builder &b, double h) {
    box(b, kBrass, {h - 55, h + 55, -1330, -1010}, 70, 86, 6);
    tube(b, kBrass, {{h, -1130, 84}, {h, -1118, 150}, {h, -1140, 205}, {h, -1200, 230}}, 13, 10);
    turned(b, kBrass, h, 230, {{-1236, 0}, {-1236, 44}, {-1218, 50}, {-1196, 26}, {-1186, 0}}, 20);
    turned(b, kShade, h, 230, {{-1500, 0}, {-1500, 88}, {-1240, 122}, {-1240, 0}}, 28);
    turned(b, kBrass, h, 230, {{-1508, 80}, {-1508, 93}, {-1494, 94}, {-1494, 84}}, 28);
    turned(b, kBrass, h, 230, {{-1246, 118}, {-1246, 127}, {-1234, 128}, {-1234, 114}}, 28);
}

// Panelling between pilasters: cloth above the rail, wood below it.
void addPanelling(Builder &b, double half, int bays) {
    const double step = 2 * half / bays;
    for (int i = 0; i < bays; ++i) {
        const double h0 = -half + step * i + 130;
        const double h1 = -half + step * (i + 1) - 130;
        face(b, kCloth, {h0, h1, -3130, 60}, 0);
        moulding(b, kWood, inset({h0, h1, -3080, 10}, 70), 0, 60);
        face(b, kDeepWood, {h0, h1, 190, 1130}, 0);
        slopes(b, kWood, inset({h0, h1, 190, 1130}, 80), 0, inset({h0, h1, 190, 1130}, 124), 28);
        face(b, kWood, inset({h0, h1, 190, 1130}, 124), 28);
    }
    for (int i = 0; i < bays + 1; ++i) {
        const double h = -half + step * i;
        box(b, kWood, {h - 130, h + 130, -3130, 1130}, 0, 70, 12);
        box(b, kBrass, {h - 142, h + 142, -2990, -2962}, 0, 84, 6);
        box(b, kBrass, {h - 142, h + 142, 1050, 1078}, 0, 84, 6);
    }
    box(b, kDeepWood, {-half, half, kTop, -3130}, 0, 170, 40);
    box(b, kWood, {-half, half, 60, 190}, 0, 92, 18);
    box(b, kBrass, {-half, half, 115, 135}, 92, 104, 3);
    box(b, kDeepWood, {-half, half, 1130, kGround}, 0, 98, 14);
}

// A round bar along the wall, closed at both ends.
void rod(Builder &b, const Finish &finish, double h0, double h1, double y, double depth,
         double radius) {
    constexpr int kSegments = 12;
    tube(b, finish, {{h0, y, depth}, {h1, y, depth}}, radius, kSegments);
    for (const double h : {h0, h1}) {
        std::vector<Point> points;
        for (int i = 0; i < kSegments; ++i) {
            const double a = 2.0 * kPi * i / kSegments;
            const Vec3 p = b.wall.at(h, y + radius * std::cos(a), depth + radius * std::sin(a));
            const Vec3 n = b.wall.direction(h - (h0 + h1) * 0.5, 0, 0);
            points.push_back({p, n, painted(finish, p, 1)});
        }
        addPlain(b.out, finish.surface, points);
    }
}

// A lamp over something on the wall, `half` long.
void addPictureLamp(Builder &b, double h, double y, double half) {
    tube(b, kBrass, {{h, y + 40, 0}, {h, y - 20, 90}, {h, y, 210}}, 10, 8);
    rod(b, kBrass, h - half, h + half, y, 210, 26);
    rod(b, kShade, h - half + 14, h + half - 14, y + 16, 206, 17);
}

void addPicture(Builder &b, double h, bool rack) {
    const double y = -1420;
    box(b, kSlate, {h - 430, h + 430, y - 500, y + 500}, 0, 20, 2);
    moulding(b, kPolished, {h - 470, h + 470, y - 540, y + 540}, 4, 90);
    moulding(b, kBrass, {h - 372, h + 372, y - 442, y + 442}, 20, 14);
    if (rack) { // nine balls
        for (int row = 0; row < 5; ++row) {
            const int count = 3 - std::abs(row - 2);
            for (int i = 0; i < count; ++i) {
                const double x = h + (i - (count - 1) * 0.5) * 142;
                const Finish ball{kLacquerSurface, kBalls[(row * 2 + i) % 5]};
                disc(b, ball, x, y + (row - 2) * 123, 30, 66);
                disc(b, kIvory, x, y + (row - 2) * 123, 40, 24);
            }
        }
    } else { // the eight
        disc(b, kBlack, h, y, 30, 270);
        disc(b, kIvory, h, y, 40, 118);
        disc(b, kBlack, h, y - 36, 50, 40);
        disc(b, kBlack, h, y + 38, 50, 48);
        disc(b, kIvory, h, y - 36, 60, 17);
        disc(b, kIvory, h, y + 38, 60, 22);
    }
    addPictureLamp(b, h, y - 640, 230);
}

void addCueRack(Builder &b) {
    box(b, kPolished, {-860, 860, -2420, -190}, 0, 34, 14);
    moulding(b, kBrass, {-810, 810, -2370, -240}, 34, 14);
    box(b, kPolished, {-780, 780, -1760, -1690}, 34, 128, 8);
    box(b, kPolished, {-780, 780, -396, -320}, 34, 170, 8);
    box(b, kBrass, {-780, 780, -366, -350}, 170, 182, 2);
    for (int i = 0; i < 10; ++i) {
        const double h = -648 + 144 * i;
        turned(b, kChalk, h, 100, {{-2286, 0}, {-2285, 7}, {-2281, 9.5}, {-2272, 10}}, 12);
        turned(b, kIvory, h, 100, {{-2272, 10}, {-2249, 10.4}}, 12);
        turned(b, kMaple, h, 100, {{-2249, 10.4}, {-1300, 19.5}}, 12);
        turned(b, kBrass, h, 100, {{-1300, 19.5}, {-1299, 21}, {-1262, 21.4}, {-1261, 20}}, 12);
        turned(b, kButt, h, 100, {{-1261, 20}, {-396, 28}}, 12);
    }
    addPictureLamp(b, 0, -2560, 520);
}

// A double door, over the rail and the skirting.
void addDoor(Builder &b) {
    box(b, kWood, {-980, 980, -1980, kGround}, 0, 120, 16);
    moulding(b, kPolished, {-960, 960, -1960, 1290}, 120, 90);
    box(b, kPane, {-770, 770, -1800, -1580}, 120, 132, 1);
    moulding(b, kBrass, {-790, 790, -1820, -1560}, 128, 28);
    tube(b, kPolished, {{-257, -1800, 134}, {-257, -1580, 134}}, 12, 8);
    tube(b, kPolished, {{257, -1800, 134}, {257, -1580, 134}}, 12, 8);
    for (const double side : {-1.0, 1.0}) {
        const double h = side * 390;
        box(b, kPolished, {h - 376, h + 376, -1480, 1290}, 120, 138, 6);
        moulding(b, kWood, {h - 290, h + 290, -1390, -80}, 138, 50);
        moulding(b, kWood, {h - 290, h + 290, 190, 1180}, 138, 50);
        const double grip = side * 74;
        tube(b, kBrass, {{grip, -330, 138}, {grip, -330, 200}, {grip, 130, 200}, {grip, 130, 138}},
             15, 10);
        box(b, kBrass, {h - 330, h + 330, 1206, 1276}, 138, 150, 2);
    }
}

// ---------------------------------------------------------------------------
// Layout: seats, all along the walls

void addBench(Builder &b, double h0) {
    box(b, kDeepWood, {h0, h0 + 3300, 930, kGround}, 0, 610, 10);
    box(b, kBrass, {h0, h0 + 3300, 1150, 1166}, 610, 622, 2);
    for (int i = 0; i < 3; ++i) {
        const double h = h0 + 1100 * i;
        box(b, kLeather, {h + 6, h + 1094, 250, 790}, 0, 230, 40);
        box(b, kLeather, {h + 6, h + 1094, 770, 930}, 0, 690, 36);
    }
}

void addLittleTable(Builder &b, double h) {
    const double depth = 1250;
    turned(b, kPolished, h, depth, {{520, 0}, {520, 318}, {526, 326}}, 40);
    turned(b, kBrass, h, depth, {{526, 326}, {530, 331}, {548, 331}, {552, 326}}, 40);
    turned(b, kPolished, h, depth, {{552, 326}, {560, 300}, {566, 0}}, 40);
    turned(b, kBrass, h, depth, {{560, 30}, {1240, 30}, {1262, 60}, {1284, 200}, {1306, 214}}, 28);
    turned(b, kBrass, h, depth, {{360, 0}, {360, 9}, {486, 9}, {500, 44}, {520, 52}}, 20);
    turned(b, kShade, h, depth, {{262, 0}, {262, 52}, {392, 92}, {392, 0}}, 28);
}

void addStool(Builder &b, double h) {
    const double depth = 860;
    turned(b, kLeather, h, depth, {{306, 0}, {307, 110}, {312, 170}, {322, 204}, {338, 218},
                                   {356, 214}, {372, 200}}, 36);
    turned(b, kBrass, h, depth, {{370, 200}, {374, 208}, {392, 208}, {396, 196}, {400, 0}}, 36);
    turned(b, kBrass, h, depth, {{396, 30}, {1250, 30}, {1268, 60}, {1288, 180}, {1306, 192}}, 28);
    turned(b, kBrass, h, depth, {{974, 30}, {980, 150}, {992, 158}, {1004, 150}, {1010, 30}}, 28);
}

void addLedge(Builder &b) {
    box(b, kPolished, {-3650, 3650, 16, 52}, 0, 440, 10);
    box(b, kBrass, {-3650, 3650, 28, 40}, 440, 452, 2);
    for (int i = 0; i < 5; ++i) {
        const double h = -3400 + 1700 * i;
        tube(b, kBrass, {{h, 330, 10}, {h, 260, 100}, {h, 130, 220}, {h, 48, 390}}, 14, 10);
    }
}

// ---------------------------------------------------------------------------
// Layout: floor and ceiling. Here `h` is x and `depth` is z.

struct Strip { // of the rug, starting this far from its edge
    double from;
    Color color;
};
constexpr double kRugX = 4300, kRugZ = 3100;
constexpr Strip kStrips[] = {
    {0, {12, 17, 19}},   {70, {74, 55, 27}},  {112, {15, 23, 25}},
    {330, {74, 55, 27}}, {356, {18, 28, 30}},
};

// The table keeps its own light from the floor under it.
double underTable(double x, double z) {
    const double out = std::max(std::fabs(x) - 1650, std::fabs(z) - 830);
    const double t = std::clamp(out / 700, 0.0, 1.0);
    return 0.3 + 0.7 * t * t * (3 - 2 * t);
}

void floorCell(Builder &b, const Finish &finish, double x0, double x1, double z0, double z1,
               double tone) {
    const auto corner = [&](double x, double z) {
        const Vec3 p{x, kGround, z};
        return Point{p, {0, -1, 0}, painted(finish, p, tone * underTable(x, z))};
    };
    addPlain(b.out, finish.surface,
             {corner(x0, z0), corner(x1, z0), corner(x1, z1), corner(x0, z1)});
}

// The strips, then even cells, the same from both sides.
std::vector<double> rugEdges(double half) {
    std::vector<double> edges;
    for (const Strip &strip : kStrips)
        edges.push_back(strip.from - half);
    const double inner = half - kStrips[std::size(kStrips) - 1].from;
    const int count = int(std::ceil(2 * inner / 260));
    for (int i = 1; i < count; ++i)
        edges.push_back(-inner + 2 * inner * i / count);
    for (std::size_t i = std::size(kStrips); i-- > 0;)
        edges.push_back(half - kStrips[i].from);
    return edges;
}

void addRug(Builder &b) {
    const std::vector<double> xs = rugEdges(kRugX), zs = rugEdges(kRugZ);
    const std::size_t columns = xs.size() - 1, rows = zs.size() - 1;
    for (std::size_t i = 0; i < columns; ++i)
        for (std::size_t j = 0; j < rows; ++j) {
            const std::size_t strip =
                std::min({i, columns - 1 - i, j, rows - 1 - j, std::size(kStrips) - 1});
            floorCell(b, {kCarpetSurface, kStrips[strip].color}, xs[i], xs[i + 1], zs[j],
                      zs[j + 1], 1);
        }
}

// Boards along the table, each of its own tone. They stop at the rug.
void addBoards(Builder &b) {
    constexpr int kRows = 40, kColumns = 38;
    constexpr double kTones[] = {1.0, 0.82, 1.12, 0.9, 1.2, 0.76, 1.05};
    const double wide = 2 * kWidth / kRows, step = 2 * kLength / kColumns;
    for (int j = 0; j < kRows; ++j) {
        const double z0 = -kWidth + wide * j, z1 = z0 + wide;
        for (int i = 0; i < kColumns; ++i) {
            const double x0 = -kLength + step * i, x1 = x0 + step;
            const double tone = kTones[((i + j * 3) / 5 + j * 5) % 7];
            if (z0 < kRugZ - 1e-6 && z1 > 1e-6 - kRugZ && x0 < kRugX && x1 > -kRugX) {
                // Up to the edge of the rug, where the cell is cut by it.
                if (x0 < -kRugX)
                    floorCell(b, kBoard, x0, -kRugX, z0, z1, tone);
                else if (x1 > kRugX)
                    floorCell(b, kBoard, kRugX, x1, z0, z1, tone);
                continue;
            }
            floorCell(b, kBoard, x0, x1, z0, z1, tone);
        }
    }
}

// Coffers between beams that meet the pilasters.
void addCoffers(Builder &b) {
    constexpr int kColumns = 8, kRows = 5;
    const double stepX = 2 * kLength / kColumns, stepZ = 2 * kWidth / kRows;
    for (int i = 0; i < kColumns; ++i)
        for (int j = 0; j < kRows; ++j) {
            const double x0 = -kLength + stepX * i, x1 = x0 + stepX;
            const double z0 = -kWidth + stepZ * j, z1 = z0 + stepZ;
            const double x[] = {x0, x1, x1, x0}, z[] = {z0, z0, z1, z1};
            const double u[] = {x0 + 120, x1 - 120, x1 - 120, x0 + 120};
            const double v[] = {z0 + 120, z0 + 120, z1 - 120, z1 - 120};
            const double inX[] = {0, -1, 0, 1}, inZ[] = {1, 0, -1, 0};
            for (int k = 0; k < 4; ++k) {
                const int l = (k + 1) & 3;
                quad(b, kWood, {0, 1, 0}, {x[k], kBeams, z[k]}, {x[l], kBeams, z[l]},
                     {u[l], kBeams, v[l]}, {u[k], kBeams, v[k]}, 1);
                quad(b, kWood, {inX[k], 0, inZ[k]}, {u[k], kBeams, v[k]}, {u[l], kBeams, v[l]},
                     {u[l], kTop, v[l]}, {u[k], kTop, v[k]}, 0.8);
            }
            quad(b, kDeepWood, {0, 1, 0}, {u[0], kTop, v[0]}, {u[1], kTop, v[1]},
                 {u[2], kTop, v[2]}, {u[3], kTop, v[3]}, 1);
        }
}

// ---------------------------------------------------------------------------
// The room

struct Piece {
    std::shared_ptr<const Mesh> mesh;
    Vec3 inward;
    double plane;
};

Piece finish(Builder &b, int index, Vec3 inward, double plane) {
    // World counts its ids up from one. These are out of its reach.
    constexpr std::uint64_t kFirstId = 0xFFFFFFFF00000000u;
    const auto mesh = std::make_shared<Mesh>();
    mesh->id = kFirstId + unsigned(index);
    for (const Group &group : b.out.groups)
        if (!group.vertices.empty())
            mesh->low = mesh->high = load(group.vertices.front().position);
    b.out.write(*mesh);
    return {mesh, inward, plane};
}

std::vector<Piece> build() {
    std::vector<Piece> room;
    for (const double side : {-1.0, 1.0}) { // the long walls, then the short ones
        Builder b(Canvas::Facing::Z, side * kWidth, -side);
        addPanelling(b, kLength, 8);
        for (const double x : {-5700.0, -1900.0, 1900.0, 5700.0})
            addSconce(b, x);
        for (const double x : {-2850.0, 2850.0})
            addPicture(b, x, side * x > 0);
        if (side < 0) {
            for (const double x : {-3650.0, 350.0})
                addBench(b, x);
            for (const double x : {-2600.0, -1400.0, 1400.0, 2600.0})
                addLittleTable(b, x);
        } else {
            addLedge(b);
            for (const double x : {-2550.0, -850.0, 850.0, 2550.0})
                addStool(b, x);
        }
        room.push_back(finish(b, int(room.size()), {0, 0, -side}, -kWidth));
    }
    for (const double side : {-1.0, 1.0}) {
        Builder b(Canvas::Facing::X, side * kLength, -side);
        addPanelling(b, kWidth, 5);
        for (const double z : {-3720.0, -1240.0, 1240.0, 3720.0})
            addSconce(b, z);
        if (side < 0)
            addCueRack(b);
        else
            addDoor(b);
        room.push_back(finish(b, int(room.size()), {-side, 0, 0}, -kLength));
    }
    Builder ground(Canvas::Facing::Z, 0, 1), ceiling(Canvas::Facing::Z, 0, 1);
    addRug(ground);
    addBoards(ground);
    room.push_back(finish(ground, int(room.size()), {}, 0));
    addCoffers(ceiling);
    room.push_back(finish(ceiling, int(room.size()), {0, 1, 0}, kBeams));
    return room;
}

} // namespace

void addTrickRoom(Scene &scene) {
    for (const Instance &instance : scene.instances)
        if (instance.part == Part::Room)
            return;
    static const std::vector<Piece> room = build();
    for (const Piece &piece : room) {
        Instance instance;
        instance.part = Part::Room;
        instance.index = std::uint8_t(&piece - room.data());
        instance.inward = piece.inward;
        instance.plane = piece.plane;
        instance.mesh = piece.mesh;
        // The table's own lens, so that its legs stay where they stand on the floor.
        instance.projection = scene.camera.projection;
        scene.instances.push_back(std::move(instance));
    }
}

} // namespace billiards::native
