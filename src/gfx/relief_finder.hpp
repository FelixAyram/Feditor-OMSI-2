#pragma once

// The shape of a wall or a street, read out of its picture: which dark lines are joints between bricks, tiles or
// cobbles, which patches are windows (set back, their panes behind the bars), where a ledge stands out - and what is
// only colour: paint, lettering, road markings, stains. Plain CPU code, a worker runs it once per texture.
//
// Result, RGBA8: R = how much fine grain the surface may show (0: paint, letters, glass), G = light that reaches the
// hollow, B = height (255 = the wall's own plane, 2 levels a millimetre below it), A = glass.

#include "gfx/window_finder.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

namespace omsi::gfx {

struct ReliefMap {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;
    float joints = 0.f, paint = 0.f; // share of the picture
    int ledges = 0;
    std::size_t windows = 0;
};
constexpr float kReliefMapDepth = 0.1275f; // metres from B = 255 to B = 0

// What is known of the picture beforehand (surface_kind.hpp), in metres. Untold: all of it as the picture suggests.
struct ReliefHint {
    bool told = false;
    bool stones = false;  // its dark lines part stones in no courses
    bool joints = true;   // false: they are colour - cracks, tar, leaves
    float joint = 0.f;    // how deep the gaps are; 0: as the picture suggests
    float uneven = 0.f;   // between one stone and the next
    float grain = 0.f;    // between the light and the dark places of loose ground
    float step = 0.f;     // each course lies this much over the next one up the roof
};

namespace relief_detail {
using Plane = std::vector<float>;
struct Size {
    int w, h;
    [[nodiscard]] std::size_t n() const { return static_cast<std::size_t>(w) * h; }
    [[nodiscard]] std::size_t at(int x, int y) const { return static_cast<std::size_t>(y) * w + x; }
};
inline int wrap(int v, int n) { v %= n; return v < 0 ? v + n : v; }
inline float step01(float a, float b, float v) {
    const float t = (std::clamp)((v - a) / (b - a), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}
// Along one axis: f(line in, line out). The picture repeats, so do the filters.
template <class F> void along(const Plane& in, Plane& out, Size s, bool rows, F&& f) {
    out.resize(in.size());
    const int n = rows ? s.w : s.h, m = rows ? s.h : s.w;
    Plane a(static_cast<std::size_t>(n)), b(a.size());
    for (int j = 0; j < m; ++j) {
        for (int i = 0; i < n; ++i) a[i] = in[rows ? s.at(i, j) : s.at(j, i)];
        f(a, b);
        for (int i = 0; i < n; ++i) out[rows ? s.at(i, j) : s.at(j, i)] = b[i];
    }
}
inline Plane blur(const Plane& p, Size s, int r) {
    if (r <= 0) return p;
    Plane t, o;
    const auto box = [r](const Plane& a, Plane& b) {
        const int n = static_cast<int>(a.size()), rr = (std::min)(r, (n - 1) / 2);
        double sum = 0.0;
        for (int i = -rr; i <= rr; ++i) sum += a[wrap(i, n)];
        for (int i = 0; i < n; ++i) {
            b[i] = static_cast<float>(sum / (2 * rr + 1));
            sum += a[wrap(i + rr + 1, n)] - a[wrap(i - rr, n)];
        }
    };
    along(p, t, s, true, box);
    along(t, o, s, false, box);
    return o;
}
template <class C> Plane extreme(const Plane& p, Size s, int r, C better) { // (small r: the plain way is quick enough)
    Plane t, o;
    const auto pass = [r, better](const Plane& a, Plane& b) {
        const int n = static_cast<int>(a.size());
        for (int i = 0; i < n; ++i) {
            float v = a[i];
            for (int k = 1; k <= r; ++k) {
                const float x = a[wrap(i - k, n)], y = a[wrap(i + k, n)];
                if (better(x, v)) v = x;
                if (better(y, v)) v = y;
            }
            b[i] = v;
        }
    };
    along(p, t, s, true, pass);
    along(t, o, s, false, pass);
    return o;
}
inline Plane grow(const Plane& p, Size s, int r) { return extreme(p, s, r, [](float a, float b) { return a > b; }); }
inline Plane shrink(const Plane& p, Size s, int r) { return extreme(p, s, r, [](float a, float b) { return a < b; }); }

// How regularly a line of numbers repeats: 0..1, and its period.
inline float repeats(const Plane& a, int lo, int hi, int& period) {
    const int n = static_cast<int>(a.size());
    float mean = 0.f, var = 0.f;
    for (const float v : a) mean += v;
    mean /= static_cast<float>(n);
    for (const float v : a) var += (v - mean) * (v - mean);
    period = 0;
    if (var < 1e-7f * n) return 0.f;
    float best = 0.f, prev = 1.f, cur = 1.f;
    for (int k = 1; k <= hi && k < n * 2 / 3; ++k) {
        float c = 0.f;
        for (int i = 0; i + k < n; ++i) c += (a[i] - mean) * (a[i + k] - mean);
        c = c / var * static_cast<float>(n) / static_cast<float>(n - k);
        if (k > lo && cur > prev && cur >= c && cur > best) { best = cur; period = k - 1; }
        prev = cur;
        cur = c;
    }
    return best;
}
} // namespace relief_detail

// day: w x h x 4; night (may be null) nw x nh x 4 with its windows. Empty rgba: nothing worth a map.
inline ReliefMap find_relief(const std::uint8_t* day, int w, int h, const std::uint8_t* night, int nw, int nh,
                             const std::vector<WindowRect>& windows, int edge = 0, const ReliefHint& hint = {}) {
    using namespace relief_detail;
    ReliefMap out;
    if (!day || w < 32 || h < 32) return out;
    if (edge <= 0) edge = windows.empty() || (std::max)(w, h) < 900 ? 512 : 768; // (many windows on one picture: few cells each)
    const float k = (std::min)(1.f, static_cast<float>(edge) / static_cast<float>((std::max)(w, h)));
    const Size s{(std::max)(16, static_cast<int>(w * k + 0.5f)), (std::max)(16, static_cast<int>(h * k + 0.5f))};
    const auto scaled = [&](const std::uint8_t* p, int pw, int ph, int x, int y, float c[3]) { // mean of the cell
        const int x0 = x * pw / s.w, x1 = (std::max)(x0 + 1, (x + 1) * pw / s.w), y0 = y * ph / s.h, y1 = (std::max)(y0 + 1, (y + 1) * ph / s.h);
        c[0] = c[1] = c[2] = 0.f;
        for (int j = y0; j < y1; ++j)
            for (int i = x0; i < x1; ++i)
                for (int q = 0; q < 3; ++q) c[q] += p[(static_cast<std::size_t>(j) * pw + i) * 4u + q];
        for (int q = 0; q < 3; ++q) c[q] /= 255.f * static_cast<float>((x1 - x0) * (y1 - y0));
    };
    Plane L(s.n()), U(s.n()), V(s.n());
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x) {
            float c[3];
            scaled(day, w, h, x, y, c);
            const float l = 0.30f * c[0] + 0.59f * c[1] + 0.11f * c[2];
            L[s.at(x, y)] = l;
            U[s.at(x, y)] = c[0] - l;
            V[s.at(x, y)] = c[2] - l;
        }

    // --- joints: thin lines darker (or lighter) than what lies on both sides of them
    const int big = (std::max)(s.w, s.h), r = (std::max)(2, big / 170);
    Plane dark = shrink(grow(L, s, r), s, r), light = grow(shrink(L, s, r), s, r);
    for (std::size_t i = 0; i < s.n(); ++i) { dark[i] -= L[i]; light[i] = L[i] - light[i]; }
    // where are they a pattern? Looked at in windows of a quarter of the picture that overlap by half
    const int bw = (std::max)(24, big / 5), nx = (std::max)(1, (s.w + bw / 2 - 1) / (bw / 2)), ny = (std::max)(1, (s.h + bw / 2 - 1) / (bw / 2));
    struct Cell { float is = 0.f, sign = 1.f, size = 0.f, soft = 0.f, fill = 0.f; };
    std::vector<Cell> cells(static_cast<std::size_t>(nx) * ny);
    std::vector<float> fills[2];
    const auto lines_of = [&](const Plane& v, int x0, int y0, Cell& c) {
        const int cw = (std::min)(bw, s.w), ch = (std::min)(bw, s.h);
        Plane rows(static_cast<std::size_t>(ch)), cols(static_cast<std::size_t>(cw));
        double sum = 0.0;
        for (int y = 0; y < ch; ++y)
            for (int x = 0; x < cw; ++x) {
                const float f = (std::min)(v[s.at(wrap(x0 + x, s.w), wrap(y0 + y, s.h))], 0.25f);
                rows[y] += f; cols[x] += f; sum += f;
            }
        const float mean = static_cast<float>(sum / (static_cast<double>(cw) * ch));
        int on = 0, runs = 0;
        float edge_ = 0.f;
        for (int y = 0; y < ch; ++y) { // how large the pieces between the lines are, and how sharply they end
            bool was = false;
            for (int x = 0; x < cw; ++x) {
                const float f = v[s.at(wrap(x0 + x, s.w), wrap(y0 + y, s.h))];
                const bool o = f > (std::max)(0.03f, mean * 1.6f);
                on += o ? 1 : 0;
                if (o && !was) ++runs;
                if (o) edge_ += f;
                was = o;
            }
        }
        c.fill = static_cast<float>(on) / static_cast<float>(cw * ch);
        c.size = runs > 0 ? static_cast<float>(cw * ch) / static_cast<float>(runs) : 1e3f;
        c.soft = on > 0 ? edge_ / static_cast<float>(on) : 0.f;
        int pr = 0, pc = 0;
        const float a = repeats(rows, 2, bw / 5, pr), b = repeats(cols, 2, bw / 5, pc);
        // courses: five of them or more, each unbroken along the window - a line of letters or of windows is not
        const auto unbroken = [&](bool of_rows) {
            const int n = of_rows ? ch : cw, m = of_rows ? cw : ch;
            Plane share(static_cast<std::size_t>(n));
            for (int i = 0; i < n; ++i) {
                int q = 0;
                for (int t = 0; t < m; ++t) {
                    const int x = x0 + (of_rows ? t : i), y = y0 + (of_rows ? i : t);
                    q += v[s.at(wrap(x, s.w), wrap(y, s.h))] > (std::max)(0.018f, mean * 0.9f) ? 1 : 0;
                }
                share[i] = static_cast<float>(q) / static_cast<float>(m);
            }
            std::sort(share.begin(), share.end());
            // (thin joints far apart are few of the rows: known to be joints, those few are enough)
            return share[static_cast<std::size_t>(n) * (hint.told && hint.joint > 0.f && hint.joints ? 95u : 88u) / 100u];
        };
        float is = pr > 0 ? step01(0.30f, 0.52f, a) * step01(0.52f, 0.70f, unbroken(true)) : 0.f;
        if (pc > 0) is = (std::max)(is, step01(0.42f, 0.65f, b) * step01(0.55f, 0.75f, unbroken(false)));
        return is * step01(0.02f, 0.05f, c.soft) * step01(0.04f, 0.09f, c.fill);
    };
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            Cell a, b;
            const float pa = lines_of(dark, i * bw / 2, j * bw / 2, a), pb = lines_of(light, i * bw / 2, j * bw / 2, b) * 0.9f;
            fills[0].push_back(a.fill * step01(0.03f, 0.06f, a.soft));
            fills[1].push_back(b.fill * step01(0.03f, 0.06f, b.soft));
            Cell& c = cells[static_cast<std::size_t>(j) * nx + i];
            c = pa >= pb ? a : b;
            c.is = (std::max)(pa, pb);
            c.sign = pa >= pb ? 1.f : -1.f;
        }
    // cobbles have no courses: there the lines are about as dense in the whole picture
    bool cobbles = false;
    {
        auto f = fills[0];
        std::sort(f.begin(), f.end());
        const float m = f[f.size() / 2], lo = f[f.size() / 10], hi = f[f.size() * 9 / 10];
        float size = 0.f, soft = 0.f;
        for (const auto& c : cells) { size += c.size; soft += c.soft; }
        size /= static_cast<float>(cells.size());
        soft /= static_cast<float>(cells.size());
        // (gaps between stones are dark: 0.3 and more. The grain of asphalt and concrete is as dense, but under 0.17)
        const bool seen = soft > 0.22f && m > 0.18f && m < 0.50f && lo > 0.6f * m && hi < 1.6f * m && size > 5.5f && size < big / 8.f;
        // (named so, fainter ones will do)
        const bool faint = hint.told && hint.stones && soft > 0.06f && m > 0.08f && m < 0.55f && size > 4.f;
        if (windows.empty() && (!hint.told || hint.stones) && (seen || faint)) {
            cobbles = true;
            for (auto& c : cells) { c.is = (std::max)(c.is, 0.9f); c.sign = 1.f; }
        }
    }
    const auto cell_mix = [&](int x, int y, auto&& get) { // between the four nearest windows
        const float fx = (static_cast<float>(x) - 0.5f * bw) / (0.5f * bw), fy = (static_cast<float>(y) - 0.5f * bw) / (0.5f * bw);
        const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
        const float tx = fx - ix, ty = fy - iy;
        const auto g = [&](int a, int b) { return get(cells[static_cast<std::size_t>(wrap(b, ny)) * nx + wrap(a, nx)]); };
        return (g(ix, iy) * (1 - tx) + g(ix + 1, iy) * tx) * (1 - ty) + (g(ix, iy + 1) * (1 - tx) + g(ix + 1, iy + 1) * tx) * ty;
    };

    // large slabs: a few straight joints right across the picture
    Plane slab(s.n(), 0.f);
    int slabs = 0;
    if (windows.empty()) {
        for (const bool of_rows : {true, false}) {
            const int n = of_rows ? s.h : s.w, m = of_rows ? s.w : s.h;
            int found = 0;
            std::vector<int> at_;
            for (int i = 0; i < n; ++i) {
                int q = 0;
                for (int t = 0; t < m; ++t) {
                    float v = 0.f; // (it may wander by a cell)
                    for (int e = -1; e <= 1; ++e) v = (std::max)(v, dark[of_rows ? s.at(t, wrap(i + e, n)) : s.at(wrap(i + e, n), t)]);
                    q += v > 0.030f ? 1 : 0;
                }
                if (q > m * 62 / 100) { at_.push_back(i); ++found; }
            }
            if (found > n / 4) continue; // (that is a pattern, not a few lines)
            slabs += found;
            for (const int i : at_)
                for (int t = 0; t < m; ++t) {
                    const std::size_t o = of_rows ? s.at(t, i) : s.at(i, t);
                    slab[o] = (std::max)(slab[o], step01(0.015f, 0.06f, dark[o]));
                }
        }
    }

    // flagstones laid any other way (aslant): few lines, far darker than the grain between them
    if (windows.empty() && !cobbles) {
        Plane d = dark;
        std::sort(d.begin(), d.end());
        const float usual = d[d.size() / 2], line = d[d.size() * 98 / 100];
        if (line > 0.09f && line > 6.f * usual) {
            ++slabs;
            for (std::size_t i = 0; i < s.n(); ++i) slab[i] = (std::max)(slab[i], step01(0.28f * line, 0.60f * line, dark[i]));
        }
    }

    // --- what is only colour: far from the colour of the wall round it
    const int far_ = (std::max)(8, big / 14);
    const Plane Lm = blur(L, s, far_), Um = blur(U, s, far_), Vm = blur(V, s, far_);
    Plane dev(s.n());
    for (std::size_t i = 0; i < s.n(); ++i) dev[i] = (L[i] - Lm[i]) * (L[i] - Lm[i]);
    dev = blur(dev, s, far_);
    Plane paint(s.n()), J(s.n());
    double jsum = 0.0, psum = 0.0;
    for (int y = 0; y < s.h; ++y)
        for (int x = 0; x < s.w; ++x) {
            const std::size_t i = s.at(x, y);
            const float is = cell_mix(x, y, [](const Cell& c) { return c.is; }), sg = cell_mix(x, y, [](const Cell& c) { return c.sign * c.is; });
            const float v = sg >= 0.f ? dark[i] : light[i];
            const float ref = (std::max)(0.05f, 1.3f * cell_mix(x, y, [](const Cell& c) { return c.soft; }));
            J[i] = hint.joints ? (std::max)(step01(0.25f, 1.f, v / ref) * is, slab[i]) : 0.f;
            const float du = U[i] - Um[i], dv = V[i] - Vm[i];
            const float odd = (std::max)(std::abs(L[i] - Lm[i]) - 0.35f * std::sqrt(dev[i]), 1.8f * std::sqrt(du * du + dv * dv));
            paint[i] = step01(0.07f, 0.16f, odd) * (1.f - is) * (1.f - slab[i]);
        }
    // a joint goes on: what is dark by itself is a stain or a pit in the picture, not a gap
    {
        std::vector<std::uint8_t> seen(s.n(), 0);
        std::vector<std::array<int, 2>> one; // (not wrapped, for how far it reaches)
        const int least = (std::max)(6, big / 24);
        for (int y0 = 0; y0 < s.h; ++y0)
            for (int x0 = 0; x0 < s.w; ++x0) {
                if (seen[s.at(x0, y0)] || J[s.at(x0, y0)] <= 0.12f) continue;
                one.assign(1, {x0, y0});
                seen[s.at(x0, y0)] = 1;
                int ax = x0, bx = x0, ay = y0, by = y0;
                for (std::size_t k = 0; k < one.size(); ++k) {
                    const auto [x, y] = one[k];
                    ax = (std::min)(ax, x); bx = (std::max)(bx, x); ay = (std::min)(ay, y); by = (std::max)(by, y);
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx) {
                            const std::size_t o = s.at(wrap(x + dx, s.w), wrap(y + dy, s.h));
                            if (!seen[o] && J[o] > 0.12f) { seen[o] = 1; one.push_back({x + dx, y + dy}); }
                        }
                }
                if ((std::max)(bx - ax, by - ay) < least)
                    for (const auto& q : one) J[s.at(wrap(q[0], s.w), wrap(q[1], s.h))] = 0.f;
            }
    }
    paint = grow(shrink(paint, s, 1), s, 3); // (no specks; its edge is what would stand up)

    // --- windows: the panes as sharp as the day picture shows them, held to what shines at night (guided filter)
    Plane glass(s.n(), 0.f), hole(s.n(), 0.f);
    if (night && nw > 0 && nh > 0 && !windows.empty()) {
        Plane p(s.n(), 0.f), in(s.n(), 0.f);
        const auto lit = [&](float u, float v) {
            const float fx = (std::clamp)(u * nw - 0.5f, 0.f, nw - 1.001f), fy = (std::clamp)(v * nh - 0.5f, 0.f, nh - 1.001f);
            const int ix = static_cast<int>(fx), iy = static_cast<int>(fy);
            const auto g = [&](int a, int b) {
                const auto* q = night + (static_cast<std::size_t>((std::min)(b, nh - 1)) * nw + (std::min)(a, nw - 1)) * 4u;
                return static_cast<float>((std::max)({q[0], q[1], q[2]})) / 255.f;
            };
            const float tx = fx - ix, ty = fy - iy;
            return (g(ix, iy) * (1 - tx) + g(ix + 1, iy) * tx) * (1 - ty) + (g(ix, iy + 1) * (1 - tx) + g(ix + 1, iy + 1) * tx) * ty;
        };
        for (const auto& q : windows) {
            const int x0 = (std::max)(0, static_cast<int>(q.u0 * s.w)), x1 = (std::min)(s.w - 1, static_cast<int>(q.u1 * s.w));
            const int y0 = (std::max)(0, static_cast<int>(q.v0 * s.h)), y1 = (std::min)(s.h - 1, static_cast<int>(q.v1 * s.h));
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) {
                    p[s.at(x, y)] = (std::max)(p[s.at(x, y)], step01(0.10f, 0.24f, lit((x + 0.5f) / s.w - q.u0 + q.su, (y + 0.5f) / s.h - q.v0 + q.sv)));
                    in[s.at(x, y)] = 1.f;
                }
        }
        const int gr = (std::max)(2, big / 128);
        Plane pp = p, ii = L;
        for (std::size_t i = 0; i < s.n(); ++i) { pp[i] *= L[i]; ii[i] *= L[i]; }
        const Plane mi = blur(L, s, gr), mp = blur(p, s, gr), mip = blur(pp, s, gr), mii = blur(ii, s, gr);
        Plane a(s.n()), b(s.n());
        for (std::size_t i = 0; i < s.n(); ++i) {
            a[i] = (mip[i] - mi[i] * mp[i]) / (mii[i] - mi[i] * mi[i] + 4e-4f);
            b[i] = mp[i] - a[i] * mi[i];
        }
        a = blur(a, s, 1);
        b = blur(b, s, 1);
        for (std::size_t i = 0; i < s.n(); ++i) glass[i] = in[i] * step01(0.30f, 0.62f, 0.5f * (a[i] * L[i] + b[i]) + 0.5f * p[i]);
        // the hole in the wall: panes, the bars between them and a frame round them - so an arch stays an arch
        const int close = (std::max)(3, big / 64), frame = (std::max)(2, big / 200);
        hole = shrink(grow(glass, s, close + frame), s, close);
        // (each in its own bounds: two neighbours are two holes with a wall between them)
        Plane room(s.n(), 0.f);
        for (const auto& q : windows) {
            const int x0 = (std::max)(0, static_cast<int>(q.u0 * s.w) - frame + 1), x1 = (std::min)(s.w - 1, static_cast<int>(q.u1 * s.w) + frame - 1);
            const int y0 = (std::max)(0, static_cast<int>(q.v0 * s.h) - frame + 1), y1 = (std::min)(s.h - 1, static_cast<int>(q.v1 * s.h) + frame - 1);
            for (int y = y0; y <= y1; ++y)
                for (int x = x0; x <= x1; ++x) room[s.at(x, y)] = 1.f;
        }
        for (std::size_t i = 0; i < s.n(); ++i) hole[i] *= room[i];
        for (auto& v : hole) v = v > 0.5f ? 1.f : 0.f;
        // a straight window: a rectangle, each side where the day picture has the frame's outer edge. (One that narrows
        // at the top is an arch and keeps the outline of its panes.)
        const auto edge_at = [&](bool upright, int line, int a, int b) { // how much changes across that line
            const int n = upright ? s.w : s.h;
            if (line < 1 || line + 1 >= n || b <= a) return 0.f;
            float g = 0.f;
            for (int t = a; t < b; ++t) {
                const std::size_t p0 = upright ? s.at(line - 1, t) : s.at(t, line - 1), p1 = upright ? s.at(line + 1, t) : s.at(t, line + 1);
                g += std::abs(L[p1] - L[p0]) + 1.5f * std::abs(U[p1] - U[p0]);
            }
            return g / static_cast<float>(b - a);
        };
        for (const auto& q : windows) {
            const int rx0 = (std::max)(0, static_cast<int>(q.u0 * s.w)), rx1 = (std::min)(s.w - 1, static_cast<int>(q.u1 * s.w));
            const int ry0 = (std::max)(0, static_cast<int>(q.v0 * s.h)), ry1 = (std::min)(s.h - 1, static_cast<int>(q.v1 * s.h));
            int x0 = s.w, x1 = -1, y0 = s.h, y1 = -1;
            for (int y = ry0; y <= ry1; ++y)
                for (int x = rx0; x <= rx1; ++x)
                    if (glass[s.at(x, y)] > 0.5f) { x0 = (std::min)(x0, x); x1 = (std::max)(x1, x); y0 = (std::min)(y0, y); y1 = (std::max)(y1, y); }
            if (x1 - x0 < 2 || y1 - y0 < 2) continue;
            const auto width_at = [&](float t) { // of the panes, over a few rows
                const int y = y0 + static_cast<int>(t * static_cast<float>(y1 - y0));
                int a = s.w, b = -1;
                for (int k = y; k <= (std::min)(y1, y + 2); ++k)
                    for (int x = x0; x <= x1; ++x)
                        if (glass[s.at(x, k)] > 0.4f) { a = (std::min)(a, x); b = (std::max)(b, x); }
                return b < a ? 0 : b - a + 1;
            };
            const bool arch = y1 - y0 > 12 && width_at(0.04f) * 100 < width_at(0.5f) * 72 && width_at(0.94f) * 100 > width_at(0.5f) * 85;
            if (arch) continue;
            // the bars between the panes: rows, and in each band between two of them columns, that shine little. Kept
            // only where that says about the same as the panes seen one by one (a curtain or a blind may be no grid)
            {
                const int gw = x1 - x0 + 1, gh = y1 - y0 + 1;
                const auto level = [](std::vector<float> v) { // of the panes themselves
                    std::sort(v.begin(), v.end());
                    return (std::max)(0.05f, v[v.size() * 4u / 5u]);
                };
                std::vector<float> rows(static_cast<std::size_t>(gh), 0.f), cols;
                for (int y = 0; y < gh; ++y)
                    for (int x = 0; x < gw; ++x) rows[y] += glass[s.at(x0 + x, y0 + y)] / static_cast<float>(gw);
                const float rl = level(rows);
                for (auto& v : rows) v = step01(0.40f, 0.72f, v / rl);
                Plane grid(static_cast<std::size_t>(gw) * gh, 0.f);
                float off_ = 0.f;
                for (int a = 0; a < gh;) {
                    if (rows[a] < 0.5f) { ++a; continue; }
                    int b = a;
                    while (b < gh && rows[b] >= 0.5f) ++b;
                    cols.assign(static_cast<std::size_t>(gw), 0.f);
                    for (int y = a; y < b; ++y)
                        for (int x = 0; x < gw; ++x) cols[x] += glass[s.at(x0 + x, y0 + y)] / static_cast<float>(b - a);
                    const float cl = level(cols);
                    for (auto& v : cols) v = step01(0.40f, 0.72f, v / cl);
                    for (int y = (std::max)(0, a - 1); y < (std::min)(gh, b + 1); ++y)
                        for (int x = 0; x < gw; ++x) grid[static_cast<std::size_t>(y) * gw + x] = (std::max)(grid[static_cast<std::size_t>(y) * gw + x], cols[x] * rows[y]);
                    a = b;
                }
                float some = 0.f;
                for (int y = 0; y < gh; ++y)
                    for (int x = 0; x < gw; ++x) {
                        const float v = grid[static_cast<std::size_t>(y) * gw + x];
                        off_ += std::abs(v - glass[s.at(x0 + x, y0 + y)]);
                        some += v;
                    }
                if (some > 0.2f * gw * gh && off_ < 0.24f * gw * gh)
                    for (int y = 0; y < gh; ++y)
                        for (int x = 0; x < gw; ++x) glass[s.at(x0 + x, y0 + y)] = grid[static_cast<std::size_t>(y) * gw + x];
            }
            const int m = (std::clamp)((std::min)(x1 - x0, y1 - y0) / 4, 2, (std::max)(3, big / 40));
            const auto side = [&](bool upright, int from, int dir, int a, int b) {
                float best = 0.f;
                for (int o = 0; o <= m; ++o) best = (std::max)(best, edge_at(upright, from + dir * o, a, b));
                if (best < 0.03f) return (std::min)(frame, m);
                for (int o = m; o > 0; --o)
                    if (edge_at(upright, from + dir * o, a, b) >= 0.6f * best) return o;
                return 0;
            };
            const int l = side(true, x0, -1, y0, y1), rr = side(true, x1, 1, y0, y1), t = side(false, y0, -1, x0, x1), d = side(false, y1, 1, x0, x1);
            for (int y = (std::max)(0, ry0 - frame); y <= (std::min)(s.h - 1, ry1 + frame); ++y) // (not its neighbours')
                for (int x = (std::max)(0, rx0 - frame); x <= (std::min)(s.w - 1, rx1 + frame); ++x) hole[s.at(x, y)] = 0.f;
            for (int y = (std::max)(0, y0 - t); y <= (std::min)(s.h - 1, y1 + d); ++y)
                for (int x = (std::max)(0, x0 - l); x <= (std::min)(s.w - 1, x1 + rr); ++x) hole[s.at(x, y)] = 1.f;
        }
        for (std::size_t i = 0; i < s.n(); ++i) { J[i] *= 1.f - hole[i]; paint[i] = (std::max)(paint[i], hole[i]); }
    }

    // --- ledges: a light band right across the wall with its own shadow under it
    Plane ledge(s.n(), 0.f);
    if (!windows.empty()) {
        std::vector<float> down(static_cast<std::size_t>(s.h), 0.f), up(down);
        const int dy = (std::max)(1, big / 256);
        for (int y = dy; y + dy < s.h; ++y) {
            int a = 0, b = 0;
            for (int x = 0; x < s.w; ++x) {
                const float g = L[s.at(x, y - dy)] - L[s.at(x, y + dy)];
                a += g > 0.045f ? 1 : 0;
                b += g < -0.045f ? 1 : 0;
            }
            down[y] = static_cast<float>(a) / s.w;
            up[y] = static_cast<float>(b) / s.w;
        }
        std::vector<float> row(static_cast<std::size_t>(s.h), 0.f), brick(row);
        for (int y = 0; y < s.h; ++y)
            for (int x = 0; x < s.w; ++x) {
                row[y] += L[s.at(x, y)] / s.w;
                brick[y] += J[s.at(x, y)] / s.w;
            }
        const auto mean = [&](int a, int b) {
            float m = 0.f;
            a = (std::max)(a, 0);
            b = (std::min)(b, s.h);
            for (int q = a; q < b; ++q) m += row[q];
            return b > a ? m / static_cast<float>(b - a) : 0.f;
        };
        for (int y = dy + 1; y + dy + 1 < s.h; ++y) {
            if (down[y] < 0.62f || down[y] < down[y - 1] || down[y] < down[y + 1] || brick[y] > 0.25f) continue;
            int top = -1; // where the band begins above it
            for (int t = y - (std::max)(3, big / 150); t > dy && t >= y - big / 26; --t)
                if (up[t] > 0.45f && (top < 0 || up[t] > up[top])) top = t;
            if (top < 0) continue;
            const float band = mean(top + 1, y), k_ = 0.045f;
            if (band < mean(y + 1, y + 1 + (y - top)) + k_ || band < mean(top - (y - top), top) + k_) continue;
            ++out.ledges;
            for (int q = top; q <= y; ++q)
                for (int x = 0; x < s.w; ++x) ledge[s.at(x, q)] = 1.f - hole[s.at(x, q)];
        }
        if (out.ledges > 0) ledge = blur(ledge, s, 1);
    }

    // --- every stone or brick for itself: rounded towards its joints, and not all of them equally far out
    Plane stone(s.n(), 0.f); // 0 the top .. 1 down at the joint
    Plane lie(s.n(), 0.f);   // 0 .. 1 how deep this one was laid
    {
        // cells to the next joint (chamfer, twice round: the picture repeats)
        std::vector<int> gap(s.n());
        for (std::size_t i = 0; i < s.n(); ++i) gap[i] = J[i] > 0.45f ? 0 : 1 << 20;
        for (int turn = 0; turn < 2; ++turn) {
            for (int y = 0; y < s.h; ++y)
                for (int x = 0; x < s.w; ++x) {
                    int& f = gap[s.at(x, y)];
                    f = (std::min)({f, gap[s.at(wrap(x - 1, s.w), y)] + 3, gap[s.at(x, wrap(y - 1, s.h))] + 3,
                                    gap[s.at(wrap(x - 1, s.w), wrap(y - 1, s.h))] + 4, gap[s.at(wrap(x + 1, s.w), wrap(y - 1, s.h))] + 4});
                }
            for (int y = s.h - 1; y >= 0; --y)
                for (int x = s.w - 1; x >= 0; --x) {
                    int& f = gap[s.at(x, y)];
                    f = (std::min)({f, gap[s.at(wrap(x + 1, s.w), y)] + 3, gap[s.at(x, wrap(y + 1, s.h))] + 3,
                                    gap[s.at(wrap(x + 1, s.w), wrap(y + 1, s.h))] + 4, gap[s.at(wrap(x - 1, s.w), wrap(y + 1, s.h))] + 4});
                }
        }
        std::vector<std::uint8_t> seen(s.n(), 0);
        std::vector<std::size_t> one;
        std::uint32_t dice = 2463534242u;
        for (std::size_t i0 = 0; i0 < s.n(); ++i0) {
            if (seen[i0] || gap[i0] == 0) continue;
            one.assign(1, i0);
            seen[i0] = 1;
            int deep = 0;
            for (std::size_t k = 0; k < one.size(); ++k) {
                const int x = static_cast<int>(one[k] % s.w), y = static_cast<int>(one[k] / s.w);
                deep = (std::max)(deep, gap[one[k]]);
                for (const std::size_t o : {s.at(wrap(x - 1, s.w), y), s.at(wrap(x + 1, s.w), y), s.at(x, wrap(y - 1, s.h)), s.at(x, wrap(y + 1, s.h))})
                    if (!seen[o] && gap[o] > 0) { seen[o] = 1; one.push_back(o); }
            }
            dice ^= dice << 13; dice ^= dice >> 17; dice ^= dice << 5;
            if (one.size() < 6u) continue;
            // (what goes on and on is the wall, not a stone)
            const bool wall = one.size() > s.n() / 24u || deep > 3 * big / 10;
            // (a small stone is round all over, a flagstone flat with a worn edge)
            const float rim = 3.f * (cobbles ? (std::clamp)(0.8f * static_cast<float>(deep) / 3.f, 2.f, (std::max)(3.f, big / 85.f)) : (std::max)(1.5f, big / 256.f));
            for (const std::size_t i : one) {
                const float t = 1.f - (std::min)(1.f, static_cast<float>(gap[i]) / rim);
                stone[i] = t * t;
                if (!wall) lie[i] = static_cast<float>(dice & 1023u) / 1023.f;
            }
        }
        for (std::size_t i = 0; i < s.n(); ++i)
            if (gap[i] == 0) stone[i] = 1.f;
        stone = blur(stone, s, 1);
        lie = blur(lie, s, 1);
    }

    // --- all of it in metres below the plane the wall is drawn in
    Plane depth(s.n());
    const float joint = hint.told && hint.joint > 0.f ? hint.joint : cobbles ? 0.026f : slabs > 0 ? 0.009f : 0.013f;
    const float uneven = hint.told && hint.joint > 0.f ? hint.uneven : cobbles ? 0.007f : slabs > 0 ? 0.002f : 0.0035f;
    // loose ground: what is dark lies low. Against the light round it, so a stain or a wheel track digs no hole
    Plane loose;
    if (hint.grain >= 0.002f) {
        const int near_ = (std::max)(4, big / 40);
        const Plane fine = blur(L, s, hint.grain > 0.008f ? 1 : 0), mean = blur(L, s, near_);
        Plane sq(s.n());
        for (std::size_t i = 0; i < s.n(); ++i) sq[i] = (fine[i] - mean[i]) * (fine[i] - mean[i]);
        sq = blur(sq, s, near_);
        loose.resize(s.n());
        for (std::size_t i = 0; i < s.n(); ++i) {
            const float sd = std::sqrt(sq[i]);
            // (an even patch stays even: its faint noise is none of the ground's)
            loose[i] = hint.grain * step01(-1.7f, 1.7f, (mean[i] - fine[i]) / (sd + 0.004f)) * step01(0.006f, 0.030f, sd);
        }
    }
    // roof tiles: every course rises towards its lower edge, which lies on the one below it and throws the dark line
    std::vector<float> lap(static_cast<std::size_t>(s.h), 0.f);
    if (hint.step > 0.f && windows.empty()) {
        std::vector<float> dim(static_cast<std::size_t>(s.h), 0.f);
        for (int y = 0; y < s.h; ++y)
            for (int x = 0; x < s.w; ++x) dim[y] += (std::min)(dark[s.at(x, y)], 0.25f) / static_cast<float>(s.w);
        int period = 0;
        const float even = repeats(dim, 3, s.h / 3, period);
        for (const int parts : {6, 5, 4, 3, 2}) { // (every fourth course comes back as well as every one)
            const int p = (period + parts / 2) / parts;
            if (p < 5) continue;
            float near_ = 0.f, mean_ = 0.f, var = 0.f;
            for (const float v : dim) mean_ += v / static_cast<float>(s.h);
            for (const float v : dim) var += (v - mean_) * (v - mean_);
            for (int q = p - 1; q <= p + 1; ++q) {
                float c = 0.f;
                for (int y = 0; y + q < s.h; ++y) c += (dim[y] - mean_) * (dim[y + q] - mean_);
                near_ = (std::max)(near_, c / (std::max)(var, 1e-9f) * static_cast<float>(s.h) / static_cast<float>(s.h - q));
            }
            if (near_ > 0.7f * even) {
                period = p;
                break;
            }
        }
        if (even > 0.35f && period > 3) {
            std::vector<int> edges; // the darkest row of each course
            int y = static_cast<int>(std::max_element(dim.begin(), dim.begin() + period) - dim.begin());
            while (y < s.h) {
                edges.push_back(y);
                int next = y + period;
                for (int q = (std::max)(y + 1, y + period - period / 5); q <= y + period + period / 5 && q < s.h; ++q)
                    if (next >= s.h || dim[q] > dim[next]) next = q;
                y = next;
            }
            for (int q = 0; q < s.h; ++q) { // how far up from the edge below, in courses
                const auto below = std::lower_bound(edges.begin(), edges.end(), q);
                const int b = below != edges.end() ? *below : edges.back() + period, a = below != edges.begin() ? *(below - 1) : b - period;
                lap[q] = hint.step * (std::clamp)(static_cast<float>(b - q) / static_cast<float>((std::max)(1, b - a)), 0.f, 1.f);
            }
        }
    }
    const bool laps = std::any_of(lap.begin(), lap.end(), [](float v) { return v > 0.f; });
    const Plane near_joint = blur(grow(J, s, (std::max)(2, big / 40)), s, 2); // (a bare wall stays as it is)
    for (std::size_t i = 0; i < s.n(); ++i) {
        jsum += J[i] > 0.4f ? 1.0 : 0.0;
        psum += paint[i] > 0.5f ? 1.0 : 0.0;
        const float cut_ = cobbles ? 0.35f * J[i] + 0.65f * stone[i] : 0.65f * J[i] + 0.35f * stone[i] * near_joint[i];
        const float wall = (joint * cut_ + uneven * lie[i] * (1.f - J[i]) + (loose.empty() ? 0.f : loose[i] * (1.f - J[i]))) * (1.f - paint[i] * (1.f - J[i])) +
                           lap[i / static_cast<std::size_t>(s.w)] + (out.ledges > 0 ? 0.030f * (1.f - ledge[i]) : 0.f);
        const float win = (out.ledges > 0 ? 0.030f : 0.f) + 0.062f + 0.026f * glass[i];
        depth[i] = wall + (win - wall) * hole[i];
    }
    out.joints = static_cast<float>(jsum / static_cast<double>(s.n()));
    out.paint = static_cast<float>(psum / static_cast<double>(s.n()));
    out.windows = windows.size();
    if (hint.grain < 0.002f && !laps && out.joints < 0.02f && slabs == 0 && out.windows == 0 && out.ledges == 0 && out.paint < 0.03f) return out;

    // light in the hollows: how much lower than what lies round it
    const Plane round1 = blur(depth, s, (std::max)(2, big / 170)), round2 = blur(depth, s, (std::max)(4, big / 70));
    out.width = s.w;
    out.height = s.h;
    out.rgba.resize(s.n() * 4u);
    for (std::size_t i = 0; i < s.n(); ++i) {
        const float low = (std::max)(0.f, depth[i] - round1[i]) / 0.012f * 0.30f + (std::max)(0.f, depth[i] - round2[i]) / 0.05f * 0.55f;
        const auto b = [](float v) { return static_cast<std::uint8_t>((std::clamp)(v, 0.f, 1.f) * 255.f + 0.5f); };
        out.rgba[i * 4u] = b(1.f - paint[i]);
        out.rgba[i * 4u + 1u] = b(1.f - (std::min)(0.6f, low));
        out.rgba[i * 4u + 2u] = b(1.f - depth[i] / kReliefMapDepth);
        out.rgba[i * 4u + 3u] = b(glass[i]);
    }
    return out;
}

} // namespace omsi::gfx
