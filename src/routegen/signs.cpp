#include "routegen/signs.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <vector>

#include "omsi/o3d_writer.hpp"
#include "routegen/art.hpp"

namespace omsi::routegen {
namespace fs = std::filesystem;
namespace {
constexpr double kPi = 3.14159265358979323846;
struct Ink {
    int r, g, b;
};
constexpr Ink kWhite{232, 232, 226}, kRed{192, 24, 32}, kBlue{18, 86, 168}, kBlack{22, 22, 24}, kGreen{16, 104, 66}, kGrey{128, 132, 136}, kYellow{246, 196, 28};
struct Shape {
    std::vector<V2d> p; // convex
    Ink c;
};
struct Picture {
    std::vector<Shape> s;
    void poly(std::vector<V2d> p, Ink c) { s.push_back({std::move(p), c}); }
    void disc(V2d at, double rx, double ry, Ink c) {
        std::vector<V2d> p;
        for (int k = 0; k < 40; ++k) p.push_back({at.x + rx * std::cos(k * kPi / 20), at.y + ry * std::sin(k * kPi / 20)});
        poly(std::move(p), c);
    }
    void ring(double rx, double ry, double thick, Ink c) {
        for (int k = 0; k < 40; ++k) {
            const auto at = [&](double a, double in) { return V2d{std::cos(a) * (rx - in), std::sin(a) * (ry - in)}; };
            const double a = k * kPi / 20, b = (k + 1.02) * kPi / 20;
            poly({at(a, 0), at(b, 0), at(b, thick), at(a, thick)}, c);
        }
    }
    void band(V2d a, V2d b, double thick, Ink c) {
        const double l = std::hypot(b.x - a.x, b.y - a.y);
        if (l < 1e-9) return;
        const V2d n{-(b.y - a.y) / l * thick / 2, (b.x - a.x) / l * thick / 2};
        poly({a + n, b + n, b - n, a - n}, c);
    }
    void text(const std::string& t, V2d at, double wide, double tall, double thick, Ink c) {
        for (const auto& q : letter_strokes(t, wide, tall, thick)) {
            std::vector<V2d> p;
            for (const V2d v : q) p.push_back(v + at);
            poly(std::move(p), c);
        }
    }
};
bool inside(const std::vector<V2d>& p, V2d q) {
    int side = 0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const V2d a = p[i], b = p[(i + 1) % p.size()];
        const double c = (b.x - a.x) * (q.y - a.y) - (b.y - a.y) * (q.x - a.x);
        if (std::fabs(c) < 1e-12) continue;
        if (side && (c > 0) != (side > 0)) return false;
        side = c > 0 ? 1 : -1;
    }
    return side != 0;
}
std::string plain(const std::string& t) { // capitals without accents
    static const char* kLatin = "AAAAAAACEEEEIIIIDNOOOOOxOUUUUYTS";
    std::string o;
    for (std::size_t i = 0; i < t.size(); ++i) {
        const auto c = static_cast<unsigned char>(t[i]);
        if (c == 0xC3 && i + 1 < t.size()) {
            const auto d = static_cast<unsigned char>(t[++i]);
            if (d >= 0x80 && d < 0xC0) o += kLatin[(d - 0x80) & 31];
        } else if (c < 128) o += static_cast<char>(c >= 'a' && c <= 'z' ? c - 32 : c);
    }
    return o;
}
std::vector<std::string> lines_of(const std::string& t) {
    std::vector<std::string> v{""};
    for (const char c : plain(t)) {
        if (c == '/') v.emplace_back();
        else v.back() += c;
    }
    std::erase_if(v, [](const std::string& s) { return s.find_first_not_of(' ') == std::string::npos; });
    return v;
}
void arrow(Picture& o, double W, double T, int ways, Ink c) { // 1 right, 2 ahead, 4 left; its box W by T
    const double k = W / 2, th = W * 0.12, y0 = -T / 2;
    if (ways & 2) {
        o.poly({{-th / 2, y0}, {th / 2, y0}, {th / 2, T * 0.26}, {-th / 2, T * 0.26}}, c);
        o.poly({{-W * 0.17, T * 0.24}, {W * 0.17, T * 0.24}, {0, T / 2}}, c);
    }
    const double y = ways & 2 ? -T * 0.12 : T * 0.12;
    if (!(ways & 2)) o.poly({{-th / 2, y0}, {th / 2, y0}, {th / 2, y}, {-th / 2, y}}, c);
    for (const double s : {1.0, -1.0}) {
        if (!(ways & (s > 0 ? 1 : 4))) continue;
        o.poly({{-s * th / 2, y - T * 0.06}, {s * th / 2, y - T * 0.06}, {s * k * 0.55, y + T * 0.13}, {s * k * 0.55, y + T * 0.2}, {-s * th / 2, y + T * 0.02}}, c);
        o.poly({{s * k * 0.52, y + T * 0.05}, {s * k * 0.52, y + T * 0.29}, {s * k, y + T * 0.18}}, c);
    }
}
Picture draw(int what, const std::string& text, double W, double T) {
    Picture o;
    const double w = W / 2, t = T / 2;
    const auto triangle = [&](bool down) { // white in a red border
        const double s = down ? -1 : 1;
        o.poly({{-w, -s * t}, {w, -s * t}, {0, s * t}}, kRed);
        o.poly({{-w * 0.68, -s * t * 0.74}, {w * 0.68, -s * t * 0.74}, {0, s * t * 0.56}}, kWhite);
    };
    const auto number = [&](V2d at, double wide, double tall, double thick, Ink c) {
        const auto v = plain(text);
        o.text(v, at, v.size() > 2 ? wide : v.size() > 1 ? wide * 0.86 : wide * 0.38, tall, thick, c);
    };
    switch (what) {
    case mark_text: {
        const auto v = lines_of(text);
        const double h = T / static_cast<double>((std::max)(std::size_t{1}, v.size()));
        std::size_t most = 1;
        for (const auto& l : v) most = (std::max)(most, l.size());
        for (std::size_t i = 0; i < v.size(); ++i) {
            const double wide = W * (static_cast<double>(v[i].size()) * 1.42 - 0.42) / (static_cast<double>(most) * 1.42 - 0.42);
            o.text(v[i], {0, t - h * (static_cast<double>(i) + 0.5)}, wide, h * (v.size() > 1 ? 0.8 : 1.0), (std::min)(W / static_cast<double>(most) * 0.2, h * 0.14), kWhite);
        }
        break;
    }
    case mark_limit: o.ring(w, t, W * 0.065, kWhite), number({0, 0}, W * 0.68, T * 0.5, W * 0.075, kWhite); break;
    case mark_ahead: arrow(o, W, T, 2, kWhite); break;
    case mark_left: arrow(o, W, T, 4, kWhite); break;
    case mark_right: arrow(o, W, T, 1, kWhite); break;
    case mark_ahead_left: arrow(o, W, T, 6, kWhite); break;
    case mark_ahead_right: arrow(o, W, T, 3, kWhite); break;
    case mark_triangle: o.poly({{-w, -t}, {w, -t}, {0, t}}, kWhite); break;
    case mark_hatch: {
        const double th = 0.12;
        o.band({-w + th / 2, -t}, {-w + th / 2, t}, th, kWhite), o.band({w - th / 2, -t}, {w - th / 2, t}, th, kWhite);
        o.band({-w, -t + th / 2}, {w, -t + th / 2}, th, kWhite), o.band({-w, t - th / 2}, {w, t - th / 2}, th, kWhite);
        for (double y = -t - W; y < t; y += 0.9) { // cut to its box
            const double a = (std::max)(0.0, (-t - y) / W), b = (std::min)(1.0, (t - y) / W);
            if (b > a) o.band({-w + W * a, y + W * a}, {-w + W * b, y + W * b}, 0.16, kWhite);
        }
        break;
    }
    case board_limit: o.disc({0, 0}, w, t, kRed), o.disc({0, 0}, w * 0.78, t * 0.78, kWhite), number({0, 0}, W * 0.58, T * 0.4, W * 0.07, kBlack); break;
    case board_plate:
        o.poly({{-w, -t}, {w, -t}, {w, t}, {-w, t}}, kBlack), o.poly({{-w * 0.94, -t * 0.95}, {w * 0.94, -t * 0.95}, {w * 0.94, t * 0.95}, {-w * 0.94, t * 0.95}}, kWhite);
        number({0, 0}, W * 0.7, T * 0.5, W * 0.1, kBlack);
        break;
    case board_keep_left:
    case board_keep_right: {
        const double s = what == board_keep_left ? -1 : 1;
        o.disc({0, 0}, w, t, kWhite), o.disc({0, 0}, w * 0.94, t * 0.94, kBlue);
        const V2d a{-s * w * 0.42, t * 0.42}, b{s * w * 0.3, -t * 0.3};
        o.band(a, b, W * 0.12, kWhite);
        o.poly({{s * w * 0.56, -t * 0.56}, {s * w * 0.56, t * 0.14}, {-s * w * 0.14, -t * 0.56}}, kWhite);
        break;
    }
    case board_hump:
        triangle(false);
        for (int k = 0; k < 12; ++k) {
            const auto at = [&](int i) { return V2d{-w * 0.44 + W * 0.44 * i / 12.0, -t * 0.5 + T * 0.16 * std::sin(i * kPi / 12)}; };
            o.poly({{at(k).x, -t * 0.58}, {at(k + 1).x, -t * 0.58}, at(k + 1), at(k)}, kBlack);
        }
        break;
    case board_people: {
        triangle(false);
        const V2d c{0, -t * 0.3};
        const double u = T * 0.2;
        o.disc({c.x + u * 0.1, c.y + u * 1.35}, u * 0.24, u * 0.24, kBlack);
        o.band({c.x + u * 0.05, c.y + u * 1.05}, {c.x - u * 0.05, c.y + u * 0.1}, u * 0.34, kBlack);
        o.band({c.x - u * 0.05, c.y + u * 0.15}, {c.x + u * 0.5, c.y - u * 0.95}, u * 0.2, kBlack), o.band({c.x - u * 0.05, c.y + u * 0.15}, {c.x - u * 0.55, c.y - u * 0.95}, u * 0.2, kBlack);
        o.band({c.x + u * 0.05, c.y + u * 0.95}, {c.x + u * 0.6, c.y + u * 0.35}, u * 0.16, kBlack), o.band({c.x, c.y + u * 0.95}, {c.x - u * 0.5, c.y + u * 0.3}, u * 0.16, kBlack);
        break;
    }
    case board_give_way: triangle(true); break;
    case board_stop: {
        std::vector<V2d> a, b;
        for (int k = 0; k < 8; ++k) {
            const double q = (k + 0.5) * kPi / 4, r = 1.0 / std::cos(kPi / 8);
            a.push_back({w * r * std::cos(q), t * r * std::sin(q)}), b.push_back({w * 0.92 * r * std::cos(q), t * 0.92 * r * std::sin(q)});
        }
        o.poly(a, kWhite), o.poly(b, kRed), o.text(text.empty() ? "STOP" : plain(text), {0, 0}, W * 0.76, T * 0.3, W * 0.055, kWhite);
        break;
    }
    case board_no_entry: o.disc({0, 0}, w, t, kRed), o.poly({{-w * 0.7, -t * 0.16}, {w * 0.7, -t * 0.16}, {w * 0.7, t * 0.16}, {-w * 0.7, t * 0.16}}, kWhite); break;
    case board_places: {
        const auto box = [&](double in, Ink c) { o.poly({{-w + in, -t + in}, {w - in, -t + in}, {w - in, t - in}, {-w + in, t - in}}, c); };
        box(0, kGreen), box(0.02, kWhite), box(0.045, kGreen);
        const auto v = lines_of(text);
        const double h = (T - 0.14) / static_cast<double>((std::max)(std::size_t{1}, v.size()));
        std::size_t most = 4;
        for (const auto& l : v) most = (std::max)(most, l.size());
        const double each = (std::min)((W - 0.2) / (static_cast<double>(most) * 1.42 - 0.42), h * 0.5);
        for (std::size_t i = 0; i < v.size(); ++i) {
            const double wide = each * (static_cast<double>(v[i].size()) * 1.42 - 0.42);
            o.text(v[i], {-w + 0.1 + wide / 2, t - 0.07 - h * (static_cast<double>(i) + 0.5)}, wide, (std::min)(h * 0.68, each * 1.5), each * 0.2, kWhite);
        }
        break;
    }
    case rail_panel:
        for (const double y : {-t * 0.78, t * 0.94}) o.band({-w, y}, {w, y}, 0.05, kGrey);
        for (int k = 0; k < 16; ++k) o.band({-w + W * (k + 0.5) / 16, -t * 0.78}, {-w + W * (k + 0.5) / 16, t * 0.94}, 0.022, kGrey);
        break;
    default: break;
    }
    return o;
}
} // namespace

std::string mark_file(int what, const std::string& text, double wide, double tall) {
    std::uint32_t h = 2166136261u;
    const auto mix = [&](std::uint32_t v) { h = (h ^ v) * 16777619u; };
    std::string name = "f4_marca_" + std::to_string(what);
    std::string t;
    for (const char c : plain(text)) {
        mix(static_cast<unsigned char>(c));
        if (t.size() < 14 && ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z'))) t += static_cast<char>(c >= 'A' ? c + 32 : c);
    }
    mix(static_cast<std::uint32_t>(std::lround(wide * 100))), mix(static_cast<std::uint32_t>(std::lround(tall * 100)));
    static const char* kHex = "0123456789abcdef";
    std::string x;
    for (int i = 0; i < 6; ++i) x += kHex[h >> (i * 4) & 15];
    return name + (t.empty() ? "" : "_" + t) + "_" + x + ".tga";
}

bool write_mark(const fs::path& file, int what, const std::string& text, double wide, double tall, bool back) {
    std::error_code ec;
    if (fs::exists(file, ec)) return true; // (the editor may be showing it)
    const auto pic = draw(what, text, wide, tall);
    if (pic.s.empty()) return false;
    fs::create_directories(file.parent_path(), ec);
    const int W = wide > tall * 1.5 || what == rail_panel ? 512 : 256, H = tall > wide * 1.5 ? 512 : 256;
    const bool ground = what < mark_count;
    std::vector<std::uint8_t> px(static_cast<std::size_t>(W) * static_cast<std::size_t>(H) * 4);
    const Ink rest = ground ? kWhite : kGrey;
    // each shape over its own box only
    std::vector<int> at(px.size(), -1); // 2 x 2 samples a pixel
    const int SW = W * 2, SH = H * 2;
    for (std::size_t i = 0; i < pic.s.size(); ++i) {
        double x0 = 1e9, x1 = -1e9, y0 = 1e9, y1 = -1e9;
        for (const V2d q : pic.s[i].p) x0 = (std::min)(x0, q.x), x1 = (std::max)(x1, q.x), y0 = (std::min)(y0, q.y), y1 = (std::max)(y1, q.y);
        const int a = (std::max)(0, static_cast<int>((x0 / wide + 0.5) * SW) - 1), b = (std::min)(SW - 1, static_cast<int>((x1 / wide + 0.5) * SW) + 1);
        const int c = (std::max)(0, static_cast<int>((y0 / tall + 0.5) * SH) - 1), d = (std::min)(SH - 1, static_cast<int>((y1 / tall + 0.5) * SH) + 1);
        for (int y = c; y <= d; ++y)
            for (int x = a; x <= b; ++x)
                if (inside(pic.s[i].p, {((x + 0.5) / SW - 0.5) * wide, ((y + 0.5) / SH - 0.5) * tall})) at[static_cast<std::size_t>(y) * static_cast<std::size_t>(SW) + static_cast<std::size_t>(x)] = static_cast<int>(i);
    }
    std::uint32_t seed = 77;
    for (int y = 0; y < H; ++y) // (from the foot up, as a .tga has it)
        for (int x = 0; x < W; ++x) {
            int r = 0, g = 0, b = 0, n = 0;
            for (int k = 0; k < 4; ++k) {
                const int s = at[static_cast<std::size_t>(y * 2 + k / 2) * static_cast<std::size_t>(SW) + static_cast<std::size_t>(x * 2 + k % 2)];
                if (s < 0) continue;
                const Ink c = back ? kGrey : pic.s[static_cast<std::size_t>(s)].c;
                r += c.r, g += c.g, b += c.b, ++n;
            }
            seed = seed * 1664525u + 1013904223u;
            const int worn = ground ? static_cast<int>(seed >> 28) - 8 : 0;
            auto* p = &px[(static_cast<std::size_t>(y) * static_cast<std::size_t>(W) + static_cast<std::size_t>(x)) * 4];
            const auto v = [&](int sum, int none) { return static_cast<std::uint8_t>((std::clamp)((n ? sum / n : none) + worn, 0, 255)); };
            p[0] = v(b, rest.b), p[1] = v(g, rest.g), p[2] = v(r, rest.r), p[3] = static_cast<std::uint8_t>(n * 255 / 4 * (ground ? 235 : 255) / 255);
        }
    std::ofstream o(file, std::ios::binary | std::ios::trunc);
    std::uint8_t hd[18]{};
    hd[2] = 2, hd[12] = static_cast<std::uint8_t>(W & 255), hd[13] = static_cast<std::uint8_t>(W >> 8), hd[14] = static_cast<std::uint8_t>(H & 255), hd[15] = static_cast<std::uint8_t>(H >> 8), hd[16] = 32, hd[17] = 8;
    o.write(reinterpret_cast<const char*>(hd), 18);
    o.write(reinterpret_cast<const char*>(px.data()), static_cast<std::streamsize>(px.size()));
    return static_cast<bool>(o);
}

bool write_mark_sco(const fs::path& dir, const std::string& stem, int what, const std::string& text, double wide, double tall) {
    const auto tex = mark_file(what, text, wide, tall);
    if (!write_mark(dir / "texture" / tex, what, text, wide, tall)) return false;
    std::error_code ec;
    fs::create_directories(dir / "model", ec);
    o3d::WritableMesh m;
    m.z_up = true;
    o3d::Material mt{};
    for (float& d : mt.fixed.diffuse) d = 1.f;
    mt.fixed.power = 5.f;
    mt.texture = tex;
    m.materials.push_back(mt);
    for (int i = 0; i < 4; ++i) {
        o3d::Vertex v{};
        const bool r = i == 1 || i == 2, t = i > 1;
        v.position[0] = static_cast<float>(r ? wide / 2 : -wide / 2), v.position[1] = static_cast<float>(t ? tall / 2 : -tall / 2);
        v.normal[2] = 1.f, v.uv[0] = r ? 1.f : 0.f, v.uv[1] = t ? 0.f : 1.f;
        m.vertices.push_back(v);
    }
    m.triangles.push_back({0, 1, 2, 0}), m.triangles.push_back({0, 2, 3, 0});
    if (!o3d::write_o3d_file(dir / "model" / (stem + ".o3d"), m)) return false;
    std::ofstream s(dir / (stem + ".sco"), std::ios::trunc);
    s << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nFeditor\nCalles\n\n[mesh]\n" << stem << ".o3d\n\n[matl]\n" << tex << "\n0\n\n[matl_alpha]\n2\n\n[fixed]\n\n[absheight]\n\n[nocollision]\n\n";
    return static_cast<bool>(s);
}
} // namespace omsi::routegen
