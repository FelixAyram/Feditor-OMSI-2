#include "routegen/metro_art.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>

#include "omsi/spline_types.hpp"
#include "routegen/art.hpp"

namespace omsi::routegen::metro {
namespace fs = std::filesystem;
namespace {
// a picture as it is drawn: any point's colour
template <class F> bool picture(const fs::path& to, int w, int h, F&& at) {
    std::error_code ec;
    if (fs::exists(to, ec)) return true; // (the editor may be showing it)
    Image im;
    im.w = w, im.h = h;
    im.bgr.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const Rgb c = at(x, y);
            auto* p = &im.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 3];
            const auto b = [](float v) { return static_cast<std::uint8_t>((std::clamp)(v, 0.f, 255.f)); };
            p[0] = b(c.b), p[1] = b(c.g), p[2] = b(c.r);
        }
    return save_dds(to, im);
}
float noise(int x, int y, unsigned seed) {
    unsigned h = static_cast<unsigned>(x) * 374761393u + static_cast<unsigned>(y) * 668265263u + seed * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xffff) / 65535.f;
}
float cloud(int x, int y, int cell, int w, int h, unsigned seed) { // it goes on at the picture's edges
    const int nx = w / cell, ny = h / cell;
    const float fx = static_cast<float>(x % cell) / static_cast<float>(cell), fy = static_cast<float>(y % cell) / static_cast<float>(cell);
    const auto n = [&](int a, int b) { return noise((x / cell + a) % nx, (y / cell + b) % ny, seed); };
    const float a = n(0, 0) + (n(1, 0) - n(0, 0)) * fx, b = n(0, 1) + (n(1, 1) - n(0, 1)) * fx;
    return a + (b - a) * fy;
}
Rgb grey(float v, float warm = 0) { return {v + warm, v, v - warm}; }
bool write_text(const fs::path& p, const std::string& s) {
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    o << s;
    return static_cast<bool>(o);
}
} // namespace

bool write_textures(const fs::path& dir) {
    std::error_code ec;
    fs::create_directories(dir, ec);
    bool ok = true;
    // the tunnel: u from the foot of the wall up (0..1 = 4.6 m), v along (16 m): cables on their brackets, one lamp
    ok = picture(dir / "f4_subte_tunel.dds", 512, 1024, [](int x, int y) {
        float v = 78.f + cloud(x, y, 64, 512, 1024, 1) * 30.f + noise(x, y, 2) * 9.f - (x < 60 ? 14.f : 0.f);
        if (y % 128 < 2) v -= 26.f;                                    // the rings it was cast in
        for (const int c : {150, 166, 182, 300})                       // cables
            if (x >= c && x < c + 9) v = 34.f + 26.f * std::sin(static_cast<float>(x - c) * 0.35f);
        if ((x > 140 && x < 200 && y % 128 > 60 && y % 128 < 66)) v = 105.f;
        if (x > 352 && x < 376 && y > 470 && y < 554) return Rgb{255.f, 246.f, 214.f}; // the lamp
        const float d = std::hypot(static_cast<float>(x - 364) / 1.3f, static_cast<float>(y - 512));
        return grey(v + (std::max)(0.f, 95.f - d * 0.42f), 5.f);
    }) && ok;
    // its floor and roof
    ok = picture(dir / "f4_subte_piso.dds", 256, 256, [](int x, int y) { return grey(66.f + cloud(x, y, 32, 256, 256, 3) * 26.f + noise(x, y, 4) * 12.f, 3.f); }) && ok;
    // the stations: white tiles of 15 x 15 cm (2.4 m of them), a dark band at the foot and a coloured one over it
    ok = picture(dir / "f4_subte_azulejo.dds", 512, 512, [](int x, int y) {
        const bool joint = x % 32 < 2 || y % 32 < 2;
        const float t = noise(x / 32, y / 32, 5) * 9.f, up = static_cast<float>(511 - y) / 512.f * 2.4f;
        if (joint) return grey(168.f);
        if (up < 0.3f) return Rgb{54.f + t, 58.f + t, 64.f + t};
        if (up > 1.65f && up < 1.95f) return Rgb{26.f + t, 92.f + t, 158.f + t};
        return Rgb{226.f + t, 228.f + t, 224.f + t};
    }) && ok;
    // the platform: granite slabs of 60 cm; its edge apart
    ok = picture(dir / "f4_subte_anden.dds", 256, 256, [](int x, int y) {
        const bool joint = x % 128 < 2 || y % 128 < 2;
        return joint ? grey(96.f) : grey(150.f + noise(x, y, 6) * 34.f - noise(x / 2, y / 2, 7) * 22.f + noise(x / 128, y / 128, 8) * 10.f, 2.f);
    }) && ok;
    ok = picture(dir / "f4_subte_borde.dds", 256, 256, [](int x, int y) { // u across: 0.25 of kerb, 0.4 of yellow blisters
        if (x < 96) return grey(186.f + noise(x, y, 9) * 16.f);
        const float d = std::hypot(static_cast<float>(x % 32 - 16), static_cast<float>(y % 32 - 16));
        const float s = d < 9.f ? 24.f - d : 0.f;
        return Rgb{214.f + s, 172.f + s, 38.f + s};
    }) && ok;
    // the ceiling: panels with a line of light every 2.4 m
    ok = picture(dir / "f4_subte_techo.dds", 256, 256, [](int x, int y) {
        if (y > 112 && y < 144 && x > 24 && x < 232) return Rgb{255.f, 253.f, 244.f};
        return x % 64 < 1 || y % 64 < 1 ? grey(120.f) : grey(188.f + noise(x, y, 10) * 8.f);
    }) && ok;
    ok = picture(dir / "f4_subte_metal.dds", 128, 128, [](int x, int y) { return grey(138.f + noise(x / 9, y, 11) * 34.f); }) && ok;
    ok = picture(dir / "f4_subte_escalon.dds", 128, 128, [](int x, int y) { // u across one metre, v: tread, then riser
        if (x < 5 || x > 122 || (y > 58 && y < 64)) return Rgb{212.f, 176.f, 30.f};
        return grey((x % 6 < 3 ? 104.f : 52.f) - (y >= 64 ? 14.f : 0.f));
    }) && ok;
    ok = picture(dir / "f4_subte_oscuro.dds", 64, 64, [](int x, int y) { return grey(26.f + noise(x, y, 12) * 8.f); }) && ok;
    // the sign over the way in: a blue plate with a white M in a ring
    ok = picture(dir / "f4_subte_cartel.dds", 256, 256, [](int x, int y) {
        const float px = static_cast<float>(x) - 127.5f, py = static_cast<float>(y) - 127.5f, d = std::hypot(px, py);
        const Rgb white{246.f, 247.f, 248.f}, blue{18.f, 74.f, 150.f};
        if (d > 92.f && d < 108.f) return white;
        const float ax = std::fabs(px);
        if (std::fabs(py) < 48.f && ((ax > 36.f && ax < 54.f) || (py < 22.f && std::fabs(ax - (22.f - py) * 0.62f) < 10.f && ax < 54.f))) return white;
        return blue;
    }) && ok;
    // lit by themselves at night, as they are under the ground: the same pictures, a little darker
    return ok;
}

std::string section_file(const Section& s) {
    if (s.hall) return s.mono ? "f4_subte_estacion_mono.sli" : "f4_subte_estacion.sli";
    const auto side = [](int n) { return n ? std::to_string(n) : std::string("m"); };
    return std::string(s.mono ? "f4_subte_mono_" : "f4_subte_") + side(s.l) + "_" + side(s.r) + ".sli";
}

bool write_section(const fs::path& dir, const Section& s) {
    std::error_code ec;
    if (fs::exists(dir / section_file(s), ec)) return true;
    spline::SplineDefinition d;
    d.textures = {"f4_via.bmp", "f4_riel.bmp", "f4_subte_piso.dds", "f4_subte_tunel.dds", "f4_hormigon.bmp"};
    d.texture_alpha = {0, 0, 0, 0, 0};
    const auto strip = [&](int mat, double x0, double z0, double u0, double x1, double z1, double u1, double til) {
        d.profiles.push_back({{static_cast<float>(x0), static_cast<float>(z0), static_cast<float>(u0), static_cast<float>(til), mat},
                              {static_cast<float>(x1), static_cast<float>(z1), static_cast<float>(u1), static_cast<float>(til), mat}});
        d.profile_comments.emplace_back();
    };
    const double l = s.hall ? kEdge : s.l ? s.l * 0.1 : kWall, r = s.hall ? kEdge : s.r ? s.r * 0.1 : kWall;
    // the slab, the sleepers on it, the rails, the current rail on the left
    if (s.mono) {
        constexpr double b = 0.425, deep = -kBeam;
        strip(2, -l, deep, 0, r, deep, (l + r) / 4, 0.25);
        strip(4, -b, deep, 0, -b, 0, 0.37, 0.25), strip(4, -b, 0, 0, b, 0, 0.21, 0.25), strip(4, b, 0, 0, b, deep, 0.37, 0.25);
        for (const double x : {-b - 0.02, b + 0.02}) x < 0 ? strip(1, x, -0.8, 0.3, x, -0.6, 0.7, 1) : strip(1, x, -0.6, 0.3, x, -0.8, 0.7, 1);
    } else {
    const double w = (std::min)(1.3, (std::min)(l, r));
    if (l > w) strip(2, -l, -0.03, 0, -w, -0.03, (l - w) / 4, 0.25);
    strip(0, -w, 0.0, 0.5 - w * 0.26, w, 0.0, 0.5 + w * 0.26, 1.0 / 4.8);
    if (r > w) strip(2, w, -0.03, 0, r, -0.03, (r - w) / 4, 0.25);
    for (const double c : {-0.7525, 0.7525}) {
        strip(1, c - 0.036, -0.01, 0.02, c - 0.036, 0.15, 0.2, 1);
        strip(1, c - 0.036, 0.15, 0.3, c + 0.036, 0.15, 0.7, 1);
        strip(1, c + 0.036, 0.15, 0.8, c + 0.036, -0.01, 0.98, 1);
    }
    if (l > 1.45) strip(1, -1.42, 0.24, 0.1, -1.30, 0.24, 0.4, 1), strip(1, -1.30, 0.24, 0.4, -1.30, 0.05, 0.6, 1), strip(1, -1.42, 0.05, 0.9, -1.42, 0.24, 0.7, 1);
    }
    const double foot = s.mono ? -kBeam : -0.05;
    if (!s.hall) { // (its faces look inwards: up the left wall, over, down the right one, each strip turned round)
        const double corner = 0.5;
        if (!s.l) strip(3, -l, kHigh - corner, (kHigh - corner) / kHigh, -l, foot, foot / kHigh, 1.0 / 16);
        if (!s.r) strip(3, r, foot, foot / kHigh, r, kHigh - corner, (kHigh - corner) / kHigh, 1.0 / 16);
        const double a = s.l ? l : l - corner, b = s.r ? r : r - corner;
        if (!s.l) strip(2, -a, kHigh, 0, -l, kHigh - corner, 0.18, 0.25);
        if (!s.r) strip(2, r, kHigh - corner, 0.18, b, kHigh, 0, 0.25);
        strip(2, b, kHigh, (a + b) / 4, -a, kHigh, 0, 0.25);
    }
    spline::SliPath p;
    p.typ = 2, p.height = s.mono ? 0.f : 0.15f, p.width = 2.6f, p.direction = 2;
    d.paths.push_back(p);
    return spline::write_sli(d, dir / section_file(s));
}

bool write_walkway(const fs::path& dir) {
    std::error_code ec;
    if (fs::exists(dir / "f4_subte_paso.sli", ec)) return true;
    spline::SplineDefinition d;
    d.textures = {"f4_subte_piso.dds"};
    d.texture_alpha = {0};
    d.profiles.push_back({{-0.5f, 0.02f, 0.f, 0.25f, 0}, {0.5f, 0.02f, 0.25f, 0.25f, 0}});
    d.profile_comments.emplace_back();
    d.only_editor = true;
    spline::SliPath p;
    p.typ = 1, p.height = 0.03f, p.width = 1.4f, p.direction = 2;
    d.paths.push_back(p);
    return spline::write_sli(d, dir / "f4_subte_paso.sli");
}

int Mesher::mat(const std::string& t) {
    for (std::size_t i = 0; i < m.materials.size(); ++i)
        if (m.materials[i].texture == t) return static_cast<int>(i);
    o3d::Material q{};
    for (float& d : q.fixed.diffuse) d = 1.f;
    q.fixed.power = 5.f;
    q.texture = t;
    m.materials.push_back(q);
    return static_cast<int>(m.materials.size()) - 1;
}
void Mesher::quad(const std::array<P3, 4>& p, P3 see, int material, const std::array<std::array<double, 2>, 4>& uv) {
    P3 n{};
    for (std::size_t i = 0; i < 4; ++i) {
        const auto &a = p[i], &b = p[(i + 1) % 4];
        n[0] += (a[1] - b[1]) * (a[2] + b[2]), n[1] += (a[2] - b[2]) * (a[0] + b[0]), n[2] += (a[0] - b[0]) * (a[1] + b[1]);
    }
    const double l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
    if (l < 1e-6) return;
    const bool turn = n[0] * see[0] + n[1] * see[1] + n[2] * see[2] < 0;
    const auto at = static_cast<std::uint32_t>(m.vertices.size());
    for (std::size_t i = 0; i < 4; ++i) {
        const std::size_t k = turn ? 3 - i : i;
        o3d::Vertex v{};
        for (std::size_t j = 0; j < 3; ++j) v.position[j] = static_cast<float>(p[k][j]), v.normal[j] = static_cast<float>((turn ? -n[j] : n[j]) / l);
        v.uv[0] = static_cast<float>(uv[k][0]), v.uv[1] = static_cast<float>(uv[k][1]);
        m.vertices.push_back(v);
    }
    const auto id = static_cast<std::uint16_t>(material);
    m.triangles.push_back({at, at + 1, at + 2, id}), m.triangles.push_back({at, at + 2, at + 3, id});
}
void Mesher::flat(const std::array<V2d, 4>& p, double z, bool up, int material, double per) {
    quad({P3{p[0].x, p[0].y, z}, P3{p[1].x, p[1].y, z}, P3{p[2].x, p[2].y, z}, P3{p[3].x, p[3].y, z}}, {0, 0, up ? 1.0 : -1.0}, material,
         {{{p[0].x * per, p[0].y * per}, {p[1].x * per, p[1].y * per}, {p[2].x * per, p[2].y * per}, {p[3].x * per, p[3].y * per}}});
}
void Mesher::wall(V2d a, V2d b, double z0, double z1, V2d see, int material, double per, double u0) {
    if (z1 - z0 < 0.005) return;
    const double u = u0 + len(b - a) * per; // (v from the picture's foot, where the wall begins)
    quad({P3{a.x, a.y, z0}, P3{b.x, b.y, z0}, P3{b.x, b.y, z1}, P3{a.x, a.y, z1}}, {see.x, see.y, 0}, material, {{{u0, 1.0}, {u, 1.0}, {u, 1.0 - (z1 - z0) * per}, {u0, 1.0 - (z1 - z0) * per}}});
}
void Mesher::box(V2d c, V2d d, double hl, double hw, double z0, double z1, int material, double per, bool top, bool bottom) {
    const V2d r = right_of(d);
    const std::array<V2d, 4> q{c + d * hl - r * hw, c + d * hl + r * hw, c - d * hl + r * hw, c - d * hl - r * hw};
    const std::array<V2d, 4> out{d, r, d * -1.0, r * -1.0};
    for (std::size_t i = 0; i < 4; ++i) wall(q[i], q[(i + 1) % 4], z0, z1, out[i], material, per);
    if (top) flat(q, z1, true, material, per);
    if (bottom) flat(q, z0, false, material, per);
}

namespace {
// The materials that shine on their own under the ground, by day or by night: the picture is its own night map
void say_materials(std::ostream& o, const o3d::WritableMesh& m) {
    for (const auto& t : m.materials) {
        o << "[matl]\n" << t.texture << "\n0\n\n";
        if (t.texture.rfind("f4_marca_", 0) == 0) o << "[matl_alpha]\n1\n\n";
        if (t.texture.rfind("f4_subte_", 0) == 0 && t.texture != "f4_subte_oscuro.dds") o << "[matl_nightmap]\n" << t.texture << "\n\n";
    }
}
void drop_unused(o3d::WritableMesh& m) {
    std::vector<int> to(m.materials.size(), -1);
    std::vector<o3d::Material> used;
    for (auto& t : m.triangles) {
        int& k = to[t.material];
        if (k < 0) k = static_cast<int>(used.size()), used.push_back(m.materials[t.material]);
        t.material = static_cast<std::uint16_t>(k);
    }
    m.materials = std::move(used);
}
} // namespace

std::string escalator_stem(double rise, bool up) { return "f4_escalera_" + std::to_string(static_cast<int>(std::lround(rise * 100))) + (up ? "_s" : "_b"); }

bool write_escalator(const fs::path& dir, double rise, bool up) {
    const std::string stem = escalator_stem(rise, up);
    std::error_code ec;
    if (fs::exists(dir / (stem + ".sco"), ec)) return true;
    fs::create_directories(dir / "model", ec), fs::create_directories(dir / "script", ec);
    const double run = rise * kStep / kRise, half = 0.5;
    // the steps: one more at each end, each a tread and the riser before it; moved by one step's length over and over
    Mesher s;
    const int st = s.mat("f4_subte_escalon.dds"), n = static_cast<int>(std::ceil(rise / kRise)) + 1;
    for (int i = -1; i <= n; ++i) {
        const double y = i * kStep, z = i * kRise;
        if (z > rise + 0.02) break;
        s.quad({Mesher::P3{-half, y, z}, {half, y, z}, {half, y + kStep, z}, {-half, y + kStep, z}}, {0, 0, 1}, st, {{{0, 0}, {1, 0}, {1, 0.49}, {0, 0.49}}});
        s.quad({Mesher::P3{-half, y, z - kRise}, {half, y, z - kRise}, {half, y, z}, {-half, y, z}}, {0, -1, 0}, st, {{{0, 1}, {1, 1}, {1, 0.51}, {0, 0.51}}});
    }
    // what stands still: the balustrades with their handrail, the combs at both ends
    Mesher b;
    const int metal = b.mat("f4_subte_metal.dds"), dark = b.mat("f4_subte_oscuro.dds");
    for (const double sd : {-1.0, 1.0}) {
        const double x0 = sd * (half + 0.01), x1 = sd * (half + 0.17);
        const std::array<std::array<double, 2>, 4> yz{{{-0.9, 0}, {0, 0}, {run, rise}, {run + 0.9, rise}}}; // the foot, the slope, the head
        for (std::size_t i = 0; i + 1 < yz.size(); ++i) {
            const auto [ya, za] = yz[i];
            const auto [yb, zb] = yz[i + 1];
            const double l = std::hypot(yb - ya, zb - za);
            for (const double x : {x0, x1}) b.quad({Mesher::P3{x, ya, za - 0.45}, {x, yb, zb - 0.45}, {x, yb, zb + 0.92}, {x, ya, za + 0.92}}, {x == x0 ? -sd : sd, 0, 0}, metal, {{{0, 0}, {l, 0}, {l, 1.3}, {0, 1.3}}});
            b.quad({Mesher::P3{x0 - sd * 0.02, ya, za + 0.98}, {x1 + sd * 0.02, ya, za + 0.98}, {x1 + sd * 0.02, yb, zb + 0.98}, {x0 - sd * 0.02, yb, zb + 0.98}}, {0, 0, 1}, dark, {{{0, 0}, {1, 0}, {1, l}, {0, l}}});
            for (const double x : {x0 - sd * 0.02, x1 + sd * 0.02}) b.quad({Mesher::P3{x, ya, za + 0.90}, {x, yb, zb + 0.90}, {x, yb, zb + 0.98}, {x, ya, za + 0.98}}, {x == x0 - sd * 0.02 ? -sd : sd, 0, 0}, dark, {{{0, 0}, {l, 0}, {l, 1}, {0, 1}}});
        }
        for (const auto& [y, z, out] : {std::tuple{-0.9, 0.0, -1.0}, std::tuple{run + 0.9, rise, 1.0}})
            b.quad({Mesher::P3{x0, y, z - 0.45}, {x1, y, z - 0.45}, {x1, y, z + 0.98}, {x0, y, z + 0.98}}, {0, out, 0}, metal, {{{0, 0}, {0.2, 0}, {0.2, 1.4}, {0, 1.4}}});
    }
    b.quad({Mesher::P3{-half, -0.9, 0.012}, {half, -0.9, 0.012}, {half, 0.42, 0.012}, {-half, 0.42, 0.012}}, {0, 0, 1}, metal, {{{0, 0}, {1, 0}, {1, 1.3}, {0, 1.3}}});
    b.quad({Mesher::P3{-half, run - 0.42, rise + 0.012}, {half, run - 0.42, rise + 0.012}, {half, run + 0.9, rise + 0.012}, {-half, run + 0.9, rise + 0.012}}, {0, 0, 1}, metal, {{{0, 0}, {1, 0}, {1, 1.3}, {0, 1.3}}});
    s.m.z_up = b.m.z_up = true;
    if (!o3d::write_o3d_file(dir / "model" / (stem + "_p.o3d"), s.m) || !o3d::write_o3d_file(dir / "model" / (stem + ".o3d"), b.m)) return false;
    if (!write_text(dir / "script" / "f4_escalera_vars.txt", "f4_paso\r\n") ||
        !write_text(dir / "script" / "f4_escalera.osc", "'one step further every 0.8 s\r\n{frame}\r\n\t(L.L.f4_paso) (L.S.Timegap) 1.25 * + (S.L.f4_paso)\r\n\t(L.L.f4_paso) 1 >\r\n\t{if}\r\n\t\t0 (S.L.f4_paso)\r\n\t{endif}\r\n{end}\r\n"))
        return false;
    std::ofstream o(dir / (stem + ".sco"), std::ios::trunc);
    o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nBuildings\nFeditor\n\n[script]\n1\nscript\\f4_escalera.osc\n\n[varnamelist]\n1\nscript\\f4_escalera_vars.txt\n\n[mesh]\n" << stem << ".o3d\n\n";
    say_materials(o, b.m);
    o << "[mesh]\n" << stem << "_p.o3d\n\n";
    say_materials(o, s.m);
    // (along its x once that is turned to +y and up by 30 degrees)
    o << "[newanim]\norigin_rot_z\n-90\norigin_rot_y\n30\nanim_trans\nf4_paso\n" << (up ? "" : "-") << std::hypot(kStep, kRise) << "\n\n[fixed]\n\n[absheight]\n\n";
    return static_cast<bool>(o);
}

bool write_deep_sco(const fs::path& dir, const std::string& stem, o3d::WritableMesh m, const std::vector<std::array<double, 3>>& hole) {
    if (m.triangles.empty()) return false;
    std::error_code ec;
    fs::create_directories(dir / "model", ec);
    m.z_up = true;
    drop_unused(m);
    if (!o3d::write_o3d_file(dir / "model" / (stem + ".o3d"), m)) return false;
    if (hole.size() >= 3) { // the lid cut out of the ground, and its outline as the game's own editor keeps it
        Mesher h;
        const int c = h.mat("f4_subte_piso.dds");
        (void)c;
        for (const auto& p : hole) {
            o3d::Vertex v{};
            for (std::size_t j = 0; j < 3; ++j) v.position[j] = static_cast<float>(p[j]);
            v.normal[2] = 1;
            h.m.vertices.push_back(v);
        }
        for (std::uint32_t i = 1; i + 1 < hole.size(); ++i) h.m.triangles.push_back({0, i, i + 1, 0});
        h.m.z_up = true;
        if (!o3d::write_o3d_file(dir / "model" / (stem + "_h.o3d"), h.m)) return false;
        std::ofstream f(dir / "model" / (stem + "_h.o3d.hole"), std::ios::trunc);
        f << "[date]\n0\n\n[hole]\n" << hole.size() << "\n";
        for (const auto& p : hole) f << p[0] << "\n" << p[2] << "\n" << p[1] << "\n"; // (x, up, forward)
        if (!f) return false;
    }
    std::ofstream o(dir / (stem + ".sco"), std::ios::trunc);
    o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nBuildings\nFeditor\n\n[mesh]\n" << stem << ".o3d\n\n";
    say_materials(o, m);
    if (hole.size() >= 3) o << "[terrainhole]\n" << stem << "_h.o3d\n\n[feditor_pit]\n\n";
    o << "[fixed]\n\n[nocollision]\n\n[absheight]\n\n";
    return static_cast<bool>(o);
}
} // namespace omsi::routegen::metro
