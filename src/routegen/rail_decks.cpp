#include "routegen/rail_decks.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <utility>

namespace omsi::routegen {
namespace {

// each point the mean of those within n, the nearer the more
std::vector<double> soft(const std::vector<double>& v, int n) {
    const int m = static_cast<int>(v.size());
    std::vector<double> o(v.size());
    for (int i = 0; i < m; ++i) {
        double s = 0, w = 0;
        for (int j = (std::max)(0, i - n); j <= (std::min)(m - 1, i + n); ++j) {
            const double f = 1.0 - std::abs(j - i) / (n + 1.0);
            s += v[static_cast<std::size_t>(j)] * f, w += f;
        }
        o[static_cast<std::size_t>(i)] = s / w;
    }
    return o;
}

} // namespace

std::vector<char> runs_along(const std::vector<char>& over, double step) {
    const int n = static_cast<int>(over.size()), r = static_cast<int>(25 / (std::max)(step, 0.1));
    std::vector<char> o(over.size(), 0);
    for (int i = 0; i < n; ++i) {
        int on = 0, all = 0;
        for (int j = i - r; j <= i + r; ++j) ++all, on += j >= 0 && j < n && over[static_cast<std::size_t>(j)];
        o[static_cast<std::size_t>(i)] = over[static_cast<std::size_t>(i)] && on * 5 >= all * 4;
    }
    return o;
}

DeckProfile deck_profile(const std::vector<DeckPoint>& v, double step, double slope, const DeckEnds& ends) {
    DeckProfile o;
    const int n = static_cast<int>(v.size());
    if (n == 0) return o;
    step = (std::max)(step, 0.1);
    const auto at = [&](int i) -> const DeckPoint& { return v[static_cast<std::size_t>(i)]; };
    const auto far_ = [&](double metres) { return static_cast<int>(metres / step); };
    // --- the bridges, those with a few metres between them as one
    std::vector<std::pair<int, int>> runs;
    for (int i = 0; i < n; ++i)
        if (at(i).deck) {
            if (!runs.empty() && i - runs.back().second <= 3) runs.back().second = i;
            else runs.push_back({i, i});
        }
    // --- the ground they go by: a bridge's from one bank to the other, and never under what is there
    std::vector<double> base;
    for (const auto& p : v) base.push_back(p.ground);
    // The bank is where the bridge begins. (The heights are 30 m data, smoothed: it leans to the river. So as high as the
    // track may come down from a little farther out, but not the hill a tunnel begins in.)
    const auto bank = [&](int i, int way) {
        const double z = at(i).ground;
        double best = z;
        for (int k = 1; k <= far_(30) && i + k * way >= 0 && i + k * way < n && !at(i + k * way).deck; ++k) best = (std::max)(best, at(i + k * way).ground - slope * k * step);
        return (std::min)(best, z + 3.0);
    };
    constexpr double kLevel = 250, kSink = 0.012; // (a longer one comes down between its banks to where the city is)
    struct End {
        double z = 0;
        bool bank = false, goes_on = false;
    };
    std::vector<std::pair<End, End>> of;
    for (const auto& [a, b] : runs) {
        End p, q;
        if (a > 0) p = {bank(a - 1, -1), true, false};
        else if (!std::isnan(ends.a)) p = {ends.a, true, true};
        if (b + 1 < n) q = {bank(b + 1, 1), true, false};
        else if (!std::isnan(ends.b)) q = {ends.b, true, true};
        if (!p.bank) p.z = (std::max)(at(a).ground, q.bank ? q.z : at(b).ground); // (cut off up there: level from the other one)
        if (!q.bank) q.z = (std::max)(at(b).ground, p.z);
        of.push_back({p, q});
        const double all = (b - a + 2) * step;
        for (int i = a; i <= b; ++i) {
            const double s = (i - a + 1) * step;
            double off = 1e9;
            if (p.bank) off = (std::min)(off, s);
            if (q.bank) off = (std::min)(off, all - s);
            const double z = p.z + (q.z - p.z) * s / all - (off < 1e8 ? kSink * (std::max)(0.0, off - kLevel) : 0.0);
            base[static_cast<std::size_t>(i)] = (std::max)(base[static_cast<std::size_t>(i)], z);
        }
    }
    o.z = soft(base, far_(60));
    // --- what it needs over that: the streets under it, and air under a long bridge
    std::vector<double> need(v.size(), 0.0);
    std::vector<char> under;
    for (const auto& p : v) under.push_back(p.deck && p.over > -1e8);
    const auto along = runs_along(under, step);
    for (std::size_t i = 0; i < v.size(); ++i)
        if (v[i].deck) need[i] = (std::max)({0.0, v[i].beside - o.z[i], under[i] ? v[i].over + (along[i] ? kFrameHigh : 0.0) - o.z[i] : 0.0});
    std::vector<double> plain;
    for (const auto& p : v) plain.push_back(p.ground);
    plain = soft(plain, far_(25));
    for (std::size_t r = 0; r < runs.size(); ++r) {
        const auto [a, b] = runs[r];
        const double all = (b - a) * step;
        int most = 0;
        for (int i = a; i <= b; ++i) most = (std::max)(most, at(i).deck);
        if (all < (most >= 3 ? 60.0 : 150.0) || most < 2) continue;
        for (int i = a; i <= b; ++i) {
            if (at(i).deck < 2) continue; // (a layer alone may be a yard's number)
            double off = 1e9; // (from the banks it climbs as a train can)
            if (!of[r].first.goes_on) off = (std::min)(off, (i - a) * step);
            if (!of[r].second.goes_on) off = (std::min)(off, (b - i) * step);
            const auto x = static_cast<std::size_t>(i);
            need[x] = (std::max)(need[x], plain[x] + (std::min)(kDeckHigh, kDeckBank + slope * off) - o.z[x]);
        }
    }
    // --- up to there and down again by the slope
    o.lift = need;
    for (int i = 1; i < n; ++i) o.lift[static_cast<std::size_t>(i)] = (std::max)(o.lift[static_cast<std::size_t>(i)], o.lift[static_cast<std::size_t>(i - 1)] - slope * step);
    for (int i = n - 2; i >= 0; --i) o.lift[static_cast<std::size_t>(i)] = (std::max)(o.lift[static_cast<std::size_t>(i)], o.lift[static_cast<std::size_t>(i + 1)] - slope * step);
    if (std::none_of(o.lift.begin(), o.lift.end(), [](double q) { return q > 0; })) return o;
    // --- its corners rounded, and what that took off where it was needed put back as softly: never under the least
    const int near_ = (std::max)(1, far_(40));
    o.lift = soft(o.lift, near_);
    std::vector<double> less(v.size(), 0.0), back(v.size(), 0.0);
    bool any = false;
    for (std::size_t i = 0; i < v.size(); ++i) less[i] = (std::max)(0.0, need[i] - o.lift[i]), any = any || less[i] > 0;
    if (!any) return o;
    for (int i = 0; i < n; ++i)
        for (int j = (std::max)(0, i - near_); j <= (std::min)(n - 1, i + near_); ++j) back[static_cast<std::size_t>(i)] = (std::max)(back[static_cast<std::size_t>(i)], less[static_cast<std::size_t>(j)]);
    back = soft(back, near_);
    for (std::size_t i = 0; i < v.size(); ++i) o.lift[i] += back[i];
    return o;
}

void level_decks(std::vector<DeckRun>& runs) {
    const auto cell = [](V2d p) { return std::pair{static_cast<int>(std::floor(p.x / 10)), static_cast<int>(std::floor(p.y / 10))}; };
    std::map<std::pair<int, int>, std::vector<std::pair<std::size_t, std::size_t>>> grid;
    for (std::size_t r = 0; r < runs.size(); ++r) {
        auto& q = runs[r];
        for (auto& k : q.at) k.beside = -1e9;
        q.is = deck_profile(q.at, q.step, q.slope, q.ends);
        for (std::size_t i = 0; i < q.at.size(); ++i)
            if (q.at[i].deck) grid[cell(q.p[i])].push_back({r, i});
    }
    const auto along = [&](std::size_t r, std::size_t i) {
        const auto& p = runs[r].p;
        return norm(p[(std::min)(i + 1, p.size() - 1)] - p[i > 0 ? i - 1 : 0]);
    };
    for (int round = 0; round < 3; ++round) { // (four tracks side by side: from the first to the last)
        std::vector<char> more(runs.size(), 0);
        std::vector<std::vector<double>> was;
        for (const auto& q : runs) {
            was.push_back(q.is.z);
            for (std::size_t i = 0; i < q.at.size(); ++i) was.back()[i] += q.is.lift[i];
        }
        for (std::size_t r = 0; r < runs.size(); ++r)
            for (std::size_t i = 0; i < runs[r].at.size(); ++i) {
                if (!runs[r].at[i].deck) continue;
                const V2d p = runs[r].p[i], d = along(r, i);
                const auto c = cell(p);
                for (int x = -1; x <= 1; ++x)
                    for (int y = -1; y <= 1; ++y)
                        if (const auto it = grid.find({c.first + x, c.second + y}); it != grid.end())
                            for (const auto& [o, j] : it->second) {
                                if (o == r || was[o][j] < was[r][i] + 0.15) continue;
                                const V2d q = runs[o].p[j] - p;
                                if (std::fabs(cross(d, q)) > 7 || std::fabs(dot(d, q)) > (std::max)(3.0, runs[o].step * 0.6) || std::fabs(dot(d, along(o, j))) < 0.95) continue;
                                auto& k = runs[r].at[i];
                                k.beside = (std::max)(k.beside, was[o][j]), more[r] = 1;
                            }
            }
        bool any = false;
        for (std::size_t r = 0; r < runs.size(); ++r)
            if (more[r]) runs[r].is = deck_profile(runs[r].at, runs[r].step, runs[r].slope, runs[r].ends), any = true;
        if (!any) break;
    }
}

int free_sides(const std::vector<DeckAxis>& along, const std::vector<DeckAxis>& others) {
    int free_ = 3;
    for (const auto& a : along)
        for (const auto& q : others) {
            if (std::fabs(q.z - a.z) > 2.5 || std::fabs(dot(q.p - a.p, a.d)) > 3) continue;
            const double x = dot(q.p - a.p, right_of(a.d));
            if (std::fabs(x) < 1.0) { // (the same track, that goes on; or one across it)
                if (std::fabs(dot(q.d, a.d)) < 0.9) return 0;
                continue;
            }
            if (std::fabs(x) - q.half < kRimOut + 0.3) free_ &= x < 0 ? ~1 : ~2;
        }
    return free_;
}

bool held_by(const DeckAxis& track, const DeckAxis& bridge) {
    const V2d q = track.p - bridge.p;
    return std::fabs(dot(q, bridge.d)) <= 4 && std::fabs(cross(bridge.d, q)) < bridge.half + track.half + 1 && std::fabs(dot(track.d, bridge.d)) > 0.9 && track.z < bridge.z + 2 && track.z > bridge.z - 12;
}

std::vector<std::size_t> lone_ends(const std::vector<V2d>& ends, double near_) {
    std::vector<std::size_t> o;
    for (std::size_t i = 0; i < ends.size(); ++i) {
        bool one = true;
        for (std::size_t j = 0; j < ends.size() && one; ++j) one = j == i || len(ends[j] - ends[i]) > near_;
        if (one) o.push_back(i);
    }
    return o;
}

std::vector<std::int64_t> track_breaks(const std::vector<std::int64_t>& nodes, const std::function<int(std::int64_t, std::int64_t)>& kind) {
    std::vector<std::int64_t> o;
    int was = -1;
    for (std::size_t i = 0; i + 1 < nodes.size(); ++i) {
        const int k = kind(nodes[i], nodes[i + 1]);
        if (k < 0) continue;
        if (was >= 0 && k != was) o.push_back(nodes[i]);
        was = k;
    }
    return o;
}

} // namespace omsi::routegen
