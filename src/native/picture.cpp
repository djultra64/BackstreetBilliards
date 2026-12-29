// Backstreet Billiards PC port by djultra64.
// The resampling window and the light sharpening pass follow the maths of
// AMD FidelityFX Super Resolution 1 (EASU, RCAS), MIT: THIRD_PARTY_NOTICES.txt here.
#include "picture.hpp"

#include <emmintrin.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

// vector<__m128> keeps its alignment; GCC only drops an attribute it repeats.
#if defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wignored-attributes"
#endif

namespace billiards::native::picture {
namespace {

using V = __m128; // one premultiplied RGBA pixel, 0..1

V all(float value) { return _mm_set1_ps(value); }
V mix(V a, V b, float t) { return _mm_add_ps(a, _mm_mul_ps(_mm_sub_ps(b, a), all(t))); }
V clamp01(V v) { return _mm_min_ps(_mm_max_ps(v, _mm_setzero_ps()), all(1)); }
V absolute(V v) { return _mm_andnot_ps(all(-0.f), v); }
V alphaOf(V v) { return _mm_shuffle_ps(v, v, _MM_SHUFFLE(3, 3, 3, 3)); }
float maxOf(V v) {
    v = _mm_max_ps(v, _mm_movehl_ps(v, v));
    return _mm_cvtss_f32(_mm_max_ss(v, _mm_shuffle_ps(v, v, 1)));
}
float smooth(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

V load(const std::uint8_t* p) {
    std::uint32_t word;
    std::memcpy(&word, p, 4);
    const __m128i zero = _mm_setzero_si128();
    const __m128i bytes = _mm_cvtsi32_si128(int(word));
    const __m128i ints = _mm_unpacklo_epi16(_mm_unpacklo_epi8(bytes, zero), zero);
    return _mm_mul_ps(_mm_cvtepi32_ps(ints), all(1.f / 255));
}

void store(std::uint8_t* p, V value) {
    __m128i ints = _mm_cvtps_epi32(_mm_mul_ps(clamp01(value), all(255)));
    ints = _mm_packs_epi32(ints, ints);
    const std::uint32_t word = std::uint32_t(_mm_cvtsi128_si32(_mm_packus_epi16(ints, ints)));
    std::memcpy(p, &word, 4);
}

// Float pixels with a replicated border, so that no filter has to test edges.
struct Plane {
    static constexpr int pad = 4;
    int width, height, stride;
    std::vector<V> pixels;
    Plane(int w, int h)
        : width(w), height(h), stride(w + 2 * pad), pixels(std::size_t(stride) * (h + 2 * pad)) {}
    V* row(int y) { return pixels.data() + std::size_t(y + pad) * stride + pad; }
    const V* row(int y) const { return pixels.data() + std::size_t(y + pad) * stride + pad; }
    V at(int x, int y) const { return row(y)[x]; }
    void border() {
        for (int y = 0; y < height; ++y) {
            V* line = row(y);
            std::fill(line - pad, line, line[0]);
            std::fill(line + width, line + width + pad, line[width - 1]);
        }
        for (int y = 1; y <= pad; ++y) {
            std::copy_n(row(0) - pad, stride, row(-y) - pad);
            std::copy_n(row(height - 1) - pad, stride, row(height - 1 + y) - pad);
        }
    }
};

// The disc's pictures carry a one step ordered dither (5 bits a channel).
// Average over one dither cell, but only pixels that are about one step away,
// so that real edges and texture keep their contrast.
Plane dedither(const Plane& in) {
    constexpr float full = 9.f / 255, none = 19.f / 255;
    const V reach = all(none), slope = all(1 / (none - full));
    constexpr float tap[5] = {1, 2, 2, 2, 1};
    Plane out(in.width, in.height);
    for (int y = 0; y < in.height; ++y)
        for (int x = 0; x < in.width; ++x) {
            const V centre = in.at(x, y);
            V sum = _mm_setzero_ps(), total = _mm_setzero_ps();
            for (int j = -2; j <= 2; ++j) {
                const V* line = in.row(y + j) + x;
                for (int i = -2; i <= 2; ++i) {
                    const V v = line[i];
                    V far = absolute(_mm_sub_ps(v, centre));
                    far = _mm_max_ps(far, _mm_shuffle_ps(far, far, _MM_SHUFFLE(1, 0, 3, 2)));
                    far = _mm_max_ps(far, _mm_shuffle_ps(far, far, _MM_SHUFFLE(2, 3, 0, 1)));
                    const V w = _mm_mul_ps(clamp01(_mm_mul_ps(_mm_sub_ps(reach, far), slope)),
                                           all(tap[i + 2] * tap[j + 2]));
                    sum = _mm_add_ps(sum, _mm_mul_ps(v, w));
                    total = _mm_add_ps(total, w);
                }
            }
            out.row(y)[x] = _mm_div_ps(sum, total);
        }
    out.border();
    return out;
}

// Resampling kernels for each output phase. Flat and undirected places take a
// round separable cubic over 4x4 pixels. Along an edge the kernel is stretched
// instead, over 4x4 pixels for a weak direction and 6x6 for a clear one.
constexpr int angles = 24, levels = 4, taps = 6;

struct Kernels {
    int factor;
    std::vector<float> weights; // taps*taps for each edge kernel and phase
    std::vector<std::array<float, 4>> cubic;
    static float phase(int p, int factor) { // position after the base pixel
        const float x = (p + 0.5f) / factor - 0.5f;
        return x < 0 ? x + 1 : x;
    }
    // Catmull-Rom for pictures, Mitchell for lettering.
    static float spline(float x, float b, float c) {
        x = std::abs(x);
        if (x < 1) return ((12 - 9 * b - 6 * c) * x * x * x + (-18 + 12 * b + 6 * c) * x * x +
                           (6 - 2 * b)) / 6;
        if (x < 2) return ((-b - 6 * c) * x * x * x + (6 * b + 30 * c) * x * x +
                           (-12 * b - 48 * c) * x + (8 * b + 24 * c)) / 6;
        return 0;
    }
    const float* get(int kernel, int px, int py) const {
        return weights.data() +
               std::size_t(((kernel - 1) * factor + py) * factor + px) * taps * taps;
    }
    static bool narrow(int kernel) { return kernel <= angles; }

    // `stretch` 0 keeps every kernel round.
    Kernels(int f, float stretch) : factor(f), cubic(f) {
        for (int p = 0; p < f; ++p)
            for (int i = 0; i < 4; ++i)
                cubic[p][i] = stretch ? spline(i - 1 - phase(p, f), 0, 0.5f)
                                      : spline(i - 1 - phase(p, f), 1 / 3.f, 1 / 3.f);
        if (!stretch) return;
        weights.resize(std::size_t((levels - 1) * angles) * f * f * taps * taps);
        float* out = weights.data();
        for (int kernel = 1; kernel <= (levels - 1) * angles; ++kernel) {
            const float a = float(1 + (kernel - 1) / angles) / (levels - 1);
            const float angle = ((kernel - 1) % angles) * 3.14159265f / angles;
            const float nx = std::cos(angle), ny = std::sin(angle);
            const float along = 1 + stretch * a, across = 1 - 0.16f * a;
            const float lobe = 0.5f - 0.27f * a, limit = std::min(1 / lobe, 4.f);
            const int from = narrow(kernel) ? 1 : 0, to = taps - from;
            for (int py = 0; py < f; ++py)
                for (int px = 0; px < f; ++px, out += taps * taps) {
                    const float fx = phase(px, f), fy = phase(py, f);
                    float total = 0;
                    for (int j = from; j < to; ++j)
                        for (int i = from; i < to; ++i) {
                            const float dx = i - 2 - fx, dy = j - 2 - fy;
                            const float n = (dx * nx + dy * ny) / across;
                            const float t = (dy * nx - dx * ny) / along;
                            const float r = n * n + t * t;
                            if (r >= limit) continue;
                            const float base = 0.4f * r - 1, window = lobe * r - 1;
                            total += out[j * taps + i] =
                                (25.f / 16 * base * base - 9.f / 16) * window * window;
                        }
                    for (int i = 0; i < taps * taps; ++i) out[i] /= total;
                }
        }
    }
};

// atan2 within a tenth of a degree, far finer than the kernels' steps.
float direction(float y, float x) {
    const float ax = std::abs(x), ay = std::abs(y);
    const float r = std::min(ax, ay) / (std::max(ax, ay) + 1e-20f), r2 = r * r;
    float a = ((-0.0464964749f * r2 + 0.15931422f) * r2 - 0.327622764f) * r2 * r + r;
    if (ay > ax) a = 1.57079633f - a;
    if (x < 0) a = 3.14159265f - a;
    return y < 0 ? -a : a;
}

// One kernel number for each quarter of a source pixel, from the direction
// and the coherence of the gradients around it.
std::vector<std::uint8_t> analyse(const Plane& in, bool coverage) {
    const int w = in.width, h = in.height, gw = w + 2, gh = h + 2;
    struct Tensor { float xx = 0, xy = 0, yy = 0; };
    std::vector<Tensor> raw(std::size_t(gw) * gh), blur(raw.size()), tensor(raw.size());
    const V luma = _mm_setr_ps(0.299f, 0.587f, 0.114f, 0);
    std::vector<float> light(std::size_t(gw + 2) * (gh + 2)), alpha(light.size());
    for (int y = -2; y < h + 2; ++y)
        for (int x = -2; x < w + 2; ++x) {
            alignas(16) float v[4];
            _mm_store_ps(v, _mm_mul_ps(in.at(x, y), luma));
            const std::size_t at = std::size_t(y + 2) * (gw + 2) + x + 2;
            light[at] = v[0] + v[1] + v[2];
            alpha[at] = _mm_cvtss_f32(alphaOf(in.at(x, y)));
        }
    for (int y = 0; y < gh; ++y)
        for (int x = 0; x < gw; ++x) {
            Tensor& t = raw[std::size_t(y) * gw + x];
            for (const auto* plane : {&light, &alpha}) {
                if (plane == &alpha && !coverage) break;
                const float* p = plane->data() + std::size_t(y + 1) * (gw + 2) + x + 1;
                const int s = gw + 2;
                const float gx = (p[1 - s] + 2 * p[1] + p[1 + s] - p[-1 - s] - 2 * p[-1] - p[-1 + s]) / 8;
                const float gy = (p[s - 1] + 2 * p[s] + p[s + 1] - p[-s - 1] - 2 * p[-s] - p[-s + 1]) / 8;
                t.xx += gx * gx;
                t.xy += gx * gy;
                t.yy += gy * gy;
            }
        }
    const auto soften = [&](const std::vector<Tensor>& from, std::vector<Tensor>& to, int dx, int dy) {
        constexpr float tap[5] = {1 / 16.f, 4 / 16.f, 6 / 16.f, 4 / 16.f, 1 / 16.f};
        for (int y = 0; y < gh; ++y)
            for (int x = 0; x < gw; ++x) {
                Tensor sum;
                for (int k = -2; k <= 2; ++k) {
                    const Tensor& t = from[std::size_t(std::clamp(y + k * dy, 0, gh - 1)) * gw +
                                           std::clamp(x + k * dx, 0, gw - 1)];
                    sum.xx += t.xx * tap[k + 2];
                    sum.xy += t.xy * tap[k + 2];
                    sum.yy += t.yy * tap[k + 2];
                }
                to[std::size_t(y) * gw + x] = sum;
            }
    };
    soften(raw, blur, 1, 0);
    soften(blur, tensor, 0, 1);

    std::vector<std::uint8_t> kernels(std::size_t(w) * h * 4);
    for (int y = 0; y < h * 2; ++y)
        for (int x = 0; x < w * 2; ++x) {
            // Quarter centres sit a quarter of a pixel from the source centre.
            const int ix = (x + 1) / 2, iy = (y + 1) / 2;
            const float fx = x & 1 ? 0.25f : 0.75f, fy = y & 1 ? 0.25f : 0.75f;
            const Tensor* a = &tensor[std::size_t(iy) * gw + ix];
            const auto lerp = [&](float Tensor::* m) {
                return (a[0].*m * (1 - fx) + a[1].*m * fx) * (1 - fy) +
                       (a[gw].*m * (1 - fx) + a[gw + 1].*m * fx) * fy;
            };
            const float xx = lerp(&Tensor::xx), yy = lerp(&Tensor::yy);
            const float trace = xx + yy;
            if (trace < 0.015f * 0.015f) continue;
            const float xy = lerp(&Tensor::xy);
            const float coherence = std::sqrt((xx - yy) * (xx - yy) + 4 * xy * xy) / (trace + 1e-6f);
            const float a01 = smooth(0.12f, 0.75f, coherence) * smooth(0.015f, 0.09f, std::sqrt(trace));
            const int level = int(a01 * (levels - 1) + 0.5f);
            if (!level) continue;
            float angle = 0.5f * direction(2 * xy, xx - yy); // of the gradient
            if (angle < 0) angle += 3.14159265f;
            const int bin = int(angle * angles / 3.14159265f + 0.5f) % angles;
            kernels[std::size_t(y) * w * 2 + x] = std::uint8_t(1 + (level - 1) * angles + bin);
        }
    return kernels;
}

// Smallest and largest value around each pixel, over [from,to] on both axes.
void extremes(const Plane& in, int from, int to, Plane& low, Plane& high) {
    Plane lowRow(in.width, in.height), highRow(in.width, in.height);
    for (int y = -Plane::pad; y < in.height + Plane::pad; ++y)
        for (int x = -1; x < in.width; ++x) {
            V a = in.at(x + from, y), b = a;
            for (int k = from + 1; k <= to; ++k) {
                a = _mm_min_ps(a, in.at(x + k, y));
                b = _mm_max_ps(b, in.at(x + k, y));
            }
            lowRow.row(y)[x] = a;
            highRow.row(y)[x] = b;
        }
    for (int y = -1; y < in.height; ++y)
        for (int x = -1; x < in.width; ++x) {
            V a = lowRow.at(x, y + from), b = highRow.at(x, y + from);
            for (int k = from + 1; k <= to; ++k) {
                a = _mm_min_ps(a, lowRow.at(x, y + k));
                b = _mm_max_ps(b, highRow.at(x, y + k));
            }
            low.row(y)[x] = a;
            high.row(y)[x] = b;
        }
}

template <int First, int Last>
V convolve(const Plane& in, int bx, int by, const float* weights) {
    V sum = _mm_setzero_ps();
    for (int v = First; v < Last; ++v) {
        const V* line = in.row(by + v - 2) + bx - 2;
        const float* w = weights + v * taps;
        for (int u = First; u < Last; ++u)
            sum = _mm_add_ps(sum, _mm_mul_ps(line[u], _mm_load1_ps(w + u)));
    }
    return sum;
}

class Resampler {
    const Plane& in;
    const int factor;
    Kernels kernels;
    std::vector<std::uint8_t> direction;
    Plane low, high;
    std::vector<std::uint8_t> flat;
    std::vector<V> columns; // the source filtered down to one output row

public:
    Resampler(const Plane& source, int f, float stretch, bool cutout)
        : in(source), factor(f), kernels(f, stretch),
          direction(stretch ? analyse(source, cutout)
                            : std::vector<std::uint8_t>(std::size_t(source.width) * source.height * 4)),
          low(source.width, source.height), high(source.width, source.height),
          flat(std::size_t(source.width + 1) * (source.height + 1)), columns(source.width + 5) {
        extremes(in, 0, 1, low, high);
        // Only drawings have large areas of one value that are worth finding.
        if (stretch && !cutout) return;
        Plane wideLow(in.width, in.height), wideHigh(in.width, in.height);
        extremes(in, -2, 3, wideLow, wideHigh);
        for (int y = -1; y < in.height; ++y)
            for (int x = -1; x < in.width; ++x)
                flat[std::size_t(y + 1) * (in.width + 1) + x + 1] =
                    _mm_movemask_ps(_mm_cmpeq_ps(wideLow.at(x, y), wideHigh.at(x, y))) == 15;
    }

    void row(int y, V* out) {
        const int j = y / factor, py = y % factor;
        const int by = py * 2 + 1 < factor ? j - 1 : j;
        const auto& down = kernels.cubic[py];
        V* column = columns.data() + 2;
        for (int x = -2; x < in.width + 3; ++x)
            column[x] = _mm_add_ps(
                _mm_add_ps(_mm_mul_ps(in.at(x, by - 1), all(down[0])),
                           _mm_mul_ps(in.at(x, by), all(down[1]))),
                _mm_add_ps(_mm_mul_ps(in.at(x, by + 1), all(down[2])),
                           _mm_mul_ps(in.at(x, by + 2), all(down[3]))));
        const std::uint8_t* quarters =
            direction.data() + std::size_t(j * 2 + (py * 2 >= factor)) * in.width * 2;
        const std::uint8_t* plain = flat.data() + std::size_t(by + 1) * (in.width + 1) + 1;
        for (int i = 0; i < in.width; ++i)
            for (int px = 0; px < factor; ++px, ++out) {
                const int bx = px * 2 + 1 < factor ? i - 1 : i;
                if (plain[bx]) {
                    *out = in.at(bx, by);
                    continue;
                }
                const int kernel = quarters[i * 2 + (px * 2 >= factor)];
                V sum;
                if (!kernel) {
                    const auto& across = kernels.cubic[px];
                    sum = _mm_add_ps(
                        _mm_add_ps(_mm_mul_ps(column[bx - 1], all(across[0])),
                                   _mm_mul_ps(column[bx], all(across[1]))),
                        _mm_add_ps(_mm_mul_ps(column[bx + 1], all(across[2])),
                                   _mm_mul_ps(column[bx + 2], all(across[3]))));
                } else {
                    const float* w = kernels.get(kernel, px, py);
                    sum = Kernels::narrow(kernel) ? convolve<1, taps - 1>(in, bx, by, w)
                                                  : convolve<0, taps>(in, bx, by, w);
                }
                // No ringing: stay between the four pixels around the sample.
                *out = _mm_min_ps(_mm_max_ps(sum, low.at(bx, by)), high.at(bx, by));
            }
    }
};

// FSR 1 RCAS at a low strength: a limited cross filter that cannot ring.
void sharpen(const V* above, const V* line, const V* below, int width, float strength,
             std::uint8_t* out) {
    for (int x = 0; x < width; ++x, out += 4) {
        const V b = above[x], d = line[std::max(x - 1, 0)], e = line[x],
                f = line[std::min(x + 1, width - 1)], h = below[x];
        const V mn = _mm_min_ps(_mm_min_ps(b, d), _mm_min_ps(f, h));
        const V mx = _mm_max_ps(_mm_max_ps(b, d), _mm_max_ps(f, h));
        const V tiny = all(1e-5f);
        const V hitLow = _mm_div_ps(_mm_min_ps(mn, e), _mm_add_ps(_mm_mul_ps(all(4), mx), tiny));
        const V hitHigh = _mm_div_ps(_mm_sub_ps(all(1), _mm_max_ps(mx, e)),
                                     _mm_sub_ps(_mm_mul_ps(all(4), mn), all(4 + 1e-5f)));
        V lobes = _mm_max_ps(_mm_sub_ps(_mm_setzero_ps(), hitLow), hitHigh);
        lobes = _mm_shuffle_ps(lobes, lobes, _MM_SHUFFLE(0, 2, 1, 0)); // colour only
        const float lobe = std::max(-0.1875f, std::min(maxOf(lobes), 0.f)) * strength;
        const V ring = _mm_add_ps(_mm_add_ps(b, d), _mm_add_ps(f, h));
        store(out, _mm_div_ps(_mm_add_ps(_mm_mul_ps(ring, all(lobe)), e), all(4 * lobe + 1)));
    }
}

// Turn the soft slope of an enlarged stroke into a clean edge: an S curve
// between the darkest and lightest values around it. Faint gradients, whose
// range is small, pass unchanged.
class Edges {
    const int factor, width;
    Plane low, high;
    float edge0, edge1;

public:
    Edges(const Plane& in, int f, float halfWidth)
        : factor(f), width(in.width), low(in.width, in.height), high(in.width, in.height),
          edge0(0.5f - halfWidth), edge1(0.5f + halfWidth) {
        extremes(in, -1, 1, low, high);
        low.border();
        high.border();
    }
    // strength 0..1 for the colour curve; `alphaStrength` for coverage.
    void row(int y, V* line, float strength, float alphaStrength) const {
        const float sy = (y + 0.5f) / factor - 0.5f;
        const int j = int(std::floor(sy));
        const float fy = sy - j;
        for (int x = 0; x < width * factor; ++x) {
            const float sx = (x + 0.5f) / factor - 0.5f;
            const int i = int(sx + 1) - 1;
            const float fx = sx - i;
            const V lo = mix(mix(low.at(i, j), low.at(i + 1, j), fx),
                             mix(low.at(i, j + 1), low.at(i + 1, j + 1), fx), fy);
            const V hi = mix(mix(high.at(i, j), high.at(i + 1, j), fx),
                             mix(high.at(i, j + 1), high.at(i + 1, j + 1), fx), fy);
            const V range = _mm_sub_ps(hi, lo);
            if (maxOf(range) < 0.14f) continue;
            const V value = line[x];
            const V safe = _mm_max_ps(range, all(1e-4f));
            const V t = clamp01(_mm_div_ps(_mm_sub_ps(value, lo), safe));
            const V u = clamp01(_mm_mul_ps(_mm_sub_ps(t, all(edge0)), all(1 / (edge1 - edge0))));
            const V curve = _mm_mul_ps(_mm_mul_ps(u, u), _mm_sub_ps(all(3), _mm_add_ps(u, u)));
            const V gate = clamp01(_mm_mul_ps(_mm_sub_ps(range, all(0.16f)), all(1 / 0.34f)));
            const V change = _mm_mul_ps(_mm_mul_ps(_mm_sub_ps(curve, t), range), gate);
            V colour = clamp01(_mm_add_ps(value, _mm_mul_ps(change, all(strength))));
            if (alphaStrength != strength) {
                // Keep the colour and move only the outline, so no fringe appears.
                const float before = _mm_cvtss_f32(alphaOf(colour));
                const float a = _mm_cvtss_f32(alphaOf(value));
                const float after = std::clamp(
                    a + _mm_cvtss_f32(alphaOf(change)) * alphaStrength, 0.f, 1.f);
                colour = before > 1 / 255.f
                    ? _mm_mul_ps(colour, all(after / before))
                    : _mm_mul_ps(clamp01(_mm_div_ps(hi, _mm_max_ps(alphaOf(hi), all(1e-4f)))), all(after));
                alignas(16) float c[4];
                _mm_store_ps(c, colour);
                c[3] = after;
                colour = _mm_load_ps(c);
            }
            line[x] = colour;
        }
    }
};

// A blurred copy of the continued picture at a fraction of the resolution.
struct Level {
    float cell; // output pixels for each of its pixels
    int columns, rows;
    std::vector<V> pixels;
    Level(float c, int w, int h) : cell(c), columns(w), rows(h), pixels(std::size_t(w) * h) {}

    void blur(float sigmaX, float sigmaY) {
        std::vector<V> other(pixels.size());
        pass(pixels, other, sigmaX, 1, 0);
        pass(other, pixels, sigmaY, 0, 1);
    }
    void pass(const std::vector<V>& from, std::vector<V>& to, float sigma, int dx, int dy) const {
        const int radius = std::max(1, int(std::ceil(sigma * 2.5f)));
        std::vector<float> weight(radius * 2 + 1);
        float total = 0;
        for (int k = -radius; k <= radius; ++k)
            total += weight[k + radius] = std::exp(-0.5f * k * k / (sigma * sigma));
        for (int y = 0; y < rows; ++y)
            for (int x = 0; x < columns; ++x) {
                V sum = _mm_setzero_ps();
                for (int k = -radius; k <= radius; ++k) {
                    const int u = std::clamp(x + k * dx, 0, columns - 1);
                    const int v = std::clamp(y + k * dy, 0, rows - 1);
                    sum = _mm_add_ps(sum, _mm_mul_ps(from[std::size_t(v) * columns + u],
                                                     all(weight[k + radius])));
                }
                to[std::size_t(y) * columns + x] = _mm_div_ps(sum, all(total));
            }
    }
    Level halved() const {
        Level out(cell * 2, (columns + 1) / 2, (rows + 1) / 2);
        for (int y = 0; y < out.rows; ++y)
            for (int x = 0; x < out.columns; ++x) {
                const int x1 = std::min(x * 2 + 1, columns - 1), y1 = std::min(y * 2 + 1, rows - 1);
                const V sum = _mm_add_ps(
                    _mm_add_ps(pixels[std::size_t(y) * 2 * columns + x * 2],
                               pixels[std::size_t(y) * 2 * columns + x1]),
                    _mm_add_ps(pixels[std::size_t(y1) * columns + x * 2],
                               pixels[std::size_t(y1) * columns + x1]));
                out.pixels[std::size_t(y) * out.columns + x] = _mm_mul_ps(sum, all(0.25f));
            }
        return out;
    }
};

struct Tap { int a, b; float t; };
Tap tapAt(float position, int size) {
    position = std::clamp(position, 0.f, float(size - 1));
    const int a = int(position);
    return {a, std::min(a + 1, size - 1), position - a};
}

// One side. `distance` counts output pixels outward from the seam.
void continueSide(const MenuImage& source, MenuImage& out, int side, bool left) {
    const int width = source.width, height = source.height;
    const float unit = height / 240.f;
    // Mirrored at the seam, then slower and slower: further out the content
    // is stretched, so it never reads as a reflection.
    const float knee = 18 * unit;
    const auto column = [&](float distance) {
        const float inward = distance < 0 ? -distance
            : 0.7f * distance + 0.3f * knee * (1 - std::exp(-distance / knee));
        const float x = left ? inward - 0.5f : width - 0.5f - inward;
        return tapAt(x, width);
    };

    // The blurred levels include some of the real picture, so that there is
    // no step where they start.
    const float margin = std::min(48 * unit, float(width) / 2);
    Level fine(unit, int(std::ceil((side + 2 * margin) / unit)), 240);
    std::vector<V> line(width);
    std::vector<Tap> columns(std::size_t(fine.columns) * 2);
    for (int x = 0; x < fine.columns; ++x)
        for (int k = 0; k < 2; ++k)
            columns[x * 2 + k] = column((x + 0.25f + 0.5f * k) * unit - margin);
    // Only the columns between the seam and the farthest one that is read.
    const Tap seamAt = column(0), far = column(fine.columns * unit - margin), near = column(-margin);
    const int first = std::min({seamAt.a, far.a, near.a});
    const int last = std::max({seamAt.b, far.b, near.b}) + 1;
    for (int y = 0; y < fine.rows; ++y)
        for (int k = 0; k < 2; ++k) {
            const Tap row = tapAt((y + 0.25f + 0.5f * k) * unit - 0.5f, height);
            for (int x = first; x < last; ++x)
                line[x] = mix(load(&source.pixels[(std::size_t(row.a) * width + x) * 4]),
                              load(&source.pixels[(std::size_t(row.b) * width + x) * 4]), row.t);
            for (int x = 0; x < fine.columns; ++x)
                for (int i = 0; i < 2; ++i) {
                    const Tap& c = columns[x * 2 + i];
                    fine.pixels[std::size_t(y) * fine.columns + x] = _mm_add_ps(
                        fine.pixels[std::size_t(y) * fine.columns + x],
                        _mm_mul_ps(mix(line[c.a], line[c.b], c.t), all(0.25f)));
                }
        }
    // Wider than tall: upright shapes fade out first, level lines carry on.
    std::array<Level, 3> level{fine, fine.halved(), fine.halved().halved()};
    level[0].blur(2.2f, 1.6f);
    level[1].blur(3.4f, 2.5f);
    level[2].blur(4.6f, 3.4f);

    struct Column { Tap sharp; std::array<Tap, 3> soft; int a; float t, gain; };
    std::vector<Column> plan(side);
    for (int u = 0; u < side; ++u) {
        Column& c = plan[u];
        const float distance = u + 0.5f;
        c.sharp = column(distance);
        for (int i = 0; i < 3; ++i)
            c.soft[i] = tapAt((distance + margin) / level[i].cell - 0.5f, level[i].columns);
        // How far down the levels, against distance in source pixels.
        const float d = distance / unit;
        const float depth = d < 3 ? d / 3 : d < 12 ? 1 + (d - 3) / 9 : std::min(3.f, 2 + (d - 12) / 28);
        c.a = std::min(2, int(depth));
        c.t = depth - c.a;
        c.gain = 1 - 0.62f * smooth(0, 1, distance / side);
    }

    std::array<std::vector<V>, 3> lines; // each level at the height of one output row
    for (int i = 0; i < 3; ++i) lines[i].resize(level[i].columns);
    for (int y = 0; y < height; ++y) {
        for (int i = 0; i < 3; ++i) {
            const Level& l = level[i];
            const Tap row = tapAt((y + 0.5f) / l.cell - 0.5f, l.rows);
            for (int x = 0; x < l.columns; ++x)
                lines[i][x] = mix(l.pixels[std::size_t(row.a) * l.columns + x],
                                  l.pixels[std::size_t(row.b) * l.columns + x], row.t);
        }
        const std::uint8_t* from = &source.pixels[std::size_t(y) * width * 4];
        std::uint8_t* to = &out.pixels[std::size_t(y) * out.width * 4];
        const int seam = left ? side - 1 : out.width - side;
        for (int u = 0; u < side; ++u) {
            const Column& c = plan[u];
            const auto sample = [&](int index) {
                if (!index) return mix(load(from + c.sharp.a * 4), load(from + c.sharp.b * 4), c.sharp.t);
                const Tap& x = c.soft[index - 1];
                return mix(lines[index - 1][x.a], lines[index - 1][x.b], x.t);
            };
            V colour = c.t >= 1 ? sample(c.a + 1) : mix(sample(c.a), sample(c.a + 1), c.t);
            const int x = left ? seam - u : seam + u;
            // Interleaved gradient noise, one step wide, against banding.
            float noise = 0.06711056f * x + 0.00583715f * y;
            noise = 52.9829189f * (noise - std::floor(noise));
            noise = (noise - std::floor(noise) - 0.5f) / 255;
            const V gain = _mm_setr_ps(c.gain, c.gain, c.gain, 1);
            colour = _mm_add_ps(_mm_mul_ps(colour, gain),
                                _mm_setr_ps(noise, noise, noise, 0));
            store(to + x * 4, colour);
        }
    }
}

MenuImage repeat(const MenuImage& source, int factor) {
    MenuImage out{source.width * factor, source.height * factor, {}};
    out.pixels.resize(std::size_t(out.width) * out.height * 4);
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x)
            std::memcpy(&out.pixels[(std::size_t(y) * out.width + x) * 4],
                        &source.pixels[(std::size_t(y / factor) * source.width + x / factor) * 4], 4);
    return out;
}

} // namespace

MenuImage enlarge(const MenuImage& source, int factor, Kind kind, Look look) {
    const int width = source.width, height = source.height;
    if (width <= 0 || height <= 0 || look == Look::Bilinear) return source;
    factor = std::clamp(factor, 2, 6);
    if (look == Look::Nearest) return repeat(source, factor);
    const bool grain = look == Look::Detail;

    Plane plane(width, height);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            plane.row(y)[x] = load(&source.pixels[(std::size_t(y) * width + x) * 4]);
    plane.border();
    if (kind != Kind::Ink) {
        const Plane clean = dedither(plane);
        const float share = grain ? 0.5f : 1.f;
        for (std::size_t i = 0; i < plane.pixels.size(); ++i)
            plane.pixels[i] = mix(plane.pixels[i], clean.pixels[i], share);
    }

    MenuImage out{width * factor, height * factor, {}};
    out.pixels.resize(std::size_t(out.width) * out.height * 4);
    // Long drawn outlines take a longer kernel, for fewer steps on them.
    // Lettering is thinner than any edge direction estimate: keep it round.
    const float stretch = kind == Kind::Cutout ? 0.95f : kind == Kind::Photo ? 0.65f : 0;
    Resampler resampler(plane, factor, stretch, kind == Kind::Cutout);

    if (kind == Kind::Photo && grain) {
        std::vector<V> line(out.width);
        for (int y = 0; y < out.height; ++y) {
            resampler.row(y, line.data());
            for (int x = 0; x < out.width; ++x)
                store(&out.pixels[(std::size_t(y) * out.width + x) * 4], line[x]);
        }
        return out;
    }
    if (kind == Kind::Photo) {
        std::vector<V> ring(std::size_t(out.width) * 3);
        const auto line = [&](int y) { return ring.data() + std::size_t(y % 3) * out.width; };
        resampler.row(0, line(0));
        for (int y = 0; y < out.height; ++y) {
            if (y + 1 < out.height) resampler.row(y + 1, line(y + 1));
            sharpen(line(std::max(y - 1, 0)), line(y), line(std::min(y + 1, out.height - 1)),
                    out.width, 0.6f, &out.pixels[std::size_t(y) * out.width * 4]);
        }
        return out;
    }

    const bool ink = kind == Kind::Ink;
    const Edges edges(plane, factor, std::max(ink ? 0.3f : 0.24f, (ink ? 1.2f : 1.0f) / factor));
    std::vector<V> line(out.width);
    for (int y = 0; y < out.height; ++y) {
        resampler.row(y, line.data());
        edges.row(y, line.data(), ink ? 0.8f : grain ? 0.f : 0.5f, ink ? 0.8f : 1.f);
        for (int x = 0; x < out.width; ++x) {
            const V colour = line[x];
            store(&out.pixels[(std::size_t(y) * out.width + x) * 4],
                  ink ? colour : _mm_min_ps(colour, alphaOf(colour)));
        }
    }
    return out;
}

MenuImage widen(const MenuImage& source, float aspect) {
    const int width = source.width, height = source.height;
    if (width <= 0 || height <= 0) return source;
    const int total = int(std::lround(height * aspect));
    if (total <= width) return source;
    MenuImage out{total, height, {}};
    out.pixels.resize(std::size_t(total) * height * 4);
    const int left = (total - width) / 2, right = total - width - left;
    for (int y = 0; y < height; ++y)
        std::memcpy(&out.pixels[(std::size_t(y) * total + left) * 4],
                    &source.pixels[std::size_t(y) * width * 4], std::size_t(width) * 4);
    if (left) continueSide(source, out, left, true);
    continueSide(source, out, right, false);
    return out;
}

} // namespace billiards::native::picture
