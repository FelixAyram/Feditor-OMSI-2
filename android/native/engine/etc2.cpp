#include "engine/etc2.hpp"

#include <algorithm>
#include <climits>
#include <cstring>

namespace feditor {
namespace {
constexpr int k_mod[8][2] = {{2, 8}, {5, 17}, {9, 29}, {13, 42}, {18, 60}, {24, 80}, {33, 106}, {47, 183}};
constexpr int k_eac[16][8] = {{-3, -6, -9, -15, 2, 5, 8, 14}, {-3, -7, -10, -13, 2, 6, 9, 12}, {-2, -5, -8, -13, 1, 4, 7, 12}, {-2, -4, -6, -13, 1, 3, 5, 12},
                              {-3, -6, -8, -12, 2, 5, 7, 11}, {-3, -7, -9, -11, 2, 6, 8, 10}, {-4, -7, -8, -11, 3, 6, 7, 10}, {-3, -5, -8, -11, 2, 4, 7, 10},
                              {-2, -6, -8, -10, 1, 5, 7, 9}, {-2, -5, -8, -10, 1, 4, 7, 9}, {-2, -4, -8, -10, 1, 3, 7, 9}, {-2, -5, -7, -10, 1, 4, 6, 9},
                              {-3, -4, -7, -10, 2, 3, 6, 9}, {-1, -2, -3, -10, 0, 1, 2, 9}, {-4, -6, -8, -9, 3, 5, 7, 8}, {-3, -5, -7, -9, 2, 4, 6, 8}};
int clamp8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
bool second_half(int x, int y, bool flip) { return flip ? y >= 2 : x >= 2; }

struct Half {
    int table = 0;
    long err = LONG_MAX;
    std::uint8_t idx[8]{}; // 0: +small, 1: +big, 2: -small, 3: -big
};
// A change adds the same to the three colours, so the best one of a pixel follows from the sum of its differences.
Half best_table(const int (*px)[3], const int base[3]) {
    int sum[8];
    long own = 0;
    for (int i = 0; i < 8; ++i) {
        sum[i] = 0;
        for (int c = 0; c < 3; ++c) {
            const int d = px[i][c] - base[c];
            sum[i] += d;
            own += static_cast<long>(d) * d;
        }
    }
    Half best;
    for (int t = 0; t < 8; ++t) {
        Half h;
        h.table = t, h.err = own;
        for (int i = 0; i < 8; ++i) {
            const int s = std::abs(sum[i]), a = k_mod[t][0], b = k_mod[t][1];
            const int ea = 3 * a * a - 2 * a * s, eb = 3 * b * b - 2 * b * s;
            const bool big = eb < ea;
            h.idx[i] = static_cast<std::uint8_t>((sum[i] < 0 ? 2 : 0) | (big ? 1 : 0));
            h.err += big ? eb : ea;
        }
        if (h.err < best.err) best = h;
    }
    return best;
}

void colour_block(const std::uint8_t* px /*16 RGBA*/, std::uint8_t* out) {
    long best_err = LONG_MAX;
    for (int flip = 0; flip < 2; ++flip) {
        int p[2][8][3], at[2] = {0, 0}, avg[2][3]{};
        for (int x = 0; x < 4; ++x)
            for (int y = 0; y < 4; ++y) {
                const int k = second_half(x, y, flip);
                for (int c = 0; c < 3; ++c) avg[k][c] += p[k][at[k]][c] = px[(y * 4 + x) * 4 + c];
                ++at[k];
            }
        int q5[2][3], base[2][3];
        bool diff = true;
        for (int k = 0; k < 2; ++k)
            for (int c = 0; c < 3; ++c) q5[k][c] = (avg[k][c] * 31 + 1020) / 2040;
        for (int c = 0; c < 3; ++c) diff = diff && q5[1][c] - q5[0][c] >= -4 && q5[1][c] - q5[0][c] <= 3;
        int q4[2][3];
        for (int k = 0; k < 2; ++k)
            for (int c = 0; c < 3; ++c) {
                q4[k][c] = (avg[k][c] * 15 + 1020) / 2040;
                base[k][c] = diff ? (q5[k][c] << 3 | q5[k][c] >> 2) : q4[k][c] * 17;
            }
        const Half a = best_table(p[0], base[0]), b = best_table(p[1], base[1]);
        if (a.err + b.err >= best_err) continue;
        best_err = a.err + b.err;
        for (int c = 0; c < 3; ++c)
            out[c] = static_cast<std::uint8_t>(diff ? (q5[0][c] << 3 | ((q5[1][c] - q5[0][c]) & 7)) : (q4[0][c] << 4 | q4[1][c]));
        out[3] = static_cast<std::uint8_t>(a.table << 5 | b.table << 2 | (diff ? 2 : 0) | flip);
        std::uint32_t hi = 0, lo = 0;
        at[0] = at[1] = 0;
        for (int x = 0; x < 4; ++x)
            for (int y = 0; y < 4; ++y) {
                const int k = second_half(x, y, flip), i = (k ? b : a).idx[at[k]++];
                hi |= static_cast<std::uint32_t>(i >> 1) << (x * 4 + y);
                lo |= static_cast<std::uint32_t>(i & 1) << (x * 4 + y);
            }
        out[4] = static_cast<std::uint8_t>(hi >> 8), out[5] = static_cast<std::uint8_t>(hi);
        out[6] = static_cast<std::uint8_t>(lo >> 8), out[7] = static_cast<std::uint8_t>(lo);
    }
}

void alpha_block(const std::uint8_t* px, std::uint8_t* out) {
    int lo = 255, hi = 0;
    for (int i = 0; i < 16; ++i) lo = std::min<int>(lo, px[i * 4 + 3]), hi = std::max<int>(hi, px[i * 4 + 3]);
    int base = lo, mult = 1, table = 13, best = INT_MAX;
    std::uint8_t idx[16];
    std::memset(idx, 4, sizeof idx); // (table 13 has a 0: the same alpha all over)
    if (lo != hi)
        for (int t = 0; t < 16 && best; ++t) {
            const int span = k_eac[t][7] - k_eac[t][3];
            const int m0 = std::clamp((hi - lo + span / 2) / span, 1, 15);
            for (int m = m0; m <= std::min(15, m0 + 1); ++m) {
                const int b = clamp8(lo - k_eac[t][3] * m);
                int err = 0;
                std::uint8_t ix[16];
                for (int i = 0; i < 16 && err < best; ++i) {
                    int e = INT_MAX;
                    for (int k = 0; k < 8; ++k) {
                        const int d = clamp8(b + k_eac[t][k] * m) - px[i * 4 + 3];
                        if (d * d < e) e = d * d, ix[i] = static_cast<std::uint8_t>(k);
                    }
                    err += e;
                }
                if (err < best) best = err, base = b, mult = m, table = t, std::memcpy(idx, ix, 16);
            }
        }
    out[0] = static_cast<std::uint8_t>(base), out[1] = static_cast<std::uint8_t>(mult << 4 | table);
    std::uint64_t bits = 0;
    for (int x = 0; x < 4; ++x)
        for (int y = 0; y < 4; ++y) bits = bits << 3 | idx[y * 4 + x];
    for (int i = 0; i < 6; ++i) out[2 + i] = static_cast<std::uint8_t>(bits >> (40 - 8 * i));
}
} // namespace

std::vector<std::uint8_t> encode_etc2(const std::uint8_t* rgba, int w, int h, bool alpha) {
    std::vector<std::uint8_t> out(etc2_size(w, h, alpha));
    std::uint8_t* o = out.data();
    for (int by = 0; by < h; by += 4)
        for (int bx = 0; bx < w; bx += 4) {
            std::uint8_t px[64];
            for (int y = 0; y < 4; ++y)
                for (int x = 0; x < 4; ++x)
                    std::memcpy(px + (y * 4 + x) * 4, rgba + (static_cast<std::size_t>(std::min(by + y, h - 1)) * static_cast<std::size_t>(w) + static_cast<std::size_t>(std::min(bx + x, w - 1))) * 4, 4);
            if (alpha) alpha_block(px, o), o += 8;
            colour_block(px, o), o += 8;
        }
    return out;
}

void decode_etc2_block(const std::uint8_t* b, bool alpha, std::uint8_t out[64]) {
    for (int i = 0; i < 16; ++i) out[i * 4 + 3] = 255;
    if (alpha) {
        std::uint64_t bits = 0;
        for (int i = 0; i < 6; ++i) bits = bits << 8 | b[2 + i];
        for (int x = 0; x < 4; ++x)
            for (int y = 0; y < 4; ++y)
                out[(y * 4 + x) * 4 + 3] = static_cast<std::uint8_t>(clamp8(b[0] + k_eac[b[1] & 15][bits >> (45 - 3 * (x * 4 + y)) & 7] * (b[1] >> 4)));
        b += 8;
    }
    const bool diff = b[3] & 2, flip = b[3] & 1;
    for (int x = 0; x < 4; ++x)
        for (int y = 0; y < 4; ++y) {
            const int k = second_half(x, y, flip), t = k ? b[3] >> 2 & 7 : b[3] >> 5;
            const int bit = x * 4 + y, hi = (b[4] << 8 | b[5]) >> bit & 1, lo = (b[6] << 8 | b[7]) >> bit & 1;
            const int m = (hi ? -1 : 1) * k_mod[t][lo];
            for (int c = 0; c < 3; ++c) {
                int v;
                if (diff) {
                    int q = b[c] >> 3, d = b[c] & 7;
                    if (k) q += d > 3 ? d - 8 : d;
                    v = q << 3 | q >> 2;
                } else v = (k ? b[c] & 15 : b[c] >> 4) * 17;
                out[(y * 4 + x) * 4 + c] = static_cast<std::uint8_t>(clamp8(v + m));
            }
        }
}
} // namespace feditor
