#pragma once
// What both bus conversions share: texts as either game reads them, and pictures.
#include "gfx/dx12/dx12_texture.hpp"
#include "omsi/path_utf8.hpp"
#include "proton/files.hpp"
#include "routegen/art.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace omsi::proton::busfiles {

namespace fs = std::filesystem;
constexpr double kPi = 3.14159265358979323846;

inline std::string num(double v) { // without a tail of zeros
    if (!std::isfinite(v) || std::fabs(v) < 5e-6) return "0";
    char b[40];
    std::snprintf(b, sizeof(b), "%.5f", v);
    std::string s = b;
    while (s.back() == '0') s.pop_back();
    if (s.back() == '.') s.pop_back();
    return s;
}
inline double real(const std::string& s, double other = 0) { // (a comma counts as the point; what is no number: `other`)
    std::string t = s;
    std::replace(t.begin(), t.end(), ',', '.');
    char* e = nullptr;
    const double v = std::strtod(t.c_str(), &e);
    return e == t.c_str() || !std::isfinite(v) ? other : v;
}
inline bool has(const std::string& s, std::string_view w) { return s.find(w) != std::string::npos; }

inline fs::path named(const std::string& s) { // a name out of its texts, which are in UTF-8 or in the code page 1252
    std::string t = s;
    std::replace(t.begin(), t.end(), '\\', '/');
    const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, t.data(), static_cast<int>(t.size()), nullptr, 0);
    const UINT cp = n > 0 || t.empty() ? CP_UTF8 : 1252;
    std::wstring w(static_cast<std::size_t>((std::max)(0, MultiByteToWideChar(cp, 0, t.data(), static_cast<int>(t.size()), nullptr, 0))), L'\0');
    if (!w.empty()) MultiByteToWideChar(cp, 0, t.data(), static_cast<int>(t.size()), w.data(), static_cast<int>(w.size()));
    return fs::path(w);
}
inline std::string last_part(const std::string& s) { // a path's file name, whatever page its letters are in
    const auto at = s.find_last_of("\\/");
    return at == std::string::npos ? s : s.substr(at + 1);
}

// An OMSI block: [key] and its lines.
inline void line_of(std::string& o, double v) { o += num(v) + "\n"; }
inline void line_of(std::string& o, int v) { o += std::to_string(v) + "\n"; }
inline void line_of(std::string& o, const std::string& v) { o += v + "\n"; }
inline void line_of(std::string& o, const char* v) { o += std::string(v) + "\n"; }
template <class... A> std::string block(const char* key, const A&... a) {
    std::string o = "[" + std::string(key) + "]\n";
    (line_of(o, a), ...);
    return o + "\n";
}

// Plain text with the line ends Windows wants; both games read the code page 1252, and all we write is ASCII.
inline bool write_text(const fs::path& p, const std::string& s) {
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    std::string t;
    t.reserve(s.size() + s.size() / 12);
    for (const char c : s) {
        if (c == '\n') t += '\r';
        t += c;
    }
    o.write(t.data(), static_cast<std::streamsize>(t.size()));
    return static_cast<bool>(o);
}

struct Rgba {
    int w = 0, h = 0;
    std::vector<std::uint8_t> px;
    [[nodiscard]] bool ok() const { return w > 0 && h > 0; }
};
inline Rgba load_rgba(const fs::path& p) {
    Rgba r;
    if (auto im = gfx::dx12::load_image_cpu_rgba(p); im && im->width && im->height) r.w = static_cast<int>(im->width), r.h = static_cast<int>(im->height), r.px = std::move(im->rgba);
    return r;
}
inline Rgba sized(const Rgba& im, int w, int h) { // between its pixels; halved first while it is much bigger
    Rgba s = im;
    while (s.w >= w * 2 && s.h >= h * 2) {
        Rgba n;
        n.w = s.w / 2, n.h = s.h / 2;
        n.px.resize(static_cast<std::size_t>(n.w) * static_cast<std::size_t>(n.h) * 4);
        for (int y = 0; y < n.h; ++y)
            for (int x = 0; x < n.w; ++x)
                for (std::size_t c = 0; c < 4; ++c) {
                    int k = 2;
                    for (int q = 0; q < 4; ++q) k += s.px[(static_cast<std::size_t>(y * 2 + q / 2) * static_cast<std::size_t>(s.w) + static_cast<std::size_t>(x * 2 + q % 2)) * 4 + c];
                    n.px[(static_cast<std::size_t>(y) * static_cast<std::size_t>(n.w) + static_cast<std::size_t>(x)) * 4 + c] = static_cast<std::uint8_t>(k / 4);
                }
        s = std::move(n);
    }
    if (s.w == w && s.h == h) return s;
    Rgba o;
    o.w = w, o.h = h;
    o.px.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const double fx = (std::clamp)((x + 0.5) * s.w / w - 0.5, 0.0, s.w - 1.0), fy = (std::clamp)((y + 0.5) * s.h / h - 0.5, 0.0, s.h - 1.0);
            const int u = static_cast<int>(fx), v = static_cast<int>(fy), u1 = (std::min)(u + 1, s.w - 1), v1 = (std::min)(v + 1, s.h - 1);
            for (std::size_t c = 0; c < 4; ++c) {
                const auto q = [&](int X, int Y) { return static_cast<double>(s.px[(static_cast<std::size_t>(Y) * static_cast<std::size_t>(s.w) + static_cast<std::size_t>(X)) * 4 + c]); };
                o.px[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4 + c] =
                    static_cast<std::uint8_t>((q(u, v) * (1 - fx + u) + q(u1, v) * (fx - u)) * (1 - fy + v) + (q(u, v1) * (1 - fx + u) + q(u1, v1) * (fx - u)) * (fy - v) + 0.5);
            }
        }
    return o;
}
inline int power_of_two(int n, int most) {
    int k = 4;
    while (k * 3 / 2 < n && k < most) k *= 2;
    return k;
}
inline bool see_through(const Rgba& im) {
    for (std::size_t i = 3; i < im.px.size(); i += 4)
        if (im.px[i] < 250) return true;
    return false;
}

// A .dds with its mipmaps: DXT1, or DXT5 where it has to be seen through. Its sides become powers of two.
inline bool save_dds(const fs::path& p, const Rgba& from, bool alpha, int most = 2048) {
    if (!from.ok()) return false;
    const Rgba im = sized(from, power_of_two(from.w, most), power_of_two(from.h, most));
    routegen::Image o;
    o.w = im.w, o.h = im.h;
    o.bgr.reserve(im.px.size() / 4 * 3);
    for (std::size_t i = 0; i + 3 < im.px.size(); i += 4) o.bgr.push_back(im.px[i + 2]), o.bgr.push_back(im.px[i + 1]), o.bgr.push_back(im.px[i]);
    std::error_code ec;
    fs::create_directories(p.parent_path(), ec);
    if (!routegen::save_dds(p, o)) return false;
    if (!alpha) return true;
    // the colours are the DXT1's blocks; each gets its eight bytes of alpha before it
    std::vector<std::uint8_t> d;
    {
        std::ifstream in(p, std::ios::binary);
        d.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    if (d.size() < 128) return false;
    std::vector<std::uint8_t> out(d.begin(), d.begin() + 128);
    out[84 + 3] = '5';
    const std::uint32_t top = static_cast<std::uint32_t>(im.w / 4) * static_cast<std::uint32_t>(im.h / 4) * 16;
    for (std::size_t i = 0; i < 4; ++i) out[20 + i] = static_cast<std::uint8_t>(top >> (8 * i));
    std::vector<std::uint8_t> a;
    a.reserve(im.px.size() / 4);
    for (std::size_t i = 3; i < im.px.size(); i += 4) a.push_back(im.px[i]);
    std::size_t at = 128;
    for (int w = im.w, h = im.h;;) {
        for (int by = 0; by < (std::max)(1, h / 4); ++by)
            for (int bx = 0; bx < (std::max)(1, w / 4); ++bx) {
                if (at + 8 > d.size()) return false;
                int v[16], lo = 255, hi = 0;
                for (int i = 0; i < 16; ++i) {
                    v[i] = a[static_cast<std::size_t>((std::min)(by * 4 + i / 4, h - 1)) * static_cast<std::size_t>(w) + static_cast<std::size_t>((std::min)(bx * 4 + i % 4, w - 1))];
                    lo = (std::min)(lo, v[i]), hi = (std::max)(hi, v[i]);
                }
                std::uint64_t bits = 0;
                if (hi > lo)
                    for (int i = 0; i < 16; ++i) { // (eight steps: 0 the high one, 1 the low one, 2..7 from high to low)
                        const int s = ((hi - v[i]) * 7 + (hi - lo) / 2) / (hi - lo);
                        bits |= static_cast<std::uint64_t>(s == 0 ? 0 : s == 7 ? 1 : s + 1) << (3 * i);
                    }
                out.push_back(static_cast<std::uint8_t>(hi)), out.push_back(static_cast<std::uint8_t>(lo));
                for (int i = 0; i < 6; ++i) out.push_back(static_cast<std::uint8_t>(bits >> (8 * i)));
                out.insert(out.end(), d.begin() + static_cast<std::ptrdiff_t>(at), d.begin() + static_cast<std::ptrdiff_t>(at + 8));
                at += 8;
            }
        if (w == 1 && h == 1) break;
        const int nw = (std::max)(1, w / 2), nh = (std::max)(1, h / 2);
        std::vector<std::uint8_t> n(static_cast<std::size_t>(nw) * static_cast<std::size_t>(nh));
        for (int y = 0; y < nh; ++y)
            for (int x = 0; x < nw; ++x) {
                int k = 2;
                for (int q = 0; q < 4; ++q) k += a[static_cast<std::size_t>((std::min)(y * 2 + q / 2, h - 1)) * static_cast<std::size_t>(w) + static_cast<std::size_t>((std::min)(x * 2 + q % 2, w - 1))];
                n[static_cast<std::size_t>(y) * static_cast<std::size_t>(nw) + static_cast<std::size_t>(x)] = static_cast<std::uint8_t>(k / 4);
            }
        a.swap(n), w = nw, h = nh;
    }
    std::ofstream f(p, std::ios::binary | std::ios::trunc);
    f.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return static_cast<bool>(f);
}

inline bool plain_wav(const fs::path& p, int* rate = nullptr) { // one both games play: PCM
    std::ifstream in(p, std::ios::binary);
    std::uint8_t h[64]{};
    in.read(reinterpret_cast<char*>(h), sizeof(h));
    if (in.gcount() < 44 || std::string_view(reinterpret_cast<char*>(h), 4) != "RIFF" || std::string_view(reinterpret_cast<char*>(h) + 8, 4) != "WAVE") return false;
    std::size_t at = 12;
    for (int k = 0; k < 64; ++k) { // (other chunks may come first)
        std::uint8_t c[8]{}, f[16]{};
        in.clear();
        in.seekg(static_cast<std::streamoff>(at));
        if (!in.read(reinterpret_cast<char*>(c), 8)) return false;
        const std::uint32_t n = c[4] | c[5] << 8 | c[6] << 16 | static_cast<std::uint32_t>(c[7]) << 24;
        if (std::string_view(reinterpret_cast<char*>(c), 4) == "fmt ") {
            if (!in.read(reinterpret_cast<char*>(f), 16)) return false;
            if (rate) *rate = f[4] | f[5] << 8 | f[6] << 16 | f[7] << 24;
            return (f[0] | f[1] << 8) == 1;
        }
        at += 8 + static_cast<std::size_t>(n) + (n & 1);
    }
    return false;
}

inline std::string file_stem(const std::string& clean, std::size_t most = 28) { // for a file's name, out of clean_name()
    std::string s = clean.substr(0, most);
    std::replace(s.begin(), s.end(), ' ', '_');
    return s.empty() ? "t" : s;
}

} // namespace omsi::proton::busfiles
