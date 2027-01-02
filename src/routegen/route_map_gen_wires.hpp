#pragma once
// The wires over a street, trams' and trolleybuses': which streets have them as OpenStreetMap says, and the shape of a wire.
// What needs no map to be tried out; Gen::plan_wires (route_map_gen_wires.inc.cpp) hangs them up.
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "routegen/art.hpp"
#include "routegen/graph.hpp"

namespace omsi::routegen::wires {

constexpr double kContact = 5.6;  // the wire over the road, m
constexpr double kLowest = 4.2;   // under a low bridge
constexpr double kPairHalf = 0.3; // a trolleybus' two wires: so far to each side of their middle
constexpr double kFall = 0.03;    // how fast it comes down to go under one

using Seg = std::pair<std::int64_t, std::int64_t>;

[[nodiscard]] inline bool tram_wired(const Tags& t) { return tag(t, "railway") == "tram" && tag(t, "electrified").find("contact_line") != std::string::npos; }

constexpr double kUntold = 400; // m of tramway nobody says anything about, between two with a wire: it goes on over them

// The ways of the tramways with a wire: those that say so, and a short stretch without a word that joins two of them (a tag
// left out when a way was split). Not one that is expressly without, nor a branch that goes nowhere.
[[nodiscard]] inline std::set<std::int64_t> wired_trams(const OsmData& d, const Frame& fr) {
    std::set<std::int64_t> out;
    std::map<std::int64_t, std::vector<std::int64_t>> untold; // by node: the ways without a word that come there
    std::set<std::int64_t> fed;
    for (const auto& [id, w] : d.ways) {
        if (tram_wired(w.tags)) {
            out.insert(id), fed.insert(w.nodes.begin(), w.nodes.end());
        } else if (tag(w.tags, "railway") == "tram" && tag(w.tags, "electrified").empty()) {
            for (const auto n : w.nodes) untold[n].push_back(id);
        }
    }
    std::set<std::int64_t> seen;
    for (const auto& [n0, ids] : untold)
        for (const auto id0 : ids) {
            if (!seen.insert(id0).second) continue;
            std::vector<std::int64_t> group{id0};
            std::set<std::int64_t> ends; // where it meets a wire
            double l = 0;
            for (std::size_t i = 0; i < group.size(); ++i) {
                const auto& w = d.ways.at(group[i]);
                for (std::size_t k = 0; k < w.nodes.size(); ++k) {
                    if (fed.count(w.nodes[k])) ends.insert(w.nodes[k]);
                    else for (const auto o : untold.at(w.nodes[k])) // (past a wired one it is another stretch)
                        if (seen.insert(o).second) group.push_back(o);
                    if (k == 0) continue;
                    if (const auto a = d.nodes.find(w.nodes[k - 1]), b = d.nodes.find(w.nodes[k]); a != d.nodes.end() && b != d.nodes.end()) l += len(fr.to_plane(b->second.lat, b->second.lon) - fr.to_plane(a->second.lat, a->second.lon));
                }
            }
            if (ends.size() > 1 && l <= kUntold) out.insert(group.begin(), group.end());
        }
    return out;
}

// What trolley_wire says of each step of a street, in the direction it is driven: true wired, false expressly not.
[[nodiscard]] inline std::map<Seg, bool> told_wires(const OsmData& d) {
    std::map<Seg, bool> out;
    for (const auto& [id, w] : d.ways) {
        const auto &all = tag(w.tags, "trolley_wire"), &f = tag(w.tags, "trolley_wire:forward"), &b = tag(w.tags, "trolley_wire:backward");
        if (all.empty() && f.empty() && b.empty()) continue;
        const auto says = [&](const std::string& own, const char* one, const char* other) {
            const std::string& v = own.empty() ? all : own;
            return v == "yes" || v == "both" || v == one ? 1 : v == "no" || v == other ? 0 : -1;
        };
        const int fwd = says(f, "forward", "backward"), back = says(b, "backward", "forward");
        for (std::size_t i = 1; i < w.nodes.size(); ++i) {
            if (fwd >= 0) out[{w.nodes[i - 1], w.nodes[i]}] = fwd != 0;
            if (back >= 0) out[{w.nodes[i], w.nodes[i - 1]}] = back != 0;
        }
    }
    return out;
}

struct Streets {
    std::set<std::pair<int, bool>> on;                                         // (edge, along it): has wires
    std::set<std::pair<std::pair<int, bool>, std::pair<int, bool>>> through;   // from one into the next, over a crossing
};

// The streets with a trolleybus' wires: where a line of theirs runs, or trolley_wire says so; not where it says no.
[[nodiscard]] inline Streets trolley_streets(const OsmData& d, const Network& n) {
    using Way = std::pair<int, bool>;
    const auto lanes = [&](Way w) {
        const auto& e = n.edges[static_cast<std::size_t>(w.first)];
        return !e.inner && !e.pieces.empty() && (w.second ? e.cls.fwd : e.cls.back) > 0;
    };
    const auto told = told_wires(d);
    const auto word = [&](Way w) { // what most of it says: 1 yes, -1 no, 0 nothing
        const auto& e = n.edges[static_cast<std::size_t>(w.first)];
        double yes = 0, no = 0, all = 0;
        for (std::size_t i = 1; i < e.osm.size() && i < e.pts.size(); ++i) {
            const double l = len(e.pts[i] - e.pts[i - 1]);
            all += l;
            if (const auto it = told.find(w.second ? Seg{e.osm[i - 1], e.osm[i]} : Seg{e.osm[i], e.osm[i - 1]}); it != told.end()) (it->second ? yes : no) += l;
        }
        return no > all * 0.5 ? -1 : yes > all * 0.5 ? 1 : 0;
    };
    Streets s;
    std::vector<std::int64_t> ids;
    for (const auto& [id, r] : d.rels)
        if (tag(r.tags, "type") == "route" && tag(r.tags, "route") == "trolleybus") ids.push_back(id);
    std::sort(ids.begin(), ids.end());
    std::vector<std::pair<Way, Way>> pass;
    for (const auto id : ids) {
        const auto& r = d.rels.at(id);
        // (one relation for the way there and the way back: what is not a one-way street is driven both ways)
        const bool both = tag(r.tags, "public_transport:version") != "2" || std::any_of(r.members.begin(), r.members.end(), [](const OMember& m) { return m.role == "forward" || m.role == "backward"; });
        const auto steps = steps_of(n, route_nodes(d, r));
        for (std::size_t i = 0; i < steps.size(); ++i) {
            if (steps[i].edge < 0) continue;
            const Way w{steps[i].edge, steps[i].fwd}, b{steps[i].edge, !steps[i].fwd};
            if (lanes(w)) s.on.insert(w);
            if (both && lanes(b)) s.on.insert(b);
            if (i == 0 || steps[i - 1].edge < 0) continue;
            const Way u{steps[i - 1].edge, steps[i - 1].fwd}, v{steps[i - 1].edge, !steps[i - 1].fwd};
            pass.push_back({u, w});
            if (both) pass.push_back({b, v});
        }
    }
    for (std::size_t i = 0; i < n.edges.size(); ++i) {
        const Way f{static_cast<int>(i), true}, b{static_cast<int>(i), false};
        const bool line = s.on.count(f) || s.on.count(b);
        for (const Way w : {f, b}) {
            const int says = word(w);
            if (says < 0) s.on.erase(w);
            else if (says > 0 && !line && lanes(w)) s.on.insert(w);
        }
    }
    const auto ends_at = [&](Way w) { return w.second ? n.edges[static_cast<std::size_t>(w.first)].b : n.edges[static_cast<std::size_t>(w.first)].a; };
    { // one short street nobody speaks of, straight on between two with wires where they would stop: over it too
        std::vector<Way> add;
        for (std::size_t i = 0; i < n.edges.size(); ++i)
            for (const bool along : {true, false}) {
                const Way w{static_cast<int>(i), along};
                const auto& e = n.edges[i];
                if (e.pts.size() < 2 || e.length > 120 || s.on.count(w) || !lanes(w) || word(w) != 0) continue;
                const int from = ends_at({w.first, !along}), to = ends_at(w);
                if (from < 0 || to < 0 || from == to) continue;
                const V2d in = along ? norm(e.pts[1] - e.pts[0]) : norm(e.pts[e.pts.size() - 2] - e.pts.back()), out = along ? norm(e.pts.back() - e.pts[e.pts.size() - 2]) : norm(e.pts[0] - e.pts[1]);
                int comes = 0, leaves = 0, arrives = 0, goes = 0; // at its start: into it, past it; at its end: others that come, out of it
                for (const Way o : s.on) {
                    if (o.first == w.first) continue;
                    const auto& p = n.edges[static_cast<std::size_t>(o.first)].pts;
                    const V2d first = o.second ? norm(p[1] - p[0]) : norm(p[p.size() - 2] - p.back()), last = o.second ? norm(p.back() - p[p.size() - 2]) : norm(p[0] - p[1]);
                    if (ends_at(o) == from) comes += dot(last, in) > 0.7;
                    if (ends_at({o.first, !o.second}) == from) leaves += dot(first, in) > -0.7; // (not the way back)
                    if (ends_at(o) == to) arrives += dot(last, out) > -0.7;
                    if (ends_at({o.first, !o.second}) == to) goes += dot(first, out) > 0.7;
                }
                if (comes == 1 && goes == 1 && !leaves && !arrives) add.push_back(w);
            }
        s.on.insert(add.begin(), add.end());
    }
    const auto end_of = [&](Way w) { return w.second ? n.edges[static_cast<std::size_t>(w.first)].b : n.edges[static_cast<std::size_t>(w.first)].a; };
    const auto start_of = [&](Way w) { return end_of({w.first, !w.second}); };
    std::set<Way> left, met; // those that go on already, that something comes into
    const auto join = [&](Way a, Way b) { s.through.insert({a, b}), left.insert(a), met.insert(b); };
    for (const auto& [a, b] : pass)
        if (a.first != b.first && s.on.count(a) && s.on.count(b) && end_of(a) >= 0 && end_of(a) == start_of(b)) join(a, b);
    // where no line says how they go on: straight on
    const auto dir_in = [&](Way w) { // at its end, as it is driven
        const auto& p = n.edges[static_cast<std::size_t>(w.first)].pts;
        return w.second ? norm(p.back() - p[p.size() - 2]) : norm(p[0] - p[1]);
    };
    const auto dir_out = [&](Way w) { return dir_in({w.first, !w.second}) * -1.0; };
    for (const Way a : s.on)
        for (const Way b : s.on)
            if (a.first != b.first && end_of(a) >= 0 && end_of(a) == start_of(b) && (!left.count(a) || !met.count(b)) && dot(dir_in(a), dir_out(b)) > 0.7) s.through.insert({a, b});
    return s;
}

// Across the street (+ = right of the edge's direction): the middle of the lane a trolleybus keeps to, the bus lane or the kerb's.
[[nodiscard]] inline double lane_across(const RoadClass& c, bool along, bool left_hand) {
    const auto ln = lanes_of(c, left_hand);
    const auto bus = bus_paths(c, left_hand);
    double x = 0;
    int best = -1;
    for (std::size_t i = 0; i < ln.size(); ++i) {
        if (ln[i].typ != 0 || (ln[i].dir == 1) == along) continue;
        const double out = ln[i].x * (along == left_hand ? -1.0 : 1.0); // how far towards its own kerb
        const int rank = i < bus.size() && bus[i] ? 1 : 0;
        if (best < 0 || rank > best || (rank == best && out > x * (along == left_hand ? -1.0 : 1.0))) best = rank, x = ln[i].x;
    }
    return x;
}

// Height over the road, evenly every `step` metres, brought down in time to what each place allows.
inline void lower(std::vector<double>& h, double step) {
    for (std::size_t i = 1; i < h.size(); ++i) h[i] = (std::min)(h[i], h[i - 1] + step * kFall);
    for (std::size_t i = h.size(); i-- > 1;) h[i - 1] = (std::min)(h[i - 1], h[i] + step * kFall);
}

// From a to b, leaving along da and arriving along db: every 1.5 m or so.
[[nodiscard]] inline std::vector<V2d> bend(V2d a, V2d da, V2d b, V2d db) {
    const double l = len(b - a), turn = std::acos((std::clamp)(dot(da, db), -1.0, 1.0));
    // (the handles that make an arc of a circle of it)
    const double k = turn < 0.05 ? l / 3 : l * (std::min)(1.2, 2.0 / 3.0 * std::tan(turn / 4) / std::sin((std::max)(0.05, turn / 2)));
    const V2d p = a + da * k, q = b - db * k;
    const int n = (std::max)(2, static_cast<int>(std::ceil(l * 1.15 / 1.5)));
    std::vector<V2d> out;
    for (int i = 0; i <= n; ++i) {
        const double t = static_cast<double>(i) / n, u = 1 - t;
        out.push_back(a * (u * u * u) + p * (3 * u * u * t) + q * (3 * u * t * t) + b * (t * t * t));
    }
    return out;
}

// The points a wire needs, so that it is nowhere further than `off` from where it belongs, `up` in height. keep: these at any rate.
template <class P> [[nodiscard]] std::vector<std::size_t> corners(const std::vector<P>& v, const std::set<std::size_t>& keep, double off, double up) {
    std::vector<std::size_t> out;
    if (v.empty()) return out;
    std::set<std::size_t> on = keep;
    on.insert(0), on.insert(v.size() - 1);
    std::vector<std::pair<std::size_t, std::size_t>> todo;
    for (auto i = on.begin(); std::next(i) != on.end(); ++i) todo.push_back({*i, *std::next(i)});
    while (!todo.empty()) {
        const auto [a, b] = todo.back();
        todo.pop_back();
        double worst = 1;
        std::size_t at = a;
        for (std::size_t i = a + 1; i < b; ++i) {
            double t = 0;
            const double d = seg_dist(v[i].p, v[a].p, v[b].p, &t), z = std::fabs(v[i].top() - (v[a].top() + (v[b].top() - v[a].top()) * t));
            if (const double w = (std::max)(d / off, z / up); w > worst) worst = w, at = i;
        }
        if (at != a) on.insert(at), todo.push_back({a, at}), todo.push_back({at, b});
    }
    return {on.begin(), on.end()};
}

// A road where it comes into a crossing: the middle of its mouth, its direction away from there, half its carriageway.
struct Mouth {
    V2d p, out;
    double half = 0;
};
// The asphalt of the crossing between those mouths, its corners rounded (a little further out than they are built): no post stands on it.
[[nodiscard]] inline std::vector<V2d> between(std::vector<Mouth> m) {
    std::vector<V2d> out;
    if (m.size() < 2) return out;
    V2d c{};
    for (const auto& q : m) c = c + q.p * (1.0 / static_cast<double>(m.size()));
    std::sort(m.begin(), m.end(), [&](const Mouth& a, const Mouth& b) { return std::atan2(a.p.y - c.y, a.p.x - c.x) < std::atan2(b.p.y - c.y, b.p.x - c.x); });
    for (std::size_t i = 0; i < m.size(); ++i) {
        const Mouth &a = m[i], &b = m[(i + 1) % m.size()];
        const V2d from = a.p - right_of(a.out) * a.half, to = b.p + right_of(b.out) * b.half; // (the kerbs on either side of that corner)
        out.push_back(a.p + right_of(a.out) * a.half), out.push_back(from);
        const double k = cross(a.out, b.out);
        if (std::fabs(k) < 0.1) continue;
        const double s = -cross(to - from, b.out) / k, t = -cross(to - from, a.out) / k; // (both kerbs run on inwards until they meet)
        if (s <= 0 || t <= 0 || s > 40 || t > 40) continue;
        const V2d at = from - a.out * s;
        for (const double w : {0.2, 0.4, 0.6, 0.8}) out.push_back(from * ((1 - w) * (1 - w)) + at * (2 * w * (1 - w)) + to * (w * w));
    }
    return out;
}
// p on it, or nearer than `by`
[[nodiscard]] inline bool on(const std::vector<V2d>& ring, V2d p, double by) {
    bool in = false;
    for (std::size_t i = 0, j = ring.size() - 1; i < ring.size(); j = i++) {
        const V2d a = ring[i], b = ring[j];
        if (seg_dist(p, a, b) < by) return true;
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) in = !in;
    }
    return in;
}

} // namespace omsi::routegen::wires
