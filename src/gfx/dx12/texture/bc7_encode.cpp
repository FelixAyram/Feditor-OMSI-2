// BC7 for the textures that come uncompressed (.bmp, .tga, .jpg, single-level .dds): a quarter of the video memory.
// A big map's pictures took 5.4 GB as RGBA on a 4 GB card, and Windows moved them in and out all the time.
// Two of the format's eight modes, picked block by block:
//   6: one line through RGBA, 16 steps - a block of one alpha, or whose alpha goes along with its colour
//   5: a line through RGB (4 steps) and alpha on its own (4 steps) - the edges of cut-out leaves and fences
#include "gfx/dx12/texture/bc7_encode.hpp"

#include <algorithm>
#include <cstring>
#include <emmintrin.h>

namespace omsi::gfx::dx12::texture_detail {
namespace {
constexpr int kW4[16] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
constexpr int kW2[4] = {0, 21, 43, 64};

struct Bits {
    std::uint64_t v[2]{};
    int at = 0;
    void put(std::uint32_t x, int n) {
        const int w = at >> 6, s = at & 63;
        v[w] |= static_cast<std::uint64_t>(x) << s;
        if (s + n > 64) v[1] |= static_cast<std::uint64_t>(x) >> (64 - s);
        at += n;
    }
};
int clampi(int x, int lo, int hi) { return x < lo ? lo : (x > hi ? hi : x); }

// (a texel is one vector, r g b a; a channel left out of a fit is 0 in every texel)
inline __m128 splat(__m128 v, int c) {
    switch (c) {
    case 0: return _mm_shuffle_ps(v, v, 0x00);
    case 1: return _mm_shuffle_ps(v, v, 0x55);
    case 2: return _mm_shuffle_ps(v, v, 0xaa);
    default: return _mm_shuffle_ps(v, v, 0xff);
    }
}
inline __m128 sum4(__m128 v) { // (in the lowest lane)
    const __m128 h = _mm_add_ps(v, _mm_movehl_ps(v, v));
    return _mm_add_ss(h, _mm_shuffle_ps(h, h, 0x55));
}
inline float sum(__m128 v) { return _mm_cvtss_f32(sum4(v)); }
inline __m128 clamp255(__m128 v) { return _mm_min_ps(_mm_max_ps(v, _mm_setzero_ps()), _mm_set1_ps(255.f)); }

// the line a block's texels lie along: its two ends
void fit_line(const __m128 px[16], __m128& lo, __m128& hi) {
    __m128 mean = _mm_setzero_ps();
    for (int i = 0; i < 16; ++i) mean = _mm_add_ps(mean, px[i]);
    mean = _mm_mul_ps(mean, _mm_set1_ps(1.f / 16.f));
    __m128 cov[4] = {_mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps(), _mm_setzero_ps()};
    for (int i = 0; i < 16; ++i) {
        const __m128 d = _mm_sub_ps(px[i], mean);
        cov[0] = _mm_add_ps(cov[0], _mm_mul_ps(d, splat(d, 0)));
        cov[1] = _mm_add_ps(cov[1], _mm_mul_ps(d, splat(d, 1)));
        cov[2] = _mm_add_ps(cov[2], _mm_mul_ps(d, splat(d, 2)));
        cov[3] = _mm_add_ps(cov[3], _mm_mul_ps(d, splat(d, 3)));
    }
    alignas(16) float m[4][4];
    for (int c = 0; c < 4; ++c) _mm_store_ps(m[c], cov[c]);
    int big = 0;
    for (int c = 1; c < 4; ++c)
        if (m[c][c] > m[big][big]) big = c;
    if (m[big][big] < 1e-3f) {
        lo = hi = mean;
        return;
    }
    __m128 ax = _mm_div_ps(cov[big], _mm_set1_ps(m[big][big]));
    const __m128 absmask = _mm_castsi128_ps(_mm_set1_epi32(0x7fffffff));
    for (int it = 0; it < 4; ++it) {
        __m128 nx = _mm_mul_ps(cov[0], splat(ax, 0));
        nx = _mm_add_ps(nx, _mm_mul_ps(cov[1], splat(ax, 1)));
        nx = _mm_add_ps(nx, _mm_mul_ps(cov[2], splat(ax, 2)));
        nx = _mm_add_ps(nx, _mm_mul_ps(cov[3], splat(ax, 3)));
        __m128 a = _mm_and_ps(nx, absmask);
        a = _mm_max_ps(a, _mm_movehl_ps(a, a));
        a = _mm_max_ss(a, _mm_shuffle_ps(a, a, 0x55));
        if (_mm_cvtss_f32(a) < 1e-6f) break;
        ax = _mm_div_ps(nx, splat(a, 0));
    }
    const float len = sum(_mm_mul_ps(ax, ax));
    __m128 t0 = _mm_set_ss(1e30f), t1 = _mm_set_ss(-1e30f);
    for (int i = 0; i < 16; ++i) {
        const __m128 t = sum4(_mm_mul_ps(_mm_sub_ps(px[i], mean), ax));
        t0 = _mm_min_ss(t0, t);
        t1 = _mm_max_ss(t1, t);
    }
    lo = clamp255(_mm_add_ps(mean, _mm_mul_ps(ax, _mm_set1_ps(_mm_cvtss_f32(t0) / len))));
    hi = clamp255(_mm_add_ps(mean, _mm_mul_ps(ax, _mm_set1_ps(_mm_cvtss_f32(t1) / len))));
}
// every texel's nearest step between two ends; the squared error
float pick(const __m128 px[16], const int e0[4], const int e1[4], const int* w, int steps, int idx[16]) {
    const __m128 a = _mm_set_ps(static_cast<float>(e0[3]), static_cast<float>(e0[2]), static_cast<float>(e0[1]), static_cast<float>(e0[0]));
    const __m128 b = _mm_set_ps(static_cast<float>(e1[3]), static_cast<float>(e1[2]), static_cast<float>(e1[1]), static_cast<float>(e1[0]));
    const __m128 d = _mm_sub_ps(b, a);
    const float len = sum(_mm_mul_ps(d, d));
    const __m128 k = _mm_mul_ps(d, _mm_set1_ps(len > 0.f ? static_cast<float>(steps - 1) / len : 0.f));
    __m128 pal[16];
    for (int s = 0; s < steps; ++s) {
        // ((64 - w) a + w b + 32) >> 6, as the card does it
        const __m128 v = _mm_add_ps(_mm_mul_ps(a, _mm_set1_ps(static_cast<float>(64 - w[s]))),
                                    _mm_mul_ps(b, _mm_set1_ps(static_cast<float>(w[s]))));
        pal[s] = _mm_cvtepi32_ps(_mm_srli_epi32(_mm_cvttps_epi32(_mm_add_ps(v, _mm_set1_ps(32.f))), 6));
    }
    const __m128 half = _mm_set_ss(0.5f), top = _mm_set_ss(static_cast<float>(steps - 1));
    __m128 err = _mm_setzero_ps();
    for (int i = 0; i < 16; ++i) {
        __m128 t = sum4(_mm_mul_ps(_mm_sub_ps(px[i], a), k));
        t = _mm_min_ss(_mm_max_ss(_mm_add_ss(t, half), _mm_setzero_ps()), top);
        const int s = _mm_cvttss_si32(t);
        idx[i] = s;
        const __m128 x = _mm_sub_ps(px[i], pal[s]);
        err = _mm_add_ps(err, _mm_mul_ps(x, x));
    }
    return sum(err);
}
// the ends that suit the steps picked best (least squares); false: all on one step
bool refit(const __m128 px[16], const int* w, const int idx[16], __m128& lo, __m128& hi) {
    float aa = 0.f, ab = 0.f, bb = 0.f;
    __m128 ax = _mm_setzero_ps(), bx = _mm_setzero_ps();
    for (int i = 0; i < 16; ++i) {
        const float b = static_cast<float>(w[idx[i]]) * (1.f / 64.f), a = 1.f - b;
        aa += a * a;
        ab += a * b;
        bb += b * b;
        ax = _mm_add_ps(ax, _mm_mul_ps(px[i], _mm_set1_ps(a)));
        bx = _mm_add_ps(bx, _mm_mul_ps(px[i], _mm_set1_ps(b)));
    }
    const float det = aa * bb - ab * ab;
    if (det < 1e-4f) return false;
    const __m128 r = _mm_set1_ps(1.f / det), vaa = _mm_set1_ps(aa), vab = _mm_set1_ps(ab), vbb = _mm_set1_ps(bb);
    lo = clamp255(_mm_mul_ps(_mm_sub_ps(_mm_mul_ps(ax, vbb), _mm_mul_ps(bx, vab)), r));
    hi = clamp255(_mm_mul_ps(_mm_sub_ps(_mm_mul_ps(bx, vaa), _mm_mul_ps(ax, vab)), r));
    return true;
}

struct Mode6 {
    int q[2][4], p[2], idx[16];
    float err;
};
// 7 bits a channel and a lowest bit the four share
void quant6(const float e[4], int q[4], int& p, int full[4]) {
    float best = 1e30f;
    // (alpha 0 and 255 stay exact: a solid texture must not let light through, nor a hole show a film)
    const int only = e[3] >= 254.5f ? 1 : (e[3] <= 0.5f ? 0 : -1);
    for (int t = 0; t < 2; ++t) {
        if (only >= 0 && t != only) continue;
        int qq[4];
        float err = 0.f;
        for (int c = 0; c < 4; ++c) {
            qq[c] = clampi(static_cast<int>((e[c] - static_cast<float>(t)) * 0.5f + 0.5f), 0, 127);
            const float x = static_cast<float>((qq[c] << 1) | t) - e[c];
            err += x * x;
        }
        if (err >= best) continue;
        best = err;
        p = t;
        for (int c = 0; c < 4; ++c) {
            q[c] = qq[c];
            full[c] = (qq[c] << 1) | t;
        }
    }
}
void try6(const __m128 px[16], __m128 lo, __m128 hi, Mode6& m) {
    int f0[4], f1[4];
    alignas(16) float l[4], h[4];
    _mm_store_ps(l, lo);
    _mm_store_ps(h, hi);
    quant6(l, m.q[0], m.p[0], f0);
    quant6(h, m.q[1], m.p[1], f1);
    m.err = pick(px, f0, f1, kW4, 16, m.idx);
}
void write6(Mode6& m, std::uint8_t* out) {
    if (m.idx[0] >= 8) { // (the first index has its top bit left out: it must be 0)
        std::swap(m.p[0], m.p[1]);
        for (int c = 0; c < 4; ++c) std::swap(m.q[0][c], m.q[1][c]);
        for (int& i : m.idx) i = 15 - i;
    }
    Bits b;
    b.put(1u << 6, 7);
    for (int c = 0; c < 4; ++c) {
        b.put(static_cast<std::uint32_t>(m.q[0][c]), 7);
        b.put(static_cast<std::uint32_t>(m.q[1][c]), 7);
    }
    b.put(static_cast<std::uint32_t>(m.p[0]), 1);
    b.put(static_cast<std::uint32_t>(m.p[1]), 1);
    for (int i = 0; i < 16; ++i) b.put(static_cast<std::uint32_t>(m.idx[i]), i == 0 ? 3 : 4);
    std::memcpy(out, b.v, 16);
}

struct Mode5 {
    int q[2][3], a[2], ci[16], ai[16];
    float err;
};
void try5(const __m128 px[16], float a0, float a1, Mode5& m) {
    const __m128 rgb = _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1));
    __m128 col[16], alp[16], lo, hi;
    for (int i = 0; i < 16; ++i) {
        col[i] = _mm_and_ps(px[i], rgb);
        alp[i] = _mm_andnot_ps(rgb, px[i]);
    }
    int f0[4]{}, f1[4]{};
    auto quant = [&] {
        alignas(16) float l[4], h[4];
        _mm_store_ps(l, lo);
        _mm_store_ps(h, hi);
        for (int c = 0; c < 3; ++c) {
            m.q[0][c] = clampi(static_cast<int>(l[c] * (127.f / 255.f) + 0.5f), 0, 127);
            m.q[1][c] = clampi(static_cast<int>(h[c] * (127.f / 255.f) + 0.5f), 0, 127);
            f0[c] = (m.q[0][c] << 1) | (m.q[0][c] >> 6);
            f1[c] = (m.q[1][c] << 1) | (m.q[1][c] >> 6);
        }
    };
    fit_line(col, lo, hi);
    quant();
    float ce = pick(col, f0, f1, kW2, 4, m.ci);
    if (refit(col, kW2, m.ci, lo, hi)) {
        const Mode5 was = m;
        quant();
        const float e = pick(col, f0, f1, kW2, 4, m.ci);
        if (e < ce) ce = e;
        else m = was;
    }
    m.a[0] = static_cast<int>(a0);
    m.a[1] = static_cast<int>(a1);
    const int g0[4] = {0, 0, 0, m.a[0]}, g1[4] = {0, 0, 0, m.a[1]};
    m.err = ce + pick(alp, g0, g1, kW2, 4, m.ai);
}
void write5(Mode5& m, std::uint8_t* out) {
    if (m.ci[0] >= 2) {
        for (int c = 0; c < 3; ++c) std::swap(m.q[0][c], m.q[1][c]);
        for (int& i : m.ci) i = 3 - i;
    }
    if (m.ai[0] >= 2) {
        std::swap(m.a[0], m.a[1]);
        for (int& i : m.ai) i = 3 - i;
    }
    Bits b;
    b.put(1u << 5, 6);
    b.put(0, 2); // (no channel rotation)
    for (int c = 0; c < 3; ++c) {
        b.put(static_cast<std::uint32_t>(m.q[0][c]), 7);
        b.put(static_cast<std::uint32_t>(m.q[1][c]), 7);
    }
    b.put(static_cast<std::uint32_t>(m.a[0]), 8);
    b.put(static_cast<std::uint32_t>(m.a[1]), 8);
    for (int i = 0; i < 16; ++i) b.put(static_cast<std::uint32_t>(m.ci[i]), i == 0 ? 1 : 2);
    for (int i = 0; i < 16; ++i) b.put(static_cast<std::uint32_t>(m.ai[i]), i == 0 ? 1 : 2);
    std::memcpy(out, b.v, 16);
}

void encode_block(const std::uint8_t t[64], std::uint8_t* out) {
    __m128 px[16];
    const __m128i zero = _mm_setzero_si128();
    for (int y = 0; y < 4; ++y) {
        const __m128i row = _mm_loadu_si128(reinterpret_cast<const __m128i*>(t + y * 16));
        const __m128i l = _mm_unpacklo_epi8(row, zero), h = _mm_unpackhi_epi8(row, zero);
        px[y * 4 + 0] = _mm_cvtepi32_ps(_mm_unpacklo_epi16(l, zero));
        px[y * 4 + 1] = _mm_cvtepi32_ps(_mm_unpackhi_epi16(l, zero));
        px[y * 4 + 2] = _mm_cvtepi32_ps(_mm_unpacklo_epi16(h, zero));
        px[y * 4 + 3] = _mm_cvtepi32_ps(_mm_unpackhi_epi16(h, zero));
    }
    int amin = 255, amax = 0;
    for (int i = 0; i < 16; ++i) {
        amin = (std::min)(amin, static_cast<int>(t[i * 4 + 3]));
        amax = (std::max)(amax, static_cast<int>(t[i * 4 + 3]));
    }
    __m128 lo, hi;
    fit_line(px, lo, hi); // (an alpha that is the same all over stays put: nothing of the line goes along it)
    Mode6 m6{};
    try6(px, lo, hi, m6);
    if (m6.err > 24.f && refit(px, kW4, m6.idx, lo, hi)) {
        if (amin == amax) { // (exactly it, not nearly)
            const __m128 rgb = _mm_castsi128_ps(_mm_set_epi32(0, -1, -1, -1));
            const __m128 a = _mm_andnot_ps(rgb, px[0]);
            lo = _mm_or_ps(_mm_and_ps(lo, rgb), a);
            hi = _mm_or_ps(_mm_and_ps(hi, rgb), a);
        }
        Mode6 again{};
        try6(px, lo, hi, again);
        if (again.err < m6.err) m6 = again;
    }
    if (amin != amax && m6.err > 64.f) {
        Mode5 m5{};
        try5(px, static_cast<float>(amin), static_cast<float>(amax), m5);
        if (m5.err < m6.err) {
            write5(m5, out);
            return;
        }
    }
    write6(m6, out);
}
} // namespace

std::vector<std::uint8_t> encode_bc7(const std::uint8_t* rgba, std::uint32_t width, std::uint32_t height) {
    const std::uint32_t bw = (width + 3u) / 4u, bh = (height + 3u) / 4u;
    std::vector<std::uint8_t> out(static_cast<std::size_t>(bw) * bh * 16u);
    std::uint8_t t[64], last[64]{};
    const std::uint8_t* last_out = nullptr;
    for (std::uint32_t by = 0; by < bh; ++by) {
        for (std::uint32_t bx = 0; bx < bw; ++bx) {
            for (std::uint32_t y = 0; y < 4; ++y) {
                const std::uint8_t* row = rgba + static_cast<std::size_t>((std::min)(by * 4u + y, height - 1u)) * width * 4u;
                if (bx * 4u + 4u <= width) {
                    std::memcpy(t + y * 16u, row + static_cast<std::size_t>(bx) * 16u, 16u);
                } else {
                    for (std::uint32_t x = 0; x < 4; ++x)
                        std::memcpy(t + y * 16u + x * 4u, row + static_cast<std::size_t>((std::min)(bx * 4u + x, width - 1u)) * 4u, 4u);
                }
            }
            std::uint8_t* o = out.data() + (static_cast<std::size_t>(by) * bw + bx) * 16u;
            if (last_out && std::memcmp(t, last, 64) == 0) { // (plain areas: the same block again)
                std::memcpy(o, last_out, 16);
            } else {
                encode_block(t, o);
                std::memcpy(last, t, 64);
            }
            last_out = o;
        }
    }
    return out;
}
} // namespace omsi::gfx::dx12::texture_detail
