#pragma once

// A drawn tyre in smaller faces. The usual wheel has 20 corners round (13 cm each) and two across: bent over a kerb it
// would show corners, not the kerb. Every edge of the rubber longer than `longest` is halved until none is, the new
// points at the mean distance from the axle of the two ends (so it gets rounder too). What becomes of an edge goes by
// its two ends alone: faces side by side stay closed, also where a seam has the same point twice.

#include "omsi/o3d_format.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <utility>
#include <vector>

namespace omsi::vehicle {

// tri: the faces; ranges: {first index, count} of the batches in it, in order, moved along. The vertices there are keep
// their places, new ones come after them. False: nothing to do (no wheel's size, or fine enough).
inline bool refine_tyre(std::vector<o3d::Vertex>& verts, std::vector<std::uint32_t>& tri,
                        std::vector<std::pair<std::uint32_t, std::uint32_t>>& ranges, float longest = 0.05f, std::size_t most = 12000) {
    if (verts.size() < 12 || verts.size() > most || longest < 0.01f) return false;
    float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
    for (const auto& v : verts)
        for (int k = 0; k < 2; ++k) {
            lo[k] = (std::min)(lo[k], static_cast<float>(v.position[k + 1]));
            hi[k] = (std::max)(hi[k], static_cast<float>(v.position[k + 1]));
        }
    const float cy = 0.5f * (lo[0] + hi[0]), cz = 0.5f * (lo[1] + hi[1]);
    const float radius = 0.25f * (hi[0] - lo[0] + hi[1] - lo[1]);
    if (radius < 0.25f || radius > 0.9f || std::fabs((hi[0] - lo[0]) - (hi[1] - lo[1])) > 0.1f * radius) return false;
    const auto from_axle = [&](const o3d::Vertex& v) { return std::hypot(v.position[1] - cy, v.position[2] - cz); };
    bool any = false;
    for (int round = 0; round < 4; ++round) {
        std::unordered_map<std::uint64_t, std::uint32_t> halves;
        // the point halfway a-b, or ~0u: that edge stays
        const auto half = [&](std::uint32_t a, std::uint32_t b) -> std::uint32_t {
            const auto &p = verts[a], &q = verts[b];
            const float ra = from_axle(p), rb = from_axle(q);
            if ((std::min)(ra, rb) < 0.6f * radius) return ~0u;
            const float dx = p.position[0] - q.position[0], dy = p.position[1] - q.position[1], dz = p.position[2] - q.position[2];
            if (dx * dx + dy * dy + dz * dz <= longest * longest) return ~0u;
            const std::uint64_t key = (static_cast<std::uint64_t>((std::min)(a, b)) << 32) | (std::max)(a, b);
            if (const auto it = halves.find(key); it != halves.end()) return it->second;
            o3d::Vertex m = p;
            for (int k = 0; k < 3; ++k) {
                m.position[k] = 0.5f * (p.position[k] + q.position[k]);
                m.normal[k] = p.normal[k] + q.normal[k];
            }
            for (int k = 0; k < 2; ++k) m.uv[k] = 0.5f * (p.uv[k] + q.uv[k]);
            const float r = from_axle(m), to = 0.5f * (ra + rb);
            if (r > 0.8f * to) { // (else the edge goes through the wheel, not round it)
                m.position[1] = cy + (m.position[1] - cy) * to / r;
                m.position[2] = cz + (m.position[2] - cz) * to / r;
            }
            const float n = std::sqrt(m.normal[0] * m.normal[0] + m.normal[1] * m.normal[1] + m.normal[2] * m.normal[2]);
            for (int k = 0; k < 3; ++k) m.normal[k] = n > 1e-6f ? m.normal[k] / n : static_cast<float>(p.normal[k]);
            const auto at = static_cast<std::uint32_t>(verts.size());
            verts.push_back(m);
            halves.emplace(key, at);
            return at;
        };
        std::vector<std::uint32_t> out;
        out.reserve(tri.size() * 2);
        auto moved = ranges;
        bool split = false;
        for (std::size_t r = 0; r < ranges.size(); ++r) {
            moved[r].first = static_cast<std::uint32_t>(out.size());
            const std::size_t end = (std::min)(tri.size(), static_cast<std::size_t>(ranges[r].first) + ranges[r].second);
            for (std::size_t f = ranges[r].first; f + 2 < end; f += 3) {
                std::uint32_t v[3] = {tri[f], tri[f + 1], tri[f + 2]};
                if ((std::max)({v[0], v[1], v[2]}) >= verts.size()) {
                    out.insert(out.end(), {v[0], v[1], v[2]});
                    continue;
                }
                std::uint32_t m[3] = {half(v[0], v[1]), half(v[1], v[2]), half(v[2], v[0])};
                const int n = (m[0] != ~0u) + (m[1] != ~0u) + (m[2] != ~0u);
                split = split || n > 0;
                if (n == 0) {
                    out.insert(out.end(), {v[0], v[1], v[2]});
                } else if (n == 3) {
                    out.insert(out.end(), {v[0], m[0], m[2], m[0], v[1], m[1], m[2], m[1], v[2], m[0], m[1], m[2]});
                } else {
                    // turned until the first edge is a halved one (one) or the last is the whole one (two)
                    while (n == 1 ? m[0] == ~0u : m[2] != ~0u) {
                        std::rotate(v, v + 1, v + 3);
                        std::rotate(m, m + 1, m + 3);
                    }
                    if (n == 1) out.insert(out.end(), {v[0], m[0], v[2], m[0], v[1], v[2]});
                    else out.insert(out.end(), {m[0], v[1], m[1], v[0], m[0], m[1], v[0], m[1], v[2]});
                }
            }
            moved[r].second = static_cast<std::uint32_t>(out.size()) - moved[r].first;
        }
        if (!split) break;
        any = true;
        tri = std::move(out);
        ranges = std::move(moved);
        if (verts.size() > most) break;
    }
    return any;
}

} // namespace omsi::vehicle
