#pragma once
// The ground pressed down under what is paved: a tile's heights are a grid, and between its points they come through whatever
// lies lower there. What needs no map to be tried out; Gen::press_crossings (route_map_gen_press.inc.cpp) does it.
#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "routegen/graph.hpp"

namespace omsi::routegen::press {

constexpr double kClear = 0.08; // the ground stays this far under a crossing's surface
constexpr double kDeep = 3.0;   // more than this over it is another street's ground, up on a wall: that crossing is left alone
constexpr int kPasses = 16;

struct Point {
    V2d p;
    double z = 0; // the ground is no higher than this
};
// How high the ground is in a square of the grid, whichever way it is cut into two triangles, and what each of its corners
// (x y, x+1 y, x y+1, x+1 y+1) has to do with it.
struct Surface {
    double z = 0;
    std::array<double, 4> w{};
};
[[nodiscard]] inline Surface surface(const std::array<double, 4>& h, double u, double v) {
    const std::array<double, 4> one = u >= v ? std::array<double, 4>{1 - u, u - v, 0, v} : std::array<double, 4>{1 - v, 0, v - u, u};
    const std::array<double, 4> two = u + v <= 1 ? std::array<double, 4>{1 - u - v, u, v, 0} : std::array<double, 4>{0, 1 - v, 1 - u, u + v - 1};
    Surface a{0, one}, b{0, two};
    for (std::size_t i = 0; i < 4; ++i) a.z += h[i] * one[i], b.z += h[i] * two[i];
    return a.z >= b.z ? a : b;
}
// How much each corner goes down for the ground there to be `over` lower, all of them together as little as can be.
[[nodiscard]] inline std::array<double, 4> shares(const Surface& s, double over) {
    double sum = 0;
    for (const double w : s.w) sum += w * w;
    std::array<double, 4> o{};
    for (std::size_t i = 0; i < 4; ++i) o[i] = over * s.w[i] / sum;
    return o;
}
// The points of a piece of paving the ground must stay under, no more than `step` apart.
inline void points_of(const Point& a, const Point& b, const Point& c, double step, std::vector<Point>& out) {
    const double longest = (std::max)({len(b.p - a.p), len(c.p - b.p), len(a.p - c.p)});
    const int n = (std::clamp)(static_cast<int>(std::ceil(longest / step)), 1, 60);
    for (int i = 0; i <= n; ++i)
        for (int j = 0; i + j <= n; ++j) {
            const double s = static_cast<double>(i) / n, t = static_cast<double>(j) / n;
            out.push_back({a.p + (b.p - a.p) * s + (c.p - a.p) * t, a.z + (b.z - a.z) * s + (c.z - a.z) * t});
        }
}
// One time over all of them. look(i, h, u, v): the corners round the i-th one and where in their square it is (false: none
// there); lower(i, corner, by). Returns how many the ground was over.
template <class Look, class Lower> int pass(const std::vector<Point>& v, Look&& look, Lower&& lower) {
    int hit = 0;
    for (std::size_t i = 0; i < v.size(); ++i) {
        std::array<double, 4> h{};
        double a = 0, b = 0;
        if (!look(i, h, a, b)) continue;
        const Surface s = surface(h, a, b);
        const double over = s.z - v[i].z;
        if (!(over > 0.005)) continue;
        ++hit;
        const auto by = shares(s, over);
        for (int k = 0; k < 4; ++k)
            if (by[static_cast<std::size_t>(k)] > 0) lower(i, k, by[static_cast<std::size_t>(k)]);
    }
    return hit;
}

inline double sheet_over(const std::vector<double>& corner, const SheetPoint& p) { // how much more than p.z it is there
    const double w[4] = {(1 - p.u) * (1 - p.v), p.u * (1 - p.v), (1 - p.u) * p.v, p.u * p.v};
    double z = -p.z;
    for (std::size_t i = 0; i < 4; ++i) z += w[i] * corner[static_cast<std::size_t>(p.c[i])];
    return z;
}

// The sheets of water of the tiles are bent between their corners (SheetPoint): from a harbour to a brook up the hill behind
// it one passes high over the streets between the two, and the ground there was brought up over them to keep them dry. No
// higher than `dry` has it: the tile's higher corners come down, its lowest stays. Returns whether any did.
inline bool sheets_under(std::vector<double>& corner, const std::vector<char>& fixed, const std::vector<SheetPoint>& dry) {
    const auto shares_of = [](const SheetPoint& p) { return std::array<double, 4>{(1 - p.u) * (1 - p.v), p.u * (1 - p.v), (1 - p.u) * p.v, p.u * p.v}; };
    const auto over = [&](const SheetPoint& p) { return sheet_over(corner, p); };
    std::vector<std::pair<double, std::size_t>> by;
    for (std::size_t i = 0; i < dry.size(); ++i)
        if (const double o = over(dry[i]); o > 0.01) by.push_back({-o, i});
    std::sort(by.begin(), by.end()); // (the worst first: most of the others are well with it)
    bool any = false;
    for (int pass = 0; pass < 40; ++pass) {
        bool hit = false;
        for (const auto& [_, i] : by) {
            const SheetPoint& p = dry[i];
            const double o = over(p);
            if (o <= 0.01) continue;
            const auto w = shares_of(p);
            double low = 1e18, sum = 0;
            for (const int c : p.c) low = (std::min)(low, corner[static_cast<std::size_t>(c)]);
            const auto room = [&](std::size_t k) {
                const auto c = static_cast<std::size_t>(p.c[k]);
                return fixed[c] ? 0.0 : corner[c] - low;
            };
            for (std::size_t k = 0; k < 4; ++k) sum += w[k] * w[k] * room(k);
            if (sum < 1e-6) continue; // (level: as low as it goes)
            std::array<double, 4> by_{};
            for (std::size_t k = 0; k < 4; ++k) by_[k] = (std::min)(room(k), o / sum * w[k] * room(k));
            for (std::size_t k = 0; k < 4; ++k) corner[static_cast<std::size_t>(p.c[k])] -= by_[k], hit = hit || by_[k] > 1e-4;
        }
        any = any || hit;
        if (!hit) break;
    }
    return any;
}

} // namespace omsi::routegen::press
