// The street lamps' models and their one picture (lamp_looks.hpp): posts, arms and fittings of tubes and turned pieces.
#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <mutex>

#include "routegen/art.hpp"
#include "routegen/lamp_looks.hpp"

namespace fs = std::filesystem;

namespace omsi::routegen {
namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr const char *kDay = "f4_farol.dds", *kNight = "f4_farol_noche.dds";
constexpr int kW = 256, kH = 512;

using P3 = std::array<double, 3>;
P3 operator+(const P3& a, const P3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
P3 operator-(const P3& a, const P3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
P3 operator*(const P3& a, double k) { return {a[0] * k, a[1] * k, a[2] * k}; }
P3 cross3(const P3& a, const P3& b) { return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]}; }
double len3(const P3& a) { return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]); }
P3 unit(const P3& a) {
    const double l = len3(a);
    return l > 1e-9 ? a * (1 / l) : P3{0, 0, 1};
}

// The picture: six strips as high as itself, for posts and arms (their top the picture's); then a column of lenses and small patches.
enum Strip { sConcrete, sWood, sSteel, sPaint, sIron, sWhite };
enum Patch { pLedWhite, pLedWarm, pSodium, pBallWhite, pBallWarm, pGlass, pAlu, pDark, pCeramic, pGold, pFooting, pCopper, pBand, pBlack };

struct Box { // in pixels
    double x0, y0, x1, y1;
};
Box strip_box(int s) { return {s * 32 + 3.0, 4, s * 32 + 29.0, kH - 4.0}; }
Box patch_box(int p) {
    if (p < pAlu) return {195, p * 64 + 3.0, 253, p * 64 + 61.0};
    const int k = p - pAlu;
    return {192 + (k % 2) * 32 + 4.0, 384 + (k / 2) * 32 + 4.0, 192 + (k % 2) * 32 + 28.0, 384 + (k / 2) * 32 + 28.0};
}

struct Maker {
    o3d::WritableMesh m;

    std::uint32_t point(const P3& p, const P3& n, double px, double py) {
        o3d::Vertex v{};
        for (std::size_t k = 0; k < 3; ++k) v.position[k] = static_cast<float>(p[k]), v.normal[k] = static_cast<float>(n[k]);
        v.uv[0] = static_cast<float>(px / kW), v.uv[1] = static_cast<float>(py / kH);
        m.vertices.push_back(v);
        return static_cast<std::uint32_t>(m.vertices.size() - 1);
    }
    // seen from where its corners turn against the clock; the picture's box over it, a at its bottom left
    void quad(const P3& a, const P3& b, const P3& c, const P3& d, const Box& t) {
        const P3 n = unit(cross3(c - a, d - b));
        const auto i = point(a, n, t.x0, t.y1);
        point(b, n, t.x1, t.y1), point(c, n, t.x1, t.y0), point(d, n, t.x0, t.y0);
        m.triangles.push_back({i, i + 1, i + 2, 0}), m.triangles.push_back({i, i + 2, i + 3, 0});
    }
    void fan(const std::vector<P3>& p, const P3& n, const Box& t) { // flat, one plain spot of the picture
        const double x = (t.x0 + t.x1) / 2, y = (t.y0 + t.y1) / 2;
        const auto i = point(p[0], n, x, y);
        for (std::size_t k = 1; k < p.size(); ++k) point(p[k], n, x, y);
        for (std::uint32_t k = 1; k + 1 < p.size(); ++k) m.triangles.push_back({i, i + k, i + k + 1, 0});
    }
    // A tube through some places, thick as r says at each. t: the piece of the picture along it
    void pipe(const std::vector<P3>& p, const std::vector<double>& r, int sides, const Box& t, bool cap = true) {
        std::vector<double> at(p.size(), 0.0);
        for (std::size_t i = 1; i < p.size(); ++i) at[i] = at[i - 1] + len3(p[i] - p[i - 1]);
        const P3 along = unit(p.back() - p.front());
        const P3 ref = std::fabs(along[0]) > 0.8 ? P3{0, 1, 0} : P3{1, 0, 0};
        std::vector<P3> last;
        P3 out{};
        std::uint32_t from = 0;
        for (std::size_t i = 0; i < p.size(); ++i) {
            const P3 d = unit(p[(std::min)(i + 1, p.size() - 1)] - p[i ? i - 1 : 0]), side = unit(ref - d * (ref[0] * d[0] + ref[1] * d[1] + ref[2] * d[2])), up = cross3(d, side);
            const double y = t.y0 + (t.y1 - t.y0) * (at.back() > 0 ? 1 - at[i] / at.back() : 0);
            const auto first = static_cast<std::uint32_t>(m.vertices.size());
            last.clear();
            for (int k = 0; k <= sides; ++k) {
                const double a = 2 * kPi * k / sides;
                const P3 n = side * std::cos(a) + up * std::sin(a);
                point(p[i] + n * r[i], n, t.x0 + (t.x1 - t.x0) * k / sides, y);
                if (k < sides) last.push_back(p[i] + n * r[i]);
            }
            if (i)
                for (int k = 0; k < sides; ++k) {
                    const auto a = from + static_cast<std::uint32_t>(k), b = first + static_cast<std::uint32_t>(k);
                    m.triangles.push_back({a, a + 1, b + 1, 0}), m.triangles.push_back({a, b + 1, b, 0});
                }
            from = first, out = d;
        }
        if (cap && r.back() > 0.004) fan(last, out, {t.x0, t.y0, t.x1, t.y0 + 8});
    }
    // Turned on a lathe about (x, y): its outline from below up, {radius, height}. smooth: a ball, not a stack of rings
    void turned(double x, double y, const std::vector<std::array<double, 2>>& o, int sides, const Box& t, bool smooth = false, double twist = 0) {
        const auto slope = [&](std::size_t i) { // of the piece from i on: outwards, up
            const double dr = o[i + 1][0] - o[i][0], dz = o[i + 1][1] - o[i][1], l = (std::max)(1e-9, std::hypot(dr, dz));
            return std::array<double, 2>{dz / l, -dr / l};
        };
        double z0 = 1e9, z1 = -1e9;
        for (const auto& q : o) z0 = (std::min)(z0, q[1]), z1 = (std::max)(z1, q[1]);
        for (std::size_t i = 0; i + 1 < o.size(); ++i) {
            auto a = slope(i), b = a;
            if (smooth) {
                if (i) a = {a[0] + slope(i - 1)[0], a[1] + slope(i - 1)[1]};
                if (i + 2 < o.size()) b = {b[0] + slope(i + 1)[0], b[1] + slope(i + 1)[1]};
            }
            const auto first = static_cast<std::uint32_t>(m.vertices.size());
            for (int k = 0; k <= sides; ++k)
                for (int e = 0; e < 2; ++e) {
                    const double w = 2 * kPi * k / sides + twist, c = std::cos(w), s = std::sin(w);
                    const auto& n = e ? b : a;
                    const auto& q = o[i + static_cast<std::size_t>(e)];
                    point({x + c * q[0], y + s * q[0], q[1]}, unit({c * n[0], s * n[0], n[1]}), t.x0 + (t.x1 - t.x0) * k / sides, t.y1 + (t.y0 - t.y1) * (std::fabs(z1 - z0) > 1e-9 ? (q[1] - z0) / (z1 - z0) : 0.5));
                }
            for (int k = 0; k < sides; ++k) {
                const auto q = first + static_cast<std::uint32_t>(k) * 2;
                if (o[i][0] > 1e-6) m.triangles.push_back({q, q + 2, q + 3, 0});
                if (o[i + 1][0] > 1e-6) m.triangles.push_back({q, q + 3, q + 1, 0});
            }
        }
    }
    void block(const P3& a, const P3& b, const Box& t) { // from its lowest corner to its highest
        const P3 p[8] = {{a[0], a[1], a[2]}, {b[0], a[1], a[2]}, {b[0], b[1], a[2]}, {a[0], b[1], a[2]}, {a[0], a[1], b[2]}, {b[0], a[1], b[2]}, {b[0], b[1], b[2]}, {a[0], b[1], b[2]}};
        for (const auto& f : {std::array{0, 1, 5, 4}, std::array{1, 2, 6, 5}, std::array{2, 3, 7, 6}, std::array{3, 0, 4, 7}, std::array{4, 5, 6, 7}, std::array{3, 2, 1, 0}})
            quad(p[f[0]], p[f[1]], p[f[2]], p[f[3]], t);
    }
};

// Part of a strip, from u to v of its height (0 its top)
Box part(int strip, double u = 0, double v = 1) {
    const Box b = strip_box(strip);
    return {b.x0, b.y0 + (b.y1 - b.y0) * u, b.x1, b.y0 + (b.y1 - b.y0) * v};
}

struct Head { // where a fitting is: its light's place, and how it looks: along `out` (1 the road, -1 the other half's), its far end up
    double arm, high, tilt, size;
    int out;
    [[nodiscard]] P3 at(double x, double y, double z) const { // of its own frame
        const double c = std::cos(tilt), s = std::sin(tilt);
        return {x * size * out, (arm + (y * c - z * s) * size) * out, high + (y * s + z * c) * size};
    }
    [[nodiscard]] P3 neck() const { return at(0, -0.36, 0.035); } // the arm ends there
};

int lens_of(LampLight l) { return l == LampLight::sodium ? pSodium : l == LampLight::warm ? pLedWarm : pLedWhite; }

// A flat LED fitting
void led_head(Maker& k, const Head& h, LampLight light, int skin, bool eye) {
    struct Cut {
        double y, wide, low, high, top; // half its width below, its underside, its top, half the width there
    };
    static constexpr Cut kCuts[] = {{-0.38, 0.045, 0.0, 0.07, 0.035}, {-0.24, 0.10, 0.002, 0.095, 0.055}, {-0.08, 0.15, 0.002, 0.095, 0.095}, {0.31, 0.15, 0.002, 0.055, 0.115}, {0.37, 0.12, 0.012, 0.04, 0.09}};
    const Box t = patch_box(skin);
    const auto ring = [&](const Cut& c) { return std::array<P3, 4>{h.at(-c.wide, c.y, c.low), h.at(c.wide, c.y, c.low), h.at(c.top, c.y, c.high), h.at(-c.top, c.y, c.high)}; };
    for (std::size_t i = 0; i + 1 < std::size(kCuts); ++i) {
        const auto a = ring(kCuts[i]), b = ring(kCuts[i + 1]);
        for (std::size_t q = 0; q < 4; ++q) k.quad(a[(q + 1) % 4], a[q], b[q], b[(q + 1) % 4], t);
    }
    const auto a = ring(kCuts[0]), b = ring(kCuts[4]);
    k.quad(a[0], a[1], a[2], a[3], t), k.quad(b[1], b[0], b[3], b[2], t);
    // its light, seen from below
    k.quad(h.at(-0.118, 0.29, -0.003), h.at(0.118, 0.29, -0.003), h.at(0.118, -0.06, -0.003), h.at(-0.118, -0.06, -0.003), patch_box(lens_of(light)));
    if (eye) { // the cell that switches it on, above
        const P3 c = h.at(0, -0.15, 0.09);
        k.turned(c[0], c[1], {{0.038, c[2] - 0.01}, {0.038, c[2] + 0.05}, {0.0, c[2] + 0.06}}, 6, patch_box(pDark));
    }
}
// The older one, a long egg with a bowl of glass under it
void cobra_head(Maker& k, const Head& h, LampLight light, int skin, bool eye) {
    static constexpr double kEgg[][3] = {{-0.40, 0.034, 0.034}, {-0.27, 0.075, 0.055}, {-0.08, 0.135, 0.08}, {0.12, 0.16, 0.085}, {0.29, 0.125, 0.065}, {0.38, 0.05, 0.03}}; // y, half its width and its height
    constexpr int kN = 8;
    const Box t = patch_box(skin);
    std::uint32_t from = 0;
    std::vector<P3> end;
    for (std::size_t i = 0; i < std::size(kEgg); ++i) {
        const auto first = static_cast<std::uint32_t>(k.m.vertices.size());
        end.clear();
        for (int q = 0; q <= kN; ++q) {
            const double a = 2 * kPi * q / kN, c = std::cos(a), s = std::sin(a);
            const P3 p = h.at(c * kEgg[i][1], kEgg[i][0], 0.045 + s * kEgg[i][2] * (s < 0 ? 0.55 : 1)), o = h.at(0, kEgg[i][0], 0.045);
            k.point(p, unit(p - o), t.x0 + (t.x1 - t.x0) * (0.5 + 0.5 * c), t.y0 + (t.y1 - t.y0) * static_cast<double>(i) / 5);
            if (q < kN) end.push_back(p);
        }
        if (i)
            for (std::uint32_t q = 0; q < kN; ++q) k.m.triangles.push_back({from + q, first + q + 1, from + q + 1, 0}), k.m.triangles.push_back({from + q, first + q, first + q + 1, 0});
        from = first;
    }
    std::reverse(end.begin(), end.end());
    k.fan(end, unit(h.at(0, 1, 0) - h.at(0, 0, 0)), t);
    // the bowl
    static constexpr double kBowl[][3] = {{-0.10, 0.045, 0.01}, {-0.03, 0.112, 0.055}, {0.10, 0.128, 0.085}, {0.22, 0.10, 0.062}, {0.30, 0.03, 0.012}};
    const Box g = patch_box(lens_of(light));
    for (std::size_t i = 0; i < std::size(kBowl); ++i) {
        const auto first = static_cast<std::uint32_t>(k.m.vertices.size());
        for (int q = 0; q <= 4; ++q) {
            const double a = kPi + kPi * q / 4, c = std::cos(a), s = std::sin(a);
            const P3 p = h.at(c * kBowl[i][1], kBowl[i][0], 0.004 + s * kBowl[i][2]), o = h.at(0, 0.10, 0.03);
            k.point(p, unit(p - o), g.x0 + (g.x1 - g.x0) * (0.5 + 3.6 * c * kBowl[i][1]), g.y0 + (g.y1 - g.y0) * static_cast<double>(i) / 4);
        }
        if (i)
            for (std::uint32_t q = 0; q < 4; ++q) k.m.triangles.push_back({from + q, first + q + 1, from + q + 1, 0}), k.m.triangles.push_back({from + q, first + q, first + q + 1, 0});
        from = first;
    }
    if (eye) {
        const P3 c = h.at(0, -0.12, 0.115);
        k.turned(c[0], c[1], {{0.038, c[2] - 0.02}, {0.038, c[2] + 0.05}, {0.0, c[2] + 0.06}}, 6, patch_box(pDark));
    }
}
void fitting(Maker& k, const Head& h, LampLight light, int skin, bool eye) {
    light == LampLight::sodium ? cobra_head(k, h, light, skin, eye) : led_head(k, h, light, skin, eye);
}

// From a to b: up steeply, then flat (turn 1), or straight there (0)
std::vector<P3> rising(const P3& a, const P3& b, int n, double turn) {
    std::vector<P3> v;
    for (int i = 0; i <= n; ++i) {
        const double t = static_cast<double>(i) / n, up = t + (1 - (1 - t) * (1 - t) - t) * turn;
        v.push_back({a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * up});
    }
    return v;
}
std::vector<double> taper(std::size_t n, double r0, double r1) {
    std::vector<double> v;
    for (std::size_t i = 0; i < n; ++i) v.push_back(r0 + (r1 - r0) * static_cast<double>(i) / static_cast<double>(n - 1));
    return v;
}
void band(Maker& k, double r, double z, double tall, int patch) { k.turned(0, 0, {{r, z}, {r + 0.012, z}, {r + 0.012, z + tall}, {r, z + tall}}, 8, patch_box(patch)); }
void insulator(Maker& k, double x, double y, double z) {
    k.turned(x, y, {{0.012, z}, {0.012, z + 0.05}, {0.045, z + 0.055}, {0.05, z + 0.09}, {0.03, z + 0.11}, {0.036, z + 0.14}, {0.0, z + 0.165}}, 6, patch_box(pCeramic));
}

struct Post {
    double r0, r1, top; // its radius at the ground, at its top; how high it goes
    [[nodiscard]] double at(double z) const { return r0 + (r1 - r0) * (std::clamp)(z / top, 0.0, 1.0); }
};
void stand(Maker& k, LampShape& o, const Post& p, int strip, int sides) {
    k.pipe({{0, 0, -0.5}, {0, 0, 0}, {0, 0, p.top * 0.5}, {0, 0, p.top}}, {p.r0, p.r0, p.at(p.top * 0.5), p.r1}, sides, part(strip));
    o.thick = p.r0;
}
void door(Maker& k, const Post& p, double z) { // where its wires are joined
    const double y = -(p.at(z) + 0.004), w = p.at(z) * 0.6;
    k.quad({-w, y, z}, {w, y, z}, {w, y, z + 0.32}, {-w, y, z + 0.32}, patch_box(pBand));
}
void footing(Maker& k, double r) { k.turned(0, 0, {{r, -0.3}, {r, 0.035}, {r * 0.4, 0.05}}, 8, patch_box(pFooting)); }

void draw(Maker& k, LampShape& o, const LampLook& l) {
    const double h = l.high_dm * 0.1, arm = l.arm_dm * 0.1;
    const auto lit = [&](const Head& f) { o.lights.push_back(f.at(0, 0.11, -0.05)); };
    const auto sides = l.twin ? std::vector<int>{1, -1} : std::vector<int>{1};
    const bool old = l.light == LampLight::sodium;
    switch (l.form) {
    case LampForm::concrete:
    case LampForm::timber: { // a tube held by two bands, a little under the top of the post
        const bool wood = l.form == LampForm::timber;
        const Post p = wood ? Post{0.135, 0.09, h + 0.9} : Post{0.15, 0.085, h + 0.45};
        stand(k, o, p, wood ? sWood : sConcrete, 10);
        const double rise = 0.16 + 0.17 * arm, root = h - rise;
        for (const int s : sides) {
            const Head f{arm, h, 0.13, 0.95, s};
            const double y = (p.at(root) + 0.03) * s;
            k.pipe({{0, y, root - 0.42}, {0, y, root}}, {0.028, 0.028}, 6, part(sSteel, 0.1, 0.2));
            k.pipe(rising({0, y, root - 0.03}, f.neck(), 4, 0.25), taper(5, 0.03, 0.026), 6, part(sSteel, 0.05, 0.3));
            fitting(k, f, l.light, old ? pAlu : pDark, true), lit(f);
        }
        band(k, p.at(root) + 0.004, root - 0.1, 0.05, pAlu), band(k, p.at(root) + 0.004, root - 0.36, 0.05, pAlu);
        if (wood) { // the houses' wires go from post to post on these
            for (const double z : {h + 0.72, h + 0.5, h + 0.28}) insulator(k, 0, p.at(z) + 0.06, z - 0.08);
            k.block({-0.02, p.at(h) - 0.02, h + 0.12}, {0.02, p.at(h) + 0.02, h + 0.72}, patch_box(pBand));
        }
        break;
    }
    case LampForm::bent: {
        const double run = arm - 0.34, up = (std::clamp)(0.75 * run, 0.55, 1.5);
        const Post p{0.09, 0.062, h - up};
        const auto curve = [&](const Head& f) { // a quarter of an ellipse, from the post's end into the fitting
            const P3 n = f.neck();
            std::vector<P3> v;
            for (int i = 0; i <= 8; ++i) v.push_back({0, n[1] * (1 - std::cos(i * kPi / 16)), p.top + (n[2] - p.top) * std::sin(i * kPi / 16)});
            return v;
        };
        k.pipe({{0, 0, -0.4}, {0, 0, 0}, {0, 0, 1.6}, {0, 0, 1.75}, {0, 0, p.top}}, {0.095, 0.095, 0.095, 0.074, 0.06}, 10, part(sSteel, 0.22, 1), false);
        for (const int s : sides) {
            const Head f{arm, h, 0.05, 1.0, s};
            k.pipe(curve(f), taper(9, 0.06, 0.03), 8, part(sSteel, 0, 0.22));
            fitting(k, f, l.light, old ? pAlu : pDark, false), lit(f);
        }
        door(k, {0.095, 0.095, 2}, 0.7), footing(k, 0.17);
        o.thick = 0.095;
        break;
    }
    case LampForm::straight: {
        const bool elbow = arm > 0.85;
        const Post p{0.078, 0.036, elbow ? h - 0.4 : h + 0.05};
        stand(k, o, p, sSteel, 10);
        for (const int s : sides) {
            const Head f{(std::max)(arm, 0.45), h, 0.07, elbow ? 1.0 : 0.9, s};
            const P3 n = f.neck();
            if (elbow) k.pipe({{0, 0, p.top - 0.02}, {0, 0.02 * s, h - 0.22}, {0, 0.09 * s, h - 0.08}, {0, 0.22 * s, h - 0.02}, n}, {0.036, 0.034, 0.032, 0.031, 0.028}, 8, part(sSteel, 0, 0.12));
            else k.pipe({{0, 0.0, h + 0.02}, n + P3{0, 0.02 * s, 0}}, {0.03, 0.028}, 6, part(sSteel, 0, 0.05));
            fitting(k, f, l.light, pDark, false), lit(f);
        }
        door(k, p, 0.75), footing(k, 0.15);
        break;
    }
    case LampForm::collar: { // thick to a man's height, thin from there
        const double top = h - 0.02, wide = h > 7 ? 0.098 : 0.08, thin = h > 7 ? 0.06 : 0.045;
        k.pipe({{0, 0, -0.4}, {0, 0, 0}, {0, 0, 1.35}, {0, 0, 1.5}, {0, 0, top}}, {wide, wide, wide, thin, thin * 0.8}, 10, part(sPaint));
        for (const int s : sides) {
            const Head f{(std::max)(arm, 0.45), h, 0.09, h > 7 ? 1.0 : 0.82, s};
            const P3 n = f.neck();
            k.pipe({{0, 0, top - 0.3}, n + P3{0, -0.02 * s, -0.02}, n}, {0.02, 0.022, 0.028}, 6, part(sPaint, 0, 0.1));
            k.pipe({{0, 0, top - 0.03}, n}, {0.032, 0.028}, 6, part(sPaint, 0, 0.1));
            fitting(k, f, l.light, old ? pDark : pAlu, true), lit(f);
        }
        door(k, {wide, wide, 2}, 0.55);
        o.thick = wide;
        break;
    }
    case LampForm::cobra: { // on the pole the wires go along
        const Post p{0.155, 0.10, h + 2.4};
        stand(k, o, p, sWood, 10);
        const double root = h - 0.55 - 0.12 * arm;
        const Head f{arm, h, 0.06, 1.05, 1};
        const auto way = rising({0, p.at(root) - 0.01, root}, f.neck(), 6, 1.0);
        k.pipe(way, taper(7, 0.034, 0.028), 8, part(sSteel, 0, 0.2));
        k.pipe({{0, p.at(root - 0.6) - 0.01, root - 0.55}, way[2] + P3{0, 0, -0.02}}, {0.014, 0.014}, 5, part(sSteel, 0, 0.1), false);
        k.block({-0.05, p.at(root) - 0.02, root - 0.12}, {0.05, p.at(root) + 0.025, root + 0.12}, patch_box(pBand));
        fitting(k, f, l.light, pAlu, true), lit(f);
        insulator(k, 0, 0, p.top);
        for (const double z : {h + 0.75, h + 0.5, h + 0.25}) insulator(k, 0, p.at(z) + 0.055, z);
        k.block({-0.018, p.at(h) - 0.02, h + 0.15}, {0.018, p.at(h) + 0.015, h + 0.98}, patch_box(pBand));
        k.pipe({{0.0, -p.r0 - 0.012, -0.2}, {0.0, -p.at(3) - 0.012, 3}}, {0.022, 0.022}, 5, part(sPaint, 0, 0.4)); // (the wire to the ground, in its tube)
        break;
    }
    case LampForm::mast: {
        const double rise = 0.55 + 0.17 * arm, root = h - rise;
        const Post p{0.125, 0.065, h - 0.35};
        stand(k, o, p, sSteel, 8);
        for (const int s : sides) {
            const Head f{arm, h, 0.05, 1.1, s};
            k.pipe(rising({0, 0.03 * s, root}, f.neck(), 7, 1.0), taper(8, 0.045, 0.03), 8, part(sSteel, 0, 0.25));
            k.block({-0.06, (std::min)(0.0, (p.at(root) + 0.02) * s), root - 0.1}, {0.06, (std::max)(0.0, (p.at(root) + 0.02) * s), root + 0.1}, patch_box(pAlu));
            fitting(k, f, l.light, pAlu, true), lit(f);
        }
        k.turned(0, 0, {{0.075, p.top - 0.02}, {0.075, p.top + 0.02}, {0.0, p.top + 0.08}}, 8, patch_box(pAlu));
        footing(k, 0.27), door(k, p, 0.55);
        break;
    }
    case LampForm::grid: {
        const Post p{0.165, 0.098, h + 3.6};
        stand(k, o, p, sConcrete, 10);
        const Head f{(std::max)(arm, 0.7), h, 0.12, 0.72, 1};
        const double root = h - 0.14;
        const auto way = rising({0, p.at(root), root}, f.neck(), 2, 0);
        k.pipe(way, taper(3, 0.022, 0.022), 6, part(sSteel, 0, 0.1));
        k.pipe({{0, p.at(root) - 0.01, root - 0.3}, way[1]}, {0.012, 0.012}, 4, part(sSteel, 0, 0.1), false);
        band(k, p.at(root) + 0.003, root - 0.03, 0.05, pAlu), band(k, p.at(root) + 0.003, root - 0.33, 0.05, pAlu);
        fitting(k, f, l.light, pAlu, false), lit(f);
        // the wires' arms, all to the road's side, as where houses stand right behind
        for (const auto& [z, far_] : {std::pair{p.top - 0.35, 1.45}, std::pair{p.top - 1.35, 0.95}}) {
            const double y = -p.at(z) - 0.03;
            k.block({p.at(z) - 0.01, y, z}, {p.at(z) + 0.065, far_, z + 0.075}, patch_box(pBand));
            for (double q = far_ - 0.08; q > 0.2; q -= 0.5) insulator(k, p.at(z) + 0.027, q, z + 0.07);
            k.pipe({{p.at(z) + 0.02, 0, z - 0.45}, {p.at(z) + 0.027, far_ * 0.55, z + 0.02}}, {0.012, 0.012}, 4, part(sSteel, 0, 0.1), false);
            band(k, p.at(z) + 0.003, z + 0.01, 0.05, pAlu);
        }
        for (int i = 0; i < 9; ++i) // (its rungs, from where nobody climbs it for fun)
            k.pipe({{(i % 2 ? -1 : 1) * (p.at(2.2 + i * 0.45) - 0.01), 0, 2.2 + i * 0.45}, {(i % 2 ? -1 : 1) * (p.at(2.2 + i * 0.45) + 0.13), 0, 2.2 + i * 0.45}}, {0.009, 0.009}, 3, part(sSteel, 0, 0.05), false);
        break;
    }
    case LampForm::ornate: { // white, with gilt rings and a spear; beside the road both its lights are over it, one above the other
        const double root = h - 1.5;
        const Post p{0.115, 0.075, h - 0.2};
        k.pipe({{0, 0, 0.9}, {0, 0, p.top * 0.5}, {0, 0, p.top}}, {p.at(0.9), p.at(p.top * 0.5), p.r1}, 10, part(sWhite));
        k.turned(0, 0, {{0.27, -0.3}, {0.27, 0.22}, {0.21, 0.28}, {0.19, 0.34}, {0.175, 0.85}, {0.20, 0.90}, {0.20, 0.96}, {0.13, 1.06}}, 8, part(sWhite, 0.8, 1), false, kPi / 8);
        for (const double z : {1.1, root - 0.55, root + 0.25}) k.turned(0, 0, {{p.at(z), z - 0.05}, {p.at(z) + 0.035, z - 0.03}, {p.at(z) + 0.035, z + 0.03}, {p.at(z), z + 0.05}}, 8, patch_box(pGold));
        k.turned(0, 0, {{0.075, p.top}, {0.12, p.top + 0.07}, {0.075, p.top + 0.16}, {0.035, p.top + 0.24}, {0.045, p.top + 0.32}, {0.0, p.top + 0.95}}, 8, patch_box(pGold));
        const auto wing = [&](const Head& f, double z) {
            const P3 n = f.neck();
            const double y = p.at(z) * 0.6 * f.out;
            const auto low = rising({0, y, z}, n, 7, 1.0), high = rising({0, y, z + 0.52}, n + P3{0, 0, 0.03}, 7, 0.9);
            k.pipe(low, taper(8, 0.05, 0.034), 8, part(sWhite, 0, 0.25)), k.pipe(high, taper(8, 0.026, 0.02), 6, part(sWhite, 0, 0.25), false);
            for (const std::size_t i : {std::size_t{1}, std::size_t{2}, std::size_t{3}}) k.pipe({low[i], high[i]}, {0.016, 0.016}, 5, patch_box(pGold), false);
            fitting(k, f, l.light, pAlu, false), lit(f);
        };
        for (const int s : sides) wing({arm, h, 0.06, 1.15, s}, root);
        if (!l.twin && h - 2.0 > 6) wing({(std::max)(1.1, arm * 0.62), h - 2.0, 0.06, 0.95, 1}, root - 1.7);
        o.thick = 0.24;
        break;
    }
    case LampForm::classic: {
        const double foot = h - 0.24; // of its lantern
        k.turned(0, 0, {{0.17, -0.3}, {0.17, 0.14}, {0.13, 0.19}, {0.12, 0.62}, {0.135, 0.66}, {0.135, 0.72}, {0.085, 0.80}, {0.065, 0.98}, {0.08, 1.01}, {0.08, 1.05}, {0.052, 1.10}}, 8, part(sIron, 0.72, 1), false, kPi / 8);
        k.pipe({{0, 0, 1.08}, {0, 0, foot - 0.42}}, {0.05, 0.034}, 8, part(sIron, 0.1, 0.72), false);
        k.turned(0, 0, {{0.034, foot - 0.42}, {0.058, foot - 0.39}, {0.058, foot - 0.35}, {0.03, foot - 0.31}, {0.026, foot - 0.14}, {0.055, foot - 0.07}, {0.115, foot}}, 8, part(sIron, 0, 0.1));
        k.pipe({{-0.27, 0, foot - 0.37}, {0.27, 0, foot - 0.37}}, {0.013, 0.013}, 6, part(sIron, 0, 0.1)), k.pipe({{0.27, 0, foot - 0.37}, {-0.27, 0, foot - 0.37}}, {0.0131, 0.0131}, 3, part(sIron, 0, 0.1));
        const double a = 0.115, b = 0.19, z1 = foot + 0.44;
        const auto corner = [&](int i, double r, double z) { return P3{(i == 0 || i == 3 ? -r : r), (i < 2 ? -r : r), z}; };
        for (int i = 0; i < 4; ++i) {
            const int j = (i + 1) % 4;
            k.quad(corner(i, a, foot), corner(j, a, foot), corner(j, b, z1), corner(i, b, z1), patch_box(pGlass));
            k.quad(corner(i, b, z1), corner(j, b, z1), corner(j, b + 0.035, z1 + 0.015), corner(i, b + 0.035, z1 + 0.015), patch_box(pBlack)); // (the eaves, from below)
            k.quad(corner(i, b + 0.035, z1 + 0.015), corner(j, b + 0.035, z1 + 0.015), corner(j, 0.075, z1 + 0.16), corner(i, 0.075, z1 + 0.16), patch_box(pCopper));
        }
        k.fan({corner(3, a, foot), corner(2, a, foot), corner(1, a, foot), corner(0, a, foot)}, {0, 0, -1}, patch_box(pBlack));
        k.turned(0, 0, {{0.075, z1 + 0.15}, {0.075, z1 + 0.22}, {0.105, z1 + 0.225}, {0.03, z1 + 0.30}, {0.028, z1 + 0.33}, {0.0, z1 + 0.40}}, 8, patch_box(pCopper));
        o.lights.push_back({0, 0, h}), o.thick = 0.17;
        break;
    }
    case LampForm::globe: {
        const double r = 0.2, foot = h - r;
        k.turned(0, 0, {{0.12, -0.3}, {0.12, 0.08}, {0.085, 0.12}, {0.08, 0.6}, {0.05, 0.68}}, 8, part(sIron, 0.8, 1));
        k.pipe({{0, 0, 0.66}, {0, 0, foot - 0.05}}, {0.05, 0.036}, 8, part(sIron, 0.05, 0.8), false);
        k.turned(0, 0, {{0.036, foot - 0.07}, {0.09, foot - 0.03}, {0.10, foot + 0.03}, {0.08, foot + 0.04}}, 10, part(sIron, 0, 0.05));
        std::vector<std::array<double, 2>> ball;
        for (int i = 0; i <= 7; ++i) ball.push_back({r * std::sin(0.42 + (kPi - 0.42) * i / 7), h - r * std::cos(0.42 + (kPi - 0.42) * i / 7)});
        ball.back()[0] = 0;
        k.turned(0, 0, ball, 12, patch_box(l.light == LampLight::white ? pBallWhite : pBallWarm), true);
        o.lights.push_back({0, 0, h}), o.thick = 0.12;
        break;
    }
    case LampForm::acorn: {
        const double foot = h - 0.2;
        k.turned(0, 0, {{0.19, -0.3}, {0.19, 0.1}, {0.15, 0.16}, {0.11, 0.55}, {0.125, 0.58}, {0.125, 0.63}, {0.07, 0.72}}, 10, part(sIron, 0.75, 1));
        k.pipe({{0, 0, 0.7}, {0, 0, foot - 0.2}}, {0.062, 0.045}, 10, part(sIron, 0.06, 0.75), false);
        k.turned(0, 0, {{0.045, foot - 0.2}, {0.075, foot - 0.17}, {0.075, foot - 0.13}, {0.05, foot - 0.1}, {0.12, foot - 0.01}, {0.12, foot + 0.02}, {0.09, foot + 0.02}}, 10, part(sIron, 0, 0.06));
        k.turned(0, 0, {{0.10, foot + 0.01}, {0.165, foot + 0.12}, {0.185, foot + 0.22}, {0.17, foot + 0.33}, {0.115, foot + 0.44}}, 12, patch_box(l.light == LampLight::white ? pBallWhite : pBallWarm), true);
        k.turned(0, 0, {{0.12, foot + 0.43}, {0.12, foot + 0.46}, {0.05, foot + 0.54}, {0.02, foot + 0.56}, {0.025, foot + 0.60}, {0.0, foot + 0.68}}, 10, part(sIron, 0, 0.06));
        o.lights.push_back({0, 0, h}), o.thick = 0.19;
        break;
    }
    default: { // the flat hat
        const double foot = h - 0.13;
        k.pipe({{0, 0, -0.4}, {0, 0, 0}, {0, 0, foot - 0.12}}, {0.058, 0.058, 0.038}, 10, part(sPaint), false);
        k.turned(0, 0, {{0.038, foot - 0.14}, {0.075, foot - 0.06}, {0.08, foot}, {0.075, foot}}, 10, patch_box(pDark));
        k.turned(0, 0, {{0.078, foot}, {0.092, foot + 0.2}}, 12, patch_box(l.light == LampLight::white ? pBallWhite : pBallWarm), true);
        k.turned(0, 0, {{0.09, foot + 0.2}, {0.29, foot + 0.17}, {0.30, foot + 0.185}, {0.27, foot + 0.215}, {0.08, foot + 0.25}, {0.0, foot + 0.255}}, 14, patch_box(pDark));
        o.lights.push_back({0, 0, h}), o.thick = 0.075;
        break;
    }
    }
}

// ---- the picture ----
unsigned mix(unsigned x, unsigned y, unsigned s) {
    unsigned h = x * 374761393u + y * 668265263u + s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}
double speck(int x, int y, unsigned s) { return (mix(static_cast<unsigned>(x), static_cast<unsigned>(y), s) & 1023) / 511.5 - 1; } // -1..1
double cloud(double x, double y, unsigned s) { // the same, softly
    const int a = static_cast<int>(std::floor(x)), b = static_cast<int>(std::floor(y));
    const double u = x - a, v = y - b, p = u * u * (3 - 2 * u), q = v * v * (3 - 2 * v);
    return (speck(a, b, s) * (1 - p) + speck(a + 1, b, s) * p) * (1 - q) + (speck(a, b + 1, s) * (1 - p) + speck(a + 1, b + 1, s) * p) * q;
}
Rgb shade(Rgb c, double k) {
    const auto f = [&](float v) { return static_cast<float>((std::clamp)(v * k, 0.0, 255.0)); };
    return {f(c.r), f(c.g), f(c.b)};
}
Rgb blend(Rgb a, Rgb b, double t) {
    const float k = static_cast<float>((std::clamp)(t, 0.0, 1.0));
    return {a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k};
}
void dot_at(Image& im, int x, int y, Rgb c) {
    auto* p = &im.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(im.w) + static_cast<std::size_t>(x)) * 3];
    p[0] = static_cast<std::uint8_t>(c.b), p[1] = static_cast<std::uint8_t>(c.g), p[2] = static_cast<std::uint8_t>(c.r);
}

Rgb strip_ink(int s, int x, int y) { // x 0..31 round the post, y 0 its top
    const double v = y / 511.0, wrap = std::cos(2 * kPi * x / 26.0);
    switch (s) {
    case sConcrete: {
        double k = 0.97 + 0.05 * cloud(x * 0.5, y * 0.03, 1) + 0.05 * speck(x, y, 2) + 0.05 * cloud(x * 0.9 + 40, y * 0.012, 3);
        if (x % 13 == 5) k *= 0.93; // (the seams of its mould)
        if (cloud(x * 1.1, y * 0.006, 4) > 0.45) k *= 0.91; // where the rain runs down
        k *= 1 - 0.28 * (std::max)(0.0, (v - 0.88) / 0.12);
        return shade({172, 168, 158}, k);
    }
    case sWood: {
        double k = 0.92 + 0.16 * cloud(x * 1.3, y * 0.02, 5) + 0.10 * cloud(x * 2.1 + 9, y * 0.05, 6) + 0.05 * speck(x, y / 3, 7);
        if (cloud(x * 1.7, y * 0.009, 8) > 0.5) k *= 0.62; // cracks
        k *= 1 - 0.35 * (std::max)(0.0, (v - 0.8) / 0.2);
        return shade(blend({126, 106, 84}, {122, 116, 106}, 0.5 + 0.5 * cloud(x * 0.3, y * 0.01, 9)), k);
    }
    case sSteel: {
        const double k = 0.97 + 0.035 * cloud(x * 0.8, y * 0.25, 10) + 0.03 * cloud(x * 0.25, y * 0.02, 11) + 0.015 * speck(x, y, 12) + 0.02 * wrap;
        return shade(blend({158, 163, 166}, {128, 118, 104}, (std::max)(0.0, (v - 0.93) / 0.07) * (0.5 + 0.5 * cloud(x * 0.4, y * 0.1, 13))), k);
    }
    case sPaint: {
        const double k = 0.98 + 0.03 * cloud(x * 0.5, y * 0.04, 14) + 0.012 * speck(x, y, 15);
        return shade({112, 118, 120}, k * (1 - 0.2 * (std::max)(0.0, (v - 0.93) / 0.07)));
    }
    case sIron: {
        const double k = 1.0 + 0.10 * cloud(x * 0.6, y * 0.12, 16) + 0.05 * speck(x, y, 17);
        return shade({42, 52, 48}, k);
    }
    default: return shade({224, 224, 216}, (0.985 + 0.02 * cloud(x * 0.5, y * 0.03, 18)) * (1 - 0.18 * (std::max)(0.0, (v - 0.9) / 0.1)));
    }
}

// x, y: 0..1 in the patch
Rgb patch_ink(int p, double x, double y, bool night) {
    const Rgb black{0, 0, 0};
    const double off = std::hypot(x - 0.5, y - 0.5) * 2;
    switch (p) {
    case pLedWhite:
    case pLedWarm: { // rows of little lenses on a dark board
        const Rgb glow = p == pLedWhite ? Rgb{246, 250, 255} : Rgb{255, 224, 172};
        const double u = x * 4 - std::floor(x * 4) - 0.5, v = y * 6 - std::floor(y * 6) - 0.5, r = std::hypot(u, v * 0.9);
        const bool rim = x < 0.05 || x > 0.95 || y < 0.035 || y > 0.965;
        if (night) return rim ? shade(glow, 0.25) : shade(glow, r < 0.33 ? 1.0 : 0.74);
        return rim ? Rgb{60, 62, 64} : r < 0.33 ? blend({238, 238, 226}, {176, 178, 170}, r / 0.33) : Rgb{118, 120, 120};
    }
    case pSodium: {
        const double rib = 0.94 + 0.06 * std::cos(y * 60) + 0.03 * std::cos(x * 44);
        if (night) return shade(blend({255, 214, 128}, {255, 142, 40}, off * 0.95), rib);
        return shade(blend({206, 198, 176}, {164, 160, 148}, off * 0.8), rib);
    }
    case pBallWhite:
    case pBallWarm:
        if (night) return shade(p == pBallWhite ? Rgb{250, 252, 255} : Rgb{255, 226, 176}, 1 - 0.18 * std::fabs(y - 0.5) * 2);
        return shade(p == pBallWhite ? Rgb{236, 238, 236} : Rgb{238, 232, 214}, 1 - 0.13 * (std::max)(0.0, y - 0.35) / 0.65);
    case pGlass: { // a pane in its iron frame, the mantle behind it
        if (x < 0.075 || x > 0.925 || y < 0.06 || y > 0.94) return night ? black : Rgb{36, 44, 41};
        const double lamp = std::hypot((x - 0.5) * 3.2, (y - 0.52) * 1.9);
        if (night) return blend({255, 240, 200}, {236, 164, 84}, lamp * 0.9);
        return blend({246, 240, 214}, {186, 190, 180}, lamp * 0.95);
    }
    default: break;
    }
    if (night) return black;
    const double n = 1 + 0.035 * speck(static_cast<int>(x * 31), static_cast<int>(y * 31), static_cast<unsigned>(30 + p));
    switch (p) {
    case pAlu: return shade({176, 180, 182}, n);
    case pDark: return shade({84, 88, 91}, n);
    case pCeramic: return shade(blend({206, 202, 192}, {122, 84, 60}, y > 0.5 ? 0.75 : 0.1), n);
    case pGold: return shade({184, 148, 72}, n);
    case pFooting: return shade({150, 147, 139}, n * (1 + 0.05 * speck(static_cast<int>(x * 11), static_cast<int>(y * 11), 77)));
    case pCopper: return shade({58, 70, 64}, n);
    case pBand: return shade({112, 114, 114}, n);
    default: return shade({26, 29, 28}, n);
    }
}

Image sheet(bool night) {
    Image im;
    im.w = kW, im.h = kH, im.bgr.assign(static_cast<std::size_t>(kW) * kH * 3, 0);
    for (int y = 0; y < kH; ++y)
        for (int x = 0; x < kW; ++x) {
            if (x < 192) {
                if (!night) dot_at(im, x, y, strip_ink(x / 32, x % 32, y));
                continue;
            }
            const int p = y < 384 ? y / 64 : pAlu + (y - 384) / 32 * 2 + (x - 192) / 32;
            const Box b = patch_box((std::min)(p, static_cast<int>(pBlack)));
            dot_at(im, x, y, patch_ink((std::min)(p, static_cast<int>(pBlack)), (std::clamp)((x + 0.5 - b.x0) / (b.x1 - b.x0), 0.0, 1.0), (std::clamp)((y + 0.5 - b.y0) / (b.y1 - b.y0), 0.0, 1.0), night));
        }
    return im;
}

std::string num(double v) {
    const long q = std::lround(v * 1000);
    std::string s = (q < 0 ? "-" : "") + std::to_string(std::labs(q) / 1000);
    if (const long f = std::labs(q) % 1000; f) {
        std::string d = std::to_string(1000 + f).substr(1);
        while (d.back() == '0') d.pop_back();
        s += "." + d;
    }
    return s;
}
} // namespace

LampShape lamp_shape(const LampLook& l) {
    LampShape o;
    Maker k;
    o3d::Material mt{};
    for (float& d : mt.fixed.diffuse) d = 1.f;
    mt.fixed.power = 5.f, mt.texture = kDay;
    k.m.materials.push_back(mt), k.m.z_up = true;
    draw(k, o, l);
    o.mesh = std::move(k.m);
    Maker c; // (as the game's own "Ufo": the post, whole)
    c.m.materials.push_back(mt), c.m.z_up = true;
    c.pipe({{0, 0, 0}, {0, 0, l.high_dm * 0.1}}, {o.thick, o.thick * 0.8}, 6, part(sSteel));
    o.hard = std::move(c.m);
    return o;
}

bool write_lamp_sco(const fs::path& dir, const LampLook& l) {
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    std::error_code ec;
    const std::string stem = l.stem();
    const fs::path tex = dir / "texture";
    if (!fs::exists(tex / kDay, ec) || !fs::exists(tex / kNight, ec)) {
        fs::create_directories(tex, ec);
        if (!save_dds(tex / kDay, sheet(false)) || !save_dds(tex / kNight, sheet(true))) return false;
    }
    if (fs::exists(dir / (stem + ".sco"), ec)) return true;
    fs::create_directories(dir / "model", ec);
    const LampShape o = lamp_shape(l);
    if (!o3d::write_o3d_file(dir / "model" / (stem + ".o3d"), o.mesh) || !o3d::write_o3d_file(dir / "model" / (stem + "_c.o3d"), o.hard)) return false;
    const double h = l.high_dm * 0.1;
    const bool top = post_top(l.form), big = h > 8.6;
    const Rgb seen = l.light == LampLight::sodium ? Rgb{255, 188, 96} : l.light == LampLight::warm ? Rgb{255, 226, 178} : Rgb{240, 247, 255}; // of the lamp
    const Rgb lit = l.light == LampLight::sodium ? Rgb{255, 168, 82} : l.light == LampLight::warm ? Rgb{255, 220, 168} : Rgb{232, 244, 255}; // of the ground under it
    std::ofstream s(dir / (stem + ".sco"), std::ios::trunc);
    s << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nFeditor\nCalles\n\n[complexity]\n1\n\n[collision_mesh]\n" << stem << "_c.o3d\n\n[mesh]\n" << stem << ".o3d\n\n"
      << "[matl]\n" << kDay << "\n0\n\n[matl_nightmap]\n" << kNight << "\n\n" << (big ? "[shadow]\n\n" : "");
    // (the fields and their order as in strlt_str_ufo_big12.sco; a light all round, as strlt_gwg_torte_1.sco has it)
    for (const auto& p : o.lights)
        s << "[light_enh_2]\n" << num(p[0]) << "\n" << num(p[1]) << "\n" << num(p[2]) << "\n0\n0\n-1\n0\n0\n1\n" << (top ? "1\n2\n" : "0\n0\n")
          << static_cast<int>(seen.r) << "\n" << static_cast<int>(seen.g) << "\n" << static_cast<int>(seen.b) << "\n" << (top ? "0.3" : big ? "0.8" : "0.5") << "\n" << (top ? "160\n200" : "120\n180") << "\nNightlightA\n"
          << (top ? "1.5\n0.45\n0\n0" : big ? "2.0\n0.3\n1\n1" : "1.3\n0.25\n1\n1") << "\n0.2\n\n\n";
    s << "[crashmode_pole]\n0.02\n0.7\n\n";
    // (its full light over so many metres: 1.5 of a small one, 7 of one 12 m high)
    const double reach = (std::clamp)(1.5 + (h - 3.5) * 0.65, 1.5, 7.0);
    for (const auto& p : o.lights) s << "[maplight]\n" << num(p[0]) << "\n" << num(p[1]) << "\n" << num(p[2]) << "\n" << num(lit.r / 255) << "\n" << num(lit.g / 255) << "\n" << num(lit.b / 255) << "\n" << num(reach) << "\n\n";
    s << "[nomaplighting]\n\n[detail_factor]\n" << (big ? 3 : 2) << "\n\n[absheight]\n\n";
    return static_cast<bool>(s);
}

} // namespace omsi::routegen
