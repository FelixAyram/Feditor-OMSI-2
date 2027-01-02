#pragma once
// Where streets cross a railway on the level the street comes to the railway's height, not the railway to the street's: a
// train takes no bump. The heights of both there, off plain lines. Gen::at_the_rails (route_map_gen_rail.inc.cpp).
#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <utility>
#include <vector>

#include "routegen/graph.hpp"

namespace omsi::routegen::raillevel {

struct Pin {
    V2d p;
    double z = 0;
};
// A railway's splines lie that much under the street's where they cross: its rails' heads (0.15 over their spline, which is
// 0.06 over its ground) even with the panels between them (0.12 over the street's spline, crossing_gear.cpp). They stood 9 cm out.
constexpr double kSunk = 0.087;
// No railway climbs faster (a tram, a rack railway and a monorail do). The measured ground does: the bank of a bridge over the
// tracks, which a siding beside it went up and down, 6 m of it at 21 %.
constexpr double kClimb = 0.04;
// How much each point of a line goes down for that, none where `held` (on its own bridge: let go from it as fast).
[[nodiscard]] inline std::vector<double> cut_through(const std::vector<double>& z, double step, const std::vector<bool>& held) {
    const std::size_t n = z.size();
    std::vector<double> low = z, room(n, 1e9), down(n, 0.0);
    for (std::size_t i = 0; i < n; ++i)
        if (i < held.size() && held[i]) room[i] = 0;
    for (std::size_t i = 1; i < n; ++i) low[i] = (std::min)(low[i], low[i - 1] + kClimb * step), room[i] = (std::min)(room[i], room[i - 1] + kClimb * step);
    for (std::size_t i = n; i-- > 1;) low[i - 1] = (std::min)(low[i - 1], low[i] + kClimb * step), room[i - 1] = (std::min)(room[i - 1], room[i] + kClimb * step);
    for (std::size_t i = 0; i < n; ++i) down[i] = (std::min)(z[i] - low[i], room[i]);
    return down;
}

// The height of a track no line runs on (a yard's, a siding), points `step` metres apart: the ground's, no steeper than a railway
// climbs, without its bumps, and level with the streets it crosses. street: those, by point, and how high the track is there.
[[nodiscard]] inline std::vector<double> yard_track(std::vector<double> z, double step, const std::vector<std::pair<int, double>>& street) {
    const int n = static_cast<int>(z.size());
    const auto down = cut_through(z, step, {});
    for (int i = 0; i < n; ++i) z[static_cast<std::size_t>(i)] -= down[static_cast<std::size_t>(i)];
    std::vector<double> even(z.size());
    const int reach = (std::max)(1, static_cast<int>(12 / step));
    for (int i = 0; i < n; ++i) {
        const int r = (std::min)({reach, i, n - 1 - i}); // (as far to one side as to the other: its ends stay)
        double s = 0;
        for (int k = i - r; k <= i + r; ++k) s += z[static_cast<std::size_t>(k)];
        even[static_cast<std::size_t>(i)] = s / (2 * r + 1);
    }
    const int let = static_cast<int>(50 / step);
    z = even;
    for (int i = 0; i < n; ++i) {
        double s = 0, w = 0, most = 0;
        for (const auto& [at, high] : street) {
            if (std::abs(at - i) > let || std::fabs(high - even[static_cast<std::size_t>(at)]) > 1.5) continue; // (a bridge's end beside it)
            const double f = 1.0 - std::abs(at - i) / (let + 1.0), g = f * f * f * f;
            s += (high - even[static_cast<std::size_t>(at)]) * g, w += g, most = (std::max)(most, f);
        }
        if (w > 0) z[static_cast<std::size_t>(i)] += s / w * most * most * (3 - 2 * most);
    }
    return z;
}

constexpr double kFlat = 9, kLet = 45; // as high as the rails that far from them; as the ground is from there on

// The ground along a line, the mean of 120 m each way (the nearer the more): what a railway's bed was made to
inline double bed(const std::vector<V2d>& line, std::size_t seg, double t, const std::function<double(V2d)>& ground) {
    double sum = 0, w = 0;
    const auto add = [&](V2d p, double far_) {
        const double g = std::exp(-far_ * far_ / (2 * 55.0 * 55.0));
        sum += ground(p) * g, w += g;
    };
    const V2d at = line[seg] + (line[seg + 1] - line[seg]) * t;
    add(at, 0);
    for (const int way : {1, -1}) {
        V2d from = at;
        double far_ = 0, next = 10;
        for (auto i = static_cast<std::ptrdiff_t>(way > 0 ? seg + 1 : seg); i >= 0 && i < static_cast<std::ptrdiff_t>(line.size()) && far_ < 120; i += way) {
            const V2d to = line[static_cast<std::size_t>(i)];
            const double l = len(to - from);
            for (; next <= far_ + l && next <= 120; next += 10) add(from + (to - from) * ((next - far_) / l), next);
            far_ += l, from = to;
        }
    }
    return sum / w;
}
// Where the streets meet the rails. Tracks side by side get one height: the street is flat from the first to the last.
inline std::vector<Pin> pins_of(const std::vector<std::vector<V2d>>& streets, const std::vector<std::vector<V2d>>& rails, const std::function<double(V2d)>& ground) {
    std::map<std::pair<int, int>, std::vector<std::pair<std::size_t, std::size_t>>> grid;
    const auto cell = [](V2d p) { return std::pair{static_cast<int>(std::floor(p.x / 50)), static_cast<int>(std::floor(p.y / 50))}; };
    const auto over = [&](V2d a, V2d b, auto&& f) {
        const auto lo = cell({(std::min)(a.x, b.x), (std::min)(a.y, b.y)}), hi = cell({(std::max)(a.x, b.x), (std::max)(a.y, b.y)});
        for (int x = lo.first; x <= hi.first; ++x)
            for (int y = lo.second; y <= hi.second; ++y) f(std::pair{x, y});
    };
    for (std::size_t i = 0; i < rails.size(); ++i)
        for (std::size_t k = 0; k + 1 < rails[i].size(); ++k) over(rails[i][k], rails[i][k + 1], [&](auto c) { grid[c].push_back({i, k}); });
    std::vector<Pin> out;
    for (const auto& s : streets)
        for (std::size_t j = 0; j + 1 < s.size(); ++j) {
            std::vector<std::pair<std::size_t, std::size_t>> near_;
            over(s[j], s[j + 1], [&](auto c) {
                if (const auto it = grid.find(c); it != grid.end()) near_.insert(near_.end(), it->second.begin(), it->second.end());
            });
            std::sort(near_.begin(), near_.end()), near_.erase(std::unique(near_.begin(), near_.end()), near_.end());
            for (const auto& [i, k] : near_) {
                const V2d a = s[j], d = s[j + 1] - a, q = rails[i][k], e = rails[i][k + 1] - q;
                const double x = cross(d, e);
                if (std::fabs(x) < 0.2 * len(d) * len(e) || len(e) < 0.01) continue; // (along it: a street beside the line)
                const double t = cross(q - a, e) / x, u = cross(q - a, d) / x;
                if (t < 0 || t > 1 || u < 0 || u > 1) continue;
                const V2d p = a + d * t;
                if (std::any_of(out.begin(), out.end(), [&](const Pin& o) { return len(o.p - p) < 0.5; })) continue;
                out.push_back({p, bed(rails[i], k, u, ground)});
            }
        }
    std::vector<Pin> even = out;
    for (std::size_t i = 0; i < out.size(); ++i) { // (a few times over: a row of them from one to the next)
        std::vector<std::size_t> go{i}, row;
        std::vector<char> had(out.size(), 0);
        had[i] = 1;
        while (!go.empty()) {
            const auto k = go.back();
            go.pop_back(), row.push_back(k);
            for (std::size_t n = 0; n < out.size(); ++n)
                if (!had[n] && len(out[n].p - out[k].p) < 16) had[n] = 1, go.push_back(n);
        }
        double z = 0;
        for (const auto k : row) z += out[k].z / static_cast<double>(row.size());
        even[i].z = z + kSunk;
    }
    return even;
}
// The ground the streets are laid on, with the rails' height round each pin
inline std::function<double(V2d)> ground_at(std::vector<Pin> pins, std::function<double(V2d)> ground) {
    if (pins.empty()) return ground;
    std::map<std::pair<int, int>, std::vector<Pin>> by;
    for (const auto& p : pins) by[{static_cast<int>(std::floor(p.p.x / kLet)), static_cast<int>(std::floor(p.p.y / kLet))}].push_back(p);
    return [by = std::move(by), ground = std::move(ground)](V2d q) {
        const int x = static_cast<int>(std::floor(q.x / kLet)), y = static_cast<int>(std::floor(q.y / kLet));
        double sum = 0, w = 0, most = 0;
        for (int i = -1; i <= 1; ++i)
            for (int j = -1; j <= 1; ++j)
                if (const auto it = by.find({x + i, y + j}); it != by.end())
                    for (const auto& p : it->second) {
                        const double f = (std::clamp)((kLet - len(p.p - q)) / (kLet - kFlat), 0.0, 1.0), g = f * f * f * f;
                        sum += p.z * g, w += g, most = (std::max)(most, f);
                    }
        if (w <= 0) return ground(q);
        const double m = most * most * (3 - 2 * most);
        return ground(q) * (1 - m) + sum / w * m;
    };
}

} // namespace omsi::routegen::raillevel
