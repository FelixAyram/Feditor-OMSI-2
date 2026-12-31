// See webp_lossless.hpp.
#include "routegen/webp_lossless.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>

namespace omsi::routegen {

namespace {

struct Bits {
    const std::uint8_t* p;
    std::size_t n, at = 0;
    std::uint64_t have = 0;
    int left = 0;
    bool bad = false;
    void fill() {
        while (left <= 56 && at < n) have |= static_cast<std::uint64_t>(p[at++]) << left, left += 8;
    }
    std::uint32_t get(int k) {
        if (!k) return 0;
        if (left < k) fill();
        if (left < k) return bad = true, 0;
        const auto v = static_cast<std::uint32_t>(have & ((std::uint64_t{1} << k) - 1));
        have >>= k, left -= k;
        return v;
    }
};

// A prefix code: a table by the next 9 bits and, for the longer ones, counted out bit by bit.
struct Code {
    static constexpr int kFast = 9;
    std::array<std::uint32_t, 1 << kFast> fast{}; // length << 16 | symbol; 0: a longer one
    std::array<int, 16> count{};
    std::vector<std::uint16_t> sorted;
    int only = -1; // a single symbol takes no bits
    bool build(const std::vector<std::uint8_t>& len) {
        int used = 0, last = 0;
        count.fill(0);
        for (std::size_t i = 0; i < len.size(); ++i)
            if (len[i]) ++count[len[i]], ++used, last = static_cast<int>(i);
        if (used == 0) return only = 0, true;
        if (used == 1) return only = last, true;
        int room = 1;
        std::array<int, 17> from{}, next{};
        for (int l = 1; l <= 15; ++l) {
            room = room * 2 - count[l];
            if (room < 0) return false;
            from[l + 1] = from[l] + count[l];
        }
        if (room != 0) return false;
        sorted.assign(static_cast<std::size_t>(used), 0);
        auto put = from;
        for (std::size_t i = 0; i < len.size(); ++i)
            if (len[i]) sorted[static_cast<std::size_t>(put[len[i]]++)] = static_cast<std::uint16_t>(i);
        int code = 0;
        for (int l = 1; l <= 15; ++l) next[l] = code = (code + (l > 1 ? count[l - 1] : 0)) << 1;
        for (std::size_t i = 0; i < len.size(); ++i) {
            const int l = len[i];
            if (!l) continue;
            const int c = next[l]++;
            if (l > kFast) continue;
            int r = 0;
            for (int b = 0; b < l; ++b) r |= ((c >> b) & 1) << (l - 1 - b);
            for (int k = r; k < (1 << kFast); k += 1 << l) fast[static_cast<std::size_t>(k)] = static_cast<std::uint32_t>(l) << 16 | static_cast<std::uint32_t>(i);
        }
        return true;
    }
    int read(Bits& b) const {
        if (only >= 0) return only;
        if (b.left < 15) b.fill();
        if (const std::uint32_t f = fast[static_cast<std::size_t>(b.have & ((1 << kFast) - 1))]) {
            const int l = static_cast<int>(f >> 16);
            if (l > b.left) return b.bad = true, 0;
            b.have >>= l, b.left -= l;
            return static_cast<int>(f & 0xFFFF);
        }
        int code = 0, first = 0, index = 0;
        for (int l = 1; l <= 15; ++l) {
            code |= static_cast<int>(b.get(1));
            if (b.bad) return 0;
            const int c = count[l];
            if (code - c < first) return sorted[static_cast<std::size_t>(index + code - first)];
            index += c, first = (first + c) << 1, code <<= 1;
        }
        return b.bad = true, 0;
    }
};

bool read_code(Bits& b, int size, Code& out) {
    std::vector<std::uint8_t> len(static_cast<std::size_t>(size), 0);
    if (b.get(1)) { // one or two symbols, written plainly
        const bool two = b.get(1) != 0;
        const auto s0 = b.get(b.get(1) ? 8 : 1);
        if (s0 >= len.size()) return false;
        len[s0] = 1;
        if (two) {
            const auto s1 = b.get(8);
            if (s1 >= len.size()) return false;
            len[s1] = 1;
        }
        return !b.bad && out.build(len);
    }
    static constexpr int kOrder[19] = {17, 18, 0, 1, 2, 3, 4, 5, 16, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
    std::vector<std::uint8_t> ll(19, 0);
    const int n = 4 + static_cast<int>(b.get(4));
    for (int i = 0; i < n; ++i) ll[static_cast<std::size_t>(kOrder[i])] = static_cast<std::uint8_t>(b.get(3));
    Code c;
    if (b.bad || !c.build(ll)) return false;
    int most = size;
    if (b.get(1)) {
        const int k = 2 + 2 * static_cast<int>(b.get(3));
        most = 2 + static_cast<int>(b.get(k));
        if (most > size) return false;
    }
    std::uint8_t before = 8;
    for (int i = 0; i < size && most-- > 0;) {
        const int s = c.read(b);
        if (b.bad) return false;
        if (s < 16) {
            len[static_cast<std::size_t>(i++)] = static_cast<std::uint8_t>(s);
            if (s) before = static_cast<std::uint8_t>(s);
            continue;
        }
        const int again = s == 16 ? 3 + static_cast<int>(b.get(2)) : s == 17 ? 3 + static_cast<int>(b.get(3)) : 11 + static_cast<int>(b.get(7));
        if (i + again > size) return false;
        std::fill_n(len.begin() + i, again, s == 16 ? before : std::uint8_t{0});
        i += again;
    }
    return !b.bad && out.build(len);
}

using Group = std::array<Code, 5>; // green (with the lengths and the cache), red, blue, alpha, distance
int parts(int size, int bits) { return (size + (1 << bits) - 1) >> bits; }

// The nearest places a run may be copied from: x, y before this one.
constexpr std::int8_t kNear[120][2] = {
    {0, 1}, {1, 0}, {1, 1}, {-1, 1}, {0, 2}, {2, 0}, {1, 2}, {-1, 2}, {2, 1}, {-2, 1}, {2, 2}, {-2, 2}, {0, 3}, {3, 0}, {1, 3}, {-1, 3}, {3, 1}, {-3, 1}, {2, 3}, {-2, 3},
    {3, 2}, {-3, 2}, {0, 4}, {4, 0}, {1, 4}, {-1, 4}, {4, 1}, {-4, 1}, {3, 3}, {-3, 3}, {2, 4}, {-2, 4}, {4, 2}, {-4, 2}, {0, 5}, {3, 4}, {-3, 4}, {4, 3}, {-4, 3}, {5, 0},
    {1, 5}, {-1, 5}, {5, 1}, {-5, 1}, {2, 5}, {-2, 5}, {5, 2}, {-5, 2}, {4, 4}, {-4, 4}, {3, 5}, {-3, 5}, {5, 3}, {-5, 3}, {0, 6}, {6, 0}, {1, 6}, {-1, 6}, {6, 1}, {-6, 1},
    {2, 6}, {-2, 6}, {6, 2}, {-6, 2}, {4, 5}, {-4, 5}, {5, 4}, {-5, 4}, {3, 6}, {-3, 6}, {6, 3}, {-6, 3}, {0, 7}, {7, 0}, {1, 7}, {-1, 7}, {5, 5}, {-5, 5}, {7, 1}, {-7, 1},
    {4, 6}, {-4, 6}, {6, 4}, {-6, 4}, {2, 7}, {-2, 7}, {7, 2}, {-7, 2}, {3, 7}, {-3, 7}, {7, 3}, {-7, 3}, {5, 6}, {-5, 6}, {6, 5}, {-6, 5}, {8, 0}, {4, 7}, {-4, 7}, {7, 4},
    {-7, 4}, {8, 1}, {8, 2}, {6, 6}, {-6, 6}, {8, 3}, {5, 7}, {-5, 7}, {7, 5}, {-7, 5}, {8, 4}, {6, 7}, {-6, 7}, {7, 6}, {-7, 6}, {8, 5}, {7, 7}, {-7, 7}, {8, 6}, {8, 7}};

bool pixels(Bits& b, int w, int h, bool main, std::vector<std::uint32_t>& out) {
    const std::size_t all = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    int cache_bits = 0;
    if (b.get(1)) {
        cache_bits = static_cast<int>(b.get(4));
        if (cache_bits < 1 || cache_bits > 11) return false;
    }
    std::vector<std::uint32_t> which;
    int which_bits = 0, groups = 1;
    if (main && b.get(1)) {
        which_bits = static_cast<int>(b.get(3)) + 2;
        if (!pixels(b, parts(w, which_bits), parts(h, which_bits), false, which)) return false;
        for (auto& v : which) v = (v >> 8) & 0xFFFF, groups = (std::max)(groups, static_cast<int>(v) + 1);
    }
    std::vector<Group> g(static_cast<std::size_t>(groups));
    for (auto& one : g)
        for (int k = 0; k < 5; ++k)
            if (!read_code(b, k == 0 ? 280 + (cache_bits ? 1 << cache_bits : 0) : k == 4 ? 40 : 256, one[static_cast<std::size_t>(k)])) return false;
    std::vector<std::uint32_t> kept(cache_bits ? std::size_t{1} << cache_bits : 0);
    const auto keep = [&](std::uint32_t c) { if (cache_bits) kept[(0x1e35a7bdu * c) >> (32 - cache_bits)] = c; };
    const auto how_far = [&](int s) -> std::size_t {
        if (s < 4) return static_cast<std::size_t>(s) + 1;
        const int extra = (s - 2) >> 1;
        return ((std::size_t{2} + (s & 1)) << extra) + b.get(extra) + 1;
    };
    out.assign(all, 0);
    const std::size_t across = which.empty() ? 0 : static_cast<std::size_t>(parts(w, which_bits));
    for (std::size_t i = 0; i < all;) {
        const std::size_t x = i % static_cast<std::size_t>(w), y = i / static_cast<std::size_t>(w);
        const Group& c = g[which.empty() ? 0 : which[(y >> which_bits) * across + (x >> which_bits)]];
        const int s = c[0].read(b);
        if (b.bad) return false;
        if (s < 256) {
            const auto red = static_cast<std::uint32_t>(c[1].read(b)), blue = static_cast<std::uint32_t>(c[2].read(b)), alpha = static_cast<std::uint32_t>(c[3].read(b));
            keep(out[i++] = alpha << 24 | red << 16 | static_cast<std::uint32_t>(s) << 8 | blue);
        } else if (s < 280) {
            const std::size_t run = how_far(s - 256);
            std::size_t back = how_far(c[4].read(b));
            if (back > 120) back -= 120;
            else {
                const auto* q = kNear[back - 1];
                const long long d = q[0] + static_cast<long long>(q[1]) * w;
                back = d < 1 ? 1 : static_cast<std::size_t>(d);
            }
            if (b.bad || back > i || run > all - i) return false;
            for (std::size_t k = 0; k < run; ++k, ++i) keep(out[i] = out[i - back]);
        } else {
            const auto k = static_cast<std::size_t>(s - 280);
            if (k >= kept.size()) return false;
            keep(out[i] = kept[k]);
            ++i;
        }
    }
    return !b.bad;
}

std::uint32_t sum(std::uint32_t a, std::uint32_t b) {
    return (((a & 0xFF00FF00u) + (b & 0xFF00FF00u)) & 0xFF00FF00u) | (((a & 0x00FF00FFu) + (b & 0x00FF00FFu)) & 0x00FF00FFu);
}
std::uint32_t mean(std::uint32_t a, std::uint32_t b) { return (((a ^ b) & 0xFEFEFEFEu) >> 1) + (a & b); }
int part_of(std::uint32_t c, int k) { return static_cast<int>((c >> (8 * k)) & 0xFF); }
std::uint32_t within(int v) { return static_cast<std::uint32_t>((std::clamp)(v, 0, 255)); }

std::uint32_t guess(int mode, std::uint32_t l, std::uint32_t t, std::uint32_t tl, std::uint32_t tr) {
    switch (mode) {
    case 1: return l;
    case 2: return t;
    case 3: return tr;
    case 4: return tl;
    case 5: return mean(mean(l, tr), t);
    case 6: return mean(l, tl);
    case 7: return mean(l, t);
    case 8: return mean(tl, t);
    case 9: return mean(t, tr);
    case 10: return mean(mean(l, tl), mean(t, tr));
    case 11: {
        int dl = 0, dt = 0;
        for (int k = 0; k < 4; ++k) {
            const int p = part_of(l, k) + part_of(t, k) - part_of(tl, k);
            dl += std::abs(p - part_of(l, k)), dt += std::abs(p - part_of(t, k));
        }
        return dl < dt ? l : t;
    }
    case 12: {
        std::uint32_t c = 0;
        for (int k = 0; k < 4; ++k) c |= within(part_of(l, k) + part_of(t, k) - part_of(tl, k)) << (8 * k);
        return c;
    }
    case 13: {
        const std::uint32_t m = mean(l, t);
        std::uint32_t c = 0;
        for (int k = 0; k < 4; ++k) c |= within(part_of(m, k) + (part_of(m, k) - part_of(tl, k)) / 2) << (8 * k);
        return c;
    }
    default: return 0xFF000000u;
    }
}

struct Change {
    int type = 0, bits = 0, w = 0; // w: the width it gives back
    std::vector<std::uint32_t> data;
};

void undo(const Change& c, int h, std::vector<std::uint32_t>& px) {
    const auto w = static_cast<std::size_t>(c.w), hh = static_cast<std::size_t>(h);
    if (c.type == 0) {
        const auto across = static_cast<std::size_t>(parts(c.w, c.bits));
        for (std::size_t y = 0; y < hh; ++y)
            for (std::size_t x = 0; x < w; ++x) {
                const std::size_t i = y * w + x;
                std::uint32_t p;
                if (y == 0) p = x == 0 ? 0xFF000000u : px[i - 1];
                else if (x == 0) p = px[i - w];
                else p = guess(static_cast<int>((c.data[(y >> c.bits) * across + (x >> c.bits)] >> 8) & 15), px[i - 1], px[i - w], px[i - w - 1], px[i - w + 1]); // (past the right edge: this row's first)
                px[i] = sum(px[i], p);
            }
    } else if (c.type == 1) {
        const auto across = static_cast<std::size_t>(parts(c.w, c.bits));
        const auto d = [](std::uint32_t t, int v) { return (static_cast<int>(static_cast<std::int8_t>(t & 0xFF)) * static_cast<int>(static_cast<std::int8_t>(v & 0xFF))) >> 5; };
        for (std::size_t y = 0; y < hh; ++y)
            for (std::size_t x = 0; x < w; ++x) {
                const std::uint32_t t = c.data[(y >> c.bits) * across + (x >> c.bits)];
                std::uint32_t& v = px[y * w + x];
                const int green = part_of(v, 1);
                const int red = (part_of(v, 2) + d(t, green)) & 0xFF;
                const int blue = (part_of(v, 0) + d(t >> 8, green) + d(t >> 16, red)) & 0xFF;
                v = (v & 0xFF00FF00u) | static_cast<std::uint32_t>(red) << 16 | static_cast<std::uint32_t>(blue);
            }
    } else if (c.type == 2) {
        for (auto& v : px) {
            const std::uint32_t g = (v >> 8) & 0xFF;
            v = (v & 0xFF00FF00u) | (((v & 0x00FF00FFu) + (g << 16 | g)) & 0x00FF00FFu);
        }
    } else {
        const auto across = static_cast<std::size_t>(parts(c.w, c.bits));
        const int each = 8 >> c.bits;
        std::vector<std::uint32_t> o(w * hh);
        for (std::size_t y = 0; y < hh; ++y)
            for (std::size_t x = 0; x < w; ++x) {
                const std::uint32_t g = (px[y * across + (x >> c.bits)] >> 8) & 0xFF;
                const std::uint32_t k = c.bits ? (g >> (each * static_cast<int>(x & ((1u << c.bits) - 1)))) & ((1u << each) - 1) : g;
                o[y * w + x] = k < c.data.size() ? c.data[k] : 0;
            }
        px = std::move(o);
    }
}

} // namespace

bool read_webp_lossless(const std::uint8_t* data, std::size_t size, int& w, int& h, std::vector<std::uint32_t>& argb) {
    const auto u32 = [&](std::size_t i) { return static_cast<std::size_t>(data[i] | data[i + 1] << 8 | data[i + 2] << 16) | static_cast<std::size_t>(data[i + 3]) << 24; };
    if (size < 20 || std::memcmp(data, "RIFF", 4) || std::memcmp(data + 8, "WEBP", 4)) return false;
    for (std::size_t at = 12; at + 8 <= size;) {
        const std::size_t n = u32(at + 4);
        if (n > size - at - 8) return false;
        if (std::memcmp(data + at, "VP8L", 4)) {
            at += 8 + n + (n & 1);
            continue;
        }
        Bits b{data + at + 8, n};
        if (b.get(8) != 0x2F) return false;
        w = static_cast<int>(b.get(14)) + 1, h = static_cast<int>(b.get(14)) + 1;
        (void)b.get(1);
        if (b.get(3) || w > 8192 || h > 8192) return false;
        std::vector<Change> done;
        int now = w;
        while (b.get(1)) {
            Change c;
            c.type = static_cast<int>(b.get(2)), c.w = now;
            if (done.size() >= 4) return false;
            if (c.type < 2) {
                c.bits = static_cast<int>(b.get(3)) + 2;
                if (!pixels(b, parts(now, c.bits), parts(h, c.bits), false, c.data)) return false;
            } else if (c.type == 3) {
                const int colours = static_cast<int>(b.get(8)) + 1;
                if (!pixels(b, colours, 1, false, c.data)) return false;
                for (std::size_t i = 1; i < c.data.size(); ++i) c.data[i] = sum(c.data[i], c.data[i - 1]);
                c.bits = colours <= 2 ? 3 : colours <= 4 ? 2 : colours <= 16 ? 1 : 0;
                now = parts(now, c.bits);
            }
            if (b.bad) return false;
            done.push_back(std::move(c));
        }
        if (!pixels(b, now, h, true, argb)) return false;
        for (auto it = done.rbegin(); it != done.rend(); ++it) undo(*it, h, argb);
        return argb.size() == static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    }
    return false;
}

} // namespace omsi::routegen
