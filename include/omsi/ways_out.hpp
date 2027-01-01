#pragma once
// Which streets one gets out of again without turning round: the lanes from which some way leads back to themselves
// (Tarjan's strongly connected parts of the network of lanes). A lane into a dead end has nothing after it, the one out of
// it nothing before it: neither is in a round trip, and nor is what only leads there. For where the jobs are (mod_story).
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace omsi::ways {

struct Lane { // one way along one path, as it is driven
    float x0 = 0, y0 = 0, hx0 = 0, hy0 = 1; // where it begins and which way it goes there
    float x1 = 0, y1 = 0, hx1 = 0, hy1 = 1; // and ends
    float len = 0;
    std::int32_t path = 0; // the two ways of one path have the same: nobody turns round at its end
    std::vector<float> pts; // x y, every few metres
};

inline std::int64_t cell(float x, float y, float side) {
    return (static_cast<std::int64_t>(static_cast<std::int32_t>(std::floor(x / side))) << 32) ^ static_cast<std::uint32_t>(static_cast<std::int32_t>(std::floor(y / side)));
}

// The part each lane is in, -1: no way back, or a round of less than `least` metres of lanes
inline std::vector<std::int32_t> round_trips(const std::vector<Lane>& lanes, float least = 800.f) {
    const auto n = static_cast<std::int32_t>(lanes.size());
    std::unordered_map<std::int64_t, std::vector<std::int32_t>> starts;
    for (std::int32_t i = 0; i < n; ++i) starts[cell(lanes[i].x0, lanes[i].y0, 2.f)].push_back(i);
    std::vector<std::vector<std::int32_t>> next(lanes.size());
    for (std::int32_t i = 0; i < n; ++i) {
        const auto& l = lanes[static_cast<std::size_t>(i)];
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) {
                const auto it = starts.find(cell(l.x1 + 2.f * dx, l.y1 + 2.f * dy, 2.f));
                if (it == starts.end()) continue;
                // (as the traffic goes on from lane to lane, ai_next; and over the gap of a metre or so that Berlin-Spandau has at
                // hundreds of its joints: whoever drives does not notice it)
                for (const auto k : it->second) {
                    const auto& q = lanes[static_cast<std::size_t>(k)];
                    if (q.path == l.path) continue;
                    const float d = std::hypot(q.x0 - l.x1, q.y0 - l.y1), same = q.hx0 * l.hx1 + q.hy0 * l.hy1;
                    if ((d <= 0.8f && same >= 0.2f) || (d <= 2.f && same >= 0.8f)) next[static_cast<std::size_t>(i)].push_back(k);
                }
            }
    }
    std::vector<std::int32_t> part(lanes.size(), -1), order(lanes.size(), -1), low(lanes.size(), 0), stack;
    std::vector<char> on(lanes.size(), 0);
    std::vector<std::pair<std::int32_t, std::size_t>> go; // (its own stack: a town is too deep for the thread's)
    std::int32_t count = 0, parts = 0;
    for (std::int32_t s = 0; s < n; ++s) {
        if (order[static_cast<std::size_t>(s)] >= 0) continue;
        go.push_back({s, 0});
        while (!go.empty()) {
            const std::int32_t v = go.back().first;
            const auto V = static_cast<std::size_t>(v);
            if (go.back().second == 0 && order[V] < 0) order[V] = low[V] = count++, stack.push_back(v), on[V] = 1;
            bool down = false;
            while (go.back().second < next[V].size()) {
                const std::int32_t w = next[V][go.back().second++];
                const auto W = static_cast<std::size_t>(w);
                if (order[W] < 0) {
                    go.push_back({w, 0});
                    down = true;
                    break;
                }
                if (on[W]) low[V] = (std::min)(low[V], order[W]);
            }
            if (down) continue;
            if (low[V] == order[V]) {
                std::size_t from = stack.size();
                float len = 0.f;
                do len += lanes[static_cast<std::size_t>(stack[--from])].len;
                while (stack[from] != v);
                const std::int32_t id = stack.size() - from > 1 && len >= least ? parts++ : -1;
                for (std::size_t k = from; k < stack.size(); ++k) on[static_cast<std::size_t>(stack[k])] = 0, part[static_cast<std::size_t>(stack[k])] = id;
                stack.resize(from);
            }
            go.pop_back();
            if (!go.empty()) low[static_cast<std::size_t>(go.back().first)] = (std::min)(low[static_cast<std::size_t>(go.back().first)], low[V]);
        }
    }
    return part;
}

// Where they are: asked by a place
struct Table {
    struct At {
        float x, y;
        std::int32_t part;
        float hx, hy; // the way it is driven there
    };
    std::unordered_map<std::int64_t, std::vector<At>> at; // by 16 m
    double ox = 0, oy = 0; // where its 0, 0 is
    float good = 0, all = 0; // m of lanes
    std::int32_t lanes = 0;
    // Does one drive past there that way (hx, hy), within `near_` metres, on a street with a way out?
    [[nodiscard]] bool passed(double wx, double wy, float hx, float hy, float near_) const {
        const auto x = static_cast<float>(wx - ox), y = static_cast<float>(wy - oy);
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                if (const auto it = at.find(cell(x + 16.f * dx, y + 16.f * dy, 16.f)); it != at.end())
                    for (const auto& q : it->second) // (the points of a lane are up to 12 m apart: how far to its side)
                        if (q.part >= 0 && q.hx * hx + q.hy * hy > 0.85f && std::hypot(q.x - x, q.y - y) < 9.f && std::fabs((q.x - x) * q.hy - (q.y - y) * q.hx) < near_) return true;
        return false;
    }
    // the part of the lane nearest to there; -1 no way back out, -2 no lane within 15 m
    [[nodiscard]] std::int32_t part_at(double wx, double wy) const {
        const auto x = static_cast<float>(wx - ox), y = static_cast<float>(wy - oy);
        float best = 15.f;
        std::int32_t got = -2;
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx)
                if (const auto it = at.find(cell(x + 16.f * dx, y + 16.f * dy, 16.f)); it != at.end())
                    for (const auto& q : it->second)
                        if (const float d = std::hypot(q.x - x, q.y - y); d < best) best = d, got = q.part;
        return got;
    }
};
inline Table table_of(const std::vector<Lane>& lanes, double ox, double oy, float least = 800.f) {
    Table t;
    t.ox = ox, t.oy = oy, t.lanes = static_cast<std::int32_t>(lanes.size());
    const auto part = round_trips(lanes, least);
    for (std::size_t i = 0; i < lanes.size(); ++i) {
        t.all += lanes[i].len;
        if (part[i] >= 0) t.good += lanes[i].len;
        const auto& p = lanes[i].pts;
        for (std::size_t k = 0; k + 1 < p.size(); k += 2) {
            const std::size_t a = k + 3 < p.size() ? k : k >= 2 ? k - 2 : k, b = a + 3 < p.size() ? a + 2 : a;
            const float dx = p[b] - p[a], dy = p[b + 1] - p[a + 1], n = (std::max)(std::hypot(dx, dy), 1e-4f);
            t.at[cell(p[k], p[k + 1], 16.f)].push_back({p[k], p[k + 1], part[i], dx / n, dy / n});
        }
    }
    return t;
}

} // namespace omsi::ways
