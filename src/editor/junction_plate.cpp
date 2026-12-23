#include "editor/junction_plate.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace omsi::editor {

namespace {
using P = PlatePt;
P operator+(P a, P b) { return {a.x + b.x, a.y + b.y}; }
P operator-(P a, P b) { return {a.x - b.x, a.y - b.y}; }
P operator*(P a, float k) { return {a.x * k, a.y * k}; }
float dot(P a, P b) { return a.x * b.x + a.y * b.y; }
float cross(P a, P b) { return a.x * b.y - a.y * b.x; }
float len(P a) { return std::sqrt(dot(a, a)); }
float seg(P p, P a, P b) {
    const P d = b - a;
    const float l2 = dot(d, d), t = l2 > 1e-9f ? (std::clamp)(dot(p - a, d) / l2, 0.f, 1.f) : 0.f;
    return len(p - (a + d * t));
}
float area(const std::vector<P>& v) {
    float a = 0.f;
    for (std::size_t i = 0; i < v.size(); ++i) a += cross(v[i], v[(i + 1) % v.size()]);
    return 0.5f * a;
}

struct Grid {
    static constexpr float kC = 0.25f;
    float x0 = 0.f, y0 = 0.f;
    int w = 0, h = 0;
    std::vector<float> d;
    [[nodiscard]] P at(int x, int y) const { return {x0 + static_cast<float>(x) * kC, y0 + static_cast<float>(y) * kC}; }
    [[nodiscard]] std::size_t k(int x, int y) const { return static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x); }
    template <class F>
    void over(P lo, P hi, float m, F f) {
        const int xa = (std::max)(0, static_cast<int>((lo.x - m - x0) / kC)), xb = (std::min)(w - 1, static_cast<int>((hi.x + m - x0) / kC) + 1);
        const int ya = (std::max)(0, static_cast<int>((lo.y - m - y0) / kC)), yb = (std::min)(h - 1, static_cast<int>((hi.y + m - y0) / kC) + 1);
        for (int y = ya; y <= yb; ++y)
            for (int x = xa; x <= xb; ++x) f(at(x, y), d[k(x, y)]);
    }
};

// gaps under 2 r wide closed, inner corners rounded: out by r, back in by r
void close_gaps(Grid& g, float r) {
    struct Off {
        int x, y;
        float d;
    };
    std::vector<Off> near_; // (the nearest first)
    const float reach = r + 0.55f;
    const int k = static_cast<int>(reach / Grid::kC) + 1;
    for (int y = -k; y <= k; ++y)
        for (int x = -k; x <= k; ++x)
            if (const float d = std::hypot(static_cast<float>(x), static_cast<float>(y)) * Grid::kC; d <= reach) near_.push_back({x, y, d});
    std::sort(near_.begin(), near_.end(), [](const Off& a, const Off& b) { return a.d < b.d; });
    std::vector<float> n(g.d);
    for (int y = 0; y < g.h; ++y)
        for (int x = 0; x < g.w; ++x) {
            const float v = g.d[g.k(x, y)];
            if (v >= r || v <= -0.5f) continue; // (outside whatever is done, or well inside)
            float best = reach;
            for (const auto& o : near_) {
                if (o.d - Grid::kC >= best) break;
                const int nx = x + o.x, ny = y + o.y;
                if (nx < 0 || ny < 0 || nx >= g.w || ny >= g.h) continue;
                const float e = g.d[g.k(nx, ny)] - r;
                if (e >= 0.f) best = (std::min)(best, o.d - (std::min)(e, Grid::kC));
            }
            n[g.k(x, y)] = (std::min)(v, r - best);
        }
    g.d.swap(n);
}

// the lines where the field is 0, its inside (< 0) on their left
std::vector<std::vector<P>> outlines(const Grid& g) {
    const int W = g.w, H = g.h;
    // a crossing point per grid edge: 2 k (to the right of cell point k), 2 k + 1 (above it)
    std::unordered_map<std::size_t, std::size_t> next;
    const auto pt = [&](std::size_t e) {
        const auto k = e / 2;
        const int x = static_cast<int>(k % static_cast<std::size_t>(W)), y = static_cast<int>(k / static_cast<std::size_t>(W));
        const float a = g.d[k], b = e % 2 ? g.d[k + static_cast<std::size_t>(W)] : g.d[k + 1];
        const float t = (std::clamp)(a / (a - b), 0.02f, 0.98f);
        P p = g.at(x, y);
        (e % 2 ? p.y : p.x) += t * Grid::kC;
        return p;
    };
    for (int y = 0; y + 1 < H; ++y)
        for (int x = 0; x + 1 < W; ++x) {
            const bool a = g.d[g.k(x, y)] < 0.f, b = g.d[g.k(x + 1, y)] < 0.f, c = g.d[g.k(x + 1, y + 1)] < 0.f, d = g.d[g.k(x, y + 1)] < 0.f;
            const int m = a | b << 1 | c << 2 | d << 3;
            if (m == 0 || m == 15) continue;
            const std::size_t S = g.k(x, y) * 2, E = g.k(x + 1, y) * 2 + 1, N = g.k(x, y + 1) * 2, Q = g.k(x, y) * 2 + 1; // south, east, north, west
            const auto go = [&](std::size_t from, std::size_t to) { next[from] = to; };
            switch (m) {
                case 1: go(S, Q); break;
                case 2: go(E, S); break;
                case 3: go(E, Q); break;
                case 4: go(N, E); break;
                case 6: go(N, S); break;
                case 7: go(N, Q); break;
                case 8: go(Q, N); break;
                case 9: go(S, N); break;
                case 11: go(E, N); break;
                case 12: go(Q, E); break;
                case 13: go(S, E); break;
                case 14: go(Q, S); break;
                case 5: go(S, E), go(N, Q); break; // (joined)
                case 10: go(E, N), go(Q, S); break;
                default: break;
            }
        }
    std::vector<std::vector<P>> out;
    while (!next.empty()) {
        std::vector<P> l;
        std::size_t e = next.begin()->first;
        for (auto it = next.find(e); it != next.end(); it = next.find(e)) {
            l.push_back(pt(e));
            e = it->second;
            next.erase(it);
        }
        if (l.size() >= 4) out.push_back(std::move(l));
    }
    return out;
}

void thin(const std::vector<P>& p, std::size_t a, std::size_t b, float tol, std::vector<P>& out) {
    float best = tol;
    std::size_t k = 0;
    for (std::size_t i = a + 1; i < b; ++i)
        if (const float d = seg(p[i], p[a], p[b]); d > best) best = d, k = i;
    if (k) thin(p, a, k, tol, out), thin(p, k, b, tol, out);
    else out.push_back(p[b]);
}
std::vector<P> simple(const std::vector<P>& p, float tol) {
    if (p.size() < 3) return p;
    std::vector<P> o{p.front()};
    thin(p, 0, p.size() - 1, tol, o);
    return o;
}
std::vector<P> simple_loop(const std::vector<P>& p, float tol) {
    if (p.size() < 8) return p;
    const std::size_t h = p.size() / 2;
    std::vector<P> v(p);
    v.push_back(p.front());
    std::vector<P> o{v.front()};
    thin(v, 0, h, tol, o);
    thin(v, h, v.size() - 1, tol, o);
    o.pop_back();
    return o;
}
} // namespace

// The streets as a field of distances: under 0 is asphalt. out[i]: how far road i is drawn on past its mouth.
static bool draw(const std::vector<PlateMouth>& mouths, const std::vector<PlateStrip>& strips, const std::vector<std::vector<PlatePt>>& fills, float seal,
                 const std::vector<float>& out, PlateDisc isle, Grid& g) {
    P lo{1e9f, 1e9f}, hi{-1e9f, -1e9f};
    const auto grow = [&](P q, float m) {
        lo = {(std::min)(lo.x, q.x - m), (std::min)(lo.y, q.y - m)};
        hi = {(std::max)(hi.x, q.x + m), (std::max)(hi.y, q.y + m)};
    };
    for (std::size_t i = 0; i < mouths.size(); ++i) {
        const auto& m = mouths[i];
        const P e{m.x, m.y}, d{m.dx, m.dy}, r{m.dy, -m.dx};
        for (const float u : {m.ul, m.ur})
            for (const float s : {-0.5f - 0.5f * (m.ur - m.ul), out[i]}) grow(e + r * u + d * s, 2.f);
    }
    for (const auto& s : strips)
        for (const auto& q : s.p) grow(q, s.half + 2.f);
    g = {};
    g.x0 = lo.x, g.y0 = lo.y;
    g.w = static_cast<int>((hi.x - lo.x) / Grid::kC) + 2, g.h = static_cast<int>((hi.y - lo.y) / Grid::kC) + 2;
    if (g.w > 1000 || g.h > 1000) return false;
    g.d.assign(static_cast<std::size_t>(g.w) * static_cast<std::size_t>(g.h), 8.f);
    const float reach = seal + 1.f;
    // how far in each road's own full width goes: to where its street's round end was drawn back to
    std::vector<float> in(mouths.size(), 0.5f);
    for (std::size_t i = 0; i < mouths.size(); ++i)
        for (const auto& s : strips) {
            if (s.p.size() < 2 || s.half <= 2.f) continue;
            for (const auto& [q, nx] : {std::pair{s.p.front(), s.p[1]}, std::pair{s.p.back(), s.p[s.p.size() - 2]}}) {
                const auto& m = mouths[i];
                if (len(q - P{m.x, m.y} - P{m.dy, -m.dx} * (0.5f * (m.ul + m.ur))) < 2.5f)
                    in[i] = (std::max)(in[i], (std::min)(s.half, len(nx - q)));
            }
        }
    for (std::size_t i = 0; i < mouths.size(); ++i) {
        const auto& m = mouths[i];
        const P e{m.x, m.y}, d{m.dx, m.dy}, r{m.dy, -m.dx};
        const float c = 0.5f * (m.ul + m.ur), h = 0.5f * (m.ur - m.ul), back = in[i], hl = 0.5f * (out[i] + back);
        const P mid = e + r * c + d * (hl - back);
        P a{1e9f, 1e9f}, b{-1e9f, -1e9f};
        for (const float s : {-1.f, 1.f})
            for (const float t : {-1.f, 1.f}) {
                const P q = mid + r * (h * s) + d * (hl * t);
                a = {(std::min)(a.x, q.x), (std::min)(a.y, q.y)}, b = {(std::max)(b.x, q.x), (std::max)(b.y, q.y)};
            }
        g.over(a, b, reach, [&](P q, float& v) {
            const float x = std::fabs(dot(q - mid, r)) - h, y = std::fabs(dot(q - mid, d)) - hl;
            v = (std::min)(v, x > 0.f && y > 0.f ? std::hypot(x, y) : (std::max)(x, y));
        });
    }
    // (a street that ends at a mouth ends flat there)
    const auto flat = [&](P q) {
        for (const auto& m : mouths)
            if (len(q - P{m.x, m.y} - P{m.dy, -m.dx} * (0.5f * (m.ul + m.ur))) < 2.5f) return true;
        return false;
    };
    for (const auto& s : strips)
        for (std::size_t i = 1; i < s.p.size(); ++i) {
            P a = s.p[i - 1], b = s.p[i];
            const float cut = (std::min)(s.half, len(b - a) - 0.05f);
            if (cut > 0.f && s.half > 2.f) { // (its round end drawn back: the mouth's own ground fills the corners)
                if (i == 1 && flat(a)) a = a + (b - a) * (cut / len(b - a));
                if (i + 1 == s.p.size() && flat(b)) b = b + (a - b) * ((std::min)(cut, len(b - a) - 0.05f) / len(b - a));
            }
            g.over({(std::min)(a.x, b.x), (std::min)(a.y, b.y)}, {(std::max)(a.x, b.x), (std::max)(a.y, b.y)}, s.half + reach,
                   [&](P q, float& v) { v = (std::min)(v, seg(q, a, b) - s.half); });
        }
    for (const auto& f : fills) {
        if (f.size() < 3) continue;
        P a{1e9f, 1e9f}, b{-1e9f, -1e9f};
        for (const auto& q : f) a = {(std::min)(a.x, q.x), (std::min)(a.y, q.y)}, b = {(std::max)(b.x, q.x), (std::max)(b.y, q.y)};
        g.over(a, b, reach, [&](P q, float& v) {
            bool in = false;
            float dm = 1e9f;
            for (std::size_t i = 0, j = f.size() - 1; i < f.size(); j = i++) {
                if ((f[i].y > q.y) != (f[j].y > q.y) && q.x < (f[j].x - f[i].x) * (q.y - f[i].y) / (f[j].y - f[i].y) + f[i].x) in = !in;
                dm = (std::min)(dm, seg(q, f[i], f[j]));
            }
            v = (std::min)(v, in ? -dm : dm);
        });
    }
    if (seal > 0.05f) close_gaps(g, seal);
    if (isle.r > 0.f)
        g.over({isle.x, isle.y}, {isle.x, isle.y}, isle.r + reach, [&](P q, float& v) { v = (std::max)(v, isle.r - len(q - P{isle.x, isle.y})); });
    // (the rim of the picture is outside)
    for (int x = 0; x < g.w; ++x) g.d[g.k(x, 0)] = g.d[g.k(x, g.h - 1)] = 1.f;
    for (int y = 0; y < g.h; ++y) g.d[g.k(0, y)] = g.d[g.k(g.w - 1, y)] = 1.f;
    for (auto& v : g.d)
        if (std::fabs(v) < 1e-4f) v = 1e-4f;
    return true;
}

static bool inside(const std::vector<P>& l, P q) {
    bool in = false;
    for (std::size_t i = 0, j = l.size() - 1; i < l.size(); j = i++)
        if ((l[i].y > q.y) != (l[j].y > q.y) && q.x < (l[j].x - l[i].x) * (q.y - l[i].y) / (l[j].y - l[i].y) + l[i].x) in = !in;
    return in;
}

// two stretches of a closed line cross
static bool crosses_itself(const std::vector<P>& v) {
    const std::size_t n = v.size();
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = i + 2; j < n; ++j) {
            if (i == 0 && j + 1 == n) continue;
            const P a = v[i], b = v[i + 1], c = v[j], d = v[(j + 1) % n];
            if ((std::max)(a.x, b.x) < (std::min)(c.x, d.x) || (std::max)(c.x, d.x) < (std::min)(a.x, b.x) || (std::max)(a.y, b.y) < (std::min)(c.y, d.y) ||
                (std::max)(c.y, d.y) < (std::min)(a.y, b.y))
                continue;
            const float s1 = cross(b - a, c - a), s2 = cross(b - a, d - a), s3 = cross(d - c, a - c), s4 = cross(d - c, b - c);
            if (((s1 > 1e-5f && s2 < -1e-5f) || (s1 < -1e-5f && s2 > 1e-5f)) && ((s3 > 1e-5f && s4 < -1e-5f) || (s3 < -1e-5f && s4 > 1e-5f))) return true;
        }
    return false;
}

float PlateShape::at(float x, float y) const {
    if (fw < 2 || fh < 2) return 1.f;
    const float gx = (x - fx) / step, gy = (y - fy) / step;
    if (gx < 0.f || gy < 0.f || gx >= static_cast<float>(fw - 1) || gy >= static_cast<float>(fh - 1)) return 1.f;
    const int ix = static_cast<int>(gx), iy = static_cast<int>(gy);
    const float u = gx - static_cast<float>(ix), v = gy - static_cast<float>(iy);
    const auto d = [&](int a, int b) { return field[static_cast<std::size_t>(b) * static_cast<std::size_t>(fw) + static_cast<std::size_t>(a)]; };
    return (d(ix, iy) * (1 - u) + d(ix + 1, iy) * u) * (1 - v) + (d(ix, iy + 1) * (1 - u) + d(ix + 1, iy + 1) * u) * v;
}

PlateShape plate_shape(const std::vector<PlateMouth>& mouths, const std::vector<PlateStrip>& strips, const std::vector<std::vector<PlatePt>>& fills,
                       float seal, float hole_min, PlateDisc isle) {
    PlateShape res;
    const std::size_t n = mouths.size();
    if (n < 1) return res;
    struct M {
        P e, d, L, R, mid;
    };
    std::vector<M> ms;
    for (const auto& m : mouths) {
        const P e{m.x, m.y}, r{m.dy, -m.dx};
        ms.push_back({e, {m.dx, m.dy}, e + r * m.ul, e + r * m.ur, e + r * (0.5f * (m.ul + m.ur))});
    }
    // Each road drawn on past its mouth until its end shows on the outline: that is where it goes round the crossing.
    std::vector<float> out(n, 5.f);
    Grid g;
    std::vector<std::vector<P>> loops;
    std::size_t big = 0;
    std::vector<std::size_t> cap(n);
    for (int round = 0;; ++round) {
        if (!draw(mouths, strips, fills, seal, out, isle, g)) {
            res.why = "too big";
            return res;
        }
        loops = outlines(g);
        big = 0;
        for (std::size_t i = 1; i < loops.size(); ++i)
            if (area(loops[i]) > area(loops[big])) big = i;
        if (loops.empty() || area(loops[big]) <= 0.f) {
            res.why = "no outline";
            return res;
        }
        const auto& rim = loops[big];
        bool all = true;
        for (std::size_t i = 0; i < n; ++i) {
            const P q = ms[i].mid + ms[i].d * out[i];
            float dist = 1e9f;
            for (std::size_t k = 0; k < rim.size(); ++k)
                if (const float d = len(rim[k] - q); d < dist) dist = d, cap[i] = k;
            if (dist > 0.5f) out[i] += 5.f, all = false;
        }
        if (all) break;
        if (round == 9) {
            res.why = "a road inside the outline";
            for (std::size_t i = 0; i < n; ++i)
                if (out[i] > 30.f) res.lost = static_cast<int>(i);
            return res;
        }
    }
    const auto rim = loops[big];
    const std::size_t N = rim.size();
    std::vector<int> at(n);
    for (std::size_t i = 0; i < n; ++i) at[i] = static_cast<int>(i);
    std::sort(at.begin(), at.end(), [&](int a, int b) { return cap[static_cast<std::size_t>(a)] < cap[static_cast<std::size_t>(b)]; });
    for (std::size_t i = 0; i < n; ++i) {
        const auto a = static_cast<std::size_t>(at[i]), b = static_cast<std::size_t>(at[(i + 1) % n]);
        const P La = ms[a].L, Rb = ms[b].R;
        res.order.push_back(static_cast<int>(a));
        // from the end of one round to the end of the next: where that passes the two edges
        const std::size_t steps = (cap[b] + N - cap[a] - 1) % N + 1;
        std::size_t kl = 0, kr = 0;
        float dl = 1e9f, dr = 1e9f;
        for (std::size_t k = 0; k <= steps; ++k)
            if (const float d = len(rim[(cap[a] + k) % N] - La); d < dl) dl = d, kl = k;
        for (std::size_t k = kl; k <= steps; ++k)
            if (const float d = len(rim[(cap[a] + k) % N] - Rb); d < dr) dr = d, kr = k;
        std::vector<P> c{La, Rb};
        if (dl < 3.f && dr < 3.f && kr > kl + 1) {
            std::vector<P> v;
            for (std::size_t k = kl; k <= kr; ++k) {
                const P q = rim[(cap[a] + k) % N];
                if (len(q - La) > 0.2f && len(q - Rb) > 0.2f) v.push_back(q);
            }
            v.insert(v.begin(), La);
            v.push_back(Rb);
            c = simple(v, 0.03f);
        }
        // side by side, no more than a line between them: no kerb there
        float run = 0.f;
        for (std::size_t k = 1; k < c.size(); ++k) run += len(c[k] - c[k - 1]);
        float bulge = 0.f;
        for (const auto& q : c) bulge = (std::max)(bulge, seg(q, La, Rb));
        const float apart = cross(ms[a].d, Rb - La);
        const bool side = dot(ms[a].d, ms[b].d) > 0.7f && apart < 2.f * seal + 0.8f && apart > -6.f && bulge < 1.5f && run < len(Rb - La) + 2.f; // (or one over the other)
        if (side) c = {La, Rb};
        res.open.push_back(side);
        res.corner.push_back(std::move(c));
    }
    // the islands with their thin ends and notches off
    if (std::any_of(loops.begin(), loops.end(), [&](const auto& l) { return area(l) < 0.f && -area(l) >= hole_min; })) {
        const std::vector<P> outer = loops[big];
        Grid wide = g;
        close_gaps(wide, seal + 0.7f);
        for (std::size_t li = 0; li < loops.size(); ++li) {
            const auto& l = loops[li];
            if (area(l) >= 0.f) continue;
            P c0{1e9f, 1e9f}, c1{-1e9f, -1e9f};
            for (const auto& q : l) c0 = {(std::min)(c0.x, q.x), (std::min)(c0.y, q.y)}, c1 = {(std::max)(c1.x, q.x), (std::max)(c1.y, q.y)};
            g.over(c0, c1, 0.f, [&](P q, float& v) {
                if (v > 0.f && inside(l, q)) v = wide.d[static_cast<std::size_t>(&v - g.d.data())];
            });
        }
        loops = outlines(g);
        loops.push_back(outer);
        big = loops.size() - 1;
    }
    for (std::size_t li = 0; li < loops.size(); ++li) {
        const auto& l = loops[li];
        if (li == big || -area(l) < hole_min) continue;
        // (asphalt apart from the rest too: a road's stub beyond another)
        // a sliver, or ground between two roads' ends past their mouths
        P c0{1e9f, 1e9f}, c1{-1e9f, -1e9f};
        for (const auto& q : l) c0 = {(std::min)(c0.x, q.x), (std::min)(c0.y, q.y)}, c1 = {(std::max)(c1.x, q.x), (std::max)(c1.y, q.y)};
        float deep = 0.f;
        g.over(c0, c1, 0.f, [&](P q, float& v) {
            if (v > deep && inside(l, q)) deep = v;
        });
        if (deep < 0.75f || !inside(loops[big], l.front())) continue;
        res.holes.push_back(simple_loop(l, 0.03f));
    }
    std::vector<P> all;
    for (std::size_t i = 0; i < n; ++i) {
        all.push_back(ms[static_cast<std::size_t>(res.order[i])].R);
        for (const auto& q : res.corner[i])
            if (len(q - all.back()) > 0.03f) all.push_back(q);
    }
    if (crosses_itself(all)) {
        Grid f;
        if (draw(mouths, strips, fills, seal, std::vector<float>(n, 0.f), isle, f)) {
            const auto fl = outlines(f);
            std::size_t k = 0;
            for (std::size_t i = 1; i < fl.size(); ++i)
                if (area(fl[i]) > area(fl[k])) k = i;
            if (!fl.empty()) res.floor = simple_loop(fl[k], 0.03f);
        }
    }
    // (an island is one inside what is left once the roads are cut at their mouths)
    const auto& ground = res.floor.empty() ? all : res.floor;
    std::erase_if(res.holes, [&](const std::vector<P>& h) {
        std::size_t in = 0;
        for (const auto& q : h) in += inside(ground, q) ? 1 : 0;
        return in * 10 < h.size() * 9;
    });
    // (islands left out are asphalt)
    res.fx = g.x0, res.fy = g.y0, res.fw = g.w, res.fh = g.h;
    res.field = std::move(g.d);
    res.ok = true;
    return res;
}

} // namespace omsi::editor
