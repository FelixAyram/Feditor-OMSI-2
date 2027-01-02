// A line over the lanes of a finished map (line_follow.hpp).
#include "routegen/line_follow.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <queue>
#include <tuple>
#include <unordered_map>

namespace omsi::routegen {
namespace {

constexpr double kStep = 30, kNear = 28; // m: between two places of the way; how far its lane may lie
constexpr double kDetour = 900, kGap = 500; // m: how far round it goes by other streets, and past how long a gap
constexpr double kAside = 4.6;           // m: to the lane beside it

struct Grid {
    double side = 32;
    std::unordered_map<std::uint64_t, std::vector<std::size_t>> at;
    [[nodiscard]] int cell(double v) const { return static_cast<int>(std::floor(v / side)); }
    [[nodiscard]] static std::uint64_t key(int x, int y) { return static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32 | static_cast<std::uint32_t>(y); }
    void put(V2d p, std::size_t i) {
        auto& v = at[key(cell(p.x), cell(p.y))];
        if (v.empty() || v.back() != i) v.push_back(i);
    }
    template <class F> void round(V2d p, double r, F&& f) const {
        for (int x = cell(p.x - r); x <= cell(p.x + r); ++x)
            for (int y = cell(p.y - r); y <= cell(p.y + r); ++y)
                if (const auto i = at.find(key(x, y)); i != at.end())
                    for (const auto t : i->second) f(t);
    }
};

// the place of a lane nearest to p: metres into it, how far away, the way one drives there
struct On {
    double in = 0, away = 1e9, side = 0; // side: how far to the right of it p lies
    V2d d;
};
On nearest_on(const LaneRun& r, V2d p) {
    On o;
    double s = 0;
    for (std::size_t i = 1; i < r.way.size(); ++i) {
        const V2d a = r.way[i - 1], b = r.way[i];
        double t = 0;
        const double l = len(b - a), d = seg_dist(p, a, b, &t);
        if (d < o.away && l > 1e-6) {
            o.away = d, o.in = s + t * l, o.d = norm(b - a);
            o.side = dot(p - (a + (b - a) * t), right_of(o.d));
        }
        s += l;
    }
    if (s > 0) o.in *= r.length / s; // (its points cut the corners of a bend)
    return o;
}

struct Next {
    std::size_t run;
    double dear; // metres more: a change of lane
};
using Ways = std::vector<std::vector<Next>>;
Ways ways_on(const std::vector<LaneRun>& v) {
    Grid starts;
    for (std::size_t i = 0; i < v.size(); ++i)
        if (v[i].typ == 0) starts.put(v[i].from.p, i);
    Ways w(v.size());
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i].typ != 0) continue;
        const LaneEnd& a = v[i].to;
        starts.round(a.p, kAside, [&](std::size_t j) {
            const LaneEnd& b = v[j].from;
            if (j == i || dot(a.d, b.d) < 0.85 || std::fabs(a.z - b.z) > 1.0) return;
            const V2d o = b.p - a.p;
            const double along = std::fabs(dot(o, a.d)), aside = std::fabs(dot(o, right_of(a.d)));
            if (along > 0.8) return;
            if (aside < 0.8) w[i].push_back({j, 0});
            else if (aside < kAside && !v[j].crossing) w[i].push_back({j, v[i].crossing ? 60.0 : 20.0}); // (the lane beside it, where its street is joined)
        });
    }
    return w;
}

struct Cand {
    std::size_t run;
    double in, cost; // of being there
    double sum = 1e18;
    int from = -1;                  // the one before it
    std::size_t place = 0;          // and of which place
    std::vector<std::size_t> between; // the lanes driven whole from it to this one, this one's last
};

} // namespace

std::vector<Followed> follow_way(const std::vector<LaneRun>& lanes, const std::vector<V2d>& way, bool left) {
    std::vector<Followed> out;
    if (way.size() < 2) return out;
    Grid near_;
    for (std::size_t i = 0; i < lanes.size(); ++i)
        if (lanes[i].typ == 0)
            for (std::size_t k = 0; k < lanes[i].way.size(); ++k) {
                near_.put(lanes[i].way[k], i);
                if (k && len(lanes[i].way[k] - lanes[i].way[k - 1]) > 20) // (a straight one has only its ends)
                    for (double s = 15, l = len(lanes[i].way[k] - lanes[i].way[k - 1]); s < l; s += 15) near_.put(lanes[i].way[k - 1] + (lanes[i].way[k] - lanes[i].way[k - 1]) * (s / l), i);
            }
    const Ways next = ways_on(lanes);
    // which of its street's lanes is the kerb's: the others cost a little
    std::map<std::pair<std::int32_t, int>, std::vector<std::size_t>> street;
    for (std::size_t i = 0; i < lanes.size(); ++i)
        if (lanes[i].typ == 0 && !lanes[i].crossing) street[{lanes[i].id, lanes[i].back}].push_back(i);
    std::vector<double> inner(lanes.size(), 0);
    for (auto& [k, v] : street) {
        const V2d rt = right_of(lanes[v[0]].from.d) * (left ? -1.0 : 1.0);
        std::sort(v.begin(), v.end(), [&](std::size_t a, std::size_t b) { return dot(lanes[a].from.p, rt) > dot(lanes[b].from.p, rt); });
        for (std::size_t i = 0; i < v.size(); ++i) inner[v[i]] = 0.25 * static_cast<double>(i);
    }

    struct Place {
        V2d p, d;
        double at;
    };
    std::vector<Place> places;
    double all = 0;
    for (std::size_t i = 1; i < way.size(); ++i) {
        const double l = len(way[i] - way[i - 1]);
        if (l < 1e-6) continue;
        const V2d d = norm(way[i] - way[i - 1]);
        while (places.empty() || places.back().at + kStep <= all + l) {
            const double s = places.empty() ? 0.0 : places.back().at + kStep - all;
            places.push_back({way[i - 1] + d * s, d, all + s});
        }
        all += l;
    }
    if (places.empty()) return out;
    if (all - places.back().at > 8) places.push_back({way.back(), places.back().d, all});
    for (std::size_t i = 0; i < places.size(); ++i) { // (the way it goes there, not that of a step of a metre at a corner)
        const V2d a = places[i ? i - 1 : 0].p, b = places[(std::min)(i + 1, places.size() - 1)].p;
        if (len(b - a) > 10) places[i].d = norm(b - a);
    }

    std::vector<std::vector<Cand>> at(places.size());
    for (std::size_t i = 0; i < places.size(); ++i) {
        std::map<std::size_t, Cand> v;
        near_.round(places[i].p, kNear, [&](std::size_t r) {
            if (v.count(r)) return;
            const On o = nearest_on(lanes[r], places[i].p);
            const double same = dot(o.d, places[i].d);
            if (o.away > kNear || same < 0.3) return;
            v[r] = {r, o.in, o.away * o.away / 90.0 + (1 - same) * 5 + inner[r], 1e18, -1, 0, {}};
        });
        for (auto& [r, c] : v) at[i].push_back(std::move(c));
        std::sort(at[i].begin(), at[i].end(), [](const Cand& a, const Cand& b) { return std::tie(a.cost, a.run) < std::tie(b.cost, b.run); });
        if (at[i].size() > 14) at[i].resize(14);
    }

    constexpr double kPassed = 12; // of leaving a place out: a lane that leads nowhere lay nearer than its own
    std::vector<std::size_t> reached; // places of the stretch under way
    const auto close = [&] {
        int c = -1;
        std::size_t i = 0;
        double least = 1e17;
        for (std::size_t n = 0; n < 3 && n < reached.size(); ++n) {
            const auto b = reached[reached.size() - 1 - n];
            for (std::size_t k = 0; k < at[b].size(); ++k)
                if (const double s = at[b][k].sum + kPassed * static_cast<double>(n); s < least) least = s, c = static_cast<int>(k), i = b;
        }
        if (c < 0) return;
        Followed f;
        f.to = places[i].at;
        std::vector<std::vector<std::size_t>> parts;
        std::vector<std::pair<double, double>> in; // the places, and how far into their lane
        while (true) {
            const auto& q = at[i][static_cast<std::size_t>(c)];
            in.push_back({places[i].at, q.in});
            if (q.from < 0) {
                parts.push_back({q.run});
                break;
            }
            parts.push_back(q.between);
            c = q.from;
            i = q.place;
        }
        f.from = places[i].at;
        double driven = 0; // up to the lane one is on
        for (std::size_t k = parts.size(); k-- > 0;) {
            for (const auto r : parts[k]) {
                if (!f.runs.empty()) driven += lanes[f.runs.back()].length;
                f.runs.push_back(r);
            }
            f.marks.push_back({in[k].first, driven + in[k].second});
        }
        if (f.to - f.from > 100) out.push_back(std::move(f));
    };
    for (std::size_t i = 0; i <= places.size(); ++i) {
        const auto again = [&] { // cut: it begins again at the first place past the last one (false: none is left)
            close();
            i = reached.back() + 1;
            while (i < at.size() && at[i].empty()) ++i;
            reached.clear();
            for (std::size_t k = i; k < at.size(); ++k)
                for (auto& c : at[k]) c.sum = 1e18;
            return i < at.size();
        };
        bool any = false;
        if (i == places.size()) { // (what lies past the last one it came to may still be a stretch of its own)
            if (reached.empty() || !again()) break;
        } else if (at[i].empty()) continue;
        std::map<std::size_t, std::vector<std::size_t>> wanted; // lane -> places on it
        for (std::size_t k = 0; k < at[i].size(); ++k) wanted[at[i][k].run].push_back(k);
        const double lost = reached.empty() ? 0 : places[i].at - places[reached.back()].at;
        const bool wide = lost >= 100; // (nothing leads on: a street the map lacks, or one that goes the other way now)
        for (std::size_t n = 0; n < 3 && n < reached.size(); ++n) {
            const std::size_t last = reached[reached.size() - 1 - n];
            const double gone = places[i].at - places[last].at, passed = kPassed * static_cast<double>(n);
            if (!wide && gone >= 200) break;
            const double most = wide ? gone + kDetour : gone * 1.6 + 90;
            for (std::size_t a = 0; a < at[last].size(); ++a) {
                const Cand& A = at[last][a];
                if (A.sum > 1e17) continue;
                const auto take = [&](std::size_t k, double far_, double dear, std::vector<std::size_t> by) {
                    Cand& B = at[i][k];
                    const double sum = A.sum + B.cost + std::fabs(far_ - gone) / 12.0 + dear / 12.0 + passed;
                    if (sum < B.sum) B.sum = sum, B.from = static_cast<int>(a), B.place = last, B.between = std::move(by), any = true;
                };
                if (const auto w = wanted.find(A.run); w != wanted.end())
                    for (const auto k : w->second)
                        if (at[i][k].in >= A.in - 4) take(k, (std::max)(0.0, at[i][k].in - A.in), 0, {});
                // the lanes that can be got to from there, the nearest first
                struct Seen {
                    double d, dear;
                    std::size_t from;
                };
                std::unordered_map<std::size_t, Seen> seen;
                using Item = std::tuple<double, double, double, std::size_t, std::size_t>; // what it costs, metres, dear, lane, from
                std::priority_queue<Item, std::vector<Item>, std::greater<>> q;
                const double rest = (std::max)(0.0, lanes[A.run].length - A.in);
                for (const auto& n : next[A.run]) q.push({rest + n.dear, rest, n.dear, n.run, A.run});
                while (!q.empty()) {
                    const auto [c, d, dear, r, from] = q.top();
                    q.pop();
                    if (d > most || !seen.try_emplace(r, Seen{d, dear, from}).second) continue;
                    if (const auto w = wanted.find(r); w != wanted.end() && r != A.run)
                        for (const auto k : w->second) {
                            std::vector<std::size_t> by{r};
                            for (auto s = from; s != A.run; s = seen.at(s).from) by.push_back(s);
                            std::reverse(by.begin(), by.end());
                            take(k, d + at[i][k].in, dear, std::move(by));
                        }
                    for (const auto& n : next[r])
                        if (n.run != A.run && !seen.count(n.run)) q.push({c + lanes[r].length + n.dear, d + lanes[r].length, dear + n.dear, n.run, r});
                }
            }
        }
        if (!any) {
            // (one place nothing leads to: a car park's lane, a street it only passes over. The next ones say)
            if (!reached.empty() && lost < kGap) continue;
            if (!reached.empty()) (void)again(); // (there is one: this very place, at the latest)
            for (auto& c : at[i]) c.sum = c.cost, c.from = -1;
        }
        reached.push_back(i);
    }
    return out;
}

std::vector<StopAt> stops_on(const std::vector<LaneRun>& lanes, const Followed& f, const std::vector<WantedStop>& want, const std::vector<V2d>& poles, bool left) {
    // where the poles are along it
    Grid g;
    for (std::size_t i = 0; i < poles.size(); ++i) g.put(poles[i], i);
    struct Spot {
        int pole;
        std::size_t run;
        double in, at;
    };
    std::vector<Spot> spots;
    double s = 0;
    for (std::size_t k = 0; k < f.runs.size(); ++k) {
        const LaneRun& r = lanes[f.runs[k]];
        if (!r.crossing) {
            std::map<std::size_t, Spot> here;
            V2d mid = (r.from.p + r.to.p) * 0.5;
            g.round(mid, r.length * 0.5 + 16, [&](std::size_t i) {
                const On o = nearest_on(r, poles[i]);
                // (by the kerb: beside its lane, or beyond a lane for parking or for bikes)
                if (o.away > 9 || (left ? -o.side : o.side) < 0.4 || o.in < 1 || o.in > r.length - 0.5) return;
                here[i] = {static_cast<int>(i), k, o.in, s + o.in};
            });
            for (const auto& [i, x] : here) spots.push_back(x);
        }
        s += r.length;
    }
    std::sort(spots.begin(), spots.end(), [](const Spot& a, const Spot& b) { return std::tie(a.at, a.pole) < std::tie(b.at, b.pole); });
    // all of them at once, in their order (one by one, a stop where it goes in and comes back out took the way out's)
    struct Seat {
        std::size_t stop, spot;
        double cost;
        int from;
    };
    constexpr double kLeftOut = 80;
    std::vector<Seat> seats;
    const auto driven = [&](double at) { // metres of the drawn way -> metres driven
        const auto& m = f.marks;
        if (m.size() < 2) return at - f.from;
        auto b = std::upper_bound(m.begin(), m.end(), at, [](double v, const auto& x) { return v < x.first; });
        b = std::clamp(b, m.begin() + 1, m.end() - 1);
        const auto a = b - 1;
        return a->second + (b->second - a->second) * (std::clamp)((at - a->first) / (std::max)(1.0, b->first - a->first), -1.0, 2.0);
    };
    int best = -1;
    for (std::size_t i = 0; i < want.size(); ++i) {
        if (want[i].at < f.from - 60 || want[i].at > f.to + 60) continue;
        for (std::size_t j = 0; j < spots.size(); ++j) {
            const double away = len(poles[static_cast<std::size_t>(spots[j].pole)] - want[i].p);
            if (away > 75) continue;
            const double off = std::fabs(spots[j].at - driven(want[i].at));
            if (off > 400) continue;
            Seat x{i, j, away + 0.03 * off - kLeftOut, -1};
            const double own = x.cost;
            for (std::size_t b = 0; b < seats.size(); ++b)
                if (seats[b].stop < i && spots[seats[b].spot].at + 20 < spots[j].at && seats[b].cost + own < x.cost) x.cost = seats[b].cost + own, x.from = static_cast<int>(b);
            seats.push_back(x);
            if (best < 0 || x.cost < seats[static_cast<std::size_t>(best)].cost) best = static_cast<int>(seats.size()) - 1;
        }
    }
    std::vector<StopAt> out;
    for (int a = best; a >= 0; a = seats[static_cast<std::size_t>(a)].from) {
        const auto& x = seats[static_cast<std::size_t>(a)];
        const auto& q = spots[x.spot];
        out.push_back({x.stop, q.pole, q.run, q.in, q.at});
    }
    std::reverse(out.begin(), out.end());
    return out;
}

} // namespace omsi::routegen
