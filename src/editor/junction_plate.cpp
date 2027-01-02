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

static bool inside(const std::vector<P>& l, P q) {
    bool in = false;
    for (std::size_t i = 0, j = l.size() - 1; i < l.size(); j = i++)
        if ((l[i].y > q.y) != (l[j].y > q.y) && q.x < (l[j].x - l[i].x) * (q.y - l[i].y) / (l[j].y - l[i].y) + l[i].x) in = !in;
    return in;
}

// A street's end that stays flat: at a mouth, and where only narrower streets go on from it.
struct FlatEnd {
    std::size_t strip = 0;
    bool last = false;
    P at, out; // (out: the way the street points there)
};

static float length(const std::vector<P>& v) {
    float l = 0.f;
    for (std::size_t i = 1; i < v.size(); ++i) l += len(v[i] - v[i - 1]);
    return l;
}

// the point s metres along a line (from its other end: back) and the way it goes there
static std::pair<P, P> along(const std::vector<P>& v, bool back, float s) {
    const std::size_t n = v.size();
    for (std::size_t i = 1;; ++i) {
        const P a = v[back ? n - i : i - 1], b = v[back ? n - 1 - i : i];
        const float l = len(b - a);
        if (s <= l || i + 1 >= n) {
            const P d = (b - a) * (1.f / (std::max)(l, 1e-6f));
            return {a + d * (std::min)(s, l), d};
        }
        s -= l;
    }
}

// Where the streets end flat. A wide one's round end stood out like a bulb past the narrower ones it goes on into: there it
// narrows to them instead, or stops at the far kerb of the one across. in[i]: how far in road i's own full width goes.
static std::vector<FlatEnd> street_ends(const std::vector<PlateMouth>& mouths, const std::vector<PlateStrip>& strips,
                                        std::vector<std::vector<PlatePt>>& fills, std::vector<float>& in) {
    std::vector<FlatEnd> ends;
    for (std::size_t k = 0; k < strips.size(); ++k) {
        const auto& s = strips[k];
        if (s.p.size() < 2 || s.half <= 2.f) continue;
        const float all = length(s.p), h = s.half;
        for (const bool last : {false, true}) {
            const P at = last ? s.p.back() : s.p.front();
            P o = at - along(s.p, last, (std::min)(1.5f, all)).first;
            if (len(o) < 1e-3f) continue;
            o = o * (1.f / len(o));
            bool mouth = false;
            for (std::size_t i = 0; i < mouths.size(); ++i) {
                const auto& m = mouths[i];
                if (len(at - P{m.x, m.y} - P{m.dy, -m.dx} * (0.5f * (m.ul + m.ur))) >= 2.5f) continue;
                mouth = true;
                in[i] = (std::max)(in[i], (std::min)(h, all));
            }
            if (mouth) {
                ends.push_back({k, last, at, o});
                continue;
            }
            float widest = 0.f, on = 0.f; // of the others there, and of those that go on the same way
            std::vector<std::pair<std::size_t, bool>> next;
            for (std::size_t j = 0; j < strips.size(); ++j) {
                const auto& w = strips[j];
                if (j == k || w.p.size() < 2) continue;
                for (const bool b : {false, true}) {
                    const P q = b ? w.p.back() : w.p.front();
                    if (len(q - at) > 0.6f) continue;
                    widest = (std::max)(widest, w.half);
                    const P d = along(w.p, b, 2.f).first - q;
                    if (dot(d, o) > 0.75f * len(d)) next.push_back({j, b}), on = (std::max)(on, w.half);
                }
            }
            if (widest <= 0.f || widest > h - 0.4f) continue;
            ends.push_back({k, last, at, o});
            const P n{o.y, -o.x};
            std::vector<PlatePt> f{at - o * 0.5f - n * h, at - n * h};
            if (next.empty()) {
                const float w = (std::max)(h - widest, 0.3f * h);
                f.push_back(at + o * widest - n * w);
                f.push_back(at + o * widest + n * w);
            } else {
                float l = (std::clamp)(2.5f * (h - on), 2.f, 12.f);
                for (const auto& [j, b] : next) l = (std::min)(l, length(strips[j].p));
                P lo{}, hi{};
                float ulo = 1e9f, uhi = -1e9f;
                for (const auto& [j, b] : next) {
                    const auto [c, d] = along(strips[j].p, b, l);
                    for (const float sd : {-1.f, 1.f}) {
                        const P q = c + P{d.y, -d.x} * (sd * strips[j].half);
                        const float u = dot(q - at, n);
                        if (u < ulo) ulo = u, lo = q;
                        if (u > uhi) uhi = u, hi = q;
                    }
                }
                f.push_back(lo);
                f.push_back(hi);
            }
            f.push_back(at + n * h);
            f.push_back(at - o * 0.5f + n * h);
            fills.push_back(std::move(f));
        }
    }
    return ends;
}

// The streets as a field of distances: under 0 is asphalt. out[i]: how far road i is drawn on past its mouth.
static bool draw(const std::vector<PlateMouth>& mouths, const std::vector<PlateStrip>& strips, const std::vector<std::vector<PlatePt>>& fills, float seal,
                 const std::vector<float>& out, const std::vector<float>& in, const std::vector<FlatEnd>& ends, PlateDisc isle,
                 const std::vector<std::vector<PlatePt>>& cuts, Grid& g) {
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
    for (std::size_t k = 0; k < strips.size(); ++k) {
        const auto& s = strips[k];
        const float all = length(s.p);
        float run = 0.f;
        for (std::size_t i = 1; i < s.p.size(); ++i) {
            const P a = s.p[i - 1], b = s.p[i];
            const float l = len(b - a);
            const FlatEnd* cut[2] = {nullptr, nullptr};
            for (const auto& e : ends)
                if (e.strip == k && (e.last ? all - run - l : run) < s.half) cut[e.last ? 1 : 0] = &e;
            run += l;
            g.over({(std::min)(a.x, b.x), (std::min)(a.y, b.y)}, {(std::max)(a.x, b.x), (std::max)(a.y, b.y)}, s.half + reach, [&](P q, float& v) {
                float d = seg(q, a, b) - s.half;
                for (const auto* e : cut)
                    if (e) d = (std::max)(d, dot(q - e->at, e->out));
                v = (std::min)(v, d);
            });
        }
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
    for (const auto& f : cuts) {
        if (f.size() < 3) continue;
        P a{1e9f, 1e9f}, b{-1e9f, -1e9f};
        for (const auto& q : f) a = {(std::min)(a.x, q.x), (std::min)(a.y, q.y)}, b = {(std::max)(b.x, q.x), (std::max)(b.y, q.y)};
        g.over(a, b, reach, [&](P q, float& v) {
            float dm = 1e9f;
            for (std::size_t i = 0, j = f.size() - 1; i < f.size(); j = i++) dm = (std::min)(dm, seg(q, f[i], f[j]));
            v = (std::max)(v, inside(f, q) ? dm : -dm);
        });
    }
    if (!cuts.empty())
        for (const auto& s : strips)
            for (std::size_t i = 1; i < s.p.size() && s.over; ++i) {
                const P a = s.p[i - 1], b = s.p[i];
                g.over({(std::min)(a.x, b.x), (std::min)(a.y, b.y)}, {(std::max)(a.x, b.x), (std::max)(a.y, b.y)}, s.half + reach,
                       [&](P q, float& v) { v = (std::min)(v, seg(q, a, b) - s.half); });
            }
    if (isle.r > 0.f)
        g.over({isle.x, isle.y}, {isle.x, isle.y}, isle.r + reach, [&](P q, float& v) { v = (std::max)(v, isle.r - len(q - P{isle.x, isle.y})); });
    // (the rim of the picture is outside)
    for (int x = 0; x < g.w; ++x) g.d[g.k(x, 0)] = g.d[g.k(x, g.h - 1)] = 1.f;
    for (int y = 0; y < g.h; ++y) g.d[g.k(0, y)] = g.d[g.k(g.w - 1, y)] = 1.f;
    for (auto& v : g.d)
        if (std::fabs(v) < 1e-4f) v = 1e-4f;
    return true;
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

void plate_even(std::vector<PlatePt>& v) {
    const std::vector<PlatePt> was = v;
    const auto far_off = [&](P q) { // from the kerb as it was
        float d = 1e9f;
        for (std::size_t j = 1; j < was.size(); ++j) d = (std::min)(d, seg(q, was[j - 1], was[j]));
        return d;
    };
    for (std::size_t round = 0; round < was.size() && v.size() > 4; ++round) {
        // the worst one first
        std::size_t at = 0;
        float worst = 0.06f;
        for (std::size_t j = 2; j + 1 < v.size(); ++j) {
            const P a = v[j - 1] - v[j - 2], b = v[j] - v[j - 1], c = v[j + 1] - v[j];
            const float l = len(b);
            if (l > 3.f || len(a) < 0.02f || l < 0.02f || len(c) < 0.02f) continue;
            const float t0 = std::atan2(cross(a, b), dot(a, b)), t1 = std::atan2(cross(b, c), dot(b, c));
            const float least = (std::min)(std::fabs(t0), std::fabs(t1)), off = l * std::sin((std::min)(least, 1.5f));
            if (t0 * t1 >= 0.f || least < 0.2f || off <= worst || off > 0.6f) continue;
            if (far_off((v[j - 1] + v[j]) * 0.5f) > 0.3f) continue;
            worst = off, at = j;
        }
        if (!at) break;
        v[at - 1] = (v[at - 1] + v[at]) * 0.5f;
        v.erase(v.begin() + static_cast<std::ptrdiff_t>(at));
    }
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
                       float seal, float hole_min, PlateDisc isle, const std::vector<std::vector<PlatePt>>& cuts) {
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
    std::vector<std::vector<PlatePt>> filled = fills;
    std::vector<float> in(n, 0.5f);
    const auto ends = street_ends(mouths, strips, filled, in);
    // Each road drawn on past its mouth until its end shows on the outline: that is where it goes round the crossing.
    struct Round {
        Grid g;
        std::vector<std::vector<P>> loops;
        std::size_t big = 0;
        std::vector<std::size_t> cap;
        std::vector<float> out;
    };
    const auto go_round = [&](std::vector<float> out, Round& r) {
        r.cap.assign(n, 0);
        for (int round = 0;; ++round) {
            if (!draw(mouths, strips, filled, seal, out, in, ends, isle, cuts, r.g)) {
                res.why = "too big";
                return false;
            }
            r.loops = outlines(r.g);
            r.big = 0;
            for (std::size_t i = 1; i < r.loops.size(); ++i)
                if (area(r.loops[i]) > area(r.loops[r.big])) r.big = i;
            if (r.loops.empty() || area(r.loops[r.big]) <= 0.f) {
                res.why = "no outline";
                return false;
            }
            const auto& rim = r.loops[r.big];
            bool all = true;
            for (std::size_t i = 0; i < n; ++i) {
                const P q = ms[i].mid + ms[i].d * out[i];
                float dist = 1e9f;
                for (std::size_t k = 0; k < rim.size(); ++k)
                    if (const float d = len(rim[k] - q); d < dist) dist = d, r.cap[i] = k;
                if (dist > 0.5f) out[i] += 5.f, all = false;
            }
            if (all) break;
            if (round == 9) {
                res.why = "a road inside the outline";
                for (std::size_t i = 0; i < n; ++i)
                    if (out[i] > 30.f) res.lost = static_cast<int>(i);
                return false;
            }
        }
        r.out = std::move(out);
        return true;
    };
    // the kerbs between the roads as the outline has them
    struct Kerbs {
        std::vector<int> order;
        std::vector<std::vector<P>> corner;
        std::vector<char> open, off_a, off_b;
        float gain = 0.f; // m2 of street that only shows once a road is drawn further out
    };
    const auto kerbs_of = [&](const Round& r, Kerbs& K, std::vector<char>& further) {
        const auto& rim = r.loops[r.big];
        const auto& cap = r.cap;
        const std::size_t N = rim.size();
        std::vector<int> at(n);
        for (std::size_t i = 0; i < n; ++i) at[i] = static_cast<int>(i);
        std::sort(at.begin(), at.end(), [&](int a, int b) { return cap[static_cast<std::size_t>(a)] < cap[static_cast<std::size_t>(b)]; });
        K.order = at;
        K.off_a.assign(n, 0), K.off_b.assign(n, 0);
        std::vector<std::pair<std::size_t, std::vector<P>>> other; // (corner, its kerb from where it leaves the two roads' edges)
        for (std::size_t i = 0; i < n; ++i) {
            const auto a = static_cast<std::size_t>(at[i]), b = static_cast<std::size_t>(at[(i + 1) % n]);
            const P La = ms[a].L, Rb = ms[b].R;
            // from the end of one round to the end of the next: where that passes the two edges
            const std::size_t steps = (cap[b] + N - cap[a] - 1) % N + 1;
            const auto rk = [&](std::size_t k) { return rim[(cap[a] + k) % N]; };
            std::size_t kl = 0, kr = 0;
            float dl = 1e9f, dr = 1e9f;
            for (std::size_t k = 0; k <= steps; ++k)
                if (const float d = len(rk(k) - La); d < dl) dl = d, kl = k;
            for (std::size_t k = kl; k <= steps; ++k)
                if (const float d = len(rk(k) - Rb); d < dr) dr = d, kr = k;
            std::vector<P> c{La, Rb};
            if (dl < 3.f && dr < 3.f && kr > kl + 1) {
                std::vector<P> v;
                for (std::size_t k = kl; k <= kr; ++k)
                    if (const P q = rk(k); len(q - La) > 0.2f && len(q - Rb) > 0.2f) v.push_back(q);
                v.insert(v.begin(), La);
                v.push_back(Rb);
                c = simple(v, 0.03f);
            }
            // A mouth's corner under another street's asphalt: the kerb leaves that road's edge further out, past its mouth.
            if (n > 1 && (dl > 1.f || dr > 1.f)) {
                const auto leaves = [&](std::size_t road, P from, float sg, std::size_t& kk, float& ss) { // (sg: out from the edge, right of the road +)
                    const P d = ms[road].d;
                    bool found = false;
                    for (std::size_t k = 0; k <= steps; ++k) {
                        const P q = rk(k) - from;
                        const float s = dot(q, d);
                        if (std::fabs(cross(d, q)) > 0.3f || s < -0.5f || s > r.out[road] - 0.4f || (found && s >= ss)) continue;
                        found = true, ss = s, kk = k;
                    }
                    if (!found) { // (closed against its neighbour as far as it is drawn: from its end's corner)
                        const P end = from + d * r.out[road];
                        float best = 2.5f;
                        for (std::size_t k = 0; k <= steps; ++k)
                            if (const float l = len(rk(k) - end); l < best) best = l, found = true, ss = r.out[road], kk = k;
                    }
                    // (not seen on the outline: worth another round only where a street does run beside that edge there)
                    for (const float t : {2.f, 3.5f, 5.f, 8.f}) {
                        const P q = from + d * t + P{d.y, -d.x} * (sg * 0.8f);
                        for (const auto& s : strips)
                            for (std::size_t j = 1; j < s.p.size() && !found && !further[road]; ++j) { // (beside it, not past its end)
                                const P a0 = s.p[j - 1], e = s.p[j] - a0;
                                const float l = len(e), at_ = dot(q - a0, e);
                                further[road] = l > 0.05f && at_ >= 0.f && at_ <= l * l && std::fabs(cross(e, q - a0)) < s.half * l;
                            }
                    }
                    return found;
                };
                std::size_t k1 = kl, k2 = kr;
                float s1 = 0.f, s2 = 0.f;
                const bool one = dl <= 1.f || leaves(a, La, -1.f, k1, s1), two = dr <= 1.f || leaves(b, Rb, 1.f, k2, s2);
                if (one && two && k2 > k1 + 1) {
                    std::vector<P> v{La + ms[a].d * (std::max)(0.f, s1)};
                    for (std::size_t k = k1 + 1; k < k2; ++k) v.push_back(rk(k));
                    v.push_back(Rb + ms[b].d * (std::max)(0.f, s2));
                    v = simple(v, 0.03f);
                    if (len(v.front() - La) > 0.05f) v.insert(v.begin(), La);
                    if (len(v.back() - Rb) > 0.05f) v.push_back(Rb);
                    other.push_back({i, std::move(v)});
                }
            }
            // side by side, no more than a line between them: no kerb there
            float run = 0.f;
            for (std::size_t k = 1; k < c.size(); ++k) run += len(c[k] - c[k - 1]);
            float bulge = 0.f;
            for (const auto& q : c) bulge = (std::max)(bulge, seg(q, La, Rb));
            const float apart = cross(ms[a].d, Rb - La);
            const float width = (std::max)(mouths[a].ur - mouths[a].ul, mouths[b].ur - mouths[b].ul); // (or one over the other)
            const bool side = dot(ms[a].d, ms[b].d) > 0.7f && apart < 2.f * seal + 0.8f && apart > -1.f - width && bulge < 1.5f && run < len(Rb - La) + 2.f;
            if (side) c = {La, Rb};
            K.open.push_back(side);
            K.corner.push_back(std::move(c));
        }
        // those taken that give back a street's own ground (none that is there already, nothing that is no street)
        const auto whole = [&](std::size_t with, const std::vector<P>* c2) {
            std::vector<P> all;
            for (std::size_t i = 0; i < n; ++i) {
                all.push_back(ms[static_cast<std::size_t>(at[i])].R);
                for (const auto& q : c2 && i == with ? *c2 : K.corner[i])
                    if (len(q - all.back()) > 0.03f) all.push_back(q);
            }
            return all;
        };
        for (auto& [i, c2] : other) {
            if (crosses_itself(whole(i, &c2))) continue;
            const auto now = whole(i, nullptr);
            std::vector<P> between = c2; // (what lies between the two kerbs)
            between.insert(between.end(), K.corner[i].rbegin(), K.corner[i].rend());
            P lo{1e9f, 1e9f}, hi{-1e9f, -1e9f};
            for (const auto& q : between) lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)}, hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
            int street = 0, bare = 0, less = 0, rid = 0;
            for (float y = lo.y; y <= hi.y; y += Grid::kC)
                for (float x = lo.x; x <= hi.x; x += Grid::kC) {
                    const P q{x, y};
                    if (!inside(between, q)) continue;
                    const bool had = inside(now, q);
                    bool own = false, way = false; // (a road's own past its mouth; a street's of the crossing)
                    for (std::size_t m = 0; m < n && !own; ++m) {
                        const P v = q - P{mouths[m].x, mouths[m].y};
                        const float u = cross(v, ms[m].d);
                        own = dot(v, ms[m].d) > 0.f && u > mouths[m].ul && u < mouths[m].ur;
                    }
                    for (std::size_t s = 0; s < strips.size() && !own && !way; ++s)
                        for (std::size_t j = 1; j < strips[s].p.size() && !way; ++j) way = seg(q, strips[s].p[j - 1], strips[s].p[j]) < strips[s].half;
                    if (!own && !had) ++(way ? street : bare);
                    if (!own && had) ++(way ? less : rid); // (what was no street is none to lose)
                }
            constexpr float kA = Grid::kC * Grid::kC;
            if (static_cast<float>(street + rid) * kA < 3.f || (street + rid) * 2 < bare * 3 || static_cast<float>(less) * kA > 2.f) continue;
            K.gain += static_cast<float>(street + rid) * kA;
            const auto runs_out = [](P d, P e) { return dot(d, e) > 0.04f && std::fabs(cross(d, e)) < 0.02f; };
            K.off_a[i] = runs_out(ms[static_cast<std::size_t>(at[i])].d, c2[1] - c2[0]);
            K.off_b[i] = runs_out(ms[static_cast<std::size_t>(at[(i + 1) % n])].d, c2[c2.size() - 2] - c2.back());
            K.open[i] = 0;
            K.corner[i] = std::move(c2);
        }
        // straight across from one mouth to the other with asphalt on both sides (a road that comes in along a roundabout, two
        // that leave over each other): no kerb is there
        for (std::size_t i = 0; i < n; ++i) {
            if (K.corner[i].size() != 2 || K.open[i]) continue;
            const P a = K.corner[i][0], b = K.corner[i][1];
            const float l = len(b - a);
            if (l < 1.f) continue;
            const P d = (b - a) * (1.f / l), off = P{d.y, -d.x} * 0.6f;
            const auto paved = [&](P q) {
                const int x = static_cast<int>(std::lround((q.x - r.g.x0) / Grid::kC)), y = static_cast<int>(std::lround((q.y - r.g.y0) / Grid::kC));
                return x >= 0 && y >= 0 && x < r.g.w && y < r.g.h && r.g.d[r.g.k(x, y)] < 0.f;
            };
            int left = 0, right = 0;
            constexpr int kAt = 24;
            for (int k = 0; k < kAt; ++k) {
                const P q = a + d * (0.4f + (l - 0.8f) * static_cast<float>(k) / static_cast<float>(kAt - 1));
                left += paved(q - off) ? 1 : 0, right += paved(q + off) ? 1 : 0;
            }
            if ((std::min)(left, right) * 5 >= kAt * 3) K.open[i] = 1;
        }
    };
    Round best;
    Kerbs K;
    std::vector<char> further(n, 0);
    if (!go_round(std::vector<float>(n, 5.f), best)) return res;
    kerbs_of(best, K, further);
    {
        std::vector<float> out = best.out;
        for (int more = 0; more < 2 && std::any_of(further.begin(), further.end(), [](char f) { return f != 0; }); ++more) {
            for (std::size_t i = 0; i < n; ++i)
                if (further[i] && out[i] < 16.f) out[i] += 5.f;
            Round r;
            Kerbs K2;
            std::vector<char> f2(n, 0);
            const char* why = res.why;
            if (!go_round(out, r)) {
                res.why = why, res.lost = -1;
                break;
            }
            kerbs_of(r, K2, f2);
            out = r.out;
            if (K2.gain > K.gain + 3.f) best = std::move(r), K = std::move(K2);
            further.swap(f2);
        }
    }
    res.order = K.order, res.corner = std::move(K.corner), res.open = std::move(K.open), res.off_a = std::move(K.off_a), res.off_b = std::move(K.off_b);
    for (std::size_t i = 0; i < n; ++i) { // (not the stretch that is a road's own edge)
        auto& c = res.corner[i];
        const std::size_t a = res.off_a[i] ? 1 : 0, b = c.size() - (res.off_b[i] ? 1 : 0);
        if (b < a + 5) continue;
        std::vector<P> part(c.begin() + static_cast<std::ptrdiff_t>(a), c.begin() + static_cast<std::ptrdiff_t>(b));
        plate_even(part);
        part.insert(part.begin(), c.begin(), c.begin() + static_cast<std::ptrdiff_t>(a));
        part.insert(part.end(), c.begin() + static_cast<std::ptrdiff_t>(b), c.end());
        c = std::move(part);
    }
    Grid& g = best.g;
    auto& loops = best.loops;
    std::size_t big = best.big;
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
        if (draw(mouths, strips, filled, seal, std::vector<float>(n, 0.f), in, ends, isle, cuts, f)) {
            const auto fl = outlines(f);
            std::size_t k = 0;
            for (std::size_t i = 1; i < fl.size(); ++i)
                if (area(fl[i]) > area(fl[k])) k = i;
            if (!fl.empty()) res.floor = simple_loop(fl[k], 0.03f);
        }
    }
    // (an island is one inside what is left once the roads are cut at their mouths)
    const auto& ground = res.floor.empty() ? all : res.floor;
    // (most of it, by its ground: one between two roads side by side runs on out past their mouths)
    std::erase_if(res.holes, [&](const std::vector<P>& h) {
        P c0{1e9f, 1e9f}, c1{-1e9f, -1e9f};
        for (const auto& q : h) c0 = {(std::min)(c0.x, q.x), (std::min)(c0.y, q.y)}, c1 = {(std::max)(c1.x, q.x), (std::max)(c1.y, q.y)};
        std::size_t all_ = 0, here = 0;
        for (float y = c0.y; y <= c1.y; y += 0.5f)
            for (float x = c0.x; x <= c1.x; x += 0.5f)
                if (inside(h, {x, y})) ++all_, here += inside(ground, {x, y}) ? 1 : 0;
        return static_cast<float>(here) * 0.25f < hole_min || here * 2 < all_;
    });
    // (no kerb across an island)
    for (std::size_t i = 0; i < n; ++i)
        if (const auto& c = res.corner[i]; c.size() == 2 && !res.open[i])
            for (const auto& h : res.holes) res.open[i] = res.open[i] || inside(h, (c[0] + c[1]) * 0.5f);
    // (islands left out are asphalt)
    res.fx = g.x0, res.fy = g.y0, res.fw = g.w, res.fh = g.h;
    res.field = std::move(g.d);
    res.ok = true;
    return res;
}

std::vector<std::vector<PlatePt>> plate_carve(const std::vector<PlatePt>& rim, const std::function<float(float, float)>& room, float least) {
    std::vector<std::vector<PlatePt>> out;
    if (rim.size() < 3) return out;
    P lo{1e9f, 1e9f}, hi{-1e9f, -1e9f};
    for (const auto& q : rim) lo = {(std::min)(lo.x, q.x), (std::min)(lo.y, q.y)}, hi = {(std::max)(hi.x, q.x), (std::max)(hi.y, q.y)};
    Grid g;
    g.x0 = lo.x - 1.f, g.y0 = lo.y - 1.f;
    g.w = static_cast<int>((hi.x - lo.x + 2.f) / Grid::kC) + 2, g.h = static_cast<int>((hi.y - lo.y + 2.f) / Grid::kC) + 2;
    if (g.w > 800 || g.h > 800) return out;
    g.d.assign(static_cast<std::size_t>(g.w) * static_cast<std::size_t>(g.h), -1.f);
    // (turned inside out, so that what closes the gaps of the outside takes the island's thin parts away)
    for (int y = 0; y < g.h; ++y)
        for (int x = 0; x < g.w; ++x) {
            const P q = g.at(x, y);
            float dm = 1e9f;
            for (std::size_t i = 0, j = rim.size() - 1; i < rim.size(); j = i++) dm = (std::min)(dm, seg(q, rim[i], rim[j]));
            g.d[g.k(x, y)] = inside(rim, q) ? (std::min)(dm, room(q.x, q.y)) : -dm;
        }
    close_gaps(g, 0.35f);
    for (auto& v : g.d) {
        v = -v;
        if (std::fabs(v) < 1e-4f) v = 1e-4f;
    }
    for (const auto& l : outlines(g))
        if (area(l) >= least) out.push_back(simple_loop(l, 0.03f));
    return out;
}

} // namespace omsi::editor
