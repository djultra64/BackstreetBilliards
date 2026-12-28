#pragma once

namespace billiards::native {

inline constexpr char textureGLSL[] = R"GLSL(
// Fragment shader for GL_R16UI VRAM (1024 x 512 words, PSX row 0 at texture y=0).
// Bind at LOD 0 with GL_NEAREST for min and mag. Insert after #version 330 core.
uniform usampler2D uVRAM;
uniform int uFilter; // 0 nearest, 1 bilinear, 2 HQ, 3 detail

struct BbDiscTexture {
    ivec2 pageOrigin;
    ivec2 clutOrigin;
    ivec2 windowMask;
    ivec2 windowOffset;
    int depth;
};

uint bbDiscWord(ivec2 p)
{
    return texelFetch(uVRAM, p & ivec2(1023, 511), 0).r;
}

uint bbDiscTexel(BbDiscTexture tex, ivec2 p, ivec2 lo, ivec2 hi)
{
    // Clamp each tap in logical UV space before PSX wrapping and the E2 remap.
    p = clamp(p, lo, hi) & ivec2(255);
    p = (p & ~tex.windowMask) | tex.windowOffset;

    if (tex.depth == 0) {
        uint word = bbDiscWord(tex.pageOrigin + ivec2(p.x >> 2, p.y));
        int index = int((word >> uint((p.x & 3) * 4)) & 15u);
        return bbDiscWord(tex.clutOrigin + ivec2(index, 0));
    }
    if (tex.depth == 1) {
        uint word = bbDiscWord(tex.pageOrigin + ivec2(p.x >> 1, p.y));
        int index = int((word >> uint((p.x & 1) * 8)) & 255u);
        return bbDiscWord(tex.clutOrigin + ivec2(index, 0));
    }
    // Match the pinned runtime's direct-color fallback for reserved depth 3.
    return bbDiscWord(tex.pageOrigin + p);
}

vec3 bbDiscRgb(uint word)
{
    return vec3(uvec3(word & 31u, (word >> 5u) & 31u, (word >> 10u) & 31u)) / 31.0;
}

void bbDiscTap(BbDiscTexture tex, ivec2 p, ivec2 lo, ivec2 hi, float weight,
               inout vec4 coverage, inout float stpWeight)
{
    if (weight <= 0.0) {
        return;
    }
    uint word = bbDiscTexel(tex, p, lo, hi);
    // The resolved word 0x0000 is transparent. 0x8000 still contributes coverage.
    if (word != 0u) {
        coverage += vec4(bbDiscRgb(word), 1.0) * weight;
        stpWeight += float(word >> 15u) * weight;
    }
}

void bbDiscBilinear(BbDiscTexture tex, vec2 uv, ivec2 lo, ivec2 hi,
                    vec2 transition, float weight,
                    inout vec4 coverage, inout float stpWeight)
{
    vec2 p = clamp(uv, vec2(lo), vec2(hi));
    ivec2 base = ivec2(floor(p));
    // A unit transition is ordinary bilinear. A narrower ramp preserves texel
    // interiors while still antialiasing transparent and colored transitions.
    vec2 f = clamp((fract(p) - 0.5) / transition + 0.5, 0.0, 1.0);
    bbDiscTap(tex, base,               lo, hi, weight * (1.0 - f.x) * (1.0 - f.y), coverage, stpWeight);
    bbDiscTap(tex, base + ivec2(1, 0), lo, hi, weight * f.x * (1.0 - f.y),         coverage, stpWeight);
    bbDiscTap(tex, base + ivec2(0, 1), lo, hi, weight * (1.0 - f.x) * f.y,         coverage, stpWeight);
    bbDiscTap(tex, base + ivec2(1, 1), lo, hi, weight * f.x * f.y,                 coverage, stpWeight);
}

void bbDiscFootprint(BbDiscTexture tex, vec2 uv, ivec2 lo, ivec2 hi, vec2 dx, vec2 dy,
                     bool detail, inout vec4 coverage, inout float stpWeight)
{
    float minTransition = detail ? 0.67 : 1.0;
    vec2 transition = clamp(abs(dx) + abs(dy), minTransition, 1.0);
    // Eigenvalues of J * transpose(J) give the squared major and minor widths
    // of the pixel footprint, even when the screen axes project obliquely.
    vec2 du = vec2(dx.x, dy.x);
    vec2 dv = vec2(dx.y, dy.y);
    float a = dot(du, du);
    float c = dot(dv, dv);
    const float onset = 1.35;
    if (a + c <= onset * onset) {
        bbDiscBilinear(tex, uv, lo, hi, transition, 1.0, coverage, stpWeight);
        return;
    }

    float b = dot(du, dv);
    float gap = length(vec2(a - c, 2.0 * b));
    float majorSq = 0.5 * (a + c + gap);
    float major = sqrt(majorSq);
    if (major <= onset) {
        bbDiscBilinear(tex, uv, lo, hi, transition, 1.0, coverage, stpWeight);
        return;
    }

    float minor = sqrt(max(0.5 * (a + c - gap), 0.0));
    vec2 direction = a >= c ? vec2(majorSq - c, b) : vec2(b, majorSq - a);
    if (gap < 0.15 * majorSq) {
        // Near a circle there is no reliable major direction. Use screen X.
        direction = dx;
    }
    vec2 axis = normalize(direction);
    float spread = smoothstep(onset, 2.2, major);
    vec2 along = axis * (min(major, detail ? 8.0 : 5.0) * spread);
    transition = mix(transition, vec2(1.0), spread);
    float crossSpread = smoothstep(1.25, 2.5, minor);

    if (!detail && crossSpread == 0.0) {
        bbDiscBilinear(tex, uv - 0.25 * along, lo, hi, transition, 0.5, coverage, stpWeight);
        bbDiscBilinear(tex, uv + 0.25 * along, lo, hi, transition, 0.5, coverage, stpWeight);
        return;
    }

    // Four taps become a 2x2 pattern as the minor axis broadens. The bound
    // is 16 decoded texels (32 integer fetches for indexed textures).
    vec2 across = vec2(-axis.y, axis.x) * (0.25 * min(minor, 4.0) * crossSpread * spread);
    float nearTap = detail ? mix(0.125, 0.25, crossSpread) : 0.25;
    float farTap  = detail ? mix(0.375, 0.25, crossSpread) : 0.25;
    vec2 p = along * nearTap + across;
    vec2 q = along * farTap - across;
    bbDiscBilinear(tex, uv - p, lo, hi, transition, 0.25, coverage, stpWeight);
    bbDiscBilinear(tex, uv + p, lo, hi, transition, 0.25, coverage, stpWeight);
    bbDiscBilinear(tex, uv - q, lo, hi, transition, 0.25, coverage, stpWeight);
    bbDiscBilinear(tex, uv + q, lo, hi, transition, 0.25, coverage, stpWeight);
}

// uv uses texel centers at integer coordinates. limits is the inclusive
// logical texel rectangle (minU, minV, maxU, maxV) before the E2 remap.
// Pass continuous UVs and call before divergent fragment flow for modes 2/3.
// RGB is straight sRGB, A is coverage, and stp is the STP fraction of A.
vec4 sampleDisc(vec2 uv, uint page, uint clut, uint windowWord, vec4 limits, out float stp)
{
    vec2 dx = vec2(0.0);
    vec2 dy = vec2(0.0);
    if (uFilter >= 2) {
        dx = dFdx(uv);
        dy = dFdy(uv);
    }

    ivec2 lo = ivec2(ceil(limits.xy));
    ivec2 hi = ivec2(floor(limits.zw));
    stp = 0.0;
    if (any(greaterThan(lo, hi))) {
        return vec4(0.0);
    }

    BbDiscTexture tex;
    tex.pageOrigin = ivec2(int(page & 15u) * 64, int((page >> 4u) & 1u) * 256);
    tex.clutOrigin = ivec2(int(clut & 63u) * 16, int((clut >> 6u) & 511u));
    tex.depth = int((page >> 7u) & 3u);
    tex.windowMask = ivec2(uvec2(windowWord, windowWord >> 5u) & uvec2(31u)) * 8;
    tex.windowOffset = (ivec2(uvec2(windowWord >> 10u, windowWord >> 15u) & uvec2(31u)) * 8)
                       & tex.windowMask;

    if (uFilter <= 0) {
        vec2 p = clamp(uv, vec2(lo), vec2(hi));
        uint word = bbDiscTexel(tex, ivec2(floor(p + 0.5)), lo, hi);
        if (word == 0u) {
            return vec4(0.0);
        }
        stp = float(word >> 15u);
        return vec4(bbDiscRgb(word), 1.0);
    }

    vec4 coverage = vec4(0.0);
    float stpWeight = 0.0;
    if (uFilter == 1) {
        bbDiscBilinear(tex, uv, lo, hi, vec2(1.0), 1.0, coverage, stpWeight);
    } else {
        bbDiscFootprint(tex, uv, lo, hi, dx, dy, uFilter == 3, coverage, stpWeight);
    }
    if (coverage.a <= 0.0) {
        return vec4(0.0);
    }
    stp = clamp(stpWeight / coverage.a, 0.0, 1.0);
    return vec4(coverage.rgb / coverage.a, min(coverage.a, 1.0));
}
)GLSL";

} // namespace billiards::native
