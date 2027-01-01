#include "omsi/own_building.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <system_error>
#include <utility>

namespace omsi::own_building {
namespace {

using Json = bng::JsonValue;
using V3 = std::array<double, 3>;
constexpr double kPi = 3.14159265358979323846;
constexpr double kTile = 3.0; // metres a texture that repeats covers

// ---- paint ----
std::uint32_t mixed(std::uint32_t a, std::uint32_t b, std::uint32_t c) {
    std::uint32_t h = a * 0x9E3779B1u ^ (b + 0x7F4A7C15u) * 0x85EBCA6Bu ^ (c + 0x165667B1u) * 0xC2B2AE35u;
    h ^= h >> 15, h *= 0x2C1B3C6Du, h ^= h >> 12, h *= 0x297A2D39u;
    return h ^ h >> 15;
}
double chance(int x, int y, std::uint32_t seed) { return mixed(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y), seed) / 4294967295.0; }
int wrapped(int v, int n) { return ((v % n) + n) % n; }
double noise(double x, double y, double step, double period, std::uint32_t seed) { // smooth, 0..1, the same every period
    const int n = (std::max)(1, static_cast<int>(std::lround(period / step)));
    x *= n / period, y *= n / period;
    const int i = static_cast<int>(std::floor(x)), j = static_cast<int>(std::floor(y));
    double u = x - i, v = y - j;
    u = u * u * (3 - 2 * u), v = v * v * (3 - 2 * v);
    const auto at = [&](int a, int b) { return chance(wrapped(a, n), wrapped(b, n), seed); };
    return (at(i, j) * (1 - u) + at(i + 1, j) * u) * (1 - v) + (at(i, j + 1) * (1 - u) + at(i + 1, j + 1) * u) * v;
}
struct Ink {
    double r = 0, g = 0, b = 0;
    Ink() = default;
    Ink(double x, double y, double z) : r(x), g(y), b(z) {}
    Ink(const Rgb& c) : r(c[0]), g(c[1]), b(c[2]) {}
    Ink operator*(double k) const { return {r * k, g * k, b * k}; }
    [[nodiscard]] Ink to(const Ink& o, double t) const { return {r + (o.r - r) * t, g + (o.g - g) * t, b + (o.b - b) * t}; }
};
// The colour of a material at a place of it (metres; y down). Every pattern fits kTile, so that it can repeat.
Ink stuff_at(const Paint& p, double x, double y, double period, std::uint32_t seed) {
    const Ink c(p.color);
    const double fine = noise(x, y, 0.03, period, seed) - 0.5, wide = noise(x, y, 1.0, period, seed + 7) - 0.5;
    const auto cell = [](double v, double step, double& in) {
        const double f = std::floor(v / step + 1e-9);
        return in = v - f * step, static_cast<int>(f);
    };
    const auto blocks = [&](double w, double h, double joint, double shift, double vary) {
        double ix = 0, iy = 0;
        const int row = cell(y, h, iy), col = cell(x + (row & 1 ? w * shift : 0.0), w, ix);
        const int nx = static_cast<int>(std::lround(period / w)), ny = static_cast<int>(std::lround(period / h));
        if (ix < joint || iy < joint) return c.to({176, 170, 160}, 0.62) * (0.92 + 0.2 * fine);
        const double edge = (std::min)({ix - joint, iy - joint, w - ix, h - iy}) < 0.006 ? 0.94 : 1.0;
        return c * ((1.0 + vary * (chance(wrapped(col, nx), wrapped(row, ny), seed + 3) - 0.5) + 0.16 * fine + 0.06 * wide) * edge);
    };
    double in = 0;
    switch (p.stuff) {
    case Stuff::brick: return blocks(0.25, 0.075, 0.010, 0.5, 0.34);
    case Stuff::stone: return blocks(0.60, 0.30, 0.012, 0.5, 0.20);
    case Stuff::tiles: return blocks(0.10, 0.10, 0.004, 0.0, 0.08);
    case Stuff::wood: {
        const int row = cell(y, 0.15, in);
        const double grain = noise(x * 0.25, y * 4.0, 0.05, period, seed + 11) - 0.5;
        return c * ((in < 0.008 ? 0.55 : in > 0.14 ? 0.88 : 1.0) * (1.0 + 0.14 * (chance(0, wrapped(row, static_cast<int>(std::lround(period / 0.15))), seed) - 0.5) + 0.22 * grain));
    }
    case Stuff::concrete: {
        double iy = 0;
        (void)cell(x, 3.0, in), (void)cell(y, 3.0, iy);
        return c * ((in < 0.02 || iy < 0.02 ? 0.78 : 1.0) * (1.0 + 0.12 * fine + 0.16 * wide));
    }
    case Stuff::metal: (void)cell(x, 0.2, in); return c * (0.88 + 0.16 * std::sin(in / 0.2 * 2 * kPi) + 0.05 * wide + 0.03 * fine);
    case Stuff::glass: {
        double iy = 0;
        const int i = cell(x, 1.5, in), j = cell(y, 1.5, iy);
        if (in < 0.05 || iy < 0.05) return Ink{96, 100, 104} * (1.0 + 0.1 * fine);
        const int n = static_cast<int>(std::lround(period / 1.5));
        return c * (0.86 + 0.18 * chance(wrapped(i, n), wrapped(j, n), seed) + 0.14 * (1.0 - iy / 1.5));
    }
    case Stuff::roof_tiles: {
        double ix = 0;
        const int row = cell(y, 0.30, in), col = cell(x, 0.25, ix);
        const double round = std::sin(ix / 0.25 * kPi);
        return c * ((in < 0.03 ? 0.62 : 0.84 + 0.1 * in / 0.3) * (0.72 + 0.36 * round) * (1.0 + 0.26 * (chance(wrapped(col, static_cast<int>(std::lround(period / 0.25))), wrapped(row, static_cast<int>(std::lround(period / 0.30))), seed) - 0.5) + 0.12 * wide));
    }
    case Stuff::slate: return blocks(0.30, 0.20, 0.006, 0.5, 0.26).to(c, 0.25);
    case Stuff::gravel: return c * (1.0 + 0.5 * fine + 0.1 * wide);
    case Stuff::grass: return c * (1.0 + 0.5 * fine + 0.35 * wide);
    default: return c * (1.0 + 0.07 * fine + 0.10 * wide);
    }
}
void put(Image& i, int x, int y, const Ink& c) {
    auto* p = &i.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(i.w) + static_cast<std::size_t>(x)) * 3];
    const auto b = [](double v) { return static_cast<std::uint8_t>((std::clamp)(v + 0.5, 0.0, 255.0)); };
    p[0] = b(c.b), p[1] = b(c.g), p[2] = b(c.r);
}
Image blank(int w, int h) { return {w, h, std::vector<std::uint8_t>(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 3, 0)}; }
int power(double v, int most) {
    int n = 64;
    while (n < v && n < most) n *= 2;
    return n;
}

// ---- a front: where its holes are, and its picture ----
struct Hole {
    double x0, x1, z0, z1; // metres from its left bottom corner, seen from outside
    int kind;              // 0 window, 1 door, 2 glass door, 3 shop window
    Rgb color;
};
std::vector<Hole> holes(const Front& f, double wide, const Volume& v) {
    std::vector<Hole> o;
    for (const auto& d : f.doors) {
        const double w = (std::min)(static_cast<double>(d.w), wide - 0.3), x = (std::clamp)(d.at * wide, w / 2 + 0.15, wide - w / 2 - 0.15);
        const Hole h{x - w / 2, x + w / 2, 0.0, (std::min)(static_cast<double>(d.h), v.ground_h - 0.15), d.glass ? 2 : 1, d.color};
        if (w > 0.4 && std::none_of(o.begin(), o.end(), [&](const Hole& q) { return h.x0 < q.x1 + 0.1 && h.x1 > q.x0 - 0.1; })) o.push_back(h);
    }
    const auto clear = [&](const Hole& h) { return std::none_of(o.begin(), o.end(), [&](const Hole& q) { return h.x0 < q.x1 + 0.12 && h.x1 > q.x0 - 0.12 && h.z0 < q.z1 + 0.1 && h.z1 > q.z0 - 0.1; }); };
    if (f.shop) { // from door to door
        std::vector<std::pair<double, double>> taken;
        for (const auto& q : o) taken.push_back({q.x0, q.x1});
        std::sort(taken.begin(), taken.end());
        taken.push_back({wide, wide});
        double at = 0.0;
        for (const auto& [a, b] : taken) {
            const double l = at + 0.3, r = a - 0.3;
            const int n = (std::max)(1, static_cast<int>(std::lround((r - l) / 2.6)));
            for (int i = 0; i < n && r - l > 0.8; ++i) {
                const double s = (r - l) / n;
                o.push_back({l + s * i + 0.05, l + s * (i + 1) - 0.05, 0.45, v.ground_h - 0.5, 3, f.win.frame});
            }
            at = b;
        }
    }
    const double w = (std::min)(static_cast<double>(f.win.w), wide - 0.3);
    int n = f.win.each_floor < 0 ? static_cast<int>(std::floor((wide - 0.6) / (w * 2.1))) : f.win.each_floor;
    n = (std::min)(n, static_cast<int>(std::floor((wide - 0.2) / (w + 0.25))));
    for (int k = 0; k < v.floors && w > 0.25; ++k) {
        if (k == 0 && (f.shop || !f.win.ground)) continue;
        const double z = k == 0 ? 0.0 : v.ground_h + v.floor_h * (k - 1), tall = k == 0 ? v.ground_h : v.floor_h;
        const double sill = (std::min)(static_cast<double>(f.win.sill), tall - 0.6), high = (std::min)(static_cast<double>(f.win.h), tall - 0.15 - sill);
        for (int i = 0; i < n && high > 0.2; ++i) {
            const double x = wide * (i + 0.5) / n;
            const Hole h{x - w / 2, x + w / 2, z + sill, z + sill + high, 0, f.win.frame};
            if (clear(h)) o.push_back(h);
        }
    }
    return o;
}
// inside a hole, metres from its left top corner; night: what shines there
Ink hole_at(const Hole& h, const Windows& win, double x, double y, double px, std::uint32_t seed, Ink* night) {
    const double w = h.x1 - h.x0, t = h.z1 - h.z0;
    const double edge = (std::min)({x, w - x, y, h.kind == 1 || h.kind == 2 ? t : t - y});
    const double bar = (std::max)(0.05, px * 1.2);
    const Ink frame(h.kind == 0 || h.kind == 3 ? win.frame : h.color);
    if (h.kind == 1) { // panels and a handle
        if (edge < bar) return frame * 0.7;
        const double u = std::fmod(x - bar, (std::max)(0.35, (w - 2 * bar) / 2)), v = std::fmod(y - bar, 0.68);
        const bool line = u < 0.07 || v < 0.07;
        if (std::fabs(x - (w - bar - 0.08)) < (std::max)(0.02, px) && std::fabs(y - (t - 1.02)) < 0.07) return {196, 178, 120};
        return frame * (line ? 1.06 : 0.9);
    }
    const bool cross = h.kind == 0 && (std::fabs(x - w / 2) < bar * 0.45 || (t > 1.1 && std::fabs(y - t * 0.3) < bar * 0.45));
    if (edge < bar || cross || (h.kind == 2 && std::fabs(y - (t - 0.3)) > t - 0.36)) return frame;
    // the glass: lighter at the top, a curtain in some, its light at night in some
    const std::uint32_t who = mixed(static_cast<std::uint32_t>(h.x0 * 50), static_cast<std::uint32_t>(h.z0 * 50), seed);
    Ink g = Ink(win.glass) * (1.18 - 0.34 * y / t + 0.10 * (std::fmod(x + y, 1.1) < 0.35 ? 1.0 : 0.0));
    const bool curtain = h.kind == 0 && who % 5 < 2 && (x < w * 0.26 || x > w * 0.74);
    if (curtain) g = g.to({206, 200, 188}, 0.55 + 0.1 * std::sin(x * 60));
    if (night && (h.kind >= 2 || who % 100 < 45)) *night = Ink{255, 214 - static_cast<double>(who >> 8 & 31), 150} * ((curtain ? 0.62 : 0.8) * (0.75 + 0.25 * y / t));
    return g;
}
Texture painted_front(const Front& f, const std::vector<Hole>& all, double wide, double high, std::uint32_t seed) {
    Texture t;
    const double k = (std::clamp)(1024.0 / (std::max)(wide, high), 8.0, 56.0);
    t.day = blank(power(wide * k * 0.8, 1024), power(high * k * 0.8, 1024));
    t.night = blank(t.day.w / 2, t.day.h / 2);
    const double px = (std::max)(wide / t.day.w, high / t.day.h);
    for (int j = 0; j < t.day.h; ++j)
        for (int i = 0; i < t.day.w; ++i) {
            const double x = (i + 0.5) * wide / t.day.w, z = high - (j + 0.5) * high / t.day.h;
            Ink c, n;
            const Hole* in = nullptr;
            double near_hole = 1e9, over = 1e9;
            const Hole* by = nullptr;
            for (const auto& h : all) {
                if (x >= h.x0 && x < h.x1 && z >= h.z0 && z < h.z1) {
                    in = &h;
                    break;
                }
                const double dx = (std::max)({h.x0 - x, x - h.x1, 0.0}), dz = (std::max)({h.z0 - z, z - h.z1, 0.0});
                if (const double q = (std::max)(dx, dz); q < near_hole) near_hole = q, by = &h;
                if (h.kind == 0 && x > h.x0 - 0.05 && x < h.x1 + 0.05 && z < h.z0) over = (std::min)(over, h.z0 - z);
            }
            if (in) {
                c = hole_at(*in, f.win, x - in->x0, in->z1 - z, px, seed, &n);
            } else {
                const Paint& p = z < f.base_h ? f.base : f.wall;
                c = stuff_at(p, x, high - z, 24.0, seed);
                if (f.win.shutters && by && by->kind == 0 && z >= by->z0 && z < by->z1 && near_hole < (by->x1 - by->x0) * 0.46) { // folded open beside it
                    c = Ink(f.win.frame) * (std::fmod(by->z1 - z, 0.08) < 0.03 ? 0.72 : 0.94);
                } else {
                    if (near_hole < (std::max)(0.07, px) && p.stuff != Stuff::glass) c = c.to({232, 228, 220}, 0.45);
                    if (over < 1.2) c = c * (1.0 - 0.10 * (1.0 - over / 1.2) * noise(x, 0.0, 0.08, 24.0, seed + 31)); // what the rain leaves
                    if (z < 0.6) c = c * (0.86 + 0.14 * z / 0.6);                                                      // and the street
                    if (high - z < 0.18) c = c * 0.93;
                }
            }
            put(t.day, i, j, c);
            if (i % 2 == 0 && j % 2 == 0) put(t.night, i / 2, j / 2, n);
        }
    return t;
}
Texture painted_tile(const Paint& p, std::uint32_t seed) {
    Texture t;
    t.day = blank(256, 256);
    for (int j = 0; j < 256; ++j)
        for (int i = 0; i < 256; ++i) put(t.day, i, j, stuff_at(p, (i + 0.5) * kTile / 256, (j + 0.5) * kTile / 256, kTile, seed));
    return t;
}

// ---- the mesh ----
V3 operator-(const V3& a, const V3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
V3 operator+(const V3& a, const V3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
V3 operator*(const V3& a, double k) { return {a[0] * k, a[1] * k, a[2] * k}; }
V3 cross(const V3& a, const V3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double len(const V3& a) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }

struct Maker {
    Made& m;
    std::vector<std::pair<Paint, int>> tiles;
    struct Sheet {
        Front f;
        double w, h;
        int floors, mat;
        float ground, floor;
    };
    std::vector<Sheet> sheets;
    std::string wrong;

    int material(Texture t, const char* what) {
        if (m.textures.size() >= kMostTextures) return wrong = "too many different fronts and colours: at most " + std::to_string(kMostTextures) + " textures", 0;
        char n[40];
        std::snprintf(n, sizeof n, "%s_%d.bmp", what, static_cast<int>(m.textures.size()) + 1);
        t.file = n;
        o3d::Material q{};
        for (int i = 0; i < 4; ++i) q.fixed.diffuse[i] = 1.f;
        q.fixed.power = 10.f;
        q.texture = t.file;
        m.mesh.materials.push_back(std::move(q));
        m.textures.push_back(std::move(t));
        return static_cast<int>(m.textures.size()) - 1;
    }
    int tile(const Paint& p) {
        for (const auto& [q, i] : tiles)
            if (q == p) return i;
        const int i = material(painted_tile(p, 77 + static_cast<std::uint32_t>(p.stuff)), "material");
        return tiles.push_back({p, i}), i;
    }
    // a flat piece; its outside is where it goes round anticlockwise
    void poly(const std::vector<V3>& p, const std::vector<std::array<double, 2>>& uv, int mat) {
        V3 n{};
        for (std::size_t i = 1; i + 1 < p.size(); ++i) n = n + cross(p[i] - p[0], p[i + 1] - p[0]);
        const double l = len(n);
        if (l < 1e-9) return;
        n = n * (1.0 / l);
        const auto b = static_cast<std::uint32_t>(m.mesh.vertices.size());
        for (std::size_t i = 0; i < p.size(); ++i) {
            o3d::Vertex v{};
            for (int k = 0; k < 3; ++k) v.position[k] = static_cast<float>(p[i][static_cast<std::size_t>(k)]), v.normal[k] = static_cast<float>(n[static_cast<std::size_t>(k)]);
            v.uv[0] = static_cast<float>(uv[i][0]), v.uv[1] = static_cast<float>(uv[i][1]);
            m.mesh.vertices.push_back(v);
            m.high = (std::max)(m.high, v.position[2]);
        }
        for (std::uint32_t i = 1; i + 1 < p.size(); ++i) m.mesh.triangles.push_back({b, b + i, b + i + 1, static_cast<std::uint16_t>(mat)});
    }
    void flat(const std::vector<V3>& p, int mat) { // with a texture that repeats: upright if it is a wall, up the slope if a roof
        V3 n{};
        for (std::size_t i = 1; i + 1 < p.size(); ++i) n = n + cross(p[i] - p[0], p[i + 1] - p[0]);
        const double l = len(n);
        if (l < 1e-9) return;
        n = n * (1.0 / l);
        V3 u = cross({0, 0, 1}, n);
        u = len(u) < 1e-6 ? V3{1, 0, 0} : u * (1.0 / len(u));
        const V3 up = cross(n, u);
        std::vector<std::array<double, 2>> uv;
        for (const auto& q : p) uv.push_back({(q[0] * u[0] + q[1] * u[1] + q[2] * u[2]) / kTile, -(q[0] * up[0] + q[1] * up[1] + q[2] * up[2]) / kTile});
        poly(p, uv, mat);
    }
    void both(std::vector<V3> p, int mat) {
        flat(p, mat);
        std::reverse(p.begin(), p.end());
        flat(p, mat);
    }
    void solid(const V3& a, const V3& b, const V3& c, const V3& d, double up, int mat) { // four corners of its bottom, anticlockwise from above
        const V3 h{0, 0, up};
        flat({a + h, b + h, c + h, d + h}, mat), flat({d, c, b, a}, mat);
        flat({a, b, b + h, a + h}, mat), flat({b, c, c + h, b + h}, mat), flat({c, d, d + h, c + h}, mat), flat({d, a, a + h, d + h}, mat);
    }
    void hit(const std::vector<V3>& p) { // (only upright)
        const auto b = static_cast<std::uint32_t>(m.walls.vertices.size());
        const V3 n0 = cross(p[1] - p[0], p[2] - p[0]);
        const V3 n = n0 * (1.0 / (std::max)(1e-9, len(n0)));
        for (const auto& q : p) {
            o3d::Vertex v{};
            for (int k = 0; k < 3; ++k) v.position[k] = static_cast<float>(q[static_cast<std::size_t>(k)]), v.normal[k] = static_cast<float>(n[static_cast<std::size_t>(k)]);
            m.walls.vertices.push_back(v);
        }
        for (std::uint32_t i = 1; i + 1 < p.size(); ++i) m.walls.triangles.push_back({b, b + i, b + i + 1, 0});
    }

    void wall(const Volume& v, const Front& f, const V3& left, const V3& along, const V3& out, double wide, double high) {
        const auto all = holes(f, wide, v);
        int mat = -1;
        for (const auto& s : sheets)
            if (s.f == f && std::fabs(s.w - wide) < 0.01 && std::fabs(s.h - high) < 0.01 && s.floors == v.floors && s.ground == v.ground_h && s.floor == v.floor_h) mat = s.mat;
        if (mat < 0) {
            mat = material(painted_front(f, all, wide, high, 1000u + static_cast<std::uint32_t>(sheets.size()) * 97u), "frente");
            sheets.push_back({f, wide, high, v.floors, mat, v.ground_h, v.floor_h});
        }
        const auto at = [&](double x, double z, double in = 0.0) { return left + along * x + V3{0, 0, z} + out * -in; };
        const auto uv = [&](double x, double z) { return std::array<double, 2>{x / wide, 1.0 - z / high}; };
        // the wall in the pieces that the holes leave, each hole a little way in
        std::vector<double> xs{0, wide}, zs{0, high};
        for (const auto& h : all) xs.push_back(h.x0), xs.push_back(h.x1), zs.push_back(h.z0), zs.push_back(h.z1);
        for (auto* q : {&xs, &zs}) {
            std::sort(q->begin(), q->end());
            q->erase(std::unique(q->begin(), q->end(), [](double a, double b) { return b - a < 1e-4; }), q->end());
        }
        const auto free = [&](double x0, double x1, double z0, double z1) {
            const double x = (x0 + x1) / 2, z = (z0 + z1) / 2;
            return std::none_of(all.begin(), all.end(), [&](const Hole& h) { return x > h.x0 && x < h.x1 && z > h.z0 && z < h.z1; });
        };
        for (std::size_t j = 0; j + 1 < zs.size(); ++j)
            for (std::size_t i = 0; i + 1 < xs.size();) {
                if (!free(xs[i], xs[i + 1], zs[j], zs[j + 1])) {
                    ++i;
                    continue;
                }
                std::size_t e = i + 1;
                while (e + 1 < xs.size() && free(xs[e], xs[e + 1], zs[j], zs[j + 1])) ++e;
                poly({at(xs[i], zs[j]), at(xs[e], zs[j]), at(xs[e], zs[j + 1]), at(xs[i], zs[j + 1])}, {uv(xs[i], zs[j]), uv(xs[e], zs[j]), uv(xs[e], zs[j + 1]), uv(xs[i], zs[j + 1])}, mat);
                i = e;
            }
        for (const auto& h : all) {
            const double in = h.kind == 3 ? 0.08 : 0.14, e = 0.02;
            poly({at(h.x0, h.z0, in), at(h.x1, h.z0, in), at(h.x1, h.z1, in), at(h.x0, h.z1, in)}, {uv(h.x0, h.z0), uv(h.x1, h.z0), uv(h.x1, h.z1), uv(h.x0, h.z1)}, mat);
            const auto side = [&](const V3& a, const V3& b, const V3& c, const V3& d, double x0, double z0, double x1, double z1) { poly({a, b, c, d}, {uv(x0, z0), uv(x1, z1), uv(x1, z1), uv(x0, z0)}, mat); };
            side(at(h.x0, h.z1), at(h.x0, h.z0), at(h.x0, h.z0, in), at(h.x0, h.z1, in), h.x0 - e, h.z1, h.x0 - e, h.z0);
            side(at(h.x1, h.z0), at(h.x1, h.z1), at(h.x1, h.z1, in), at(h.x1, h.z0, in), h.x1 + e, h.z0, h.x1 + e, h.z1);
            side(at(h.x1, h.z1), at(h.x0, h.z1), at(h.x0, h.z1, in), at(h.x1, h.z1, in), h.x1, h.z1 + e, h.x0, h.z1 + e);
            if (h.z0 > 0.01) side(at(h.x0, h.z0), at(h.x1, h.z0), at(h.x1, h.z0, in), at(h.x0, h.z0, in), h.x0, h.z0 - e, h.x1, h.z0 - e);
        }
        hit({at(0, 0), at(wide, 0), at(wide, high), at(0, high)});
    }

    void volume(const Volume& v) {
        const double x0 = v.x - v.w / 2.0, x1 = v.x + v.w / 2.0, y0 = v.y - v.d / 2.0, y1 = v.y + v.d / 2.0, z0 = v.base, high = v.height(), z1 = z0 + high;
        wall(v, v.fronts[0], {x0, y0, z0}, {1, 0, 0}, {0, -1, 0}, v.w, high);
        wall(v, v.fronts[1], {x1, y0, z0}, {0, 1, 0}, {1, 0, 0}, v.d, high);
        wall(v, v.fronts[2], {x1, y1, z0}, {-1, 0, 0}, {0, 1, 0}, v.w, high);
        wall(v, v.fronts[3], {x0, y1, z0}, {0, -1, 0}, {-1, 0, 0}, v.d, high);
        if (z0 > 0.05) flat({{x0, y1, z0}, {x1, y1, z0}, {x1, y0, z0}, {x0, y0, z0}}, tile(v.fronts[0].wall));
        const int r = tile(v.roof.paint);
        const auto own = [&](int side) { return tile(v.fronts[static_cast<std::size_t>(side)].wall); };
        if (v.roof.kind == Roof::Kind::flat) {
            const double p = v.roof.parapet, t = 0.2;
            flat({{x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}}, r);
            if (p > 0.02 && v.w > 1 && v.d > 1) {
                const double a = x0 - 0.03, b = x1 + 0.03, c = y0 - 0.03, d = y1 + 0.03;
                solid({a, c, z1}, {b, c, z1}, {b, c + t, z1}, {a, c + t, z1}, p, own(0));
                solid({a, d - t, z1}, {b, d - t, z1}, {b, d, z1}, {a, d, z1}, p, own(2));
                solid({b - t, c + t, z1}, {b, c + t, z1}, {b, d - t, z1}, {b - t, d - t, z1}, p, own(1));
                solid({a, c + t, z1}, {a + t, c + t, z1}, {a + t, d - t, z1}, {a, d - t, z1}, p, own(3));
            }
            return;
        }
        const double slope = std::tan(v.roof.pitch * kPi / 180.0), e = v.roof.eaves, thick = 0.14;
        // as if its ridge went along u; (u, s) -> (x, y)
        const bool ax = v.roof.along_x;
        const double U = ax ? v.w / 2.0 : v.d / 2.0, S = ax ? v.d / 2.0 : v.w / 2.0;
        const auto at = [&](double u, double s, double z) { return ax ? V3{v.x + u, v.y + s, z} : V3{v.x - s, v.y + u, z}; };
        // each slope a slab: its top, its underside and its edges
        const auto slab = [&](const std::vector<V3>& top) {
            flat(top, r);
            std::vector<V3> under;
            for (auto i = top.rbegin(); i != top.rend(); ++i) under.push_back(*i + V3{0, 0, -thick});
            flat(under, r);
            for (std::size_t i = 0; i < top.size(); ++i) {
                const V3 a = top[i], b = top[(i + 1) % top.size()];
                flat({a + V3{0, 0, -thick}, b + V3{0, 0, -thick}, b, a}, r);
            }
        };
        const double lift = thick * 0.9;
        if (v.roof.kind == Roof::Kind::shed) {
            const double low = z1 + lift - e * slope, top = z1 + lift + (2 * S + e) * slope;
            slab({at(-U - e, -S - e, low), at(U + e, -S - e, low), at(U + e, S + e, top), at(-U - e, S + e, top)});
            const double rise = 2 * S * slope;
            flat({at(U, -S, z1), at(U, S, z1), at(U, S, z1 + rise)}, own(ax ? 1 : 2));
            flat({at(-U, S, z1), at(-U, -S, z1), at(-U, S, z1 + rise)}, own(ax ? 3 : 0));
            flat({at(U, S, z1), at(-U, S, z1), at(-U, S, z1 + rise), at(U, S, z1 + rise)}, own(ax ? 2 : 3));
            return;
        }
        const double ridge = z1 + lift + S * slope, low = z1 + lift - e * slope;
        if (v.roof.kind == Roof::Kind::gable) {
            slab({at(-U - e, -S - e, low), at(U + e, -S - e, low), at(U + e, 0, ridge), at(-U - e, 0, ridge)});
            slab({at(U + e, S + e, low), at(-U - e, S + e, low), at(-U - e, 0, ridge), at(U + e, 0, ridge)});
            flat({at(U, -S, z1), at(U, S, z1), at(U, 0, z1 + S * slope)}, own(ax ? 1 : 2));
            flat({at(-U, S, z1), at(-U, -S, z1), at(-U, 0, z1 + S * slope)}, own(ax ? 3 : 0));
            return;
        }
        // four slopes, all alike: the ridge is what the longer side has left
        const double in = (std::min)(S, U), rl = U - in, rs = S - in, peak = z1 + lift + in * slope;
        slab({at(-U - e, -S - e, low), at(U + e, -S - e, low), at(rl, -rs, peak), at(-rl, -rs, peak)});
        slab({at(U + e, S + e, low), at(-U - e, S + e, low), at(-rl, rs, peak), at(rl, rs, peak)});
        slab({at(U + e, -S - e, low), at(U + e, S + e, low), at(rl, rs, peak), at(rl, -rs, peak)});
        slab({at(-U - e, S + e, low), at(-U - e, -S - e, low), at(-rl, -rs, peak), at(-rl, rs, peak)});
    }

    void detail(const Detail& q) {
        const double c = std::cos(q.turn * kPi / 180.0), s = std::sin(q.turn * kPi / 180.0);
        const auto at = [&](double x, double y, double z) { return V3{q.x + x * c + y * s, q.y - x * s + y * c, q.z + z}; };
        const double w = q.w / 2.0, d = q.d / 2.0, h = q.h;
        const auto box = [&](double x0, double x1, double y0, double y1, double z0, double z1, int mat) { solid(at(x0, y0, z0), at(x1, y0, z0), at(x1, y1, z0), at(x0, y1, z0), z1 - z0, mat); };
        using K = Detail::Kind;
        if (q.kind == K::window || q.kind == K::door) { // a leaf with its picture on the front (-y)
            Front f;
            f.wall = {Stuff::plaster, q.paint.color}, f.win.frame = q.paint.color;
            const std::vector<Hole> one{{0.0, q.w, 0.0, q.h, q.kind == K::window ? 0 : 1, q.paint.color}};
            const int mat = material(painted_front(f, one, q.w, q.h, 4000u + static_cast<std::uint32_t>(m.textures.size())), q.kind == K::window ? "ventana" : "puerta");
            box(-w, w, -d, d, 0, h, tile(f.wall));
            poly({at(-w, -d - 0.004, 0), at(w, -d - 0.004, 0), at(w, -d - 0.004, h), at(-w, -d - 0.004, h)}, {{0, 1}, {1, 1}, {1, 0}, {0, 0}}, mat);
            return;
        }
        const int mat = tile(q.paint);
        switch (q.kind) {
        case K::cylinder: {
            const int n = 14;
            std::vector<V3> lid;
            for (int i = 0; i < n; ++i) lid.push_back(at(w * std::cos(2 * kPi * i / n), d * std::sin(2 * kPi * i / n), h));
            flat(lid, mat);
            for (int i = 0; i < n; ++i) {
                const V3 a = lid[static_cast<std::size_t>(i)], b = lid[static_cast<std::size_t>((i + 1) % n)];
                flat({a + V3{0, 0, -h}, b + V3{0, 0, -h}, b, a}, mat);
            }
            std::vector<V3> under;
            for (auto i = lid.rbegin(); i != lid.rend(); ++i) under.push_back(*i + V3{0, 0, -h});
            flat(under, mat);
            break;
        }
        case K::wedge: // high at the back
            flat({at(-w, -d, 0), at(w, -d, 0), at(w, d, h), at(-w, d, h)}, mat);
            flat({at(w, d, 0), at(-w, d, 0), at(-w, d, h), at(w, d, h)}, mat);
            flat({at(w, -d, 0), at(w, d, 0), at(w, d, h)}, mat), flat({at(-w, d, 0), at(-w, -d, 0), at(-w, d, h)}, mat);
            flat({at(-w, d, 0), at(w, d, 0), at(w, -d, 0), at(-w, -d, 0)}, mat);
            break;
        case K::awning: // cloth: low at the front, with its hem
            both({at(-w, -d, 0.0), at(w, -d, 0.0), at(w, d, h), at(-w, d, h)}, mat);
            both({at(-w, -d, -0.2), at(w, -d, -0.2), at(w, -d, 0.0), at(-w, -d, 0.0)}, mat);
            break;
        case K::balcony: {
            box(-w, w, -d, d, 0, 0.16, mat);
            const Paint iron{Stuff::plaster, {58, 60, 62}};
            const int k = tile(iron);
            const double t = 0.03, top = (std::max)(0.5, h);
            box(-w, w, -d, -d + t, top - 0.05, top, k), box(-w, -w + t, -d + t, d, top - 0.05, top, k), box(w - t, w, -d + t, d, top - 0.05, top, k);
            const int n = (std::clamp)(static_cast<int>(q.w / 0.16), 2, 80), e = (std::clamp)(static_cast<int>(q.d / 0.16), 1, 30);
            for (int i = 0; i <= n; ++i) {
                const double x = -w + t / 2 + (q.w - t) * i / n;
                both({at(x - 0.009, -d + t / 2, 0.16), at(x + 0.009, -d + t / 2, 0.16), at(x + 0.009, -d + t / 2, top - 0.05), at(x - 0.009, -d + t / 2, top - 0.05)}, k);
            }
            for (int i = 1; i < e; ++i)
                for (const double x : {-w + t / 2, w - t / 2}) {
                    const double y = -d + q.d * i / e;
                    both({at(x, y - 0.009, 0.16), at(x, y + 0.009, 0.16), at(x, y + 0.009, top - 0.05), at(x, y - 0.009, top - 0.05)}, k);
                }
            break;
        }
        case K::steps: {
            const int n = (std::clamp)(static_cast<int>(std::lround(h / 0.17)), 1, 40);
            for (int i = 0; i < n; ++i) box(-w, w, -d + q.d * i / n, i + 1 == n ? d : -d + q.d * (i + 1) / n, 0, h * (i + 1) / n, mat);
            break;
        }
        case K::railing: {
            box(-w, w, -0.025, 0.025, h - 0.05, h, mat), box(-w, w, -0.015, 0.015, h * 0.5 - 0.015, h * 0.5 + 0.015, mat);
            const int n = (std::clamp)(static_cast<int>(std::ceil(q.w / 1.5)), 1, 60);
            for (int i = 0; i <= n; ++i) {
                const double x = -w + 0.025 + (q.w - 0.05) * i / n;
                box(x - 0.02, x + 0.02, -0.02, 0.02, 0, h - 0.05, mat);
            }
            break;
        }
        default: box(-w, w, -d, d, 0, h, mat);
        }
        // (a bus stops at what is big and near the ground)
        if ((q.kind == K::box || q.kind == K::cylinder || q.kind == K::steps || q.kind == K::wedge) && q.z < 2.5f && q.w > 0.3f && q.d > 0.3f && q.h > 0.4f) {
            const V3 a = at(-w, -d, 0), b = at(w, -d, 0), e = at(w, d, 0), f = at(-w, d, 0), u{0, 0, h};
            hit({a, b, b + u, a + u}), hit({b, e, e + u, b + u}), hit({e, f, f + u, e + u}), hit({f, a, a + u, f + u});
        }
    }
};

// ---- what was asked for ----
struct Reader {
    std::string wrong;
    void say(const std::string& s) {
        if (wrong.empty()) wrong = s;
    }
    float num(const Json& a, const char* k, float was, float lo, float hi) {
        const Json* v = a.find(k);
        if (!v) return was;
        const double d = v->is_number() ? v->as_number() : NAN;
        if (!(d >= lo && d <= hi)) return say(std::string(k) + " must be from " + Json::format_number(lo) + " to " + Json::format_number(hi)), was;
        return static_cast<float>(d);
    }
    int whole(const Json& a, const char* k, int was, int lo, int hi) { return static_cast<int>(std::lround(num(a, k, static_cast<float>(was), static_cast<float>(lo), static_cast<float>(hi)))); }
    bool yes(const Json& a, const char* k, bool was) {
        const Json* v = a.find(k);
        return v ? v->as_bool() : was;
    }
    Rgb color(const Json& a, const char* k, Rgb was) {
        const Json* v = a.find(k);
        if (!v) return was;
        const auto c = read_color(v->as_string());
        if (!c) say(std::string(k) + " must be a colour like #c8b49a");
        return c.value_or(was);
    }
    Paint paint(const Json& a, Paint p, const char* material = "material", const char* col = "color") {
        static constexpr const char* kNames[] = {"plaster", "brick", "stone", "wood", "concrete", "tiles", "metal", "glass", "roof_tiles", "slate", "gravel", "grass"};
        if (const Json* v = a.find(material)) {
            const auto i = std::find_if(std::begin(kNames), std::end(kNames), [&](const char* n) { return v->as_string() == n; });
            if (i == std::end(kNames)) return say(std::string("there is no material \"") + v->as_string().substr(0, 30) + "\""), p;
            static constexpr Rgb kOwn[] = {{214, 204, 186}, {150, 78, 60}, {176, 168, 152}, {146, 108, 74}, {166, 164, 158}, {206, 208, 204}, {150, 156, 160}, {92, 122, 140}, {150, 74, 52}, {74, 78, 86}, {128, 124, 118}, {86, 112, 58}};
            p.stuff = static_cast<Stuff>(i - std::begin(kNames)), p.color = kOwn[i - std::begin(kNames)];
        }
        p.color = color(a, col, p.color);
        return p;
    }
    Front front(const Json& a, Front f) {
        f.wall = paint(a, f.wall);
        f.shop = yes(a, "shop", f.shop);
        if (a.find("plinth")) f.base_h = num(a, "plinth", f.base_h, 0.f, 6.f);
        f.base = paint(a, f.base, "plinth_material", "plinth_color");
        if (const Json& w = a.get("windows"); w.is_object()) {
            f.win.each_floor = whole(w, "each_floor", f.win.each_floor, 0, 60);
            f.win.w = num(w, "width", f.win.w, 0.3f, 8.f), f.win.h = num(w, "height", f.win.h, 0.3f, 5.f), f.win.sill = num(w, "sill", f.win.sill, 0.f, 3.f);
            f.win.ground = yes(w, "ground_floor", f.win.ground), f.win.shutters = yes(w, "shutters", f.win.shutters);
            f.win.frame = color(w, "frame", f.win.frame), f.win.glass = color(w, "glass", f.win.glass);
        }
        if (const Json* d = a.find("doors")) {
            f.doors.clear();
            for (const auto& q : d->items()) {
                if (f.doors.size() >= 20) return say("at most 20 doors on a side"), f;
                Door o;
                o.at = num(q, "at", o.at, 0.f, 1.f), o.w = num(q, "width", o.w, 0.5f, 8.f), o.h = num(q, "height", o.h, 1.5f, 6.f);
                o.color = color(q, "color", o.color), o.glass = yes(q, "glass", o.glass);
                f.doors.push_back(o);
            }
        }
        return f;
    }
    Volume volume(const Json& a, Volume v) {
        v.w = num(a, "width", v.w, 1.f, 150.f), v.d = num(a, "depth", v.d, 1.f, 150.f);
        v.floors = whole(a, "floors", v.floors, 1, 80);
        v.floor_h = num(a, "floor_height", v.floor_h, 2.f, 12.f), v.ground_h = num(a, "ground_floor_height", v.floor_h, 2.f, 15.f);
        v.x = num(a, "wing_x", v.x, -150.f, 150.f), v.y = num(a, "wing_y", v.y, -150.f, 150.f), v.base = num(a, "up", v.base, 0.f, 200.f);
        if (const Json& r = a.get("roof"); r.is_object()) {
            const auto& k = r.get("kind").as_string();
            if (!k.empty()) v.roof.kind = k == "flat" ? Roof::Kind::flat : k == "hip" ? Roof::Kind::hip : k == "shed" ? Roof::Kind::shed : Roof::Kind::gable;
            if (k == "flat") v.roof.paint = {Stuff::gravel, {128, 124, 118}};
            v.roof.pitch = num(r, "pitch", v.roof.pitch, 3.f, 65.f), v.roof.eaves = num(r, "eaves", v.roof.eaves, 0.f, 2.f), v.roof.parapet = num(r, "parapet", v.roof.parapet, 0.f, 3.f);
            v.roof.along_x = yes(r, "ridge_along_front", v.w >= v.d);
            v.roof.paint = paint(r, v.roof.paint);
        } else {
            v.roof.along_x = v.w >= v.d;
        }
        Front all = v.fronts[0];
        if (const Json& w = a.get("walls"); w.is_object()) {
            all = front(w, all);
            for (auto& f : v.fronts) f = all;
        }
        static constexpr const char* kSides[] = {"front", "right", "back", "left"};
        for (std::size_t i = 0; i < 4; ++i)
            if (const Json& s = a.get(kSides[i]); s.is_object()) v.fronts[i] = front(s, v.fronts[i]);
        return v;
    }
    void details(const Json& a, Building& b) {
        static constexpr const char* kKinds[] = {"box", "cylinder", "wedge", "awning", "balcony", "steps", "railing", "window", "door"};
        for (const auto& q : a.items()) {
            if (b.details.size() >= 300) return say("at most 300 details");
            Detail d;
            const auto i = std::find_if(std::begin(kKinds), std::end(kKinds), [&](const char* n) { return q.get("kind").as_string() == n; });
            if (i == std::end(kKinds)) return say("there is no such kind of detail");
            d.kind = static_cast<Detail::Kind>(i - std::begin(kKinds));
            using K = Detail::Kind;
            static constexpr float kSize[][3] = {{1, 1, 1}, {0.3f, 0.3f, 3}, {2, 1, 1}, {3, 1.2f, 0.5f}, {2.4f, 1, 1.1f}, {1.6f, 0.9f, 0.5f}, {3, 0.1f, 1}, {1.2f, 0.06f, 1.4f}, {1, 0.06f, 2.1f}};
            const auto& s = kSize[static_cast<int>(d.kind)];
            d.x = num(q, "x", 0.f, -200.f, 200.f), d.y = num(q, "y", 0.f, -200.f, 200.f), d.z = num(q, "z", 0.f, -5.f, 400.f), d.turn = num(q, "turn", 0.f, -360.f, 360.f);
            d.w = num(q, "width", s[0], 0.02f, 100.f), d.d = num(q, "depth", s[1], 0.02f, 100.f), d.h = num(q, "height", s[2], 0.02f, 100.f);
            d.paint = paint(q, d.kind == K::awning ? Paint{Stuff::plaster, {164, 52, 44}} : d.kind == K::balcony || d.kind == K::steps ? Paint{Stuff::concrete, {176, 172, 164}} : d.kind == K::door ? Paint{Stuff::wood, {92, 62, 42}} : Paint{Stuff::plaster, {226, 224, 218}});
            b.details.push_back(d);
        }
    }
};
std::string plain(std::string s) { // (one line of a file OMSI reads as Windows-1252)
    std::erase_if(s, [](char c) { return static_cast<unsigned char>(c) < 32; });
    return s;
}

} // namespace

std::optional<Rgb> read_color(const std::string& s) {
    if (s.size() != 7 || s[0] != '#') return std::nullopt;
    Rgb c{};
    for (std::size_t i = 0; i < 6; ++i) {
        const char h = s[i + 1];
        const int d = h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : -1;
        if (d < 0) return std::nullopt;
        c[i / 2] = static_cast<std::uint8_t>(c[i / 2] * 16 + d);
    }
    return c;
}

std::string read_building(const Json& a, Building& b) {
    Reader r;
    b = {};
    b.name = plain(a.get("name").as_string());
    if (b.name.empty()) return "give it a name";
    Volume v;
    for (auto& f : v.fronts) f.win.each_floor = -1;
    v.fronts[0].doors.push_back({});
    // (walls for all, without the door of the front going to every side)
    if (a.get("walls").is_object() && !a.get("walls").find("doors")) {
        v.fronts[0].doors.clear();
        v = r.volume(a, v);
        if (!a.get("front").find("doors")) v.fronts[0].doors.push_back({});
    } else {
        v = r.volume(a, v);
    }
    b.volumes.push_back(v);
    for (const auto& w : a.get("wings").items()) {
        if (b.volumes.size() > 12) return "at most 12 wings";
        Volume q = v; // (the same look unless it says otherwise, and no doors of its own accord)
        q.base = 0.f;
        for (auto& f : q.fronts) f.doors.clear(), f.shop = false;
        b.volumes.push_back(r.volume(w, q));
    }
    r.details(a.get("details"), b);
    return r.wrong;
}

std::string read_details(const Json& a, Building& b) {
    Reader r;
    b = {};
    b.name = plain(a.get("name").as_string());
    if (b.name.empty()) return "give it a name";
    r.details(a.get("details"), b);
    if (r.wrong.empty() && b.details.empty()) return "say which details";
    return r.wrong;
}

std::string make(const Building& b, Made& m) {
    m = {};
    m.mesh.z_up = m.walls.z_up = true;
    Maker k{m, {}, {}, {}};
    for (const auto& v : b.volumes) {
        k.volume(v);
        if (k.wrong.empty() && m.mesh.triangles.size() > kMostTriangles) k.wrong = "that has too many pieces";
        if (!k.wrong.empty()) return k.wrong;
    }
    for (const auto& d : b.details) {
        k.detail(d);
        if (k.wrong.empty() && m.mesh.triangles.size() > kMostTriangles) k.wrong = "that has too many pieces";
        if (!k.wrong.empty()) return k.wrong;
    }
    if (m.mesh.triangles.empty()) return "there is nothing to make";
    if (!m.walls.triangles.empty()) m.walls.materials.push_back(m.mesh.materials.front());
    return {};
}

std::string folder_name(const std::string& name) {
    std::string o;
    for (std::size_t i = 0; i < name.size() && o.size() < 40; ++i) {
        auto c = static_cast<unsigned char>(name[i]);
        if (c == 0xC3 && i + 1 < name.size()) { // the letters with something on them
            static constexpr char kPlain[] = "aaaaaaaceeeeiiiidnooooo_ouuuuypsaaaaaaaceeeeiiiidnooooo_ouuuuypy";
            c = static_cast<unsigned char>(kPlain[static_cast<unsigned char>(name[++i]) & 63]);
        }
        const bool fine = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (fine) o += static_cast<char>(c);
        else if (!o.empty() && o.back() != '_') o += '_';
    }
    while (!o.empty() && o.back() == '_') o.pop_back();
    std::string low = o;
    for (char& c : low)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + 32);
    const bool kept = low == "con" || low == "prn" || low == "aux" || low == "nul" || (low.size() == 4 && (low.rfind("com", 0) == 0 || low.rfind("lpt", 0) == 0));
    return o.empty() ? "objeto" : kept ? "o_" + o : o;
}

bool write_bmp(const std::filesystem::path& p, const Image& i) {
    const std::uint32_t row = (static_cast<std::uint32_t>(i.w) * 3 + 3) & ~3u, size = row * static_cast<std::uint32_t>(i.h);
    std::array<std::uint8_t, 54> h{'B', 'M'};
    const auto u32 = [&](std::size_t at, std::uint32_t v) {
        for (std::size_t k = 0; k < 4; ++k) h[at + k] = static_cast<std::uint8_t>(v >> 8 * k);
    };
    u32(2, 54 + size), u32(10, 54), u32(14, 40), u32(18, static_cast<std::uint32_t>(i.w)), u32(22, static_cast<std::uint32_t>(i.h)), u32(34, size);
    h[26] = 1, h[28] = 24;
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(h.data()), 54);
    std::vector<char> line(row, 0);
    for (int y = i.h - 1; y >= 0; --y) {
        std::copy_n(i.bgr.begin() + static_cast<std::ptrdiff_t>(y) * i.w * 3, i.w * 3, line.begin());
        o.write(line.data(), static_cast<std::streamsize>(row));
    }
    return static_cast<bool>(o);
}

std::string write(const std::filesystem::path& dir, const std::string& stem, const Made& m) {
    std::error_code ec;
    if (std::filesystem::exists(dir, ec) || ec) return "there is already something in that folder";
    std::filesystem::create_directories(dir / "model", ec);
    if (!ec) std::filesystem::create_directories(dir / "texture", ec);
    if (ec) return "its folder could not be made";
    bool ok = o3d::write_o3d_file(dir / "model" / (stem + ".o3d"), m.mesh);
    const bool walls = !m.walls.triangles.empty();
    if (walls) ok = ok && o3d::write_o3d_file(dir / "model" / (stem + "_c.o3d"), m.walls);
    std::ofstream o(dir / (stem + ".sco"), std::ios::binary | std::ios::trunc);
    const auto l = [&](const std::string& s) { o << s << "\r\n"; };
    l("[friendlyname]"), l(stem), l(""), l("[groups]"), l("2"), l("Buildings"), l("Feditor"), l("");
    if (walls) l("[collision_mesh]"), l(stem + "_c.o3d"), l("");
    l("[mesh]"), l(stem + ".o3d"), l("");
    for (const auto& t : m.textures) {
        ok = ok && write_bmp(dir / "texture" / t.file, t.day);
        if (t.night.w == 0) continue;
        const auto n = t.file.substr(0, t.file.size() - 4) + "_noche.bmp";
        ok = ok && write_bmp(dir / "texture" / n, t.night);
        l("[matl]"), l(t.file), l("0"), l(""), l("[matl_nightmap]"), l(n), l("");
    }
    l("[fixed]"), l("");
    o.close();
    if (ok && o) return {};
    std::filesystem::remove_all(dir, ec); // (it was made here just now)
    return "it could not be written";
}

} // namespace omsi::own_building
