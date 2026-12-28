// High-refresh presentation for Backstreet Billiards, by djultra64.
// Transform decomposition, interpolation and the GTE projection model.
#pragma once

#include <algorithm>
#include <cmath>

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

struct Quat {
    double w = 1.0, x = 0.0, y = 0.0, z = 0.0;
};

inline Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 operator*(Vec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
inline double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline double length(Vec3 a) { return std::sqrt(dot(a, a)); }
inline double lerp(double a, double b, double p) { return a + (b - a) * p; }
inline Vec3 lerp(Vec3 a, Vec3 b, double p) { return a + (b - a) * p; }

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

inline Mat3 lerp(const Mat3 &a, const Mat3 &b, double p) {
    Mat3 out;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            out.m[i][j] = lerp(a.m[i][j], b.m[i][j], p);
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

inline Quat toQuat(const Mat3 &r) {
    const auto &m = r.m;
    Quat q;
    const double trace = m[0][0] + m[1][1] + m[2][2];
    if (trace > 0.0) {
        const double s = std::sqrt(trace + 1.0) * 2.0;
        q = {0.25 * s, (m[2][1] - m[1][2]) / s, (m[0][2] - m[2][0]) / s, (m[1][0] - m[0][1]) / s};
    } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
        const double s = std::sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2.0;
        q = {(m[2][1] - m[1][2]) / s, 0.25 * s, (m[0][1] + m[1][0]) / s, (m[0][2] + m[2][0]) / s};
    } else if (m[1][1] > m[2][2]) {
        const double s = std::sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2.0;
        q = {(m[0][2] - m[2][0]) / s, (m[0][1] + m[1][0]) / s, 0.25 * s, (m[1][2] + m[2][1]) / s};
    } else {
        const double s = std::sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2.0;
        q = {(m[1][0] - m[0][1]) / s, (m[0][2] + m[2][0]) / s, (m[1][2] + m[2][1]) / s, 0.25 * s};
    }
    return q;
}

inline Mat3 toMatrix(Quat q) {
    const double n = std::sqrt(q.w * q.w + q.x * q.x + q.y * q.y + q.z * q.z);
    const double w = q.w / n, x = q.x / n, y = q.y / n, z = q.z / n;
    return Mat3{{{1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y)},
                 {2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x)},
                 {2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)}}};
}

inline Quat slerp(Quat a, Quat b, double p) {
    double c = a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z;
    if (c < 0.0) {
        b = {-b.w, -b.x, -b.y, -b.z};
        c = -c;
    }
    double ka = 1.0 - p, kb = p;
    if (c < 0.9999995) {
        const double angle = std::acos(std::min(c, 1.0)), s = std::sin(angle);
        ka = std::sin((1.0 - p) * angle) / s;
        kb = std::sin(p * angle) / s;
    }
    return {ka * a.w + kb * b.w, ka * a.x + kb * b.x, ka * a.y + kb * b.y, ka * a.z + kb * b.z};
}

inline double rotationAngle(const Mat3 &a, const Mat3 &b) {
    double trace = 0.0;
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
            trace += a.m[i][j] * b.m[i][j];
    return std::acos(std::clamp((trace - 1.0) * 0.5, -1.0, 1.0));
}

// Turns along the shortest arc. What a 12-bit matrix holds beyond a pure
// rotation (scale, rounding) is carried across, so p = 0 and p = 1 return the
// game's own matrices and the native images line up with their neighbours.
inline Mat3 interpolate(const Mat3 &a, const Mat3 &b, double p) {
    Mat3 ra, rb;
    if (!rotationPart(a, ra) || !rotationPart(b, rb))
        return lerp(a, b, p);
    return toMatrix(slerp(toQuat(ra), toQuat(rb), p)) *
           lerp(transpose(ra) * a, transpose(rb) * b, p);
}

inline Affine compose(const Affine &a, const Affine &b) {
    return {a.r * b.r, a.r * b.t + a.t};
}

struct Projection {
    double h = 0.0, ofx = 0.0, ofy = 0.0;
};

struct Projected {
    double x = 0.0, y = 0.0, z = 0.0;
};

// RTPS without its rounding. `saturate` reproduces the register limits, which
// decide where a vertex near the camera lands on the original 4:3 picture.
inline Projected project(const Affine &view, Vec3 v, const Projection &p, bool saturate) {
    Vec3 e = view.r * v + view.t;
    const double z = std::clamp(e.z, 0.0, 65535.0);
    const double q = z * 2.0 > p.h ? p.h / z : 131071.0 / 65536.0;
    if (saturate) {
        e.x = std::clamp(e.x, -32768.0, 32767.0);
        e.y = std::clamp(e.y, -32768.0, 32767.0);
    }
    Projected out{p.ofx + e.x * q, p.ofy + e.y * q, z};
    if (saturate) {
        out.x = std::clamp(out.x, -1024.0, 1023.0);
        out.y = std::clamp(out.y, -1024.0, 1023.0);
    }
    return out;
}

// RTPS as the hardware rounds it: view coordinates are cut to integers before
// the perspective multiply. Used to recognise what the game drew.
inline Projected projectRounded(const Affine &view, Vec3 v, const Projection &p) {
    const Vec3 e = view.r * v + view.t;
    return project({Mat3{}, {std::floor(e.x), std::floor(e.y), std::floor(e.z)}}, {}, p, true);
}

} // namespace billiards::video
