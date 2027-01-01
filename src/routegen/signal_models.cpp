#include "routegen/signal_models.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <fstream>
#include <mutex>
#include <sstream>

#include "editor/junction_posts.hpp"

namespace omsi::routegen {

namespace fs = std::filesystem;

namespace {
constexpr double kPi = 3.14159265358979;
constexpr const char* kSheet = "f4_luces.dds";
constexpr int kCell = 64, kWide = 512, kTall = 256, kDigit = 24;
constexpr double kPostR = 0.057, kFootDeep = 0.5;
using P3 = std::array<double, 3>;

// ---- the picture ----
enum Colour : int { c_post, c_box, c_rim, c_post_old, c_box_old, c_steel, c_board, c_button, c_dim_red, c_dim_yellow, c_dim_green, c_red, c_yellow, c_green, c_panel, c_face };
enum Figure : int { f_red, f_green, f_hand, f_white }; // (lit; + 4 the same out)

double bar(double x, double y, double ax, double ay, double bx, double by, double r) { // how far outside a thick line (px)
    const double dx = bx - ax, dy = by - ay, l = dx * dx + dy * dy, t = l > 0 ? (std::clamp)(((x - ax) * dx + (y - ay) * dy) / l, 0.0, 1.0) : 0;
    return std::hypot(x - ax - dx * t, y - ay - dy * t) - r;
}
double figure(int f, double x, double y) { // in a cell of 64: < 0 on it
    const auto b = [&](double ax, double ay, double bx, double by, double r) { return bar(x, y, ax, ay, bx, by, r); };
    double d = 1e9;
    const auto add = [&](double v) { d = (std::min)(d, v); };
    if (f == f_red) { // standing, arms at his sides
        add(b(32, 11, 32, 11, 6)), add(b(32, 24, 32, 36, 6.5)), add(b(24.5, 23, 24, 38, 2.6)), add(b(39.5, 23, 40, 38, 2.6)), add(b(29, 36, 28.5, 57, 3.3)), add(b(35, 36, 35.5, 57, 3.3));
    } else if (f == f_hand) { // a palm held up
        add(b(33, 41, 33, 47, 11)), add(b(24.5, 38, 22.5, 16, 2.9)), add(b(31, 36, 30, 10, 2.9)), add(b(37.5, 36, 38, 12, 2.9)), add(b(43, 40, 45, 19, 2.7)), add(b(22, 46, 12, 32, 3));
    } else { // walking
        add(b(33, 11, 33, 11, 6)), add(b(33, 23, 31, 36, 5.6)), add(b(34, 21, 43, 32, 2.6)), add(b(43, 32, 47, 30, 2.3)), add(b(31, 22, 22, 31, 2.6)), add(b(22, 31, 19, 38, 2.3));
        add(b(32, 36, 41, 46, 3.4)), add(b(41, 46, 43, 57, 2.9)), add(b(30, 36, 26, 47, 3.4)), add(b(26, 47, 17, 56, 2.9));
    }
    return d;
}
double digit_at(int n, double x, double y) { // in 24 x 64
    static constexpr int on[10] = {0x77, 0x24, 0x5D, 0x6D, 0x2E, 0x6B, 0x7B, 0x25, 0x7F, 0x6F}; // top, left up, right up, middle, left down, right down, bottom
    static constexpr double seg[7][4] = {{7, 9, 17, 9}, {5, 12, 5, 29}, {19, 12, 19, 29}, {7, 32, 17, 32}, {5, 35, 5, 52}, {19, 35, 19, 52}, {7, 55, 17, 55}};
    double d = 1e9;
    for (int k = 0; k < 7; ++k)
        if (on[n] >> k & 1) d = (std::min)(d, bar(x, y, seg[k][0], seg[k][1], seg[k][2], seg[k][3], 2.6));
    return d;
}
} // namespace

Image signal_sheet(const SignalLook& l) {
    Image im;
    im.w = kWide, im.h = kTall, im.bgr.assign(static_cast<std::size_t>(kWide) * kTall * 3, 14);
    const auto put = [&](int x, int y, Rgb c, double a = 1) {
        auto* q = &im.bgr[(static_cast<std::size_t>(y) * kWide + static_cast<std::size_t>(x)) * 3];
        const float v[3] = {c.b, c.g, c.r};
        for (int k = 0; k < 3; ++k) q[k] = static_cast<std::uint8_t>((std::clamp)(q[k] * (1 - a) + v[k] * a + 0.5, 0.0, 255.0));
    };
    const Rgb flat[16] = {l.post, l.box, l.rim, l.old_post, l.old_box, {150, 154, 156}, l.board == SignalLook::white ? Rgb{224, 224, 220} : l.board == SignalLook::yellow_board ? Rgb{232, 178, 30} : Rgb{24, 25, 27}, {226, 178, 34},
                          {74, 16, 14}, {82, 58, 10}, {12, 56, 42}, {255, 44, 26}, {255, 178, 28}, {40, 255, 178}, {20, 21, 23}, {232, 232, 228}};
    for (int k = 0; k < 16; ++k)
        for (int y = 0; y < kCell; ++y)
            for (int x = 0; x < kCell; ++x) {
                Rgb c = flat[k];
                if (k >= c_dim_red && k <= c_green) { // a lens: bright in its middle, a fine grid of lights over it, darker at the rim
                    const double r = std::hypot(x - 31.5, y - 31.5) / 31.5, grid = 0.90 + 0.10 * std::cos(x * kPi / 2.5) * std::cos(y * kPi / 2.5);
                    const double v = (k >= c_red ? 1.04 - 0.22 * r * r : 1.25 - 0.55 * r) * grid, w = k >= c_red ? 70 * (std::max)(0.0, 1 - r * 1.5) : 0;
                    c = {static_cast<float>(c.r * v + w), static_cast<float>(c.g * v + w), static_cast<float>(c.b * v + w)};
                }
                put(k % 8 * kCell + x, k / 8 * kCell + y, c);
            }
    const Rgb figs[4] = {{255, 52, 30}, {52, 255, 170}, {255, 128, 24}, {250, 250, 240}};
    for (int k = 0; k < 8; ++k)
        for (int y = 0; y < kCell; ++y)
            for (int x = 0; x < kCell; ++x) {
                const double a = (std::clamp)(0.5 - figure(k % 4, x + 0.5, y + 0.5), 0.0, 1.0);
                const Rgb c = figs[k % 4];
                put(k * kCell + x, 2 * kCell + y, k < 4 ? c : Rgb{20 + c.r * 0.10f, 20 + c.g * 0.10f, 20 + c.b * 0.10f}, a);
            }
    for (int k = 0; k < 20; ++k)
        for (int y = 0; y < kCell; ++y)
            for (int x = 0; x < kDigit; ++x) put(k * kDigit + x, 3 * kCell + y, k < 10 ? Rgb{255, 140, 26} : Rgb{60, 255, 170}, (std::clamp)(0.5 - digit_at(k % 10, x + 0.5, y + 0.5), 0.0, 1.0));
    return im;
}

namespace {
struct Uv {
    double u0, v0, u1, v1;
};
Uv cell_uv(double x, double y, double w, double h) { return {(x + 0.7) / kWide, (y + 0.7) / kTall, (x + w - 0.7) / kWide, (y + h - 0.7) / kTall}; }
Uv colour_uv(int c) { return cell_uv(c % 8 * kCell, c / 8 * kCell, kCell, kCell); }
Uv figure_uv(int f) { return cell_uv(f * kCell, 2 * kCell, kCell, kCell); }
Uv digit_uv(int n, bool green) { return cell_uv((n + (green ? 10 : 0)) * kDigit, 3 * kCell, kDigit, kCell); }

struct Shape {
    o3d::WritableMesh m;
    explicit Shape(bool lit) {
        o3d::Material mt{};
        for (float& d : mt.fixed.diffuse) d = 1.f;
        if (lit) mt.fixed.emission[0] = mt.fixed.emission[1] = mt.fixed.emission[2] = 1.f;
        mt.fixed.power = 5.f, mt.texture = kSheet;
        m.materials.push_back(mt), m.z_up = true;
    }
    void face(const std::vector<P3>& p, const std::vector<std::array<double, 2>>& uv) { // anticlockwise as seen from outside
        P3 a{p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]}, b{p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2]};
        P3 n{a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
        const double l = (std::max)(1e-12, std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]));
        const auto at = static_cast<std::uint32_t>(m.vertices.size());
        for (std::size_t i = 0; i < p.size(); ++i) {
            o3d::Vertex v{};
            for (std::size_t k = 0; k < 3; ++k) v.position[k] = static_cast<float>(p[i][k]), v.normal[k] = static_cast<float>(n[k] / l);
            v.uv[0] = static_cast<float>(uv[i][0]), v.uv[1] = static_cast<float>(uv[i][1]);
            m.vertices.push_back(v);
        }
        for (std::uint32_t i = 1; i + 1 < p.size(); ++i) m.triangles.push_back({at, at + i, at + i + 1, 0});
    }
    void plain(const std::vector<P3>& p, int c) {
        const Uv q = colour_uv(c);
        face(p, std::vector<std::array<double, 2>>(p.size(), {(q.u0 + q.u1) / 2, (q.v0 + q.v1) / 2}));
    }
    void box(P3 a, P3 b, int c) {
        const P3 q[8] = {{a[0], a[1], a[2]}, {b[0], a[1], a[2]}, {b[0], b[1], a[2]}, {a[0], b[1], a[2]}, {a[0], a[1], b[2]}, {b[0], a[1], b[2]}, {b[0], b[1], b[2]}, {a[0], b[1], b[2]}};
        for (const auto& f : {std::array{0, 1, 5, 4}, std::array{2, 3, 7, 6}, std::array{1, 2, 6, 5}, std::array{3, 0, 4, 7}, std::array{4, 5, 6, 7}, std::array{3, 2, 1, 0}}) plain({q[f[0]], q[f[1]], q[f[2]], q[f[3]]}, c);
    }
    void rod(P3 a, P3 b, double r0, double r1, int c, int N = 8) {
        P3 d{b[0] - a[0], b[1] - a[1], b[2] - a[2]};
        const double l = std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
        for (auto& v : d) v /= l;
        const P3 up = std::fabs(d[2]) > 0.9 ? P3{1, 0, 0} : P3{0, 0, 1};
        P3 x{up[1] * d[2] - up[2] * d[1], up[2] * d[0] - up[0] * d[2], up[0] * d[1] - up[1] * d[0]};
        const double lx = std::sqrt(x[0] * x[0] + x[1] * x[1] + x[2] * x[2]);
        for (auto& v : x) v /= lx;
        const P3 y{d[1] * x[2] - d[2] * x[1], d[2] * x[0] - d[0] * x[2], d[0] * x[1] - d[1] * x[0]};
        const Uv q = colour_uv(c);
        const auto from = static_cast<std::uint32_t>(m.vertices.size());
        std::vector<P3> cap;
        for (int i = 0; i < N; ++i) { // (round: its normals from the middle)
            const double w = 2 * kPi * i / N;
            const P3 n{x[0] * std::cos(w) + y[0] * std::sin(w), x[1] * std::cos(w) + y[1] * std::sin(w), x[2] * std::cos(w) + y[2] * std::sin(w)};
            for (const auto& [o, r] : {std::pair{a, r0}, std::pair{b, r1}}) {
                o3d::Vertex v{};
                for (std::size_t k = 0; k < 3; ++k) v.position[k] = static_cast<float>(o[k] + n[k] * r), v.normal[k] = static_cast<float>(n[k]);
                v.uv[0] = static_cast<float>((q.u0 + q.u1) / 2), v.uv[1] = static_cast<float>((q.v0 + q.v1) / 2);
                m.vertices.push_back(v);
            }
            cap.push_back({b[0] + n[0] * r1, b[1] + n[1] * r1, b[2] + n[2] * r1});
        }
        for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(N); ++i) {
            const std::uint32_t p = from + i * 2, s = from + (i + 1) % static_cast<std::uint32_t>(N) * 2;
            m.triangles.push_back({p, s, s + 1, 0}), m.triangles.push_back({p, s + 1, p + 1, 0});
        }
        plain(cap, c);
    }
    // a picture that looks towards +y (whoever reads it has -x to his right)
    void front(double x, double z, double hw, double hh, double y, Uv q) {
        face({{x + hw, y, z - hh}, {x - hw, y, z - hh}, {x - hw, y, z + hh}, {x + hw, y, z + hh}}, {{q.u0, q.v1}, {q.u1, q.v1}, {q.u1, q.v0}, {q.u0, q.v0}});
    }
    void disc(double x, double z, double r, double y, Uv q, int N = 12) {
        std::vector<P3> p;
        std::vector<std::array<double, 2>> uv;
        for (int i = 0; i < N; ++i) {
            const double w = 2 * kPi * (i + 0.5) / N, c = std::cos(w), s = std::sin(w); // (anticlockwise for who looks at it)
            p.push_back({x - r * c, y, z + r * s});
            uv.push_back({(q.u0 + q.u1) / 2 + (q.u1 - q.u0) / 2 * 0.98 * c, (q.v0 + q.v1) / 2 - (q.v1 - q.v0) / 2 * 0.98 * s});
        }
        face(p, uv);
    }
    void visor(double x, double z, double r, double y, double l, int c) { // open below; seen from both sides
        constexpr int N = 8;
        const auto at = [&](int i, double yy) {
            const double w = (-25.0 + 230.0 * i / N) * kPi / 180;
            return P3{x - r * std::cos(w), yy - (yy > y ? 0.4 * l * (1 - (std::max)(0.0, std::sin(w))) : 0), z + r * std::sin(w)}; // (longest on top)
        };
        for (int i = 0; i < N; ++i) {
            const P3 a = at(i, y), b = at(i + 1, y), d = at(i + 1, y + l), e = at(i, y + l);
            plain({a, b, d, e}, c), plain({e, d, b, a}, c);
        }
    }
};

struct Lamp { // where a lens is
    int light; // 0 red, 1 yellow, 2 green
    double x, y, z, r;
};

// A head of three lenses, the back of its box at y, its middle at x, z.
void vehicle_head(Shape* s, std::vector<Lamp>& lamps, const SignalLook& l, double x, double y, double z, double r, bool lying, bool board, int box) {
    const double step = r * 2.65, hw = r * 1.5, hh = step + r * 1.5, deep = 0.10 + r * 0.4, front = y + deep;
    const double wx = lying ? hh : hw, wz = lying ? hw : hh;
    if (s) {
        if (board && l.board != SignalLook::no_board) {
            const double b = r * 1.35, e = 0.035;
            const int rim = l.board == SignalLook::edged ? c_rim : c_board;
            s->box({x - wx - b, y + 0.02, z - wz - b}, {x + wx + b, y + 0.035, z + wz + b}, rim);
            if (l.board == SignalLook::edged) s->front(x, z, wx + b - e, wz + b - e, y + 0.038, [] { auto q = colour_uv(c_board); q.u0 = q.u1 = (q.u0 + q.u1) / 2, q.v0 = q.v1 = (q.v0 + q.v1) / 2; return q; }());
        }
        s->box({x - wx, y, z - wz}, {x + wx, front, z + wz}, box);
    }
    for (int k = 0; k < 3; ++k) {
        // lying: the red one towards the middle of the road (their left; in Japan they drive on the left)
        const double off = (1 - k) * step, lx = lying ? x + off * (l.cc == "JP" ? -1 : 1) : x, lz = lying ? z : z + off;
        lamps.push_back({k, lx, front + 0.004, lz, r});
        if (!s) continue;
        s->disc(lx, lz, r, front + 0.004, colour_uv(c_dim_red + k));
        s->visor(lx, lz, r * 1.12, front, r * 1.5 + 0.04, box == c_box || box == c_box_old ? c_panel : box);
    }
}

bool walkers(const SignalObject& o) { return o.kind == SignalObject::walker || o.kind == SignalObject::walker_post; }
bool only_over(const SignalLook& l, const SignalObject& o) { return o.kind == SignalObject::arm && !l.place.near_side && l.lying; } // (none on the post)

struct Made {
    Shape body{false};
    std::vector<Lamp> lamps;
    double fig_x = 0, fig_y = 0, fig_z = 0, fig_h = 0;     // the walkers' figures: the middle, half their size
    double num_x = 0, num_y = 0, num_z = 0, num_h = 0;     // the seconds: likewise (0: none)
};

Made make(const SignalLook& l, const SignalObject& o) {
    Made m;
    auto& s = m.body;
    const int post = o.old ? c_post_old : c_post, box = o.old ? c_box_old : c_box;
    const double r = l.big ? 0.15 : 0.105, high = editor::kHeadHigh, half = r * 4.15;
    const double off = l.board != SignalLook::no_board && !o.old ? r * 2.85 + 0.01 : r * 1.5 + 0.06; // (heads that look two ways off one post do not meet)
    const auto brace = [&](double z, double y, double h) {
        for (const double k : {-h, h}) s.rod({0, 0, z + k}, {0, y + 0.01, z + k}, 0.02, 0.02, box, 6);
    };
    const auto foot = [&](double to, double r0, double r1) {
        s.rod({0, 0, -kFootDeep}, {0, 0, 0.9}, r0 * 1.28, r0 * 1.28, post, 10);
        s.rod({0, 0, 0.9}, {0, 0, to}, r0, r1, post, 10);
    };
    const auto button = [&](double y0) {
        if (!l.button) return;
        s.box({-0.06, y0, 0.98}, {0.06, y0 + 0.07, 1.2}, c_button);
        s.disc(0, 1.06, 0.022, y0 + 0.073, colour_uv(c_panel), 8);
    };
    switch (o.kind) {
    case SignalObject::post:
    case SignalObject::arm:
    case SignalObject::head: {
        const bool lone = only_over(l, o);
        if (o.kind == SignalObject::post) foot(high + half + 0.12, kPostR, kPostR);
        if (o.kind == SignalObject::arm && !o.over.empty()) {
            const double way = o.left ? -1 : 1, most = *std::max_element(o.over.begin(), o.over.end()), at = editor::kArmHigh + 0.12, end = at + 0.012 * most;
            foot(at + 0.35, 0.10 + 0.002 * most, 0.08);
            s.rod({0, 0, at}, {way * (most + 0.35), 0, end}, 0.062 + 0.002 * most, 0.042, post);
            s.rod({0, 0, at - 0.75}, {way * (std::min)(1.1, most * 0.5), 0, at - 0.03}, 0.03, 0.03, post, 6);
            for (const float d : o.over) {
                const double R = 0.15, z = editor::kArmHigh, y = 0.075;
                vehicle_head(&s, m.lamps, l, way * d, y, z, R, l.lying, true, box);
            }
        }
        if (!lone) {
            vehicle_head(&s, m.lamps, l, 0, off, high, r, false, !o.old, box);
            brace(high, off, half * 0.7);
            if (l.count == 2) {
                const double z = high + half + (l.board != SignalLook::no_board && !o.old ? r * 1.35 : 0) + 0.2;
                s.box({-0.19, off, z - 0.17}, {0.19, off + 0.1, z + 0.17}, box);
                s.rod({0, 0, high + half}, {0, 0, z}, kPostR * 0.7, kPostR * 0.7, post, 6);
                s.rod({0, 0, z - 0.03}, {0, off + 0.01, z - 0.03}, 0.02, 0.02, box, 6);
                m.num_y = off + 0.104, m.num_z = z, m.num_h = 0.13;
            }
        }
        if (o.low) vehicle_head(&s, m.lamps, l, 0, kPostR * 0.9, 1.62, 0.038, false, false, box);
        break;
    }
    case SignalObject::walker_post:
    case SignalObject::walker: {
        const bool sec = l.count >= 1, us = l.walker == SignalLook::hand;
        const double h = 0.115, z = editor::kWalkerHigh + (sec && !us ? h : 0), y = 0.13;
        if (o.kind == SignalObject::walker_post) foot(z + 0.42, kPostR * 0.88, kPostR * 0.88);
        button(kPostR);
        if (us) { // one square: the hand or the man, the seconds beside them
            s.box({-0.23, y, z - 0.2}, {0.23, y + 0.14, z + 0.2}, box);
            s.front(0, z, 0.205, 0.175, y + 0.143, colour_uv(c_panel));
            m.fig_x = 0.1, m.fig_y = y + 0.147, m.fig_z = z, m.fig_h = 0.115;
            s.front(m.fig_x, z, m.fig_h, m.fig_h * 1.2, m.fig_y - 0.002, figure_uv(f_hand + 4));
            m.num_x = -0.1, m.num_y = m.fig_y, m.num_z = z, m.num_h = 0.13;
        } else {
            const double tall = (sec ? 3 : 2) * h + 0.03, c = z + (sec ? h : 0); // (c: between the two)
            s.box({-h - 0.035, y, z - tall}, {h + 0.035, y + 0.12, z + tall}, box);
            m.fig_y = y + 0.126, m.fig_z = c, m.fig_h = h;
            for (int k = 0; k < 2; ++k) {
                const double at = c + (k ? -h : h);
                s.front(0, at, h * 0.95, h * 0.95, y + 0.122, colour_uv(c_panel));
                s.front(0, at, h * 0.9, h * 0.9, y + 0.124, figure_uv((k ? l.walker == SignalLook::white_man ? f_white : f_green : f_red) + 4));
                for (const double t : {-1.0, 1.0}) s.box({t * (h + 0.01) - 0.006, y + 0.12, at - h * 0.75}, {t * (h + 0.01) + 0.006, y + 0.2, at + h}, box); // (its hood)
                s.box({-h - 0.016, y + 0.12, at + h * 0.94}, {h + 0.016, y + 0.22, at + h * 0.94 + 0.012}, box);
            }
            if (sec) {
                s.front(0, c - 3 * h, h * 0.95, h * 0.95, y + 0.122, colour_uv(c_panel));
                m.num_y = y + 0.126, m.num_z = c - 3 * h, m.num_h = h * 0.8;
            }
        }
        for (const double k : {-0.14, 0.14}) s.rod({0, 0, z + k}, {0, y + 0.01, z + k}, 0.018, 0.018, box, 6);
        break;
    }
    }
    return m;
}

} // namespace

std::string signal_stem(const SignalLook& l, const SignalObject& o) {
    static constexpr const char* kNames[] = {"poste", "cabeza", "brazo", "peaton_poste", "peaton"};
    std::string s = std::string("luz_") + kNames[static_cast<int>(o.kind)];
    if (o.kind == SignalObject::arm) s += o.left ? "_i" : "_d";
    if (o.kind == SignalObject::arm)
        for (const float d : o.over) s += "_" + std::to_string(static_cast<int>(std::lround(d * 2) * 5)); // (every half metre)
    if (o.low && !walkers(o)) s += "_b";
    if (o.old && l.old_ones > 0) s += "_v";
    return s;
}

// (the editor knows a lit lens by "semaf" and its colour, and takes what has "poste" in its name for a bare post; the body keeps
// clear of that: it would have its post lit as a housing is)
std::string signal_lens(const SignalLook& l, const SignalObject& o) {
    std::string s = "semaf_" + signal_stem(l, o).substr(4);
    if (const auto at = s.find("poste"); at != std::string::npos) s.replace(at, 5, "pie");
    return s;
}

o3d::WritableMesh signal_mesh(const SignalLook& l, const SignalObject& o, SignalPart part, int digit) {
    Made m = make(l, o);
    if (part == SignalPart::body) return std::move(m.body.m);
    Shape s(true);
    if (part == SignalPart::digit) {
        if (m.num_h <= 0) return s.m;
        const double w = m.num_h * kDigit / kCell; // (the tens to their left: +x)
        s.front(m.num_x + (digit < 10 ? 1 : -1) * w * 1.15, m.num_z, w, m.num_h, m.num_y, digit_uv(digit % 10, walkers(o) && l.walker != SignalLook::hand));
        return s.m;
    }
    const int k = part == SignalPart::red ? 0 : part == SignalPart::yellow ? 1 : 2;
    for (const auto& q : m.lamps)
        if (q.light == k) s.disc(q.x, q.z, q.r, q.y + 0.003, colour_uv(c_red + k));
    if (walkers(o) && k != 1) {
        if (l.walker == SignalLook::hand) s.front(m.fig_x, m.fig_z, m.fig_h, m.fig_h * 1.2, m.fig_y + 0.001 * k, figure_uv(k ? f_white : f_hand));
        else s.front(0, m.fig_z + (k ? -m.fig_h : m.fig_h), m.fig_h * 0.9, m.fig_h * 0.9, m.fig_y, figure_uv(k ? l.walker == SignalLook::white_man ? f_white : f_green : f_red));
    }
    return s.m;
}

std::string signal_script(const SignalLook& l, const SignalObject& o) {
    const bool walk = walkers(o), learn = l.count == 2 || (walk && l.count >= 1);
    std::ostringstream s;
    s << "' A traffic light: it follows the light of the crossing it is linked to\n' (0..2 red, 3..5 red and yellow, 6..8 green, 9..11 yellow).\n\n";
    if (learn) s << "{init}\n\t-1 (S.L.Was)\n\t0 (S.L.Whole)\n\t0 (S.L.GoFor)\n\t0 (S.L.StopFor)\n\t0 (S.L.Last)\n\t-1 (S.L.Tens)\n\t-1 (S.L.Ones)\n{end}\n\n";
    s << "{frame}\n\t(L.L.TrafficLightPhase) s0\n\n";
    if (!learn) {
        if (walk) s << "\tl0 6 >= l0 8 <= && (S.L.Green)\n\n\t! (S.L.Red)\n{end}\n";
        else s << "\tl0 0 >= l0 5 <= && (S.L.Red)\n\n\tl0 3 >= l0 5 <= && l0 9 >= l0 11 <= && || (S.L.Yellow)\n\n\tl0 6 >= l0 8 <= && (S.L.Green)\n{end}\n";
        return s.str();
    }
    // how long the last green and the last red were: that is how long this one is taken to be
    s << "\tl0 6 >= l0 8 <= && s1\n\t(L.S.Time) s2\n\n"
         "\t' not seen for a while, or the clock was set: when this one began is not known\n"
         "\tl2 (L.L.Last) < l2 (L.L.Last) 3 + > ||\n\t{if}\n\t\t-1 (S.L.Was)\n\t\t0 (S.L.Whole)\n\t{endif}\n\tl2 (S.L.Last)\n\n"
         "\tl1 (L.L.Was) = !\n\t{if}\n"
         "\t\t(L.L.Whole) 1 = (L.L.Was) 1 = &&\n\t\t{if}\n\t\t\tl2 (L.L.Since) - (S.L.GoFor)\n\t\t{endif}\n"
         "\t\t(L.L.Whole) 1 = (L.L.Was) 0 = &&\n\t\t{if}\n\t\t\tl2 (L.L.Since) - (S.L.StopFor)\n\t\t{endif}\n"
         "\t\t(L.L.Was) 0 >= (S.L.Whole)\n\t\tl1 (S.L.Was)\n\t\tl2 (S.L.Since)\n\t{endif}\n\n"
         "\tl1 1 =\n\t{if}\n\t\t(L.L.GoFor) l2 - (L.L.Since) + (S.L.Left)\n\t{else}\n\t\t(L.L.StopFor) l2 - (L.L.Since) + (S.L.Left)\n\t{endif}\n"
         "\t(L.L.Whole) 1 =\n\t{if}\n\t\t(L.L.Left) 0 max 79 min (S.L.Left)\n\t{else}\n\t\t0 (S.L.Left)\n\t{endif}\n\n";
    if (!walk) {
        s << "\tl0 0 >= l0 5 <= && (S.L.Red)\n\n\tl0 3 >= l0 5 <= && l0 9 >= l0 11 <= && || (S.L.Yellow)\n\n\tl0 6 >= l0 8 <= && (S.L.Green)\n\n"
             "\tl0 9 >=\n\t{if}\n\t\t0 (S.L.Left)\n\t{endif}\n\n";
    } else { // the last seconds of the green: the man (or the hand) flashes
        const int last = l.walker == SignalLook::hand ? 9 : 4;
        s << "\tl2 (L.L.Since) - 2 * trunc s3\n\tl3 l3 0.5 * trunc 2 * - (S.L.Beat)\n\n"
             "\tl1 1 = (L.L.Left) 0.1 > && (L.L.Left) " << last << " < && (S.L.Soon)\n\n";
        if (l.walker == SignalLook::hand)
            s << "\tl1 1 = (L.L.Soon) 0 = && (S.L.Green)\n\n\tl1 0 = (L.L.Soon) (L.L.Beat) 0 = && || (S.L.Red)\n\n\t(L.L.Soon) 0 =\n\t{if}\n\t\t0 (S.L.Left)\n\t{endif}\n\n";
        else s << "\tl1 1 = (L.L.Soon) (L.L.Beat) && 0 = && (S.L.Green)\n\n\tl1 0 = (S.L.Red)\n\n\tl1 0 =\n\t{if}\n\t\t0 (S.L.Left)\n\t{endif}\n\n";
    }
    s << "\t(L.L.Left) 0.1 >\n\t{if}\n\t\t(L.L.Left) 0.95 + trunc s4\n\t\tl4 0.1 * 0.001 + trunc s5\n\t\tl4 l5 10 * - (S.L.Ones)\n"
         "\t\tl5 0 >\n\t\t{if}\n\t\t\tl5 (S.L.Tens)\n\t\t{else}\n\t\t\t-1 (S.L.Tens)\n\t\t{endif}\n"
         "\t{else}\n\t\t-1 (S.L.Tens)\n\t\t-1 (S.L.Ones)\n\t{endif}\n{end}\n";
    return s.str();
}

bool write_signal_sco(const fs::path& dir, const SignalLook& l, const SignalObject& o) {
    static std::mutex mu;
    std::lock_guard<std::mutex> lk(mu);
    const std::string stem = signal_stem(l, o);
    std::error_code ec;
    if (fs::exists(dir / (stem + ".sco"), ec)) return true;
    fs::create_directories(dir / "model", ec), fs::create_directories(dir / "texture", ec), fs::create_directories(dir / "script", ec);
    if (!fs::exists(dir / "texture" / kSheet, ec) && !save_dds(dir / "texture" / kSheet, signal_sheet(l))) return false;
    const bool walk = walkers(o), learn = l.count == 2 || (walk && l.count >= 1), num = learn && !only_over(l, o);
    const std::string prog = walk ? "luz_peaton" : l.count == 2 ? "luz_autos" : "luz_auto";
    if (!fs::exists(dir / "script" / (prog + ".osc"), ec)) {
        std::ofstream(dir / "script" / (prog + "_varlist.txt"), std::ios::trunc) << "Red\nYellow\nGreen\n" << (learn ? "Was\nWhole\nSince\nLast\nGoFor\nStopFor\nLeft\nTens\nOnes\nBeat\nSoon\n" : "");
        std::ofstream f(dir / "script" / (prog + ".osc"), std::ios::trunc);
        f << signal_script(l, o);
        if (!f) return false;
    }
    std::ostringstream s;
    s.imbue(std::locale::classic());
    s << "[friendlyname]\n" << stem << "\n\n[groups]\n2\nFeditor\nCalles\n\n";
    const auto mesh = [&](const std::string& name, SignalPart part, int digit, const std::string& var, int is) {
        const std::string f = name + ".o3d";
        if (!fs::exists(dir / "model" / f, ec)) {
            const auto m = signal_mesh(l, o, part, digit);
            if (m.triangles.empty()) return true;
            if (!o3d::write_o3d_file(dir / "model" / f, m)) return false;
        }
        s << "[mesh]\n" << f << "\n\n";
        if (!var.empty()) s << "[visible]\n" << var << "\n" << is << "\n\n";
        return true;
    };
    if (!mesh(stem, SignalPart::body, 0, "", 0)) return false;
    // (a light glows from afar, as the game's own)
    static constexpr const char* kVar[] = {"Red", "Yellow", "Green"};
    static constexpr const char* kGlow[] = {"255\n0\n0", "240\n140\n0", "0\n200\n150"};
    for (const auto& q : make(l, o).lamps)
        if (q.r > 0.06) s << "[light_enh_2]\n" << q.x << "\n" << q.y << "\n" << q.z << "\n0\n1\n0\n0\n0\n1\n0\n0\n" << kGlow[q.light] << "\n" << q.r * 2.4 << "\n20\n50\n" << kVar[q.light] << "\n1\n0.1\n1\n0\n0.1\n\n\n";
    if (!mesh(signal_lens(l, o) + "_rojo", SignalPart::red, 0, "Red", 1) || !mesh(signal_lens(l, o) + "_verde", SignalPart::green, 0, "Green", 1)) return false;
    if (!walk && !mesh(signal_lens(l, o) + "_amarillo", SignalPart::yellow, 0, "Yellow", 1)) return false;
    if (num) { // (one file for all that have them at the same place; tens: 1 to 7)
        const std::string at = walk ? "luz_peaton" : o.old ? "luz_autos_v" : "luz_autos";
        for (int k = 1; k < 20; ++k)
            if ((k < 8 || k > 9) && !mesh(at + "_" + std::to_string(k), SignalPart::digit, k, k < 10 ? "Tens" : "Ones", k % 10)) return false;
    }
    s << "[trafficlight]\n\n[script]\n1\nscript\\" << prog << ".osc\n\n[varnamelist]\n1\nscript\\" << prog << "_varlist.txt\n\n[fixed]\n\n[absheight]\n\n";
    if (o.kind == SignalObject::head || o.kind == SignalObject::walker) s << "[nocollision]\n\n";
    else s << "[boundingbox]\n0.25\n0.25\n3\n0\n0\n1.5\n\n";
    std::ofstream f(dir / (stem + ".sco"), std::ios::trunc);
    f << s.str();
    return static_cast<bool>(f);
}

} // namespace omsi::routegen
