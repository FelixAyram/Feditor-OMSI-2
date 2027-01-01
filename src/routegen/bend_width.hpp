#pragma once
// A street no wider than its tightest bend lets it be. Where the asphalt reaches past the middle of a bend, its inner edge
// comes round the wrong way: that piece of it is seen from below, unlit, and looks like a black hole in the road (the loop
// in a car park, with a parking strip on both sides because the photo has asphalt that wide).
#include <algorithm>
#include <cmath>
#include <vector>

#include "routegen/graph.hpp"
#include "routegen/smooth.hpp"

namespace omsi::routegen {

struct Bends { // the radius of the tightest one to each side, m
    double left = 1e9, right = 1e9;
};
[[nodiscard]] inline Bends tightest_bends(const std::vector<V2d>& p) {
    Bends b;
    if (p.size() < 3) return b;
    for (const Arc& a : fit_arcs(p, 0.12)) // (as lay_pieces will have them)
        if (a.r != 0 && a.len > 0.15 * std::fabs(a.r)) (a.r > 0 ? b.right : b.left) = (std::min)(a.r > 0 ? b.right : b.left, std::fabs(a.r));
    return b;
}
// First what stands along it goes, then its lanes get as narrow as a car's, last the sidewalk inside the bend: only a short
// street's, a long one would lose all of it for a corner where a flag or two overlap.
inline bool fit_bends(RoadClass& c, const Bends& b, double length) {
    constexpr double kLeft = 0.4; // m, from the inner edge to the middle of the bend
    const RoadClass was = c;
    const double room = (std::min)(b.left, b.right) - kLeft;
    if (c.road_half() > room) c.park_l_dm = c.park_r_dm = 0;
    if (c.road_half() > room) c.cyc_l_dm = c.cyc_r_dm = 0;
    if (const int n = c.fwd + c.back; n > 0 && c.road_half() > room) c.lane_dm = (std::min)(c.lane_dm, (std::max)(25, static_cast<int>(room * 20 / n)));
    for (const bool left : {true, false}) {
        if (length > 120) break;
        int& side = left ? c.side_l_dm : c.side_r_dm;
        const double free = (left ? b.left : b.right) - kLeft - c.road_half();
        if (side * 0.1 > free) side = free >= 1.0 ? static_cast<int>(free * 10) : 0;
    }
    return c < was || was < c;
}
// The two together, now that it is known how wide a street is: a corner of a long one is cut a little more, for a hairpin
// nothing helps but a narrower road. True: one of them changed.
inline bool open_or_slim(std::vector<V2d>& p, RoadClass& c) {
    Bends b = tightest_bends(p);
    if ((std::min)(b.left, b.right) >= c.half() + 0.4) return false;
    const std::vector<V2d> was = p;
    bool open = false;
    for (const double more : {0.6, 1.6, 3.2}) { // (the arcs it is laid in are not quite the line: the best of a few tries)
        auto q = was;
        if ((std::min)(b.left, b.right) >= c.road_half() + 0.4 || len(q.back() - q.front()) < 1 || !open_bends(q, c.road_half() + more, 2.6)) continue;
        if (const Bends t = tightest_bends(q); (std::min)(t.left, t.right) > (std::min)(b.left, b.right)) b = t, p = std::move(q), open = true;
    }
    double length = 0;
    for (std::size_t i = 1; i < p.size(); ++i) length += len(p[i] - p[i - 1]);
    return fit_bends(c, b, length) || open;
}

} // namespace omsi::routegen
