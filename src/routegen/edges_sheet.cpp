// The one sheet of pictures of edges.cpp: chain link, railings, leaves, stone, concrete, plot walls, gates, all drawn here.
#include "routegen/edges.hpp"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <mutex>
#include <system_error>

#include "routegen/edges_sheet.hpp"
#include "routegen/spline_pack.hpp"

namespace omsi::routegen::edges {

namespace fs = std::filesystem;

namespace {
float grain(int x, int y, unsigned s) {
    unsigned h = static_cast<unsigned>(x) * 374761393u + static_cast<unsigned>(y) * 668265263u + s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return static_cast<float>((h ^ (h >> 16)) & 0xffff) / 65535.f;
}
int whole(double x) { return static_cast<int>(std::floor(x)); }
double frac(double x) { return x - std::floor(x); }
// soft noise that repeats every px, py of its cells
double cloud(double x, double y, int px, int py, unsigned s) {
    const int x0 = whole(x), y0 = whole(y);
    double fx = x - x0, fy = y - y0;
    fx = fx * fx * (3 - 2 * fx), fy = fy * fy * (3 - 2 * fy);
    const int xa = ((x0 % px) + px) % px, xb = (xa + 1) % px, ya = ((y0 % py) + py) % py, yb = (ya + 1) % py;
    const double a = grain(xa, ya, s), b = grain(xb, ya, s), c = grain(xa, yb, s), d = grain(xb, yb, s);
    return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
}
// the same in four sizes, px by py the coarsest one's cells (x, y in those)
double rough(double x, double y, int px, int py, unsigned s) {
    double v = 0, k = 0.5;
    for (int i = 0; i < 4; ++i) v += k * cloud(x, y, px, py, s + static_cast<unsigned>(i)), x *= 2, y *= 2, px *= 2, py *= 2, k *= 0.5;
    return v / 0.9375;
}
struct Dot {
    double r = 0, g = 0, b = 0, a = 1;
};
Dot lit(Dot c, double by) { return {c.r + by, c.g + by, c.b + by, c.a}; }
Dot blend(Dot a, Dot b, double t) { return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a}; }
double bar(double x, double c, double half, double soft) { return (std::clamp)((half - std::fabs(x - c)) / soft + 0.5, 0.0, 1.0); }

struct Canvas {
    std::vector<float> f = std::vector<float>(static_cast<std::size_t>(kSheetW) * kSheetH * 4);
    float* at(int x, int y) { return &f[(static_cast<std::size_t>(y) * kSheetW + static_cast<std::size_t>(x)) * 4]; }
    void set(int x, int y, const Dot& c) {
        float* p = at(x, y);
        p[0] = static_cast<float>(c.r), p[1] = static_cast<float>(c.g), p[2] = static_cast<float>(c.b), p[3] = static_cast<float>(c.a);
    }
};
// a band's texels: draw(x metres along, t metres up, texel)
template <class F> void band(Canvas& c, const Band& b, F&& draw) {
    for (int y = 0; y < b.h; ++y)
        for (int x = 0; x < kSheetW; ++x) c.set(x, b.y + y, draw((x + 0.5) * b.wide / kSheetW, b.tall * (b.h - y - 0.5) / b.h, x, y));
}
// a cell's: draw(u, v from its left and its foot, 0..1)
template <class F> void cell(Canvas& c, const Cell& q, F&& draw) {
    for (int y = 0; y < q.h; ++y)
        for (int x = 0; x < q.w; ++x) c.set(q.x + x, q.y + y, draw((x + 0.5) / q.w, (q.h - y - 0.5) / q.h, x, y));
}

// ---- wire and iron ----
Dot link_dot(double x, double t, int px, int py) { // diamonds of 12.5 cm, a tube along the top, a post every two metres
    const double u = frac((x + t) / 0.125), w = frac((x - t) / 0.125), soft = 0.05, half = 0.05;
    const double wire = (std::max)(bar(u, 0.5, half, soft), bar(w, 0.5, half, soft));
    const double p = std::fabs(frac(x / 2.0 + 0.5) - 0.5) * 2.0;
    const double tube = (std::max)({bar(t, 1.965, 0.026, 0.01), bar(p, 0, 0.032, 0.008), bar(t, 0.05, 0.010, 0.008)});
    const double g = (grain(px, py, 3) - 0.5) * 14;
    const double round = p < 0.034 ? 26 * (1 - p / 0.034) - 14 : t > 1.93 ? 26 * (1 - std::fabs(t - 1.965) / 0.03) - 14 : 0;
    Dot c = lit(tube > 0.5 ? Dot{146, 151, 152} : Dot{158, 163, 163}, g + round);
    c.a = (std::max)(wire, tube);
    return c;
}
Dot town_dot(double x, double t, int px, int py) { // painted steel: square bars between two rails, a post with a cap every two metres
    const double q = frac(x / 0.125) * 0.125, p = std::fabs(frac(x / 2.0 + 0.5) - 0.5) * 2.0;
    const double bars = t > 0.12 && t < 0.98 ? bar(q, 0.0625, 0.013, 0.006) : 0.0;
    const double rails = (std::max)({bar(t, 0.17, 0.022, 0.01), bar(t, 0.95, 0.025, 0.01), bar(t, 0.80, 0.012, 0.01)});
    const double post = (std::max)(bar(p, 0, 0.036, 0.006), t > 1.03 ? bar(p, 0, 0.048, 0.006) : 0.0);
    Dot c = lit(Dot{216, 219, 216}, (grain(px, py, 4) - 0.5) * 8 - (t < 0.3 ? (0.3 - t) * 130 : 0) + (p < 0.036 ? -10 - 20 * p / 0.036 : q > 0.066 ? -26 : 0));
    c.a = (std::max)({bars, rails, post});
    return c;
}
Dot iron_dot(double x, double t, int px, int py) { // bars with a point, two rails, a post every two metres; dark green
    const double q = frac(x / 0.125) * 0.125 - 0.0625, tip = t > 1.78 ? 0.022 * (1.9 - t) / 0.12 : 0.011;
    double a = t < 1.9 ? bar(q, 0, tip, 0.006) : 0.0;
    a = (std::max)({a, bar(t, 0.16, 0.022, 0.016), bar(t, 1.64, 0.022, 0.016)});
    const double p = std::fabs(frac(x / 2.0 + 0.5) - 0.5) * 2.0;
    a = (std::max)(a, t < 1.84 ? bar(p, 0, 0.036, 0.006) : 0.0);
    Dot c = lit(Dot{42, 52, 47}, (grain(px, py, 5) - 0.5) * 12 + (q < 0 ? 10 : -4));
    c.a = a;
    return c;
}

// ---- leaves ----
struct Leafy {
    Dot dark, light;
    double len, wide; // a leaf's, texels
};
// one leaf with its rib, turned; wrap: inside its cell it goes on at the other side
void leaf(Canvas& c, const Cell& q, double cx, double cy, double turn, double l, double w, Dot col, bool wrap) {
    const double ca = std::cos(turn), sa = std::sin(turn);
    const int r = static_cast<int>(std::ceil(l)) + 1;
    for (int y = whole(cy) - r; y <= whole(cy) + r; ++y)
        for (int x = whole(cx) - r; x <= whole(cx) + r; ++x) {
            const double dx = x + 0.5 - cx, dy = y + 0.5 - cy, u = (dx * ca + dy * sa) / l, v = (dy * ca - dx * sa) / w;
            if (u * u >= 1 || std::fabs(v) >= 1 - u * u) continue;
            int px = x, py = y;
            if (wrap) px = ((x % q.w) + q.w) % q.w, py = ((y % q.h) + q.h) % q.h;
            else if (x < 0 || y < 0 || x >= q.w || y >= q.h) continue;
            Dot o = lit(col, (v < 0 ? 12 : -9) + (std::fabs(v) < 0.16 ? 9 : 0) - 10 * u * u);
            o.a = 1;
            c.set(q.x + px, q.y + py, o);
        }
}
void bush_cell(Canvas& c, const Cell& q, int kind) {
    static const Leafy kLook[4] = {{{30, 48, 26}, {84, 114, 52}, 8, 3.2}, {{46, 66, 30}, {124, 146, 70}, 9, 2.6}, {{34, 54, 30}, {92, 122, 60}, 7, 3.0}, {{92, 84, 44}, {170, 156, 92}, 30, 1.3}};
    const Leafy& k = kLook[kind];
    const auto s = 100u + static_cast<unsigned>(kind) * 7u;
    for (int y = 0; y < q.h; ++y)
        for (int x = 0; x < q.w; ++x) c.set(q.x + x, q.y + y, {k.dark.r * 1.2, k.dark.g * 1.2, k.dark.b * 1.2, 0}); // (what the smaller pictures mix in at the leaves' edges)
    if (kind == 3) { // tall grass, dry
        for (int i = 0; i < 520; ++i) {
            const double x = q.w * grain(i, 0, s), lean = (grain(i, 1, s) - 0.5) * 0.9, high = q.h * (0.35 + 0.6 * grain(i, 2, s)) * (1 - 0.5 * std::pow(std::fabs(x / q.w * 2 - 1), 3.0));
            const Dot col = blend(k.dark, k.light, 0.2 + 0.8 * grain(i, 3, s));
            for (double t = 0; t < 1; t += 0.5 / high) {
                const double px = x + lean * high * t * t * 0.6, w = 1.5 * (1 - t * 0.8);
                for (double o = -w; o <= w; o += 0.6)
                    if (const int xx = whole(px + o), yy = q.h - 1 - whole(high * t); xx >= 0 && xx < q.w && yy >= 0) c.set(q.x + xx, q.y + yy, lit(col, 24 * t - 10 + (o < 0 ? 6 : -6)));
            }
        }
        return;
    }
    // its outline: lumps that stand on the ground, the middle ones highest
    struct Lump {
        double x, y, r;
    };
    std::vector<Lump> lumps;
    for (int i = 0; i < 9; ++i) {
        const double u = (i + 0.5 + 0.5 * (grain(i, 7, s) - 0.5)) / 9.0, mid = 1 - std::pow(std::fabs(u * 2 - 1), 2.2), r = q.h * (0.20 + 0.10 * grain(i, 8, s));
        lumps.push_back({r * 0.8 + u * (q.w - r * 1.6), q.h * (0.30 + (0.42 + 0.16 * grain(i, 9, s)) * mid) - r * 0.35, r});
        lumps.push_back({lumps.back().x, lumps.back().y * 0.45, r * 1.05});
    }
    for (int i = 0; i < 26; ++i) { // stems
        const double x = q.w * (0.12 + 0.76 * grain(i, 20, s)), lean = (grain(i, 21, s) - 0.5) * 0.6, high = q.h * (0.25 + 0.4 * grain(i, 22, s));
        for (double t = 0; t < 1; t += 0.6 / high)
            for (int o = 0; o < 2; ++o)
                if (const int xx = whole(x + lean * high * t) + o, yy = q.h - 1 - whole(high * t); xx >= 0 && xx < q.w && yy >= 0) c.set(q.x + xx, q.y + yy, {58, 48, 34, 1});
    }
    const int n = 2300;
    for (int i = 0; i < n; ++i) { // from the back to the front, the dark ones first
        const auto& o = lumps[static_cast<std::size_t>(grain(i, 30, s) * 0.9999 * static_cast<double>(lumps.size()))];
        const double a = grain(i, 31, s) * 6.2832, r = o.r * std::sqrt(grain(i, 32, s)) * 1.04, x = o.x + std::cos(a) * r, up = o.y + std::sin(a) * r;
        if (up < 1) continue;
        const double front = static_cast<double>(i) / n, sun = 0.5 + 0.5 * std::sin(a), t = (std::clamp)(0.10 + 0.50 * front + 0.34 * sun * (r / o.r) + 0.22 * (grain(i, 33, s) - 0.5) - 0.18 * (1 - up / q.h), 0.0, 1.0);
        leaf(c, q, x, q.h - up, grain(i, 34, s) * 6.2832, k.len * (0.75 + 0.5 * grain(i, 35, s)), k.wide * (0.8 + 0.4 * grain(i, 36, s)), blend(k.dark, k.light, t), false);
    }
    if (kind == 2) // in flower
        for (int i = 0; i < 230; ++i) {
            const auto& o = lumps[static_cast<std::size_t>(grain(i, 40, s) * 0.9999 * static_cast<double>(lumps.size()))];
            const double a = grain(i, 41, s) * 6.2832, r = o.r * std::sqrt(grain(i, 42, s)) * 0.96, up = o.y + std::sin(a) * r;
            if (up < q.h * 0.15) continue;
            const Dot col = blend(Dot{196, 78, 120}, Dot{232, 150, 176}, grain(i, 43, s));
            for (int p = 0; p < 4; ++p) leaf(c, q, o.x + std::cos(a) * r + 2.4 * std::cos(p * 1.57), q.h - up + 2.4 * std::sin(p * 1.57), p * 1.57, 3.4, 2.6, col, false);
        }
}
void canopy(Canvas& c, const Cell& q) { // the same leaves seen from outside a thicket: nothing behind them shows
    const unsigned s = 160;
    for (int y = 0; y < q.h; ++y)
        for (int x = 0; x < q.w; ++x) c.set(q.x + x, q.y + y, lit(Dot{27, 41, 22}, (grain(x, y, s) - 0.5) * 10));
    const int n = 9000;
    for (int i = 0; i < n; ++i) {
        const double x = q.w * grain(i, 1, s), y = q.h * grain(i, 2, s), lump = rough(x / 64, y / 64, q.w / 64, q.h / 64, 170), front = static_cast<double>(i) / n;
        const double t = (std::clamp)(-0.10 + 0.55 * front + (lump - 0.5) * 1.5 + 0.26 * (grain(i, 3, s) - 0.5) + 0.12, 0.0, 1.0);
        if (lump < 0.40 && front > 0.55) continue; // (the hollows stay dark)
        leaf(c, q, x, y, grain(i, 4, s) * 6.2832, 5.4 + 3 * grain(i, 5, s), 2.4 + 1.2 * grain(i, 6, s), blend(Dot{38, 58, 30}, grain(i, 7, s) < 0.85 ? Dot{100, 128, 58} : Dot{134, 146, 76}, t), true);
    }
}

// ---- stone, concrete, render ----
// Broken faces px by py to the picture, each lit as it happens to lie; `joint`: how near its edge is
double shards(double x, double y, int px, int py, unsigned s, double& joint) {
    const int cx = whole(x), cy = whole(y);
    double d1 = 1e9, d2 = 1e9, lit_ = 0;
    for (int j = cy - 1; j <= cy + 1; ++j)
        for (int i = cx - 1; i <= cx + 1; ++i) {
            const int a = ((i % px) + px) % px, b = ((j % py) + py) % py;
            const double dx = x - (i + 0.1 + 0.8 * grain(a, b, s)), dy = y - (j + 0.1 + 0.8 * grain(a, b, s + 1)), d = std::hypot(dx, dy);
            if (d < d1) d2 = d1, d1 = d, lit_ = (grain(a, b, s + 2) - 0.45) + 0.9 * (dx * (grain(a, b, s + 3) - 0.5) + dy * (0.3 + grain(a, b, s + 4) * 0.7));
            else if (d < d2) d2 = d;
        }
    joint = d2 - d1;
    return lit_;
}
Dot rock_dot(double u, double v, int px, int py) { // (4 x 2 m, it repeats)
    const double x = u * 4, y = v * 2, wx = (rough(x * 1.5, y * 1.5, 6, 3, 201) - 0.5) * 0.5, wy = (rough(x * 1.5, y * 1.5, 6, 3, 206) - 0.5) * 0.4;
    double j1 = 0, j2 = 0;
    const double a = shards((x + wx) * 1.25, (y + wy) * 2.0, 5, 4, 210, j1), b = shards((x + wx * 0.7) * 4.0, (y + wy * 0.7) * 6.0, 16, 12, 220, j2);
    double by = a * 46 + b * 26 + (rough(x * 3, y * 3, 12, 6, 230) - 0.5) * 40 + (grain(px, py, 6) - 0.5) * 14;
    by -= 46 * (std::clamp)(1 - j1 / 0.07, 0.0, 1.0) + 20 * (std::clamp)(1 - j2 / 0.10, 0.0, 1.0);
    const Dot c = lit(blend(Dot{108, 102, 92}, Dot{146, 136, 118}, rough(x, y, 4, 2, 235)), by);
    return blend(c, Dot{84, 92, 58}, (std::clamp)((rough(x * 1.5, y * 1.5, 6, 3, 240) - 0.60) * 3.0, 0.0, 0.5)); // (moss)
}
Dot stone_dot(double x, double t, int px, int py) { // rough blocks in courses of a quarter of a metre; two metres of it repeat upwards too
    const double wob = (cloud(x * 6, t * 6, 48, 12, 241) - 0.5) * 0.035, row = frac((t + wob) / 2.0) * 8, up = frac(row);
    const int r = whole(row) % 8;
    constexpr int kMany = 18; // stones a course
    const auto edge = [&](int i) { return (i + 0.62 * (grain(((i % kMany) + kMany) % kMany, r, 242) - 0.5) + (r % 2) * 0.5) * 8.0 / kMany; };
    const double at = x + (cloud(x * 5, t * 7, 40, 14, 243) - 0.5) * 0.03;
    int i = whole(at * kMany / 8.0 - (r % 2) * 0.5);
    while (edge(i) > at) --i;
    while (edge(i + 1) <= at) ++i;
    const double joint = (std::min)({at - edge(i), edge(i + 1) - at, up * 0.25, (1 - up) * 0.25}), g = (grain(px, py, 7) - 0.5) * 14;
    const int id = ((i % kMany) + kMany) % kMany;
    if (joint < 0.012) return lit(Dot{118, 112, 101}, g - 14);
    const double k = grain(id, r, 244);
    const Dot base = k < 0.6 ? blend(Dot{126, 121, 111}, Dot{152, 146, 133}, k / 0.6) : k < 0.85 ? blend(Dot{138, 124, 103}, Dot{160, 146, 122}, (k - 0.6) * 4) : Dot{108, 108, 106};
    const double light = (joint < 0.035 ? (up > 0.5 ? 16 : -20) * (1 - (joint - 0.012) / 0.023) : 0) + (rough(x * 4, t * 4, 32, 8, 245) - 0.5) * 48;
    const double moss = (std::clamp)((rough(x * 1.0, t * 1.0, 8, 2, 249) - 0.60) * 3.0, 0.0, 0.35);
    return blend(lit(base, light + g), Dot{84, 92, 60}, moss);
}
Dot concrete_dot(double x, double t, int px, int py) { // cast: a joint every two metres, a drain in each, what runs down it
    const double g = (grain(px, py, 8) - 0.5) * 9, soft = rough(x * 1.0, t * 1.0, 8, 2, 251) - 0.5, p = frac(x / 2.0) * 2.0;
    double by = soft * 34 + g + (std::fabs(frac(t) - 0.5) > 0.492 ? -12 : 0) + (p < 0.018 ? -52 : p < 0.032 ? 12 : 0);
    const double board = frac(t / 0.25);
    by += (grain(whole(x / 2.0) * 8 + whole(t / 0.25), 3, 252) - 0.5) * 7 + (board < 0.05 ? -7 : 0); // (the boards it was cast in)
    for (const double hx : {0.5, 1.5})
        for (const double ht : {0.62, 1.38})
            if (const double d = std::hypot(p - hx, t - ht); d < 0.026) by -= 34 * (1 - d / 0.03);
    const double streak = cloud(x * 14, t * 0.8, 112, 2, 253);
    by -= (std::max)(0.0, streak - 0.56) * 78 * (0.35 + 0.65 * t / 2.0);
    Dot c = lit(Dot{158, 154, 145}, by);
    if (const double d = std::hypot(p - 1.0, t - 0.42); d < 0.045) c = Dot{44, 42, 38};
    else if (t < 0.42 && std::fabs(p - 1.0 + 0.02 * std::sin(t * 30)) < 0.05 + 0.10 * (0.42 - t)) c = blend(c, Dot{88, 82, 66}, 0.45);
    if (t < 0.35) c = blend(c, Dot{96, 98, 76}, (0.35 - t) * 1.5 * (0.5 + soft + 0.4));
    return c;
}
Dot render_dot(int k, double u, double v, int px, int py) { // (4 x 2.4 m, it repeats along)
    static const Dot kOf[4] = {{214, 199, 166}, {212, 209, 200}, {190, 146, 94}, {150, 172, 170}};
    const double x = u * 4, t = v * 2.4, g = (grain(px, py, 9) - 0.5) * 8, soft = rough(x, t, 4, 2, 261u + static_cast<unsigned>(k) * 5u) - 0.5;
    Dot c = lit(kOf[k], soft * 30 + g);
    const double streak = cloud(x * 12, t * 0.6, 48, 2, 270u + static_cast<unsigned>(k)); // (rain, from its top down)
    c = blend(c, Dot{112, 106, 94}, (std::clamp)((streak - 0.58) * 1.6, 0.0, 0.5) * (std::max)(0.0, t - 0.9) / 1.5);
    const double wet = 0.55 + 0.5 * (cloud(x * 3, 0.5, 12, 1, 280u + static_cast<unsigned>(k)) - 0.5); // (splashed from below)
    if (t < wet) c = blend(c, Dot{126, 104, 80}, 0.62 * (1 - t / wet));
    if (const double q = rough(x * 1.5 + 1, t * 1.5, 6, 3, 285u + static_cast<unsigned>(k)); q > 0.72) c = blend(c, Dot{158, 150, 138}, 0.75); // (where it has come off)
    return c;
}
Dot block_dot(double u, double v, int px, int py) { // hollow concrete blocks, 40 x 20 cm
    const double x = u * 4, t = v * 2.4, row = t / 0.2, col = x / 0.4 + (whole(row) % 2 ? 0.5 : 0.0), a = frac(col) * 0.4, b = frac(row) * 0.2;
    const double g = (grain(px, py, 10) - 0.5) * 16, k = grain(whole(col) % 10, whole(row), 291);
    if (a < 0.012 || b < 0.016) return lit(Dot{154, 150, 142}, g + (cloud(x * 9, t * 9, 36, 22, 292) - 0.5) * 26);
    Dot c = lit(blend(Dot{122, 121, 117}, Dot{148, 146, 140}, k), g + (rough(x * 2, t * 2, 8, 5, 293) - 0.5) * 30);
    return t < 0.4 ? blend(c, Dot{122, 100, 78}, 0.5 * (1 - t / 0.4)) : c;
}
Dot brick_dot(double u, double v, int px, int py) { // hollow bricks laid bare, their mortar pushed out
    const double x = u * 4, t = v * 2.4, row = t / 0.12, col = x / 0.25 + (whole(row) % 2 ? 0.5 : 0.0), a = frac(col) * 0.25, b = frac(row) * 0.12;
    const double g = (grain(px, py, 11) - 0.5) * 16, k = grain(whole(col) % 16, whole(row), 295);
    if (a < 0.012 || b < 0.018) return lit(Dot{166, 156, 142}, g + (cloud(x * 9, t * 9, 36, 22, 296) - 0.5) * 34);
    const Dot c = lit(blend(Dot{158, 86, 58}, Dot{186, 112, 78}, k), g + (rough(x * 2, t * 2, 8, 5, 297) - 0.5) * 22 + (frac(b / 0.026) < 0.25 ? -9 : 0));
    return t < 0.4 ? blend(c, Dot{118, 88, 68}, 0.5 * (1 - t / 0.4)) : c;
}
Dot board_dot(double u, double v, int, int py) { // upright boards nobody has painted for years (only as wide as a texel is, its rows are 7 cm)
    const double x = u * 4, n = x / 0.125, a = frac(n) * 0.125, k = grain(whole(n) % 32, 5, 401);
    double by = (k - 0.5) * 30 + (cloud(x * 60, v * 3, 240, 3, 403) - 0.5) * 26 + (grain(whole(x * 128), py, 18) - 0.5) * 10;
    if (a < 0.010) by -= 62;
    else if (a < 0.022) by += 9;
    if (v < 0.12) by -= 26 * (1 - v / 0.12); // (wet at its foot)
    return lit(blend(Dot{134, 112, 86}, Dot{140, 134, 124}, grain(whole(n) % 32, 7, 402)), by);
}
Dot gate_dot(int k, double u, double v, int px, int py) { // two leaves of steel sheet, 3 x 2.2 m
    static const Dot kOf[4] = {{52, 54, 58}, {44, 84, 66}, {112, 54, 42}, {116, 134, 146}};
    const double a = frac(u * 2) * 1.5, t = v * 2.2, rim = (std::min)({a, 1.5 - a, t, 2.2 - t}), g = (grain(px, py, 12) - 0.5) * 8;
    double by = g + (rough(u * 6, v * 4, 6, 4, 301u + static_cast<unsigned>(k)) - 0.5) * 18 + 8 * v;
    if (rim < 0.012) by -= 40;
    else if (rim < 0.055) by += 14;
    else if (rim < 0.068 || std::fabs(t - 1.1) < 0.008) by -= 26;
    else if (std::fabs(t - 1.1) < 0.045) by += 12;
    else {
        const double r = frac(a / 0.14); // folded sheet
        by += r < 0.12 ? -18 : r < 0.24 ? 12 : 0;
    }
    if (u > 0.52 && u < 0.545 && t > 0.98 && t < 1.18) return lit(Dot{150, 148, 140}, g); // its lock
    Dot c = lit(kOf[k], by);
    const double rust = (std::clamp)((rough(u * 8, v * 6, 8, 6, 311u + static_cast<unsigned>(k)) - 0.60) * 3.4, 0.0, 0.6) * (t < 0.3 ? 1.0 : 0.45);
    return blend(c, Dot{124, 76, 46}, rust);
}
Dot lawn_dot(double x, double t, int px, int py) {
    const double blade = cloud(x * 44, t * 20, 352, 40, 321) - 0.5, tuft = rough(x * 2, t * 2, 16, 4, 322) - 0.5, dry = rough(x * 0.75, t, 6, 2, 327);
    Dot c = blend(Dot{88, 112, 50}, Dot{136, 148, 76}, (std::clamp)(0.5 + tuft * 1.6, 0.0, 1.0));
    c = blend(c, Dot{160, 150, 92}, (std::clamp)((dry - 0.58) * 2.6, 0.0, 0.5));
    return lit(c, blade * 40 + (grain(px, py, 13) - 0.5) * 24);
}
Dot beam_dot(double, double t, int x, int y) { // a crash barrier's two waves
    const double w = std::cos(t / 0.32 * 12.566), g = (grain(x, y, 14) - 0.5) * 8;
    return lit(Dot{158, 163, 166}, w * 26 + g + (t < 0.02 || t > 0.30 ? -20 : 0) + (x % 256 < 5 && std::fabs(t - 0.16) < 0.03 ? -60 : 0) + (x % 512 < 2 ? -24 : 0));
}
Dot cap_dot(double x, double t, int px, int py) {
    return lit(Dot{176, 172, 163}, (grain(px, py, 15) - 0.5) * 14 + (rough(x * 2, t * 4, 16, 1, 331) - 0.5) * 34 + (frac(x) < 0.01 ? -46 : 0) + (t < 0.03 ? -26 : 0));
}
Dot step_dot(double x, double t, int px, int py) { // a riser of 17 cm, over it the tread from its nose to its back
    const double g = (grain(px, py, 16) - 0.5) * 16, soft = (rough(x * 2, t * 2, 16, 1, 341) - 0.5) * 30;
    if (t < 0.17) return lit(Dot{134, 130, 122}, g + soft - (t > 0.145 ? 30 : 0) + (t < 0.03 ? -16 : 0));
    const double q = t - 0.17;
    return lit(Dot{172, 168, 158}, g + soft + (q < 0.035 ? 16 : q < 0.045 ? -26 : 0) - (q > 0.27 ? 26 * (q - 0.27) / 0.06 : 0));
}

std::uint16_t to565(double r, double g, double b) {
    const auto q = [](double v, int n) { return static_cast<int>((std::clamp)(v, 0.0, 255.0) * n / 255.0 + 0.5); };
    return static_cast<std::uint16_t>(q(r, 31) << 11 | q(g, 63) << 5 | q(b, 31));
}
// DXT5 with its mipmaps. What has holes is as thick to the eye in each of them as in the first (or a fence would be gone
// thirty metres off), and what is under a hole gives nothing of its colour.
bool save(const fs::path& p, std::vector<float> f) {
    int w = kSheetW, h = kSheetH, levels = 1;
    while ((w | h) >> levels) ++levels;
    std::uint32_t hd[32]{};
    hd[0] = 0x20534444, hd[1] = 124, hd[2] = 0xA1007;
    hd[3] = static_cast<std::uint32_t>(h), hd[4] = static_cast<std::uint32_t>(w);
    hd[5] = static_cast<std::uint32_t>(w / 4 * (h / 4) * 16), hd[7] = static_cast<std::uint32_t>(levels);
    hd[19] = 32, hd[20] = 4, hd[21] = 0x35545844; // "DXT5"
    hd[27] = 0x401008;
    std::vector<std::uint8_t> out;
    out.reserve(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4 / 3 + 1024);
    struct Holes {
        int x, y, w, h;
        double seen = 0;
    };
    std::vector<Holes> holes{{0, kBands[bLink].y, kSheetW, kBands[bLink].h}, {0, kBands[bTown].y, kSheetW, kBands[bTown].h}, {0, kBands[bIron].y, kSheetW, kBands[bIron].h}};
    for (const Cell& q : kLeaves) holes.push_back({q.x, q.y, q.w, q.h});
    const auto px = [&](int x, int y) { return &f[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4]; };
    for (int level = 0;; ++level) {
        for (Holes& q : holes) {
            const int x0 = q.x >> level, x1 = (q.x + q.w) >> level, y0 = q.y >> level, y1 = (q.y + q.h) >> level;
            if (x1 - x0 < 2 || y1 - y0 < 2) continue;
            const auto share = [&](double by) {
                int n = 0;
                for (int y = y0; y < y1; ++y)
                    for (int x = x0; x < x1; ++x) n += px(x, y)[3] * by >= 0.5;
                return static_cast<double>(n) / ((x1 - x0) * (y1 - y0));
            };
            if (level == 0) {
                q.seen = share(1);
                continue;
            }
            double lo = 1, hi = 8;
            for (int t = 0; t < 9; ++t) {
                const double m = (lo + hi) * 0.5;
                (share(m) < q.seen ? lo : hi) = m;
            }
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x) px(x, y)[3] = (std::min)(1.f, px(x, y)[3] * static_cast<float>(hi));
        }
        const int bw = (std::max)(1, w / 4), bh = (std::max)(1, h / 4);
        for (int by = 0; by < bh; ++by)
            for (int bx = 0; bx < bw; ++bx) {
                std::uint64_t alpha = 0;
                std::uint32_t pick = 0;
                double lo[3] = {255, 255, 255}, hi[3] = {0, 0, 0};
                const float* t[16];
                for (int i = 0; i < 16; ++i) {
                    t[i] = px((std::min)(bx * 4 + i % 4, w - 1), (std::min)(by * 4 + i / 4, h - 1));
                    for (int c = 0; c < 3; ++c) lo[c] = (std::min)(lo[c], static_cast<double>(t[i][c])), hi[c] = (std::max)(hi[c], static_cast<double>(t[i][c]));
                }
                for (int c = 0; c < 3; ++c) lo[c] = (std::clamp)(lo[c], 0.0, 255.0), hi[c] = (std::clamp)(hi[c], 0.0, 255.0);
                std::uint16_t c0 = to565(hi[0], hi[1], hi[2]), c1 = to565(lo[0], lo[1], lo[2]);
                if (c0 < c1) std::swap(c0, c1);
                const double span = (std::max)(1.0, hi[0] + hi[1] + hi[2] - lo[0] - lo[1] - lo[2]);
                for (int i = 0; i < 16; ++i) {
                    const int s = static_cast<int>((1 - (std::clamp)(static_cast<double>(t[i][3]), 0.0, 1.0)) * 7 + 0.5); // (255 down to 0 in seven steps)
                    alpha |= static_cast<std::uint64_t>(s == 0 ? 0 : s == 7 ? 1 : s + 1) << (3 * i);
                    const int q = static_cast<int>((hi[0] + hi[1] + hi[2] - t[i][0] - t[i][1] - t[i][2]) / span * 3 + 0.5); // 0 light .. 3 dark
                    pick |= (q <= 0 ? 0u : q >= 3 ? 1u : static_cast<std::uint32_t>(q) + 1u) << (2 * i);
                }
                out.push_back(255), out.push_back(0);
                for (int i = 0; i < 6; ++i) out.push_back(static_cast<std::uint8_t>(alpha >> (8 * i) & 255));
                out.push_back(static_cast<std::uint8_t>(c0 & 255)), out.push_back(static_cast<std::uint8_t>(c0 >> 8));
                out.push_back(static_cast<std::uint8_t>(c1 & 255)), out.push_back(static_cast<std::uint8_t>(c1 >> 8));
                for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::uint8_t>(pick >> (8 * i) & 255));
            }
        if (w == 1 && h == 1) break;
        const int nw = (std::max)(1, w / 2), nh = (std::max)(1, h / 2);
        std::vector<float> g(static_cast<std::size_t>(nw) * static_cast<std::size_t>(nh) * 4);
        for (int y = 0; y < nh; ++y)
            for (int x = 0; x < nw; ++x) {
                float sum[4]{}, by = 0;
                for (int i = 0; i < 4; ++i) {
                    const float* q = px((std::min)(2 * x + i % 2, w - 1), (std::min)(2 * y + i / 2, h - 1));
                    const float a = q[3] + 0.02f;
                    for (int c = 0; c < 3; ++c) sum[c] += q[c] * a;
                    by += a, sum[3] += q[3] * 0.25f;
                }
                float* o = &g[(static_cast<std::size_t>(y) * static_cast<std::size_t>(nw) + static_cast<std::size_t>(x)) * 4];
                for (int c = 0; c < 3; ++c) o[c] = sum[c] / by;
                o[3] = sum[3];
            }
        f.swap(g), w = nw, h = nh;
    }
    std::ofstream o(p, std::ios::binary | std::ios::trunc);
    o.write(reinterpret_cast<const char*>(hd), sizeof(hd));
    o.write(reinterpret_cast<const char*>(out.data()), static_cast<std::streamsize>(out.size()));
    return static_cast<bool>(o);
}
} // namespace

bool write_sheet(const fs::path& dir) {
    static std::mutex one;
    std::lock_guard<std::mutex> lk(one);
    std::error_code ec;
    if (fs::exists(dir / kSheetTexture, ec)) return true;
    fs::create_directories(dir, ec);
    Canvas c;
    band(c, kBands[bLink], link_dot);
    if (const auto own = own_rail(dir); own.w > 0) { // (the user's picture: 2 m along, as high as the railing)
        for (const BandId id : {bTown, bIron})
            band(c, kBands[id], [&](double x, double t, int, int) {
                const double step_x = kBands[id].wide / kSheetW / 2.0, step_y = 1.0 / kBands[id].h;
                double s[4]{}, seen = 0;
                for (int j = 0; j < 4; ++j)
                    for (int i = 0; i < 4; ++i) {
                        const double u = frac(x / 2.0 + (i - 1.5) / 4 * step_x), v = (std::clamp)(1 - t / kBands[id].tall + (j - 1.5) / 4 * step_y, 0.0, 0.9999);
                        const auto* q = &own.bgra[(static_cast<std::size_t>(v * own.h) * own.w + static_cast<std::size_t>(u * own.w)) * 4];
                        const double a = q[3] / 255.0 + 0.004;
                        for (int k = 0; k < 3; ++k) s[k] += q[2 - k] * a;
                        seen += a, s[3] += q[3] / 255.0;
                    }
                return Dot{s[0] / seen, s[1] / seen, s[2] / seen, s[3] / 16};
            });
    } else {
        band(c, kBands[bTown], town_dot);
        band(c, kBands[bIron], iron_dot);
    }
    for (int k = 0; k < 4; ++k) bush_cell(c, kLeaves[k], k);
    canopy(c, kCanopy);
    cell(c, kRock, rock_dot);
    band(c, kBands[bStone], stone_dot);
    band(c, kBands[bConcrete], concrete_dot);
    for (int k = 0; k < 4; ++k) cell(c, kRender[k], [k](double u, double v, int x, int y) { return render_dot(k, u, v, x, y); });
    cell(c, kBlock[0], block_dot);
    cell(c, kBlock[1], brick_dot);
    for (int k = 0; k < 4; ++k) cell(c, kGates[k], [k](double u, double v, int x, int y) { return gate_dot(k, u, v, x, y); });
    cell(c, kBoards, board_dot);
    band(c, kBands[bLawn], lawn_dot);
    band(c, kBands[bBeam], beam_dot);
    band(c, kBands[bCap], cap_dot);
    band(c, kBands[bStep], step_dot);
    static const Dot kPlainOf[kPlains] = {{150, 154, 156}, {44, 46, 48}, {214, 214, 208}, {168, 164, 154}, {44, 64, 54}, {168, 46, 38}, {206, 168, 48}, {104, 76, 52}, {52, 62, 72}};
    for (int k = 0; k < kPlains; ++k) cell(c, plain_cell(k), [k](double, double v, int x, int y) { return lit(kPlainOf[k], (grain(x, y, 17) - 0.5) * 8 + (v - 0.5) * 10); });
    const fs::path part_file = dir / (std::string(kSheetTexture) + ".part"); // (whole or not at all)
    if (!save(part_file, std::move(c.f))) return fs::remove(part_file, ec), false;
    fs::rename(part_file, dir / kSheetTexture, ec);
    return !ec;
}

} // namespace omsi::routegen::edges
