#pragma once
// Which of the two pictures of the whole world's heights a map stands on where its country has measured nothing: the
// Terrarium tiles of zoom 14, or the 30 m of GLO-30 that Mapterhorn has at zoom 12. The first have pits and spikes in many
// a city (2200 m deep in the Jialing at Chongqing), in the second a wide river is as level as it is. Never both in one map:
// there would be a step between them.
#include <algorithm>
#include <cmath>
#include <cstddef>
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
