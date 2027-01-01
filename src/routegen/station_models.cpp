// Stations (station_shapes.hpp): their models, and the pictures these have, painted here by each country's look. The rows of a
// picture are 8 m long and go on from one end to the other; what is only a colour has a little square of its own.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <numbers>
#include <tuple>
#include <type_traits>
#include <utility>

#include "omsi/sco_texture_tools.hpp"
#include "routegen/name_plates.hpp"
#include "routegen/station_shapes.hpp"

namespace omsi::routegen::station {
namespace fs = std::filesystem;
namespace {

constexpr double kPi = std::numbers::pi;
constexpr const char *kPlatform = "f4_estacion.dds", *kPlatformNight = "f4_estacion_n.dds", *kHouse = "f4_estacion_casa.dds", *kHouseNight = "f4_estacion_casa_n.dds", *kThin = "f4_estacion_a.dds";
enum Mat : std::uint16_t { mPlatform, mHouse, mThin, mName, kMats };

constexpr int kSide = 1024;
constexpr double kRound = 8.0; // metres after which a row begins again
struct Row {
    Mat mat;
    int y, h;    // pixels
    double tall; // metres
};
constexpr Row rEdge{mPlatform, 0, 160, 1.25}, rPave{mPlatform, 160, 192, 1.5}, rFront{mPlatform, 352, 160, 1.25}, rRoof{mPlatform, 512, 192, 2}, rSoffit{mPlatform, 704, 96, 1}, rFascia{mPlatform, 800, 32, 0.25}, rGlaze{mPlatform, 832, 64, 2};
constexpr Row rGround{mHouse, 0, 384, 4}, rUpper{mHouse, 384, 288, 3.2}, rBlank{mHouse, 672, 160, 2}, rTiles{mHouse, 832, 128, 2}, rTrim{mHouse, 960, 32, 0.4};
constexpr Row rValance{mThin, 0, 64, 0.5}, rFence{mThin, 64, 144, 1.125}, rPane{mThin, 208, 128, 2};
constexpr int kCells = 896, kThinHigh = 512, kBracket = 336; // where the squares begin
enum Colour { cIron, cSteel, cConcrete, cWood, cWhite, cBlack, cYellow, cLamp, cTrim, cStone, cBoard, cDark, cSheet, cColours }; // of the platforms' picture
enum HouseColour { hTrim, hStone, hDoor, hPot, hSheet, hWall, hColours };
static_assert(kBay * 3 == kRound);

struct Uv {
    double u, v;
};
int high_of(Mat m) { return m == mThin ? kThinHigh : kSide; }
double v_at(const Row& r, double metres) { return (r.y + 1.5 + (std::clamp)(metres / r.tall, 0.0, 1.0) * (r.h - 3)) / high_of(r.mat); }
Uv spot(Colour c) { return {(224 + c / 4 * 32 + 16) / static_cast<double>(kSide), (kCells + c % 4 * 32 + 16) / static_cast<double>(kSide)}; }
Uv spot(HouseColour c) { return {(c * 32 + 16) / static_cast<double>(kSide), (992 + 16) / static_cast<double>(kSide)}; }

struct P3 {
    double x = 0, y = 0, z = 0;
};
P3 operator+(P3 a, P3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
P3 operator-(P3 a, P3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
P3 operator*(P3 a, double k) { return {a.x * k, a.y * k, a.z * k}; }
P3 crossed(P3 a, P3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
double size_of(P3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
P3 at(V2d p, double z) { return {p.x, p.y, z}; }

// Every face is given as it turns against the clock for who sees it.
struct Pen {
    Model& to;
    bool far_too = false; // seen from afar as well

    void face(Mat mat, const P3 (&p)[4], const Uv (&t)[4]) {
        P3 n = crossed(p[2] - p[0], p[3] - p[1]);
        const double l = size_of(n);
        if (l < 1e-7) return;
        n = n * (1 / l);
        for (int level = 0; level < (far_too ? 2 : 1); ++level) {
            auto& m = to.m[level];
            const auto first = static_cast<std::uint32_t>(m.vertices.size());
            for (int i = 0; i < 4; ++i) {
                o3d::Vertex v{};
                v.position[0] = static_cast<float>(p[i].x), v.position[1] = static_cast<float>(p[i].y), v.position[2] = static_cast<float>(p[i].z);
                v.normal[0] = static_cast<float>(n.x), v.normal[1] = static_cast<float>(n.y), v.normal[2] = static_cast<float>(n.z);
                v.uv[0] = static_cast<float>(t[i].u), v.uv[1] = static_cast<float>(t[i].v);
                m.vertices.push_back(v);
            }
            if (size_of(p[1] - p[0]) > 1e-6 && size_of(p[2] - p[1]) > 1e-6) m.triangles.push_back({first, first + 1, first + 2, mat});
            if (size_of(p[3] - p[2]) > 1e-6 && size_of(p[0] - p[3]) > 1e-6) m.triangles.push_back({first, first + 2, first + 3, mat});
        }
    }
    // a, b along the row at `low` metres from its top, c, d at `high`; s0, s1: metres along it
    void band(const Row& r, P3 a, P3 b, P3 c, P3 d, double s0, double s1, double low, double high) {
        face(r.mat, {a, b, c, d}, {{s0 / kRound, v_at(r, low)}, {s1 / kRound, v_at(r, low)}, {s1 / kRound, v_at(r, high)}, {s0 / kRound, v_at(r, high)}});
    }
    void both(const Row& r, P3 a, P3 b, P3 c, P3 d, double s0, double s1, double low, double high) { band(r, a, b, c, d, s0, s1, low, high), band(r, b, a, d, c, s1, s0, low, high); }
    template <class C> void flat(P3 a, P3 b, P3 c, P3 d, C colour) {
        const Uv t = spot(colour);
        face(std::is_same_v<C, Colour> ? mPlatform : mHouse, {a, b, c, d}, {t, t, t, t});
    }
    template <class C> void box(V2d c, V2d d, double hl, double hw, double z0, double z1, C colour, bool under = false) {
        const V2d n{-d.y, d.x}, k[4] = {c - d * hl - n * hw, c + d * hl - n * hw, c + d * hl + n * hw, c - d * hl + n * hw};
        for (int i = 0; i < 4; ++i) flat(at(k[i], z0), at(k[(i + 1) % 4], z0), at(k[(i + 1) % 4], z1), at(k[i], z1), colour);
        flat(at(k[0], z1), at(k[1], z1), at(k[2], z1), at(k[3], z1), colour);
        if (under) flat(at(k[3], z0), at(k[2], z0), at(k[1], z0), at(k[0], z0), colour);
    }
    void bar(P3 a, P3 b, double wide, double tall, Colour colour) {
        const P3 d = b - a;
        const double l = size_of(d), f = std::hypot(d.x, d.y);
        if (l < 1e-6) return;
        const P3 u = f > 1e-3 * l ? P3{-d.y / f, d.x / f, 0} : P3{0, 1, 0}, w = crossed(d * (1 / l), u);
        const P3 c[4] = {u * (-wide / 2) + w * (-tall / 2), u * (wide / 2) + w * (-tall / 2), u * (wide / 2) + w * (tall / 2), u * (-wide / 2) + w * (tall / 2)};
        for (int i = 0; i < 4; ++i) flat(a + c[i], a + c[(i + 1) % 4], b + c[(i + 1) % 4], b + c[i], colour);
    }
    void tube(V2d c, double r0, double r1, double z0, double z1, int sides, Colour colour, bool lid = false) {
        for (int i = 0; i < sides; ++i) {
            const double a = 2 * kPi * i / sides, b = 2 * kPi * (i + 1) / sides;
            const V2d p{std::cos(a), std::sin(a)}, q{std::cos(b), std::sin(b)};
            flat(at(c + p * r0, z0), at(c + q * r0, z0), at(c + q * r1, z1), at(c + p * r1, z1), colour);
            if (lid) flat(at(c, z1), at(c + p * r1, z1), at(c + q * r1, z1), at(c, z1), colour);
        }
    }
    // a square of a picture, upright: its middle, the way it is read (to the reader's right)
    void picture(Mat mat, V2d c, V2d read, double wide, double z0, double z1, Uv a, Uv b) {
        const V2d p = c - read * (wide / 2), q = c + read * (wide / 2);
        face(mat, {at(p, z0), at(q, z0), at(q, z1), at(p, z1)}, {{a.u, b.v}, {b.u, b.v}, {b.u, a.v}, {a.u, a.v}});
    }
};
void clock(Pen& pen, V2d c, V2d read, double z0, double z1) { pen.picture(mPlatform, c, read, z1 - z0, z0, z1, {1.0 / kSide, (kCells + 1.0) / kSide}, {127.0 / kSide, (kCells + 127.0) / kSide}); }
void poster(Pen& pen, V2d c, V2d read, double wide, double z0, double z1) { pen.picture(mPlatform, c, read, wide, z0, z1, {129.0 / kSide, (kCells + 1.0) / kSide}, {223.0 / kSide, (kCells + 127.0) / kSide}); }
void name(Pen& pen, V2d c, V2d read, double wide, double z0, double z1) { pen.picture(mName, c, read, wide, z0, z1, {0.002, 0.008}, {0.998, 0.992}); }

// ---- a platform ----

struct Line { // of one platform: what goes along it is cut where it bends
    const std::vector<Cut>& c;
    std::vector<double> at_cut;
    explicit Line(const std::vector<Cut>& cuts) : c(cuts) {
        double s = 0;
        for (std::size_t i = 0; i < c.size(); ++i) at_cut.push_back(s), s += i + 1 < c.size() ? len(c[i + 1].o - c[i].o) : 0;
    }
    [[nodiscard]] double end() const { return at_cut.back(); }
    template <class F> void follow(double s0, double s1, F&& f) const { // f(from, to, metres, metres)
        double a = s0;
        for (const double q : at_cut)
            if (q > a + 0.05 && q < s1 - 0.05) f(where(c, a), where(c, q), a, q), a = q;
        if (s1 > a + 1e-3) f(where(c, a), where(c, s1), a, s1);
    }
};

void draw_deck(Pen& pen, const Plan& p, const Look& l) {
    pen.far_too = true;
    const auto& c = p.cuts;
    const Line line(c);
    for (std::size_t i = 0; i + 1 < c.size(); ++i) {
        const Cut &a = c[i], &b = c[i + 1];
        const double s0 = line.at_cut[i], s1 = line.at_cut[i + 1];
        const bool ramp = a.down || b.down;
        const auto on = [](const Cut& q, double v, double up = 0) { return at(q.o + q.r * v, q.z + up); };
        double lo[2] = {a.lo, b.lo}, hi[2] = {a.hi, b.hi};
        for (const int side : {-1, 1}) {
            if (ramp || !(side < 0 ? a.rail_lo || b.rail_lo : a.rail_hi || b.rail_hi)) continue;
            double in[2];
            for (int k = 0; k < 2; ++k) in[k] = (std::min)(rEdge.tall, (k ? b.hi - b.lo : a.hi - a.lo) * (a.rail_lo && a.rail_hi ? 0.5 : 0.8));
            const double v = (in[0] + in[1]) / 2;
            if (side < 0) pen.band(rEdge, on(a, a.lo + in[0]), on(b, b.lo + in[1]), on(b, b.lo), on(a, a.lo), s0, s1, v, 0), lo[0] += in[0], lo[1] += in[1];
            else pen.band(rEdge, on(a, a.hi), on(b, b.hi), on(b, b.hi - in[1]), on(a, a.hi - in[0]), s0, s1, 0, v), hi[0] -= in[0], hi[1] -= in[1];
        }
        const double wide = (std::max)(hi[0] - lo[0], hi[1] - lo[1]);
        const int n = wide > 0.02 ? (std::max)(1, static_cast<int>(std::ceil(wide / rPave.tall - 0.05))) : 0;
        for (int k = 0; k < n; ++k) {
            const double f = static_cast<double>(k) / n, g = static_cast<double>(k + 1) / n;
            pen.band(rPave, on(a, hi[0] + (lo[0] - hi[0]) * f), on(b, hi[1] + (lo[1] - hi[1]) * f), on(b, hi[1] + (lo[1] - hi[1]) * g), on(a, hi[0] + (lo[0] - hi[0]) * g), s0, s1, 0, (std::min)(wide / n, rPave.tall));
        }
        // its walls: under the edge by the track they stand a hand back
        for (const int side : {-1, 1}) {
            const bool rail = !ramp && !p.low && (side < 0 ? a.rail_lo || b.rail_lo : a.rail_hi || b.rail_hi);
            const double in = rail ? 0.1 : 0, va = side < 0 ? a.lo : a.hi, vb = side < 0 ? b.lo : b.hi, da = a.z - (side < 0 ? a.foot_lo : a.foot_hi) + 0.4, db = b.z - (side < 0 ? b.foot_lo : b.foot_hi) + 0.4;
            const auto wall = [&](const Row* r, double v, double top, double bottom_a, double bottom_b) {
                P3 q[4] = {on(a, va - side * v, -bottom_a), on(b, vb - side * v, -bottom_b), on(b, vb - side * v, -top), on(a, va - side * v, -top)};
                if (side < 0) std::swap(q[0], q[1]), std::swap(q[2], q[3]);
                if (r) pen.band(*r, q[0], q[1], q[2], q[3], side < 0 ? s1 : s0, side < 0 ? s0 : s1, r->tall, 0);
                else pen.flat(q[0], q[1], q[2], q[3], cConcrete);
            };
            if (da < 0.05 && db < 0.05) continue;
            if (rail) {
                wall(nullptr, 0, 0, 0.12, 0.12);
                P3 q[4] = {on(a, va, -0.12), on(a, va - side * in, -0.12), on(b, vb - side * in, -0.12), on(b, vb, -0.12)};
                if (side < 0) std::swap(q[1], q[3]);
                pen.flat(q[0], q[1], q[2], q[3], cDark);
            }
            wall(&rFront, in, rail ? 0.12 : 0, da, db);
        }
        if (p.low && !ramp)
            for (const int side : {-1, 1})
                if (side < 0 ? a.rail_lo || !a.rail_hi : a.rail_hi || !a.rail_lo) { // (white, along where one gets on)
                    const double va = side < 0 ? a.lo : a.hi, vb = side < 0 ? b.lo : b.hi, e0 = -side * 0.05, e1 = -side * 0.17;
                    P3 q[4] = {on(a, va + e0, 0.012), on(b, vb + e0, 0.012), on(b, vb + e1, 0.012), on(a, va + e1, 0.012)};
                    if (side < 0) std::swap(q[0], q[3]), std::swap(q[1], q[2]);
                    pen.flat(q[0], q[1], q[2], q[3], cWhite);
                }
    }
    for (const bool last : {false, true}) {
        const Cut& e = last ? c.back() : c.front();
        if (e.down) continue;
        const P3 lo = at(e.o + e.r * e.lo, e.z), hi = at(e.o + e.r * e.hi, e.z), dl{0, 0, e.z - e.foot_lo + 0.4}, dh{0, 0, e.z - e.foot_hi + 0.4};
        if (last) pen.band(rFront, hi - dh, lo - dl, lo, hi, 0, e.hi - e.lo, rFront.tall, 0);
        else pen.band(rFront, lo - dl, hi - dh, hi, lo, 0, e.hi - e.lo, rFront.tall, 0);
    }
    pen.far_too = false;
    (void)l;
}

struct Roofed { // where a roof's columns stand along it, and what it covers across
    std::vector<double> frames;
    double s0, s1;
};

// Across: from a to b, the edges by the tracks a little back from where one steps out
std::pair<double, double> roof_reach(const Where& w, bool wall_lo, bool wall_hi) {
    double a = w.lo + (w.rail_lo ? 0.28 : wall_lo ? 0.0 : 0.1), b = w.hi - (w.rail_hi ? 0.28 : wall_hi ? 0.0 : 0.1);
    if (b - a > 8.5) { // (over a very wide one only its middle, or what is by its back)
        const double m = w.rail_lo == w.rail_hi ? (a + b) / 2 : w.rail_hi ? b - 4.25 : a + 4.25;
        a = m - 4.25, b = m + 4.25;
    }
    return {a, b};
}

void lamp_under(Pen& pen, V2d c, V2d d, double z) {
    pen.box(c, d, 0.62, 0.09, z - 0.09, z, cSteel);
    const V2d n{-d.y, d.x};
    pen.flat(at(c - d * 0.6 + n * 0.08, z - 0.095), at(c + d * 0.6 + n * 0.08, z - 0.095), at(c + d * 0.6 - n * 0.08, z - 0.095), at(c - d * 0.6 - n * 0.08, z - 0.095), cLamp);
}

// Two slopes of sheet with their boards along the eaves, on turned iron columns with scrolls
void iron_roof(Pen& pen, const Line& line, const Roofed& f, const std::function<bool(double, int)>& wall) {
    constexpr double kEave = 3.25;
    const auto reach = [&](double s, const Where& w) { return roof_reach(w, wall(s, 0), wall(s, 1)); };
    std::vector<double> at_{f.s0};
    for (const double s : f.frames) at_.push_back(s);
    at_.push_back(f.s1);
    for (std::size_t i = 0; i + 1 < at_.size(); ++i) {
        const double s0 = at_[i], s1 = at_[i + 1];
        const Where p = where(line.c, s0), q = where(line.c, s1);
        const auto [pa, pb] = reach((s0 + s1) / 2, p);
        const auto [qa, qb] = reach((s0 + s1) / 2, q);
        const double pm = (pa + pb) / 2, qm = (qa + qb) / 2, pr = (pb - pa) * 0.19, qr = (qb - qa) * 0.19, slope = std::hypot((pb - pa) / 2, pr);
        const auto P = [&](double v, double up) { return at(p.at(v), p.z + kEave + up); };
        const auto Q = [&](double v, double up) { return at(q.at(v), q.z + kEave + up); };
        pen.far_too = true;
        const double tall = (std::min)(slope, rRoof.tall);
        pen.band(rRoof, P(pb, 0), Q(qb, 0), Q(qm, qr), P(pm, pr), s0, s1, tall, 0);
        pen.band(rRoof, Q(qa, 0), P(pa, 0), P(pm, pr), Q(qm, qr), s1, s0, tall, 0);
        for (const int e : {-1, 1}) { // underneath, in two strips of boards
            const double pe = e < 0 ? pa : pb, qe = e < 0 ? qa : qb;
            for (const double k : {0.0, 0.5}) {
                const double k1 = k + 0.5;
                P3 g[4] = {P(pe + (pm - pe) * k, pr * k - 0.05), P(pe + (pm - pe) * k1, pr * k1 - 0.05), Q(qe + (qm - qe) * k1, qr * k1 - 0.05), Q(qe + (qm - qe) * k, qr * k - 0.05)};
                const double v0 = v_at(rSoffit, 0), v1 = v_at(rSoffit, 1), u0 = s0 / kRound, u1 = s1 / kRound;
                if (e > 0) pen.face(mPlatform, {g[0], g[1], g[2], g[3]}, {{u0, v0}, {u0, v1}, {u1, v1}, {u1, v0}});
                else pen.face(mPlatform, {g[3], g[2], g[1], g[0]}, {{u1, v0}, {u1, v1}, {u0, v1}, {u0, v0}});
            }
            // the gutter
            const P3 a0 = P(pe + e * 0.06, -0.1), a1 = Q(qe + e * 0.06, -0.1), up{0, 0, 0.16};
            if (e > 0) pen.band(rFascia, a0, a1, a1 + up, a0 + up, s0, s1, 0.25, 0);
            else pen.band(rFascia, a1, a0, a0 + up, a1 + up, s1, s0, 0.25, 0);
        }
        pen.far_too = false;
        for (const int e : {-1, 1}) {
            if (wall((s0 + s1) / 2, e < 0 ? 0 : 1)) continue;
            const double pe = (e < 0 ? pa : pb) + e * 0.03, qe = (e < 0 ? qa : qb) + e * 0.03;
            pen.both(rValance, P(pe, -0.5), Q(qe, -0.5), Q(qe, -0.06), P(pe, -0.06), s0, s1, 0.5, 0.06);
        }
        pen.bar(P(pm, pr + 0.02), Q(qm, qr + 0.02), 0.16, 0.07, cSheet);
        const auto rows = [](double a, double b) { return b - a > 5.2 ? std::vector<double>{a + (b - a) * 0.24, a + (b - a) * 0.76} : std::vector<double>{(a + b) / 2}; };
        const auto rp = rows(pa, pb), rq = rows(qa, qb);
        for (std::size_t k = 0; k < rp.size() && k < rq.size(); ++k) pen.bar(P(rp[k], -0.09), Q(rq[k], -0.09), 0.09, 0.16, cIron); // (the beam along the columns)
    }
    // both ends: boards up to the ridge
    for (const bool last : {false, true}) {
        const Where w = where(line.c, last ? f.s1 : f.s0);
        const auto [a, b] = reach(last ? f.s1 - 0.5 : f.s0 + 0.5, w);
        const double m = (a + b) / 2, r = (b - a) * 0.19;
        const auto P = [&](double v, double up) { return at(w.at(v), w.z + kEave + up); };
        const auto uv = [&](double v, double up) { return Uv{(v - a) / kRound, v_at(rSoffit, 1 - up)}; };
        for (const bool in : {false, true}) {
            const bool turned = last != in;
            const P3 A = P(a, -0.04), B = P(b, -0.04), M = P(m, r);
            const Uv ua = uv(a, 0), ub = uv(b, 0), um = uv(m, 0.9);
            if (turned) pen.face(mPlatform, {B, A, M, M}, {ub, ua, um, um});
            else pen.face(mPlatform, {A, B, M, M}, {ua, ub, um, um});
        }
        pen.both(rValance, P(a, -0.5), P(b, -0.5), P(b, -0.04), P(a, -0.04), 0, b - a, 0.5, 0.04);
    }
    for (std::size_t i = 0; i < f.frames.size(); ++i) {
        const Where w = where(line.c, f.frames[i]);
        const auto [a, b] = reach(f.frames[i], w);
        const double z = w.z, r = (b - a) * 0.19;
        const V2d d = {-w.r.y, w.r.x};
        std::vector<double> rows{(a + b) / 2};
        if (b - a > 5.2) rows = {a + (b - a) * 0.24, a + (b - a) * 0.76};
        for (const double v : rows) {
            const V2d c = w.at(v);
            const double top = z + kEave + r * (1 - std::fabs(v - (a + b) / 2) / ((b - a) / 2));
            pen.box(c, d, 0.17, 0.17, z, z + 0.34, cStone);
            pen.tube(c, 0.115, 0.085, z + 0.34, z + 0.95, 8, cIron);
            pen.tube(c, 0.125, 0.125, z + 0.95, z + 1.03, 8, cTrim);
            pen.tube(c, 0.075, 0.062, z + 1.03, z + 2.42, 8, cIron);
            pen.tube(c, 0.07, 0.15, z + 2.42, z + 2.56, 8, cTrim, true);
            pen.box(c, d, 0.055, 0.055, z + 2.56, top - 0.03, cIron);
            const Uv t0{1.0 / kSide, (kBracket + 1.0) / kThinHigh}, t1{175.0 / kSide, (kBracket + 175.0) / kThinHigh};
            const auto scroll = [&](V2d way, double wide) {
                if (wide < 0.35) return;
                const double tall = 0.72;
                const V2d p = c + way * 0.05, q = c + way * (0.05 + wide);
                const P3 k[4] = {at(p, z + kEave - 0.05 - tall), at(q, z + kEave - 0.05 - tall), at(q, z + kEave - 0.05), at(p, z + kEave - 0.05)};
                pen.face(mThin, {k[0], k[1], k[2], k[3]}, {{t0.u, t1.v}, {t1.u, t1.v}, {t1.u, t0.v}, {t0.u, t0.v}});
                pen.face(mThin, {k[1], k[0], k[3], k[2]}, {{t1.u, t1.v}, {t0.u, t1.v}, {t0.u, t0.v}, {t1.u, t0.v}});
            };
            scroll(w.r, (std::min)(0.95, b - v - 0.15)), scroll(w.r * -1.0, (std::min)(0.95, v - a - 0.15));
            scroll(d, 0.85), scroll(d * -1.0, 0.85);
        }
        pen.bar(at(w.at(a + 0.05), z + kEave - 0.05), at(w.at(b - 0.05), z + kEave - 0.05), 0.06, 0.1, cIron);
        if (i + 1 < f.frames.size()) {
            const Where o = where(line.c, (f.frames[i] + f.frames[i + 1]) / 2);
            const auto [oa, ob] = reach((f.frames[i] + f.frames[i + 1]) / 2, o);
            for (const double k : ob - oa > 5.2 ? std::vector<double>{0.12, 0.5, 0.88} : std::vector<double>{0.24, 0.76}) {
                const V2d c = o.at(oa + (ob - oa) * k);
                const double roof = o.z + kEave + (ob - oa) * 0.19 * (1 - std::fabs(k - 0.5) * 2);
                pen.bar(at(c, o.z + 3.0), at(c, roof - 0.04), 0.025, 0.025, cIron);
                pen.tube(c, 0.2, 0.05, o.z + 2.86, o.z + 3.02, 8, cIron);
                pen.flat(at(c + V2d{-0.14, 0.14}, o.z + 2.87), at(c + V2d{0.14, 0.14}, o.z + 2.87), at(c + V2d{0.14, -0.14}, o.z + 2.87), at(c + V2d{-0.14, -0.14}, o.z + 2.87), cLamp);
            }
        }
    }
}

// A slab, or two of them in a V, on one row of columns. up(v from the row): how high its underside is there
void slab_roof(Pen& pen, const Line& line, const Roofed& f, Canopy kind, const std::function<bool(double, int)>& wall) {
    const bool vee = kind == Canopy::butterfly, glass = kind == Canopy::glass;
    const double thick = glass ? 0.07 : vee ? 0.16 : 0.2;
    struct Across {
        double a, b, m;
        std::vector<std::pair<double, double>> v; // where, how high over the platform
    };
    const auto across = [&](double s, const Where& w) {
        Across c{};
        std::tie(c.a, c.b) = roof_reach(w, wall(s, 0), wall(s, 1));
        const bool island = w.rail_lo == w.rail_hi;
        c.m = island ? (c.a + c.b) / 2 : w.rail_hi ? c.a + (std::min)(0.75, (c.b - c.a) * 0.25) : c.b - (std::min)(0.75, (c.b - c.a) * 0.25);
        if (vee && island) c.v = {{c.a, 3.72}, {c.m, 3.12}, {c.b, 3.72}};
        else if (island) c.v = {{c.a, 3.5}, {c.m, 3.34}, {c.b, 3.5}};
        else if (w.rail_hi) c.v = {{c.a, 3.18}, {c.m, 3.2}, {c.b, vee ? 3.78 : 3.6}};
        else c.v = {{c.a, vee ? 3.78 : 3.6}, {c.m, 3.2}, {c.b, 3.18}};
        return c;
    };
    std::vector<double> at_{f.s0};
    for (const double s : f.frames) at_.push_back(s);
    at_.push_back(f.s1);
    for (std::size_t i = 0; i + 1 < at_.size(); ++i) {
        const double s0 = at_[i], s1 = at_[i + 1], mid = (s0 + s1) / 2;
        const Where p = where(line.c, s0), q = where(line.c, s1);
        const Across x = across(mid, p), y = across(mid, q);
        const auto P = [&](std::size_t k, double up) { return at(p.at(x.v[k].first), p.z + x.v[k].second + up); };
        const auto Q = [&](std::size_t k, double up) { return at(q.at(y.v[k].first), q.z + y.v[k].second + up); };
        pen.far_too = true;
        for (std::size_t k = 0; k < 2; ++k) {
            const double w = x.v[k + 1].first - x.v[k].first;
            const Row &top = glass ? rGlaze : rRoof, &low = glass ? rGlaze : rSoffit;
            pen.band(top, P(k + 1, thick), Q(k + 1, thick), Q(k, thick), P(k, thick), s0, s1, 0, (std::min)(w, top.tall));
            const int n = (std::max)(1, static_cast<int>(std::lround(w / low.tall)));
            for (int j = 0; j < n; ++j) {
                const double g = static_cast<double>(j) / n, h = static_cast<double>(j + 1) / n;
                const auto mix = [](P3 a, P3 b, double t) { return a + (b - a) * t; };
                pen.band(low, mix(P(k, 0), P(k + 1, 0), g), mix(Q(k, 0), Q(k + 1, 0), g), mix(Q(k, 0), Q(k + 1, 0), h), mix(P(k, 0), P(k + 1, 0), h), s0, s1, 0, low.tall);
            }
        }
        const P3 down{0, 0, -0.06}, up{0, 0, thick + 0.05};
        pen.band(rFascia, P(2, 0) + down, Q(2, 0) + down, Q(2, 0) + up, P(2, 0) + up, s0, s1, 0.25, 0);
        pen.band(rFascia, Q(0, 0) + down, P(0, 0) + down, P(0, 0) + up, Q(0, 0) + up, s1, s0, 0.25, 0);
        pen.far_too = false;
        if (vee) { // (the gutter where the two meet)
            const P3 g{0, 0, thick + 0.012};
            const V2d a = p.r * 0.14, b = q.r * 0.14;
            pen.flat(P(1, 0) + g + at(a, 0.04), Q(1, 0) + g + at(b, 0.04), Q(1, 0) + g - at(b, -0.04), P(1, 0) + g - at(a, -0.04), cDark);
        } else pen.bar(P(1, -0.1), Q(1, -0.1), 0.14, 0.2, glass ? cSteel : cIron);
        if (i > 0 && i + 2 < at_.size()) {
            const Where o = where(line.c, mid);
            const Across z = across(mid, o);
            const V2d d{-o.r.y, o.r.x};
            for (const auto k : {std::size_t{0}, std::size_t{1}}) {
                const double v = (z.v[k].first + z.v[k + 1].first) / 2, wide = z.v[k + 1].first - z.v[k].first;
                if (wide > 1.2) lamp_under(pen, o.at(v), d, o.z + (z.v[k].second + z.v[k + 1].second) / 2 - 0.02);
            }
        }
    }
    for (const bool last : {false, true}) { // both ends
        const double s = last ? f.s1 : f.s0;
        const Where w = where(line.c, s);
        const Across x = across(last ? s - 0.5 : s + 0.5, w);
        for (std::size_t k = 0; k < 2; ++k) {
            const auto P = [&](std::size_t j, double up) { return at(w.at(x.v[j].first), w.z + x.v[j].second + up); };
            if (last) pen.band(rFascia, P(k + 1, -0.02), P(k, -0.02), P(k, thick + 0.03), P(k + 1, thick + 0.03), 0, 2, 0.25, 0);
            else pen.band(rFascia, P(k, -0.02), P(k + 1, -0.02), P(k + 1, thick + 0.03), P(k, thick + 0.03), 0, 2, 0.25, 0);
        }
    }
    for (const double s : f.frames) {
        const Where w = where(line.c, s);
        const Across x = across(s, w);
        const V2d c = w.at(x.m), d{-w.r.y, w.r.x};
        const double z = w.z, high = x.v[1].second;
        if (vee) { // concrete, wider towards the top
            for (int k = 0; k < 4; ++k) {
                const auto ring = [&](int i, double hl, double hw, double h) {
                    constexpr int o[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
                    return at(c + d * (o[i % 4][0] * hl) - w.r * (o[i % 4][1] * hw), z + h);
                };
                pen.flat(ring(k, 0.15, 0.2, 0), ring(k + 1, 0.15, 0.2, 0), ring(k + 1, 0.15, 0.36, high), ring(k, 0.15, 0.36, high), cConcrete);
            }
            for (const std::size_t k : {std::size_t{0}, std::size_t{2}}) pen.bar(at(c, z + high - 0.1), at(w.at(x.v[k].first + (k ? -0.35 : 0.35)), z + x.v[k].second - 0.05), 0.24, 0.17, cConcrete);
        } else {
            const Colour paint = glass ? cSteel : cIron;
            pen.box(c, d, 0.16, 0.16, z, z + 0.05, cDark);
            pen.box(c, d, 0.085, 0.085, z + 0.05, z + high - 0.08, paint);
            for (const std::size_t k : {std::size_t{0}, std::size_t{2}}) {
                const double v = x.v[k].first + (k ? -0.12 : 0.12);
                if (std::fabs(v - x.m) < 0.4) continue;
                pen.bar(at(c, z + high - 0.08), at(w.at(v), z + x.v[k].second - 0.06), 0.09, 0.15, paint);
                if (std::fabs(v - x.m) > 1.3) pen.bar(at(c, z + high - 0.75), at(w.at(x.m + (v - x.m) * 0.42), z + high + (x.v[k].second - high) * 0.42 - 0.1), 0.06, 0.08, paint);
            }
        }
    }
}

// Glass on three sides and a flat roof: in = towards the track
void shelter(Pen& pen, V2d c, V2d d, V2d in, double z, double wide) {
    constexpr double kDeep = 1.5, kHigh = 2.35;
    const V2d b = c - in * (kDeep / 2), f = c + in * (kDeep / 2);
    const auto side = [&](V2d p, V2d q, double s) { pen.both(rPane, at(p, z + 0.12), at(q, z + 0.12), at(q, z + 2.12), at(p, z + 2.12), s, s + len(q - p), 2, 0); };
    side(b - d * (wide / 2), b + d * (wide / 2), 0), side(b - d * (wide / 2), f - d * (wide / 2), 1), side(b + d * (wide / 2), f + d * (wide / 2), 3);
    for (const double e : {-0.5, 0.0, 0.5}) pen.box(b + d * (wide * e), d, 0.04, 0.04, z, z + kHigh, cIron);
    for (const double e : {-0.5, 0.5}) pen.box(f + d * (wide * e), d, 0.04, 0.04, z, z + kHigh, cIron);
    pen.far_too = true;
    pen.box(c + in * 0.12, d, wide / 2 + 0.2, kDeep / 2 + 0.25, z + kHigh, z + kHigh + 0.14, cSteel, true);
    pen.far_too = false;
    lamp_under(pen, c, d, z + kHigh);
    for (const double e : {-0.25, 0.25}) {
        const V2d s = b + d * (wide * e) + in * 0.38;
        pen.box(s, d, 0.75, 0.19, z + 0.42, z + 0.47, cWood, true);
        for (const double g : {-0.55, 0.55}) pen.box(s + d * g, d, 0.03, 0.14, z, z + 0.42, cSteel);
    }
}

void bench(Pen& pen, V2d c, V2d d, V2d in, double z, bool old) {
    for (int k = 0; k < 3; ++k) pen.box(c + in * (0.17 - 0.15 * k), d, 0.9, 0.06, z + 0.43, z + 0.47, cWood, true);
    for (int k = 0; k < 2; ++k) pen.bar(at(c - in * (0.24 + 0.035 * k) - d * 0.9, z + 0.62 + 0.17 * k), at(c - in * (0.24 + 0.035 * k) + d * 0.9, z + 0.62 + 0.17 * k), 0.035, 0.11, cWood);
    for (const double e : {-0.68, 0.68}) {
        pen.box(c + d * e, d, 0.03, 0.2, z + 0.36, z + 0.43, old ? cIron : cSteel);
        for (const double f : {-0.17, 0.17}) pen.box(c + d * e + in * f, d, 0.03, 0.03, z, z + 0.36, old ? cIron : cSteel);
        pen.bar(at(c + d * e - in * 0.19, z + 0.4), at(c + d * e - in * 0.3, z + 0.88), 0.04, 0.04, old ? cIron : cSteel);
    }
}

void lamp_post(Pen& pen, V2d c, V2d d, V2d in, double z, bool old, bool two) {
    if (old) { // a lantern
        pen.tube(c, 0.13, 0.09, z, z + 0.5, 8, cIron, true), pen.tube(c, 0.055, 0.04, z + 0.5, z + 3.1, 6, cIron), pen.tube(c, 0.05, 0.13, z + 3.1, z + 3.22, 6, cIron, true);
        pen.tube(c, 0.11, 0.17, z + 3.22, z + 3.62, 4, cLamp), pen.tube(c, 0.23, 0.04, z + 3.62, z + 3.84, 4, cIron, true);
        for (const double e : {-0.35, 0.35}) pen.bar(at(c, z + 2.86), at(c + d * e, z + 2.86), 0.03, 0.03, cIron);
        return;
    }
    pen.box(c, d, 0.13, 0.13, z, z + 0.06, cDark), pen.tube(c, 0.075, 0.05, z + 0.06, z + 4.6, 6, cSteel);
    for (const double way : two ? std::vector<double>{1, -1} : std::vector<double>{1}) {
        const V2d e = in * way;
        pen.bar(at(c, z + 4.5), at(c + e * 0.95, z + 4.68), 0.06, 0.06, cSteel);
        const V2d h = c + e * 1.2, n{-e.y, e.x};
        pen.box(h, e, 0.34, 0.13, z + 4.64, z + 4.74, cSteel);
        pen.flat(at(h - e * 0.3 + n * 0.1, z + 4.63), at(h + e * 0.3 + n * 0.1, z + 4.63), at(h + e * 0.3 - n * 0.1, z + 4.63), at(h - e * 0.3 - n * 0.1, z + 4.63), cLamp);
    }
}

// The station's name on two posts, read by who looks at it against `in`
void board(Pen& pen, V2d c, V2d in, double z, bool two) {
    const V2d read = {-in.y, in.x};
    for (const double e : {-1.12, 1.12}) pen.box(c + read * e, read, 0.035, 0.035, z, z + 2.72, cIron);
    pen.box(c, read, 1.42, 0.03, z + 1.98, z + 2.72, cDark, true);
    name(pen, c + in * 0.036, read, 2.8, z + 2.0, z + 2.7);
    if (two) name(pen, c - in * 0.036, read * -1.0, 2.8, z + 2.0, z + 2.7);
}
void hung_board(Pen& pen, V2d c, V2d d, double z, double roof) { // across the platform, read from both ends of it
    const V2d r{d.y, -d.x};
    for (const double e : {-0.7, 0.7}) pen.bar(at(c + r * e, z + 2.96), at(c + r * e, roof), 0.025, 0.025, cIron);
    pen.box(c, r, 0.92, 0.025, z + 2.5, z + 2.97, cDark, true);
    name(pen, c - d * 0.03, r, 1.78, z + 2.515, z + 2.955), name(pen, c + d * 0.03, r * -1.0, 1.78, z + 2.515, z + 2.955);
}

} // namespace

void draw_platform(Model& m, const Plan& p, const Look& l) {
    if (p.cuts.size() < 2) return;
    Pen pen{m};
    draw_deck(pen, p, l);
    const Line line(p.cuts);
    const double L = line.end(), from = p.cuts.front().down ? line.at_cut[1] : 0, to = p.cuts.back().down ? line.at_cut[p.cuts.size() - 2] : L;
    const bool old = p.canopy == Canopy::iron || (p.canopy == Canopy::shelter && l.house == 'e');
    const auto in_any = [](const std::vector<Span>& v, double s, double by) { return std::any_of(v.begin(), v.end(), [&](const Span& q) { return s > q.s0 - by && s < q.s1 + by; }); };
    const auto wall = [&](double s, int side) { return in_any(p.houses[side], s, 0); };
    const auto stands = [&](double s, double by) { m.full.push_back({s - by, s + by}); };
    // ---- behind it: a fence, with steps where one comes up
    for (const int side : {0, 1}) {
        std::vector<Span> gaps = p.houses[side];
        for (const double s : p.ways) {
            const Where w = where(p.cuts, s);
            if ((side ? w.rail_hi : w.rail_lo) || s < from + 1.4 || s > to - 1.4 || wall(s, side)) continue;
            const double high = w.z - (side ? w.foot_hi : w.foot_lo);
            if (high < 0.1) continue;
            gaps.push_back({s - 1.25, s + 1.25}), stands(s, 1.25);
            const int n = (std::max)(1, static_cast<int>(std::lround(high / 0.17)));
            const V2d out = w.r * (side ? 1.0 : -1.0), d{-w.r.y, w.r.x}, e = w.at(side ? w.hi : w.lo);
            for (int k = 1; k < n; ++k) pen.box(e + out * (0.29 * k - 0.145), d, 1.2, 0.147, w.z - high - 0.25, w.z - high * k / n, cConcrete);
            for (const double q : {-1.2, 1.2}) pen.bar(at(e + d * q, w.z + 0.92), at(e + d * q + out * (0.29 * (n - 1)), w.z - high + 0.95), 0.05, 0.05, cIron), pen.box(e + d * q + out * (0.29 * (n - 1)), d, 0.025, 0.025, w.z - high - 0.1, w.z - high + 0.95, cIron);
        }
        std::sort(gaps.begin(), gaps.end(), [](const Span& a, const Span& b) { return a.s0 < b.s0; });
        gaps.push_back({L, L + 1});
        double s = 0;
        for (const auto& g : gaps) {
            if (g.s0 > s + 0.4)
                line.follow(s, g.s0, [&](const Where& a, const Where& b, double s0, double s1) {
                    if (side ? a.rail_hi && b.rail_hi : a.rail_lo && b.rail_lo) return;
                    const double fa = a.z - (side ? a.foot_hi : a.foot_lo), fb = b.z - (side ? b.foot_hi : b.foot_lo);
                    if (p.low || (std::max)(fa, fb) < 0.28) return;
                    const double e = side ? -0.07 : 0.07;
                    const P3 q = at(a.at((side ? a.hi : a.lo) + e), a.z), r = at(b.at((side ? b.hi : b.lo) + e), b.z), up{0, 0, 1.125};
                    pen.both(rFence, q, r, r + up, q + up, s0, s1, rFence.tall, 0);
                });
            s = (std::max)(s, g.s1);
        }
    }
    for (const bool last : {false, true}) {
        const Cut& e = last ? p.cuts.back() : p.cuts.front();
        if (e.down || p.low || e.z - (std::min)(e.foot_lo, e.foot_hi) < 0.28) continue;
        const V2d d{-e.r.y * (last ? -0.08 : 0.08), e.r.x * (last ? -0.08 : 0.08)};
        const P3 q = at(e.o + e.r * (e.lo + 0.05) + d, e.z), r = at(e.o + e.r * (e.hi - 0.05) + d, e.z), up{0, 0, 1.125};
        pen.both(rFence, q, r, r + up, q + up, 0, e.hi - e.lo, rFence.tall, 0);
    }
    // ---- the roofs
    std::vector<double> columns;
    for (const auto& r : p.roofs) {
        const double s0 = (std::max)(r.s0, from), s1 = (std::min)(r.s1, to);
        if (s1 - s0 < 3) continue;
        const Where mid = where(p.cuts, (s0 + s1) / 2);
        const bool island = mid.rail_lo == mid.rail_hi;
        if (p.canopy == Canopy::shelter || mid.hi - mid.lo < 2.2) {
            const V2d d{-mid.r.y, mid.r.x}, in = mid.r * (mid.rail_hi ? 1.0 : -1.0);
            const double room = mid.hi - mid.lo;
            if (room < 2.1) continue; // (nobody would get past it)
            const V2d c = island ? mid.at((mid.lo + mid.hi) / 2) : mid.at(mid.rail_hi ? mid.lo + 0.98 : mid.hi - 0.98);
            const int n = (std::max)(1, static_cast<int>((s1 - s0) / 11));
            for (int k = 0; k < n; ++k) shelter(pen, c + d * ((k - (n - 1) * 0.5) * 11), d, in, mid.z, 4.2), stands((s0 + s1) / 2 + (k - (n - 1) * 0.5) * 11, 2.3);
            continue;
        }
        Roofed f;
        f.s0 = s0, f.s1 = s1;
        const double bay = p.canopy == Canopy::iron ? 4.6 : p.canopy == Canopy::butterfly ? 7.0 : 6.0;
        const int n = (std::max)(1, static_cast<int>(std::lround((s1 - s0 - 1.6) / bay)));
        for (int k = 0; k <= n; ++k) f.frames.push_back(s0 + 0.8 + (s1 - s0 - 1.6) * k / n);
        columns.insert(columns.end(), f.frames.begin(), f.frames.end());
        for (const double s : f.frames) stands(s, 0.3);
        if (p.canopy == Canopy::iron) iron_roof(pen, line, f, wall);
        else slab_roof(pen, line, f, p.canopy, wall);
        const std::size_t k = f.frames.size() / 2;
        if (k && s1 - s0 > 14 && !p.low) { // the clock
            const double s = (f.frames[k - 1] + f.frames[k]) / 2 + 0.9;
            stands(s, 0.35);
            const Where w = where(p.cuts, s);
            const V2d d{-w.r.y, w.r.x}, c = w.at(island ? (w.lo + w.hi) / 2 : (w.lo + w.hi) / 2 + (w.rail_hi ? 0.5 : -0.5));
            pen.bar(at(c, w.z + 2.95), at(c, w.z + 3.35), 0.04, 0.04, cIron), pen.box(c, w.r, 0.32, 0.07, w.z + 2.32, w.z + 2.96, cDark, true);
            clock(pen, c - d * 0.075, w.r, w.z + 2.34, w.z + 2.94), clock(pen, c + d * 0.075, w.r * -1.0, w.z + 2.34, w.z + 2.94);
        }
    }
    if (p.low) return; // (the city's own lamps, and the stop has its sign: add_tram_stops)
    // ---- what stands on it
    const auto roofed = [&](double s) { return p.canopy != Canopy::shelter && in_any(p.roofs, s, 0.8); };
    const auto busy = [&](double s, double by) { // a column, a shelter or steps there
        return std::any_of(columns.begin(), columns.end(), [&](double q) { return std::fabs(q - s) < by; }) || std::any_of(p.ways.begin(), p.ways.end(), [&](double q) { return std::fabs(q - s) < by + 1.2; }) ||
               (p.canopy == Canopy::shelter && in_any(p.roofs, s, 1.6));
    };
    const auto spot_at = [&](double s, double from_back, auto&& f) { // f(where, the place, along, towards the track, an island)
        const Where w = where(p.cuts, s);
        const bool island = w.rail_lo == w.rail_hi, back_hi = w.rail_lo;
        if (w.hi - w.lo < 2.0 || (!island && wall(s, back_hi))) return;
        f(w, w.at(island ? (w.lo + w.hi) / 2 : back_hi ? w.hi - from_back : w.lo + from_back), V2d{-w.r.y, w.r.x}, w.r * (back_hi && !island ? -1.0 : 1.0), island);
    };
    const double room = to - from;
    const int boards = p.named ? (std::max)(1, static_cast<int>(std::lround(room / 42))) : 0;
    std::vector<double> named;
    for (int k = 0; k < boards; ++k) {
        double s = from + room * (k + 0.5) / boards;
        for (double by = 0; by < 13 && busy(s, 1.9); by += 0.5) s += (static_cast<int>(by * 2) % 2 ? -1 : 1) * by; // (between two columns)
        const Where w = where(p.cuts, s);
        const bool island = w.rail_lo == w.rail_hi, by_wall = !island && wall(s, w.rail_lo);
        if (by_wall && roofed(s)) hung_board(pen, w.at((w.lo + w.hi) / 2 + (w.rail_hi ? 0.35 : -0.35)), {-w.r.y, w.r.x}, w.z, w.z + 3.3);
        else spot_at(s, 0.32, [&](const Where& q, V2d c, V2d, V2d in, bool) { board(pen, c, in, q.z, true); }); // (its back to the street as well)
        named.push_back(s), stands(s, 1.45);
    }
    const auto clear_of_names = [&](double s, double by) { return std::none_of(named.begin(), named.end(), [&](double q) { return std::fabs(q - s) < by; }); };
    const int lamps = (std::max)(1, static_cast<int>(std::lround(room / 19)));
    for (int k = 0; k < lamps; ++k) {
        const double s = from + room * (k + 0.5) / lamps + (clear_of_names(from + room * (k + 0.5) / lamps, 1.7) ? 0 : 2.2);
        if (roofed(s) || busy(s, 0.6)) continue;
        spot_at(s, 0.38, [&](const Where& w, V2d c, V2d d, V2d in, bool two) { lamp_post(pen, c, d, in, w.z, old, two), stands(s, 0.35); });
    }
    const int seats = static_cast<int>(room / 13);
    for (int k = 0; k < seats; ++k) {
        const double s = from + room * (k + 0.5) / seats + 3.4;
        if (busy(s, 1.35) || s > to - 2 || !clear_of_names(s, roofed(s) ? 1.0 : 2.4)) continue;
        spot_at(s, 0.5, [&](const Where& w, V2d c, V2d d, V2d in, bool two) {
            stands(s, 0.9);
            if (!two) bench(pen, c, d, in, w.z, old);
            else if (w.hi - w.lo > 3.4) bench(pen, c + w.r * 0.36, d, w.r, w.z, old), bench(pen, c - w.r * 0.36, d, w.r * -1.0, w.z, old);
        });
    }
    if (p.named) { // the trains' times, in a frame
        const double s = named[named.size() / 2] + 2.6;
        if (s < to - 1.5 && !busy(s, 0.75))
            spot_at(s, 0.24, [&](const Where& w, V2d c, V2d d, V2d in, bool two) {
                stands(s, 0.55);
                const V2d read{-in.y, in.x};
                for (const double e : {-0.5, 0.5}) pen.box(c + d * e, d, 0.03, 0.03, w.z, w.z + 2.0, cIron);
                pen.box(c, d, 0.53, 0.04, w.z + 0.75, w.z + 2.05, cIron, true);
                poster(pen, c + in * 0.046, read, 0.96, w.z + 0.8, w.z + 2.0);
                if (two) poster(pen, c - in * 0.046, read * -1.0, 0.96, w.z + 0.8, w.z + 2.0);
            });
    }
}

void draw_mast(Model& m, V2d foot, double z0, V2d track, double rail) {
    Pen pen{m};
    const V2d in = norm(track - foot), d{-in.y, in.x};
    const double reach = len(track - foot), top = rail + 7.45;
    pen.box(foot, d, 0.32, 0.32, z0 - 0.5, z0 + 0.12, cConcrete);
    pen.far_too = true;
    for (const double e : {-0.14, 0.14}) pen.bar(at(foot + d * e, z0), at(foot + d * e, top), 0.08, 0.08, cSteel);
    pen.bar(at(foot, rail + 6.85), at(foot + in * reach, rail + 6.85), 0.08, 0.1, cSteel);
    pen.far_too = false;
    for (double z = z0 + 0.4; z < top - 0.6; z += 0.8) pen.bar(at(foot - d * 0.14, z), at(foot + d * 0.14, z + 0.4), 0.035, 0.035, cSteel);
    pen.bar(at(foot, top - 0.1), at(foot + in * (reach * 0.62), rail + 6.88), 0.05, 0.05, cSteel); // (it hangs from the top: under it there is a roof)
    const V2d hold = foot + in * (reach - 0.95);
    pen.bar(at(hold, rail + 6.85), at(hold, rail + 5.95), 0.05, 0.05, cSteel);
    pen.bar(at(hold, rail + 5.98), at(foot + in * (reach + 0.3), rail + 5.68), 0.035, 0.035, cSteel);
    pen.box(hold + in * 0.02, d, 0.07, 0.07, rail + 6.3, rail + 6.6, cDark);
}

// ---- the station ----

namespace {
struct Block { // a part of it: x along its front, y back from it
    double x0, x1, y0, y1;
    int storeys;
};
struct Hall3 {
    Pen& pen;
    const Hall& h;
    const Look& l;
    double floor, ground;
    double door = 0; // along its front: the one door on the street, at the head of its steps
    [[nodiscard]] P3 p(double x, double y, double z) const { return at(h.a + h.d * x + h.back * y, z); }

    // a wall from (x0, y0) to (x1, y1), going round so that the outside is to the right of who walks it... seen from outside, left to right
    void wall(double xa, double ya, double xb, double yb, double z0, int storeys, bool windows, double from) {
        const double w = std::hypot(xb - xa, yb - ya);
        double z = z0;
        for (int k = 0; k < storeys; ++k) {
            const Row& r = k ? rUpper : rGround;
            if (windows) pen.band(r, p(xa, ya, z), p(xb, yb, z), p(xb, yb, z + r.tall), p(xa, ya, z + r.tall), from, from + w, r.tall, 0);
            else bare(xa, ya, xb, yb, z, z + r.tall);
            z += r.tall;
        }
        if (z0 - ground > -0.3) { // down to the ground, under its floor
            const double b = ground - 0.5;
            pen.flat(p(xa, ya, b), p(xb, yb, b), p(xb, yb, z0), p(xa, ya, z0), hStone);
        }
    }
    void street_front(const Block& b) { // bay by bay: nobody steps out of a door with nothing under it
        const double y = b.y1, high = rGround.tall;
        for (double x = b.x1; x > b.x0 + 0.01; x -= kBay) {
            const double to = (std::max)(b.x0, x - kBay), from = std::fabs((x + to) / 2 - door) < kBay * 0.5 ? kBay : 0;
            pen.band(rGround, p(x, y, floor), p(to, y, floor), p(to, y, floor + high), p(x, y, floor + high), from, from + x - to, high, 0);
        }
        const double low = ground - 0.5;
        pen.flat(p(b.x1, y, low), p(b.x0, y, low), p(b.x0, y, floor), p(b.x1, y, floor), hStone);
        for (int k = 1; k < b.storeys; ++k) {
            const double z = floor + high + (k - 1) * rUpper.tall;
            pen.band(rUpper, p(b.x1, y, z), p(b.x0, y, z), p(b.x0, y, z + rUpper.tall), p(b.x1, y, z + rUpper.tall), 0, b.x1 - b.x0, rUpper.tall, 0);
        }
    }
    void bare(double xa, double ya, double xb, double yb, double z0, double z1) {
        const double w = std::hypot(xb - xa, yb - ya);
        for (double z = z0; z < z1 - 0.01; z += rBlank.tall) {
            const double e = (std::min)(z1, z + rBlank.tall);
            pen.band(rBlank, p(xa, ya, z), p(xb, yb, z), p(xb, yb, e), p(xa, ya, e), 0, w, e - z, 0);
        }
    }
    void slope(P3 a, P3 b, P3 c, P3 d) { // a, b its eave, c, d over them
        const double tall = size_of(d - a), wide = size_of(b - a);
        const int n = (std::max)(1, static_cast<int>(std::ceil(tall / rTiles.tall)));
        const auto mix = [](P3 x, P3 y, double t) { return x + (y - x) * t; };
        const double lean = size_of(c - d) < wide - 0.01 ? (wide - size_of(c - d)) / 2 : 0;
        for (int k = 0; k < n; ++k) {
            const double f = static_cast<double>(k) / n, g = static_cast<double>(k + 1) / n;
            const double v0 = v_at(rTiles, rTiles.tall), v1 = v_at(rTiles, rTiles.tall - (std::min)(rTiles.tall, tall / n));
            pen.face(mHouse, {mix(a, d, f), mix(b, c, f), mix(b, c, g), mix(a, d, g)},
                     {{lean * f / kRound, v0}, {(wide - lean * f) / kRound, v0}, {(wide - lean * g) / kRound, v1}, {lean * g / kRound, v1}});
        }
    }
    // a moulding all round at z, `out` before the walls
    void moulding(const Block& b, double z, double tall, double out) {
        const double x[4] = {b.x0 - out, b.x1 + out, b.x1 + out, b.x0 - out}, y[4] = {b.y0 - out, b.y0 - out, b.y1 + out, b.y1 + out};
        for (int i = 0; i < 4; ++i) {
            const int j = (i + 1) % 4;
            pen.band(rTrim, p(x[i], y[i], z), p(x[j], y[j], z), p(x[j], y[j], z + tall), p(x[i], y[i], z + tall), 0, std::hypot(x[j] - x[i], y[j] - y[i]), rTrim.tall, 0);
        }
        pen.flat(p(x[0], y[0], z + tall), p(x[1], y[1], z + tall), p(x[2], y[2], z + tall), p(x[3], y[3], z + tall), hTrim);
        pen.flat(p(x[3], y[3], z), p(x[2], y[2], z), p(x[1], y[1], z), p(x[0], y[0], z), hTrim);
    }
    void column(double x, double y, double z0, double z1, double half) { // the dressed stones of a corner
        const double a[4] = {x - half, x + half, x + half, x - half}, b[4] = {y - half, y - half, y + half, y + half};
        for (int i = 0; i < 4; ++i) pen.flat(p(a[i], b[i], z0), p(a[(i + 1) % 4], b[(i + 1) % 4], z0), p(a[(i + 1) % 4], b[(i + 1) % 4], z1), p(a[i], b[i], z1), hTrim);
        pen.flat(p(a[0], b[0], z1), p(a[1], b[1], z1), p(a[2], b[2], z1), p(a[3], b[3], z1), hTrim);
    }
    void chimney(double x, double y, double z0, double z1) {
        const double hx = 0.36, hy = 0.27;
        const double a[4] = {x - hx, x + hx, x + hx, x - hx}, b[4] = {y - hy, y - hy, y + hy, y + hy};
        for (int i = 0; i < 4; ++i) bare(a[i], b[i], a[(i + 1) % 4], b[(i + 1) % 4], z0, z1);
        moulding({x - hx, x + hx, y - hy, y + hy, 1}, z1, 0.14, 0.07);
        for (const double e : {-0.17, 0.17}) column_pot(x + e, y, z1 + 0.14);
    }
    void column_pot(double x, double y, double z) {
        const V2d c = h.a + h.d * x + h.back * y;
        for (int i = 0; i < 6; ++i) {
            const double a = 2 * kPi * i / 6, b = 2 * kPi * (i + 1) / 6;
            pen.flat(at(c + V2d{std::cos(a), std::sin(a)} * 0.12, z), at(c + V2d{std::cos(b), std::sin(b)} * 0.12, z), at(c + V2d{std::cos(b), std::sin(b)} * 0.09, z + 0.36), at(c + V2d{std::cos(a), std::sin(a)} * 0.09, z + 0.36), hPot);
        }
    }

    void block(const Block& b, bool gabled, bool left_open, bool right_open) {
        const int bays = static_cast<int>(std::lround((b.x1 - b.x0) / kBay));
        const double first = ((1 - bays / 2) % 3 + 3) % 3 * kBay; // (a door in its middle)
        const double top = floor + rGround.tall + (b.storeys - 1) * rUpper.tall;
        pen.far_too = true;
        wall(b.x0, b.y0, b.x1, b.y0, floor, b.storeys, true, first);
        street_front(b);
        wall(b.x1, b.y0, b.x1, b.y1, floor, b.storeys, false, 0), wall(b.x0, b.y1, b.x0, b.y0, floor, b.storeys, false, 0);
        const double deep = b.y1 - b.y0, out = l.house == 'c' ? 0.75 : 0.45, ym = (b.y0 + b.y1) / 2;
        if (l.house == 'c') {
            pen.far_too = true;
            for (int i = 0; i < 4; ++i) {
                const double x[4] = {b.x0 - out, b.x1 + out, b.x1 + out, b.x0 - out}, y[4] = {b.y0 - out, b.y0 - out, b.y1 + out, b.y1 + out};
                const int j = (i + 1) % 4;
                pen.flat(p(x[i], y[i], top), p(x[j], y[j], top), p(x[j], y[j], top + 0.42), p(x[i], y[i], top + 0.42), hSheet);
                if (i == 0) pen.flat(p(x[0], y[0], top + 0.42), p(x[1], y[1], top + 0.42), p(x[2], y[2], top + 0.42), p(x[3], y[3], top + 0.42), hSheet), pen.flat(p(x[3], y[3], top), p(x[2], y[2], top), p(x[1], y[1], top), p(x[0], y[0], top), hTrim);
            }
            pen.far_too = false;
            return;
        }
        const double pitch = gabled ? 0.62 : 0.52, rise = (deep / 2 + out) * pitch, z = top - out * pitch * 0.35, side = gabled ? 0.32 : out;
        if (gabled) {
            slope(p(b.x0 - side, b.y0 - out, z), p(b.x1 + side, b.y0 - out, z), p(b.x1 + side, ym, z + rise), p(b.x0 - side, ym, z + rise));
            slope(p(b.x1 + side, b.y1 + out, z), p(b.x0 - side, b.y1 + out, z), p(b.x0 - side, ym, z + rise), p(b.x1 + side, ym, z + rise));
            // seen from under the eaves
            pen.flat(p(b.x0 - side, ym, z + rise - 0.03), p(b.x1 + side, ym, z + rise - 0.03), p(b.x1 + side, b.y0 - out, z - 0.03), p(b.x0 - side, b.y0 - out, z - 0.03), hTrim);
            pen.flat(p(b.x1 + side, ym, z + rise - 0.03), p(b.x0 - side, ym, z + rise - 0.03), p(b.x0 - side, b.y1 + out, z - 0.03), p(b.x1 + side, b.y1 + out, z - 0.03), hTrim);
            for (const int e : {0, 1}) {
                const double x = e ? b.x1 : b.x0, peak = rise * (deep / 2) / (deep / 2 + out) + (z + rise * out / (deep / 2 + out)) - top;
                const Uv a{0, v_at(rBlank, 2)}, c{deep / kRound, v_at(rBlank, 2)}, t{deep / 2 / kRound, v_at(rBlank, 0)};
                if (e) pen.face(mHouse, {p(x, b.y0, top), p(x, b.y1, top), p(x, ym, top + peak), p(x, ym, top + peak)}, {a, c, t, t});
                else pen.face(mHouse, {p(x, b.y1, top), p(x, b.y0, top), p(x, ym, top + peak), p(x, ym, top + peak)}, {a, c, t, t});
                pen.far_too = false;
                for (const double y : {b.y0 - out, b.y1 + out}) { // the boards along its edge
                    const double g = e ? x + side + 0.01 : x - side - 0.01;
                    P3 q[4] = {p(g, y, z - 0.12), p(g, ym, z + rise - 0.14), p(g, ym, z + rise + 0.05), p(g, y, z + 0.07)};
                    if ((y < ym) != (e == 1)) std::swap(q[0], q[1]), std::swap(q[2], q[3]);
                    pen.flat(q[0], q[1], q[2], q[3], hTrim), pen.flat(q[1], q[0], q[3], q[2], hTrim);
                }
                pen.far_too = true;
            }
        } else { // hipped
            const double in = (std::min)(deep / 2 + out, (b.x1 - b.x0) / 2 + out - 0.1), e0 = left_open ? out : 0.02, e1 = right_open ? out : 0.02;
            const P3 r0 = p(b.x0 - e0 + (left_open ? in : 0), ym, z + rise), r1 = p(b.x1 + e1 - (right_open ? in : 0), ym, z + rise);
            slope(p(b.x0 - e0, b.y0 - out, z), p(b.x1 + e1, b.y0 - out, z), r1, r0), slope(p(b.x1 + e1, b.y1 + out, z), p(b.x0 - e0, b.y1 + out, z), r0, r1);
            if (right_open) slope(p(b.x1 + e1, b.y0 - out, z), p(b.x1 + e1, b.y1 + out, z), r1, r1);
            if (left_open) slope(p(b.x0 - e0, b.y1 + out, z), p(b.x0 - e0, b.y0 - out, z), r0, r0);
            pen.flat(p(b.x0 - e0, b.y1 + out, z - 0.03), p(b.x1 + e1, b.y1 + out, z - 0.03), p(b.x1 + e1, b.y0 - out, z - 0.03), p(b.x0 - e0, b.y0 - out, z - 0.03), hTrim);
        }
        pen.far_too = false;
        moulding(b, top - 0.36, 0.2, 0.1);
        if (b.storeys > 1) moulding(b, floor + rGround.tall - 0.12, 0.2, 0.06);
        for (const double x : {b.x0, b.x1})
            for (const double y : {b.y0, b.y1})
                if (x == b.x0 ? left_open : right_open) column(x + (x == b.x0 ? 0.15 : -0.15), y + (y == b.y0 ? 0.15 : -0.15), ground - 0.3, top - 0.36, 0.2);
        // a window in each end
        if (deep > 5.2)
            for (const int e : {0, 1})
                if (e ? right_open : left_open)
                    for (int k = 0; k < b.storeys; ++k) {
                        const Row& r = k ? rUpper : rGround;
                        const double x = e ? b.x1 + 0.02 : b.x0 - 0.02, z0 = floor + (k ? rGround.tall : 0.0) + 0.75, z1 = z0 + (k ? 2.1 : 2.4), y0 = ym - 0.8, y1 = ym + 0.8, u0 = kBay / 2 - 0.8;
                        const double low = r.tall - 0.75, high = low - (z1 - z0);
                        if (e) pen.band(r, p(x, y0, z0), p(x, y1, z0), p(x, y1, z1), p(x, y0, z1), u0, u0 + 1.6, low, high);
                        else pen.band(r, p(x, y1, z0), p(x, y0, z0), p(x, y0, z1), p(x, y1, z1), u0, u0 + 1.6, low, high);
                    }
        if (l.house == 'e' || b.storeys > 1)
            for (const double f : {0.24, 0.76})
                if (b.x1 - b.x0 > 9) chimney(b.x0 + (b.x1 - b.x0) * f, ym + 0.6, z + rise * 0.7, z + rise + 0.95);
    }

    // a gable across it in the middle of a long side: y the wall, way -1 to the platform, 1 to the street
    void cross_gable(double xm, double half, double y, int way, double ridge_y, double top) {
        const double f = y + way * 0.3, rise = half * 0.86, x0 = xm - half, x1 = xm + half;
        const double first = half > kBay ? 0 : kBay; // (three bays, or its door alone)
        pen.far_too = true;
        const auto front = [&](double xa, double xb) {
            wall(xa, f, xb, f, floor, 1, true, first);
            const Uv a{0, v_at(rBlank, 2)}, c{half * 2 / kRound, v_at(rBlank, 2)}, t{half / kRound, v_at(rBlank, 0)};
            pen.face(mHouse, {p(xa, f, top), p(xb, f, top), p(xm, f, top + rise), p(xm, f, top + rise)}, {a, c, t, t});
        };
        if (way < 0) front(x0, x1), wall(x1, f, x1, y, floor, 1, false, 0), wall(x0, y, x0, f, floor, 1, false, 0);
        else front(x1, x0), wall(x0, f, x0, y, floor, 1, false, 0), wall(x1, y, x1, f, floor, 1, false, 0);
        const double o = 0.3, zo = top - o * 0.86, g = f + way * 0.3;
        const P3 r0 = p(xm, g, top + rise), r1 = p(xm, ridge_y, top + rise);
        const P3 a0 = p(x0 - o, g, zo), a1 = p(x0 - o, ridge_y, zo), b0 = p(x1 + o, g, zo), b1 = p(x1 + o, ridge_y, zo);
        if (way < 0) slope(a1, a0, r0, r1), slope(b0, b1, r1, r0);
        else slope(a0, a1, r1, r0), slope(b1, b0, r0, r1);
        pen.far_too = false;
        for (const int e : {-1, 1}) {
            const double xe = xm + e * (half + o), k = g + way * 0.01;
            P3 q[4] = {p(xe, k, zo - 0.16), p(xm, k, top + rise - 0.16), p(xm, k, top + rise + 0.05), p(xe, k, zo + 0.05)};
            if ((e < 0) != (way < 0)) std::swap(q[0], q[1]), std::swap(q[2], q[3]);
            pen.flat(q[0], q[1], q[2], q[3], hTrim), pen.flat(q[1], q[0], q[3], q[2], hTrim);
        }
        // its clock, on a ring of stone
        const V2d read = h.d * (way < 0 ? 1.0 : -1.0), c = h.a + h.d * xm + h.back * (f + way * 0.03);
        if (half > kBay) clock(pen, c, read, top + rise * 0.32 - 0.45, top + rise * 0.32 + 0.45);
    }

    void steps(double x, double y) { // from the street up to its door
        const double high = floor - ground;
        if (high < 0.12) return;
        const int n = (std::max)(1, static_cast<int>(std::lround(high / 0.17)));
        const V2d c = h.a + h.d * x + h.back * y;
        pen.box(c + h.back * 0.6, h.d, 1.5, 0.6, ground - 0.4, floor - 0.02, hStone);
        for (int k = 1; k < n; ++k) pen.box(c + h.back * (1.2 + 0.3 * k - 0.15), h.d, 1.5, 0.152, ground - 0.4, floor - high * k / n, hStone);
        for (const double e : {-1.5, 1.5}) {
            const V2d q = c + h.d * e;
            pen.bar(at(q + h.back * 0.05, floor + 0.95), at(q + h.back * 1.2, floor + 0.95), 0.05, 0.05, cIron), pen.bar(at(q + h.back * 1.2, floor + 0.95), at(q + h.back * (0.9 + 0.3 * n), ground + 0.95), 0.05, 0.05, cIron);
            pen.box(q + h.back * 1.2, h.d, 0.03, 0.03, ground, floor + 0.95, cIron), pen.box(q + h.back * (0.9 + 0.3 * n), h.d, 0.03, 0.03, ground - 0.1, ground + 0.95, cIron);
        }
    }
};
} // namespace

void draw_hall(Model& m, const Hall& whole, double floor, double ground, bool roofed, const Look& l) {
    Hall h = whole;
    const int bays = (std::max)(2, static_cast<int>(h.wide / kBay));
    const double wide = bays * kBay;
    h.a = h.a + h.d * ((h.wide - wide) / 2), h.wide = wide;
    Pen pen{m};
    Hall3 t{pen, h, l, floor, ground};
    const double deep = h.deep, mid_door = (bays / 2 + 0.5) * kBay;
    t.door = mid_door;
    double top = floor + rGround.tall;
    if (l.house == 'p' && l.storeys > 1 && deep > 5.5) { // its middle one storey higher than its wings
        if (bays <= 6) t.block({0, wide, 0, deep, 2}, false, true, true);
        else {
            const int m_ = bays >= 11 ? 5 : bays % 2 ? 5 : 4, a = (bays - m_) / 2, b = a + m_;
            t.block({0, a * kBay, 0.5, deep - 0.5, 1}, false, true, false), t.block({b * kBay, wide, 0.5, deep - 0.5, 1}, false, false, true);
            t.block({a * kBay, b * kBay, 0, deep, 2}, false, true, true);
        }
    } else {
        t.block({0, wide, 0, deep, 1}, l.house == 'e', true, true);
        if (l.house == 'e' && bays >= 5) {
            const double half = (bays >= 7 ? 3 : 1) * kBay / 2;
            t.cross_gable(mid_door, half, deep, 1, deep / 2, top);
            if (!roofed) t.cross_gable(mid_door, half, 0, -1, deep / 2, top);
        }
    }
    // over the door on the street: a small roof, and the name
    const bool crossed_ = l.house == 'e' && bays >= 5;
    const double y = deep + (crossed_ ? 0.3 : 0.0), x = mid_door;
    t.steps(x, y);
    const V2d c = h.a + h.d * x + h.back * y;
    pen.far_too = true;
    pen.box(c + h.back * 0.75, h.d, 1.75, 0.75, floor + 3.12, floor + 3.24, cIron, true);
    pen.far_too = false;
    for (const double e : {-1.6, 1.6}) pen.bar(at(c + h.d * e + h.back * 1.4, floor + 3.2), at(c + h.d * e, floor + 3.72), 0.03, 0.03, cIron);
    if (!m.board.empty()) name(pen, c + h.back * 1.515, h.d * -1.0, 2.7, floor + 3.0, floor + 3.0 + 2.7 / 4), pen.box(c + h.back * 1.48, h.d, 1.38, 0.03, floor + 2.97, floor + 3.03 + 2.7 / 4, cDark, true);
}

// ---- their pictures ----

namespace {
float grain(int x, int y, unsigned s) { // 0..1
    unsigned h = static_cast<unsigned>(x) * 374761393u + static_cast<unsigned>(y) * 668265263u + s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xffff) / 65535.f;
}
float cloud(double x, double y, int round, unsigned s) { // soft, the same again after `round` along x
    const int x0 = static_cast<int>(std::floor(x)), y0 = static_cast<int>(std::floor(y));
    double fx = x - x0, fy = y - y0;
    fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy);
    const auto w = [&](int a) { return ((a % round) + round) % round; };
    const double a = grain(w(x0), y0, s), b = grain(w(x0 + 1), y0, s), c = grain(w(x0), y0 + 1, s), d = grain(w(x0 + 1), y0 + 1, s);
    return static_cast<float>((a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy);
}
Rgb lit(Rgb c, double k) { return {static_cast<float>(c.r * k), static_cast<float>(c.g * k), static_cast<float>(c.b * k)}; }
Rgb mix(Rgb a, Rgb b, double t) { return {static_cast<float>(a.r + (b.r - a.r) * t), static_cast<float>(a.g + (b.g - a.g) * t), static_cast<float>(a.b + (b.b - a.b) * t)}; }

struct Canvas {
    int w, h;
    std::vector<Rgb> px;
    std::vector<std::uint8_t> a;
    Canvas(int W, int H, Rgb c = {}, bool clear = false) : w(W), h(H), px(static_cast<std::size_t>(W) * static_cast<std::size_t>(H), c), a(px.size(), static_cast<std::uint8_t>(clear ? 0 : 255)) {}
    void set(int x, int y, Rgb c) { px[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] = c, a[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] = 255; }
    template <class F> void row(const Row& r, F&& f) { // f(metres along, metres from its top, pixel, pixel)
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < w; ++x) f((x + 0.5) / w * kRound, (y + 0.5) / r.h * r.tall, x, r.y + y);
    }
    void fill(int x0, int y0, int x1, int y1, Rgb c, float rough, unsigned s) {
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) set(x, y, lit(c, 1 + (grain(x, y, s) - 0.5) * rough));
    }
    [[nodiscard]] Image image() const {
        Image im;
        im.w = w, im.h = h;
        const auto c = [](float v) { return static_cast<std::uint8_t>((std::clamp)(v + 0.5f, 0.f, 255.f)); };
        for (const Rgb& p : px) im.bgr.push_back(c(p.b)), im.bgr.push_back(c(p.g)), im.bgr.push_back(c(p.r));
        return im;
    }
    [[nodiscard]] sco_texture::Picture cut_out() const {
        sco_texture::Picture p;
        p.w = w, p.h = h;
        const auto c = [](float v) { return static_cast<std::uint8_t>((std::clamp)(v + 0.5f, 0.f, 255.f)); };
        for (std::size_t i = 0; i < px.size(); ++i) p.rgba.insert(p.rgba.end(), {c(px[i].r), c(px[i].g), c(px[i].b), a[i]});
        return p;
    }
};

double joint(double x, double step, double wide) { // 1 in the joint, 0 out of it
    const double m = x - std::floor(x / step) * step;
    return m < wide ? 1 : 0;
}
Rgb brick(double x, double z, Rgb base, unsigned s) { // English bond: a course of long ones, a course of heads
    const int course = static_cast<int>(std::floor(z / 0.077));
    const double l = course % 2 ? kRound / 72 : kRound / 36, sx = x + (course % 2 ? l * 0.5 : 0);
    const int at = static_cast<int>(std::floor(sx / l)) % (course % 2 ? 72 : 36);
    if (z - course * 0.077 < 0.013 || sx - std::floor(sx / l) * l < 0.013) return lit(mix(base, {190, 182, 168}, 0.62), 0.86);
    const double t = grain(at, course, s), u = grain(at, course, s + 1);
    return lit(mix(base, {base.r * 0.72f, base.g * 0.62f, base.b * 0.64f}, u > 0.8 ? 0.8 : u * 0.3), 0.84 + t * 0.3);
}

void paint_platform(const Look& l, Canvas& c, Canvas& night) {
    const Rgb stone{172, 169, 162}, dark{92, 92, 92}, yellow{222, 176, 44};
    const auto paving = [&](double x, double y, int px, int py) {
        const double soil = 0.90 + 0.16 * cloud(x * 1.5, y * 1.5 + 7, 12, 1) - 0.05 * grain(px, py, 2) + 0.05 * cloud(x * 6, y * 6, 48, 3);
        if (l.paving == 'a') return lit({116, 115, 113}, soil + (grain(px, py, 4) - 0.5) * 0.24);
        const double step = l.paving == 't' ? 0.25 : 0.5;
        const Rgb base = l.paving == 't' ? Rgb{168, 158, 142} : Rgb{158, 156, 150};
        const double tone = 0.95 + 0.1 * grain(static_cast<int>(x / step), static_cast<int>(y / step), 5);
        return lit(base, soil * tone * (joint(x, step, 0.014) + joint(y, step, 0.014) > 0 ? 0.72 : 1) + (grain(px, py, 4) - 0.5) * 0.05);
    };
    c.row(rPave, [&](double x, double y, int px, int py) { c.set(px, py, paving(x, y, px, py)); });
    const auto studs = [&](double x, double y, Rgb base, int px, int py) { // blocks of 0.4 m with their round heads, lit from the upper left
        const double f = 0.0667, u = x - std::floor(x / f) * f - f / 2, v = y - std::floor(y / f) * f - f / 2, d = std::hypot(u, v);
        double k = 0.93 + 0.1 * grain(static_cast<int>(x / 0.4), static_cast<int>(y / 0.4), 9) - 0.12 * cloud(x * 3, y * 2, 24, 8);
        if (joint(x, 0.4, 0.012) > 0) k *= 0.7;
        else if (d < 0.02) k *= 1.10 - 6 * (u + v);
        else if (d < 0.028 && u + v > 0) k *= 0.74;
        return lit(base, k + (grain(px, py, 6) - 0.5) * 0.06);
    };
    c.row(rEdge, [&](double x, double y, int px, int py) {
        const double soil = 0.92 + 0.14 * cloud(x * 2, y * 4, 16, 11) + (grain(px, py, 12) - 0.5) * 0.08;
        Rgb q = paving(x, y + 0.02, px, py);
        const auto kerb = [&](double wide) { // long slabs of concrete, their nose worn light
            if (y < wide) q = lit(stone, soil * (joint(x, 1.0, 0.014) > 0 ? 0.66 : 1) * (y < 0.05 ? 1.12 : y > wide - 0.014 ? 0.7 : 1));
        };
        const auto stripe = [&](double y0, double y1, Rgb p) {
            if (y >= y0 && y < y1 && grain(px / 2, py / 2, 13) > 0.05) q = lit(p, soil);
        };
        if (l.edge == 'd') {
            if (y < 0.61) q = studs(x, y, yellow, px, py);
        } else if (l.edge == 'w') {
            kerb(0.45), stripe(0.72, 0.84, {232, 232, 226});
            if (y > 0.86 && y < 1.16) q = lit({186, 184, 178}, soil * (std::fabs(std::sin(y / 0.0375 * kPi)) < 0.4 ? 0.78 : 1.04) * (joint(x, 0.5, 0.012) > 0 ? 0.75 : 1));
        } else if (l.edge == 'b') {
            kerb(0.6), stripe(0.0, 0.1, {236, 236, 230});
            if (y > 0.61 && y < 0.99) q = studs(x, y - 0.61, {196, 172, 128}, px, py);
            stripe(1.06, 1.15, yellow);
        } else if (l.edge == 'l') kerb(0.5), stripe(0.86, 0.98, yellow);
        else {
            kerb(0.36);
            if (y > 0.37 && y < 0.77) q = studs(x, y - 0.37, yellow, px, py);
        }
        c.set(px, py, q);
    });
    c.row(rFront, [&](double x, double y, int px, int py) {
        const double wet = cloud(x * 5, y * 0.6, 40, 21), k = (y < 0.16 ? 0.52 + y * 2.4 : 0.92) * (0.86 + 0.2 * cloud(x * 1.5, y * 2, 12, 22)) * (1 - 0.22 * (std::max)(0.0, wet - 0.55) * 2) * (y > 0.95 ? 1 - (y - 0.95) * 0.8 : 1);
        Rgb q = l.brick_front ? brick(x, y, {132, 78, 62}, 23) : lit({152, 149, 142}, joint(x, 2.0, 0.02) > 0 ? 0.6 : 1 + (grain(px, py, 24) - 0.5) * 0.1);
        c.set(px, py, lit(q, k));
    });
    c.row(rRoof, [&](double x, double y, int px, int py) { // corrugated sheets, a metre wide, their laps, a little rust
        const double wave = std::sin(x / kRound * 104 * 2 * kPi), rust = cloud(x * 4, y * 0.5 + 3, 32, 31), sheet = 0.95 + 0.09 * grain(static_cast<int>(x / 1.0), 0, 32);
        Rgb q = lit(l.sheet, (0.93 + 0.17 * wave) * sheet * (0.92 + 0.14 * cloud(x * 2, y * 2, 16, 33)));
        if (rust > 0.76) q = mix(q, {126, 82, 58}, (rust - 0.76) * 1.9);
        if (std::fabs(y - 1.0) < 0.014 || joint(x, 1.0, 0.016) > 0) q = lit(q, 0.74);
        c.set(px, py, lit(q, 1 + (grain(px, py, 34) - 0.5) * 0.05));
    });
    const bool boards = l.canopy == Canopy::iron;
    c.row(rSoffit, [&](double x, double y, int px, int py) {
        const Rgb base = boards ? mix(l.trim, {150, 146, 134}, 0.35) : Rgb{198, 197, 192};
        double k = 0.74 + 0.08 * cloud(x * 2, y * 3, 16, 41) + (grain(px, py, 42) - 0.5) * 0.04;
        if (boards) k *= joint(y, 0.125, 0.014) > 0 ? 0.66 : 1, k *= joint(x, 1.0, 0.085) > 0 ? 0.6 : 1;
        else k *= joint(x, 2.0, 0.02) > 0 || joint(y, 0.5, 0.012) > 0 ? 0.8 : 1;
        c.set(px, py, lit(base, k * 1.15));
    });
    const Rgb band = l.canopy == Canopy::iron ? l.iron : l.canopy == Canopy::glass ? Rgb{150, 156, 160} : mix(l.sheet, {96, 100, 104}, 0.45);
    c.row(rFascia, [&](double x, double y, int px, int py) { c.set(px, py, lit(band, (y < 0.04 ? 1.35 : y > 0.21 ? 0.62 : 1.0) * (joint(x, 2.0, 0.02) > 0 ? 0.75 : 1) + (grain(px, py, 43) - 0.5) * 0.05)); });
    c.row(rGlaze, [&](double x, double y, int px, int py) {
        const double sky = 0.86 + 0.22 * cloud(x * 0.75, y * 0.8, 6, 44);
        const bool bar = joint(x, 1.0, 0.05) > 0 || joint(y + 0.03, 1.0, 0.06) > 0;
        c.set(px, py, bar ? lit({150, 156, 158}, 0.95) : lit({132, 164, 172}, sky));
    });
    const Rgb colour[cColours] = {l.iron, {148, 152, 154}, {168, 165, 158}, l.canopy == Canopy::iron ? Rgb{126, 84, 54} : Rgb{140, 108, 76}, {236, 236, 230}, {30, 31, 33}, yellow, {250, 244, 218}, l.trim, l.stone, l.board, dark, lit(l.sheet, 0.92)};
    for (int k = 0; k < cColours; ++k) c.fill(224 + k / 4 * 32, kCells + k % 4 * 32, 256 + k / 4 * 32, kCells + 32 + k % 4 * 32, colour[k], 0.07f, 50 + static_cast<unsigned>(k));
    for (int y = 0; y < 128; ++y) // the clock: ten past ten
        for (int x = 0; x < 128; ++x) {
            const double u = (x - 63.5) / 63.5, v = (63.5 - y) / 63.5, r = std::hypot(u, v), a = std::atan2(u, v);
            Rgb q = r > 0.98 ? dark : r > 0.88 ? Rgb{40, 42, 44} : Rgb{244, 243, 236};
            if (r < 0.84 && r > 0.66 && std::fabs(std::remainder(a, kPi / 6)) * r < 0.032) q = {26, 26, 28};
            const auto hand = [&](double way, double l_, double w) {
                const double s = u * std::sin(way) + v * std::cos(way), t = std::fabs(u * std::cos(way) - v * std::sin(way));
                if (s > -0.1 && s < l_ && t < w) q = {20, 20, 22};
            };
            hand(305 * kPi / 180, 0.44, 0.05), hand(60 * kPi / 180, 0.68, 0.035);
            c.set(x, kCells + y, q), night.set(x / 4, (kCells + y) / 4, r < 0.88 && q.r > 200 ? Rgb{150, 146, 128} : Rgb{});
        }
    for (int y = 0; y < 128; ++y) // the times: a head in the board's colour, columns of small lines
        for (int x = 0; x < 96; ++x) {
            Rgb q{238, 237, 230};
            if (x < 3 || x > 92 || y < 3 || y > 124) q = {120, 124, 126};
            else if (y < 22) q = l.board.r + l.board.g > 380 ? Rgb{60, 62, 70} : l.board;
            else if (y > 27 && y < 118 && (y - 27) % 5 < 2 && x > 7 && x < 88 && (x - 7) % 14 < 10 && grain(x / 2, y / 5, 61) > 0.25) q = {84, 86, 92};
            c.set(128 + x, kCells + y, q);
        }
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 8; ++x) night.set((224 + cLamp / 4 * 32) / 4 + x, (kCells + cLamp % 4 * 32) / 4 + y, {255, 236, 190});
}

struct Opening { // of the station's front
    double x, half, sill, head, arch;
    bool door;
};
// The front of the station at one point: its wall, or what its window or door has there. night: how it glows
Rgb front_at(const Look& l, double x, double z, double tall, bool upper, bool blank, int px, int py, Rgb& night) {
    const double soil = 0.93 + 0.1 * cloud(x * 1.2, z * 0.9 + (upper ? 9 : 0), 10, 71) + (grain(px, py, 72) - 0.5) * 0.04;
    const bool e = l.house == 'e', modern = l.house == 'c';
    const auto stucco = [&] { return lit(l.wall, soil * (0.97 + 0.06 * cloud(x * 5, z * 5, 40, 73))); };
    Rgb q = e || (l.house == 'p' && l.wall.r > l.wall.b * 1.7f && l.wall.r < 190) ? lit(brick(x, z, l.wall, 74), soil) : modern ? lit(l.wall, soil * (joint(x, kBay, 0.02) > 0 || joint(z, 1.0, 0.015) > 0 ? 0.74 : 1)) : stucco();
    if (blank) return q;
    if (!upper && z < 0.55) q = lit(l.stone, soil * (z > 0.47 ? 1.12 : joint(z, 0.27, 0.016) > 0 || joint(x + (z < 0.27 ? 0.33 : 0.0), kRound / 12, 0.016) > 0 ? 0.68 : 0.88));
    if (!modern && !upper && z > 3.24 && z < 3.38) q = lit(l.trim, soil * (z < 3.27 ? 0.78 : 1));
    Opening o{};
    const int bay = static_cast<int>(x / kBay);
    o.x = (bay + 0.5) * kBay, o.door = !upper && bay == 1;
    if (modern) o.half = 1.12, o.sill = o.door ? 0 : upper ? 0.7 : 0.5, o.head = upper ? 2.4 : 2.8;
    else if (upper) o.half = 0.5, o.sill = 0.85, o.head = 2.45, o.arch = e ? 0.12 : 0;
    else if (o.door) o.half = 0.68, o.sill = 0, o.head = 2.95, o.arch = e ? 0.5 : l.wall.g > 185 ? 0.0 : 0.3;
    else o.half = 0.55, o.sill = 0.95, o.head = 2.85, o.arch = e ? 0.36 : 0;
    const double u = x - o.x, over = o.arch > 0 ? o.arch * (u / o.half) * (u / o.half) : 0;
    const auto in = [&](double by) { return std::fabs(u) < o.half + by && z > o.sill - (o.door ? 0 : by) && z < o.head - over + by; };
    if (!in(modern ? 0.05 : 0.17)) {
        if (!modern && !o.door && std::fabs(u) < o.half + 0.24 && z > o.sill - 0.25 && z <= o.sill - 0.17) return lit(l.trim, 1.04 * soil); // (the sill)
        if (!modern && !o.door && std::fabs(u) < o.half + 0.2 && z > o.sill - 0.42 && z <= o.sill - 0.25) return lit(q, 0.78); // (its shade)
        return q;
    }
    if (!in(0)) {
        if (modern) return lit(l.door, 0.8);
        const double k = z > o.head - over - 0.02 && e ? (std::fabs(std::remainder(std::atan2(u, z - o.head + 1.4), 0.12)) < 0.008 ? 0.74 : 1.02) : joint(z, 0.3, 0.012) > 0 ? 0.8 : 1; // (stones round it, the key over it)
        return lit(l.trim, soil * k * (u > o.half ? 0.93 : 1));
    }
    // inside: its frame, its panes; the shade of the reveal above and to the left
    const double from_top = o.head - over - z, shade = from_top < 0.16 ? 0.45 : u + o.half < 0.09 ? 0.6 : 1;
    const Rgb wood = l.door, white = modern ? l.door : Rgb{228, 226, 216};
    const auto pane = [&](double cx, double cz) {
        const double sky = 0.55 + 0.35 * (cz / 3) + 0.25 * cloud(x * 1.5 + z * 0.8, z * 0.6, 12, 75) + ((static_cast<int>((u * 0.8 + z) * 2.4) % 5) == 0 ? 0.12 : 0);
        const Rgb glass = lit({58, 74, 84}, sky);
        const double on = grain(bay + (upper ? 11 : 0), 3, 76);
        night = on > 0.3 || o.door ? lit({236, 196, 126}, (0.62 + 0.3 * cloud(cx * 2, cz * 2, 16, 77)) * (z > 1 ? 1 : 0.8)) : Rgb{};
        return lit(glass, shade);
    };
    if (o.door) {
        const double lintel = modern ? 2.3 : 2.2;
        if (std::fabs(z - lintel) < 0.05 || std::fabs(u) > o.half - 0.06) return lit(modern ? l.door : wood, shade * 1.1);
        if (z > lintel) return !modern && std::fabs(std::remainder(std::atan2(u, z - lintel), 0.62)) < 0.05 ? lit(wood, shade) : pane(u, z); // (a fan of panes over it)
        if (modern) return std::fabs(std::fabs(u) - 0.02) < 0.025 || z < 0.1 || std::fabs(z - 1.05) < 0.03 ? lit(l.door, shade) : pane(u, z);
        if (std::fabs(u) < 0.012) return lit(wood, 0.45);
        const double a = std::fabs(std::fabs(u) - 0.31), top = z > 1.05 && z < 2.02, low = z > 0.2 && z < 0.9;
        if (a < 0.2 && top) return a > 0.18 || z < 1.08 || z > 1.99 ? lit(wood, 0.7) : pane(u, z);
        return lit(wood, (a < 0.2 && low ? (a > 0.18 || z < 0.23 || z > 0.87 ? 0.68 : 1.12) : 1) * shade * (0.95 + 0.1 * cloud(x * 10, z, 80, 78)));
    }
    if (std::fabs(u) > o.half - 0.055 || from_top < 0.055 || z < o.sill + 0.06) return lit(white, shade);
    const double half = o.sill + (o.head - o.sill) * (modern ? 0.68 : 0.52);
    if (std::fabs(z - half) < 0.028 || std::fabs(std::fabs(u) - (modern ? 0.37 : 0)) < 0.018 || (!modern && z > half && std::fabs(z - (half + o.head) / 2) < 0.014)) return lit(white, shade * 0.96);
    (void)tall;
    return pane(u, z);
}

void paint_house(const Look& l, Canvas& c, Canvas& night) {
    const auto glow = [&](int px, int py, Rgb n) {
        if (px % 2 == 0 && py % 2 == 0) night.set(px / 2, py / 2, n);
    };
    for (const Row* r : {&rGround, &rUpper, &rBlank})
        c.row(*r, [&](double x, double y, int px, int py) {
            Rgb n{};
            c.set(px, py, front_at(l, x, r->tall - y, r->tall, r == &rUpper, r == &rBlank, px, py, n)), glow(px, py, n);
        });
    const bool sheet = l.house != 'p';
    c.row(rTiles, [&](double x, double y, int px, int py) {
        const double soil = 0.88 + 0.2 * cloud(x * 1.5, y * 1.5, 12, 81) + (grain(px, py, 82) - 0.5) * 0.05;
        if (sheet) {
            const double rust = cloud(x * 4, y * 0.5 + 3, 32, 83);
            Rgb q = lit(l.roof, soil * (0.94 + 0.15 * std::sin(x / kRound * 104 * 2 * kPi)) * (std::fabs(y - 1) < 0.016 ? 0.74 : 1));
            c.set(px, py, rust > 0.78 ? mix(q, {130, 84, 58}, (rust - 0.78) * 1.8) : q);
            return;
        }
        const double row = std::floor(y / 0.25), sx = x + (static_cast<int>(row) % 2 ? 0.1 : 0), f = sx - std::floor(sx / 0.2) * 0.2, down = y - row * 0.25;
        const double tone = 0.86 + 0.26 * grain(static_cast<int>(sx / 0.2) % 40, static_cast<int>(row), 84);
        c.set(px, py, lit(l.roof, soil * tone * (0.82 + 0.3 * std::sin(f / 0.2 * kPi)) * (down > 0.215 ? 0.66 : 1)));
    });
    c.row(rTrim, [&](double x, double y, int px, int py) {
        const double k = y < 0.09 ? 1.08 : y < 0.13 ? 0.72 : y < 0.27 ? (l.house == 'c' ? 0.95 : joint(x, 0.2, 0.1) > 0 ? 1.0 : 0.68) : y < 0.31 ? 0.7 : 0.95;
        c.set(px, py, lit(l.trim, k * (0.94 + 0.1 * cloud(x * 3, y * 6, 24, 85))));
    });
    const Rgb colour[hColours] = {l.trim, lit(l.stone, 0.9), l.door, {168, 96, 70}, l.roof, l.wall};
    for (int k = 0; k < hColours; ++k) c.fill(k * 32, 992, k * 32 + 32, 1024, colour[k], 0.06f, 90 + static_cast<unsigned>(k));
}

void paint_thin(const Look& l, Canvas& c) { // what one sees through: the boards of the eaves, the fence, the panes, the scrolls
    std::fill(c.px.begin(), c.px.end(), l.iron), std::fill(c.a.begin(), c.a.end(), std::uint8_t{0});
    for (int y = rValance.y; y < rValance.y + rValance.h; ++y)
        for (int x = 0; x < c.w; ++x) c.px[static_cast<std::size_t>(y) * static_cast<std::size_t>(c.w) + static_cast<std::size_t>(x)] = l.trim;
    c.row(rValance, [&](double x, double y, int px, int py) { // sawn boards, 12 cm wide, each to a point with a hole over it
        const double f = x - std::floor(x / 0.125) * 0.125 - 0.0625, end = 0.44 - std::fabs(f) * 2.2;
        if (y > end || std::hypot(f, y - 0.30) < 0.022) return;
        c.set(px, py, lit(l.trim, (std::fabs(f) > 0.054 ? 0.7 : 1) * (y < 0.05 ? 0.8 : 1) * (0.95 + 0.08 * grain(px / 16, 1, 95))));
    });
    c.row(rFence, [&](double x, double y, int px, int py) {
        const double f = x - std::floor(x / 0.125) * 0.125 - 0.0625, g = x - std::floor(x / 2.0) * 2.0 - 1.0;
        const bool post = std::fabs(g) < 0.04, rail = std::fabs(y - 0.08) < 0.026 || std::fabs(y - 0.98) < 0.022, bar = std::fabs(f) < 0.0165 && y > 0.08 && y < 0.98;
        if (post || rail || bar) c.set(px, py, lit(l.iron, post ? 0.9 : rail ? 1.15 : f < 0 ? 1.1 : 0.85));
    });
    c.row(rPane, [&](double x, double y, int px, int py) {
        const double f = x - std::floor(x), k = std::fabs(f - 0.5);
        const bool frame = k > 0.465 || y < 0.05 || y > 1.94 || std::fabs(y - 1.0) < 0.022;
        const bool dots = std::fabs(y - 0.62) < 0.05 && std::fabs(std::remainder(x, 0.125)) < 0.028; // (so that nobody runs into it)
        if (frame) c.set(px, py, l.iron);
        else if (dots) c.set(px, py, {226, 230, 230});
    });
    for (int y = 0; y < 176; ++y)
        for (int x = 0; x < 176; ++x) {
            const double u = (x + 0.5) / 176, v = (y + 0.5) / 176, arc = std::fabs(std::hypot(1.02 - u, 1.02 - v) - 0.98);
            const double ring = std::fabs(std::hypot(u - 0.24, v - 0.24) - 0.13), small_ = std::fabs(std::hypot(u - 0.52, v - 0.12) - 0.06), low = std::fabs(std::hypot(u - 0.12, v - 0.52) - 0.06);
            if (arc < 0.036 || ring < 0.026 || small_ < 0.022 || low < 0.022 || u < 0.05 || v < 0.05) c.set(x, kBracket + y, lit(l.iron, arc < 0.036 ? 1.15 : 0.95));
        }
}
} // namespace

bool write_pictures(const fs::path& dir, const Look& l) {
    std::error_code ec;
    if (fs::exists(dir / kPlatform, ec) && fs::exists(dir / kHouse, ec) && fs::exists(dir / kThin, ec) && fs::exists(dir / kPlatformNight, ec) && fs::exists(dir / kHouseNight, ec)) return true;
    fs::create_directories(dir, ec);
    Canvas a(kSide, kSide), an(kSide / 4, kSide / 4), b(kSide, kSide), bn(kSide / 2, kSide / 2), t(kSide, kThinHigh, {}, true);
    paint_platform(l, a, an), paint_house(l, b, bn), paint_thin(l, t);
    return save_dds(dir / kPlatform, a.image()) && save_dds(dir / kPlatformNight, an.image()) && save_dds(dir / kHouse, b.image()) && save_dds(dir / kHouseNight, bn.image()) && sco_texture::write_dds(dir / kThin, t.cut_out(), true);
}

bool write_name(const fs::path& file, const std::vector<std::string>& lines, const Look& l) {
    if (lines.empty()) return false;
    Canvas c(512, 128, l.board);
    Image im = c.image();
    const auto fill = [&](int x0, int y0, int x1, int y1, Rgb q) {
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) {
                auto* p = &im.bgr[(static_cast<std::size_t>(y) * 512 + static_cast<std::size_t>(x)) * 3];
                p[0] = static_cast<std::uint8_t>(q.b), p[1] = static_cast<std::uint8_t>(q.g), p[2] = static_cast<std::uint8_t>(q.r);
            }
    };
    if (l.rim.r >= 0) fill(0, 0, 512, 128, l.rim), fill(6, 6, 506, 122, l.board);
    if (l.cc == "JP") fill(6, 88, 506, 104, l.rim); // (the line's colour along it)
    const auto dress = [&](const std::string& s) { return l.upper ? capitals(s, l.cc) : s; };
    const bool two = lines.size() > 1;
    const int up = l.cc == "JP" ? -14 : 0;
    bool ok = fit_text(im, 26, (two ? 24 : 38) + up, 460, two ? 44 : 52, dress(lines[0]), l.ink, Letters::bold, 0, l.cc);
    if (two) ok = fit_text(im, 40, 84 + up + (up ? 24 : 0), 432, up ? 16 : 24, lines[1], l.ink, Letters::plain, 0, l.cc) || ok;
    std::error_code ec;
    fs::create_directories(file.parent_path(), ec);
    return ok && save_dds(file, im);
}

bool write(const fs::path& dir, const std::string& stem, Model&& model) {
    std::error_code ec;
    if (model.m[0].triangles.empty()) return false;
    fs::create_directories(dir / "model", ec);
    const char* files[kMats] = {kPlatform, kHouse, kThin, model.board.c_str()};
    std::ofstream o(dir / (stem + ".sco"), std::ios::trunc);
    o << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nBuildings\nFeditor\n\n";
    double reach = 0;
    for (const auto& v : model.m[0].vertices) reach = (std::max)(reach, std::sqrt(static_cast<double>(v.position[0]) * v.position[0] + static_cast<double>(v.position[1]) * v.position[1] + static_cast<double>(v.position[2]) * v.position[2]));
    char near_[32];
    std::snprintf(near_, sizeof(near_), "%.3f", 2 * reach / ((reach + 260) * 1.047)); // (its size on the screen from 260 m past its end, of 60 degrees)
    const bool two = !model.m[1].triangles.empty();
    for (int level = 0; level < (two ? 2 : 1); ++level) {
        auto& m = model.m[level];
        m.z_up = true;
        std::vector<int> to(kMats, -1);
        for (auto& t : m.triangles) {
            int& k = to[t.material];
            if (k < 0) {
                k = static_cast<int>(m.materials.size());
                o3d::Material mt{};
                for (float& d : mt.fixed.diffuse) d = 1.f;
                mt.fixed.power = 5.f, mt.texture = files[t.material];
                m.materials.push_back(mt);
            }
            t.material = static_cast<std::uint16_t>(k);
        }
        const std::string file = stem + (level ? "_1.o3d" : ".o3d");
        if (!o3d::write_o3d_file(dir / "model" / file, m)) return false;
        if (two) o << "[LOD]\n" << (level ? "0" : near_) << "\n\n";
        o << "[mesh]\n" << file << "\n\n";
        for (const auto& mt : m.materials)
            if (mt.texture == kThin) o << "[matl]\n" << kThin << "\n0\n\n[matl_alpha]\n1\n\n";
            else if (mt.texture == kPlatform) o << "[matl]\n" << kPlatform << "\n0\n\n[matl_nightmap]\n" << kPlatformNight << "\n\n";
            else if (mt.texture == kHouse) o << "[matl]\n" << kHouse << "\n0\n\n[matl_nightmap]\n" << kHouseNight << "\n\n";
    }
    o << "[fixed]\n\n[absheight]\n\n[nocollision]\n\n";
    return static_cast<bool>(o);
}

} // namespace omsi::routegen::station
