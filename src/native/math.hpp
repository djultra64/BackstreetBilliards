// Backstreet Billiards native transforms, by djultra64.
#pragma once

#include <algorithm>
#include <cmath>
#include <numbers>

namespace billiards::video {

struct Vec3 {
    double x = 0.0, y = 0.0, z = 0.0;
};

struct Mat3 {
    double m[3][3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
};

// p' = r * p + t
struct Affine {
    Mat3 r;
    Vec3 t;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline double length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

inline Vec3 operator*(const Mat3 &a, Vec3 v) {
    return {a.m[0][0] * v.x + a.m[0][1] * v.y + a.m[0][2] * v.z,
            a.m[1][0] * v.x + a.m[1][1] * v.y + a.m[1][2] * v.z,
            a.m[2][0] * v.x + a.m[2][1] * v.y + a.m[2][2] * v.z};
}

inline Mat3 operator*(const Mat3 &a, const Mat3 &b) {
    Mat3 out;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            out.m[i][j] = a.m[i][0] * b.m[0][j] + a.m[i][1] * b.m[1][j] + a.m[i][2] * b.m[2][j];
    return out;
}

inline Mat3 transpose(const Mat3 &a) {
    Mat3 out;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            out.m[i][j] = a.m[j][i];
    return out;
}

inline bool invert(const Mat3 &a, Mat3 &out) {
    const Vec3 r0{a.m[0][0], a.m[0][1], a.m[0][2]};
    const Vec3 r1{a.m[1][0], a.m[1][1], a.m[1][2]};
    const Vec3 r2{a.m[2][0], a.m[2][1], a.m[2][2]};
    const Vec3 c0 = cross(r1, r2), c1 = cross(r2, r0), c2 = cross(r0, r1);
    const double det = dot(r0, c0);
    if (std::fabs(det) < 1e-9)
        return false;
    const double s = 1.0 / det;
    out = Mat3{{{c0.x * s, c1.x * s, c2.x * s},
                {c0.y * s, c1.y * s, c2.y * s},
                {c0.z * s, c1.z * s, c2.z * s}}};
    return true;
}

// Rotation nearest to the matrix columns. Refuses mirrored or flat matrices.
inline bool rotationPart(const Mat3 &a, Mat3 &out) {
    Vec3 x{a.m[0][0], a.m[1][0], a.m[2][0]};
    Vec3 y{a.m[0][1], a.m[1][1], a.m[2][1]};
    const Vec3 z{a.m[0][2], a.m[1][2], a.m[2][2]};
    const double lx = length(x);
    if (lx < 1e-6)
        return false;
    x = x * (1.0 / lx);
    y = y - x * dot(x, y);
    const double ly = length(y);
    if (ly < 1e-6)
        return false;
    y = y * (1.0 / ly);
    const Vec3 n = cross(x, y);
    if (dot(n, z) <= 1e-6)
        return false;
    out = Mat3{{{x.x, y.x, n.x}, {x.y, y.y, n.y}, {x.z, y.z, n.z}}};
    return true;
}

inline Affine compose(const Affine &a, const Affine &b) {
    return {a.r * b.r, a.r * b.t + a.t};
}

// The game's angles, 4096 units per turn.
inline Mat3 aroundX(double units) {
    const double a = units * std::numbers::pi / 2048.0, s = std::sin(a), c = std::cos(a);
    return {{{1, 0, 0}, {0, c, -s}, {0, s, c}}};
}

inline Mat3 aroundY(double units) {
    const double a = units * std::numbers::pi / 2048.0, s = std::sin(a), c = std::cos(a);
    return {{{c, 0, s}, {0, 1, 0}, {-s, 0, c}}};
}

// Shortest way from one angle to another.
inline double turnBetween(double from, double to) { return std::remainder(to - from, 4096.0); }

inline Vec3 between(Vec3 a, Vec3 b, double t) { return a + (b - a) * t; }

struct Projection {
    double h = 0.0, ofx = 0.0, ofy = 0.0;
};

} // namespace billiards::video
