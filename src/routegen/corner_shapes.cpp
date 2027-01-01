// The models of the corners' things (corner_things.hpp), built of a few boxes, turned shapes and tubes, all off one picture.
#include "routegen/corner_things.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <mutex>

#include "routegen/name_plates.hpp"

namespace omsi::routegen::corners {
namespace fs = std::filesystem;
namespace {

constexpr double kPi = 3.14159265358979323846;

#include "routegen/corner_paint.inc.cpp"

struct V3 {
    double x = 0, y = 0, z = 0;
};
V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
V3 operator*(V3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
V3 crossed(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double long_of(V3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
V3 unit(V3 a) { const double l = long_of(a); return l > 1e-9 ? a * (1 / l) : V3{0, 0, 1}; }

unsigned stir(unsigned h, unsigned salt) {
    h ^= salt * 0x9E3779B9u, h = (h ^ (h >> 15)) * 0x85EBCA6Bu, h = (h ^ (h >> 13)) * 0xC2B2AE35u;
    return h ^ (h >> 16);
}
double part(unsigned h, unsigned salt) { return stir(h, salt) % 10000 / 10000.0; }

struct Part { // of a picture: from the left and from below, 0..1
    int pic = pSteel;
    double u0 = 0, v0 = 0, u1 = 1, v1 = 1;
};
struct Sides { // a box's pictures; pic < 0: that side is left out
    int front = pSteel, back = pSteel, side = pSteel, top = pSteel, foot = -1;
};

// Builds in a frame of its own: x to the right of who stands in it looking the way it looks (y), z up. Whoever looks at it sees +x at the left.
struct Maker {
    o3d::WritableMesh& m;
    V2d at{};          // its foot
    double z = 0;
    V2d f{0, 1};       // the way it looks
    double rise = 0;   // how the ground climbs along x
    double bend = 0;   // (flat things follow the ground, what stands does not)

    [[nodiscard]] V3 out(V3 p) const {
        const V2d r = right_of(f);
        return {at.x + r.x * p.x + f.x * p.y, at.y + r.y * p.x + f.y * p.y, z + p.z + bend * p.x};
    }
    [[nodiscard]] V3 way(V3 n) const {
        const V2d r = right_of(f);
        return {r.x * n.x + f.x * n.y, r.y * n.x + f.y * n.y, n.z};
    }
    [[nodiscard]] Maker moved(double x, double y, double turn = 0) const { // a thing of its own beside: turn, degrees clockwise
        Maker o = *this;
        const V2d r = right_of(f);
        o.at = at + r * x + f * y, o.z = z + rise * x;
        const double a = turn * kPi / 180;
        o.f = f * std::cos(a) + r * std::sin(a), o.rise = rise * std::cos(a);
        return o;
    }
    std::uint32_t vertex(V3 p, V3 n, int pic, double u, double v) {
        const Cell& c = cells()[static_cast<std::size_t>(pic)];
        const V3 q = out(p), k = way(n);
        o3d::Vertex o{};
        o.position[0] = static_cast<float>(q.x), o.position[1] = static_cast<float>(q.y), o.position[2] = static_cast<float>(q.z);
        o.normal[0] = static_cast<float>(k.x), o.normal[1] = static_cast<float>(k.y), o.normal[2] = static_cast<float>(k.z);
        o.uv[0] = static_cast<float>((c.x + (std::clamp)(u, 0.0, 1.0) * c.w) / kSheet), o.uv[1] = static_cast<float>((c.y + (1 - (std::clamp)(v, 0.0, 1.0)) * c.h) / kSheet);
        m.vertices.push_back(o);
        return static_cast<std::uint32_t>(m.vertices.size() - 1);
    }
    void tri(std::uint32_t a, std::uint32_t b, std::uint32_t c) { m.triangles.push_back({a, b, c, 0}); }
    // a, b, c, d: lower left, lower right, upper right, upper left as one looks at it
    void quad(V3 a, V3 b, V3 c, V3 d, Part p, bool both = false) {
        const V3 n = unit(crossed(b - a, d - a));
        const auto i = vertex(a, n, p.pic, p.u0, p.v0);
        vertex(b, n, p.pic, p.u1, p.v0), vertex(c, n, p.pic, p.u1, p.v1), vertex(d, n, p.pic, p.u0, p.v1);
        tri(i, i + 1, i + 2), tri(i, i + 2, i + 3);
        if (both) quad(b, a, d, c, {p.pic, p.u1, p.v0, p.u0, p.v1});
    }
    void box(double x0, double x1, double y0, double y1, double z0, double z1, const Sides& s) {
        if (s.front >= 0) quad({x1, y1, z0}, {x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}, {s.front});
        if (s.back >= 0) quad({x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1}, {s.back});
        if (s.side >= 0) quad({x0, y1, z0}, {x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, {s.side}), quad({x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}, {x1, y0, z1}, {s.side});
        if (s.top >= 0) quad({x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}, {s.top});
        if (s.foot >= 0) quad({x0, y1, z0}, {x1, y1, z0}, {x1, y0, z0}, {x0, y0, z0}, {s.foot});
    }
    void plain(double x0, double x1, double y0, double y1, double z0, double z1, int pic, bool under = false) { box(x0, x1, y0, y1, z0, z1, {pic, pic, pic, pic, under ? pic : -1}); }
    // turned round its middle: radius and height from below; wrap: its picture goes once round it from v0 to v1, its middle in front
    void turned(double cx, double cy, const std::vector<V2d>& rz, int sides, int pic, bool wrap = false) {
        const double low = rz.front().y, high = rz.back().y;
        for (std::size_t i = 0; i + 1 < rz.size(); ++i) {
            const V2d a = rz[i], b = rz[i + 1];
            const double l = std::hypot(b.x - a.x, b.y - a.y);
            if (l < 1e-6) continue;
            const double nr = (b.y - a.y) / l, nz = -(b.x - a.x) / l;
            const auto from = static_cast<std::uint32_t>(m.vertices.size());
            for (int q = 0; q <= sides; ++q) { // from behind over its left side to the front (as one looks at it, from the left to the right)
                const double t = static_cast<double>(q) / sides, w = (t - 0.5) * 2 * kPi, s = -std::sin(w), c = std::cos(w);
                const double u = wrap ? t : 0.1 + 0.8 * (0.5 - 0.5 * std::cos(w));
                vertex({cx + s * a.x, cy + c * a.x, a.y}, unit({s * nr, c * nr, nz}), pic, u, wrap ? (a.y - low) / (high - low) : 0.1 + 0.8 * std::fmod(a.y * 1.7, 1.0));
                vertex({cx + s * b.x, cy + c * b.x, b.y}, unit({s * nr, c * nr, nz}), pic, u, wrap ? (b.y - low) / (high - low) : (std::min)(0.95, 0.1 + 0.8 * std::fmod(a.y * 1.7, 1.0) + 0.3));
            }
            for (std::uint32_t q = 0; q < static_cast<std::uint32_t>(sides); ++q) {
                const auto k = from + q * 2;
                if (a.x > 1e-6) tri(k, k + 2, k + 3);
                if (b.x > 1e-6) tri(k, k + 3, k + 1);
            }
        }
    }
    void pipe(V3 a, V3 b, double r, int pic, int sides = 5, bool caps = false) {
        const V3 d = unit(b - a), u = unit(crossed(std::fabs(d.z) > 0.9 ? V3{1, 0, 0} : V3{0, 0, 1}, d)), v = crossed(d, u);
        const auto from = static_cast<std::uint32_t>(m.vertices.size());
        for (int q = 0; q <= sides; ++q) {
            const double w = q * 2 * kPi / sides;
            const V3 n = u * std::cos(w) + v * std::sin(w);
            vertex(a + n * r, n, pic, 0.1 + 0.8 * q / sides, 0.1), vertex(b + n * r, n, pic, 0.1 + 0.8 * q / sides, 0.9);
        }
        for (std::uint32_t q = 0; q < static_cast<std::uint32_t>(sides); ++q) tri(from + q * 2, from + q * 2 + 2, from + q * 2 + 3), tri(from + q * 2, from + q * 2 + 3, from + q * 2 + 1);
        if (!caps) return;
        for (const bool end : {false, true}) {
            const auto c = static_cast<std::uint32_t>(m.vertices.size());
            for (int q = 0; q < sides; ++q) vertex((end ? b : a) + (u * std::cos(q * 2 * kPi / sides) + v * std::sin(q * 2 * kPi / sides)) * r, end ? d : d * -1.0, pic, 0.5, 0.5);
            for (std::uint32_t q = 1; q + 1 < static_cast<std::uint32_t>(sides); ++q) end ? tri(c, c + q, c + q + 1) : tri(c, c + q + 1, c + q);
        }
    }
    void bent(const std::vector<V3>& p, double r, int pic, int sides = 5) {
        for (std::size_t i = 0; i + 1 < p.size(); ++i) pipe(p[i], p[i + 1], r, pic, sides);
    }
    // a shape in y, z (against the clock as one sees it from its right side, +x) drawn out from x0 to x1; edges: the picture of each
    void drawn(const std::vector<V2d>& yz, double x0, double x1, int end, const std::vector<int>& edges) {
        for (std::size_t i = 0; i < yz.size(); ++i) {
            const V2d a = yz[i], b = yz[(i + 1) % yz.size()];
            const int pic = edges[(std::min)(i, edges.size() - 1)];
            if (pic >= 0) quad({x1, a.x, a.y}, {x0, a.x, a.y}, {x0, b.x, b.y}, {x1, b.x, b.y}, {pic});
        }
        for (const bool right : {false, true}) {
            const auto c = static_cast<std::uint32_t>(m.vertices.size());
            for (const V2d q : yz) vertex({right ? x1 : x0, q.x, q.y}, {right ? 1.0 : -1.0, 0, 0}, end, 0.5 + q.x * 0.6, q.y * 0.4);
            for (std::uint32_t q = 1; q + 1 < yz.size(); ++q) right ? tri(c, c + q, c + q + 1) : tri(c, c + q + 1, c + q);
        }
    }
    void flat(double hx, double hy, double up, int pic) { // on the ground, following it
        const double was = bend;
        bend = rise;
        quad({-hx, -hy, up}, {hx, -hy, up}, {hx, hy, up}, {-hx, hy, up}, {pic, 1, 1, 0, 0});
        bend = was;
    }
    void card(V3 foot, V2d along, double half, double high, int pic, bool mirrored = false) { // a picture cut out, upright, seen from both sides
        const V3 d{along.x * half, along.y * half, 0};
        quad(foot - d, foot + d, foot + d + V3{0, 0, high}, foot - d + V3{0, 0, high}, mirrored ? Part{pic, 1, 0, 0, 1} : Part{pic}, true);
    }
};

// ---- the things ----

void post_box(Maker& k, int shape) {
    if (shape == 1) { // on four short legs, its top round from the front to the back
        for (const double x : {-0.22, 0.22})
            for (const double y : {-0.2, 0.2}) k.plain(x - 0.025, x + 0.025, y - 0.025, y + 0.025, 0, 0.16, pDark);
        std::vector<V2d> p{{0.26, 0.15}, {0.26, 0.92}};
        std::vector<int> e{pUsFront};
        for (int i = 1; i < 8; ++i) p.push_back({0.26 * std::cos(i * kPi / 8), 0.92 + 0.27 * std::sin(i * kPi / 8)}), e.push_back(pBox);
        p.push_back({-0.26, 0.92}), p.push_back({-0.26, 0.15});
        e.insert(e.end(), {pBox, pBox, pDark});
        k.drawn(p, -0.26, 0.26, pBox, e);
    } else if (shape == 0) { // a pillar with its cap
        k.turned(0, 0, {{0.25, 0}, {0.25, 0.1}, {0.225, 0.13}}, 16, pBlack);
        k.turned(0, 0, {{0.215, 0.13}, {0.215, 1.31}}, 16, pPillar, true);
        k.turned(0, 0, {{0.215, 1.31}, {0.262, 1.325}, {0.262, 1.38}, {0.235, 1.40}, {0.2, 1.445}, {0.11, 1.485}, {0, 1.5}}, 16, pBox);
    } else if (shape == 3) { // a square one on a foot
        k.plain(-0.27, 0.27, -0.22, 0.22, 0, 0.05, pConcrete), k.plain(-0.12, 0.12, -0.1, 0.1, 0.05, 0.56, pDark);
        k.box(-0.23, 0.23, -0.19, 0.19, 0.56, 1.32, {pSquareFront, pBox, pBox, pBox, pDark});
        k.plain(-0.245, 0.245, -0.205, 0.225, 1.32, 1.36, pBox, true);
    } else { // on a post
        k.turned(0, -0.04, {{0.11, 0}, {0.11, 0.02}, {0.035, 0.03}, {0.035, 0.82}}, 8, pSteel);
        k.box(-0.21, 0.21, -0.14, 0.14, 0.78, 1.38, {pBoxFront, pBox, pBox, -1, pBox});
        k.drawn({{0.18, 1.37}, {0.18, 1.395}, {0.06, 1.46}, {-0.14, 1.46}, {-0.14, 1.37}}, -0.225, 0.225, pBox, {pBox});
    }
}

void phone(Maker& k, int shape) {
    if (shape == 1) { // the red box
        k.plain(-0.46, 0.46, -0.46, 0.46, 0, 0.06, pConcrete);
        k.box(-0.44, 0.44, -0.44, 0.44, 0.06, 2.4, {pPhoneRed, pPhoneRed, pPhoneRed, -1});
        k.plain(-0.47, 0.47, -0.47, 0.47, 2.4, 2.45, pPhonePaint, true);
        std::vector<V2d> v; // a dome from side to side
        const double r[4] = {0.45, 0.4, 0.27, 0.0}, h[4] = {2.45, 2.54, 2.61, 2.64};
        for (int i = 0; i < 3; ++i)
            for (int s = 0; s < 4; ++s) {
                const auto c = [&](double q, int j) { const double a = (j * 90 - 45) * kPi / 180, l = q * std::sqrt(2.0); return V2d{std::sin(a) * l, std::cos(a) * l}; };
                const V2d a = c(r[i], s + 1), b = c(r[i], s), d = c(r[i + 1], s + 1), e = c(r[i + 1], s);
                k.quad({a.x, a.y, h[i]}, {b.x, b.y, h[i]}, {e.x, e.y, h[i + 1]}, {d.x, d.y, h[i + 1]}, {pPhonePaint});
            }
        return;
    }
    if (shape == 3) { // glass on all sides
        k.plain(-0.47, 0.47, -0.47, 0.47, 0, 0.05, pConcrete), k.box(-0.45, 0.45, -0.45, 0.45, 0.05, 2.22, {pBooth, pBooth, pBooth, -1}), k.plain(-0.48, 0.48, -0.48, 0.48, 2.22, 2.32, pDark, true);
        return;
    }
    if (shape == 2) { // an egg open in front, on a curved post
        k.bent({{0, -0.32, 0}, {0, -0.34, 0.9}, {0, -0.26, 1.3}}, 0.05, pDark, 7);
        constexpr int N = 9, R = 6;
        const auto at = [](double u, double w, double in) { // u: round it, w: from its foot to its top
            const double a = (0.14 + 0.72 * u) * 2 * kPi, r = (0.44 - in) * std::sin(0.42 + w * (kPi - 0.62));
            return V3{std::sin(a) * r, std::cos(a) * r * 0.95, 1.05 + (1.2 - in) * (0.5 - 0.5 * std::cos(0.2 + w * (kPi - 0.2)))};
        };
        for (int i = 0; i < N; ++i)
            for (int j = 0; j < R; ++j) {
                const double u0 = static_cast<double>(i) / N, u1 = (i + 1.0) / N, w0 = static_cast<double>(j) / R, w1 = (j + 1.0) / R;
                k.quad(at(u1, w0, 0), at(u0, w0, 0), at(u0, w1, 0), at(u1, w1, 0), {pPhonePaint, 0.1 + 0.6 * u0, 0.1 + 0.6 * w0, 0.3 + 0.6 * u0, 0.3 + 0.6 * w0});
                k.quad(at(u0, w0, 0.02), at(u1, w0, 0.02), at(u1, w1, 0.02), at(u0, w1, 0.02), {j < 5 ? pBlue : pPhonePaint});
            }
        k.box(-0.16, 0.16, -0.36, -0.2, 1.3, 1.78, {pPhoneSet, -1, pDark, pDark, pDark});
        return;
    }
    k.turned(0, -0.24, {{0.13, 0}, {0.13, 0.02}, {0.045, 0.03}, {0.045, 1.2}}, 8, pDark); // a hood on a post
    k.box(-0.36, 0.36, -0.3, -0.24, 1.0, 2.1, {pPhoneSet, pPhonePaint, pPhonePaint, pPhonePaint, pPhonePaint});
    for (const double s : {-1.0, 1.0}) k.drawn({{0.22, 1.42}, {0.3, 1.62}, {0.3, 2.1}, {-0.24, 2.1}, {-0.24, 1.05}}, s < 0 ? -0.36 : 0.335, s < 0 ? -0.335 : 0.36, pPhonePaint, {pPhonePaint});
    k.plain(-0.38, 0.38, -0.31, 0.33, 2.1, 2.16, pPhonePaint, true);
    k.bent({{0.1, -0.16, 1.36}, {0.16, -0.1, 1.2}, {0.2, -0.16, 1.42}}, 0.01, pBlack, 4);
}

void tyre(Maker& k, double x, double z, double r, double half, double lean) { // its tread, to be seen from before and behind
    constexpr int N = 8;
    for (int i = 0; i < N; ++i) {
        const double a = (i + 0.5) * 2 * kPi / N, b = a + 2 * kPi / N;
        const auto at = [&](double w, double y) { const double h = z + std::sin(w) * r; return V3{x + std::cos(w) * r, y + lean * h, h}; };
        k.quad(at(a, -half), at(a, half), at(b, half), at(b, -half), {pRubber});
    }
}
void bike(Maker& k, unsigned seed, int pic, const Kit& kit) { // along its x, leaning a little on its stand
    const double lean = 0.05 + 0.05 * part(seed, 1);
    const bool other = seed % 2;
    k.quad({-0.9, 0, 0}, {0.9, 0, 0}, {0.9, lean, 1.1}, {-0.9, lean, 1.1}, other ? Part{pic, 1, 0, 0, 1} : Part{pic}, true);
    const double way = other ? -1 : 1, tilt = lean / 1.1; // (as its picture has it: its front at the right of who looks at its -y side)
    const auto at = [&](double x, double z) { return V3{way * x, tilt * z, z}; };
    tyre(k, way * -0.53, 0.345, 0.335, 0.02, tilt), tyre(k, way * 0.52, 0.345, 0.335, 0.02, tilt);
    const int paint = pic != pBikeShared ? pDark : kit.cc == "CN" ? pYellow : pGreen;
    k.pipe(at(-0.08, 0.31), at(-0.22, 0.86), 0.016, paint, 3), k.pipe(at(0.3, 0.86), at(0.5, 0.36), 0.015, paint, 3);
    const V3 bar = at(0.22, 1.0);
    k.pipe(bar - V3{0, 0.27, 0}, bar + V3{0, 0.27, 0}, 0.013, pDark, 3);
    k.plain(way * -0.23 - 0.12, way * -0.23 + 0.12, lean - 0.065, lean + 0.065, 0.92, 0.965, pBlack);
    k.box(way * -0.08 - 0.04, way * -0.08 + 0.04, -0.14, 0.17, 0.3, 0.325, {pBlack, pBlack, pBlack, pBlack}); // its pedals
    if (pic == pBikeShared) k.box((std::min)(way * 0.36, way * 0.68), (std::max)(way * 0.36, way * 0.68), lean - 0.14, lean + 0.14, 0.76, 0.98, {pDark, pDark, pDark, -1, pDark}); // its basket
}

void rack(Maker& k, const ThingAt& t, const Kit& kit) {
    const double a = t.turn * kPi / 180, step = t.turn < 10 ? 2.05 : 0.86 / std::sin(a);
    for (int i = 0; i < t.n; ++i) {
        Maker q = k.moved((i - (t.n - 1) / 2.0) * step, 0, t.turn);
        q.bent({{-0.38, 0, 0}, {-0.38, 0, 0.68}, {-0.31, 0, 0.78}, {0.31, 0, 0.78}, {0.38, 0, 0.68}, {0.38, 0, 0}}, 0.024, pSteel, 6);
        for (const double y : {-0.17, 0.17}) {
            const unsigned h = stir(t.seed, static_cast<unsigned>(i * 2 + (y > 0) + 11));
            if (h % 100 >= 52) continue;
            Maker b = q.moved(0.12 * (part(h, 2) - 0.5), y + (y > 0 ? 0 : -0.06));
            bike(b, h, pBike, kit);
        }
    }
}

void scooter(Maker& k, unsigned seed) { // along its x, its front at +x, 0.62 m wide at its handlebar
    const int pic = pScoot0 + static_cast<int>(seed % 3);
    const double lean = 0.03 + 0.03 * part(seed, 3), half = 0.13;
    // two sides with its body between, nearly together below, where its wheels are
    const auto side = [&](double from, double to, double y0, double y1) {
        for (const double w : {-1.0, 1.0}) {
            const V3 a{-0.9, w * y0 + lean * from / 1.2, from}, b{0.9, a.y, from}, c{0.9, w * y1 + lean * to / 1.2, to}, d{-0.9, c.y, to};
            if (w < 0) k.quad(a, b, c, d, {pic, 0, from / 1.2, 1, to / 1.2}); // (from its right side: its front at the right)
            else k.quad(b, a, d, c, {pic, 1, from / 1.2, 0, to / 1.2});
        }
    };
    side(0, 0.46, 0.045, half), side(0.46, 1.2, half, half);
    for (const double x : {-0.57, 0.57}) tyre(k, x, 0.235, 0.234, 0.045, lean / 1.2);
    k.quad({0.5, 0.36, 0}, {0.5, -0.36, 0}, {0.36, -0.36 + lean, 1.2}, {0.36, 0.36 + lean, 1.2}, {pScootFront}, true); // the shield and the handlebar
    k.box(-0.72, 0.0, -half, half, 0.7, 0.82, {pRubber, pRubber, pRubber, pRubber});                                    // the seat
    k.quad({-0.74, half, 0.36}, {-0.74, -half, 0.36}, {-0.74, -half, 0.74}, {-0.74, half, 0.74}, {pDark}, true), k.box(-0.8, -0.74, -0.07, 0.07, 0.56, 0.66, {pRed, -1, pRed, pRed});
    k.box(-0.1, 0.34, -half, half, 0.27, 0.33, {pDark, pDark, pDark, pDark}); // where the feet go
    if (pic == pScoot2) k.plain(-0.86, -0.56, -0.17, 0.17, 0.8, 1.08, pDark);
}

void row(Maker& k, const ThingAt& t, bool motor, const Kit& kit) {
    const double a = t.turn * kPi / 180, step = t.turn < 10 ? 2.05 : (motor ? 0.72 : 0.52) / std::sin(a);
    const int shared = !motor && t.seed % 3 != 0 ? pBikeShared : pBike;
    for (int i = 0; i < t.n; ++i) {
        const unsigned h = stir(t.seed, static_cast<unsigned>(i + 31));
        if (t.n > 3 && h % 11 == 0) continue; // (one has gone)
        Maker q = k.moved((i - (t.n - 1) / 2.0) * step + 0.1 * (part(h, 1) - 0.5), 0.12 * (part(h, 2) - 0.5), t.turn - (t.turn > 45 ? 0 : 0) + 10 * (part(h, 3) - 0.5) + (h % 9 == 0 ? 180 : 0));
        if (motor) scooter(q, h);
        else bike(q, h & ~1u, h % 5 == 0 ? pBike : shared, kit);
    }
}

void docks(Maker& k, const ThingAt& t, const Kit& kit) {
    const double a = t.turn * kPi / 180, step = t.turn < 10 ? 2.05 : 0.86 / std::sin(a);
    for (int i = 0; i < t.n; ++i) {
        const unsigned h = stir(t.seed, static_cast<unsigned>(i + 61));
        Maker q = k.moved((i - (t.n - 1) / 2.0) * step, 0, t.turn);
        q.box(0.72, 0.86, -0.1, 0.1, 0, 0.82, {pSteel, pSteel, pSteel, pGreen});
        if (h % 100 < 62) {
            Maker b = q.moved(-0.12, 0);
            bike(b, h & ~1u, pBikeShared, kit);
        }
    }
}

void hydrant(Maker& k, int shape) {
    if (shape == 2) { // a box of cast iron
        k.plain(-0.2, 0.2, -0.17, 0.17, 0, 0.06, pConcrete), k.box(-0.16, 0.16, -0.13, 0.13, 0.06, 0.78, {pHydrant, pHydrant, pHydrant, -1});
        k.drawn({{0.15, 0.78}, {0.11, 0.86}, {-0.11, 0.86}, {-0.15, 0.78}}, -0.18, 0.18, pHydrant, {pHydrant});
        k.box(-0.1, 0.1, 0.13, 0.135, 0.46, 0.6, {pWhite, -1, pWhite, pWhite}), k.pipe({0, 0.13, 0.3}, {0, 0.19, 0.3}, 0.05, pSteel, 8, true);
        return;
    }
    if (shape == 1) { // a tall pillar with two mouths
        k.turned(0, 0, {{0.14, 0}, {0.14, 0.03}, {0.075, 0.05}, {0.075, 0.62}, {0.105, 0.66}, {0.105, 0.88}, {0.08, 0.93}, {0.03, 0.96}, {0.03, 1.0}, {0, 1.0}}, 10, pHydrant);
        for (const double s : {-1.0, 1.0}) k.pipe({s * 0.08, 0.03, 0.74}, {s * 0.17, 0.06, 0.72}, 0.042, pSteel, 8, true);
        k.pipe({0, 0.09, 0.8}, {0, 0.16, 0.8}, 0.055, pSteel, 8, true);
        return;
    }
    k.turned(0, 0, {{0.16, 0}, {0.16, 0.05}, {0.105, 0.06}, {0.1, 0.44}, {0.135, 0.46}, {0.135, 0.5}, {0.12, 0.52}, {0.115, 0.6}, {0.085, 0.68}, {0.035, 0.72}, {0.035, 0.77}, {0, 0.77}}, 12, pHydrant); // its bonnet and nut
    for (const double s : {-1.0, 1.0}) k.pipe({s * 0.09, 0, 0.37}, {s * 0.17, 0, 0.37}, 0.045, pHydrant, 8, true), k.pipe({s * 0.17, 0, 0.37}, {s * 0.19, 0, 0.37}, 0.028, pSteel, 5, true);
    k.pipe({0, 0.09, 0.35}, {0, 0.17, 0.35}, 0.062, pHydrant, 8, true), k.pipe({0, 0.17, 0.35}, {0, 0.19, 0.35}, 0.03, pSteel, 5, true);
}

void cabinet(Maker& k, int shape, unsigned seed, const Kit& kit) {
    const bool small_ = shape == 1, tagged = !small_ && seed % 100 < (kit.cc == "JP" || kit.cc == "CH" || kit.cc == "SG" || kit.cc == "KR" ? 8u : 45u);
    const double w = small_ ? 0.4 : 0.62, d = small_ ? 0.16 : 0.18, h = small_ ? 1.13 : 1.24;
    k.plain(-w - 0.02, w + 0.02, -d - 0.02, d + 0.02, 0, 0.09, pConcrete);
    k.box(-w, w, -d, d, 0.09, h, {small_ ? pCabSmall : tagged ? pCabTag : pCabFront, pCabSide, pCabSide, -1});
    k.plain(-w - 0.02, w + 0.02, -d - 0.02, d + 0.03, h, h + 0.04, pCab, true);
    if (!small_ && seed % 7 == 0) { // its little brother beside it
        k.box(w + 0.06, w + 0.06 + 0.42, -0.13, 0.13, 0, 0.92, {pMeterBox, pCabSide, pCabSide, pCab});
    }
}

void bollards(Maker& k, const ThingAt& t) {
    const double step = t.shape == 4 ? 1.35 : 1.6;
    for (int i = 0; i < t.n; ++i) {
        Maker q = k.moved((i - (t.n - 1) / 2.0) * step, 0);
        switch (t.shape) {
        case 1: // of cast iron, a white band
            q.turned(0, 0, {{0.1, 0}, {0.1, 0.12}, {0.075, 0.16}, {0.065, 0.62}}, 8, pPost), q.turned(0, 0, {{0.067, 0.62}, {0.066, 0.7}}, 8, pWhite);
            q.turned(0, 0, {{0.065, 0.7}, {0.062, 0.8}, {0.085, 0.83}, {0.085, 0.87}, {0.06, 0.9}, {0.07, 0.96}, {0.05, 1.02}, {0, 1.04}}, 8, pPost);
            break;
        case 2: q.turned(0, 0, {{0.055, 0}, {0.055, 0.03}, {0.036, 0.05}, {0.034, 1.02}, {0.05, 1.05}, {0.05, 1.1}, {0.03, 1.14}, {0, 1.15}}, 8, pPost); break;
        case 3: // red and white
            for (int j = 0; j < 5; ++j) q.turned(0, 0, {{0.038, j * 0.19}, {0.038, (j + 1) * 0.19}}, 7, j % 2 ? pRed : pWhite);
            q.turned(0, 0, {{0.038, 0.95}, {0.025, 0.98}, {0, 0.985}}, 7, pRed);
            break;
        case 4: // a ball of stone
            q.turned(0, 0, {{0.17, 0}, {0.17, 0.05}, {0.12, 0.07}}, 10, pGranite), q.turned(0, 0, {{0.1, 0.055}, {0.19, 0.12}, {0.23, 0.22}, {0.225, 0.3}, {0.17, 0.41}, {0.09, 0.465}, {0, 0.48}}, 12, pGranite);
            break;
        case 5: q.turned(0, 0, {{0.15, 0}, {0.14, 0.6}, {0.12, 0.65}, {0, 0.68}}, 10, pConcrete), q.turned(0, 0, {{0.146, 0.42}, {0.144, 0.5}}, 10, pYellow); break;
        default: q.turned(0, 0, {{0.05, 0}, {0.05, 0.86}, {0.042, 0.89}, {0, 0.9}}, 8, pPost), q.turned(0, 0, {{0.052, 0.74}, {0.052, 0.79}}, 8, pSteel);
        }
    }
}

void ad_column(Maker& k, int shape) { // 1.2 m through at its foot (extent_of)
    if (shape == 1) { // with a crown, as on the boulevards
        k.turned(0, 0, {{0.59, 0}, {0.59, 0.12}, {0.54, 0.16}, {0.52, 0.5}, {0.56, 0.53}, {0.56, 0.57}, {0.5, 0.59}}, 18, pColumnPaint), k.turned(0, 0, {{0.5, 0.59}, {0.5, 2.85}}, 18, pColumn, true);
        k.turned(0, 0, {{0.5, 2.85}, {0.59, 2.88}, {0.69, 3.0}, {0.69, 3.08}, {0.61, 3.12}, {0.56, 3.2}, {0.5, 3.42}, {0.35, 3.66}, {0.17, 3.8}, {0.06, 3.86}, {0.06, 3.98}, {0.09, 4.02}, {0.02, 4.2}, {0, 4.24}}, 18, pColumnPaint);
        for (int i = 0; i < 8; ++i) { // the scales round its crown
            Maker q = k.moved(0, 0, i * 45);
            q.quad({0.14, 0.69, 3.06}, {-0.14, 0.69, 3.06}, {-0.05, 0.67, 3.24}, {0.05, 0.67, 3.24}, {pColumnPaint}, true);
        }
        return;
    }
    k.turned(0, 0, {{0.58, 0}, {0.58, 0.28}, {0.51, 0.32}}, 20, pColumnPaint), k.turned(0, 0, {{0.53, 0.3}, {0.53, 2.8}}, 20, pColumn, true);
    k.turned(0, 0, {{0.53, 2.8}, {0.6, 2.83}, {0.6, 2.95}, {0.51, 3.0}, {0.27, 3.1}, {0, 3.14}}, 20, pColumnPaint);
}

void poster_box(Maker& k, unsigned seed) {
    k.plain(-0.5, 0.5, -0.07, 0.07, 0, 0.42, pDark), k.plain(-0.62, 0.62, -0.09, 0.09, 0, 0.04, pDark);
    k.box(-0.65, 0.65, -0.085, 0.085, 0.42, 2.36, {pDark, pDark, pDark, pDark, pDark});
    const int a = pPoster0 + static_cast<int>(seed % 6), b = pPoster0 + static_cast<int>((seed / 6 + 1 + seed % 6) % 6);
    k.quad({0.6, 0.088, 0.5}, {-0.6, 0.088, 0.5}, {-0.6, 0.088, 2.25}, {0.6, 0.088, 2.25}, {a}), k.quad({-0.6, -0.088, 0.5}, {0.6, -0.088, 0.5}, {0.6, -0.088, 2.25}, {-0.6, -0.088, 2.25}, {b});
    k.plain(-0.67, 0.67, -0.1, 0.1, 2.36, 2.42, pSteel, true);
}

void billboard(Maker& k, unsigned seed) {
    for (const double x : {-1.2, 1.2}) k.pipe({x, -0.12, 0}, {x, -0.12, 5.3}, 0.09, pDark, 8), k.plain(x - 0.22, x + 0.22, -0.34, 0.1, 0, 0.15, pConcrete);
    k.box(-2.08, 2.08, -0.05, 0.05, 2.42, 5.58, {pDark, pSteel, pDark, pDark, pDark});
    k.quad({2, 0.053, 2.5}, {-2, 0.053, 2.5}, {-2, 0.053, 5.5}, {2, 0.053, 5.5}, {seed % 2 ? pBillboard0 : pBillboard1});
    for (const double z : {2.9, 4.0, 5.1}) k.plain(-2.0, 2.0, -0.12, -0.05, z - 0.04, z + 0.04, pDark, true);
}

void vending(Maker& k, const ThingAt& t) {
    for (int i = 0; i < t.n; ++i) {
        Maker q = k.moved((i - (t.n - 1) / 2.0) * 1.02, 0);
        const int pic = pVend0 + static_cast<int>((t.seed / 3 + static_cast<unsigned>(i)) % 3);
        q.plain(-0.45, 0.45, -0.3, 0.32, 0, 0.05, pDark), q.box(-0.49, 0.49, -0.36, 0.35, 0.05, 1.86, {pic, pVendSide, pVendSide, pWhite});
        q.plain(-0.42, 0.42, 0.35, 0.375, 0.83, 0.86, pSteel, true); // the sill of its window
    }
    if (t.seed % 2) { // a bin for the cans
        Maker q = k.moved(t.n * 0.51 + 0.2, 0.05);
        q.box(-0.17, 0.17, -0.2, 0.2, 0, 0.92, {pBlue, pBlue, pBlue, pBlue});
        for (const double x : {-0.07, 0.07}) q.quad({x + 0.045, 0.203, 0.72}, {x - 0.045, 0.203, 0.72}, {x - 0.045, 0.203, 0.81}, {x + 0.045, 0.203, 0.81}, {pBlack});
    }
}

void water(Maker& k, int shape) {
    if (shape == 1) { // a pillar of iron whose spout never stops
        k.turned(0, 0, {{0.2, 0}, {0.2, 0.08}, {0.15, 0.11}, {0.14, 0.86}, {0.165, 0.9}, {0.165, 0.95}, {0.13, 1.0}, {0.06, 1.08}, {0, 1.1}}, 12, pDark);
        k.bent({{0, 0.13, 0.7}, {0, 0.24, 0.72}, {0, 0.29, 0.66}}, 0.018, pSteel, 6), k.box(-0.16, 0.16, 0.17, 0.42, 0, 0.05, {pGranite, pGranite, pGranite, pDark});
        return;
    }
    k.turned(0, 0, {{0.17, 0}, {0.17, 0.04}, {0.085, 0.07}, {0.085, 0.74}, {0.2, 0.84}, {0.215, 0.92}, {0.19, 0.92}, {0.1, 0.87}, {0, 0.86}}, 12, pGreen);
    k.bent({{0, -0.14, 0.9}, {0, -0.14, 1.02}, {0, -0.05, 1.04}, {0, -0.02, 1.0}}, 0.014, pSteel, 5);
}

void clock(Maker& k) {
    k.turned(0, 0, {{0.16, 0}, {0.16, 0.12}, {0.07, 0.2}, {0.055, 2.9}, {0.08, 2.95}, {0.04, 3.02}}, 10, pBlack);
    const double c = 3.36, r = 0.37;
    for (int i = 0; i < 16; ++i) {
        const double a = i * kPi / 8, b = (i + 1) * kPi / 8;
        k.quad({std::cos(a) * r, 0.1, c + std::sin(a) * r}, {std::cos(a) * r, -0.1, c + std::sin(a) * r}, {std::cos(b) * r, -0.1, c + std::sin(b) * r}, {std::cos(b) * r, 0.1, c + std::sin(b) * r}, {pBlack});
    }
    for (const double s : {-1.0, 1.0}) k.quad({s * 0.36, s * 0.1, c - 0.36}, {-s * 0.36, s * 0.1, c - 0.36}, {-s * 0.36, s * 0.1, c + 0.36}, {s * 0.36, s * 0.1, c + 0.36}, {pClock});
    k.turned(0, 0, {{0.05, c + 0.36}, {0.03, c + 0.42}, {0, c + 0.5}}, 8, pBlack);
}

void taxi(Maker& k) {
    k.turned(0, 0, {{0.1, 0}, {0.1, 0.015}, {0.03, 0.02}, {0.03, 2.72}, {0, 2.74}}, 7, pSteel);
    k.box(-0.32, 0.32, 0.03, 0.06, 2.26, 2.7, {pTaxi, pDark, pDark, pDark, pDark}), k.box(-0.32, 0.32, -0.06, -0.03, 2.26, 2.7, {pDark, pTaxi, pDark, pDark, pDark});
}

void kiosk(Maker& k, int shape, unsigned seed) {
    const double w = 1.45, d = 0.52, h = 2.3; // (1.2 m deep with its floor: extent_of)
    k.plain(-w - 0.08, w + 0.08, -d - 0.08, d + 0.08, 0, 0.09, pConcrete);
    k.box(-w, w, -d, d - 0.3, 0.09, h, {pKioskFront, pKioskBack, pKioskSide, -1});
    // the counter with the day's papers, its doors folded out to both sides, laden too
    k.box(-w, w, d - 0.3, d, 0.09, 0.78, {pMagazines, -1, pKioskPaint, pMagazines});
    for (const double s : {-1.0, 1.0}) {
        const V3 a{s * w, d - 0.3, 0.12}, b{s * (w + 0.12), d + 0.16, 0.12}, up{0, 0, h - 0.24}, low{0, 0, 0.62}, in{-s * 0.012, 0, 0};
        const V3 &l = s < 0 ? b : a, &r = s < 0 ? a : b; // (from outside)
        k.quad(l, r, r + up, l + up, {pKioskSide, 0, 0, 0.35, 1}), k.quad(r, l, l + up, r + up, {pKioskPaint});
        k.quad(r + in + low, l + in + low, l + in + up, r + in + up, {pKioskFront, 0.015, 0.36, 0.19, 0.93});
    }
    if (shape == 1) { // under a roof with a little dome
        k.plain(-w - 0.1, w + 0.1, -d - 0.1, d + 0.18, h, h + 0.07, pKioskPaint, true);
        k.quad({w + 0.02, d + 0.1, h + 0.07}, {-w - 0.02, d + 0.1, h + 0.07}, {-w - 0.02, d + 0.1, h + 0.39}, {w + 0.02, d + 0.1, h + 0.39}, {pKioskSign}), k.quad({-w - 0.02, -d - 0.02, h + 0.07}, {w + 0.02, -d - 0.02, h + 0.07}, {w + 0.02, -d - 0.02, h + 0.39}, {-w - 0.02, -d - 0.02, h + 0.39}, {pKioskSign});
        k.box(-w - 0.02, w + 0.02, -d - 0.019, d + 0.099, h + 0.07, h + 0.39, {-1, -1, pKioskPaint, -1});
        const double x[4] = {w + 0.1, w - 0.1, w - 0.5, 0}, y[4] = {d + 0.14, d - 0.05, d - 0.35, 0}, z[4] = {h + 0.39, h + 0.62, h + 0.86, h + 0.95};
        k.plain(-w - 0.1, w + 0.1, -d - 0.08, d + 0.16, h + 0.39, h + 0.42, pKioskPaint, true);
        for (int i = 0; i < 3; ++i) {
            const V3 a{x[i], y[i], z[i]}, b{-x[i], y[i], z[i]}, c{-x[i], -y[i], z[i]}, e{x[i], -y[i], z[i]}, a1{x[i + 1], y[i + 1], z[i + 1]}, b1{-x[i + 1], y[i + 1], z[i + 1]}, c1{-x[i + 1], -y[i + 1], z[i + 1]}, e1{x[i + 1], -y[i + 1], z[i + 1]};
            k.quad(a, b, b1, a1, {pKioskPaint}), k.quad(b, c, c1, b1, {pKioskPaint}), k.quad(c, e, e1, c1, {pKioskPaint}), k.quad(e, a, a1, e1, {pKioskPaint});
        }
        k.turned(0, 0, {{0.07, h + 0.93}, {0.05, h + 1.02}, {0.09, h + 1.1}, {0, h + 1.3}}, 8, pKioskPaint);
        return;
    }
    // a flat roof that reaches out over who buys, lit below
    k.box(-w - 0.12, w + 0.12, -d - 0.06, d + 0.55, h, h + 0.3, {pKioskSign, pKioskSign, pKioskPaint, pDark});
    k.quad({-w - 0.12, d + 0.55, h}, {w + 0.12, d + 0.55, h}, {w + 0.12, -d - 0.06, h}, {-w - 0.12, -d - 0.06, h}, {pWhite});
    k.quad({-0.9, d + 0.3, h - 0.01}, {0.9, d + 0.3, h - 0.01}, {0.9, d + 0.2, h - 0.01}, {-0.9, d + 0.2, h - 0.01}, {pLamp});
    if (seed % 2) k.plain(-0.4, 0.35, -0.4, 0.1, h + 0.3, h + 0.62, pSteel); // its air conditioner
}

void parking(Maker& k, int shape) {
    if (shape == 0) {
        k.turned(0, 0, {{0.07, 0}, {0.07, 0.015}, {0.028, 0.02}, {0.028, 1.12}}, 7, pSteel);
        std::vector<V2d> p{{0.05, 1.1}, {0.05, 1.36}};
        std::vector<int> e{pMeterHead};
        for (int i = 1; i < 5; ++i) p.push_back({0.05 * std::cos(i * kPi / 5), 1.36 + 0.07 * std::sin(i * kPi / 5)}), e.push_back(pDark);
        p.push_back({-0.05, 1.36}), p.push_back({-0.05, 1.1}), e.insert(e.end(), {pDark, pMeterHead, pDark});
        k.drawn(p, -0.085, 0.085, pDark, e);
        return;
    }
    k.plain(-0.19, 0.19, -0.15, 0.15, 0, 0.05, pConcrete), k.box(-0.17, 0.17, -0.12, 0.12, 0.05, 1.56, {pPay, pDark, pDark, pDark});
    k.pipe({0, -0.04, 1.56}, {0, -0.04, 1.78}, 0.02, pSteel, 5), k.quad({0.17, 0.12, 1.72}, {-0.17, 0.12, 1.72}, {-0.17, -0.16, 1.86}, {0.17, -0.16, 1.86}, {pGlass}, true);
}

void bush(Maker& k, double x, double y, double z, double half, double high, int pic, double turn) {
    const int n = pic == pHedge ? 2 : 3;
    for (int i = 0; i < n; ++i) {
        const double a = turn + i * kPi / n;
        k.card({x, y, z}, {std::cos(a), std::sin(a)}, half, high, pic, i % 2);
    }
}

void planter(Maker& k, int shape, unsigned seed) {
    if (shape == 0) {
        k.turned(0, 0, {{0.27, 0}, {0.3, 0.05}, {0.42, 0.42}, {0.45, 0.44}, {0.45, 0.52}, {0.4, 0.52}, {0.39, 0.46}, {0, 0.47}}, 14, pPot);
        bush(k, 0, 0, 0.44, 0.52, 0.72 + 0.3 * part(seed, 1), pBush, part(seed, 2) * 3), bush(k, 0, 0.05, 0.44, 0.48, 0.3, seed % 3 ? pFlowers : pBush, part(seed, 3) * 3);
        return;
    }
    k.box(-0.68, 0.68, -0.27, 0.27, 0, 0.5, {pPot, pPot, pPot, -1}), k.plain(-0.7, 0.7, -0.29, -0.23, 0.46, 0.53, pPot, true), k.plain(-0.7, 0.7, 0.23, 0.29, 0.46, 0.53, pPot, true), k.plain(-0.7, -0.64, -0.29, 0.29, 0.46, 0.53, pPot, true), k.plain(0.64, 0.7, -0.29, 0.29, 0.46, 0.53, pPot, true);
    k.quad({-0.66, -0.25, 0.47}, {0.66, -0.25, 0.47}, {0.66, 0.25, 0.47}, {-0.66, 0.25, 0.47}, {pSoil});
    for (const double y : {-0.12, 0.12}) k.card({0, y, 0.45}, {1, 0}, 0.68, 0.6, pHedge, y > 0);
    for (const double x : {-0.45, -0.15, 0.15, 0.45}) k.card({x, 0, 0.45}, {0.35, 0.94}, 0.32, 0.55, pBush, x > 0);
    if (seed % 2) k.card({0, 0.21, 0.46}, {1, 0}, 0.62, 0.32, pFlowers);
}

void picnic(Maker& k) {
    for (int i = 0; i < 4; ++i) k.plain(-0.9, 0.9, -0.37 + i * 0.19, -0.2 + i * 0.19, 0.72, 0.76, pWood, true);
    for (const double y : {-0.7, 0.7}) k.plain(-0.9, 0.9, y - 0.13, y + 0.13, 0.42, 0.46, pWood, true);
    for (const double x : {-0.62, 0.62}) {
        for (const double s : {-1.0, 1.0}) k.pipe({x, s * 0.28, 0.73}, {x, s * 0.62, 0}, 0.045, pWood, 4);
        k.plain(x - 0.03, x + 0.03, -0.78, 0.78, 0.34, 0.42, pWood, true);
    }
}

void news(Maker& k, const ThingAt& t) {
    for (int i = 0; i < t.n; ++i) {
        const unsigned h = stir(t.seed, static_cast<unsigned>(i + 5));
        Maker q = k.moved((i - (t.n - 1) / 2.0) * 0.52, 0.04 * (part(h, 1) - 0.5), 6 * (part(h, 2) - 0.5));
        const int pic = pNews0 + static_cast<int>((t.seed + static_cast<unsigned>(i)) % 3), side = pic == pNews0 ? pBlue : pic == pNews1 ? pRed : pYellow;
        q.plain(-0.2, 0.2, -0.18, 0.18, 0, 0.1, pDark);
        q.drawn({{0.2, 0.1}, {0.2, 0.98}, {0.12, 1.1}, {-0.2, 1.1}, {-0.2, 0.1}}, -0.24, 0.24, side, {pic, side, side, side, pDark});
    }
}

void stall(Maker& k, int shape, unsigned seed) {
    const bool snacks = seed % 3 == 0;
    // a table with its goods, tilted to who buys; crates below, somebody's stool
    k.quad({0.95, 0.42, 0.78}, {-0.95, 0.42, 0.78}, {-0.95, -0.38, 0.98}, {0.95, -0.38, 0.98}, {snacks ? pSnacks : pFruit}), k.quad({-0.95, 0.42, 0.72}, {0.95, 0.42, 0.72}, {0.95, -0.38, 0.92}, {-0.95, -0.38, 0.92}, {pWood});
    k.quad({0.95, 0.42, 0.68}, {-0.95, 0.42, 0.68}, {-0.95, 0.42, 0.8}, {0.95, 0.42, 0.8}, {pWood}), k.quad({-0.95, 0.42, 0.72}, {-0.95, -0.38, 0.92}, {-0.95, -0.38, 1.0}, {-0.95, 0.42, 0.8}, {pWood}), k.quad({0.95, -0.38, 0.92}, {0.95, 0.42, 0.72}, {0.95, 0.42, 0.8}, {0.95, -0.38, 1.0}, {pWood});
    k.quad({-0.95, -0.38, 0.0}, {0.95, -0.38, 0.0}, {0.95, -0.38, 1.0}, {-0.95, -0.38, 1.0}, {pTarp}, true);
    for (const double x : {-0.9, 0.9}) k.plain(x - 0.025, x + 0.025, 0.36, 0.41, 0, 0.74, pWood);
    for (int i = 0; i < 3; ++i)
        if (stir(seed, static_cast<unsigned>(i + 3)) % 3) k.box(-0.85 + i * 0.6, -0.32 + i * 0.6, -0.05, 0.33, 0, 0.32, {pCrate, pCrate, pCrate, snacks ? pCrate : pLeaves});
    k.turned(1.15, -0.5, {{0.15, 0}, {0.13, 0.36}, {0.15, 0.4}, {0, 0.4}}, 8, seed % 2 ? pRed : pBlue);
    if (shape == 1 || seed % 2) { // a sheet over four sticks
        for (const double x : {-1.0, 1.0}) k.pipe({x, 0.62, 0}, {x, 0.62, 2.12}, 0.022, pWood, 5), k.pipe({x, -0.5, 0}, {x, -0.5, 2.42}, 0.022, pWood, 5);
        const auto top = [](double x, double y) { return 2.42 - (y + 0.55) * 0.25 - 0.07 * (1 - x * x); };
        for (int i = 0; i < 4; ++i) {
            const double x0 = -1.1 + i * 0.55, x1 = x0 + 0.55, a = x0 / 1.1, b = x1 / 1.1;
            k.quad({x1, 0.75, top(b, 0.75)}, {x0, 0.75, top(a, 0.75)}, {x0, -0.55, top(a, -0.55)}, {x1, -0.55, top(b, -0.55)}, {pTarp, 0.75 - 0.25 * i, 0, 1 - 0.25 * i, 1}, true);
            k.quad({x1, 0.75, top(b, 0.75) - 0.17}, {x0, 0.75, top(a, 0.75) - 0.17}, {x0, 0.75, top(a, 0.75)}, {x1, 0.75, top(b, 0.75)}, {pTarp, 0.75 - 0.25 * i, 0, 1 - 0.25 * i, 0.3}, true);
        }
        return;
    }
    k.pipe({0, -0.42, 0}, {0, -0.42, 2.45}, 0.022, pSteel, 5); // an umbrella
    for (int i = 0; i < 8; ++i) {
        const double a = i * kPi / 4, b = (i + 1) * kPi / 4, r = 1.1;
        const V3 p{std::sin(a) * r, -0.35 + std::cos(a) * r, 2.0}, q{std::sin(b) * r, -0.35 + std::cos(b) * r, 2.0}, top{0, -0.35, 2.48};
        const int pic = i % 2 ? pWhite : seed % 5 < 2 ? pBlue : pRed;
        const V3 n = unit(crossed(q - p, top - p));
        for (const bool under : {false, true}) {
            const auto c = k.vertex(p, under ? n : n * -1.0, pic, 0.1, 0.1);
            k.vertex(q, under ? n : n * -1.0, pic, 0.9, 0.1), k.vertex(top, under ? n : n * -1.0, pic, 0.5, 0.9);
            under ? k.tri(c, c + 1, c + 2) : k.tri(c, c + 2, c + 1);
        }
    }
}

} // namespace

// ---- into the mesh of a part of a tile ----

void begin(o3d::WritableMesh& m, const Kit& k) {
    if (!m.materials.empty()) return;
    o3d::Material mt{};
    for (float& d : mt.fixed.diffuse) d = 1.f;
    mt.fixed.power = 5.f, mt.texture = picture_of(k);
    m.materials.push_back(mt), m.z_up = true;
}

void draw(o3d::WritableMesh& m, const Kit& kit, const ThingAt& t, V2d at, double z) {
    begin(m, kit);
    Maker k{m, at, z, len(t.face) > 0.5 ? norm(t.face) : V2d{0, 1}, t.rise};
    switch (t.what) {
    case Thing::post_box: post_box(k, t.shape); break;
    case Thing::phone: phone(k, t.shape); break;
    case Thing::bike_rack: rack(k, t, kit); break;
    case Thing::charger:
        k.plain(-0.24, 0.24, -0.17, 0.17, 0, 0.05, pConcrete), k.box(-0.21, 0.21, -0.13, 0.13, 0.05, 1.55, {pCharger, pWhite, pWhite, pDark}), k.bent({{0.1, 0.14, 0.98}, {0.17, 0.2, 0.6}, {0.24, 0.12, 0.35}, {0.22, 0.02, 0.8}}, 0.016, pBlack, 5);
        break;
    case Thing::hydrant: hydrant(k, t.shape); break;
    case Thing::cabinet: cabinet(k, t.shape, t.seed, kit); break;
    case Thing::meter_box: k.plain(-0.27, 0.27, -0.13, 0.13, 0, 0.06, pConcrete), k.box(-0.25, 0.25, -0.11, 0.11, 0.06, 1.06, {pMeterBox, pConcrete, pConcrete, -1}), k.plain(-0.27, 0.27, -0.13, 0.14, 1.06, 1.1, pConcrete, true); break;
    case Thing::bollard: bollards(k, t); break;
    case Thing::ad_column: ad_column(k, t.shape); break;
    case Thing::poster: poster_box(k, t.seed); break;
    case Thing::billboard: billboard(k, t.seed); break;
    case Thing::vending: vending(k, t); break;
    case Thing::water: water(k, t.shape); break;
    case Thing::clock: clock(k); break;
    case Thing::taxi: taxi(k); break;
    case Thing::kiosk: kiosk(k, t.shape, t.seed); break;
    case Thing::meter: parking(k, t.shape); break;
    case Thing::planter: planter(k, t.shape, t.seed); break;
    case Thing::picnic: picnic(k); break;
    case Thing::news_box: news(k, t); break;
    case Thing::scooters: row(k, t, true, kit); break;
    case Thing::bikes: row(k, t, false, kit); break;
    case Thing::stall: stall(k, t.shape, t.seed); break;
    case Thing::docks: docks(k, t, kit); break;
    case Thing::parcel: k.plain(-1.37, 1.37, -0.26, 0.26, 0, 0.08, pConcrete), k.box(-1.35, 1.35, -0.24, 0.22, 0.08, 2.08, {pParcel, pParcelPaint, pParcelPaint, -1}), k.plain(-1.42, 1.42, -0.27, 0.42, 2.08, 2.14, pDark, true); break;
    case Thing::lamp_box: k.box(-0.11, 0.11, 0.09, 0.24, 1.35, 1.78, {pLampBox, pSteel, pSteel, pSteel, pSteel}), k.pipe({0.05, 0.12, 0}, {0.05, 0.12, 1.36}, 0.016, pDark, 5), k.pipe({-0.05, 0.12, 1.78}, {-0.05, 0.12, 2.5}, 0.014, pDark, 5); break;
    case Thing::cover:
        if (t.shape == 1) k.flat(0.45, 0.3, 0.018, pCoverTelecom);
        else if (t.shape == 2) k.flat(0.16, 0.21, 0.018, pCoverWater);
        else if (t.shape == 3) k.flat(0.1, 0.1, 0.018, pCoverGas);
        else k.flat(0.31, 0.31, 0.018, pCoverRound);
        break;
    case Thing::drain: k.flat(0.35, 0.21, 0.014, pDrain); break;
    case Thing::lid:
        if (t.shape == 1) k.flat(0.62, 0.4, 0.015, pLidPair);
        else if (t.shape == 2) k.flat(0.11, 0.11, 0.015, pLidCap);
        else k.flat(0.33, 0.33, 0.015, pLid);
        break;
    case Thing::patch: t.shape == 1 ? k.flat(0.35, 1.2, 0.012, pTrench) : k.flat(1.3, 0.75, 0.012, pPatch); break;
    default: break;
    }
}

void draw_rail(o3d::WritableMesh& m, const Kit& kit, const std::vector<std::pair<V2d, double>>& posts) {
    begin(m, kit);
    const int shape = kit.of(Thing::rail).shape;
    for (std::size_t i = 0; i < posts.size(); ++i) {
        const V2d d = norm(i + 1 < posts.size() ? posts[i + 1].first - posts[i].first : posts[i].first - posts[i - 1].first);
        Maker k{m, posts[i].first, posts[i].second, right_of(d) * -1.0};
        if (shape == 0) k.plain(-0.035, 0.035, -0.035, 0.035, 0, 1.12, pRailPaint), k.turned(0, 0, {{0.03, 1.12}, {0.05, 1.15}, {0.03, 1.2}, {0, 1.21}}, 6, pBlue);
        else k.turned(0, 0, {{0.05, 0}, {0.05, 0.015}, {0.03, 0.02}, {0.03, shape == 1 ? 0.86 : 0.98}, {0, shape == 1 ? 0.88 : 1.0}}, 6, pRailPaint);
        if (i + 1 == posts.size()) break;
        const V2d to = posts[i + 1].first - posts[i].first;
        const double l = len(to), dz = posts[i + 1].second - posts[i].second; // (its frame: +x is along d, for right_of(-right_of(d)) = d)
        const V3 a{0, 0, 0}, b{l, 0, dz};
        if (shape == 0) k.quad(a + V3{0, 0, 0.08}, b + V3{0, 0, 0.08}, b + V3{0, 0, 1.08}, a + V3{0, 0, 1.08}, {pRail, 0, 0, l / 3.0, 1}, true);
        else {
            for (const double z : shape == 1 ? std::vector<double>{0.36, 0.6, 0.82} : std::vector<double>{0.5, 0.95}) k.pipe(a + V3{0, 0, z}, b + V3{0, 0, z}, shape == 1 ? 0.022 : 0.026, pRailPaint, 5);
            if (shape == 2) { // the first bay in stripes
                if (i == 0 || i + 2 == posts.size()) k.quad(a + V3{0.05, 0.03, 0.62}, b + V3{-0.05, 0.03, 0.62}, b + V3{-0.05, 0.03, 0.84}, a + V3{0.05, 0.03, 0.84}, {pStripe, 0, 0, l / 1.6 > 1 ? 1 : l / 1.6, 1}, true);
            }
        }
    }
}

void draw_pit(o3d::WritableMesh& m, const Kit& kit, V2d at, double z, V2d d, double half, unsigned seed) {
    begin(m, kit);
    Maker k{m, at, z, d};
    const int shape = kit.of(Thing::pit).shape;
    const double w = half;
    if (shape == 1) return k.flat(w, w, 0.016, pGrate);
    const double edge = shape == 0 ? 0.09 : shape == 3 ? 0.14 : 0.08, high = shape == 0 ? 0.07 + 0.05 * (seed % 3) : shape == 3 ? 0.18 : 0.03, in = w - edge;
    for (const double s : {-1.0, 1.0}) {
        k.plain(-w, w, (std::min)(s * w, s * in), (std::max)(s * w, s * in), 0, high, pPitEdge);
        k.plain((std::min)(s * w, s * in), (std::max)(s * w, s * in), -in, in, 0, high, pPitEdge);
    }
    k.flat(in, in, shape == 3 ? 0.14 : 0.02, shape == 3 ? pPitPlants : pPitSoil);
    if (shape == 3) {
        for (const double s : {-1.0, 1.0}) k.card({0, s * in * 0.6, 0.12}, {1, 0}, in, 0.36, pHedge, s > 0), k.card({s * in * 0.6, 0, 0.12}, {0, 1}, in, 0.34, pHedge, s > 0);
    } else if (seed % 4 == 1) bush(k, in * 0.45, in * 0.4, 0.02, 0.24, 0.24, pBush, seed % 7);
    else if (seed % 9 == 2) bush(k, -in * 0.4, in * 0.3, 0.02, 0.3, 0.2, pFlowers, seed % 5);
}

namespace {
constexpr double kPoleTop = 9.2;
struct Wire {
    double x, z, thick; // across the pole, over the ground
    int pic;
};
std::vector<Wire> wires_of(const Kit& k) { // (alike to both sides: over a crossing they may go on to a street drawn the other way round)
    const int s = k.of(Thing::pole).shape;
    if (s == 0) return {{-0.95, 9.05, 0.014, pBlack}, {-0.4, 9.05, 0.014, pBlack}, {0.4, 9.05, 0.014, pBlack}, {0.95, 9.05, 0.014, pBlack}, {0.12, 7.5, 0.022, pBlack}, {0.12, 6.3, 0.03, pBlack}};
    if (s == 1) return {{-0.75, 9.0, 0.014, pBlack}, {-0.28, 9.0, 0.014, pBlack}, {0.28, 9.0, 0.014, pBlack}, {0.75, 9.0, 0.014, pBlack}, {-0.55, 7.9, 0.016, pBlack}, {0.55, 7.9, 0.016, pBlack}, {0.16, 6.5, 0.028, pBlack}, {0.16, 6.1, 0.024, pBlack}};
    return {{-0.7, 8.9, 0.014, pBlack}, {0.0, 9.15, 0.014, pBlack}, {0.7, 8.9, 0.014, pBlack}, {0.16, 7.2, 0.026, pBlack}, {0.17, 6.2, 0.04, pBlack}, {0.17, 5.95, 0.03, pBlack}, {-0.16, 6.05, 0.026, pBlack}};
}
} // namespace

void draw_pole(o3d::WritableMesh& m, const Kit& kit, V2d at, double z, V2d d, unsigned seed) {
    begin(m, kit);
    Maker k{m, at, z, d}; // (its arms lie along x, across the wires)
    const int s = kit.of(Thing::pole).shape, body = s == 0 ? pTimber : pConcrete;
    k.turned(0, 0, {{0.15, -0.1}, {0.105, kPoleTop}, {0, kPoleTop + 0.02}}, 8, body);
    const auto arm = [&](double h, double half) {
        k.plain(-half, half, 0.1, 0.18, h - 0.06, h + 0.04, s == 0 ? pTimber : pSteel, true);
        k.pipe({-half * 0.6, 0.14, h - 0.05}, {0, 0.13, h - 0.55}, 0.014, pSteel, 4), k.pipe({half * 0.6, 0.14, h - 0.05}, {0, 0.13, h - 0.55}, 0.014, pSteel, 4);
    };
    arm(kPoleTop - 0.35, s == 0 ? 1.1 : 0.9);
    if (s == 1) arm(7.7, 0.7);
    for (const Wire& w : wires_of(kit))
        if (w.z > 7.6) k.turned(w.x, std::fabs(w.x) < 0.05 ? 0 : 0.14, {{0.02, w.z - 0.2}, {0.045, w.z - 0.15}, {0.03, w.z - 0.1}, {0.045, w.z - 0.05}, {0.015, w.z}}, 6, pWhite);
    if (seed % (s == 1 ? 3 : 5) == 0) { // a transformer
        k.turned(-0.34, 0, {{0.2, 6.75}, {0.24, 6.8}, {0.24, 7.5}, {0.2, 7.56}, {0, 7.6}}, 10, pSteel), k.plain(-0.3, -0.05, -0.05, 0.05, 7.0, 7.3, pDark);
        for (const double x : {-0.42, -0.26}) k.turned(x, 0, {{0.02, 7.56}, {0.04, 7.62}, {0.02, 7.74}, {0, 7.76}}, 5, pWhite);
    }
    if (s == 1) k.turned(0, 0, {{0.153, 0.5}, {0.147, 1.8}}, 8, pTape); // to be seen in the dark
    if (seed % 3 == 1) k.box(0.1, 0.26, -0.12, 0.12, 1.5, 1.95, {pSteel, pSteel, pLampBox, pSteel, pSteel}), k.pipe({0.14, 0, 1.95}, {0.13, 0, 6.2}, 0.018, pDark, 4);
    if (s == 2 && seed % 2) k.box(0.1, 0.3, -0.16, 0.16, 5.7, 6.0, {pBlack, pBlack, pBlack, pBlack, pBlack}), k.bent({{0.17, 0.2, 5.95}, {0.3, 0.5, 5.6}, {0.26, 0.9, 5.7}, {0.17, 1.0, 5.93}}, 0.02, pBlack, 4); // a tangle of them
}

void draw_wires(o3d::WritableMesh& m, const Kit& kit, V2d a, double za, V2d da, V2d b, double zb, V2d db) {
    begin(m, kit);
    const V2d d = norm(b - a);
    if (dot(da, d) < 0) da = da * -1.0;
    if (dot(db, d) < 0) db = db * -1.0;
    const double l = len(b - a);
    Maker k{m, {0, 0}, 0, {0, 1}};
    int number = 0;
    for (const Wire& w : wires_of(kit)) {
        const V2d ra = right_of(da), rb = right_of(db);
        const V3 p{a.x + ra.x * w.x, a.y + ra.y * w.x, za + w.z}, q{b.x + rb.x * w.x, b.y + rb.y * w.x, zb + w.z};
        const double sag = l * (w.z > 7 ? 0.012 : 0.02) * (1 + 0.15 * (++number % 3));
        const int n = l > 20 ? 5 : 3;
        const auto point = [&](int i) { const double t = static_cast<double>(i) / n; return p + (q - p) * t - V3{0, 0, 4 * sag * t * (1 - t)}; };
        const V3 side{right_of(d).x * w.thick, right_of(d).y * w.thick, 0}, up{0, 0, w.thick};
        for (int i = 0; i < n; ++i) {
            const V3 u = point(i), v = point(i + 1);
            k.quad(u - up, v - up, v + up, u + up, {w.pic}, true), k.quad(u - side, u + side, v + side, v - side, {w.pic}, true); // (an upright band and a flat one)
        }
    }
}

void draw_walls(o3d::WritableMesh& m, const ThingAt& t, V2d at, double z) {
    if (m.materials.empty()) {
        o3d::Material mt{};
        mt.texture = "f4_deco.bmp";
        m.materials.push_back(mt), m.z_up = true;
    }
    const Extent x = extent_of(t);
    Maker k{m, at, z, norm(t.face), t.rise};
    k.box(-x.half, x.half, -x.deep, x.deep, 0, 2, {pSteel, pSteel, pSteel, -1});
}

std::string picture_of(const Kit& k, bool night) {
    std::string cc = k.cc.empty() ? "xx" : k.cc;
    for (char& c : cc) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return "f4_cosas_" + cc + (night ? "_n.dds" : ".dds");
}

bool write_pictures(const fs::path& dir, const Kit& k) {
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    std::error_code ec;
    if (fs::exists(dir / picture_of(k), ec) && fs::exists(dir / picture_of(k, true), ec)) return true;
    fs::create_directories(dir, ec);
    Sheet s;
    for (int i = 0; i < kPics; ++i) paint_one(s, i, k);
    hem(s);
    Image night; // half as large
    night.w = night.h = kSheet / 2, night.bgr.resize(static_cast<std::size_t>(night.w) * static_cast<std::size_t>(night.h) * 3);
    for (int y = 0; y < night.h; ++y)
        for (int x = 0; x < night.w; ++x)
            for (int c = 0; c < 3; ++c) {
                int sum = 0;
                for (int i = 0; i < 4; ++i) sum += s.glow[(static_cast<std::size_t>(y * 2 + i / 2) * kSheet + static_cast<std::size_t>(x * 2 + i % 2)) * 3 + static_cast<std::size_t>(c)];
                night.bgr[(static_cast<std::size_t>(y) * static_cast<std::size_t>(night.w) + static_cast<std::size_t>(x)) * 3 + static_cast<std::size_t>(c)] = static_cast<std::uint8_t>(sum / 4);
            }
    s.glow = {};
    // (made beside and moved: another thread, or the game, never sees half of one)
    const auto put = [&](const std::string& name, const auto& save) {
        const fs::path part = dir / (name + ".part");
        std::error_code e;
        if (!save(part)) return fs::remove(part, e), false;
        fs::rename(part, dir / name, e);
        return fs::exists(dir / name, e);
    };
    return put(picture_of(k, true), [&](const fs::path& p) { return save_dds(p, night); }) && put(picture_of(k), [&](const fs::path& p) { return save_cut(p, std::move(s.px)); });
}

bool write(const fs::path& dir, const std::string& stem, const Kit& k, o3d::WritableMesh mesh, o3d::WritableMesh walls, double metres) {
    if (mesh.triangles.empty() || !write_pictures(dir / "texture", k)) return false;
    std::error_code ec;
    fs::create_directories(dir / "model", ec);
    double far_ = 0;
    for (const auto& v : mesh.vertices) far_ = (std::max)(far_, std::hypot(static_cast<double>(v.position[0]), static_cast<double>(v.position[1]), static_cast<double>(v.position[2])));
    if (!o3d::write_o3d_file(dir / "model" / (stem + ".o3d"), mesh)) return false;
    static std::mutex mu;
    { // (the last level is always drawn: a speck at the object's place)
        std::lock_guard<std::mutex> lk(mu);
        if (!fs::exists(dir / "model" / "cosas_nada.o3d", ec)) {
            o3d::WritableMesh none;
            none.z_up = true, none.materials = mesh.materials;
            for (int i = 0; i < 3; ++i) {
                o3d::Vertex v{};
                v.position[0] = i == 1 ? 0.005f : 0.f, v.position[1] = i == 2 ? 0.005f : 0.f, v.normal[2] = 1.f;
                none.vertices.push_back(v);
            }
            none.triangles.push_back({0, 1, 2, 0});
            if (!o3d::write_o3d_file(dir / "model" / "cosas_nada.o3d", none)) return false;
        }
    }
    const bool hard = !walls.triangles.empty() && o3d::write_o3d_file(dir / "model" / (stem + "_c.o3d"), walls);
    char near_[32];
    std::snprintf(near_, sizeof(near_), "%.3f", 2 * far_ / (metres * 1.047)); // (its size on the screen from there on, of 60 degrees)
    std::ofstream o(dir / (stem + ".sco"), std::ios::trunc);
    o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nFeditor\nCalles\n\n";
    if (hard) o << "[collision_mesh]\n" << stem << "_c.o3d\n\n";
    o << "[LOD]\n" << near_ << "\n\n[mesh]\n" << stem << ".o3d\n\n[matl]\n" << picture_of(k) << "\n0\n\n[matl_alpha]\n1\n\n[matl_nightmap]\n" << picture_of(k, true) << "\n\n[LOD]\n0\n\n[mesh]\ncosas_nada.o3d\n\n[fixed]\n\n[absheight]\n\n"
      << (hard ? "" : "[nocollision]\n\n");
    return static_cast<bool>(o);
}

} // namespace omsi::routegen::corners
