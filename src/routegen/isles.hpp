#pragma once
// The bare ground shut in between carriageways (a forecourt's road and the street it leaves and comes back to, a slip road's
// wedge): where it is, off plain numbers, and its plate. Gen::add_isles (route_map_gen_isles.inc.cpp) puts it on the map.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <vector>

#include "routegen/graph.hpp"

namespace omsi::routegen::isles {

constexpr double kCoarse = 1.0, kFine = 0.5;
constexpr double kUnder = -0.05; // its edge lies that much under the paving round it: no gap between the two

struct Grid {
    V2d o;            // its first point
    double st = 1;
    int w = 0, h = 0;
    std::vector<float> f; // metres from the paving round it, negative on it
    [[nodiscard]] std::size_t at(int x, int y) const { return static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x); }
    [[nodiscard]] V2d p(int x, int y) const { return {o.x + x * st, o.y + y * st}; }
};
struct Piece {
    std::vector<std::array<int, 2>> at; // its points of the coarse grid
    double deep = 0;                    // the farthest of them from any paving
    V2d c;                              // their mean
};
// What is shut in: all of it over `least` from the paving, none of it at the grid's rim.
inline std::vector<Piece> shut_in(const Grid& g, double least = 0.1) {
    std::vector<Piece> out;
    std::vector<char> seen(g.f.size(), 0);
    std::vector<std::array<int, 2>> go;
    for (int y = 0; y < g.h; ++y)
        for (int x = 0; x < g.w; ++x) {
            if (seen[g.at(x, y)] || g.f[g.at(x, y)] <= least) continue;
            Piece p;
            bool rim = false;
            go.assign(1, {x, y}), seen[g.at(x, y)] = 1;
            while (!go.empty()) {
                const auto [a, b] = go.back();
                go.pop_back(), p.at.push_back({a, b});
                p.deep = (std::max)(p.deep, static_cast<double>(g.f[g.at(a, b)])), p.c = p.c + g.p(a, b);
                rim = rim || a == 0 || b == 0 || a + 1 == g.w || b + 1 == g.h;
                for (const auto& [i, j] : {std::array{a + 1, b}, {a - 1, b}, {a, b + 1}, {a, b - 1}})
                    if (i >= 0 && j >= 0 && i < g.w && j < g.h && !seen[g.at(i, j)] && g.f[g.at(i, j)] > least) seen[g.at(i, j)] = 1, go.push_back({i, j});
            }
            if (rim) continue;
            p.c = p.c * (1.0 / static_cast<double>(p.at.size()));
            out.push_back(std::move(p));
        }
    return out;
}

struct Corner {
    V2d p;
    double z = 0;
    double row = 0; // the grid's row it is on: for its picture
};
struct Plate {
    std::vector<std::array<Corner, 3>> top; // against the clock, seen from above
    std::vector<std::array<Corner, 2>> rim; // its edge, the plate to the left as one goes from the first to the second
    double area = 0, steep = 0;             // m2; the steepest of it, metres a metre
};
// g: the fine grid, all round the piece that has `in` in it. edge(p): the height of the paving beside it. Flush with that all
// round, and as even as can be between.
inline Plate plate_of(const Grid& g, V2d in, const std::function<double(V2d)>& edge) {
    Plate o;
    std::vector<char> mine(g.f.size(), 0);
    std::vector<std::array<int, 2>> go;
    const int sx = static_cast<int>(std::lround((in.x - g.o.x) / g.st)), sy = static_cast<int>(std::lround((in.y - g.o.y) / g.st));
    if (sx < 1 || sy < 1 || sx + 1 >= g.w || sy + 1 >= g.h || g.f[g.at(sx, sy)] <= kUnder) return o;
    go.push_back({sx, sy}), mine[g.at(sx, sy)] = 1;
    std::vector<std::array<int, 2>> all;
    while (!go.empty()) {
        const auto [a, b] = go.back();
        go.pop_back(), all.push_back({a, b});
        for (const auto& [i, j] : {std::array{a + 1, b}, {a - 1, b}, {a, b + 1}, {a, b - 1}}) {
            if (i < 1 || j < 1 || i + 1 >= g.w || j + 1 >= g.h) return o; // (it goes on past the grid)
            if (!mine[g.at(i, j)] && g.f[g.at(i, j)] > kUnder) mine[g.at(i, j)] = 1, go.push_back({i, j});
        }
    }
    std::vector<double> z(g.f.size(), 0);
    std::vector<char> has(g.f.size(), 0); // 1 as the paving beside it, 2 between
    double sum = 0;
    int n = 0;
    for (const auto& [a, b] : all)
        for (int j = -1; j <= 1; ++j)
            for (int i = -1; i <= 1; ++i)
                if (const auto q = g.at(a + i, b + j); !has[q] && (g.f[q] < g.st * 1.01)) has[q] = 1, sum += z[q] = edge(g.p(a + i, b + j)), ++n;
    if (!n) return o;
    std::vector<std::array<int, 2>> inner;
    for (const auto& [a, b] : all)
        if (const auto q = g.at(a, b); !has[q]) has[q] = 2, z[q] = sum / n, inner.push_back({a, b});
    for (int pass = 0; pass < 200; ++pass) {
        double most = 0;
        for (const auto& [a, b] : inner) {
            double s = 0;
            int m = 0;
            for (const auto& [i, j] : {std::array{a + 1, b}, {a - 1, b}, {a, b + 1}, {a, b - 1}})
                if (has[g.at(i, j)]) s += z[g.at(i, j)], ++m;
            const double by = m ? 1.7 * (s / m - z[g.at(a, b)]) : 0;
            z[g.at(a, b)] += by, most = (std::max)(most, std::fabs(by));
        }
        if (most < 0.0005) break;
    }
    std::vector<char> done(g.f.size(), 0); // squares
    for (const auto& [a, b] : all)
        for (int j = -1; j <= 0; ++j)
            for (int i = -1; i <= 0; ++i) {
                const int x = a + i, y = b + j;
                if (done[g.at(x, y)]) continue;
                done[g.at(x, y)] = 1;
                const std::array<std::array<int, 2>, 4> c{{{x, y}, {x + 1, y}, {x + 1, y + 1}, {x, y + 1}}};
                std::vector<Corner> v;
                std::vector<char> cut;
                for (std::size_t k = 0; k < 4; ++k) {
                    const auto &q = c[k], &r = c[(k + 1) % 4];
                    const auto qi = g.at(q[0], q[1]), ri = g.at(r[0], r[1]);
                    if (mine[qi]) v.push_back({g.p(q[0], q[1]), z[qi], static_cast<double>(q[1])}), cut.push_back(0);
                    if (mine[qi] == mine[ri]) continue;
                    const double fa = g.f[qi] - kUnder, fb = g.f[ri] - kUnder;
                    const double t = (fa > 0) == (fb > 0) ? 0.5 : (std::clamp)(fa / (fa - fb), 0.02, 0.98); // (another piece's point beside it)
                    const double zq = has[qi] ? z[qi] : z[ri], zr = has[ri] ? z[ri] : zq;
                    v.push_back({g.p(q[0], q[1]) + (g.p(r[0], r[1]) - g.p(q[0], q[1])) * t, zq + (zr - zq) * t, q[1] + (r[1] - q[1]) * t}), cut.push_back(1);
                }
                for (std::size_t k = 1; k + 1 < v.size(); ++k) {
                    const double ar = cross(v[k].p - v[0].p, v[k + 1].p - v[0].p) * 0.5;
                    if (std::fabs(ar) < 1e-7) continue;
                    o.top.push_back({v[0], v[k], v[k + 1]}), o.area += std::fabs(ar);
                }
                for (std::size_t k = 0; k < v.size(); ++k)
                    if (const auto& w = v[(k + 1) % v.size()]; cut[k] && cut[(k + 1) % v.size()] && len(w.p - v[k].p) > 1e-4 && !mine[g.at(x, y)] + !mine[g.at(x + 1, y)] + !mine[g.at(x + 1, y + 1)] + !mine[g.at(x, y + 1)] > 0) {
                        // (from where it leaves the plate to where it comes back)
                        bool side = false;
                        for (std::size_t m = 0; m < 4; ++m)
                            if (const V2d q = g.p(c[m][0], c[m][1]); !mine[g.at(c[m][0], c[m][1])] && cross(w.p - v[k].p, q - v[k].p) < 0) side = true;
                        if (side) o.rim.push_back({v[k], w});
                    }
            }
    for (const auto& [a, b] : all)
        for (const auto& [i, j] : {std::array{a + 1, b}, {a, b + 1}})
            if (mine[g.at(i, j)]) o.steep = (std::max)(o.steep, std::fabs(z[g.at(i, j)] - z[g.at(a, b)]) / g.st);
    return o;
}

} // namespace omsi::routegen::isles
