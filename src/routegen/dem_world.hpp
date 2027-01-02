#pragma once
// Which of the two pictures of the whole world's heights a map stands on where its country has measured nothing: the
// Terrarium tiles of zoom 14, or the 30 m of GLO-30 that Mapterhorn has at zoom 12. The first have pits and spikes in many
// a city (2200 m deep in the Jialing at Chongqing), in the second a wide river is as level as it is. Never both in one map:
// there would be a step between them.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <utility>
#include <vector>

namespace omsi::routegen {

struct HeightGrid { // n x n metres, the first row the north
    int n = 0;
    std::vector<float> z;
    [[nodiscard]] bool ok() const { return n > 0 && z.size() == static_cast<std::size_t>(n) * static_cast<std::size_t>(n); }
    [[nodiscard]] double at(int x, int y) const {
        x = (std::clamp)(x, 0, n - 1), y = (std::clamp)(y, 0, n - 1);
        return z[static_cast<std::size_t>(y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(x)];
    }
};

// A map tile x, y cut out of the one `up` zooms above it, as `to` x `to` points.
[[nodiscard]] inline HeightGrid part_of(const HeightGrid& from, int up, int x, int y, int to) {
    HeightGrid o;
    if (!from.ok() || up < 0 || to < 1) return o;
    const int parts = 1 << up;
    const double side = static_cast<double>(from.n) / parts, x0 = (((x % parts) + parts) % parts) * side, y0 = (((y % parts) + parts) % parts) * side;
    o.n = to;
    o.z.resize(static_cast<std::size_t>(to) * static_cast<std::size_t>(to));
    for (int j = 0; j < to; ++j)
        for (int i = 0; i < to; ++i) {
            const double fx = x0 + (i + 0.5) * side / to - 0.5, fy = y0 + (j + 0.5) * side / to - 0.5;
            const int ix = static_cast<int>(std::floor(fx)), iy = static_cast<int>(std::floor(fy));
            const double u = fx - ix, v = fy - iy;
            o.z[static_cast<std::size_t>(j) * static_cast<std::size_t>(to) + static_cast<std::size_t>(i)] =
                static_cast<float>((from.at(ix, iy) * (1 - u) + from.at(ix + 1, iy) * u) * (1 - v) + (from.at(ix, iy + 1) * (1 - u) + from.at(ix + 1, iy + 1) * u) * v);
        }
    return o;
}

// A point nobody has measured: -32768 in Terrarium's pictures (half of them empty round Abasar, in Hungary: a cliff through
// the village). The sea is never that deep near a coast.
inline constexpr float kNoHeight = -12000.f;
[[nodiscard]] inline bool no_height(double z) { return !(z > kNoHeight); }

// Those points get the height of the nearest one that has one, also over the edge to the next picture, and a picture that
// did not come at all (n 0) those round it. How many there were; none is filled when nothing at all is known.
inline std::size_t fill_nothing(std::map<std::pair<int, int>, HeightGrid>& m) {
    int n = 0;
    for (const auto& [k, g] : m) n = (std::max)(n, g.ok() ? g.n : 0);
    if (!n) return 0;
    std::vector<std::pair<HeightGrid*, const std::pair<int, int>*>> all;
    std::map<std::pair<int, int>, int> at;
    std::size_t holes = 0;
    for (auto& [k, g] : m) {
        if (!g.ok() || g.n != n) g.n = n, g.z.assign(static_cast<std::size_t>(n) * static_cast<std::size_t>(n), 2 * kNoHeight);
        for (const float z : g.z) holes += no_height(z);
        at[k] = static_cast<int>(all.size()), all.push_back({&g, &k});
    }
    if (!holes) return 0;
    struct Spot {
        int g, x, y;
    };
    const auto step = [&](Spot s, int d) { // (g -1: off the map)
        constexpr int dx[4]{1, -1, 0, 0}, dy[4]{0, 0, 1, -1};
        s.x += dx[d], s.y += dy[d];
        if (s.x >= 0 && s.y >= 0 && s.x < n && s.y < n) return s;
        const auto& k = *all[static_cast<std::size_t>(s.g)].second;
        const auto it = at.find({k.first + (s.x < 0 ? -1 : s.x >= n ? 1 : 0), k.second + (s.y < 0 ? -1 : s.y >= n ? 1 : 0)});
        return Spot{it == at.end() ? -1 : it->second, (s.x + n) % n, (s.y + n) % n};
    };
    const auto z_of = [&](const Spot& s) -> float& { return all[static_cast<std::size_t>(s.g)].first->z[static_cast<std::size_t>(s.y) * static_cast<std::size_t>(n) + static_cast<std::size_t>(s.x)]; };
    std::vector<Spot> now, next;
    for (int g = 0; g < static_cast<int>(all.size()); ++g)
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                const Spot s{g, x, y};
                if (no_height(z_of(s))) continue;
                for (int d = 0; d < 4; ++d)
                    if (const Spot q = step(s, d); q.g >= 0 && no_height(z_of(q))) {
                        now.push_back(s);
                        break;
                    }
            }
    for (; !now.empty(); now.swap(next), next.clear())
        for (const Spot& s : now)
            for (int d = 0; d < 4; ++d)
                if (const Spot q = step(s, d); q.g >= 0 && no_height(z_of(q))) z_of(q) = z_of(s), next.push_back(q);
    return holes;
}

struct HeightScore {
    double low = 0;   // its lowest place
    double rough = 0; // how far a point usually is from the middle of those some 25 m round it
    int n = 0;        // tiles looked at
};
inline void look_at(HeightScore& s, const HeightGrid& g) {
    if (!g.ok() || g.n < 16) return;
    const int d = (std::max)(1, g.n / 64);
    std::vector<float> off;
    double low = 1e9;
    for (int y = 0; y < g.n; ++y)
        for (int x = 0; x < g.n; ++x) {
            const double z = g.at(x, y);
            low = (std::min)(low, z);
            if (x >= d && y >= d && x < g.n - d && y < g.n - d) off.push_back(static_cast<float>(std::fabs(z - (g.at(x - d, y) + g.at(x + d, y) + g.at(x, y - d) + g.at(x, y + d)) / 4)));
        }
    std::nth_element(off.begin(), off.begin() + static_cast<std::ptrdiff_t>(off.size() / 2), off.end());
    s.low = s.n ? (std::min)(s.low, low) : low;
    s.rough = (s.rough * s.n + off[off.size() / 2]) / (s.n + 1);
    ++s.n;
}
// ours: Terrarium, theirs: Mapterhorn's of the same tiles. Ours stay when they are no rougher and have no pit.
[[nodiscard]] inline bool take_theirs(const HeightScore& ours, const HeightScore& theirs) {
    if (theirs.n < 1 || theirs.n < ours.n) return false; // (not all of them came)
    if (ours.n < theirs.n) return true;
    return ours.low < theirs.low - 15 || ours.rough > theirs.rough * 1.03 + 0.02;
}

} // namespace omsi::routegen
