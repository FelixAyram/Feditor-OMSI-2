#include "beamng_convert/common.hpp"

#include "beamng/bng_vfs.hpp"
#include "gfx/dx12/dx12_texture.hpp"
#include "omsi/logger.hpp"
#include "omsi/path_utf8.hpp"
#include "ui/i18n.hpp"

#include "../../third_party/miniz/miniz.h"

#ifdef _MSC_VER
#pragma warning(push, 0)
#endif
#define BCDEC_IMPLEMENTATION
#define BCDEC_STATIC
#include "../../third_party/bcdec/bcdec.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <algorithm>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#undef near // (windows.h)
#undef far
#undef small

namespace omsi::beamng_map {

namespace fs = std::filesystem;
using ui::i18n::tr_lit;

double length(const V3& a) { return std::sqrt(dot(a, a)); }
double flat(const V3& a, const V3& b) { return std::hypot(a.x - b.x, a.y - b.y); }
double heading(const V3& a, const V3& b) { return std::atan2(b.x - a.x, b.y - a.y) * 180.0 / kPi; }
double wrap(double d) {
    d = std::fmod(d + 180.0, 360.0);
    return d < 0 ? d + 180.0 : d - 180.0;
}
std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}
std::string number(double v, int decimals) {
    char b[64];
    if (!std::isfinite(v) || std::fabs(v) > 1e15) v = 0;
    const auto r = std::to_chars(b, b + sizeof(b), v, std::chars_format::fixed, decimals);
    std::string s(b, r.ptr);
    if (decimals > 0) {
        while (s.back() == '0') s.pop_back();
        if (s.back() == '.') s.pop_back();
    }
    return s == "-0" ? "0" : s;
}
bool has_any(const std::string& s, std::initializer_list<const char*> words) {
    return std::any_of(words.begin(), words.end(), [&](const char* w) { return s.find(w) != std::string::npos; });
}
bool made_by_feditor(const fs::path& p) { // (as the Proton Bus side tells them)
    return std::any_of(p.begin(), p.end(), [](const fs::path& c) {
        const auto n = lower(path_utf8(c));
        return n.starts_with("feditor") || n.starts_with("f4_");
    });
}
const char* cannot_write() { return tr_lit("No se pudo escribir en esa carpeta. Fijate si hay espacio en el disco."); }

fs::path find_mods_dir() {
    const auto u = bng::find_beamng_user_folder();
    std::error_code ec;
    return !u.empty() && fs::is_directory(u / "mods", ec) ? u / "mods" : fs::path{};
}

// ---- progress ----
void Report::stage(const std::string& s, float f) {
    check();
    log::info("beamng map: " + s);
    std::lock_guard<std::mutex> lk(pr.mu);
    pr.stage = s;
    pr.frac = f;
}
void Report::note(const std::string& s) {
    log::info("beamng map: " + s);
    std::lock_guard<std::mutex> lk(pr.mu);
    pr.notes.push_back(s);
}
void Report::lost(const std::string& what, const std::string& name, const std::string& why, int n) { counted[{what, why, name}] += n; }
void Report::part(float from, float to, std::size_t i, std::size_t n) {
    if (i % 32 == 0) check();
    pr.frac = from + (to - from) * static_cast<float>(i) / static_cast<float>((std::max)(n, std::size_t(1)));
}
void Report::finish() {
    std::lock_guard<std::mutex> lk(pr.mu);
    for (const auto& [k, n] : counted) {
        log::info("beamng map, not as it was: " + k[0] + " | " + k[2] + " | " + k[1] + " x" + std::to_string(n));
        pr.lost.push_back({k[0], k[2], k[1], n});
    }
    counted.clear();
}

// ---- pictures ----
bool Picture::clear() const {
    for (std::size_t i = 3; i < rgba.size(); i += 4)
        if (rgba[i] < 250) return true;
    return false;
}
Picture plain(int w, int h, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a, int grain) {
    Picture p;
    p.w = w, p.h = h;
    p.rgba.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
    std::uint32_t seed = 12345;
    for (std::size_t i = 0; i < p.rgba.size(); i += 4) {
        seed = seed * 1664525u + 1013904223u;
        const int k = grain > 0 ? static_cast<int>(seed >> 16) % (grain * 2 + 1) - grain : 0;
        const auto c = [&](int v) { return static_cast<std::uint8_t>((std::clamp)(v + k, 0, 255)); };
        p.rgba[i] = c(r), p.rgba[i + 1] = c(g), p.rgba[i + 2] = c(b), p.rgba[i + 3] = a;
    }
    return p;
}
int power_of_two(int n, int most) {
    int k = 4;
    while (k * 3 / 2 < n && k < most) k *= 2;
    return k;
}
namespace {
Picture read_dds(const std::vector<std::uint8_t>& b) {
    Picture p;
    const auto u32 = [&](std::size_t o) {
        std::uint32_t v = 0;
        if (o + 4 <= b.size()) std::memcpy(&v, &b[o], 4);
        return v;
    };
    if (b.size() < 128 || std::memcmp(b.data(), "DDS ", 4) != 0) return p;
    const std::uint32_t h = u32(12), w = u32(16), flags = u32(80), cc = u32(84), bits = u32(88);
    if (!w || !h || w > 16384 || h > 16384) return p;
    const auto code = [](const char* s) { return static_cast<std::uint32_t>(s[0]) | static_cast<std::uint32_t>(s[1]) << 8 | static_cast<std::uint32_t>(s[2]) << 16 | static_cast<std::uint32_t>(s[3]) << 24; };
    std::size_t at = 128;
    int bc = 0;
    std::uint32_t mask[4] = {u32(92), u32(96), u32(100), (flags & 1u) ? u32(104) : 0u};
    std::uint32_t bytes = bits / 8;
    if ((flags & 4u) && cc == code("DX10")) {
        at = 148;
        const std::uint32_t f = u32(128);
        if (f >= 70 && f <= 72) bc = 1;
        else if (f >= 73 && f <= 75) bc = 2;
        else if (f >= 76 && f <= 78) bc = 3;
        else if (f >= 79 && f <= 81) bc = 4;
        else if (f >= 82 && f <= 84) bc = 5;
        else if (f >= 97 && f <= 99) bc = 7;
        else if (f >= 27 && f <= 29) bytes = 4, mask[0] = 0xff, mask[1] = 0xff00, mask[2] = 0xff0000, mask[3] = 0xff000000;
        else if (f == 87 || f == 91 || f == 88 || f == 93) bytes = 4, mask[2] = 0xff, mask[1] = 0xff00, mask[0] = 0xff0000, mask[3] = f == 87 || f == 91 ? 0xff000000 : 0;
        else if (f == 61) bytes = 1, mask[0] = mask[1] = mask[2] = 0xff, mask[3] = 0;
        else return p;
    } else if (flags & 4u) {
        if (cc == code("DXT1")) bc = 1;
        else if (cc == code("DXT2") || cc == code("DXT3")) bc = 2;
        else if (cc == code("DXT4") || cc == code("DXT5")) bc = 3;
        else if (cc == code("ATI1") || cc == code("BC4U")) bc = 4;
        else if (cc == code("ATI2") || cc == code("BC5U")) bc = 5;
        else return p;
    } else if (bytes < 1 || bytes > 4) return p;
    else if (flags & 0x20000u) mask[1] = mask[2] = mask[0]; // grey
    p.w = static_cast<int>(w), p.h = static_cast<int>(h);
    const std::size_t W = w, H = h;
    std::vector<std::uint8_t> px(W * H * 4, 255);
    if (bc) {
        const std::size_t size = bc == 1 || bc == 4 ? 8 : 16, bw = (W + 3) / 4, bh = (H + 3) / 4;
        if (at + bw * bh * size > b.size()) return {};
        for (std::size_t y = 0; y < bh; ++y)
            for (std::size_t x = 0; x < bw; ++x) {
                std::uint8_t o[64];
                std::memset(o, 255, sizeof(o));
                const std::uint8_t* s = &b[at + (y * bw + x) * size];
                if (bc == 1) bcdec_bc1(s, o, 16);
                else if (bc == 2) bcdec_bc2(s, o, 16);
                else if (bc == 3) bcdec_bc3(s, o, 16);
                else if (bc == 7) bcdec_bc7(s, o, 16);
                else {
                    std::uint8_t g[32];
                    if (bc == 4) bcdec_bc4(s, g, 4);
                    else bcdec_bc5(s, g, 8);
                    for (int i = 0; i < 16; ++i) {
                        o[i * 4] = g[bc == 4 ? i : i * 2];
                        o[i * 4 + 1] = bc == 4 ? g[i] : g[i * 2 + 1];
                        o[i * 4 + 2] = bc == 4 ? g[i] : 255;
                    }
                }
                for (std::size_t j = 0; j < 4 && y * 4 + j < H; ++j)
                    for (std::size_t i = 0; i < 4 && x * 4 + i < W; ++i) std::memcpy(&px[((y * 4 + j) * W + x * 4 + i) * 4], &o[(j * 4 + i) * 4], 4);
            }
    } else {
        if (at + W * H * bytes > b.size()) return {};
        const auto take = [](std::uint32_t v, std::uint32_t m) -> std::uint8_t {
            if (!m) return 255;
            int k = 0;
            while (!((m >> k) & 1u)) ++k;
            const std::uint32_t top = m >> k;
            return static_cast<std::uint8_t>((static_cast<std::uint64_t>((v & m) >> k) * 255) / top);
        };
        for (std::size_t i = 0; i < W * H; ++i) {
            std::uint32_t v = 0;
            std::memcpy(&v, &b[at + i * bytes], bytes);
            for (std::size_t c = 0; c < 4; ++c) px[i * 4 + c] = take(v, mask[c]);
        }
    }
    p.rgba = std::move(px);
    return p;
}
} // namespace
Picture read_picture(const fs::path& p) {
    if (lower(path_utf8(p.extension())) == ".dds") {
        std::ifstream f(p, std::ios::binary);
        return read_dds({std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()});
    }
    Picture r;
    if (auto im = gfx::dx12::load_image_cpu_rgba(p); im && im->width) r.w = static_cast<int>(im->width), r.h = static_cast<int>(im->height), r.rgba = std::move(im->rgba);
    return r;
}
Picture read_picture(const std::vector<std::uint8_t>& b, const std::string& name) {
    if (b.size() > 4 && std::memcmp(b.data(), "DDS ", 4) == 0) return read_dds(b);
    static std::atomic<unsigned> no{0};
    std::error_code ec;
    const auto dot = name.find_last_of('.');
    std::string end = dot == std::string::npos ? ".png" : lower(name.substr(dot));
    if (end != ".jpg" && end != ".jpeg" && end != ".tga" && end != ".bmp") end = ".png";
    const fs::path tmp = fs::temp_directory_path(ec) / ("feditor_bng_" + std::to_string(reinterpret_cast<std::uintptr_t>(&no) & 0xffffff) + "_" + std::to_string(std::hash<std::string>{}(name)) + "_" + std::to_string(++no) + end);
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        f.write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
    }
    Picture p = read_picture(tmp);
    fs::remove(tmp, ec);
    return p;
}
Picture scaled(const Picture& p, int w, int h) {
    if (!p.ok() || (p.w == w && p.h == h)) return p;
    Picture o;
    o.w = w, o.h = h;
    o.rgba.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
    const double sx = static_cast<double>(p.w) / w, sy = static_cast<double>(p.h) / h;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) { // smaller: what each pixel covers, evened out; bigger: between the four around
            double c[4] = {0, 0, 0, 0}, all = 0;
            const int nx = (std::clamp)(static_cast<int>(std::ceil(sx)), 1, 8), ny = (std::clamp)(static_cast<int>(std::ceil(sy)), 1, 8);
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) {
                    const double fx = (x + (i + 0.5) / nx) * sx - 0.5, fy = (y + (j + 0.5) / ny) * sy - 0.5;
                    const int u = static_cast<int>(std::floor(fx)), v = static_cast<int>(std::floor(fy));
                    const double a = fx - u, b = fy - v;
                    for (int q = 0; q < 4; ++q) {
                        const double k = (q & 1 ? a : 1 - a) * (q & 2 ? b : 1 - b);
                        if (k <= 0) continue;
                        const int X = ((u + (q & 1)) % p.w + p.w) % p.w, Y = ((v + (q >> 1)) % p.h + p.h) % p.h; // (they repeat)
                        const auto* s = &p.rgba[(static_cast<std::size_t>(Y) * static_cast<std::size_t>(p.w) + static_cast<std::size_t>(X)) * 4];
                        for (int e = 0; e < 4; ++e) c[e] += k * s[e];
                        all += k;
                    }
                }
            for (std::size_t e = 0; e < 4; ++e) o.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4 + e] = static_cast<std::uint8_t>((std::clamp)(c[e] / all + 0.5, 0.0, 255.0));
        }
    return o;
}
std::vector<std::uint8_t> png_bytes(const Picture& p) {
    std::size_t n = 0;
    const bool a = p.clear();
    std::vector<std::uint8_t> rgb;
    if (!a) {
        rgb.resize(p.rgba.size() / 4 * 3);
        for (std::size_t i = 0, j = 0; i < p.rgba.size(); i += 4, j += 3) std::memcpy(&rgb[j], &p.rgba[i], 3);
    }
    void* m = tdefl_write_image_to_png_file_in_memory_ex(a ? p.rgba.data() : rgb.data(), p.w, p.h, a ? 4 : 3, &n, 6, MZ_FALSE);
    std::vector<std::uint8_t> o;
    if (m) o.assign(static_cast<std::uint8_t*>(m), static_cast<std::uint8_t*>(m) + n);
    mz_free(m);
    return o;
}

namespace {
void put_header(std::vector<std::uint8_t>& o, std::uint32_t w, std::uint32_t h, std::uint32_t mips, const char* cc, std::uint32_t size) {
    std::uint32_t d[32] = {};
    std::memcpy(&d[0], "DDS ", 4);
    d[1] = 124, d[3] = h, d[4] = w, d[5] = size, d[19] = 32;
    d[2] = 0x1007u | (cc ? 0x80000u : 0x8u) | (mips > 1 ? 0x20000u : 0u);
    d[7] = mips;
    if (cc) d[20] = 4, std::memcpy(&d[21], cc, 4);
    else d[20] = 2, d[22] = 8, d[26] = 0xff; // alpha alone
    d[27] = 0x1000u | (mips > 1 ? 0x400008u : 0u);
    const auto* b = reinterpret_cast<const std::uint8_t*>(d);
    o.insert(o.end(), b, b + 128);
}
// A block's colours on the line between its two ends farthest apart along its main direction.
void put_colours(std::vector<std::uint8_t>& o, const std::uint8_t* px) {
    double mean[3] = {0, 0, 0}, cov[6] = {};
    for (int i = 0; i < 16; ++i)
        for (int c = 0; c < 3; ++c) mean[c] += px[i * 4 + c] / 16.0;
    for (int i = 0; i < 16; ++i) {
        const double r = px[i * 4] - mean[0], g = px[i * 4 + 1] - mean[1], b = px[i * 4 + 2] - mean[2];
        cov[0] += r * r, cov[1] += r * g, cov[2] += r * b, cov[3] += g * g, cov[4] += g * b, cov[5] += b * b;
    }
    double ax[3] = {0.6, 0.7, 0.4};
    for (int k = 0; k < 4; ++k) {
        const double v[3] = {cov[0] * ax[0] + cov[1] * ax[1] + cov[2] * ax[2], cov[1] * ax[0] + cov[3] * ax[1] + cov[4] * ax[2], cov[2] * ax[0] + cov[4] * ax[1] + cov[5] * ax[2]};
        const double l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
        if (l < 1e-6) break;
        for (int c = 0; c < 3; ++c) ax[c] = v[c] / l;
    }
    double lo = 1e9, hi = -1e9;
    for (int i = 0; i < 16; ++i) {
        const double d = (px[i * 4] - mean[0]) * ax[0] + (px[i * 4 + 1] - mean[1]) * ax[1] + (px[i * 4 + 2] - mean[2]) * ax[2];
        lo = (std::min)(lo, d), hi = (std::max)(hi, d);
    }
    const auto pack = [&](double d) {
        const auto q = [&](int c, int top) { return static_cast<unsigned>((std::clamp)((mean[c] + ax[c] * d) / 255.0 * top + 0.5, 0.0, static_cast<double>(top))); };
        return static_cast<std::uint16_t>(q(0, 31) << 11 | q(1, 63) << 5 | q(2, 31));
    };
    std::uint16_t a = pack(hi), b = pack(lo);
    if (a < b) std::swap(a, b);
    std::uint32_t idx = 0;
    if (a != b) {
        int pal[4][3];
        const auto open = [](std::uint16_t v, int* c) { c[0] = (v >> 11) * 255 / 31, c[1] = (v >> 5 & 63) * 255 / 63, c[2] = (v & 31) * 255 / 31; };
        open(a, pal[0]), open(b, pal[1]);
        for (int c = 0; c < 3; ++c) pal[2][c] = (2 * pal[0][c] + pal[1][c]) / 3, pal[3][c] = (pal[0][c] + 2 * pal[1][c]) / 3;
        for (int i = 15; i >= 0; --i) {
            int best = INT32_MAX;
            std::uint32_t k = 0;
            for (std::uint32_t q = 0; q < 4; ++q) {
                int e = 0;
                for (int c = 0; c < 3; ++c) e += (pal[q][c] - px[i * 4 + c]) * (pal[q][c] - px[i * 4 + c]);
                if (e < best) best = e, k = q;
            }
            idx = idx << 2 | k;
        }
    }
    for (const std::uint16_t v : {a, b}) o.push_back(static_cast<std::uint8_t>(v)), o.push_back(static_cast<std::uint8_t>(v >> 8));
    for (int i = 0; i < 4; ++i) o.push_back(static_cast<std::uint8_t>(idx >> (i * 8)));
}
void put_alpha(std::vector<std::uint8_t>& o, const std::uint8_t* px) {
    std::uint8_t lo = 255, hi = 0;
    for (int i = 0; i < 16; ++i) lo = (std::min)(lo, px[i * 4 + 3]), hi = (std::max)(hi, px[i * 4 + 3]);
    o.push_back(hi), o.push_back(lo);
    std::uint64_t idx = 0;
    if (hi > lo)
        for (int i = 15; i >= 0; --i) {
            const int k = ((hi - px[i * 4 + 3]) * 7 + (hi - lo) / 2) / (hi - lo); // 0 the first end, 7 the other
            idx = idx << 3 | static_cast<std::uint64_t>(k == 0 ? 0 : k == 7 ? 1 : k + 1);
        }
    for (int i = 0; i < 6; ++i) o.push_back(static_cast<std::uint8_t>(idx >> (i * 8)));
}
bool save(const fs::path& p, const std::vector<std::uint8_t>& o) {
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(o.data()), static_cast<std::streamsize>(o.size()));
    f.close();
    return static_cast<bool>(f);
}
} // namespace

Picture drawn_tree(bool fir) {
    Picture p = plain(256, 256, 60, 84, 40, 0);
    std::uint32_t seed = 7;
    const auto rnd = [&] { return seed = seed * 1664525u + 1013904223u, static_cast<double>(seed >> 8) / 16777216.0; };
    const auto blob = [&](double cx, double cy, double r, int k) {
        for (int y = static_cast<int>(cy - r); y <= cy + r; ++y)
            for (int x = static_cast<int>(cx - r); x <= cx + r; ++x) {
                if (x < 0 || y < 0 || x > 255 || y > 255 || std::hypot(x - cx, y - cy) > r) continue;
                auto* q = &p.rgba[(static_cast<std::size_t>(y) * 256 + static_cast<std::size_t>(x)) * 4];
                q[0] = static_cast<std::uint8_t>(52 + k), q[1] = static_cast<std::uint8_t>(78 + k), q[2] = static_cast<std::uint8_t>(34 + k / 2), q[3] = 255;
            }
    };
    for (int y = 120; y < 256; ++y)
        for (int x = 122; x < 134; ++x) {
            auto* q = &p.rgba[(static_cast<std::size_t>(y) * 256 + static_cast<std::size_t>(x)) * 4];
            q[0] = 84, q[1] = 66, q[2] = 48, q[3] = 255;
        }
    for (int i = 0; i < 900; ++i) {
        double x = 0, y = 0;
        if (fir) y = 8 + rnd() * 215, x = 128 + (rnd() - 0.5) * (y - 4) * 0.9;
        else {
            const double a = rnd() * 2 * kPi, r = std::sqrt(rnd());
            x = 128 + std::cos(a) * r * 112, y = 96 + std::sin(a) * r * 88;
        }
        blob(x, y, 4 + rnd() * 6, static_cast<int>(rnd() * 40) + static_cast<int>((1 - y / 256) * 20));
    }
    return p;
}
bool write_dds(const fs::path& p, const Picture& pic) {
    if (!pic.ok()) return false;
    const bool a = pic.clear();
    Picture m = scaled(pic, power_of_two(pic.w, 2048), power_of_two(pic.h, 2048));
    std::uint32_t mips = 1;
    for (int k = (std::max)(m.w, m.h); k > 1; k /= 2) ++mips;
    std::vector<std::uint8_t> o;
    put_header(o, static_cast<std::uint32_t>(m.w), static_cast<std::uint32_t>(m.h), mips, a ? "DXT5" : "DXT1",
               static_cast<std::uint32_t>(m.w / 4) * static_cast<std::uint32_t>(m.h / 4) * (a ? 16u : 8u));
    for (std::uint32_t k = 0; k < mips; ++k) {
        for (int y = 0; y < m.h; y += 4)
            for (int x = 0; x < m.w; x += 4) {
                std::uint8_t px[64];
                for (int j = 0; j < 4; ++j)
                    for (int i = 0; i < 4; ++i)
                        std::memcpy(&px[(j * 4 + i) * 4], &m.rgba[(static_cast<std::size_t>((std::min)(y + j, m.h - 1)) * static_cast<std::size_t>(m.w) + static_cast<std::size_t>((std::min)(x + i, m.w - 1))) * 4], 4);
                if (a) put_alpha(o, px);
                put_colours(o, px);
            }
        m = scaled(m, (std::max)(1, m.w / 2), (std::max)(1, m.h / 2));
    }
    return save(p, o);
}
bool write_mask(const fs::path& p, int side, const std::vector<std::uint8_t>& a8) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::vector<std::uint8_t> o;
    put_header(o, static_cast<std::uint32_t>(side), static_cast<std::uint32_t>(side), 1, nullptr, static_cast<std::uint32_t>(side));
    o.insert(o.end(), a8.begin(), a8.end());
    return save(p, o);
}

// ---- models ----
std::string dae_text(const std::string& name, const std::vector<Part>& parts) {
    // The names say what each thing is: base00 > start01 > a mesh with the size on the screen from which it is drawn.
    std::string o;
    std::size_t room = 4096;
    for (const auto& p : parts) room += p.v.size() * 90 + p.t.size() * 24;
    o.reserve(room);
    const auto num = [&](double v, int d) { o += number(v, d), o += ' '; };
    o += "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<COLLADA xmlns=\"http://www.collada.org/2005/11/COLLADASchema\" version=\"1.4.1\">\n"
         "<asset><contributor><authoring_tool>Feditor</authoring_tool></contributor><created>2026-01-01T00:00:00</created><modified>2026-01-01T00:00:00</modified>"
         "<unit name=\"meter\" meter=\"1\"/><up_axis>Z_UP</up_axis></asset>\n<library_effects>\n";
    std::vector<std::string> mats;
    for (const auto& p : parts)
        if (std::find(mats.begin(), mats.end(), p.material) == mats.end()) mats.push_back(p.material);
    for (const auto& m : mats)
        o += "<effect id=\"" + m + "-effect\"><profile_COMMON><technique sid=\"common\"><lambert><diffuse><color>0.8 0.8 0.8 1</color></diffuse></lambert></technique></profile_COMMON></effect>\n";
    o += "</library_effects>\n<library_materials>\n";
    for (const auto& m : mats) o += "<material id=\"" + m + "-material\" name=\"" + m + "\"><instance_effect url=\"#" + m + "-effect\"/></material>\n";
    o += "</library_materials>\n<library_geometries>\n";
    std::string nodes;
    // (no mesh over 60 000 corners: the game numbers them with 16 bits)
    constexpr std::size_t kMost = 60000;
    int no = 0;
    for (const auto& whole : parts) {
        std::size_t from = 0;
        while (from < whole.t.size()) {
            std::vector<std::uint32_t> used;
            std::vector<std::int32_t> at(whole.v.size(), -1);
            std::size_t to = from;
            for (; to < whole.t.size() && used.size() + 3 <= kMost; ++to)
                for (const auto i : whole.t[to])
                    if (at[i] < 0) at[i] = static_cast<std::int32_t>(used.size()), used.push_back(i);
            const std::string id = name + "_" + std::to_string(++no);
            const std::string n = std::to_string(used.size());
            o += "<geometry id=\"" + id + "-mesh\" name=\"" + id + "\"><mesh>\n<source id=\"" + id + "-p\"><float_array id=\"" + id + "-pa\" count=\"" + std::to_string(used.size() * 3) + "\">";
            for (const auto i : used)
                for (const float c : whole.v[i]) num(c, 4);
            o += "</float_array><technique_common><accessor source=\"#" + id + "-pa\" count=\"" + n + "\" stride=\"3\"><param name=\"X\" type=\"float\"/><param name=\"Y\" type=\"float\"/><param name=\"Z\" type=\"float\"/></accessor></technique_common></source>\n<source id=\"" +
                 id + "-n\"><float_array id=\"" + id + "-na\" count=\"" + std::to_string(used.size() * 3) + "\">";
            for (const auto i : used)
                for (const float c : whole.n[i]) num(c, 3);
            o += "</float_array><technique_common><accessor source=\"#" + id + "-na\" count=\"" + n + "\" stride=\"3\"><param name=\"X\" type=\"float\"/><param name=\"Y\" type=\"float\"/><param name=\"Z\" type=\"float\"/></accessor></technique_common></source>\n<source id=\"" +
                 id + "-t\"><float_array id=\"" + id + "-ta\" count=\"" + std::to_string(used.size() * 2) + "\">";
            for (const auto i : used) num(whole.uv[i][0], 5), num(1.0 - whole.uv[i][1], 5); // (COLLADA counts v upwards)
            o += "</float_array><technique_common><accessor source=\"#" + id + "-ta\" count=\"" + n + "\" stride=\"2\"><param name=\"S\" type=\"float\"/><param name=\"T\" type=\"float\"/></accessor></technique_common></source>\n<vertices id=\"" +
                 id + "-v\"><input semantic=\"POSITION\" source=\"#" + id + "-p\"/></vertices>\n<triangles material=\"" + whole.material + "-material\" count=\"" + std::to_string(to - from) +
                 "\"><input semantic=\"VERTEX\" source=\"#" + id + "-v\" offset=\"0\"/><input semantic=\"NORMAL\" source=\"#" + id + "-n\" offset=\"0\"/><input semantic=\"TEXCOORD\" source=\"#" + id + "-t\" offset=\"0\" set=\"0\"/><p>";
            for (std::size_t k = from; k < to; ++k)
                for (const auto i : whole.t[k]) o += std::to_string(at[i]), o += ' ';
            o += "</p></triangles></mesh></geometry>\n";
            nodes += "<node id=\"" + id + "_a200\" name=\"" + id + "_a200\" type=\"NODE\"><instance_geometry url=\"#" + id + "-mesh\"><bind_material><technique_common><instance_material symbol=\"" + whole.material +
                     "-material\" target=\"#" + whole.material + "-material\"><bind_vertex_input semantic=\"UVMap\" input_semantic=\"TEXCOORD\" input_set=\"0\"/></instance_material></technique_common></bind_material></instance_geometry></node>\n";
            from = to;
        }
    }
    o += "</library_geometries>\n<library_visual_scenes><visual_scene id=\"Scene\" name=\"Scene\">\n<node id=\"base00\" name=\"base00\" type=\"NODE\"><node id=\"start01\" name=\"start01\" type=\"NODE\">\n" + nodes +
         "</node></node>\n</visual_scene></library_visual_scenes>\n<scene><instance_visual_scene url=\"#Scene\"/></scene>\n</COLLADA>\n";
    return o;
}

// ---- the .zip ----
struct Zip::Impl {
    fs::path to;
    FILE* f = nullptr;
    mz_zip_archive z{};
    bool done = false;
};
Zip::Zip(const fs::path& to) : d_(std::make_unique<Impl>()) {
    d_->to = to;
#ifdef _WIN32
    d_->f = _wfopen(to.c_str(), L"wb");
#else
    d_->f = std::fopen(to.c_str(), "wb");
#endif
    if (!d_->f || !mz_zip_writer_init_cfile(&d_->z, d_->f, 0)) {
        if (d_->f) std::fclose(d_->f);
        throw std::runtime_error(cannot_write());
    }
}
Zip::~Zip() {
    if (d_->done) return;
    mz_zip_writer_end(&d_->z);
    std::fclose(d_->f);
    std::error_code ec;
    fs::remove(d_->to, ec);
}
void Zip::add(const std::string& name, const void* data, std::size_t size, bool pack) {
    if (!mz_zip_writer_add_mem(&d_->z, name.c_str(), size ? data : "", size, pack ? 6u : 0u)) throw std::runtime_error(cannot_write());
}
void Zip::finish() {
    if (!mz_zip_writer_finalize_archive(&d_->z)) throw std::runtime_error(cannot_write());
    mz_zip_writer_end(&d_->z);
    d_->done = true;
    if (std::fclose(d_->f) != 0) {
        std::error_code ec;
        fs::remove(d_->to, ec);
        throw std::runtime_error(cannot_write());
    }
}

// ---- lines ----
std::vector<Node> read_nodes(const bng::JsonValue& nodes, bool mesh_road) {
    std::vector<Node> o;
    for (const auto& n : nodes.items()) {
        if (!n.is_array() || n.size() < 3) continue;
        Node r;
        r.p = {n[0].as_number(), n[1].as_number(), n[2].as_number()};
        r.w = n.size() > 3 ? n[3].as_number(1) : 1;
        if (mesh_road) {
            r.depth = n.size() > 4 ? n[4].as_number(1) : 1;
            if (n.size() > 7) r.up = {n[5].as_number(), n[6].as_number(), n[7].as_number()};
            if (length(r.up) < 0.1 || r.up.z < 0.05) r.up = {0, 0, 1};
        }
        if (!std::isfinite(r.p.x + r.p.y + r.p.z + r.w)) continue;
        if (!o.empty() && flat(o.back().p, r.p) < 0.05) continue;
        o.push_back(r);
    }
    return o;
}
std::vector<Node> bend(const std::vector<Node>& in, bool loop, double step) { // (as bng_roads' sample_spline)
    std::vector<Node> o;
    const long n = static_cast<long>(in.size());
    if (n < 2) return o;
    const auto P = [&](long i) -> const Node& { return in[static_cast<std::size_t>(loop ? ((i % n) + n) % n : (std::clamp)(i, 0L, n - 1))]; };
    for (long s = 0; s < (loop ? n : n - 1); ++s) {
        const Node &a = P(s - 1), &b = P(s), &c = P(s + 1), &d = P(s + 2);
        const int k = (std::max)(1, static_cast<int>(std::ceil(flat(b.p, c.p) / step)));
        for (int i = s ? 1 : 0; i <= k; ++i) {
            const double t = static_cast<double>(i) / k;
            const auto cr = [&](double p, double q, double r, double e) { return 0.5 * (2 * q + (r - p) * t + (2 * p - 5 * q + 4 * r - e) * t * t + (3 * q - p - 3 * r + e) * t * t * t); };
            Node q;
            q.p = {cr(a.p.x, b.p.x, c.p.x, d.p.x), cr(a.p.y, b.p.y, c.p.y, d.p.y), cr(a.p.z, b.p.z, c.p.z, d.p.z)};
            q.w = b.w + (c.w - b.w) * t, q.depth = b.depth + (c.depth - b.depth) * t, q.up = b.up * (1 - t) + c.up * t;
            if (!o.empty() && flat(o.back().p, q.p) < 0.01) continue;
            o.push_back(q);
        }
    }
    return o;
}

namespace {
bool arc_to(const V3& a, double h, const V3& b, Arc& o) {
    const double c = flat(a, b);
    if (c < 1e-4) return false;
    const double half = wrap(heading(a, b) - h);
    if (std::fabs(half) > 89) return false;
    o.a = a, o.h = h;
    if (std::fabs(half) < 0.01) return o.h = heading(a, b), o.l = c, o.r = 0, true;
    o.r = c / (2 * std::sin(half * kPi / 180));
    o.l = o.r * 2 * half * kPi / 180;
    if (std::fabs(o.r) > 20000) o.r = 0, o.l = c, o.h = heading(a, b);
    return true;
}
double off_arc(const Arc& a, const V3& p) {
    const double k = a.h * kPi / 180, dx = p.x - a.a.x, dy = p.y - a.a.y;
    const double along = dx * std::sin(k) + dy * std::cos(k), side = dx * std::cos(k) - dy * std::sin(k);
    if (a.r == 0) return std::fabs(side);
    return std::fabs(std::hypot(along, side - a.r) - std::fabs(a.r));
}
} // namespace
std::vector<Arc> fit_arcs(const std::vector<V3>& p, double off, double longest) {
    std::vector<Arc> o;
    const std::size_t n = p.size();
    if (n < 2) return o;
    std::vector<double> s(n, 0), h(n, 0);
    for (std::size_t i = 1; i < n; ++i) s[i] = s[i - 1] + flat(p[i - 1], p[i]);
    for (std::size_t i = 0; i < n; ++i) {
        if (i == 0 || i + 1 == n) {
            h[i] = heading(p[i ? i - 1 : 0], p[i ? i : 1]);
            continue;
        }
        // (the circle through this one and its two neighbours)
        const double a = heading(p[i - 1], p[i]), b = heading(p[i], p[i + 1]), la = s[i] - s[i - 1], lb = s[i + 1] - s[i];
        h[i] = a + wrap(b - a) * la / (std::max)(la + lb, 1e-9);
    }
    if (n > 2) h[0] = heading(p[0], p[1]) - wrap(h[1] - heading(p[0], p[1])), h[n - 1] = heading(p[n - 2], p[n - 1]) + wrap(heading(p[n - 2], p[n - 1]) - h[n - 2]);
    const auto two = [&](std::size_t i, std::size_t j, Arc& a, Arc& b, int& count) { // two arcs, each end the line's way
        const double hi = h[i] * kPi / 180, hj = h[j] * kPi / 180;
        const double tx1 = std::sin(hi), ty1 = std::cos(hi), tx2 = std::sin(hj), ty2 = std::cos(hj), vx = p[j].x - p[i].x, vy = p[j].y - p[i].y;
        const double vt = vx * (tx1 + tx2) + vy * (ty1 + ty2), vv = vx * vx + vy * vy, q = 2 * (1 - tx1 * tx2 - ty1 * ty2);
        if (Arc one; arc_to(p[i], h[i], p[j], one) && std::fabs(wrap(one.h + (one.r == 0 ? 0 : one.l / one.r * 180 / kPi) - h[j])) < 0.05 && std::fabs(wrap(one.h - h[i])) < 0.05) return a = one, count = 1, true;
        double d = 0;
        if (q < 1e-9) {
            if (vt <= 1e-9) return false;
            d = vv / (2 * vt);
        } else d = (-vt + std::sqrt(vt * vt + q * vv)) / q;
        if (!(d > 0) || d > 1e5) return false;
        const V3 m{(p[i].x + p[j].x + d * (tx1 - tx2)) / 2, (p[i].y + p[j].y + d * (ty1 - ty2)) / 2, 0};
        if (!arc_to(p[i], h[i], m, a)) return false;
        count = 2;
        return arc_to(m, a.h + (a.r == 0 ? 0 : a.l / a.r * 180 / kPi), p[j], b);
    };
    for (std::size_t i = 0; i + 1 < n;) {
        Arc best[2];
        int count = 0;
        std::size_t end = i + 1;
        for (std::size_t j = i + 1; j < n && s[j] - s[i] <= longest * 2; ++j) {
            Arc a, b;
            int c = 0;
            if (!two(i, j, a, b, c)) {
                if (j > i + 4) break;
                continue;
            }
            if ((c == 1 && a.l > longest) || (c == 2 && (std::max)(a.l, b.l) > longest)) {
                if (j > i + 1) break;
            }
            double worst = 0;
            for (std::size_t k = i + 1; k < j; ++k) {
                const double f = (s[k] - s[i]) / (s[j] - s[i]), cut = c == 1 ? 1 : a.l / (a.l + b.l);
                worst = (std::max)(worst, f <= cut ? off_arc(a, p[k]) : off_arc(b, p[k]));
            }
            if (worst > off) break;
            best[0] = a, best[1] = b, count = c, end = j;
        }
        if (!count) best[0] = {p[i], heading(p[i], p[end]), flat(p[i], p[end]), 0, 0, 0}, count = 1; // (a corner)
        const double all = count == 1 ? best[0].l : best[0].l + best[1].l;
        best[0].s0 = s[i], best[0].s1 = s[i] + (s[end] - s[i]) * best[0].l / all;
        best[1].s0 = best[0].s1, best[1].s1 = s[end];
        for (int k = 0; k < count; ++k)
            if (best[k].l > 0.01) o.push_back(best[k]);
        i = end;
    }
    return o;
}

} // namespace omsi::beamng_map
