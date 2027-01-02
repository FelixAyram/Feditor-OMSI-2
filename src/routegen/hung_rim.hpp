#pragma once
// Where a crossing up in the air ends: its parapet stands there. An edge that only one of its triangles has is not always one:
// where a lane runs into another at a sharp angle their edges lie along each other without the same corners, or a hand apart.
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <vector>

#include "routegen/graph.hpp"

namespace omsi::routegen::hung {

// Is there paving beyond the edge a-b, whose own is to the left of it? out: how far beyond one looks
[[nodiscard]] inline bool paved_beyond(const std::vector<std::array<V2d, 3>>& tris, V2d a, V2d b, double out = 0.3) {
    const V2d d = b - a;
    const double l = std::hypot(d.x, d.y);
    if (l < 1e-6) return false;
    const V2d p = (a + b) * 0.5 + V2d{d.y, -d.x} * (out / l);
    for (const auto& t : tris) {
        const auto side = [&](const V2d& q, const V2d& r) { return (r.x - q.x) * (p.y - q.y) - (r.y - q.y) * (p.x - q.x); };
        if (side(t[0], t[1]) >= 0 && side(t[1], t[2]) >= 0 && side(t[2], t[0]) >= 0) return true;
    }
    return false;
}

// Does the edge a-b run through a street's carriageway? p, d: a place of its middle line and its way there; road: half as wide;
// far_: how far the next such place is. (A street that only passes beside the crossing, or comes in at a flat angle.)
[[nodiscard]] inline bool in_lane(V2d a, V2d b, V2d p, V2d d, double road, double far_ = 2.2) {
    for (int i = 0; i <= 4; ++i) {
        const V2d v = a + (b - a) * (0.25 * i) - p;
        if (std::fabs(dot(v, d)) <= far_ && std::fabs(cross(d, v)) < road) return true;
    }
    return false;
}

} // namespace omsi::routegen::hung

namespace omsi::routegen {

// A strip along the water that only the satellites' outlines call a building: a quay, a wall of stones, a walk.
[[nodiscard]] inline bool quay_strip(const std::vector<V2d>& ring, const std::function<bool(V2d)>& water) {
    double area = 0, round = 0;
    for (std::size_t i = 0; i < ring.size(); ++i) {
        const V2d &a = ring[i], &b = ring[(i + 1) % ring.size()];
        area += (a.x * b.y - b.x * a.y) * 0.5, round += std::hypot(b.x - a.x, b.y - a.y);
    }
    // (the sides of the rectangle with that area and that way round)
    const double half = round * 0.5, wide = (half - std::sqrt((std::max)(0.0, half * half - 4 * std::fabs(area)))) * 0.5;
    if (wide > 6 || half - wide < 16 || half - wide < wide * 4) return false;
    for (const V2d& p : ring)
        for (int k = 0; k < 8; ++k)
            if (water(p + V2d{std::cos(k * 0.785398), std::sin(k * 0.785398)} * 7.0)) return true;
    return false;
}

} // namespace omsi::routegen
