#include "ets2/picture.hpp"

#include "../../third_party/miniz/miniz.h"

#include <algorithm>
#include <bit>
#undef near // (windows.h)
#undef far
#undef small

namespace omsi::ets2 {
namespace {

constexpr int kMost = 16384;
bool start(Image& o, i64 w, i64 h) {
    if (w < 1 || h < 1 || w > kMost || h > kMost || w * h > 64 * 1024 * 1024) return false;
    o.w = static_cast<int>(w);
    o.h = static_cast<int>(h);
    o.rgba.assign(static_cast<std::size_t>(w * h * 4), 255);
    return true;
}
u8* at(Image& o, int x, int y) { return &o.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(o.w) + static_cast<std::size_t>(x)) * 4]; }

bool bmp(const std::string& s, Image& o) {
    Reader r(s);
    r.skip(10);
    const u32 from = r.get<u32>(), head = r.get<u32>();
    if (head < 40) return false;
    const i32 w = r.get<i32>(), h = r.get<i32>();
    r.skip(2);
    const u16 bits = r.get<u16>();
    const u32 pack = r.get<u32>();
    r.skip(12);
    u32 colors = r.get<u32>();
    if ((pack != 0 && pack != 3) || (bits != 8 && bits != 24 && bits != 32) || h == INT32_MIN || !start(o, w, std::abs(h))) return false;
    if (bits == 8 && !colors) colors = 256;
    const std::size_t row = (static_cast<std::size_t>(w) * bits / 8 + 3) / 4 * 4;
    for (int y = 0; y < o.h; ++y) {
        r.seek(from + row * static_cast<std::size_t>(y));
        const std::size_t a = r.at();
        r.skip(row);
        for (int x = 0; x < w; ++x) {
            u8* p = at(o, x, h > 0 ? o.h - 1 - y : y);
            const char* q = &s[a + static_cast<std::size_t>(x) * bits / 8];
            if (bits == 8) {
                const std::size_t c = 14 + head + static_cast<std::size_t>(static_cast<u8>(*q)) * 4;
                if (static_cast<u8>(*q) >= colors || c + 3 > s.size()) return false;
                q = &s[c];
            }
            for (int i = 0; i < 3; ++i) p[i] = static_cast<u8>(q[2 - i]);
        }
    }
    return true;
}

bool tga(const std::string& s, Image& o) {
    Reader r(s);
    const u8 id = r.get<u8>(), map = r.get<u8>(), kind = r.get<u8>();
    r.skip(9);
    const u16 w = r.get<u16>(), h = r.get<u16>();
    const u8 bits = r.get<u8>(), how = r.get<u8>();
    const bool packed = kind == 10 || kind == 11, grey = kind == 3 || kind == 11;
    if (map || (kind != 2 && kind != 3 && !packed) || (grey ? bits != 8 : bits != 24 && bits != 32) || !start(o, w, h)) return false;
    r.skip(id);
    const int n = bits / 8;
    u8 px[4]{};
    int run = 0;
    bool same = false;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            bool fresh = true;
            if (packed) {
                if (!run) {
                    const u8 c = r.get<u8>();
                    run = (c & 127) + 1;
                    same = c > 127;
                } else fresh = !same;
                --run;
            }
            if (fresh)
                for (int i = 0; i < n; ++i) px[i] = r.get<u8>();
            u8* p = at(o, x, how & 32 ? y : h - 1 - y);
            for (int i = 0; i < 3; ++i) p[i] = grey ? px[0] : px[2 - i];
            if (n == 4) p[3] = px[3];
        }
    return true;
}

bool dds(const std::string& s, Image& o) {
    Reader r(s);
    r.skip(12);
    const u32 h = r.get<u32>(), w = r.get<u32>();
    r.seek(80);
    const u32 flags = r.get<u32>(), four = r.get<u32>(), bits = r.get<u32>();
    u32 mask[4];
    for (u32& m : mask) m = r.get<u32>();
    r.seek(128);
    if (!start(o, w, h)) return false;
    const auto is = [&](const char* c) { return std::memcmp(&four, c, 4) == 0; };
    const int kind = !(flags & 4) ? 0 : is("DXT1") ? 1 : is("DXT3") || is("DXT2") ? 3 : is("DXT5") || is("DXT4") ? 5 : -1;
    if (kind < 0) return false;
    if (!kind) {
        if (bits != 24 && bits != 32) return false;
        for (int y = 0; y < o.h; ++y)
            for (int x = 0; x < o.w; ++x) {
                u32 v = 0;
                for (u32 i = 0; i < bits / 8; ++i) v |= static_cast<u32>(r.get<u8>()) << (8 * i);
                u8* p = at(o, x, y);
                for (int i = 0; i < 4; ++i) {
                    const u32 m = mask[i];
                    if (!m || (i == 3 && !(flags & 1))) continue;
                    p[i] = static_cast<u8>((v & m) >> std::countr_zero(m));
                }
            }
        return true;
    }
    for (int by = 0; by < o.h; by += 4)
        for (int bx = 0; bx < o.w; bx += 4) {
            u8 a[16];
            std::fill(a, a + 16, u8(255));
            if (kind == 3) {
                const u64 v = r.get<u64>();
                for (int i = 0; i < 16; ++i) a[i] = static_cast<u8>((v >> (4 * i) & 15) * 17);
            } else if (kind == 5) {
                const u64 v = r.get<u64>();
                const int a0 = static_cast<int>(v & 255), a1 = static_cast<int>(v >> 8 & 255);
                for (int i = 0; i < 16; ++i) {
                    const int c = static_cast<int>(v >> (16 + 3 * i) & 7);
                    a[i] = static_cast<u8>(c == 0 ? a0 : c == 1 ? a1 : a0 > a1 ? ((8 - c) * a0 + (c - 1) * a1) / 7 : c == 6 ? 0 : c == 7 ? 255 : ((6 - c) * a0 + (c - 1) * a1) / 5);
                }
            }
            const u16 c0 = r.get<u16>(), c1 = r.get<u16>();
            const u32 idx = r.get<u32>();
            int c[4][4];
            for (int k = 0; k < 2; ++k) {
                const u16 v = k ? c1 : c0;
                c[k][0] = (v >> 11) * 255 / 31, c[k][1] = (v >> 5 & 63) * 255 / 63, c[k][2] = (v & 31) * 255 / 31, c[k][3] = 255;
            }
            const bool four_colors = c0 > c1 || kind != 1;
            for (int i = 0; i < 3; ++i) {
                c[2][i] = four_colors ? (2 * c[0][i] + c[1][i]) / 3 : (c[0][i] + c[1][i]) / 2;
                c[3][i] = four_colors ? (c[0][i] + 2 * c[1][i]) / 3 : 0;
            }
            c[2][3] = 255, c[3][3] = four_colors ? 255 : 0;
            for (int i = 0; i < 16; ++i) {
                const int x = bx + i % 4, y = by + i / 4;
                if (x >= o.w || y >= o.h) continue;
                const int* q = c[idx >> (2 * i) & 3];
                u8* p = at(o, x, y);
                for (int k = 0; k < 3; ++k) p[k] = static_cast<u8>(q[k]);
                p[3] = kind == 1 ? static_cast<u8>(q[3]) : a[i];
            }
        }
    return true;
}

u32 big(Reader& r) {
    u32 v = 0;
    for (int i = 0; i < 4; ++i) v = v << 8 | r.get<u8>();
    return v;
}
bool png(const std::string& s, Image& o) {
    Reader r(s);
    r.skip(8);
    std::string z, pal, clear;
    int kind = -1;
    while (r.left() >= 12) {
        const u32 n = big(r);
        const u32 tag = big(r);
        const std::size_t a = r.at();
        r.skip(n);
        r.skip(4);
        if (tag == 0x49484452) { // IHDR
            Reader q(&s[a], n);
            const u32 w = big(q), h = big(q);
            const u8 bits = q.get<u8>();
            kind = q.get<u8>();
            q.skip(2);
            if (bits != 8 || q.get<u8>() || !start(o, w, h)) return false;
        } else if (tag == 0x504c5445) pal = s.substr(a, n);
        else if (tag == 0x74524e53) clear = s.substr(a, n);
        else if (tag == 0x49444154) z.append(s, a, n);
        else if (tag == 0x49454e44) break;
    }
    const std::size_t n = kind == 0 || kind == 3 ? 1 : kind == 2 ? 3 : kind == 4 ? 2 : kind == 6 ? 4 : 0;
    if (!n || o.rgba.empty()) return false;
    const std::size_t row = static_cast<std::size_t>(o.w) * n;
    std::vector<u8> d((row + 1) * static_cast<std::size_t>(o.h));
    mz_ulong len = static_cast<mz_ulong>(d.size());
    if (mz_uncompress(d.data(), &len, reinterpret_cast<const u8*>(z.data()), static_cast<mz_ulong>(z.size())) != MZ_OK || len != d.size()) return false;
    for (int y = 0; y < o.h; ++y) {
        u8* p = &d[(row + 1) * static_cast<std::size_t>(y)];
        const int f = *p++;
        for (std::size_t i = 0; i < row; ++i) {
            const int a = i >= n ? p[i - n] : 0, b = y ? p[static_cast<std::ptrdiff_t>(i) - static_cast<std::ptrdiff_t>(row) - 1] : 0;
            const int c = i >= n && y ? p[static_cast<std::ptrdiff_t>(i) - static_cast<std::ptrdiff_t>(row) - 1 - static_cast<std::ptrdiff_t>(n)] : 0;
            int add = f == 1 ? a : f == 2 ? b : f == 3 ? (a + b) / 2 : 0;
            if (f == 4) {
                const int e = a + b - c, pa = std::abs(e - a), pb = std::abs(e - b), pc = std::abs(e - c);
                add = pa <= pb && pa <= pc ? a : pb <= pc ? b : c;
            }
            p[i] = static_cast<u8>(p[i] + add);
        }
        for (int x = 0; x < o.w; ++x) {
            const u8* q = p + static_cast<std::size_t>(x) * n;
            u8* t = at(o, x, y);
            if (kind == 3) {
                if (static_cast<std::size_t>(*q) * 3 + 3 > pal.size()) return false;
                for (std::size_t i = 0; i < 3; ++i) t[i] = static_cast<u8>(pal[*q * std::size_t(3) + i]);
                if (*q < clear.size()) t[3] = static_cast<u8>(clear[*q]);
            } else {
                for (std::size_t i = 0; i < 3; ++i) t[i] = q[n >= 3 ? i : 0];
                if (n == 2 || n == 4) t[3] = q[n - 1];
            }
        }
    }
    return true;
}

// ---- .jpg, one scan after another (not progressive)
struct Jpeg {
    const std::string& s;
    Reader r;
    struct Codes {
        int most[18]{}, first[17]{}, from[17]{};
        std::vector<u8> val;
    } codes[2][4];
    int quant[4][64]{};
    struct Part {
        int id = 0, h = 1, v = 1, q = 0, dc = 0, ac = 0, last = 0, w = 0, rows = 0;
        std::vector<u8> px;
    };
    std::vector<Part> parts;
    int w = 0, h = 0, every = 0, hm = 1, vm = 1;
    u32 bits = 0;
    int have = 0;
    explicit Jpeg(const std::string& in) : s(in), r(in) {}
    int two() {
        const int a = r.get<u8>();
        return a << 8 | r.get<u8>();
    }
    int bit() {
        if (!have) {
            u8 b = 0;
            if (r.left()) b = r.get<u8>();
            if (b == 0xff) {
                const u8 n = r.left() ? r.get<u8>() : u8(0xd9);
                if (n) { // a marker: what is missing reads as noughts
                    r.seek(r.at() - 2);
                    b = 0;
                }
            }
            bits = b;
            have = 8;
        }
        return static_cast<int>(bits >> --have & 1);
    }
    int take(int n) { // with its sign
        int v = 0;
        for (int i = 0; i < n; ++i) v = v << 1 | bit();
        return n && v < 1 << (n - 1) ? v - (1 << n) + 1 : v;
    }
    int code(const Codes& c) {
        int v = 0;
        for (int l = 1; l <= 16; ++l) {
            v = v << 1 | bit();
            if (c.most[l] && v < c.first[l] + c.most[l] && v >= c.first[l]) return c.val[static_cast<std::size_t>(c.from[l] + v - c.first[l])];
        }
        throw std::runtime_error("jpg");
    }
    void block(Part& p, int bx, int by) {
        static constexpr u8 zig[64] = {0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
        float d[64]{};
        p.last += take(code(codes[0][p.dc]) & 15);
        d[0] = static_cast<float>(p.last * quant[p.q][0]);
        for (int k = 1; k < 64; ++k) {
            const int c = code(codes[1][p.ac]);
            if (!(c & 15)) {
                if (c != 0xf0) break;
                k += 15;
                continue;
            }
            k += c >> 4;
            if (k > 63) throw std::runtime_error("jpg");
            d[zig[k]] = static_cast<float>(take(c & 15) * quant[p.q][k]);
        }
        static const auto wave = [] {
            std::array<std::array<float, 8>, 8> t{};
            for (std::size_t x = 0; x < 8; ++x)
                for (std::size_t u = 0; u < 8; ++u) t[x][u] = static_cast<float>(std::cos((2.0 * static_cast<double>(x) + 1) * static_cast<double>(u) * kPi / 16) * (u ? 0.5 : std::sqrt(0.125)));
            return t;
        }();
        float m[64];
        for (std::size_t y = 0; y < 8; ++y)
            for (std::size_t x = 0; x < 8; ++x) {
                float v = 0;
                for (std::size_t u = 0; u < 8; ++u) v += wave[x][u] * d[y * 8 + u];
                m[y * 8 + x] = v;
            }
        for (std::size_t x = 0; x < 8; ++x)
            for (std::size_t y = 0; y < 8; ++y) {
                float v = 128.5f;
                for (std::size_t u = 0; u < 8; ++u) v += wave[y][u] * m[u * 8 + x];
                p.px[(static_cast<std::size_t>(by) * 8 + y) * static_cast<std::size_t>(p.w) + static_cast<std::size_t>(bx) * 8 + x] = static_cast<u8>(std::clamp(v, 0.f, 255.f));
            }
    }
    bool run(Image& o) {
        r.skip(2);
        for (;;) {
            int m = r.get<u8>();
            if (m != 0xff) continue;
            while (m == 0xff) m = r.get<u8>();
            if (m == 0xd9) break;
            if (m == 0 || m == 1 || (m >= 0xd0 && m <= 0xd8)) continue;
            const int n = two();
            const std::size_t end = r.at() + static_cast<std::size_t>(std::max(n - 2, 0));
            if (m == 0xdb) {
                while (r.at() < end) {
                    const int t = r.get<u8>();
                    for (int& q : quant[t & 3]) q = t >> 4 ? two() : r.get<u8>();
                }
            } else if (m == 0xc4) {
                while (r.at() < end) {
                    const int t = r.get<u8>();
                    Codes& c = codes[t >> 4 & 1][t & 3];
                    c = {};
                    int sum = 0, v = 0;
                    for (int l = 1; l <= 16; ++l) {
                        c.most[l] = r.get<u8>();
                        c.first[l] = v;
                        c.from[l] = sum;
                        v = (v + c.most[l]) << 1;
                        sum += c.most[l];
                    }
                    for (int i = 0; i < sum; ++i) c.val.push_back(r.get<u8>());
                }
            } else if (m == 0xdd) every = two();
            else if (m == 0xc0 || m == 0xc1) {
                if (r.get<u8>() != 8 || !parts.empty()) return false;
                h = two(), w = two();
                parts.resize(r.get<u8>());
                if (!start(o, w, h) || (parts.size() != 1 && parts.size() != 3)) return false;
                for (Part& p : parts) {
                    p.id = r.get<u8>();
                    const int f = r.get<u8>();
                    p.h = f >> 4, p.v = f & 15, p.q = r.get<u8>() & 3;
                    if (p.h < 1 || p.v < 1 || p.h > 4 || p.v > 4) return false;
                    hm = std::max(hm, p.h), vm = std::max(vm, p.v);
                }
                for (Part& p : parts) {
                    p.w = (w + 8 * hm - 1) / (8 * hm) * 8 * p.h;
                    p.rows = (h + 8 * vm - 1) / (8 * vm) * 8 * p.v;
                    p.px.resize(static_cast<std::size_t>(p.w) * static_cast<std::size_t>(p.rows));
                }
            } else if (m == 0xc2 || (m > 0xc2 && m < 0xd0 && m != 0xc8 && m != 0xcc)) return false;
            else if (m == 0xda) {
                if (parts.empty()) return false;
                std::vector<Part*> in;
                for (int k = r.get<u8>(); k > 0; --k) {
                    const int id = r.get<u8>(), t = r.get<u8>();
                    for (Part& p : parts)
                        if (p.id == id) p.dc = t >> 4 & 3, p.ac = t & 3, in.push_back(&p);
                }
                r.seek(end);
                have = 0;
                const bool one = in.size() == 1;
                if (in.empty()) return false;
                const int across = one ? ((w * in[0]->h + hm - 1) / hm + 7) / 8 : (w + 8 * hm - 1) / (8 * hm), down = one ? ((h * in[0]->v + vm - 1) / vm + 7) / 8 : (h + 8 * vm - 1) / (8 * vm);
                for (Part& p : parts) p.last = 0;
                for (int i = 0; i < across * down; ++i) {
                    if (every && i && i % every == 0) {
                        have = 0;
                        while (r.left() >= 2) { // to the next RST
                            if (r.get<u8>() != 0xff) continue;
                            const u8 k = r.get<u8>();
                            if (k >= 0xd0 && k <= 0xd7) break;
                            if (k == 0xd9) return false;
                            r.seek(r.at() - 1);
                        }
                        for (Part& p : parts) p.last = 0;
                    }
                    if (one) block(*in[0], i % across, i / across);
                    else
                        for (Part* p : in)
                            for (int y = 0; y < p->v; ++y)
                                for (int x = 0; x < p->h; ++x) block(*p, i % across * p->h + x, i / across * p->v + y);
                }
                have = 0;
                continue;
            }
            r.seek(end);
        }
        if (parts.empty()) return false;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                float c[3]{};
                for (std::size_t i = 0; i < parts.size(); ++i) {
                    const Part& p = parts[i];
                    c[i] = p.px[static_cast<std::size_t>(y * p.v / vm) * static_cast<std::size_t>(p.w) + static_cast<std::size_t>(x * p.h / hm)];
                }
                u8* q = at(o, x, y);
                const float cb = parts.size() == 3 ? c[1] - 128 : 0, cr = parts.size() == 3 ? c[2] - 128 : 0;
                const float v[3] = {c[0] + 1.402f * cr, c[0] - 0.344136f * cb - 0.714136f * cr, c[0] + 1.772f * cb};
                for (int i = 0; i < 3; ++i) q[i] = static_cast<u8>(std::clamp(v[i] + 0.5f, 0.f, 255.f));
            }
        return true;
    }
};

} // namespace

bool read_image(const std::string& s, Image& o) {
    o = {};
    try {
        if (s.size() < 20) return false;
        if (s.compare(0, 2, "BM") == 0) return bmp(s, o);
        if (s.compare(0, 4, "DDS ") == 0) return dds(s, o);
        if (s.compare(0, 4, "\x89PNG") == 0) return png(s, o);
        if (s.compare(0, 3, "\xff\xd8\xff") == 0) return Jpeg(s).run(o);
        return tga(s, o);
    } catch (const std::exception&) {
        return false;
    }
}

Image fit_image(const Image& in, int most) {
    Image o;
    const auto side = [&](int v) {
        int p = 4;
        while (p * 2 <= most && p * 1.42 < v) p *= 2;
        return p;
    };
    o.w = side(in.w), o.h = side(in.h);
    if (o.w == in.w && o.h == in.h) return in;
    o.rgba.resize(static_cast<std::size_t>(o.w) * static_cast<std::size_t>(o.h) * 4);
    for (int y = 0; y < o.h; ++y)
        for (int x = 0; x < o.w; ++x) { // the mean of what falls in each
            const int x0 = static_cast<int>(static_cast<i64>(x) * in.w / o.w), x1 = std::max(x0 + 1, static_cast<int>(static_cast<i64>(x + 1) * in.w / o.w));
            const int y0 = static_cast<int>(static_cast<i64>(y) * in.h / o.h), y1 = std::max(y0 + 1, static_cast<int>(static_cast<i64>(y + 1) * in.h / o.h));
            u32 sum[4]{}, n = 0;
            for (int b = y0; b < y1; ++b)
                for (int a = x0; a < x1; ++a, ++n)
                    for (std::size_t i = 0; i < 4; ++i) sum[i] += in.rgba[(static_cast<std::size_t>(b) * static_cast<std::size_t>(in.w) + static_cast<std::size_t>(a)) * 4 + i];
            for (std::size_t i = 0; i < 4; ++i) at(o, x, y)[i] = static_cast<u8>(sum[i] / n);
        }
    return o;
}

std::string write_tga(const Image& in, bool alpha) {
    Writer w;
    for (const u8 b : {0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0}) w.put(b);
    w.put(static_cast<u16>(in.w));
    w.put(static_cast<u16>(in.h));
    w.put(static_cast<u8>(alpha ? 32 : 24));
    w.put(static_cast<u8>(alpha ? 0x28 : 0x20));
    for (std::size_t i = 0; i + 3 < in.rgba.size(); i += 4) {
        for (std::size_t c = 3; c-- > 0;) w.put(in.rgba[i + c]);
        if (alpha) w.put(in.rgba[i + 3]);
    }
    return w.out;
}

} // namespace omsi::ets2
